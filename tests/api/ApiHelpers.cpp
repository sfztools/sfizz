// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <ostream>
#include <tuple>

namespace api {

static std::vector<Argument> readArguments(const char* sig, const sfizz_arg_t* args)
{
    std::vector<Argument> arguments;
    for (; *sig != '\0'; ++sig, ++args) {
        switch (*sig) {
        case 'i': arguments.emplace_back(args->i); break;
        case 'h': arguments.emplace_back(args->h); break;
        case 'f': arguments.emplace_back(args->f); break;
        case 'd': arguments.emplace_back(args->d); break;
        case 's': arguments.emplace_back(std::string { args->s }); break;
        case 'b': arguments.emplace_back(std::vector<uint8_t>(args->b->data, args->b->data + args->b->size)); break;
        case 'T': arguments.emplace_back(OSC::True); break;
        case 'F': arguments.emplace_back(OSC::False); break;
        case 'N': arguments.emplace_back(OSC::None); break;
        default: FAIL( "Unknown type of argument" );
        }
    }

    return arguments;
}

bool Voice::operator==(const Voice& other) const
{
    return trigger == other.trigger && number == other.number && velocity == other.velocity;
}

std::ostream& operator<<(std::ostream& os, const Voice& voice)
{
    return os << voice.trigger << ' ' << voice.number << " at " << voice.velocity;
}

Synth::Synth()
    : files_ { sfizz_create_memory_file_source() }
    , synth_ { sfizz_create_synth() }
    , client_ { sfizz_create_client(this) }
{
    setSampleRate(sampleRate);
    setSamplesPerBlock(blockSize);
    // The same random values in each run
    setOption("/random_seed", 1);
    // The tests render faster than the files stream, so load the first seconds whole
    sfizz_set_preload_size(get(), 10 * sampleRate);
    sfizz_set_receive_callback(client_.get(), &Synth::receive);
}

Synth::Synth(const std::string& sfz, unsigned numMissingFiles)
    : Synth()
{
    load(sfz, numMissingFiles);
}

void Synth::addConstantSample(const std::string& path, float seconds, float level)
{
    addSample(path, std::vector<float>(static_cast<size_t>(seconds * sampleRate), level));
}

void Synth::addSample(const std::string& path, const std::vector<float>& frames)
{
    addFile(path, wavFile(frames));
}

void Synth::addTestFile(const std::string& path, const std::string& pathInSynth)
{
    addFile(pathInSynth, readTestFile(path));
}

void Synth::addFile(const std::string& path, const std::string& contents)
{
    REQUIRE( sfizz_add_memory_file(files_.get(), path.c_str(), contents.data(), contents.size()) );
}

void Synth::loadAs(const std::string& path, const std::string& sfz, unsigned numMissingFiles)
{
    REQUIRE( tryLoad(path, sfz) );
    REQUIRE( query<int32_t>("/num_missing_files") == static_cast<int>(numMissingFiles) );
}

bool Synth::tryLoad(const std::string& path, const std::string& sfz)
{
    return sfizz_load_string_from_source(get(), path.c_str(), sfz.c_str(), files_.get());
}

void Synth::loadFile(const std::string& path)
{
    REQUIRE( sfizz_load_file_from_source(get(), path.c_str(), files_.get()) );
    REQUIRE( missingFiles().empty() );
}

std::vector<std::string> Synth::missingFiles()
{
    std::vector<std::string> files;
    for (int i = 0; i < query<int32_t>("/num_missing_files"); ++i)
        files.push_back(query<std::string>("/missing_file" + std::to_string(i)));

    return files;
}

void Synth::setSampleRate(int rate)
{
    sampleRate_ = rate;
    sfizz_set_sample_rate(get(), static_cast<float>(rate));
}

void Synth::setSamplesPerBlock(int size)
{
    blockSize_ = size;
    sfizz_set_samples_per_block(get(), size);
}

Synth::Stereo Synth::renderStereo(int numBlocks)
{
    const auto numFrames = static_cast<size_t>(numBlocks) * static_cast<size_t>(blockSize_);
    Stereo output { std::vector<float>(numFrames), std::vector<float>(numFrames) };
    for (size_t i = 0; i < numFrames; i += static_cast<size_t>(blockSize_)) {
        float* channels[] { output.left.data() + i, output.right.data() + i };
        sfizz_render_block(get(), channels, 2, blockSize_);
    }

    return output;
}

void Synth::renderSeconds(float seconds)
{
    render(static_cast<int>(std::ceil(seconds * static_cast<float>(sampleRate_) / static_cast<float>(blockSize_))));
}

std::vector<int> Synth::slots(const std::string& path)
{
    std::vector<int> slots;
    const auto bits = read<std::vector<uint8_t>>(path);
    for (size_t i = 0; i < 8 * bits.size(); ++i) {
        if ((bits[i / 8] >> (i % 8)) & 1)
            slots.push_back(static_cast<int>(i));
    }

    return slots;
}

bool Synth::usesCC(int number)
{
    const std::vector<int> used = slots("/cc/slots");
    return std::find(used.begin(), used.end(), number) != used.end();
}

std::vector<int> Synth::voiceSlots()
{
    const std::vector<int> voices = slots("/voice/slots");
    // The messages only reach the voices of the current instrument, while the
    // number of voices counts those of the replaced ones too. It also counts
    // the voices which ended since the last render.
    if (numRetiring() == 0)
        REQUIRE( std::min(static_cast<int>(voices.size()), read<int32_t>("/num_voices")) <= numVoices() );

    return voices;
}

std::vector<Voice> Synth::voices()
{
    std::vector<Voice> voices;
    for (int slot : voiceSlots()) {
        const std::string prefix = "/voice" + std::to_string(slot);
        voices.push_back({ read<std::string>(prefix + "/trigger_type"), read<int32_t>(prefix + "/trigger_number"),
            static_cast<int>(std::lround(127.0f * read<float>(prefix + "/trigger_value"))) });
    }

    std::sort(voices.begin(), voices.end(), [](const Voice& a, const Voice& b) {
        return std::tie(a.number, a.velocity, a.trigger) < std::tie(b.number, b.velocity, b.trigger);
    });
    return voices;
}

std::vector<int> Synth::keys()
{
    std::vector<int> keys;
    for (const Voice& voice : voices())
        keys.push_back(voice.number);

    return keys;
}

std::vector<int> Synth::velocities()
{
    std::vector<int> velocities;
    for (const Voice& voice : voices())
        velocities.push_back(voice.velocity);

    return velocities;
}

int Synth::numVoices()
{
    return sfizz_get_num_active_voices(get());
}

std::vector<std::string> Synth::playingSamples()
{
    std::vector<std::string> samples;
    for (int slot : voiceSlots()) {
        const std::string prefix = "/voice" + std::to_string(slot);
        if (read<std::string>(prefix + "/state") == "playing")
            samples.push_back(read<std::string>("/region" + std::to_string(read<int32_t>(prefix + "/region")) + "/sample"));
    }

    std::sort(samples.begin(), samples.end());
    return samples;
}

int Synth::numPlayingVoices()
{
    return static_cast<int>(playingSamples().size());
}

int numReleaseVoices(Synth& synth)
{
    const auto voices = synth.voices();
    return static_cast<int>(std::count_if(voices.begin(), voices.end(), [](const Voice& voice) {
        return voice.trigger == "note_off";
    }));
}

void Synth::receive(void* data, int, const char*, const char* sig, const sfizz_arg_t* args)
{
    auto& self = *static_cast<Synth*>(data);
    self.answered_ = true;
    self.answer_ = readArguments(sig, args);
}

bool Synth::ask(const std::string& path)
{
    answered_ = false;
    answer_.clear();
    sfizz_send_message(get(), client_.get(), 0, path.c_str(), "", nullptr);
    return answered_;
}

Argument Synth::queryInstrument(const std::string& path)
{
    sfizz_value_t value {};
    REQUIRE( sfizz_query_instrument(get(), path.c_str(), &value) );
    // The same types as in a message, where a blob is behind a pointer
    const char sig[] { value.type, '\0' };
    sfizz_arg_t arg {};
    switch (value.type) {
    case 'i': arg.i = value.i; break;
    case 'h': arg.h = value.h; break;
    case 'f': arg.f = value.f; break;
    case 's': arg.s = value.s; break;
    case 'b': arg.b = &value.b; break;
    }
    return readArguments(sig, &arg).front();
}

void Synth::sendAll(const std::string& path, const std::vector<Argument>& arguments)
{
    std::string signature;
    std::vector<sfizz_arg_t> args(arguments.size());
    for (size_t i = 0; i < arguments.size(); ++i) {
        const Argument& argument = arguments[i];
        if (const auto* integer = std::get_if<int32_t>(&argument)) {
            signature += 'i';
            args[i].i = *integer;
        } else if (const auto* longInteger = std::get_if<int64_t>(&argument)) {
            signature += 'h';
            args[i].h = *longInteger;
        } else if (const auto* number = std::get_if<float>(&argument)) {
            signature += 'f';
            args[i].f = *number;
        } else if (const auto* text = std::get_if<std::string>(&argument)) {
            signature += 's';
            args[i].s = text->c_str();
        } else if (const auto* flag = std::get_if<OSC>(&argument)) {
            signature += *flag == OSC::True ? 'T' : *flag == OSC::False ? 'F' : 'N';
        } else {
            FAIL( "This type of argument is not sent" );
        }
    }

    sfizz_send_message(get(), client_.get(), 0, path.c_str(), signature.c_str(), args.data());
}

std::vector<LogLine> Synth::log()
{
    sfizz_set_log_buffering_enabled(get(), true);
    std::vector<LogLine> lines;
    sfizz_pump_log(get(), [](void* data, const sfizz_log_record_t* record) {
        static_cast<std::vector<LogLine>*>(data)->push_back(
            { record->level, { record->text, record->length }, record->source ? record->source : "" });
    }, &lines);
    return lines;
}

std::string Synth::exportSfz(sfizz_export_mode_t mode, const std::string& path)
{
    const char* text = sfizz_export_string(get(), path.c_str(), mode);
    REQUIRE( text != nullptr );
    return text;
}

Listener::Listener()
    : client_ { sfizz_create_client(this) }
{
    sfizz_set_receive_callback(client_.get(), [](void* data, int delay, const char* path, const char* sig, const sfizz_arg_t* args) {
        static_cast<Listener*>(data)->messages.push_back({ path, delay, readArguments(sig, args) });
    });
}

std::vector<Message> Listener::at(const std::string& path) const
{
    std::vector<Message> found;
    std::copy_if(messages.begin(), messages.end(), std::back_inserter(found),
        [&path](const Message& message) { return message.path == path; });
    return found;
}

std::string testFilesDirectory()
{
    const char* directory = std::getenv("SFIZZ_TEST_FILES");
    return directory && directory[0] != '\0' ? directory : SFIZZ_TEST_FILES;
}

std::string readTestFile(const std::string& path)
{
    std::ifstream stream { testFilesDirectory() + "/" + path, std::ios::binary };
    INFO( path );
    REQUIRE( stream.good() );
    return { std::istreambuf_iterator<char> { stream }, {} };
}

std::string wavFile(const std::vector<float>& samples, unsigned numChannels)
{
    std::string wav;
    const auto append = [&wav](uint32_t value, int numBytes) {
        for (int i = 0; i < numBytes; ++i)
            wav.push_back(static_cast<char>((value >> (8 * i)) & 0xff));
    };
    const auto dataSize = static_cast<uint32_t>(2 * samples.size());
    wav += "RIFF";
    append(36 + dataSize, 4);
    wav += "WAVEfmt ";
    append(16, 4); // Size of the format chunk
    append(1, 2); // PCM
    append(numChannels, 2); // Channels
    append(Synth::sampleRate, 4);
    append(2 * numChannels * Synth::sampleRate, 4); // Bytes per second
    append(2 * numChannels, 2); // Bytes per frame
    append(16, 2); // Bits per sample
    wav += "data";
    append(dataSize, 4);
    for (float sample : samples)
        append(static_cast<uint16_t>(std::lround(sample * 32767.0f)), 2);

    return wav;
}

bool allFinite(const std::vector<float>& signal)
{
    return std::all_of(signal.begin(), signal.end(), [](float x) { return std::isfinite(x); });
}

double rms(const std::vector<float>& signal)
{
    double sum = 0.0;
    for (float x : signal)
        sum += static_cast<double>(x) * x;

    return std::sqrt(sum / static_cast<double>(signal.size()));
}

float peak(const std::vector<float>& signal)
{
    float peak = 0.0f;
    for (float x : signal)
        peak = std::max(peak, std::abs(x));

    return peak;
}

float maxDifference(const std::vector<float>& a, const std::vector<float>& b)
{
    REQUIRE( a.size() == b.size() );
    float difference = 0.0f;
    for (size_t i = 0; i < a.size(); ++i)
        difference = std::max(difference, std::abs(a[i] - b[i]));

    return difference;
}

bool allFinite(const Synth::Stereo& output)
{
    return allFinite(output.left) && allFinite(output.right);
}

float peak(const Synth::Stereo& output)
{
    return std::max(peak(output.left), peak(output.right));
}

float maxDifference(const Synth::Stereo& a, const Synth::Stereo& b)
{
    return std::max(maxDifference(a.left, b.left), maxDifference(a.right, b.right));
}

bool same(const std::vector<float>& a, const std::vector<float>& b)
{
    return maxDifference(a, b) == 0.0f;
}

std::vector<std::string> samplesOfNote(Synth& synth, int key)
{
    synth.noteOn(0, key, 100);
    std::vector<std::string> samples = synth.playingSamples();
    synth.noteOff(1, key, 0);
    synth.allSoundOff();
    return samples;
}

} // namespace api
