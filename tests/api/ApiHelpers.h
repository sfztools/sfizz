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
#include <vector>

namespace api {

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

/// A synth with its own files in memory. The files have to come before the
/// instrument which uses them.
class Synth {
public:
    static constexpr int sampleRate { 48000 };
    static constexpr int blockSize { 1024 };

    Synth();
    explicit Synth(const std::string& sfz, unsigned numMissingFiles = 0);

    /// Adds a mono WAV file with a constant level
    void addConstantSample(const std::string& path, float seconds, float level = 0.5f);
    void load(const std::string& sfz, unsigned numMissingFiles = 0);

    // The velocities and the values are the MIDI ones, from 0 to 127
    void noteOn(int delay, int key, int velocity) { sfizz_send_note_on(get(), delay, key, velocity); }
    void noteOff(int delay, int key, int velocity = 0) { sfizz_send_note_off(get(), delay, key, velocity); }
    void cc(int delay, int number, int value) { sfizz_send_cc(get(), delay, number, value); }
    void polyAftertouch(int delay, int key, int value) { sfizz_send_poly_aftertouch(get(), delay, key, value); }

    /// Renders whole blocks, and returns the left output
    std::vector<float> render(int numBlocks = 1);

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
    /// The slots of these voices, for the messages such as /voice0/state
    std::vector<int> voiceSlots();

    // The answers to messages. A test fails when there is none, or when it has
    // another type.
    int readInt(const std::string& path);
    float readFloat(const std::string& path);
    std::string readText(const std::string& path);

    /// For the functions which are not above
    sfizz_synth_t* get() const { return synth_.get(); }

private:
    // The answer to the last message, which has one argument here
    struct Answer {
        std::string signature;
        std::string text;
        std::vector<uint8_t> blob;
        sfizz_arg_t arg;
    };
    static void receive(void* data, int delay, const char* path, const char* sig, const sfizz_arg_t* args);
    const Answer& ask(const std::string& path, const std::string& signature);

    Answer answer_ {};
    std::unique_ptr<sfizz_file_source_t, Deleter> files_;
    std::unique_ptr<sfizz_synth_t, Deleter> synth_;
    std::unique_ptr<sfizz_client_t, Deleter> client_;
};

bool allFinite(const std::vector<float>& signal);
double rms(const std::vector<float>& signal);
/// The largest difference between two signals of the same size
float maxDifference(const std::vector<float>& a, const std::vector<float>& b);

} // namespace api
