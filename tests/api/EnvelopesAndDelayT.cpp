// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// The time of a voice: when it starts, and when its envelope ends it

#include "ApiHelpers.h"
#include <cmath>
#include <string>
#include <vector>

TEST_CASE("[Envelope] ampeg_sustain = 0 puts the ampeg envelope in free-running mode, which kills the voice almost instantly in most cases", "[envelope]") // #380
{
    api::Synth synth;

    synth.load(R"(
        <region> key=60 sample=*sine ampeg_sustain=0
        <region> key=61 sample=*sine ampeg_sustain=0 ampeg_attack=0.1 ampeg_decay=0.1
    )");

    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOn(0, 61, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    // Render a bit; this does not kill the voice
    for (unsigned i = 0; i < 5; ++i)
        synth.render();
    REQUIRE( synth.numVoices() == 1 );
    // Render about half a second
    for (unsigned i = 0; i < 100; ++i)
        synth.render();
    REQUIRE( synth.numVoices() == 0 );
}

TEST_CASE("[Envelope] Note on and off at the maximum delay", "[envelope]") // #1252
{
    api::Synth synth;
    synth.addTestFile("looped_flute.wav");
    synth.setSampleRate(12800);
    synth.setSamplesPerBlock(128);
    synth.load(R"(
        <region> loop_start=4 loop_end=124 ampeg_release=0.5 sample=looped_flute.wav
    )");
    synth.setNumVoices(128);
    synth.noteOn(127, 64, 64);
    CHECK(synth.numVoices() == 1);
    synth.noteOff(127, 64, 0);
    CHECK(synth.numVoices() == 1);
    // Render for a while
    synth.render(100);
    CHECK(synth.numVoices() == 0);
}

TEST_CASE("[Envelope] Note on and off with delay", "[envelope]") // #1252
{
    api::Synth synth;
    synth.addTestFile("looped_flute.wav");
    synth.setSampleRate(12800);
    synth.setSamplesPerBlock(128);
    synth.load(R"(
        <region> loop_start=4 loop_end=124 ampeg_release=0.5 sample=looped_flute.wav
    )");
    synth.setNumVoices(128);

    for (int i = 0; i < 127; ++i) {
        synth.noteOn(i, i, 64);
        synth.noteOff(i+1, i, 0);
    }
    CHECK(synth.numVoices() == 127);
    // Render for a while
    synth.render(100);
    CHECK(synth.numVoices() == 0);
}

TEST_CASE("[Envelope] Releasing before the EG started smoothing (initial delay) kills the voice", "[envelope]") // 68bf0b13
{
    api::Synth synth;
    synth.setNumVoices(1);
    synth.load("<region> ampeg_delay=0.005 ampeg_release=1 sample=*noise");
    synth.noteOn(0, 60, 63);
    synth.noteOff(100, 60, 63);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOn(200, 60, 63);
    synth.noteOff(1000, 60, 63);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[Envelope] Releasing after the initial and normal mode does not trigger a fast release", "[envelope]") // d6c49ef8
{
    api::Synth synth;
    synth.setNumVoices(1);
    synth.load("<region> ampeg_delay=0.005 ampeg_release=1 sample=*noise");
    synth.noteOn(200, 60, 63);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    synth.noteOff(0, 60, 63);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[Envelope] Dynamic ampeg_delay still elapses and releases the note", "[envelope]") // #1338
{
    // With ampeg_dynamic=1 the delay phase must still count down; otherwise the
    // envelope never leaves the delay stage and the note can never release.
    api::Synth synth { R"(
        <region> sample=*sine ampeg_delay=0.5 ampeg_release=0.05 ampeg_dynamic=1
    )" };
    synth.noteOn(0, 60, 100);
    synth.renderSeconds(0.6f); // hold past the delay
    REQUIRE(synth.numVoices() == 1);
    synth.noteOff(0, 60, 0);
    synth.renderSeconds(1.0f);
    REQUIRE(synth.numVoices() == 0);
}

TEST_CASE("[Envelope] Dynamic ampeg_delay self-terminating note does not get stuck", "[envelope]") // #1338
{
    api::Synth synth { R"(
        <region> sample=*sine ampeg_delay=0.5 ampeg_sustain=0 ampeg_release=0.05 ampeg_dynamic=1
    )" };
    synth.noteOn(0, 60, 100);
    synth.renderSeconds(4.0f);
    REQUIRE(synth.numVoices() == 0);
}

TEST_CASE("[Envelope] An envelope without sustain kills the voice at its end, although nothing releases it", "[envelope]") // #66
{
    api::Synth synth;
    synth.setSamplesPerBlock(480); // 0.01 s
    synth.setNumVoices(1);
    const std::string envelope = " ampeg_attack=0.02 ampeg_decay=0.02 ampeg_release=0.1 ampeg_sustain=0";

    SECTION("Trigger=release")
    {
        synth.load(R"(
            <region> sample=*silence
            <region> trigger=release sample=*noise loop_mode=one_shot
        )" + envelope);
    }

    SECTION("Trigger=release_key")
    {
        synth.load("<region> trigger=release_key sample=*noise loop_mode=one_shot" + envelope);
    }

    SECTION("loop_mode=one_shot")
    {
        synth.load("<region> sample=*noise loop_mode=one_shot" + envelope);
    }

    synth.noteOn(0, 60, 63);
    synth.noteOff(10, 60, 63);
    synth.render(2); // Attack
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*noise" } );
    synth.render(3); // Decay, and the start of the release
    REQUIRE( synth.numPlayingVoices() == 0 );
    REQUIRE( synth.numVoices() == 1 );
    synth.render(10); // Release
    REQUIRE( synth.numVoices() == 0 );
}

TEST_CASE("[Envelope] Default ampeg_release", "[envelope]") // #437
{
    api::Synth synth { "<region> sample=*sine" };
    REQUIRE(synth.read<float>("/region0/ampeg_release") == 0.03f);
}

TEST_CASE("[Envelope] sync_beats and sync_offset postpone playback to the beat grid", "[envelope]") // #1411
{
    // Returns the first frame which is not silent after a note on beat 2
    const auto firstAudibleSample = [](const std::string& sfz, bool playing) {
        api::Synth synth;
        synth.setSamplesPerBlock(480);
        synth.load(sfz);
        sfizz_send_bpm_tempo(synth.get(), 0, 120); // 0.5 s per beat, 24000 samples per beat
        sfizz_send_time_signature(synth.get(), 0, 4, 4);
        sfizz_send_time_position(synth.get(), 0, 0, 2.0); // host position at beat 2
        sfizz_send_playback_state(synth.get(), 0, playing);
        synth.render(); // let the beat clock reach beat 2
        synth.noteOn(0, 60, 100);
        const auto output = synth.render(200);
        const auto first = std::find_if(output.begin(), output.end(), [](float x) { return std::abs(x) > 1e-4f; });
        REQUIRE(first != output.end());
        return static_cast<int>(first - output.begin());
    };

    // note-on lands at beat 2 + 480/24000; at 120 bpm one beat is 24000 samples
    constexpr int beat = 24000;
    constexpr int posOffset = 480;

    SECTION("No sync starts immediately")
    {
        const int first = firstAudibleSample("<region> sample=*sine", true);
        REQUIRE(first < 2 * 480);
    }

    SECTION("sync_beats=4 from beat ~2 waits until beat 4")
    {
        const int first = firstAudibleSample("<region> sample=*sine sync_beats=4", true);
        const int expected = (4 * beat) - (2 * beat + posOffset);
        REQUIRE(first >= expected - 480);
        REQUIRE(first <= expected + 480);
    }

    SECTION("sync_offset shifts the grid target")
    {
        const int first = firstAudibleSample("<region> sample=*sine sync_beats=4 sync_offset=1", true);
        const int expected = (5 * beat) - (2 * beat + posOffset);
        REQUIRE(first >= expected - 480);
        REQUIRE(first <= expected + 480);
    }

    SECTION("No sync when the transport is stopped")
    {
        const int first = firstAudibleSample("<region> sample=*sine sync_beats=4", false);
        REQUIRE(first < 2 * 480);
    }
}
