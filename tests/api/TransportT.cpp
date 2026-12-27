// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <catch2/generators/catch_generators.hpp>
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

// A note with sync_beats=1 starts on the next beat, which tells the position of
// the synth when the note was sent. An LFO with lfoN_beats follows the position
// at each frame.

namespace {

constexpr int blockSize = api::Synth::blockSize;
constexpr float tempo = 120.0f;
constexpr int framesPerBeat = api::Synth::sampleRate / 2;

/// A synth whose host plays from the beat 0 at the first frame
struct Transport : api::Synth {
    explicit Transport(const std::string& opcodes)
    {
        addConstantSample("constant.wav", 3.0f);
        load("<region> sample=constant.wav " + opcodes);
        sendTempo(0, tempo);
        sendPosition(0, 0, 0.0);
        sendPlaying(0, true);
    }

    void sendTempo(int delay, float bpm) { sfizz_send_bpm_tempo(get(), delay, bpm); }
    void sendPosition(int delay, int bar, double beat) { sfizz_send_time_position(get(), delay, bar, beat); }
    void sendPlaying(int delay, bool playing) { sfizz_send_playback_state(get(), delay, playing); }

    /// Renders a block of any size up to blockSize, and returns the left output
    std::vector<float> renderFrames(int numFrames)
    {
        std::vector<float> left(numFrames), right(numFrames);
        float* channels[] { left.data(), right.data() };
        sfizz_render_block(get(), channels, 2, numFrames);
        return left;
    }

    /// Plays a note, and returns how many frames it waits for its beat
    int framesToBeat(int delay)
    {
        noteOn(delay, 60, 127);
        const std::vector<float> output = render(2 * framesPerBeat / blockSize);
        const auto first = std::find_if(output.begin(), output.end(), [](float x) { return x != 0.0f; });
        REQUIRE( first != output.end() );
        return static_cast<int>(first - output.begin()) - delay;
    }
};

/// The position in a beat is rounded, by less than a frame
bool isNear(int frames, int expected) { return std::abs(frames - expected) <= 1; }

} // namespace

TEST_CASE("[Transport] The events which change nothing don't move the position", "[transport]")
{
    // The hosts can send the tempo and the position with each block, and
    // change the size of the blocks
    const bool withPosition = GENERATE(false, true);
    const int delay = GENERATE(0, 50, 200);
    CAPTURE(withPosition, delay);
    Transport synth { "sync_beats=1" };
    int frame = 0;
    for (int numFrames : { blockSize, 64, 1, 500 }) {
        if (delay < numFrames) {
            synth.sendTempo(delay, tempo);
            if (withPosition)
                synth.sendPosition(delay, 0, static_cast<double>(frame + delay) / framesPerBeat);

            synth.sendPlaying(delay, true);
        }
        synth.renderFrames(numFrames);
        frame += numFrames;
    }

    synth.sendTempo(delay, tempo);
    const int waited = synth.framesToBeat(delay + 10);
    CAPTURE(waited);
    REQUIRE( isNear(waited, framesPerBeat - (frame + delay + 10)) );
}

TEST_CASE("[Transport] The events apply at their delay", "[transport]")
{
    Transport synth { "sync_beats=1" };
    synth.render();

    SECTION("Tempo")
    {
        // The beats are twice as short from the frame 100
        synth.sendTempo(100, 2 * tempo);
        const int waited = synth.framesToBeat(300);
        CAPTURE(waited);
        REQUIRE( isNear(waited, (framesPerBeat - (blockSize + 100)) / 2 - 200) );
    }

    SECTION("Position")
    {
        synth.sendPosition(100, 2, 0.25);
        const int waited = synth.framesToBeat(300);
        CAPTURE(waited);
        REQUIRE( isNear(waited, 3 * framesPerBeat / 4 - 200) );
    }

    SECTION("Stop and start")
    {
        synth.sendPlaying(100, false);
        synth.sendPlaying(300, true);
        const int waited = synth.framesToBeat(500);
        CAPTURE(waited);
        REQUIRE( isNear(waited, framesPerBeat - (blockSize + 300)) );
    }
}

TEST_CASE("[Transport] A note sent with the start of the transport is on its beat", "[transport]")
{
    const int delay = GENERATE(0, 100, 300);
    CAPTURE(delay);
    Transport synth { "sync_beats=4" };
    synth.sendPlaying(0, false);
    synth.render();
    synth.sendPosition(delay, 1, 0.0);
    synth.sendPlaying(delay, true);
    REQUIRE( synth.framesToBeat(delay) == 0 );
}

TEST_CASE("[Transport] A synced LFO follows the events within a block", "[transport][modulation]")
{
    // The same events at a delay, or at the start of a block
    const auto play = [](bool split, bool withEvents) {
        constexpr int delay = 300;
        Transport synth { "lfo1_beats=0.05 lfo1_wave=1 lfo1_volume=6" };
        synth.noteOn(0, 60, 127);
        std::vector<float> output = synth.render();
        if (split) {
            const std::vector<float> start = synth.renderFrames(delay);
            output.insert(output.end(), start.begin(), start.end());
        }

        if (withEvents) {
            synth.sendTempo(split ? 0 : delay, 3 * tempo);
            synth.sendPosition(split ? 0 : delay, 1, 0.01);
        }

        const std::vector<float> end = synth.renderFrames(split ? blockSize - delay : blockSize);
        output.insert(output.end(), end.begin(), end.end());
        return output;
    };

    const std::vector<float> output = play(false, true);
    REQUIRE( api::maxDifference(output, play(true, true)) < 1e-3f );
    REQUIRE( api::maxDifference(output, play(false, false)) > 0.1f );
}

TEST_CASE("[Transport] A position which follows the last one is not a jump", "[transport][modulation]")
{
    // A jump of the position ends the smoothing of the controllers
    const auto play = [](bool withPosition, double beatOffset) {
        constexpr int delay = 300;
        Transport synth { "gain_cc20=-24 gain_smoothcc20=100" };
        synth.noteOn(0, 60, 127);
        synth.render();
        synth.cc(0, 20, 127);
        if (withPosition)
            synth.sendPosition(delay, 0, static_cast<double>(blockSize + delay) / framesPerBeat + beatOffset);

        return synth.render(2);
    };

    const std::vector<float> smoothed = play(false, 0.0);
    REQUIRE( api::maxDifference(play(true, 0.0), smoothed) == 0.0f );
    REQUIRE( api::maxDifference(play(true, 1.0), smoothed) > 0.1f );
}
