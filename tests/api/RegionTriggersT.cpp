// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <string>
#include <vector>

using namespace api::literals;
using api::OSC;

TEST_CASE("[Triggers] sw_vel, basic") // #650
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    synth.addTestFile("snare.wav");
    synth.load(R"(
        <region> key=60 sample=kick.wav
        <region> key=62 sw_previous=60 sw_vel=previous sample=snare.wav
    )");
    synth.noteOn(0, 60, 127);
    synth.noteOn(10, 62, 10);
    synth.render();
    REQUIRE( synth.read<int32_t>("/num_active_voices") == 2 );
    REQUIRE( synth.read<float>("/voice0/trigger_value") == 1.0f );
    REQUIRE( synth.read<float>("/voice1/trigger_value") == 1.0f );
}

TEST_CASE("[Triggers] sw_vel, without sw_previous") // #650
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    synth.addTestFile("snare.wav");
    synth.load(R"(
        <region> key=60 sample=kick.wav
        <region> key=62 sw_vel=previous sample=snare.wav
    )");
    synth.noteOn(0, 60, 127);
    synth.noteOn(10, 62, 10);
    synth.render();
    REQUIRE( synth.read<int32_t>("/num_active_voices") == 2 );
    REQUIRE( synth.read<float>("/voice0/trigger_value") == 1.0f );
    REQUIRE( synth.read<float>("/voice1/trigger_value") == 1.0f );
}

TEST_CASE("[Triggers] sw_vel, with a note in between") // #650
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    synth.addTestFile("snare.wav");
    synth.addTestFile("closedhat.wav");
    synth.load(R"(
        <region> key=60 sample=kick.wav
        <region> key=62 sw_vel=previous sample=snare.wav
        <region> key=64 sample=closedhat.wav
    )");
    synth.noteOn(0, 60, 127);
    synth.noteOn(5, 64, 63);
    synth.noteOn(10, 62, 10);
    synth.render();
    REQUIRE( synth.read<int32_t>("/num_active_voices") == 3 );
    REQUIRE( synth.read<float>("/voice0/trigger_value") == 1.0f );
    REQUIRE( synth.read<float>("/voice1/trigger_value") == Approx(0.496063f) );
    REQUIRE( synth.read<float>("/voice2/trigger_value") == Approx(0.496063f) );
}

TEST_CASE("[Triggers] sw_vel, with a note in between and sw_previous") // #650
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    synth.addTestFile("snare.wav");
    synth.addTestFile("closedhat.wav");
    synth.load(R"(
        <region> key=60 sample=kick.wav
        <region> key=62 sw_previous=60 sw_vel=previous sample=snare.wav
        <region> key=64 sample=closedhat.wav
    )");
    synth.noteOn(0, 60, 127);
    synth.noteOn(5, 64, 63);
    synth.noteOn(10, 62, 10);
    synth.render();
    REQUIRE( synth.read<int32_t>("/num_active_voices") == 2 );
    REQUIRE( synth.read<float>("/voice0/trigger_value") == 1.0f );
    REQUIRE( synth.read<float>("/voice1/trigger_value") == Approx(0.496063f) );
}

TEST_CASE("[Triggers] sw_vel, consider the previous velocity for triggers") // #650
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    synth.addTestFile("snare.wav");
    synth.load(R"(
        <region> key=60 sample=kick.wav
        <region> key=62 sw_previous=60 sw_vel=previous sample=snare.wav lovel=63
    )");

    SECTION("Should trigger") {
        synth.noteOn(0, 60, 127);
        synth.noteOn(10, 62, 10);
        synth.render();
        REQUIRE( synth.read<int32_t>("/num_active_voices") == 2 );
        REQUIRE( synth.read<float>("/voice0/trigger_value") == 1.0f );
        REQUIRE( synth.read<float>("/voice1/trigger_value") == 1.0f );
    }

    SECTION("Should not trigger") {
        synth.noteOn(0, 60, 10);
        synth.noteOn(10, 62, 127);
        synth.render();
        REQUIRE( synth.read<int32_t>("/num_active_voices") == 1 );
        REQUIRE( synth.read<float>("/voice0/trigger_value") == Approx(0.0787402f) );
        REQUIRE( !synth.replied("/voice1/trigger_value") );
    }
}

TEST_CASE("[Triggers] Honor lorand/hirand on CC triggers") // #997
{
    api::Synth synth;
    synth.load(R"(
        <region> sample=*sine hikey=-1 start_locc64=63 start_hicc64=127 lorand=0 hirand=0.5
        <region> sample=*saw hikey=-1 start_locc64=63 start_hicc64=127 lorand=0.5 hirand=1
    )");

    synth.hdcc(0, 64, 10_norm);
    REQUIRE(synth.numPlayingVoices() == 0);
    synth.hdcc(0, 64, 100_norm);
    REQUIRE(synth.numPlayingVoices() == 1);
}

TEST_CASE("[Triggers] Offed voices with CC triggers do not activate release triggers") // #998
{
    api::Synth synth;
    synth.load(R"(
        <region> sample=*sine hikey=-1 start_locc64=63 start_hicc64=127 group=1 off_by=2
        <region> sample=*saw hikey=-1 start_locc64=0 start_hicc64=62 group=2
        <region> sample=*noise trigger=release_key
    )");

    synth.hdcc(0, 64, 100_norm);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "*sine" });
    synth.hdcc(10, 64, 10_norm);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "*saw" });
}

TEST_CASE("[Triggers] lotimer") // #1186
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(480);
    synth.load(R"(
        <region> key=40 lotimer=0.1 sample=kick.wav loop_mode=one_shot
    )");

    // Advance time, t = 0.2s
    for (int i = 0; i < 20; ++i)
        synth.render();

    synth.noteOn(0, 40, 100);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav" });

    // Advance time by 0.02s and send a note off
    synth.render();
    synth.noteOff(0, 40, 100);
    synth.render();

    // t = 0.22s, not allowed to retrigger
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav" });
    synth.noteOn(0, 40, 100);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav" });

    // Advance time by 0.08s and send a note off
    synth.render();
    synth.noteOff(0, 40, 100);
    for (int i = 0; i < 7; ++i)
        synth.render();

    // t = 0.3s, retriggering OK
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav" });
    synth.noteOn(0, 40, 100);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav", "kick.wav" });
}

TEST_CASE("[Triggers] lotimer on CC") // #1186
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(480);
    synth.load(R"(
        <region> start_locc4=100 start_hicc4=100 lotimer=0.1 sample=kick.wav loop_mode=one_shot
    )");

    // Advance time, t = 0.2s
    for (int i = 0; i < 20; ++i)
        synth.render();

    REQUIRE(synth.playingSamples() == std::vector<std::string> { });
    synth.hdcc(0, 4, 100_norm);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav" });

    // Advance time by 0.02s and reset CC
    synth.render();
    synth.hdcc(0, 4, 0);
    synth.render();

    // t = 0.22s, not allowed to retrigger
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav" });
    synth.hdcc(0, 4, 100_norm);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav" });

    // Advance time by 0.08s and reset CC
    synth.render();
    synth.hdcc(0, 4, 0);
    for (int i = 0; i < 7; ++i)
        synth.render();

    // t = 0.3s, retriggering OK
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav" });
    synth.hdcc(0, 4, 100_norm);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav", "kick.wav" });
}

TEST_CASE("[Triggers] hitimer (with group)") // #1186
{
    api::Synth synth;
    synth.addTestFile("snare.wav");
    synth.addTestFile("kick.wav");
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(480);
    synth.load(R"(
        <region> group=1 key=40 sample=snare.wav loop_mode=one_shot
        <region> group=1 key=41 hitimer=0.1 sample=kick.wav loop_mode=one_shot
    )");

    // Advance time to 0.1s
    for (int i = 0; i < 10; ++i)
        synth.render();

    // Not triggering before snare
    synth.noteOn(0, 41, 100);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { });
    synth.noteOn(0, 40, 100);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "snare.wav" });

    // OK to trigger now
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "snare.wav" });
    synth.noteOn(0, 41, 100);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav", "snare.wav" });

    // Advance time
    for (int i = 0; i < 5; ++i)
        synth.render();

    // t = 0.15s, still OK to trigger now
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav", "snare.wav" });
    synth.noteOn(0, 41, 100);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav", "kick.wav", "snare.wav" });

    // Advance time (it has to be 0.1s because playing the kick resets the timer)
    for (int i = 0; i < 10; ++i)
        synth.render();
    
    // t = 0.25s, not triggering a new kick 
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav", "kick.wav", "snare.wav" });
    synth.noteOn(0, 41, 100);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav", "kick.wav", "snare.wav" });
}

TEST_CASE("[Triggers] hitimer on release regions") // #1343
{
    api::Synth synth;
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(480);
    synth.load(R"(
        <region> group=1 key=60 sample=*sine
        <region> group=1 key=60 sample=*saw trigger=release hitimer=0.1
        <region> group=2 key=61 sample=*sine
        <region> group=2 key=61 sample=*square trigger=release hitimer=0.1
    )");

    // Hold the note for 0.05s then release; within hitimer so the release plays
    synth.noteOn(0, 60, 100);
    for (int i = 0; i < 5; ++i)
        synth.render();
    synth.noteOff(0, 60, 100);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "*saw" });

    // Hold the note for 0.2s then release; outside hitimer so the release does not play
    synth.noteOn(0, 61, 100);
    for (int i = 0; i < 20; ++i)
        synth.render();
    synth.noteOff(0, 61, 100);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "*saw" });
}

TEST_CASE("[Triggers] lotimer on release regions") // #1343
{
    api::Synth synth;
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(480);
    synth.load(R"(
        <region> group=1 key=60 sample=*sine
        <region> group=1 key=60 sample=*saw trigger=release lotimer=0.1
        <region> group=2 key=61 sample=*sine
        <region> group=2 key=61 sample=*square trigger=release lotimer=0.1
    )");

    // Hold the note for 0.05s then release; below lotimer so the release does not play
    synth.noteOn(0, 60, 100);
    for (int i = 0; i < 5; ++i)
        synth.render();
    synth.noteOff(0, 60, 100);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { });

    // Hold the note for 0.2s then release; within lotimer so the release plays
    synth.noteOn(0, 61, 100);
    for (int i = 0; i < 20; ++i)
        synth.render();
    synth.noteOff(0, 61, 100);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "*square" });
}

TEST_CASE("[Triggers] Respect poly-aftertouch note values when triggering on cc130") // #1188
{
    api::Synth synth;
    synth.load(R"(
        <region> key=55 on_locc130=127 on_hicc130=127 sample=*saw
        <region> key=57 on_locc130=127 on_hicc130=127 sample=*sine
    )");

    synth.polyAftertouch(0, 54, 127);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { });
    synth.polyAftertouch(0, 56, 127);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { });
    synth.polyAftertouch(0, 58, 127);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { });
    synth.polyAftertouch(0, 55, 127);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "*saw" });
    synth.polyAftertouch(10, 57, 127);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "*saw", "*sine" });
}

TEST_CASE("[Triggers] Velocity crossfades constrain voice triggering") // #1339
{
    api::Synth synth;
    synth.load(R"(
        <region> sample=*sine xfin_lovel=25 xfin_hivel=60 xfout_lovel=61 xfout_hivel=84
    )");

    synth.noteOn(0, 60, 10);
    REQUIRE(synth.numPlayingVoices() == 0);
    synth.noteOn(0, 60, 25);
    REQUIRE(synth.numPlayingVoices() == 1);
    synth.noteOn(0, 60, 84);
    REQUIRE(synth.numPlayingVoices() == 2);
    synth.noteOn(0, 60, 85);
    REQUIRE(synth.numPlayingVoices() == 2);
    synth.noteOn(0, 60, 127);
    REQUIRE(synth.numPlayingVoices() == 2);
}

TEST_CASE("[Triggers] Velocity crossfades and explicit lovel/hivel") // #1339
{
    api::Synth synth;
    synth.load(R"(
        <region> sample=*sine xfin_lovel=25 xfin_hivel=60 xfout_lovel=61 xfout_hivel=84 lovel=40 hivel=70
    )");

    synth.noteOn(0, 60, 30);
    REQUIRE(synth.numPlayingVoices() == 0);
    synth.noteOn(0, 60, 40);
    REQUIRE(synth.numPlayingVoices() == 1);
    synth.noteOn(0, 60, 70);
    REQUIRE(synth.numPlayingVoices() == 2);
    synth.noteOn(0, 60, 80);
    REQUIRE(synth.numPlayingVoices() == 2);
}

TEST_CASE("[Triggers] Degenerate velocity crossfade out does not clamp velocity range") // #1358
{
    SECTION("xfout_lovel >= xfout_hivel")
    {
        api::Synth synth;
        synth.loadAs("sw_vel_degen.sfz", R"(
            <region> sample=*sine xfout_lovel=80 xfout_hivel=60
        )");
        synth.noteOn(0, 60, 100);
        REQUIRE(synth.numPlayingVoices() == 1);
    }

    SECTION("lone xfout_hivel with default xfout_lovel=127")
    {
        api::Synth synth;
        synth.loadAs("sw_vel_lone_hi.sfz", R"(
            <region> sample=*sine xfout_hivel=60
        )");
        synth.noteOn(0, 60, 100);
        REQUIRE(synth.numPlayingVoices() == 1);
    }
}

TEST_CASE("[Triggers] lotimer and hitimer apply to delayed sustain and sostenuto releases") // #1358
{
    SECTION("Sustain pedal delayed release respects lotimer")
    {
        api::Synth synth;
        synth.setSampleRate(1000.0f);
        synth.setSamplesPerBlock(100);
        synth.loadAs("sustain_timer.sfz", R"(
            <region> sample=*sine key=60 trigger=attack
            <region> sample=*saw key=60 trigger=release lotimer=0.5 rt_dead=on
        )");

        // Press sustain, play & release note, then release sustain at t=0.2s (< lotimer 0.5s)
        synth.cc(0, 64, 127);
        synth.noteOn(0, 60, 100);
        synth.render(); // 0.1s
        synth.noteOff(0, 60, 0);
        synth.render(); // 0.2s
        synth.cc(0, 64, 0);
        REQUIRE(synth.playingSamples().empty());

        // Repeat with sustain released after t=0.6s (>= lotimer 0.5s)
        synth.cc(0, 64, 127);
        synth.noteOn(0, 60, 100);
        synth.render();
        synth.noteOff(0, 60, 0);
        for (int i = 0; i < 6; ++i)
            synth.render();

        synth.cc(0, 64, 0);
        REQUIRE(synth.playingSamples() == std::vector<std::string> { "*saw" });
    }

    SECTION("Sostenuto pedal delayed release respects lotimer")
    {
        api::Synth synth;
        synth.setSampleRate(1000.0f);
        synth.setSamplesPerBlock(100);
        synth.loadAs("sostenuto_timer.sfz", R"(
            <region> sample=*sine key=60 trigger=attack
            <region> sample=*saw key=60 trigger=release lotimer=0.5 rt_dead=on
        )");

        // Play note, hold sostenuto, release note, release sostenuto at t=0.2s (< 0.5s)
        synth.noteOn(0, 60, 100);
        synth.cc(0, 66, 127);
        synth.render();
        synth.noteOff(0, 60, 0);
        synth.render();
        synth.cc(0, 66, 0);
        REQUIRE(synth.playingSamples().empty());

        // Repeat with sostenuto held past lotimer
        synth.noteOn(0, 60, 100);
        synth.cc(0, 66, 127);
        synth.render();
        synth.noteOff(0, 60, 0);
        for (int i = 0; i < 6; ++i)
            synth.render();

        synth.cc(0, 66, 0);
        REQUIRE(synth.playingSamples() == std::vector<std::string> { "*saw" });
    }
}
