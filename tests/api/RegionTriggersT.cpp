// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <catch2/generators/catch_generators.hpp>
#include <algorithm>
#include <string>
#include <utility>
#include <vector>

using namespace api::literals;
using api::OSC;
using Voices = std::vector<api::Voice>;

TEST_CASE("[Triggers] sw_vel, basic", "[trigger][keyswitch]") // #650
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
    REQUIRE( synth.voices() == Voices { { "note_on", 60, 127 }, { "note_on", 62, 127 } } );
}

TEST_CASE("[Triggers] sw_vel, without sw_previous", "[trigger][keyswitch]") // #650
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
    REQUIRE( synth.voices() == Voices { { "note_on", 60, 127 }, { "note_on", 62, 127 } } );
}

TEST_CASE("[Triggers] sw_vel, with a note in between", "[trigger][keyswitch]") // #650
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
    REQUIRE( synth.voices() == Voices { { "note_on", 60, 127 }, { "note_on", 62, 63 }, { "note_on", 64, 63 } } );
}

TEST_CASE("[Triggers] sw_vel, with a note in between and sw_previous", "[trigger][keyswitch]") // #650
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
    REQUIRE( synth.voices() == Voices { { "note_on", 60, 127 }, { "note_on", 64, 63 } } );
}

TEST_CASE("[Triggers] sw_vel, consider the previous velocity for triggers", "[trigger][keyswitch][velocity]") // #650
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
        REQUIRE( synth.voices() == Voices { { "note_on", 60, 127 }, { "note_on", 62, 127 } } );
    }

    SECTION("Should not trigger") {
        synth.noteOn(0, 60, 10);
        synth.noteOn(10, 62, 127);
        synth.render();
        REQUIRE( synth.voices() == Voices { { "note_on", 60, 10 } } );
    }
}

TEST_CASE("[Triggers] Honor lorand/hirand on CC triggers", "[trigger][cc]") // #997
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

TEST_CASE("[Triggers] Offed voices with CC triggers do not activate release triggers", "[trigger][release][cc]") // #998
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

TEST_CASE("[Triggers] lotimer", "[trigger]") // #1186
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(480);
    synth.load(R"(
        <region> key=40 lotimer=0.1 sample=kick.wav loop_mode=one_shot
    )");

    // Advance time, t = 0.2s
    synth.render(20);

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
    synth.render(7);

    // t = 0.3s, retriggering OK
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav" });
    synth.noteOn(0, 40, 100);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav", "kick.wav" });
}

TEST_CASE("[Triggers] lotimer on CC", "[trigger][cc]") // #1186
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(480);
    synth.load(R"(
        <region> start_locc4=100 start_hicc4=100 lotimer=0.1 sample=kick.wav loop_mode=one_shot
    )");

    // Advance time, t = 0.2s
    synth.render(20);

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
    synth.render(7);

    // t = 0.3s, retriggering OK
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav" });
    synth.hdcc(0, 4, 100_norm);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav", "kick.wav" });
}

TEST_CASE("[Triggers] hitimer (with group)", "[trigger]") // #1186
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
    synth.render(10);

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
    synth.render(5);

    // t = 0.15s, still OK to trigger now
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav", "snare.wav" });
    synth.noteOn(0, 41, 100);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav", "kick.wav", "snare.wav" });

    // Advance time (it has to be 0.1s because playing the kick resets the timer)
    synth.render(10);
    
    // t = 0.25s, not triggering a new kick 
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav", "kick.wav", "snare.wav" });
    synth.noteOn(0, 41, 100);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "kick.wav", "kick.wav", "snare.wav" });
}

TEST_CASE("[Triggers] hitimer on release regions", "[trigger]") // #1343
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
    synth.render(5);
    synth.noteOff(0, 60, 100);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "*saw" });

    // Hold the note for 0.2s then release; outside hitimer so the release does not play
    synth.noteOn(0, 61, 100);
    synth.render(20);
    synth.noteOff(0, 61, 100);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "*saw" });
}

TEST_CASE("[Triggers] lotimer on release regions", "[trigger]") // #1343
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
    synth.render(5);
    synth.noteOff(0, 60, 100);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { });

    // Hold the note for 0.2s then release; within lotimer so the release plays
    synth.noteOn(0, 61, 100);
    synth.render(20);
    synth.noteOff(0, 61, 100);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "*square" });
}

TEST_CASE("[Triggers] Respect poly-aftertouch note values when triggering on cc130", "[trigger]") // #1188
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

TEST_CASE("[Triggers] Velocity crossfades constrain voice triggering", "[trigger][crossfade][velocity]") // #1339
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

TEST_CASE("[Triggers] Velocity crossfades and explicit lovel/hivel", "[trigger][crossfade][velocity]") // #1339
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

TEST_CASE("[Triggers] Degenerate velocity crossfade out does not clamp velocity range", "[trigger][crossfade][velocity]") // #1358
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

TEST_CASE("[Triggers] lotimer and hitimer apply to delayed sustain and sostenuto releases", "[trigger][sostenuto]") // #1358
{
    SECTION("Sustain pedal delayed release respects lotimer")
    {
        api::Synth synth;
        synth.setSampleRate(1000);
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
        synth.render(6);

        synth.cc(0, 64, 0);
        REQUIRE(synth.playingSamples() == std::vector<std::string> { "*saw" });
    }

    SECTION("Sostenuto pedal delayed release respects lotimer")
    {
        api::Synth synth;
        synth.setSampleRate(1000);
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
        synth.render(6);

        synth.cc(0, 66, 0);
        REQUIRE(synth.playingSamples() == std::vector<std::string> { "*saw" });
    }
}

namespace {

/// Whether an event starts a region
class Trigger {
public:
    explicit Trigger(const std::string& opcodes) { synth.load("<region> sample=*sine " + opcodes); }

    bool noteOn(int key, int velocity = 64)
    {
        return starts([&] { synth.noteOn(0, key, velocity); });
    }
    bool noteOff(int key)
    {
        return starts([&] { synth.noteOff(0, key, 64); });
    }
    bool cc(int number, int value)
    {
        return starts([&] { synth.cc(0, number, value); });
    }

private:
    template <class F>
    bool starts(F&& sendEvent)
    {
        synth.allSoundOff();
        synth.render();
        REQUIRE( synth.numVoices() == 0 );
        sendEvent();
        synth.render();
        return synth.numVoices() == 1;
    }

    api::Synth synth;
};

} // namespace

TEST_CASE("[Triggers] Keys and velocities", "[trigger]") // 31c8c1b6
{
    SECTION("key")
    {
        Trigger region { "key=40" };
        CHECK( region.noteOn(40) );
        CHECK_FALSE( region.noteOff(40) );
        CHECK_FALSE( region.noteOn(41) );
        CHECK_FALSE( region.cc(63, 64) );
    }

    SECTION("lokey and hikey")
    {
        Trigger region { "lokey=40 hikey=42" };
        CHECK_FALSE( region.noteOn(39) );
        CHECK( region.noteOn(40) );
        CHECK_FALSE( region.noteOff(40) );
        CHECK( region.noteOn(41) );
        CHECK( region.noteOn(42) );
        CHECK_FALSE( region.noteOn(43) );
        CHECK_FALSE( region.noteOff(42) );
    }

    SECTION("Release triggers")
    {
        for (const char* trigger : { "trigger=release", "trigger=release_key" }) {
            CAPTURE( trigger );
            Trigger region { std::string("key=40 rt_dead=on ") + trigger };
            CHECK_FALSE( region.noteOn(40) );
            CHECK( region.noteOff(40) );
            CHECK_FALSE( region.noteOn(41) );
            CHECK_FALSE( region.noteOff(41) );
            CHECK_FALSE( region.cc(63, 64) );
        }
    }

    SECTION("lovel and hivel")
    {
        Trigger region { "key=40 lovel=60 hivel=70" };
        CHECK( region.noteOn(40, 64) );
        CHECK( region.noteOn(40, 60) );
        CHECK( region.noteOn(40, 70) );
        CHECK_FALSE( region.noteOn(40, 71) );
        CHECK_FALSE( region.noteOn(40, 59) );
    }

    SECTION("Disable key trigger")
    {
        CHECK_FALSE( Trigger("key=40 hikey=-1").noteOn(40) );
        CHECK( Trigger("key=40 hikey=-1 hikey=40").noteOn(40) );
        CHECK_FALSE( Trigger("key=40 key=-1").noteOn(40) );
        CHECK( Trigger("key=40 key=-1 key=40").noteOn(40) );
    }
}

TEST_CASE("[Triggers] Controllers", "[trigger][cc]") // 31c8c1b6
{
    SECTION("on_loccN, on_hiccN")
    {
        for (const char* opcodes : { "on_locc47=64 on_hicc47=68", "on_locc47=64 on_hicc47=68 hikey=-1" }) {
            CAPTURE( opcodes );
            Trigger region { opcodes };
            CHECK_FALSE( region.cc(47, 63) );
            for (int value = 64; value <= 68; ++value)
                CHECK( region.cc(47, value) );

            CHECK_FALSE( region.cc(47, 69) );
            CHECK_FALSE( region.cc(40, 64) );
        }
    }

    SECTION("They do not disable the keys")
    {
        Trigger region { "on_locc1=127 on_hicc1=127" };
        CHECK_FALSE( region.cc(1, 126) );
        CHECK_FALSE( region.cc(2, 127) );
        CHECK( region.cc(1, 127) );
        CHECK( region.noteOn(64) );
    }

    SECTION("But key=-1 and hikey=-1 do")
    {
        for (const char* opcode : { "key=-1", "hikey=-1" }) {
            CAPTURE( opcode );
            Trigger region { std::string("on_locc1=127 on_hicc1=127 ") + opcode };
            CHECK_FALSE( region.cc(1, 126) );
            CHECK_FALSE( region.cc(2, 127) );
            CHECK( region.cc(1, 127) );
            CHECK_FALSE( region.noteOn(64) );
        }
    }
}

TEST_CASE("[Triggers] First and legato notes", "[trigger]") // 31c8c1b6
{
    const auto starts = [](const std::string& opcodes) {
        Trigger region { "lokey=40 hikey=50 " + opcodes };
        std::vector<bool> started { region.noteOn(40), region.noteOn(41) };
        region.noteOff(40);
        region.noteOff(41);
        started.push_back(region.noteOn(42));
        return started;
    };
    REQUIRE( starts("trigger=first") == std::vector<bool> { true, false, true } );
    REQUIRE( starts("trigger=legato") == std::vector<bool> { false, true, false } );
}

TEST_CASE("[Triggers] First and legato notes after a key struck twice", "[trigger]") // #1503
{
    using Samples = std::vector<std::string>;
    const bool releasesOldest = GENERATE(false, true);
    CAPTURE( releasesOldest );
    api::Synth synth { R"(
        <global> key=62 ampeg_release=0.01
        <region> trigger=first sample=*sine
        <region> trigger=legato sample=*saw
        <region> locc134=127 hicc134=127 sample=*triangle
    )" };
    synth.setOption("/note_off_releases_oldest", releasesOldest);
    const auto starts = [&synth]() {
        synth.noteOn(0, 62, 100);
        synth.render();
        const Samples samples = synth.playingSamples();
        synth.noteOff(0, 62);
        synth.settle();
        return samples;
    };
    const Samples first { "*sine" };
    const Samples legato { "*saw", "*triangle" };
    REQUIRE( starts() == first );

    synth.noteOn(0, 60, 100);
    synth.noteOn(1, 60, 100);
    REQUIRE( starts() == legato );

    // This releases both notes, or only the first one
    synth.noteOff(0, 60);
    REQUIRE( starts() == (releasesOldest ? legato : first) );
    synth.noteOff(0, 60);
    REQUIRE( starts() == first );
}

TEST_CASE("[Triggers] Releases with the sustain pedal", "[trigger][release][sustain]") // #555
{
    // A silent attack, for the releases to have something to end
    const std::string attack { "<region> sample=*silence " };
    const auto released = [](api::Synth& synth) {
        std::vector<api::Voice> voices;
        for (const api::Voice& voice : synth.voices()) {
            if (voice.trigger == "note_off")
                voices.push_back(voice);
        }
        return voices;
    };
    using Voices = std::vector<api::Voice>;
    const std::string trigger = GENERATE("release", "release_key");
    CAPTURE( trigger );
    api::Synth synth { attack + "<region> lokey=63 hikey=65 sample=*sine trigger=" + trigger };

    SECTION("Up")
    {
        synth.cc(0, 64, 0);
        synth.noteOn(0, 63, 64);
        REQUIRE( released(synth).empty() );
        synth.noteOff(0, 63, 0);
        REQUIRE( released(synth).size() == 1 );
    }

    SECTION("Down")
    {
        synth.cc(0, 64, 127);
        synth.noteOn(0, 63, 64);
        synth.noteOn(0, 64, 80);
        synth.noteOn(0, 66, 80); // Outside
        for (int key : { 63, 64, 66 })
            synth.noteOff(0, key, 10);

        if (trigger == "release") {
            REQUIRE( released(synth).empty() );
            synth.cc(0, 64, 0);
        }

        // With the velocities of the note ons
        REQUIRE( released(synth) == Voices { { "note_off", 63, 64 }, { "note_off", 64, 80 } } );
    }
}

TEST_CASE("[Triggers] Enharmonic note names", "[trigger]") // #1437
{
    const std::vector<std::pair<std::string, int>> names {
        { "b#4", 72 }, { "c5", 72 }, { "e#4", 65 }, { "cb4", 59 }, { "b3", 59 }, { "fb4", 64 }, { "e4", 64 }
    };
    for (const auto& name : names) {
        CAPTURE( name.first );
        api::Synth synth { "<region> sample=*sine lokey=" + name.first
            + " <region> sample=*sine hikey=" + name.first
            + " <region> sample=*sine pitch_keycenter=" + name.first };
        REQUIRE( synth.readAll<int32_t>("/region0/key_range") == std::vector<int32_t> { name.second, 127 } );
        REQUIRE( synth.readAll<int32_t>("/region1/key_range") == std::vector<int32_t> { 0, name.second } );
        REQUIRE( synth.read<OSC>("/region1/trigger_on_note") == OSC::True );
        REQUIRE( synth.read<int32_t>("/region2/pitch_keycenter") == name.second );
    }
}

TEST_CASE("[Triggers] Note name parse failures", "[trigger]") // #1437
{
    for (const char* opcode : { "lokey", "hikey", "key", "pitch_keycenter", "amp_keycenter", "sw_down",
             "xfin_lokey", "fil1_keycenter", "eq1_keycenter" }) {
        CAPTURE( opcode );
        api::Synth synth;
        synth.log();
        synth.load(std::string("<region> sample=*sine ") + opcode + "=bogus");
        const std::vector<api::LogLine> log = synth.log();
        REQUIRE( std::any_of(log.begin(), log.end(), [&](const api::LogLine& line) {
            return line.level == SFIZZ_LOG_WARNING && line.text.find(opcode) != std::string::npos;
        }) );
    }

    // But the number which means none is no failure
    api::Synth synth;
    synth.log();
    synth.load("<region> sample=*sine lokey=-1 <region> sample=*sine hikey=-1 <region> sample=*sine key=-1");
    for (const api::LogLine& line : synth.log())
        CHECK( line.level != SFIZZ_LOG_WARNING );

    REQUIRE( synth.readAll<int32_t>("/region0/key_range") == std::vector<int32_t> { 0, 127 } );
    REQUIRE( synth.read<OSC>("/region1/trigger_on_note") == OSC::False );
    REQUIRE( synth.read<OSC>("/region2/trigger_on_note") == OSC::False );
}
