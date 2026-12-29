// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once

// Helpers for the tests which only use the public API, as a host does: they
// load an instrument from a text, play it, and look at the output or at the
// answers to messages. Don't include the internal headers here.

#include "../Catch.h"
#include <sfizz.h>
#include <cstdint>
#include <iosfwd>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace api {

/// The arguments of the messages which only have a type
enum class OSC { True, False, None };
using Argument = std::variant<int32_t, int64_t, float, double, std::string, std::vector<uint8_t>, OSC>;

/// The MIDI values, normalized
namespace literals {
    constexpr float operator""_norm(unsigned long long value) { return static_cast<float>(value) / 127.0f; }
    constexpr float operator""_bend(unsigned long long value) { return static_cast<float>(value) / 8191.0f; }
    constexpr float operator""_bend(long double value) { return static_cast<float>(value) / 8191.0f; }
}

struct Deleter {
    void operator()(sfizz_synth_t* synth) const { sfizz_free(synth); }
    void operator()(sfizz_client_t* client) const { sfizz_delete_client(client); }
    void operator()(sfizz_file_source_t* source) const { sfizz_free_file_source(source); }
};

/// What started a voice which still sounds
struct Voice {
    std::string trigger; ///< "note_on", "note_off" or "cc"
    int number; ///< The key, or the controller
    int velocity; ///< From 0 to 127

    bool operator==(const Voice& other) const;
};
std::ostream& operator<<(std::ostream& os, const Voice& voice);

/// A message from the synth
struct Message {
    std::string path;
    int delay;
    std::vector<Argument> arguments;

    template <class T>
    T get(size_t index) const
    {
        INFO( path );
        REQUIRE( index < arguments.size() );
        REQUIRE( std::holds_alternative<T>(arguments[index]) );
        return std::get<T>(arguments[index]);
    }
};

/// A line of the log
struct LogLine {
    sfizz_log_level_t level;
    std::string text;
    std::string source; ///< Empty without a source
};

/// A synth with its own files in memory. The files have to come before the
/// instrument which uses them.
class Synth {
public:
    // Unless a test changes them
    static constexpr int sampleRate { 48000 };
    static constexpr int blockSize { 1024 };

    Synth();
    explicit Synth(const std::string& sfz, unsigned numMissingFiles = 0);

    /// Adds a mono WAV file of 16 bits, at the default sample rate
    void addSample(const std::string& path, const std::vector<float>& frames);
    void addConstantSample(const std::string& path, float seconds, float level = 0.5f);
    /// Adds a file of tests/TestFiles
    void addTestFile(const std::string& path) { addTestFile(path, path); }
    void addTestFile(const std::string& path, const std::string& pathInSynth);
    /// Adds a file with any contents, such as an SFZ file to include
    void addFile(const std::string& path, const std::string& contents);
    void load(const std::string& sfz, unsigned numMissingFiles = 0) { loadAs("test.sfz", sfz, numMissingFiles); }
    /// The controllers keep the values from the host in a load of the same path
    void loadAs(const std::string& path, const std::string& sfz, unsigned numMissingFiles = 0);
    /// For a load which can fail
    bool tryLoad(const std::string& path, const std::string& sfz);
    /// Loads an SFZ file which was added before
    void loadFile(const std::string& path);
    std::vector<std::string> missingFiles();

    // The velocities and the values are the MIDI ones, from 0 to 127
    void noteOn(int delay, int key, int velocity) { sfizz_send_note_on(get(), delay, key, velocity); }
    void noteOff(int delay, int key, int velocity = 0) { sfizz_send_note_off(get(), delay, key, velocity); }
    void cc(int delay, int number, int value) { sfizz_send_cc(get(), delay, number, value); }
    void programChange(int delay, int program) { sfizz_send_program_change(get(), delay, program); }
    void pitchWheel(int delay, int value) { sfizz_send_pitch_wheel(get(), delay, value); }
    void channelAftertouch(int delay, int value) { sfizz_send_channel_aftertouch(get(), delay, value); }
    void polyAftertouch(int delay, int key, int value) { sfizz_send_poly_aftertouch(get(), delay, key, value); }

    // The normalized values
    void hdNoteOn(int delay, int key, float velocity) { sfizz_send_hd_note_on(get(), delay, key, velocity); }
    void hdNoteOff(int delay, int key, float velocity) { sfizz_send_hd_note_off(get(), delay, key, velocity); }
    void hdcc(int delay, int number, float value) { sfizz_send_hdcc(get(), delay, number, value); }
    void automateHdcc(int delay, int number, float value) { sfizz_automate_hdcc(get(), delay, number, value); }
    void hdPitchWheel(int delay, float value) { sfizz_send_hd_pitch_wheel(get(), delay, value); }
    void hdChannelAftertouch(int delay, float value) { sfizz_send_hd_channel_aftertouch(get(), delay, value); }
    void hdPolyAftertouch(int delay, int key, float value) { sfizz_send_hd_poly_aftertouch(get(), delay, key, value); }

    void allSoundOff() { sfizz_all_sound_off(get()); }
    void setNumVoices(int num) { sfizz_set_num_voices(get(), num); }
    // Each option has one of these types
    void setOption(const std::string& path, float value) { setOption(path, sfizz_value_float(value)); }
    void setOption(const std::string& path, int value) { setOption(path, sfizz_value_int(value)); }
    void setOption(const std::string& path, bool value) { setOption(path, sfizz_value_bool(value)); }
    int numPreloadedSamples() { return query<int32_t>("/num_samples"); }
    int numRegions() { return query<int32_t>("/num_regions"); }

    void setSampleRate(int rate);
    void setSamplesPerBlock(int size);

    int samplesPerBlock() const { return blockSize_; }

    /// Renders whole blocks, and returns the left output
    std::vector<float> render(int numBlocks = 1) { return renderStereo(numBlocks).left; }
    struct Stereo {
        std::vector<float> left, right;
    };
    Stereo renderStereo(int numBlocks = 1);

    /// Renders the time that a voice which is released or choked takes to end,
    /// with the default ampeg_release. The voices left are the held ones.
    void settle() { renderSeconds(0.25f); }
    void renderSeconds(float seconds);

    /// The voices which sound, by number and then by velocity
    std::vector<Voice> voices();
    std::vector<int> keys();
    std::vector<int> velocities();
    /// Not more than the polyphony, even if other voices fade out above it
    int numVoices();
    /// The slots of the voices of the current instrument, for the messages such
    /// as /voice0/state
    std::vector<int> voiceSlots();
    /// The replaced instruments which still play out
    int numRetiring() { return read<int32_t>("/retiring/count"); }
    /// The indices of the bits set in the answer to a message such as /key/slots
    std::vector<int> slots(const std::string& path);
    bool usesCC(int number);

    /// The samples of the voices which are neither released nor choked, by name
    std::vector<std::string> playingSamples();
    int numPlayingVoices();

    /// Reads a value of the only voice which sounds, such as "source_position"
    template <class T>
    T readVoice(const std::string& name)
    {
        const std::vector<int> voices = voiceSlots();
        REQUIRE( voices.size() == 1 );
        return read<T>("/voice" + std::to_string(voices.front()) + "/" + name);
    }

    // The answers to messages. A test fails when there is none, or when it has
    // another type.
    template <class T>
    T read(const std::string& path)
    {
        const std::vector<T> values = readAll<T>(path);
        INFO( path );
        REQUIRE( !values.empty() );
        return values.front();
    }

    template <class T>
    std::vector<T> readAll(const std::string& path)
    {
        INFO( path );
        REQUIRE( ask(path) );
        std::vector<T> values;
        for (const Argument& argument : answer_) {
            REQUIRE( std::holds_alternative<T>(argument) );
            values.push_back(std::get<T>(argument));
        }
        return values;
    }

    bool replied(const std::string& path) { return ask(path); }

    /// Reads what a load fixes, on the control thread
    template <class T>
    T query(const std::string& path)
    {
        INFO( path );
        const Argument value = queryInstrument(path);
        REQUIRE( std::holds_alternative<T>(value) );
        return std::get<T>(value);
    }

    void sendAll(const std::string& path, const std::vector<Argument>& arguments);
    void send(const std::string& path, const Argument& argument) { sendAll(path, { argument }); }

    template <class T>
    T sendAndRead(const std::string& path, T value)
    {
        send(path, value);
        return read<T>(path);
    }

    template <class T>
    std::vector<T> sendAndReadAll(const std::string& path, const std::vector<T>& values)
    {
        sendAll(path, std::vector<Argument>(values.begin(), values.end()));
        return readAll<T>(path);
    }

    /// The log since the last call. The first one only starts to keep it.
    std::vector<LogLine> log();
    std::string exportSfz(sfizz_export_mode_t mode = SFIZZ_EXPORT_GROUPS_ONLY, const std::string& path = "test.sfz");

    /// For the functions which are not above
    sfizz_synth_t* get() const { return synth_.get(); }

private:
    static void receive(void* data, int delay, const char* path, const char* sig, const sfizz_arg_t* args);
    /// Sends a message without arguments, and returns whether there is an answer
    bool ask(const std::string& path);
    Argument queryInstrument(const std::string& path);
    void setOption(const std::string& path, sfizz_value_t value) { REQUIRE( sfizz_set_option(get(), path.c_str(), value) ); }

    int sampleRate_ { sampleRate };
    int blockSize_ { blockSize };
    std::vector<Argument> answer_;
    bool answered_ { false };
    std::unique_ptr<sfizz_file_source_t, Deleter> files_;
    std::unique_ptr<sfizz_synth_t, Deleter> synth_;
    std::unique_ptr<sfizz_client_t, Deleter> client_;
};

int numReleaseVoices(Synth& synth);

/// Receives the messages of the paths which it subscribes to. The synth must not
/// play any more once the listener is gone.
class Listener {
public:
    Listener();
    Listener(Synth& synth, const std::string& path) : Listener() { subscribe(synth, path); }
    void subscribe(Synth& synth, const std::string& path) { sfizz_subscribe(synth.get(), path.c_str(), client_.get()); }
    /// The messages received at a path
    std::vector<Message> at(const std::string& path) const;

    std::vector<Message> messages;

private:
    std::unique_ptr<sfizz_client_t, Deleter> client_;
};

/// Where tests/TestFiles is, for the functions which read the disk
std::string testFilesDirectory();
/// The contents of a file of tests/TestFiles
std::string readTestFile(const std::string& path);

/// A WAV file of 16 bits, at the default sample rate. The channels are interleaved.
std::string wavFile(const std::vector<float>& samples, unsigned numChannels = 1);

bool allFinite(const std::vector<float>& signal);
double rms(const std::vector<float>& signal);
/// The largest absolute value
float peak(const std::vector<float>& signal);
/// The largest difference between two signals of the same size
float maxDifference(const std::vector<float>& a, const std::vector<float>& b);

// The same on both channels
bool allFinite(const Synth::Stereo& output);
float peak(const Synth::Stereo& output);
float maxDifference(const Synth::Stereo& a, const Synth::Stereo& b);
/// If two signals are equal. A check with == would print all the samples.
bool same(const std::vector<float>& a, const std::vector<float>& b);

/// Plays a short note and returns the samples that it started
std::vector<std::string> samplesOfNote(Synth& synth, int key);

/// Renders 40 blocks, and calls the events function before each one. Returns the
/// left and the right output of each block.
template <class F>
std::vector<float> renderBlocks(Synth& synth, F&& events)
{
    std::vector<float> output;
    for (int block = 0; block < 40; ++block) {
        events(synth, block);
        const auto [left, right] = synth.renderStereo();
        output.insert(output.end(), left.begin(), left.end());
        output.insert(output.end(), right.begin(), right.end());
    }

    return output;
}

} // namespace api
