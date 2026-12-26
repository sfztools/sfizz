// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Config.h"
#include "HostOptions.h"
#include "HostFileSource.h"
#include "Synth.h"
#include "Messaging.h"
#include "utility/Macros.h"
#include "utility/U8Strings.h"
#include "sfizz.h"
#include "sfizz.hpp"
#include "sfizz_private.hpp"
#include <absl/memory/memory.h>
#include <absl/types/optional.h>
#include <cmath>
#include <limits>
#include <memory>
#include <string>

namespace {

absl::optional<sfz::SfzExportMode> synthExportMode(sfizz_export_mode_t mode)
{
    switch (mode) {
    case SFIZZ_EXPORT_FLAT:
        return sfz::SfzExportMode::Flat;
    case SFIZZ_EXPORT_GROUPS_ONLY:
        return sfz::SfzExportMode::GroupsOnly;
    case SFIZZ_EXPORT_ORIGINAL_STRUCTURE:
        return sfz::SfzExportMode::OriginalStructure;
    }

    return absl::nullopt;
}

class CallbackFile : public sfz::HostFile {
public:
    CallbackFile(const sfizz_file_callbacks_t& callbacks, void* data, void* file)
        : callbacks_(callbacks)
        , data_(data)
        , file_(file)
    {
    }

    CallbackFile(const CallbackFile&) = delete;
    CallbackFile& operator=(const CallbackFile&) = delete;
    ~CallbackFile() override { callbacks_.close(data_, file_); }

    int64_t read(uint64_t offset, void* buffer, size_t count) override
    {
        return callbacks_.read(data_, file_, offset, buffer, count);
    }

    int64_t size() override { return callbacks_.size(data_, file_); }

private:
    // They belong to the source, which outlives its files
    const sfizz_file_callbacks_t& callbacks_;
    void* data_;
    void* file_;
};

class CallbackFileSource : public sfz::HostFileSource {
public:
    CallbackFileSource(const sfizz_file_callbacks_t& callbacks, void* data)
        : callbacks_(callbacks)
        , data_(data)
    {
    }

    CallbackFileSource(const CallbackFileSource&) = delete;
    CallbackFileSource& operator=(const CallbackFileSource&) = delete;
    ~CallbackFileSource() override
    {
        if (callbacks_.release)
            callbacks_.release(data_);
    }

    bool resolve(const std::string& path, std::string& id, int64_t& version) override
    {
        const char* foundId = path.c_str();
        if (!callbacks_.resolve(data_, path.c_str(), &foundId, &version) || !foundId)
            return false;

        id = foundId;
        return true;
    }

    std::unique_ptr<sfz::HostFile> open(const std::string& id) override
    {
        void* file = callbacks_.open(data_, id.c_str());
        if (!file)
            return {};

        return absl::make_unique<CallbackFile>(callbacks_, data_, file);
    }

private:
    const sfizz_file_callbacks_t callbacks_;
    void* data_;
};

} // namespace

struct sfizz_file_source_t {
    std::shared_ptr<sfz::HostFileSource> source;
    // The same source if it is one in memory, or null
    sfz::MemoryFileSource* memory { nullptr };
};

#ifdef __cplusplus
extern "C" {
#endif

sfizz_synth_t* sfizz_create_synth()
{
    return new sfizz_synth_t;
}

bool sfizz_load_file(sfizz_synth_t* synth, const char* path)
{
    if (synth == nullptr || path == nullptr)
        return false;

    return synth->synth.loadSfzFile(u8Path(path));
}

bool sfizz_load_string(sfizz_synth_t* synth, const char* path, const char* text)
{
    if (synth == nullptr || path == nullptr || text == nullptr)
        return false;

    return synth->synth.loadSfzString(u8Path(path), text);
}

sfizz_file_source_t* sfizz_create_file_source(const sfizz_file_callbacks_t* callbacks, void* data)
{
    if (callbacks == nullptr || !callbacks->resolve || !callbacks->open
        || !callbacks->read || !callbacks->size || !callbacks->close)
        return nullptr;

    return new sfizz_file_source_t { std::make_shared<CallbackFileSource>(*callbacks, data) };
}

sfizz_file_source_t* sfizz_create_memory_file_source(void)
{
    auto memory = std::make_shared<sfz::MemoryFileSource>();
    sfz::MemoryFileSource* pointer = memory.get();
    return new sfizz_file_source_t { std::move(memory), pointer };
}

bool sfizz_add_memory_file(sfizz_file_source_t* source, const char* path, const void* data, size_t size)
{
    if (source == nullptr || !source->memory || path == nullptr || (data == nullptr && size > 0))
        return false;

    source->memory->addFile(path, data, size);
    return true;
}

bool sfizz_remove_memory_file(sfizz_file_source_t* source, const char* path)
{
    if (source == nullptr || !source->memory || path == nullptr)
        return false;

    return source->memory->removeFile(path);
}

void sfizz_free_file_source(sfizz_file_source_t* source)
{
    delete source;
}

bool sfizz_load_file_from_source(sfizz_synth_t* synth, const char* path, sfizz_file_source_t* source)
{
    if (synth == nullptr || source == nullptr || path == nullptr)
        return false;

    return synth->synth.loadSfzFile(u8Path(path), sfz::makeFileSource(source->source));
}

bool sfizz_load_string_from_source(sfizz_synth_t* synth, const char* path, const char* text, sfizz_file_source_t* source)
{
    if (synth == nullptr || source == nullptr || path == nullptr || text == nullptr)
        return false;

    return synth->synth.loadSfzString(u8Path(path), text, sfz::makeFileSource(source->source));
}

bool sfizz_save_file(sfizz_synth_t* synth, const char* path, sfizz_export_mode_t mode)
{
    const absl::optional<sfz::SfzExportMode> synthMode = synthExportMode(mode);
    if (synth == nullptr || path == nullptr || !synthMode)
        return false;

    return synth->synth.saveSfzFile(u8Path(path), *synthMode);
}

char* sfizz_export_string(sfizz_synth_t* synth, const char* path, sfizz_export_mode_t mode)
{
    const absl::optional<sfz::SfzExportMode> synthMode = synthExportMode(mode);
    if (synth == nullptr || path == nullptr || !synthMode)
        return nullptr;

    return strdup(synth->synth.exportSfzString(u8Path(path), *synthMode).c_str());
}

bool sfizz_load_scala_file(sfizz_synth_t* synth, const char* path)
{
    if (synth == nullptr || path == nullptr)
        return false;

    return synth->synth.loadScalaFile(u8Path(path));
}

bool sfizz_load_scala_string(sfizz_synth_t* synth, const char* text)
{
    if (synth == nullptr || text == nullptr)
        return false;

    return synth->synth.loadScalaString(text);
}

bool sfizz_load_kbm_file(sfizz_synth_t* synth, const char* path)
{
    if (synth == nullptr || path == nullptr)
        return false;

    return synth->synth.loadKbmFile(u8Path(path));
}

bool sfizz_load_kbm_string(sfizz_synth_t* synth, const char* text)
{
    return synth->synth.loadKbmString(text);
}

void sfizz_free(sfizz_synth_t* synth)
{
    synth->forget();
}

int sfizz_get_num_regions(sfizz_synth_t* synth)
{
    return synth->synth.getNumRegions();
}

size_t sfizz_get_num_preloaded_samples(sfizz_synth_t* synth)
{
    return synth->synth.getNumPreloadedSamples();
}
int sfizz_get_num_active_voices(sfizz_synth_t* synth)
{
    return synth->synth.getNumActiveVoices();
}

void sfizz_set_samples_per_block(sfizz_synth_t* synth, int samples_per_block)
{
    synth->synth.setSamplesPerBlock(samples_per_block);
}
void sfizz_set_sample_rate(sfizz_synth_t* synth, float sample_rate)
{
    synth->synth.setSampleRate(sample_rate);
}

void sfizz_send_note_on(sfizz_synth_t* synth, int delay, int note_number, int velocity)
{
    synth->synth.noteOn(delay, note_number, velocity);
}
void sfizz_send_hd_note_on(sfizz_synth_t* synth, int delay, int note_number, float velocity)
{
    synth->synth.hdNoteOn(delay, note_number, velocity);
}
void sfizz_send_note_off(sfizz_synth_t* synth, int delay, int note_number, int velocity)
{
    synth->synth.noteOff(delay, note_number, velocity);
}
void sfizz_send_hd_note_off(sfizz_synth_t* synth, int delay, int note_number, float velocity)
{
    synth->synth.hdNoteOff(delay, note_number, velocity);
}
void sfizz_send_cc(sfizz_synth_t* synth, int delay, int cc_number, int cc_value)
{
    synth->synth.cc(delay, cc_number, cc_value);
}
void sfizz_send_hdcc(sfizz_synth_t* synth, int delay, int cc_number, float norm_value)
{
    synth->synth.hdcc(delay, cc_number, norm_value);
}
void sfizz_automate_hdcc(sfizz_synth_t* synth, int delay, int cc_number, float norm_value)
{
    synth->synth.automateHdcc(delay, cc_number, norm_value);
}
void sfizz_send_pitch_wheel(sfizz_synth_t* synth, int delay, int pitch)
{
    synth->synth.pitchWheel(delay, pitch);
}
void sfizz_send_hd_pitch_wheel(sfizz_synth_t* synth, int delay, float pitch)
{
    synth->synth.hdPitchWheel(delay, pitch);
}
void sfizz_send_program_change(sfizz_synth_t* synth, int delay, int program)
{
    synth->synth.programChange(delay, program);
}
void sfizz_send_channel_aftertouch(sfizz_synth_t* synth, int delay, int aftertouch)
{
    synth->synth.channelAftertouch(delay, aftertouch);
}
void sfizz_send_hd_channel_aftertouch(sfizz_synth_t* synth, int delay, float aftertouch)
{
    synth->synth.hdChannelAftertouch(delay, aftertouch);
}
void sfizz_send_poly_aftertouch(sfizz_synth_t* synth, int delay, int note_number, int aftertouch)
{
    synth->synth.polyAftertouch(delay, note_number, aftertouch);
}
void sfizz_send_hd_poly_aftertouch(sfizz_synth_t* synth, int delay, int note_number, float aftertouch)
{
    synth->synth.hdPolyAftertouch(delay, note_number, aftertouch);
}
void sfizz_send_bpm_tempo(sfizz_synth_t* synth, int delay, float beats_per_minute)
{
    synth->synth.bpmTempo(delay, beats_per_minute);
}
void sfizz_send_time_signature(sfizz_synth_t* synth, int delay, int beats_per_bar, int beat_unit)
{
    synth->synth.timeSignature(delay, beats_per_bar, beat_unit);
}
void sfizz_send_time_position(sfizz_synth_t* synth, int delay, int bar, double bar_beat)
{
    synth->synth.timePosition(delay, bar, bar_beat);
}
void sfizz_send_playback_state(sfizz_synth_t* synth, int delay, int playback_state)
{
    synth->synth.playbackState(delay, playback_state);
}

void sfizz_render_block(sfizz_synth_t* synth, float** channels, int num_channels, int num_frames)
{
    sfz::AudioSpan<float> channelSpan { channels, static_cast<size_t>(num_channels), 0, static_cast<size_t>(num_frames) };
    synth->synth.renderBlock(channelSpan);
}

void sfizz_set_preload_size(sfizz_synth_t* synth, unsigned int preload_size)
{
    synth->synth.setPreloadSize(preload_size);
}

bool sfizz_set_option(sfizz_synth_t* synth, const char* path, float value)
{
    if (synth == nullptr || path == nullptr || std::isnan(value))
        return false;

    const absl::optional<sfz::HostOption> option = sfz::findHostOption(path);
    if (!option)
        return false;

    synth->synth.setOption(*option, value);
    return true;
}

bool sfizz_get_option(sfizz_synth_t* synth, const char* path, float* value)
{
    if (synth == nullptr || path == nullptr || value == nullptr)
        return false;

    const absl::string_view name { path };
    if (const absl::optional<sfz::HostOption> option = sfz::findHostOption(name))
        *value = synth->synth.getOption(*option);
    else if (name == "/num_voices")
        *value = static_cast<float>(synth->synth.getNumVoices());
    else if (name == "/preload_size")
        *value = static_cast<float>(synth->synth.getPreloadSize());
    else
        return false;

    return true;
}

void sfizz_set_volume(sfizz_synth_t* synth, float volume)
{
    synth->synth.setVolume(volume);
}

void sfizz_set_num_voices(sfizz_synth_t* synth, int num_voices)
{
    synth->synth.setNumVoices(num_voices);
}

void sfizz_enable_freewheeling(sfizz_synth_t* synth)
{
    synth->synth.enableFreeWheeling();
}

void sfizz_disable_freewheeling(sfizz_synth_t* synth)
{
    synth->synth.disableFreeWheeling();
}

char* sfizz_get_unknown_opcodes(sfizz_synth_t* synth)
{
    const auto& unknownOpcodes = synth->synth.getUnknownOpcodes();
    size_t totalLength = 0;
    for (auto& opcode: unknownOpcodes)
        totalLength += opcode.length() + 1;

    if (totalLength == 0)
        return nullptr;

    auto opcodeList = (char *)std::malloc(totalLength);

    auto listIterator = opcodeList;
    for (auto& opcode : unknownOpcodes) {
        std::copy(opcode.begin(), opcode.end(), listIterator);
        listIterator += opcode.length();
        *listIterator++ = (opcode == *unknownOpcodes.rbegin()) ? '\0' : ',';
    }
    return opcodeList;
}

bool sfizz_should_reload_file(sfizz_synth_t* synth)
{
    return synth->synth.shouldReloadFile();
}

bool sfizz_should_reload_scala(sfizz_synth_t* synth)
{
    return synth->synth.shouldReloadScala();
}

bool sfizz_should_reload_kbm(sfizz_synth_t* synth)
{
    return synth->synth.shouldReloadKbm();
}

void sfizz_all_sound_off(sfizz_synth_t* synth)
{
    return synth->synth.allSoundOff();
}

unsigned int sfizz_get_num_missing_files(sfizz_synth_t* synth)
{
    return synth->synth.getMissingFiles().size();
}

const char * sfizz_get_missing_file(sfizz_synth_t* synth, int file_index)
{
    const auto& missingFiles = synth->synth.getMissingFiles();
    if (file_index < 0)
        return NULL;

    if (static_cast<unsigned int>(file_index) >= missingFiles.size())
        return NULL;

    return missingFiles[file_index].c_str();
}

void sfizz_free_memory(void* ptr)
{
    free(ptr);
}

sfizz_client_t* sfizz_create_client(void* data)
{
    return reinterpret_cast<sfizz_client_t*>(new sfz::Client(data));
}

void sfizz_delete_client(sfizz_client_t* client)
{
    delete reinterpret_cast<sfz::Client*>(client);
}

void sfizz_set_receive_callback(sfizz_client_t* client, sfizz_receive_t* receive)
{
    reinterpret_cast<sfz::Client*>(client)->setReceiveCallback(receive);
}

void sfizz_send_message(sfizz_synth_t* synth, sfizz_client_t* client, int delay, const char* path, const char* sig, const sfizz_arg_t* args)
{
    synth->synth.dispatchMessage(*reinterpret_cast<sfz::Client*>(client), delay, path, sig, args);
}

bool sfizz_query_instrument(sfizz_synth_t* synth, sfizz_client_t* client, const char* path)
{
    if (synth == nullptr || client == nullptr || path == nullptr)
        return false;

    return synth->synth.queryInstrument(*reinterpret_cast<sfz::Client*>(client), path);
}

void sfizz_subscribe(sfizz_synth_t* synth, const char* path, sfizz_client_t* client)
{
    if (synth == nullptr || path == nullptr || client == nullptr)
        return;

    synth->synth.subscribe(path, *reinterpret_cast<sfz::Client*>(client));
}

void sfizz_unsubscribe(sfizz_synth_t* synth, const char* path)
{
    if (synth == nullptr || path == nullptr)
        return;

    synth->synth.unsubscribe(path);
}

void sfizz_set_log_buffering_enabled(sfizz_synth_t* synth, bool enabled)
{
    if (synth == nullptr)
        return;

    synth->synth.setLogBufferingEnabled(enabled);
}

int sfizz_pump_log(sfizz_synth_t* synth, sfizz_log_sink_t* sink, void* data)
{
    if (synth == nullptr)
        return 0;

    return synth->synth.pumpLog(sink, data);
}

uint64_t sfizz_get_dropped_log_count(sfizz_synth_t* synth)
{
    if (synth == nullptr)
        return 0;

    return synth->synth.droppedLogCount();
}

#ifdef __cplusplus
}
#endif
