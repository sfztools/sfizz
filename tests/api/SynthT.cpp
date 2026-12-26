// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using namespace api::literals;
using api::OSC;

TEST_CASE("[Synth] All notes offs/all sounds off") // 8e39ffc1
{
    api::Synth synth;
    synth.setNumVoices(8);
    synth.load(R"(
        <region> key=60 sample=*noise
        <region> key=62 sample=*noise
    )");
    synth.noteOn(0, 60, 63);
    synth.noteOn(0, 62, 63);
    synth.render();
    REQUIRE( synth.numVoices() == 2 );
    synth.cc(0, 120, 63);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );

    synth.noteOn(0, 62, 63);
    synth.noteOn(0, 60, 63);
    synth.render();
    REQUIRE( synth.numVoices() == 2 );
    synth.cc(0, 123, 63);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
}

TEST_CASE("[Synth] Release (basic behavior with sample)") // #414
{
    api::Synth synth;
    synth.addTestFile("closedhat.wav");
    synth.setSamplesPerBlock(4096);
    synth.load(R"(
        <region> key=62 sample=*sine
        <region> key=62 sample=closedhat.wav trigger=release_key
    )");
    synth.noteOn(0, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "closedhat.wav" } );
}

TEST_CASE("[Synth] Release key (basic behavior with sample)") // #414
{
    api::Synth synth;
    synth.addTestFile("closedhat.wav");
    synth.load(R"(
        <region> key=62 sample=closedhat.wav trigger=release_key
    )");
    synth.noteOn(0, 62, 85);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "closedhat.wav" } );
}

TEST_CASE("[Synth] Release key (pedal)") // #414
{
    api::Synth synth;
    synth.load(R"(
        <region> key=62 sample=*sine trigger=release_key
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 64, 127);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
}

TEST_CASE("[Synth] Release") // #298
{
    api::Synth synth;
    synth.load(R"(
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 64, 127);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    synth.cc(0, 64, 0);
    synth.render();
    REQUIRE( synth.numVoices() == 2 );
}

TEST_CASE("[Synth] Release (pedal was already down)") // #324
{
    api::Synth synth;
    synth.load(R"(
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
    )");
    synth.cc(0, 64, 127);
    synth.noteOn(0, 62, 85);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    synth.cc(0, 64, 0);
    synth.render();
    REQUIRE( synth.numVoices() == 2 );
}

TEST_CASE("[Synth] Release samples don't play unless there is another playing region that matches") // #324
{
    api::Synth synth;
    synth.load(R"(
        <region> key=62 sample=*sine trigger=release
    )");
    synth.noteOn(0, 62, 85);
    synth.noteOff(0, 62, 0);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.cc(0, 64, 127);
    synth.noteOn(0, 62, 85);
    synth.noteOff(0, 62, 0);
    synth.cc(0, 64, 0);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
}

TEST_CASE("[Synth] Release key (Different sustain CC)") // #298
{
    api::Synth synth;
    synth.load(R"(
        <global> sustain_cc=54
        <region> key=62 sample=*sine trigger=release_key
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 54, 127);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[Synth] Release (Different sustain CC)") // #298
{
    api::Synth synth;
    synth.load(R"(
        <global> sustain_cc=54
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 54, 127);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    synth.cc(0, 54, 0);
    synth.render();
    REQUIRE( synth.numVoices() == 2 );
}

TEST_CASE("[Synth] Release (don't check sustain)") // #739
{
    api::Synth synth;
    synth.load(R"(
        <global>sustain_cc=54 sustain_sw=off
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 54, 127);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
}

TEST_CASE("[Synth] Release key (Different sostenuto CC)") // #739
{
    api::Synth synth;
    synth.load(R"(
        <global> sostenuto_cc=54
        <region> key=62 sample=*sine trigger=release_key
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 54, 127);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[Synth] Release (don't check sostenuto)") // #739
{
    api::Synth synth;
    synth.load(R"(
        <global> sostenuto_cc=54 sostenuto_sw=off
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 54, 127);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
}

TEST_CASE("[Synth] Release (Different sostenuto CC)") // #739
{
    api::Synth synth;
    synth.load(R"(
        <global> sostenuto_cc=54
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
        <region> key=64 sample=*silence
        <region> key=64 sample=*sine trigger=release
    )");
    SECTION("One note with sostenuto")
    {
        synth.noteOn(0, 62, 85);
        synth.cc(1, 54, 127);
        synth.noteOff(2, 62, 85);
        synth.render();
        REQUIRE( synth.numVoices() == 1 );
        synth.cc(3, 54, 0);
        synth.render();
        REQUIRE( synth.numVoices() == 2 );
    }
    SECTION("Two notes, only one with sostenuto")
    {
        synth.noteOn(0, 62, 85);
        synth.cc(1, 54, 127);
        synth.noteOn(2, 64, 85);
        synth.noteOff(3, 62, 85);
        synth.noteOff(3, 64, 85);
        synth.render();
        REQUIRE( synth.numVoices() == 3 );
        synth.cc(4, 54, 0);
        synth.render();
        REQUIRE( synth.numVoices() == 4 );
    }
}

TEST_CASE("[Synth] Release (sustain + sostenuto)") // #739
{
    api::Synth synth;
    synth.load(R"(
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
        <region> key=64 sample=*silence
        <region> key=64 sample=*sine trigger=release
    )");
    SECTION("Sustain up first")
    {
        synth.noteOn(0, 62, 85);
        synth.cc(1, 66, 127);
        synth.cc(1, 64, 127);
        synth.noteOff(2, 62, 85);
        synth.render();
        REQUIRE( synth.numVoices() == 1 );
        synth.cc(3, 64, 0);
        synth.render();
        REQUIRE( synth.numVoices() == 1 );
        synth.cc(4, 66, 0);
        synth.render();
        REQUIRE( synth.numVoices() == 2 );
    }
    SECTION("Sostenuto up first")
    {
        synth.noteOn(0, 62, 85);
        synth.cc(1, 66, 127);
        synth.cc(1, 64, 127);
        synth.noteOff(2, 62, 85);
        synth.render();
        REQUIRE( synth.numVoices() == 1 );
        synth.cc(3, 66, 0);
        synth.render();
        REQUIRE( synth.numVoices() == 1 );
        synth.cc(4, 64, 0);
        synth.render();
        REQUIRE( synth.numVoices() == 2 );
    }
}

TEST_CASE("[Synth] One shot regions with sustain + sostenuto") // #778
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    synth.load(R"(
        <region> key=60 sample=kick.wav loop_mode=one_shot
    )");
    SECTION("Sustain")
    {
        synth.noteOn(0, 60, 85);
        synth.cc(1, 64, 127);
        synth.noteOff(2, 60, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
        synth.cc(1, 64, 0);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
    }
    SECTION("Sostenuto")
    {
        synth.noteOn(0, 60, 85);
        synth.cc(1, 66, 127);
        synth.noteOff(2, 60, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
        synth.cc(1, 66, 0);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
    }
    SECTION("Sostenuto up first")
    {
        synth.noteOn(0, 60, 85);
        synth.cc(1, 66, 127);
        synth.cc(1, 64, 127);
        synth.noteOff(2, 60, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
        synth.cc(3, 66, 0);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
        synth.cc(4, 64, 0);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
    }
}

TEST_CASE("[Synth] Sustain threshold default") // #327
{
    api::Synth synth;
    synth.load(R"(
        <region> key=62 sample=*sine trigger=release
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 64, 1);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
}

TEST_CASE("[Synth] Sustain threshold") // #327
{
    api::Synth synth;
    synth.load(R"(
        <global> sustain_lo=63
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 64, 1);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
    synth.noteOn(0, 62, 85);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine", "*sine" } );
    synth.noteOn(0, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*silence", "*sine", "*sine" } );
    synth.cc(0, 64, 64);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*silence", "*sine", "*sine" } );
}

TEST_CASE("[Synth] Sustain") // #739
{
    api::Synth synth;
    synth.load(R"(
        <region> sample=*sine
    )");

    SECTION("1 note")
    {
        synth.noteOn(0, 62, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
        synth.cc(1, 64, 1);
        synth.noteOff(2, 62, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
        synth.cc(3, 64, 0);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 0 );
    }

    SECTION("2 notes")
    {
        synth.noteOn(0, 62, 85);
        synth.noteOn(0, 64, 85);
        synth.cc(1, 64, 1);
        synth.noteOff(2, 62, 85);
        synth.noteOff(2, 64, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 2 );
        synth.cc(3, 64, 0);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 0 );
    }

    SECTION("1 note after the pedal is depressed")
    {
        synth.cc(0, 64, 1);
        synth.noteOn(1, 62, 85);
        synth.noteOff(2, 62, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
        synth.cc(3, 64, 0);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 0 );
    }

    SECTION("2 notes, 1 after the pedal is depressed")
    {
        synth.noteOn(0, 62, 85);
        synth.cc(1, 64, 1);
        synth.noteOn(2, 64, 85);
        synth.noteOff(3, 62, 85);
        synth.noteOff(3, 64, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 2 );
        synth.cc(4, 64, 0);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 0 );
    }
}

TEST_CASE("[Synth] sw_default works at a global level") // #349
{
    api::Synth synth;
    synth.load(R"(
        <global> sw_default=36 sw_lokey=36 sw_hikey=39
        <region> sw_last=36 key=62 sample=*sine
        <region> sw_last=37 key=63 sample=*sine
    )");
    synth.noteOn(0, 63, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOn(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[Synth] sw_default works at a master level") // #349
{
    api::Synth synth;
    synth.load(R"(
        <master> sw_default=36 sw_lokey=36 sw_hikey=39
        <region> sw_last=36 key=62 sample=*sine
        <region> sw_last=37 key=63 sample=*sine
    )");
    synth.noteOn(0, 63, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOn(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[Synth] sw_default works at a group level") // #349
{
    api::Synth synth;
    synth.load(R"(
        <group> sw_default=36 sw_lokey=36 sw_hikey=39
        <region> sw_last=36 key=62 sample=*sine
        <region> sw_last=37 key=63 sample=*sine
    )");
    synth.noteOn(0, 63, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOn(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[Synth] Used CCs") // #351
{
    api::Synth synth;
    REQUIRE( synth.slots("/cc/slots").empty() );
    synth.load(R"(
        <global> amplitude_cc1=100
        <group> volume_oncc2=5
        <region> locc4=64 hicc67=32 pan_cc5=200 sample=*sine
        <region> width_cc98=200 sample=*sine
        <region> position_cc42=200 pitch_oncc56=200 sample=*sine
        <region> start_locc44=120 hikey=-1 sample=*sine
    )");
    REQUIRE( synth.usesCC(1) );
    REQUIRE( synth.usesCC(2) );
    REQUIRE( !synth.usesCC(3) );
    REQUIRE( synth.usesCC(4) );
    REQUIRE( synth.usesCC(5) );
    REQUIRE( !synth.usesCC(6) );
    REQUIRE( synth.usesCC(42) );
    REQUIRE( synth.usesCC(44) );
    REQUIRE( synth.usesCC(56) );
    REQUIRE( synth.usesCC(67) );
    REQUIRE( synth.usesCC(98) );
    REQUIRE( !synth.usesCC(127) );
}

TEST_CASE("[Synth] Used CCs EGs") // #351
{
    api::Synth synth;
    REQUIRE( synth.slots("/cc/slots").empty() );
    synth.load(R"(
        <region>
            ampeg_attack_oncc1=1
            ampeg_sustain_oncc2=2
            ampeg_start_oncc3=3
            ampeg_hold_oncc4=4
            ampeg_decay_oncc5=5
            ampeg_delay_oncc6=6
            ampeg_release_oncc7=7
            sample=*sine
        <region>
            pitcheg_attack_oncc11=11
            pitcheg_sustain_oncc12=12
            pitcheg_start_oncc13=13
            pitcheg_hold_oncc14=14
            pitcheg_decay_oncc15=15
            pitcheg_delay_oncc16=16
            pitcheg_release_oncc17=17
            sample=*sine
        <region>
            fileg_attack_oncc21=21
            fileg_sustain_oncc22=22
            fileg_start_oncc23=23
            fileg_hold_oncc24=24
            fileg_decay_oncc25=25
            fileg_delay_oncc26=26
            fileg_release_oncc27=27
            sample=*sine
    )");
    REQUIRE( synth.usesCC(1) );
    REQUIRE( synth.usesCC(2) );
    REQUIRE( synth.usesCC(3) );
    REQUIRE( synth.usesCC(4) );
    REQUIRE( synth.usesCC(5) );
    REQUIRE( synth.usesCC(6) );
    REQUIRE( synth.usesCC(7) );
    // FIXME: enable when supported
    // REQUIRE( !synth.usesCC(8) );
    // REQUIRE( synth.usesCC(11) );
    // REQUIRE( synth.usesCC(12) );
    // REQUIRE( synth.usesCC(13) );
    // REQUIRE( synth.usesCC(14) );
    // REQUIRE( synth.usesCC(15) );
    // REQUIRE( synth.usesCC(16) );
    // REQUIRE( synth.usesCC(17) );
    // REQUIRE( !synth.usesCC(18) );
    // REQUIRE( synth.usesCC(21) );
    // REQUIRE( synth.usesCC(22) );
    // REQUIRE( synth.usesCC(23) );
    // REQUIRE( synth.usesCC(24) );
    // REQUIRE( synth.usesCC(25) );
    // REQUIRE( synth.usesCC(26) );
    // REQUIRE( synth.usesCC(27) );
    // REQUIRE( !synth.usesCC(28) );
}

TEST_CASE("[Synth] Activate also on the sustain CC") // #377
{
    api::Synth synth;
    synth.load(R"(
        <region> locc64=64 key=53 sample=*sine
    )");
    synth.noteOn(0, 53, 127);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.cc(1, 64, 127);
    synth.noteOn(2, 53, 127);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[Synth] Trigger also on the sustain CC") // #377
{
    api::Synth synth;
    synth.load(R"(
        <region> on_locc64=64 sample=*sine
    )");
    synth.cc(0, 64, 127);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[Synth] locc/hicc on the key extended CC 133") // #1337
{
    api::Synth synth;
    synth.load(R"(
        <region> locc133=60 hicc133=127 sample=*sine
    )");
    synth.noteOn(0, 30, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOff(0, 30, 0);
    synth.render();
    synth.noteOn(0, 90, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[Synth] locc/hicc on the velocity extended CC 131") // #1337
{
    api::Synth synth;
    synth.load(R"(
        <region> locc131=64 hicc131=127 sample=*sine
    )");
    synth.noteOn(0, 60, 32);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOff(0, 60, 0);
    synth.render();
    synth.noteOn(0, 60, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[Synth] locc/hicc on both key and velocity extended CCs") // #1337
{
    api::Synth synth;
    synth.load(R"(
        <region> locc133=0 hicc133=59 locc131=64 hicc131=127 sample=*sine
        <region> locc133=60 hicc133=127 locc131=0 hicc131=63 sample=*sine
    )");
    synth.noteOn(0, 30, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    synth.noteOff(0, 30, 0);
    for (int i = 0; i < 10; ++i)
        synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOn(0, 90, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOff(0, 90, 0);
    for (int i = 0; i < 10; ++i)
        synth.render();
    synth.noteOn(0, 90, 32);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[Synth] locc/hicc on the note gate extended CC 134") // #1337
{
    api::Synth synth;
    synth.load(R"(
        <region> locc134=127 hicc134=127 sample=*sine
    )");
    synth.noteOn(0, 60, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOn(0, 62, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    synth.noteOff(0, 60, 0);
    synth.noteOff(0, 62, 0);
    for (int i = 0; i < 10; ++i)
        synth.render();
    synth.noteOn(0, 64, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
}

TEST_CASE("[Synth] locc/hicc on the alternate extended CC 137") // #1337
{
    api::Synth synth;
    synth.load(R"(
        <region> locc137=127 hicc137=127 sample=*sine
    )");
    // Alternate starts at 1, so the first note-on matches
    synth.noteOn(0, 60, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    synth.noteOff(0, 60, 0);
    for (int i = 0; i < 10; ++i)
        synth.render();
    // Second note-on toggles alternate to 0, region does not match
    synth.noteOn(0, 60, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOff(0, 60, 0);
    for (int i = 0; i < 10; ++i)
        synth.render();
    // Third note-on toggles alternate back to 1, region matches again
    synth.noteOn(0, 60, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[Synth] locc/hicc on the unipolar random extended CC 135 accepts any note") // #1337
{
    api::Synth synth;
    synth.load(R"(
        <region> locc135=0 hicc135=127 sample=*sine
    )");
    synth.noteOn(0, 60, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[Synth] extended CC conditions combine with regular CC conditions") // #1337
{
    api::Synth synth;
    synth.load(R"(
        <region> locc4=64 hicc4=127 locc133=60 hicc133=127 sample=*sine
    )");
    synth.noteOn(0, 90, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.cc(0, 4, 127);
    synth.noteOn(0, 90, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    synth.noteOff(0, 90, 0);
    for (int i = 0; i < 10; ++i)
        synth.render();
    synth.cc(0, 4, 0);
    synth.noteOn(0, 90, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
}

TEST_CASE("[Synth] end=-1 voices are immediately killed after triggering but they kill other voices") // #380
{
    api::Synth synth;

    synth.load(R"(
        <region> key=60 end=-1 sample=*sine
        <region> key=61 end=-1 sample=*silence
        <region> key=62 sample=*sine off_by=2
        <region> key=63 end=-1 sample=*saw group=2
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOn(0, 61, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOn(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(1, 63, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 0 );
}

TEST_CASE("[Synth] end=0 voices are immediately killed after triggering but they kill other voices") // #380
{
    api::Synth synth;

    synth.load(R"(
        <region> key=60 end=0 sample=*sine
        <region> key=61 end=0 sample=*silence
        <region> key=62 sample=*sine off_by=2
        <region> key=63 end=0 sample=*saw group=2
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOn(0, 61, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOn(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(1, 63, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 0 );
}

TEST_CASE("[Synth] ampeg_sustain = 0 puts the ampeg envelope in free-running mode, which kills the voice almost instantly in most cases") // #380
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

TEST_CASE("[Synth] Off by alone and repeated") // #393
{
    api::Synth synth;

    synth.load(R"(
        <region> group=1 off_by=1 sample=*sine key=60
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
}

TEST_CASE("[Synth] Off by alone and repeated with hint_self_choke=cakewalk") // #1421
{
    api::Synth synth;

    synth.load(R"(
        <control> hint_self_choke=cakewalk
        <region> group=1 off_by=1 sample=*sine key=60
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 2 );
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 3 );
}

TEST_CASE("[Synth] Off by same note and group") // #393
{
    api::Synth synth;

    synth.load(R"(
        <region> group=1 off_by=1 sample=*saw transpose=12 key=60
        <region> group=1 off_by=1 sample=*triangle key=60
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*triangle" } );
}

TEST_CASE("[Synth] Off by same note and group with hint_self_choke=cakewalk") // #1421
{
    api::Synth synth;

    synth.load(R"(
        <control> hint_self_choke=cakewalk
        <region> group=1 off_by=1 sample=*saw transpose=12 key=60
        <region> group=1 off_by=1 sample=*triangle key=60
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 2 );
}

TEST_CASE("[Synth] Off by with CC switches") // #413
{
    api::Synth synth;

    synth.load(R"(
        <group> ampeg_decay=5 ampeg_sustain=0 ampeg_release=5 key=60
        <region> sample=*saw transpose=12   group=1   off_by=2 hicc4=63
        <region> sample=*triangle           group=2   off_by=1 locc4=64
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" });
    synth.cc(0, 4, 127);
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*triangle" });
    synth.cc(0, 4, 0);
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" });
}

TEST_CASE("[Synth] Off by a CC event") // #778
{
    api::Synth synth;

    synth.load(R"(
        <region> group=1 off_by=2 sample=*saw
        <region> group=2 hikey=-1 on_locc67=127 on_hicc67=127 sample=*sine
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" });
    synth.cc(10, 67, 127);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" });
}

TEST_CASE("[Synth] CC triggered off by a CC event") // #917
{
    api::Synth synth;

    synth.load(R"(
        <region> group=1 off_by=2 sample=*saw hikey=-1 on_locc64=126 on_hicc64=127
        <region> group=2 sample=*triangle hikey=-1 on_locc64=0 on_hicc64=1
    )");
    synth.cc(0, 64, 127);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" });
    synth.cc(0, 64, 0);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*triangle" });
}

TEST_CASE("[Synth] Off by a note-off event") // #778
{
    api::Synth synth;

    synth.load(R"(
        <region> key=60 group=1 off_by=2 sample=*saw
        <region> key=62 sample=*sine
        <region> key=62 trigger=release group=2 sample=*silence
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" });
    synth.noteOn(0, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw", "*sine" });
    synth.noteOff(10, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*silence" });
}

TEST_CASE("[Synth] Initial values of CC") // #421
{
    api::Synth synth;

    synth.loadAs("init_cc.sfz", R"(
        <region> sample=*sine
    )");

    REQUIRE(synth.read<float>("/cc111/value") == 0.0f);
    REQUIRE(synth.read<float>("/cc111/default") == 0.0f);
    REQUIRE(synth.read<float>("/cc7/value") == Approx(100.0f / 127)); // default volume
    REQUIRE(synth.read<float>("/cc7/default") == Approx(100.0f / 127));
    REQUIRE(synth.read<float>("/cc10/value") == 0.5f); // default pan
    REQUIRE(synth.read<float>("/cc10/default") == 0.5f);
    REQUIRE(synth.read<float>("/cc11/value") == 1.0f); // default expression
    REQUIRE(synth.read<float>("/cc11/default") == 1.0f);

    synth.hdcc(0, 10, 0.7f);
    synth.render();
    REQUIRE(synth.read<float>("/cc10/value") == 0.7f);
    REQUIRE(synth.read<float>("/cc10/default") == 0.5f);

    synth.loadAs("init_cc_new_file.sfz", R"(
        <control> set_hdcc111=0.1234 set_cc112=77
        <region> sample=*sine
    )");
    synth.render();

    REQUIRE(synth.read<float>("/cc111/value") == Approx(0.1234f));
    REQUIRE(synth.read<float>("/cc111/default") == Approx(0.1234f));
    REQUIRE(synth.read<float>("/cc112/value") == Approx(77.0f / 127));
    REQUIRE(synth.read<float>("/cc112/default") == Approx(77.0f / 127));
}

TEST_CASE("[Synth] Send CC vs. Automate CC") // #547
{
    {
        api::Synth synth;

        synth.loadAs("send_cc.sfz", R"(
            <region> sample=*sine
        )");

        synth.noteOn(0, 60, 100);
        synth.hdcc(1, 120, 0.0f);

        synth.render();
        REQUIRE(synth.numVoices() == 0);
   }

    {
        api::Synth synth;

        synth.loadAs("automate_cc.sfz", R"(
            <region> sample=*sine
        )");

        synth.noteOn(0, 60, 100);
        synth.automateHdcc(1, 120, 0.0f);

        synth.render();
        REQUIRE(synth.numVoices() == 1);
   }
}

TEST_CASE("[Keyswitches] Trigger from aftertouch extended CC") // #630
{
    api::Synth synth;
    synth.load(R"(
        <region> start_locc129=100 start_hicc129=127 sample=*saw
    )");
    synth.render();
    REQUIRE(synth.numVoices() == 0);
    synth.channelAftertouch(0, 90);
    synth.render();
    REQUIRE(synth.numVoices() == 0);
    synth.channelAftertouch(0, 110);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.channelAftertouch(0, 120);
    synth.render();
    REQUIRE(synth.numVoices() == 2);
}

TEST_CASE("[Synth] Short empty files are turned into *silence") // #831
{
    api::Synth synth;
    synth.addTestFile("silence.wav");
    synth.load(R"(
        <region> sample=silence.wav
    )");
    REQUIRE( synth.read<std::string>("/region0/sample") == "*silence" );
}

TEST_CASE("[Synth] Sustain cancels release (Flex EG)") // #898
{
    api::Synth synth;
    synth.load(R"(
        <control> hint_sustain_cancels_release=1
        <region> sample=*sine
            eg01_ampeg=1 eg01_sustain=2
            eg01_time1=0 eg01_level1=0.00
            eg01_time2=0.06 eg01_level2=0.92
            eg01_time3=1.00 eg01_level3=0.00 eg01_shape3=-3
    )");
    synth.noteOn(0, 60, 63 );
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
    synth.noteOff(0, 60, 0 );
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { } );
    synth.render();
    synth.render();
    synth.cc(0, 64, 127);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
}

TEST_CASE("[Synth] Sustain cancels release (Flex EG) is off by default") // #898
{
    api::Synth synth;
    synth.load(R"(
        <region> sample=*sine
            eg01_ampeg=1 eg01_sustain=2
            eg01_time1=0 eg01_level1=0.00
            eg01_time2=0.06 eg01_level2=0.92
            eg01_time3=1.00 eg01_level3=0.00 eg01_shape3=-3
    )");
    synth.noteOn(0, 60, 63 );
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
    synth.noteOff(0, 60, 0 );
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { } );
    synth.render();
    synth.render();
    synth.cc(0, 64, 127);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { } );
}

TEST_CASE("[Synth] Sustain cancels release") // #898
{
    api::Synth synth;
    synth.load(R"(
        <control> hint_sustain_cancels_release=1
        <region> sample=*sine ampeg_release=10
    )");
    synth.noteOn(0, 60, 63 );
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
    synth.noteOff(0, 60, 0 );
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { } );
    synth.render();
    synth.render();
    synth.cc(0, 64, 127);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
}

TEST_CASE("[Synth] Sustain cancels release is off by default") // #898
{
    api::Synth synth;
    synth.load(R"(
        <region> sample=*sine ampeg_release=10
    )");
    synth.noteOn(0, 60, 63 );
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
    synth.noteOff(0, 60, 0 );
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { } );
    synth.render();
    synth.render();
    synth.cc(0, 64, 127);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { } );
}

TEST_CASE("[Synth] Resets all controllers to default values") // #905
{
    api::Synth synth;
    synth.load(R"(
        <control> set_cc56=64
        <region> sample=*sine
    )");
    synth.render();
    REQUIRE( synth.read<float>("/cc56/value") == 64_norm );
    REQUIRE( synth.read<float>("/cc78/value") == 0.0f );
    synth.cc(0, 56, 10);
    synth.cc(0, 78, 100);
    synth.render();
    REQUIRE( synth.read<float>("/cc56/value") == 10_norm );
    REQUIRE( synth.read<float>("/cc78/value") == 100_norm );
    synth.cc(0, 121, 127);
    synth.cc(0, 121, 0);
    synth.render();
    REQUIRE( synth.read<float>("/cc56/value") == 64_norm );
    REQUIRE( synth.read<float>("/cc78/value") == 0.0f );
}

TEST_CASE("[Synth] Sequences also work on cc triggers") // #935
{
    api::Synth synth;
    synth.load(R"(
        <global> seq_length=3
        <region> sample=*sine hikey=-1 start_locc61=0 start_hicc61=64 seq_position=1
        <region> sample=*saw hikey=-1 start_locc61=0 start_hicc61=64 seq_position=2
    )");
    synth.cc(0, 61, 10);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
    synth.cc(0, 61, 20);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw", "*sine" } );
    synth.cc(0, 61, 21);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw", "*sine" } );
    synth.cc(0, 61, 22);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw", "*sine", "*sine" } );
}

TEST_CASE("[Synth] Loading resets note and octave offsets") // #994
{
    api::Synth synth;
    synth.load(R"(
        <control> note_offset=1 octave_offset=-1
        <region> sample=*sine
    )");
    REQUIRE( synth.read<int32_t>("/note_offset") == 1 );
    REQUIRE( synth.read<int32_t>("/octave_offset") == -1 );
    synth.load(R"(
        <region> sample=*sine
    )");
    REQUIRE( synth.read<int32_t>("/note_offset") == 0 );
    REQUIRE( synth.read<int32_t>("/octave_offset") == 0 );
}

TEST_CASE("[Synth] Default CC values") // #1007
{
    api::Synth synth;
    synth.load(R"(
        <region> sample=*sine
    )");
    synth.render();
    REQUIRE( synth.read<float>("/cc7/value") == Approx(0.787402f) );
    REQUIRE( synth.read<float>("/cc10/value") == 0.5f );
    REQUIRE( synth.read<float>("/cc11/value") == 1.0f );

}

TEST_CASE("[Synth] Loading a new file resets the CCs, but not the pitch wheel and aftertouch") // #1442
{
    api::Synth synth;
    synth.loadAs("sine.sfz", R"(
        <region> sample=*sine
    )");

    synth.hdcc(10, 63, 0.4f);
    synth.hdcc(10, 7, 0.41f);
    synth.hdcc(10, 10, 0.42f);
    synth.hdcc(10, 11, 0.43f);
    synth.hdChannelAftertouch(20, 0.1f);
    synth.hdPolyAftertouch(30, 64, 0.2f);
    synth.hdPitchWheel(40, 0.3f);
    synth.render();
    REQUIRE( synth.read<float>("/cc63/value") == 0.4f );
    REQUIRE( synth.read<float>("/cc7/value") == 0.41f );
    REQUIRE( synth.read<float>("/cc10/value") == 0.42f );
    REQUIRE( synth.read<float>("/cc11/value") == 0.43f );
    REQUIRE( synth.read<float>("/aftertouch") == 0.1f );
    REQUIRE( synth.read<float>("/poly_aftertouch/64") == 0.2f );
    REQUIRE( synth.read<float>("/pitch_bend") == 0.3f );

    synth.loadAs("saw.sfz", R"(
        <region> sample=*saw
    )");
    synth.render();
    REQUIRE( synth.read<float>("/cc63/value") == 0.0f );
    REQUIRE( synth.read<float>("/cc7/value") == Approx(0.787402f) );
    REQUIRE( synth.read<float>("/cc10/value") == 0.5f );
    REQUIRE( synth.read<float>("/cc11/value") == 1.0f );
    REQUIRE( synth.read<float>("/aftertouch") == 0.1f );
    REQUIRE( synth.read<float>("/poly_aftertouch/64") == 0.2f );
    REQUIRE( synth.read<float>("/pitch_bend") == 0.3f );

}

TEST_CASE("[Synth] A reload keeps the CCs the host set, and another file applies its `set_ccN`") // #1442
{
    api::Synth synth;
    synth.loadAs("sine.sfz", R"(
        <control> set_cc1=0
        <region> sample=*sine
    )");

    synth.hdcc(10, 1, 0.4f);
    synth.render();
    REQUIRE( synth.read<float>("/cc1/value") == 0.4f );

    // Same file
    synth.loadAs("sine.sfz", R"(
        <control> set_cc1=0
        <region> sample=*sine
    )");
    synth.render();
    REQUIRE( synth.read<float>("/cc1/value") == 0.4f );

    // Different file
    synth.loadAs("saw.sfz", R"(
        <control> set_cc1=0
        <region> sample=*saw
    )");
    synth.render();
    REQUIRE( synth.read<float>("/cc1/value") == 0.0f );

}

TEST_CASE("[Synth] Note on and off at the maximum delay") // #1252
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
    for (int i = 0; i < 100; ++i)
        synth.render();
    CHECK(synth.numVoices() == 0);
}

TEST_CASE("[Synth] Note on and off with delay") // #1252
{
    api::Synth synth;
    synth.addTestFile("looped_flute.wav");
    synth.setSampleRate(12800);
    synth.setSamplesPerBlock(128);
    synth.load(R"(
        <region> loop_start=4 loop_end=124 ampeg_release=0.5 sample=looped_flute.wav
    )");
    synth.setNumVoices(128);

    int i;
    for (i = 0; i < 127; ++i) {
        synth.noteOn(i, i, 64);
        synth.noteOff(i+1, i, 0);
    }
    CHECK(synth.numVoices() == 127);
    // Render for a while
    for (int i = 0; i < 100; ++i)
        synth.render();
    CHECK(synth.numVoices() == 0);
}

TEST_CASE("[Synth] Sample end modulated to zero does not crash") // #1331
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(128);
    synth.load(R"(
        <region> sample=kick.wav ampeg_release=0.001 end_cc1=-1000000
    )");
    synth.cc(0, 1, 127);
    synth.noteOn(0, 60, 100);
    CHECK(synth.numVoices() == 1);
    for (int i = 0; i < 10; ++i)
        synth.render();
    CHECK(synth.numVoices() == 0);
}

TEST_CASE("[Synth] Sample count with high pitch or invalid size does not crash") // #1331
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(128);

    SECTION("High pitch over short range")
    {
        synth.loadAs("sample_count_fast.sfz", R"(
            <region> sample=kick.wav ampeg_release=0.001 offset=10 end=14 count=4 pitch_keycenter=12
        )");
        synth.noteOn(0, 120, 100);
        CHECK(synth.numVoices() == 1);
        for (int i = 0; i < 100; ++i)
            synth.render();
        CHECK(synth.numVoices() == 0);
    }

    SECTION("Offset past end with count")
    {
        synth.loadAs("sample_count_invalid.sfz", R"(
            <region> sample=kick.wav ampeg_release=0.001 offset=100 end=50 count=4
        )");
        synth.noteOn(0, 60, 100);
        CHECK(synth.numVoices() == 1);
        for (int i = 0; i < 100; ++i)
            synth.render();
        CHECK(synth.numVoices() == 0);
    }
}

TEST_CASE("[Synth] Loop count exit with large crossfade does not crash") // #1331
{
    api::Synth synth;
    synth.addTestFile("looped_flute.wav");
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(128);
    synth.load(R"(
        <region> sample=looped_flute.wav ampeg_release=0.001 loop_mode=loop_continuous loop_start=100 loop_end=105 loop_count=1 loop_crossfade=1.0 end_cc1=-1000000
    )");
    synth.cc(0, 1, 127);
    synth.noteOn(0, 60, 100);
    CHECK(synth.numVoices() == 1);
    for (int i = 0; i < 10; ++i)
        synth.render();
    synth.noteOff(0, 60, 0);
    for (int i = 0; i < 100; ++i)
        synth.render();
    CHECK(synth.numVoices() == 0);
}

TEST_CASE("[Synth] Extended CC conditions with ARIA native units (CC 136, 140, 141)") // #1358
{
    SECTION("CC 140 signed keydelta ascending and descending")
    {
        api::Synth synth;
        synth.loadAs("cc140_keydelta.sfz", R"(
            <region> lohdcc140=5 hihdcc140=12 sample=*sine
            <region> lohdcc140=-12 hihdcc140=-5 sample=*saw
        )");

        // First note has keydelta 0 -> neither region matches
        synth.noteOn(0, 60, 100);
        REQUIRE(synth.playingSamples().empty());

        // Ascending +7 semitones -> matches first region (*sine)
        synth.noteOn(0, 67, 100);
        REQUIRE(synth.playingSamples() == std::vector<std::string> { "*sine" });

        // Descending -7 semitones -> matches second region (*saw)
        synth.noteOn(0, 60, 100);
        REQUIRE(synth.playingSamples() == std::vector<std::string> { "*saw", "*sine" });
    }

    SECTION("CC 141 absolute keydelta")
    {
        api::Synth synth;
        synth.loadAs("cc141_abs_keydelta.sfz", R"(
            <region> lohdcc141=5 hihdcc141=12 sample=*sine
        )");

        synth.noteOn(0, 60, 100);
        REQUIRE(synth.numPlayingVoices() == 0);

        // +3 semitones -> below range
        synth.noteOn(0, 63, 100);
        REQUIRE(synth.numPlayingVoices() == 0);

        // -7 semitones -> |delta| == 7, in [5, 12]
        synth.noteOn(0, 56, 100);
        REQUIRE(synth.numPlayingVoices() == 1);
    }

    SECTION("CC 136 bipolar random full range [-1, 1] always matches")
    {
        api::Synth synth;
        synth.loadAs("cc136_bipolar.sfz", R"(
            <region> lohdcc136=-1 hihdcc136=1 sample=*sine
        )");

        for (int i = 0; i < 20; ++i)
            synth.noteOn(0, 60, 100);

        REQUIRE(synth.numPlayingVoices() == 20);
    }
}

TEST_CASE("[Synth] Play and check active voices") // bd5f491f
{
    api::Synth synth { R"(
        <region> sample=*noise ampeg_decay=0.1 ampeg_sustain=0 hivel=30
        <region> sample=*noise ampeg_decay=0.2 ampeg_sustain=0 lovel=31
    )" };
    synth.noteOn(0, 36, 24);
    synth.noteOn(0, 36, 89);
    synth.render();
    REQUIRE(synth.numVoices() == 2);

    SECTION("The voices end")
    {
        synth.renderSeconds(0.5f);
        REQUIRE(synth.numVoices() == 0);
    }

    SECTION("All sound off")
    {
        synth.allSoundOff();
        synth.render();
        REQUIRE(synth.numVoices() == 0);
    }

    SECTION("Change the number of voices while playing")
    {
        synth.setNumVoices(8);
        synth.render();
        REQUIRE(synth.numVoices() == 2);
        REQUIRE(synth.read<int32_t>("/num_voices") == 8);
    }
}

TEST_CASE("[Synth] The block size and the sample rate reach all the voices, even new ones") // bd5f491f
{
    // Each voice plays another key
    const auto render = [](api::Synth& synth, int numVoices) {
        synth.load("<region> sample=*sine ampeg_attack=0.01 cutoff=2000 lfo1_freq=5 lfo1_pitch=100");
        synth.setNumVoices(numVoices);
        for (int key = 0; key < numVoices; ++key)
            synth.noteOn(0, key, 100);

        REQUIRE(synth.numVoices() == numVoices);
        const auto output = synth.render(2048 / synth.samplesPerBlock());
        synth.allSoundOff();
        return output;
    };
    const auto expected = [&render](int sampleRate, int blockSize, int numVoices) {
        api::Synth synth;
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);
        return render(synth, numVoices);
    };

    api::Synth synth;
    synth.setSamplesPerBlock(256);
    synth.setSampleRate(96000);
    CHECK(api::maxDifference(render(synth, 64), expected(96000, 256, 64)) == 0.0f);
    CHECK(api::maxDifference(render(synth, 8), expected(96000, 256, 8)) == 0.0f);
    synth.setSamplesPerBlock(128);
    synth.setSampleRate(44100);
    CHECK(api::maxDifference(render(synth, 8), expected(44100, 128, 8)) == 0.0f);
    CHECK(api::maxDifference(render(synth, 100), expected(44100, 128, 100)) == 0.0f);
}

TEST_CASE("[Synth] Check that we can change the size of the preload before and after loading") // 6713640b
{
    const auto render = [](bool change) {
        api::Synth synth;
        synth.addTestFile("looped_flute.wav");
        sfizz_enable_freewheeling(synth.get()); // Waits for the samples
        sfizz_set_preload_size(synth.get(), 512);
        synth.load("<region> sample=looped_flute.wav");
        if (change)
            sfizz_set_preload_size(synth.get(), 1024);

        synth.noteOn(0, 36, 24);
        synth.noteOn(0, 36, 89);
        auto output = synth.render();
        if (change)
            sfizz_set_preload_size(synth.get(), 2048);

        const auto next = synth.render(4);
        output.insert(output.end(), next.begin(), next.end());
        return output;
    };
    const auto output = render(true);
    CHECK(api::rms(output) > 0.0);
    CHECK(api::maxDifference(output, render(false)) == 0.0f);
}

TEST_CASE("[Synth] Reset all controllers") // 6aed0b67
{
    api::Synth synth;
    synth.cc(0, 12, 64);
    synth.render();
    REQUIRE(synth.read<float>("/cc12/value") == 64_norm);
    synth.cc(0, 121, 64);
    synth.render();
    REQUIRE(synth.read<float>("/cc12/value") == 0_norm);
}

TEST_CASE("[Synth] Releasing before the EG started smoothing (initial delay) kills the voice") // 68bf0b13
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

TEST_CASE("[Synth] Releasing after the initial and normal mode does not trigger a fast release") // d6c49ef8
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

TEST_CASE("[Synth] Dynamic ampeg_delay still elapses and releases the note") // #1338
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

TEST_CASE("[Synth] Dynamic ampeg_delay self-terminating note does not get stuck") // #1338
{
    api::Synth synth { R"(
        <region> sample=*sine ampeg_delay=0.5 ampeg_sustain=0 ampeg_release=0.05 ampeg_dynamic=1
    )" };
    synth.noteOn(0, 60, 100);
    synth.renderSeconds(4.0f);
    REQUIRE(synth.numVoices() == 0);
}

TEST_CASE("[Synth] An envelope without sustain kills the voice at its end, although nothing releases it") // #66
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

TEST_CASE("[Synth] Basic curves") // #166
{
    // Level of the sample when CC1 follows a curve
    const auto level = [](int curve, int value) {
        api::Synth synth;
        synth.addConstantSample("constant.wav", 1.0f);
        const std::string number = std::to_string(curve);
        synth.load(R"(
            <region> sample=constant.wav amp_veltrack=0 amplitude_oncc1=100 amplitude_curvecc1=)" + number + R"(
            <curve>curve_index=18 v000=0 v095=0.5 v127=1
            <curve>curve_index=17 v000=0 v095=0.5 v100=1
        )");
        synth.cc(0, 1, value);
        synth.render();
        synth.noteOn(0, 60, 127);
        return synth.render().back();
    };
    const float full = level(18, 127);
    REQUIRE( full > 0.1f );
    CHECK( level(18, 95) == Approx(0.5f * full) );
    CHECK( level(17, 100) == Approx(full) );
    CHECK( level(17, 95) == Approx(0.5f * full) );
    // Default linear
    CHECK( level(16, 63) == Approx(63_norm * full) );
}

TEST_CASE("[Synth] Velocity points") // #263
{
    const auto level = [](const std::string& opcodes, int velocity) {
        api::Synth synth;
        synth.addConstantSample("constant.wav", 1.0f);
        synth.load("<region> sample=constant.wav " + opcodes);
        synth.noteOn(0, 60, velocity);
        return synth.render().back();
    };
    const float full = level("", 127);
    REQUIRE( full > 0.1f );
    CHECK( level("amp_velcurve_064=1", 64) == Approx(full) );
    CHECK( level("amp_velcurve_064=1", 32) == Approx(0.5f * full) );
    CHECK( level("amp_velcurve_064=1 amp_veltrack=-100", 64) == Approx(0.0f).margin(1e-4) );
    CHECK( level("amp_velcurve_064=1 amp_veltrack=-100", 32) == Approx(0.5f * full) );
}

TEST_CASE("[Synth] Regions without their sample keep their number and never play") // #1487
{
    api::Synth synth { R"(
        <region> key=60 sample=*sine
        <region> key=60 sample=doesNotExist.wav on_locc20=1 on_hicc20=127 tune_oncc21=100 output=3 eq1_gain=3
        <region> key=60
        <region> key=60 sample=doesNotExist.wav oscillator=on
        <region> key=62 sample=*saw eq1_gain=3
        <region> key=64 sample=doesNotExist.wav sw_last=24
    )", 2 };
    REQUIRE(synth.numRegions() == 6);
    REQUIRE(synth.slots("/key/slots") == std::vector<int> { 60, 62 });
    REQUIRE(synth.slots("/sw/last/slots").empty());
    REQUIRE(synth.read<int32_t>("/num_outputs") == 1);
    REQUIRE_FALSE(synth.usesCC(20));
    REQUIRE_FALSE(synth.usesCC(21));

    synth.noteOn(0, 60, 100);
    synth.cc(0, 20, 64);
    synth.render();
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "*sine" });

    // The messages reach the regions of the file, and changing a region without
    // its sample does not make it play
    CHECK(synth.sendAndRead("/region4/eq0/gain", 6.0f) == 6.0f);
    CHECK(synth.sendAndRead("/region1/eq0/gain", 6.0f) == 6.0f);
    CHECK(synth.sendAndReadAll<int32_t>("/region1/key_range", { 62, 62 }) == std::vector<int32_t> { 60, 60 });
    CHECK(synth.read<std::string>("/region4/sample") == "*saw");
    CHECK(synth.read<OSC>("/region4/enabled") == OSC::True);
    CHECK(synth.read<float>("/region1/eq0/frequency") == 50.0f);
    CHECK(synth.read<OSC>("/region1/enabled") == OSC::False);

    synth.allSoundOff();
    synth.noteOn(0, 62, 100);
    synth.render();
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "*saw" });
}

TEST_CASE("[Synth] sample quality") // #267
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    // Pitched, so that each quality has its own sound. The keys from 0 to 10 have
    // the quality of their number, and the others are 60 without one and 61 with 5.
    std::string sfz = "<global> sample=kick.wav pitch_keytrack=0 tune=350\n"
        "<region> key=60 <region> key=61 sample_quality=5\n";
    for (int quality = 0; quality <= 10; ++quality)
        sfz += "<region> key=" + std::to_string(quality) + " sample_quality=" + std::to_string(quality) + "\n";

    synth.load(sfz);
    const auto play = [&synth](int key) {
        synth.allSoundOff();
        synth.noteOn(0, key, 100);
        return synth.render(2);
    };
    const auto qualityOf = [&play](int key) {
        const auto output = play(key);
        std::vector<int> found;
        for (int quality = 0; quality <= 10; ++quality) {
            if (api::maxDifference(play(quality), output) == 0.0f)
                found.push_back(quality);
        }
        REQUIRE(found.size() == 1);
        return found.front();
    };

    CHECK(qualityOf(60) == 2);
    CHECK(qualityOf(61) == 5);
    sfizz_enable_freewheeling(synth.get());
    CHECK(qualityOf(60) == 10);
    CHECK(qualityOf(61) == 5);

    synth.setOption("/sample_quality", 3.0f);
    synth.setOption("/freewheeling_sample_quality", 8.0f);
    CHECK(qualityOf(60) == 8);
    CHECK(qualityOf(61) == 5);
    sfizz_disable_freewheeling(synth.get());
    CHECK(qualityOf(60) == 3);
    CHECK(qualityOf(61) == 5);
}

TEST_CASE("[Synth] Sostenuto") // #739
{
    api::Synth synth;
    synth.loadAs("sostenuto.sfz", R"(
        <region> sample=*sine key=62
        <region> sample=*saw key=64
    )");

    SECTION("1 note")
    {
        synth.noteOn(0, 62, 85);
        synth.cc(1, 66, 1);
        synth.noteOff(2, 62, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
        synth.cc(3, 66, 0);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 0 );
    }

    SECTION("2 notes")
    {
        synth.noteOn(0, 62, 85);
        synth.noteOn(0, 64, 85);
        synth.cc(1, 66, 1);
        synth.noteOff(2, 62, 85);
        synth.noteOff(2, 64, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 2 );
        synth.cc(3, 66, 0);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 0 );
    }

    SECTION("1 note but after the pedal is depressed")
    {
        synth.cc(0, 66, 1);
        synth.noteOn(1, 62, 85);
        synth.noteOff(2, 62, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 0 );
    }

    SECTION("2 notes, 1 after the pedal is depressed")
    {
        synth.noteOn(0, 62, 85);
        synth.cc(1, 66, 1);
        synth.noteOn(2, 64, 85);
        synth.noteOff(3, 62, 85);
        synth.noteOff(3, 64, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
    }
}

TEST_CASE("[Synth] Release (Multiple notes, release_key ignores the pedal)") // #324
{
    api::Synth synth;
    synth.loadAs("release.sfz", R"(
        <region> lokey=62 hikey=64 sample=*sine trigger=release_key
    )");
    synth.noteOn(0, 62, 85);
    synth.noteOn(0, 63, 78);
    synth.noteOn(0, 64, 34);
    synth.cc(0, 64, 127);
    synth.noteOff(0, 64, 0);
    synth.noteOff(0, 63, 2);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.velocities() == std::vector<int> { 85, 78, 34 } );
}

TEST_CASE("[Synth] Release (Multiple notes, release, cleared the delayed voices after)") // #324
{
    api::Synth synth;
    synth.loadAs("release.sfz", R"(
        <region> lokey=62 hikey=64 sample=*silence
        <region> lokey=62 hikey=64 sample=*sine trigger=release
            loopmode=one_shot ampeg_attack=0.02 ampeg_release=0.1
    )");
    synth.noteOn(0, 62, 85);
    synth.noteOn(0, 63, 78);
    synth.noteOn(0, 64, 34);
    synth.cc(0, 64, 127);
    synth.noteOff(0, 64, 0);
    synth.noteOff(0, 63, 2);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 3 );
    synth.cc(0, 64, 0);
    synth.render();
    REQUIRE( synth.velocities() == std::vector<int> { 85, 85, 78, 78, 34, 34 } );

    // Nothing is left to release
    synth.allSoundOff();
    synth.cc(0, 64, 127);
    synth.cc(1, 64, 0);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
}

TEST_CASE("[Synth] Release (Multiple notes after pedal is down, release, cleared the delayed voices after)") // #324
{
    api::Synth synth;
    synth.loadAs("release.sfz", R"(
        <region> lokey=62 hikey=64 sample=*silence
        <region> lokey=62 hikey=64 sample=*sine trigger=release
            loopmode=one_shot ampeg_attack=0.02 ampeg_release=0.1
    )");
    synth.cc(0, 64, 127);
    synth.noteOn(1, 62, 85);
    synth.noteOn(1, 63, 78);
    synth.noteOn(1, 64, 34);
    synth.noteOff(2, 64, 0);
    synth.noteOff(2, 63, 2);
    synth.noteOff(2, 62, 3);
    synth.render();
    REQUIRE( synth.numVoices() == 3 );
    synth.cc(3, 64, 0);
    synth.render();
    REQUIRE( synth.velocities() == std::vector<int> { 85, 85, 78, 78, 34, 34 } );

    // Nothing is left to release
    synth.allSoundOff();
    synth.cc(0, 64, 127);
    synth.cc(1, 64, 0);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
}

TEST_CASE("[Synth] Release (Multiple note ons during pedal down)") // #324
{
    api::Synth synth;
    synth.loadAs("release.sfz", R"(
        <region> lokey=62 hikey=64 sample=*silence
        <region> lokey=62 hikey=64 sample=*sine trigger=release
            loopmode=one_shot ampeg_attack=0.02 ampeg_release=0.1
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 64, 127);
    synth.noteOff(0, 62, 0);
    synth.noteOn(0, 62, 78);
    synth.noteOff(0, 62, 2);
    synth.render();
    REQUIRE( synth.numVoices() == 2 );
    synth.cc(0, 64, 0);
    synth.render();
    REQUIRE( synth.velocities() == std::vector<int> { 78, 78, 85, 85 } );

    // Nothing is left to release
    synth.allSoundOff();
    synth.cc(0, 64, 127);
    synth.cc(1, 64, 0);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
}

TEST_CASE("[Synth] No release sample after the main sample stopped sounding by default") // #324
{
    api::Synth synth;
    synth.addTestFile("closedhat.wav");
    synth.setSamplesPerBlock(4096);

    synth.loadAs("release.sfz", R"(
        <region> lokey=62 hikey=64 sample=closedhat.wav loop_mode=one_shot
        <region> lokey=62 hikey=64 sample=*sine trigger=release
            loopmode=one_shot ampeg_attack=0.02 ampeg_release=0.1
    )");
    synth.noteOn(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    synth.render(100);
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOff(0, 62, 0);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );

    synth.noteOn(0, 62, 85);
    synth.cc(0, 64, 127);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    synth.render(100);
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOff(0, 62, 0);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.cc(0, 64, 0);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
}

TEST_CASE("[Synth] If rt_dead is active the release sample can sound after the attack sample died") // #324
{
    api::Synth synth;
    synth.addTestFile("closedhat.wav");
    synth.setSamplesPerBlock(4096);
    synth.load(R"(
        <region> lokey=62 hikey=64 sample=closedhat.wav loop_mode=one_shot
        <region> lokey=62 hikey=64 sample=*sine trigger=release rt_dead=on
            loop_mode=one_shot ampeg_attack=0.02 ampeg_release=0.1
    )");
    synth.noteOn(0, 62, 85);
    synth.render(100);
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOff(0, 62, 0);
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
    synth.allSoundOff();

    synth.noteOn(0, 62, 85);
    synth.cc(0, 64, 127);
    synth.render(100);
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOff(0, 62, 0);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.cc(0, 64, 0);
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
}

TEST_CASE("[Synth] Off by standard") // #380
{
    api::Synth synth;

    synth.load(R"(
        <region> group=1 off_by=2 sample=*saw transpose=12 key=60
        <region> group=2 off_by=1 sample=*triangle key=62
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(10, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*triangle" } );
    synth.noteOn(10, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" } );
}

TEST_CASE("[Synth] Off by negative groups") // #934
{
    api::Synth synth;

    synth.load(R"(
        <region> group=-1 off_by=-2 sample=*saw transpose=12 key=60
        <region> group=-2 off_by=-1 sample=*triangle key=62
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(10, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*triangle" } );
    synth.noteOn(10, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" } );
}

TEST_CASE("[Synth] Off by same group") // #380
{
    api::Synth synth;

    synth.load(R"(
        <region> group=1 off_by=1 sample=*saw transpose=12 key=60
        <region> group=1 off_by=1 sample=*triangle key=62
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(10, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*triangle" } );
    synth.noteOn(10, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" } );
}

TEST_CASE("[Synth] Off by with staccato notes") // #972
{
    api::Synth synth;

    synth.load(R"(
        <region> group=1 off_by=1 sample=*sine ampeg_release=2
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOff(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 0 );
    REQUIRE( synth.numVoices() == 1 );
    synth.noteOn(0, 62, 85);
    synth.settle();
    REQUIRE( synth.keys() == std::vector<int> { 62 } );
}

TEST_CASE("[Synth] CC7 and CC10 start at 0 once the file mentions them") // #1438
{
    api::Synth synth;
    const auto load = [&synth](const std::string& name, const std::string& sfz) {
        INFO(sfz);
        synth.loadAs(name, sfz);
        synth.render();
    };
    const auto requireCCs = [&synth](float cc7, float cc10) {
        REQUIRE(synth.read<float>("/cc7/default") == Approx(cc7));
        REQUIRE(synth.read<float>("/cc7/value") == Approx(cc7));
        REQUIRE(synth.read<float>("/cc10/default") == Approx(cc10));
        REQUIRE(synth.read<float>("/cc10/value") == Approx(cc10));
    };
    const std::string plain = "<region> sample=*sine";
    const std::string mapped = "<region> sample=*sine amplitude_oncc7=100 pan_oncc10=100";

    SECTION("Default values")
    {
        load("plain.sfz", plain);
        requireCCs(100_norm, 0.5f);
        load("mapped.sfz", mapped);
        requireCCs(0.0f, 0.0f);
        load("set.sfz", "<control> set_cc7=32 set_hdcc10=0.25 " + mapped);
        requireCCs(32_norm, 0.25f);
        // The last file must not mute this one
        load("plain.sfz", plain);
        requireCCs(100_norm, 0.5f);
    }

    SECTION("CC conditions")
    {
        load("condition.sfz", "<region> sample=*sine locc7=1 hicc7=127 <region> sample=*saw locc7=0 hicc7=0");
        synth.noteOn(0, 60, 100);
        REQUIRE(synth.playingSamples() == std::vector<std::string> { "*saw" });
    }

    SECTION("The values from the host only stay for the same file")
    {
        load("mapped.sfz", mapped);
        synth.hdcc(0, 7, 0.0f);
        synth.automateHdcc(0, 10, 0.125f);
        load("mapped.sfz", mapped);
        REQUIRE(synth.read<float>("/cc7/value") == 0.0f);
        REQUIRE(synth.read<float>("/cc10/value") == 0.125f);
        // The CC7 of the other file must not mute this one
        load("plain.sfz", plain);
        requireCCs(100_norm, 0.5f);
        synth.hdcc(0, 7, 0.75f);
        load("mapped.sfz", mapped);
        requireCCs(0.0f, 0.0f);
    }

    SECTION("Legacy levels")
    {
        // The host may only set them after the load, and then load the file again
        load("label.sfz", "<control> label_cc7=Volume label_cc10=Pan <region> sample=*sine");
        requireCCs(0.0f, 0.0f);
        synth.setOption("/legacy_levels", 1.0f);
        load("label.sfz", "<control> label_cc7=Volume label_cc10=Pan <region> sample=*sine");
        requireCCs(100_norm, 0.5f);
        load("mapped.sfz", mapped);
        requireCCs(100_norm, 0.5f);
    }
}

TEST_CASE("[Synth] Levels with CC7") // #1438
{
    const auto peak = [](const std::string& sfz, int cc7 = -1) {
        INFO(sfz);
        api::Synth synth;
        synth.load(sfz);
        if (cc7 >= 0)
            synth.cc(0, 7, cc7);
        synth.renderSeconds(0.5f); // CC7 is smoothed
        synth.noteOn(0, 69, 127);
        return api::peak(synth.render(24));
    };
    const auto curve = [](int cc7) { return (cc7 / 127.0f) * (cc7 / 127.0f); };

    const std::string region = "<region> sample=*sine key=69 ";
    const float full = peak(region, 127);
    REQUIRE(full > 0.1f);

    // Volume
    REQUIRE(peak(region) == Approx(full * curve(100)).epsilon(0.01));
    REQUIRE(peak(region, 32) == Approx(full * curve(32)).epsilon(0.01));
    REQUIRE(peak(region, 0) == Approx(0.0f).margin(1e-6));

    // Mentioned without any mapping
    for (int cc7 : { -1, 0, 32, 127 }) {
        REQUIRE(peak("<control> set_cc7=0 " + region, cc7) == Approx(full).epsilon(0.01));
        REQUIRE(peak("<control> set_cc7=100 " + region, cc7) == Approx(full).epsilon(0.01));
        REQUIRE(peak("<control> label_cc7=Foo " + region, cc7) == Approx(full).epsilon(0.01));
    }

    // Mapped
    REQUIRE(peak(region + "amplitude_oncc7=100") == Approx(0.0f).margin(1e-6));
    REQUIRE(peak(region + "amplitude_oncc7=100", 32) == Approx(full * 32 / 127.0f).epsilon(0.01));
    REQUIRE(peak("<control> set_cc7=100 " + region + "amplitude_oncc7=100") == Approx(full * 100 / 127.0f).epsilon(0.01));
    REQUIRE(peak(region + "volume_oncc7=-12") == Approx(full).epsilon(0.01));
}

TEST_CASE("[Synth] Default ampeg_release") // #437
{
    api::Synth synth { "<region> sample=*sine" };
    REQUIRE(synth.read<float>("/region0/ampeg_release") == 0.03f);
}

TEST_CASE("[Synth] Reloading preserves default CC labels and updates defaultCCValues") // #1428
{
    api::Synth synth { R"(
        <control> set_hdcc20=0.25
        <region> sample=*sine
    )" };
    REQUIRE(synth.read<float>("/cc20/default") == 0.25f);
    REQUIRE(synth.read<float>("/cc20/value") == 0.25f);
    synth.hdcc(0, 20, 0.75f);
    REQUIRE(synth.read<float>("/cc20/value") == 0.75f);

    synth.load(R"(
        <control> set_hdcc20=0.5
        <region> sample=*sine
    )");
    REQUIRE(synth.read<float>("/cc20/default") == 0.5f);
    REQUIRE(synth.read<float>("/cc20/value") == 0.75f);
    REQUIRE(synth.read<std::string>("/cc7/label") == "Volume");
    REQUIRE(synth.read<std::string>("/cc10/label") == "Pan");
    REQUIRE(synth.read<std::string>("/cc11/label") == "Expression");
}

TEST_CASE("[Synth] Failed load clears half-parsed instrument state") // #1428
{
    api::Synth synth;
    REQUIRE(!synth.tryLoad("test.sfz", R"(
        <control> label_cc42=Cutoff
        <curve> v000=0 v127=1
        <master>
        <group>
    )"));

    REQUIRE(synth.numRegions() == 0);
    REQUIRE(synth.read<int32_t>("/num_groups") == 0);
    REQUIRE(synth.read<int32_t>("/num_masters") == 0);
    REQUIRE(synth.read<OSC>("/cc42/label") == OSC::None);
    REQUIRE(synth.read<std::string>("/cc7/label") == "Volume");
    REQUIRE(sfizz_get_unknown_opcodes(synth.get()) == nullptr);
}

TEST_CASE("[Synth] Reuse offed voices in the last case scenario for new notes") // #1088
{
    api::Synth synth;
    synth.setNumVoices(2);
    synth.load("<region> sample=*sine ampeg_release=10");
    synth.noteOn(0, 60, 63);
    synth.render();
    REQUIRE( synth.keys() == std::vector<int> { 60 } );
    for (int i = 61; i < 80; ++i) {
        synth.noteOn(0, i, 63);
        synth.render();
        std::vector<int> playing;
        for (int slot : synth.voiceSlots()) {
            const std::string prefix = "/voice" + std::to_string(slot);
            if (synth.read<std::string>(prefix + "/state") == "playing")
                playing.push_back(synth.read<int32_t>(prefix + "/trigger_number"));
        }
        std::sort(playing.begin(), playing.end());
        REQUIRE( playing == std::vector<int> { i - 1, i } );
    }
}

TEST_CASE("[Synth] Offset past the sample length mutes the voice instead of crashing (issue #1302)") // #1345
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    synth.addTestFile("looped_flute.wav");
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(128);

    const auto renderAndCheckSilent = [&](int blocks) {
        const auto [left, right] = synth.renderStereo(blocks);
        REQUIRE(api::allFinite(left));
        REQUIRE(api::allFinite(right));
        REQUIRE(api::peak(left) == 0.0f);
    };

    SECTION("One-shot with offset beyond the sample end")
    {
        synth.loadAs("issue_1302_oneshot.sfz", R"(
            <region> sample=kick.wav ampeg_release=0.001 offset=100000
        )");
        synth.noteOn(0, 60, 100);
        renderAndCheckSilent(10);
        synth.noteOff(0, 60, 0);
        renderAndCheckSilent(100);
    }

    SECTION("Looped sample with offset beyond the sample end")
    {
        synth.loadAs("issue_1302_loop.sfz", R"(
            <region> sample=looped_flute.wav ampeg_release=0.001 offset=1000000 loop_mode=loop_continuous loop_start=100 loop_end=200
        )");
        synth.noteOn(0, 60, 100);
        renderAndCheckSilent(10);
        synth.noteOff(0, 60, 0);
        renderAndCheckSilent(100);
    }

    SECTION("Looped sample with loop count and offset beyond the sample end")
    {
        synth.loadAs("issue_1302_loop_count.sfz", R"(
            <region> sample=looped_flute.wav ampeg_release=0.001 offset=1000000 loop_mode=loop_continuous loop_start=100 loop_end=200 loop_count=3
        )");
        synth.noteOn(0, 60, 100);
        renderAndCheckSilent(10);
        synth.noteOff(0, 60, 0);
        renderAndCheckSilent(100);
    }

    SECTION("Offset pushed beyond the sample end by offset_cc")
    {
        synth.loadAs("issue_1302_offset_cc.sfz", R"(
            <region> sample=kick.wav ampeg_release=0.001 offset_cc1=1000000
        )");
        synth.cc(0, 1, 127);
        synth.noteOn(0, 60, 100);
        renderAndCheckSilent(10);
        synth.noteOff(0, 60, 0);
        renderAndCheckSilent(100);
    }

    SECTION("Same samples without offset still play")
    {
        synth.loadAs("issue_1302_control.sfz", R"(
            <region> sample=kick.wav ampeg_release=0.001
            <region> sample=looped_flute.wav ampeg_release=0.001 loop_mode=loop_continuous loop_start=100 loop_end=200 lovel=0 hivel=127
        )");
        synth.noteOn(0, 60, 100);
        REQUIRE(api::peak(synth.render(20)) > 0.0f);
    }
}

TEST_CASE("[Synth] Extreme pitch shifts do not crash or produce NaN/Inf") // #1311
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    synth.addTestFile("looped_flute.wav");
    synth.addTestFile("short_non_wavetable.wav");
    synth.addTestFile("stereo_sample.wav");
    synth.addTestFile("wavetables/surge.wav");
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(256);

    const auto renderAndCheckFinite = [&](int blocks) {
        const auto [left, right] = synth.renderStereo(blocks);
        REQUIRE(api::allFinite(left));
        REQUIRE(api::allFinite(right));
    };

    SECTION("Short looped sample with high pitch envelope sweep (issue #1311)")
    {
        synth.loadAs("issue_1311_sweep.sfz", R"(
            <region> sample=short_non_wavetable.wav pitch_keycenter=93
            loop_mode=loop_continuous loop_start=38 loop_end=62
            ampeg_release=0.01
            eg01_pitch=11000 eg01_time1=0 eg01_level1=1 eg01_time2=0.5 eg01_level2=0 eg01_sustain=2
        )");
        for (int note : { 41, 60, 93, 127 }) {
            synth.noteOn(0, note, 100);
            renderAndCheckFinite(20);
            synth.noteOff(0, note, 0);
            renderAndCheckFinite(20);
        }
    }

    SECTION("Overflowing centsFactor on one-shot and normal samples")
    {
        synth.loadAs("extreme_pitch_oneshot.sfz", R"(
            <region> sample=kick.wav loop_mode=one_shot
            pitch_keycenter=0 pitch_keytrack=1200 transpose=127
            pitcheg_depth=12000 pitcheg_attack=0 pitcheg_decay=0.1
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=0.2 eg01_level2=0
            pitch_oncc1=100000
        )");
        synth.cc(0, 1, 127);
        synth.noteOn(0, 127, 127);
        renderAndCheckFinite(20);
        CHECK(synth.numVoices() == 0);
    }

    SECTION("Overflowing pitch on stereo sample at freewheeling sinc quality")
    {
        sfizz_enable_freewheeling(synth.get());
        synth.loadAs("extreme_pitch_stereo_hq.sfz", R"(
            <region> sample=stereo_sample.wav ampeg_release=0.005
            pitch_keycenter=0 pitch_keytrack=1200 transpose=127
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=0.2 eg01_level2=0
        )");
        synth.noteOn(0, 127, 127);
        renderAndCheckFinite(10);
        synth.noteOff(0, 127, 0);
        renderAndCheckFinite(20);
        sfizz_disable_freewheeling(synth.get());
    }

    SECTION("Extreme pitch on tiny continuous loop with crossfade (no spin or overflow)")
    {
        synth.loadAs("extreme_pitch_tiny_loop.sfz", R"(
            <region> sample=looped_flute.wav key=60 ampeg_release=0.005
            loop_mode=loop_continuous loop_start=100 loop_end=101 loop_crossfade=1.0
            pitch_keycenter=0 pitch_keytrack=1200 transpose=127
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
            <region> sample=looped_flute.wav key=61 ampeg_release=0.005
            loop_mode=loop_continuous loop_start=0 loop_end=0 loop_crossfade=1000000
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
            <region> sample=looped_flute.wav key=62 ampeg_release=0.005
            loop_mode=loop_continuous loop_start=10 loop_end=10 loop_crossfade=1000000
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
        )");
        for (int note : { 60, 61, 62 }) {
            synth.noteOn(0, note, 127);
            renderAndCheckFinite(10);
            synth.noteOff(0, note, 0);
            renderAndCheckFinite(20);
        }
    }

    SECTION("Extreme pitch on loop_sustain and loop_count")
    {
        synth.loadAs("extreme_pitch_loop_sustain_count.sfz", R"(
            <region> sample=looped_flute.wav key=60 ampeg_release=0.005
            loop_mode=loop_sustain loop_start=0 loop_end=3 loop_crossfade=0.5
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
            <region> sample=looped_flute.wav key=61 ampeg_release=0.005
            loop_mode=loop_continuous loop_start=50 loop_end=55 loop_count=3 loop_crossfade=0.5
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
        )");
        synth.noteOn(0, 60, 100);
        renderAndCheckFinite(10);
        synth.noteOff(0, 60, 0);
        renderAndCheckFinite(20);

        synth.noteOn(0, 61, 100);
        renderAndCheckFinite(20);
        synth.noteOff(0, 61, 0);
        renderAndCheckFinite(20);
    }

    SECTION("Extreme pitch on sample count with large count (no spin or overflow)")
    {
        synth.loadAs("extreme_pitch_count.sfz", R"(
            <region> sample=kick.wav ampeg_release=0.005
            offset=10 end=15 count=1000000
            pitch_keycenter=0 pitch_keytrack=1200 transpose=127
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
        )");
        synth.noteOn(0, 127, 100);
        renderAndCheckFinite(20);
        synth.noteOff(0, 127, 0);
        renderAndCheckFinite(20);
    }

    SECTION("Large offset near INT_MAX does not overflow sourcePosition")
    {
        synth.loadAs("extreme_offset.sfz", R"(
            <region> sample=kick.wav key=60 ampeg_release=0.005
            offset=2147483640
            eg01_pitch=12000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
            <region> sample=looped_flute.wav key=61 ampeg_release=0.005
            offset=2147483640 loop_mode=loop_continuous loop_start=100 loop_end=200
            eg01_pitch=12000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
        )");
        for (int note : { 60, 61 }) {
            synth.noteOn(0, note, 100);
            renderAndCheckFinite(10);
            synth.noteOff(0, note, 0);
            renderAndCheckFinite(20);
        }
    }

    SECTION("Opposing extreme static and dynamic pitch do not produce NaN")
    {
        synth.loadAs("opposing_extreme_pitch.sfz", R"(
            <region> sample=looped_flute.wav ampeg_release=0.005
            loop_mode=loop_continuous loop_start=100 loop_end=200
            pitch_keycenter=0 pitch_keytrack=1200 transpose=127
            eg01_pitch=-200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
        )");
        synth.noteOn(0, 127, 100);
        renderAndCheckFinite(10);
        synth.noteOff(0, 127, 0);
        renderAndCheckFinite(20);
    }

    SECTION("Extreme negative pitch sweep")
    {
        synth.loadAs("extreme_negative_pitch.sfz", R"(
            <region> sample=looped_flute.wav ampeg_release=0.005
            loop_mode=loop_continuous loop_start=100 loop_end=200
            pitch_keycenter=127 pitch_keytrack=1200 transpose=-127
            eg01_pitch=-200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
        )");
        synth.noteOn(0, 0, 100);
        renderAndCheckFinite(10);
        synth.noteOff(0, 0, 0);
        renderAndCheckFinite(20);
    }

    SECTION("Extreme pitch on wavetable oscillators (single, unison, FM, file)")
    {
        synth.loadAs("extreme_pitch_osc.sfz", R"(
            <region> sample=*sine key=60 ampeg_release=0.005
            pitch_keycenter=0 pitch_keytrack=1200 transpose=127
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
            <region> sample=*saw key=61 ampeg_release=0.005
            oscillator_multi=5 oscillator_detune=12000
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
            <region> sample=*sine key=62 ampeg_release=0.005
            oscillator_mode=2 oscillator_mod_depth=10000
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
            <region> sample=wavetables/surge.wav key=63 ampeg_release=0.005
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
        )");
        for (int note : { 60, 61, 62, 63 }) {
            synth.noteOn(0, note, 127);
            renderAndCheckFinite(10);
            synth.noteOff(0, note, 0);
            renderAndCheckFinite(20);
        }
    }

    SECTION("Extreme pitch with filter cutoff modulation")
    {
        synth.loadAs("extreme_pitch_filter.sfz", R"(
            <region> sample=kick.wav key=60 ampeg_release=0.005
            fil_type=lpf_2p cutoff=1000 resonance=10
            eg01_pitch=200000 eg01_cutoff=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
            <region> sample=kick.wav key=61 ampeg_release=0.005
            fil_type=lpf_2p cutoff=0 resonance=10
            eg01_pitch=200000 eg01_cutoff=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
        )");
        for (int note : { 60, 61 }) {
            synth.noteOn(0, note, 127);
            renderAndCheckFinite(10);
            synth.noteOff(0, note, 0);
            renderAndCheckFinite(20);
        }
    }
}

TEST_CASE("[Synth] Normal sample looping and count playback behavior") // #1334
{
    constexpr int sampleRate = 44100;
    constexpr float pi = 3.14159265f;

    // Render ramp_wave.wav (1024 strictly increasing frames at 44100 Hz) unlooped
    // in a single block as a sample-accurate reference for verifying indices and crossfades.
    std::vector<float> ref;
    {
        api::Synth refSynth;
        refSynth.addTestFile("ramp_wave.wav");
        refSynth.setSampleRate(sampleRate);
        refSynth.load(R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
        )");
        refSynth.noteOn(0, 60, 127);
        ref = refSynth.render();
        REQUIRE(ref.size() == 1024);
        for (size_t i = 1; i + 1 < ref.size(); ++i)
            REQUIRE(ref[i] > ref[i - 1]);
    }

    SECTION("loop_continuous wraps accurately at 1x, 2x, 0.5x, and multi-wrap rates")
    {
        constexpr int blockSize = 512;
        api::Synth synth;
        synth.addTestFile("ramp_wave.wav");
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);

        // 1x rate, loop_start=0 loop_end=99 (loop.size=100, xfSize=0)
        synth.loadAs("loop_cont_1x.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
            loop_mode=loop_continuous loop_start=0 loop_end=99
        )");
        synth.noteOn(0, 60, 127);
        auto out1x = synth.render();
        REQUIRE(synth.numVoices() == 1);
        REQUIRE(synth.read<int32_t>("/voice0/source_position") == ((blockSize - 1) % 100));
        for (size_t i = 0; i < out1x.size(); ++i)
            REQUIRE(out1x[i] == Approx(ref[i % 100]).margin(1e-5f));

        // 2x rate (transpose=12), loop_start=0 loop_end=99
        // A load lets the previous note play out; stop it to hear the new one alone
        synth.allSoundOff();
        synth.loadAs("loop_cont_2x.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 transpose=12 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
            loop_mode=loop_continuous loop_start=0 loop_end=99
        )");
        synth.noteOn(0, 60, 127);
        auto out2x = synth.render();
        REQUIRE(synth.read<int32_t>("/voice0/source_position") == ((2 * (blockSize - 1)) % 100));
        for (size_t i = 0; i < out2x.size(); ++i)
            REQUIRE(out2x[i] == Approx(ref[(2 * i) % 100]).margin(1e-5f));

        // 0.5x rate (transpose=-12, linear interpolation), loop_start=0 loop_end=99
        // A load lets the previous note play out; stop it to hear the new one alone
        synth.allSoundOff();
        synth.loadAs("loop_cont_half.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=1
            pitch_keycenter=60 transpose=-12 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
            loop_mode=loop_continuous loop_start=0 loop_end=99
        )");
        synth.noteOn(0, 60, 127);
        auto outHalf = synth.render();
        REQUIRE(synth.read<int32_t>("/voice0/source_position") == (((blockSize - 1) / 2) % 100));
        for (size_t i = 0; i < outHalf.size(); i += 2) {
            const size_t srcIdx = (i / 2) % 100;
            REQUIRE(outHalf[i] == Approx(ref[srcIdx]).margin(1e-5f));
        }

        // 16x rate (transpose=48) over a 10-frame loop (multi-wrap every single sample)
        // A load lets the previous note play out; stop it to hear the new one alone
        synth.allSoundOff();
        synth.loadAs("loop_cont_16x.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 transpose=48 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
            loop_mode=loop_continuous loop_start=0 loop_end=9
        )");
        synth.noteOn(0, 60, 127);
        auto out16x = synth.render();
        REQUIRE(synth.read<int32_t>("/voice0/source_position") == ((16 * (blockSize - 1)) % 10));
        for (size_t i = 0; i < out16x.size(); ++i)
            REQUIRE(out16x[i] == Approx(ref[(16 * i) % 10]).margin(1e-5f));
    }

    SECTION("loop_continuous advances seamlessly across consecutive blocks from block 0")
    {
        constexpr int blockSize = 64;
        api::Synth synth;
        synth.addTestFile("ramp_wave.wav");
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);
        synth.loadAs("loop_cont_multiblock.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
            loop_mode=loop_continuous loop_start=0 loop_end=99
        )");
        synth.noteOn(0, 60, 127);

        for (int b = 0; b < 5; ++b) {
            auto block = synth.render();
            for (int i = 0; i < blockSize; ++i) {
                const int sampleIdx = b * blockSize + i;
                REQUIRE(block[i] == Approx(ref[sampleIdx % 100]).margin(1e-5f));
            }
            REQUIRE(synth.read<int32_t>("/voice0/source_position") == (((b + 1) * blockSize - 1) % 100));
        }
    }

    SECTION("loop_continuous with loop_start > 0 applies S-curve crossfade and repeats seamlessly")
    {
        constexpr int blockSize = 512;
        api::Synth synth;
        synth.addTestFile("ramp_wave.wav");
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);
        // loop_start=100, loop_end=199 -> loop.size=100
        // loop_crossfade=0.001 at 44100 Hz -> xfSize=44, xfOutStart=156, xfInStart=56
        synth.loadAs("loop_cont_xfade.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
            loop_mode=loop_continuous loop_start=100 loop_end=199 loop_crossfade=0.001
        )");
        synth.noteOn(0, 60, 127);
        auto out = synth.render();

        // Pre-crossfade lead-in: frames 0..155 match reference verbatim
        for (int i = 0; i < 156; ++i)
            REQUIRE(out[i] == Approx(ref[i]).margin(1e-5f));

        // Crossfade region: frames 156..199 blend ref[156+k] out and ref[56+k] in with S-curve
        for (int k = 0; k < 44; ++k) {
            const float t = static_cast<float>(k) / 44.0f;
            const float wIn = 0.5f * (1.0f - std::cos(pi * t));
            const float wOut = 1.0f - wIn;
            const float expected = wOut * ref[156 + k] + wIn * ref[56 + k];
            REQUIRE(out[156 + k] == Approx(expected).margin(1e-3f));
        }

        // After wrap at sample 200: plays loop body 100..155 verbatim, then repeats crossfade 156..199
        for (int i = 0; i < 56; ++i)
            REQUIRE(out[200 + i] == Approx(ref[100 + i]).margin(1e-5f));

        for (int k = 0; k < 44; ++k)
            REQUIRE(out[256 + k] == Approx(out[156 + k]).margin(1e-5f));

        // Subsequent wraps match identically
        for (int i = 0; i < 56; ++i)
            REQUIRE(out[300 + i] == Approx(ref[100 + i]).margin(1e-5f));

        for (int k = 0; k < 44; ++k)
            REQUIRE(out[356 + k] == Approx(out[156 + k]).margin(1e-5f));

        REQUIRE(synth.read<int32_t>("/voice0/source_position") == 111);
    }

    SECTION("loop_count executes exact restarts then exits cleanly to sample end")
    {
        constexpr int blockSize = 512;
        api::Synth synth;
        synth.addTestFile("ramp_wave.wav");
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);

        // No crossfade (loop_start=0, loop_end=49, loop.size=50), end=199, loop_count=2
        // Expected trajectory: 0..49 (pass 0), 0..49 (restart 1), 0..199 (restart 2 -> exit to end)
        synth.loadAs("loop_count_exact.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100 ampeg_release=0.001
            loop_mode=loop_continuous loop_start=0 loop_end=49 end=199 loop_count=2
        )");
        synth.noteOn(0, 60, 127);
        auto out = synth.render();
        for (int i = 0; i < 50; ++i)
            REQUIRE(out[i] == Approx(ref[i]).margin(1e-5f));

        for (int i = 0; i < 50; ++i)
            REQUIRE(out[50 + i] == Approx(ref[i]).margin(1e-5f));

        for (int i = 0; i < 199; ++i)
            REQUIRE(out[100 + i] == Approx(ref[i]).margin(1e-5f));

        // After reaching end=199 and completing fast off decay, voice finishes
        synth.render(10);

        REQUIRE(synth.numVoices() == 0);

        // With crossfade active (loop_start=100, loop_end=149, xfSize=44), loop_count=1, end=249
        // Pass 0 crossfades 106..149; after restart 1 at sample 150, plays 100..249 without crossfade
        synth.loadAs("loop_count_xfade_exit.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100 ampeg_release=0.001
            loop_mode=loop_continuous loop_start=100 loop_end=149 end=249 loop_count=1 loop_crossfade=0.001
        )");
        synth.noteOn(0, 60, 127);
        auto outXf = synth.render();
        for (int i = 0; i < 106; ++i)
            REQUIRE(outXf[i] == Approx(ref[i]).margin(1e-5f));

        // Pass 0 crossfades 106..149 with S-curve against 56..99
        for (int k = 0; k < 44; ++k) {
            const float t = static_cast<float>(k) / 44.0f;
            const float wIn = 0.5f * (1.0f - std::cos(pi * t));
            const float wOut = 1.0f - wIn;
            const float expected = wOut * ref[106 + k] + wIn * ref[56 + k];
            REQUIRE(outXf[106 + k] == Approx(expected).margin(1e-3f));
        }

        // After loop_count=1 exit, plays 100..248 cleanly without crossfade
        for (int i = 0; i < 149; ++i)
            REQUIRE(outXf[150 + i] == Approx(ref[100 + i]).margin(1e-5f));

        synth.render(10);

        REQUIRE(synth.numVoices() == 0);

        // Multi-wrap loop_count exit at 8x speed (transpose=36)
        synth.loadAs("loop_count_fast_exit.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 transpose=36 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100 ampeg_release=0.001
            loop_mode=loop_continuous loop_start=10 loop_end=19 end=200 loop_count=2
        )");
        synth.noteOn(0, 60, 127);
        synth.render(10);

        REQUIRE(synth.numVoices() == 0);
    }

    SECTION("loop_sustain loops while held and plays tail after noteOff")
    {
        constexpr int blockSize = 64;
        api::Synth synth;
        synth.addTestFile("ramp_wave.wav");
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);
        synth.loadAs("loop_sustain_behavior.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100 ampeg_release=1.0
            loop_mode=loop_sustain loop_start=0 loop_end=49 end=199
        )");
        synth.noteOn(0, 60, 127);
        for (int b = 0; b < 3; ++b) {
            auto heldBlock = synth.render();
            for (int i = 0; i < blockSize; ++i) {
                const int sampleIdx = b * blockSize + i;
                REQUIRE(heldBlock[i] == Approx(ref[sampleIdx % 50]).margin(1e-5f));
            }
        }
        const int expectedPos = (3 * blockSize - 1) % 50; // 41
        REQUIRE(synth.numVoices() == 1);
        REQUIRE(synth.read<int32_t>("/voice0/source_position") == expectedPos);

        // Release note: playhead exits loop and advances past loop_end=49 toward end=199
        synth.noteOff(0, 60, 0);
        synth.render();
        REQUIRE(synth.numVoices() == 1);
        REQUIRE(synth.read<int32_t>("/voice0/source_position") == expectedPos + blockSize);
        REQUIRE(synth.read<int32_t>("/voice0/source_position") > 49);

        // Advances to end=199 and finishes voice after fast off decay
        synth.render(2);

        REQUIRE(synth.read<int32_t>("/voice0/source_position") == 199);
        synth.render(80);

        REQUIRE(synth.numVoices() == 0);
    }

    SECTION("sample count restarts the exact expected number of times then turns off")
    {
        constexpr int blockSize = 256;
        api::Synth synth;
        synth.addTestFile("ramp_wave.wav");
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);
        // offset=10, end=50 -> sampleSize = 50 - 10 - 1 = 39, count=3
        // Pass 1: 10..49 (40 samples), Pass 2: 11..49 (39 samples), Pass 3: 11..49 (39 samples) -> off at sample 118
        synth.loadAs("sample_count_exact.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100 ampeg_release=0.001
            offset=10 end=50 count=3
        )");
        synth.noteOn(0, 60, 127);
        auto out = synth.render();
        for (int i = 0; i < 40; ++i)
            REQUIRE(out[i] == Approx(ref[10 + i]).margin(1e-5f));

        for (int i = 0; i < 39; ++i)
            REQUIRE(out[40 + i] == Approx(ref[11 + i]).margin(1e-5f));

        for (int i = 0; i < 39; ++i)
            REQUIRE(out[79 + i] == Approx(ref[11 + i]).margin(1e-5f));

        synth.render(20);

        REQUIRE(synth.numVoices() == 0);
    }

    SECTION("dynamic loop_start_oncc and loop_end_oncc update loop bounds cleanly")
    {
        constexpr int blockSize = 64;
        api::Synth synth;
        synth.addTestFile("ramp_wave.wav");
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);
        synth.loadAs("loop_dynamic_cc.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
            loop_mode=loop_continuous loop_start=0 loop_end=49
            loop_start_oncc1=20 loop_end_oncc2=30
        )");
        synth.noteOn(0, 60, 127);
        synth.render();
        synth.render();
        int posBefore = synth.read<int32_t>("/voice0/source_position");
        REQUIRE(posBefore >= 0);
        REQUIRE(posBefore <= 49);

        // Shift loop range to [20, 79]
        synth.cc(0, 1, 127);
        synth.cc(0, 2, 127);
        for (int b = 0; b < 5; ++b) {
            synth.render();
            int pos = synth.read<int32_t>("/voice0/source_position");
            REQUIRE(pos >= 20);
            REQUIRE(pos <= 79);
        }
    }
}

TEST_CASE("[Synth] Default levels: unity master, -3dB at center pan") // #1357
{
    const auto centerPannedSinePeak = [](float legacyLevels) {
        api::Synth synth;
        synth.setOption("/legacy_levels", legacyLevels);
        synth.load("<control> set_cc7=127\n<region> sample=*sine key=69");
        synth.noteOn(0, 69, 127);
        synth.render(5);
        return api::peak(synth.render(5));
    };
    REQUIRE( centerPannedSinePeak(0.0f) == Approx(0.7071).margin(0.005) );
    REQUIRE( centerPannedSinePeak(1.0f) == Approx(0.9988).margin(0.005) );
}

TEST_CASE("[Synth] Unmapped KBM keys do not trigger voices") // #1358
{
    api::Synth synth;
    synth.loadAs("kbm_unmapped.sfz", R"(
        <region> sample=*sine lokey=0 hikey=127
    )");

    REQUIRE(sfizz_load_kbm_string(synth.get(),
        "! D4 (62) is unmapped\n"
        "12\n0\n127\n60\n69\n440.0\n12\n"
        "0\n1\nx\n3\n4\n5\n6\n7\n8\n9\n10\n11\n"));

    // Unmapped key 62 must not start a voice
    synth.noteOn(0, 62, 100);
    REQUIRE(synth.numVoices() == 0);

    // Mapped key 60 starts a voice normally
    synth.noteOn(0, 60, 100);
    REQUIRE(synth.numVoices() == 1);
}

TEST_CASE("[Synth] Looped sample with offset at or past mid-file end stays silent across blocks") // #1358
{
    api::Synth synth;
    synth.addTestFile("looped_flute.wav");
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(64);

    const auto checkSilent = [&]() {
        const auto [left, right] = synth.renderStereo(20);
        REQUIRE(api::peak(left) == 0.0f);
        REQUIRE(api::peak(right) == 0.0f);
        REQUIRE(synth.numVoices() == 0);
    };

    SECTION("offset == sampleEnd on loop_continuous with long release")
    {
        synth.loadAs("offset_eq_end_loop.sfz", R"(
            <region> sample=looped_flute.wav end=500 offset=500 ampeg_release=0.5 loop_mode=loop_continuous loop_start=100 loop_end=200
        )");
        synth.noteOn(0, 60, 100);
        checkSilent();
    }

    SECTION("offset > sampleEnd on loop_continuous with long release does not wrap on block 2")
    {
        synth.loadAs("offset_gt_end_loop.sfz", R"(
            <region> sample=looped_flute.wav end=500 offset=1000 ampeg_release=0.5 loop_mode=loop_continuous loop_start=100 loop_end=200
        )");
        synth.noteOn(0, 60, 100);
        checkSilent();
    }
}

TEST_CASE("[Synth] sync_beats and sync_offset postpone playback to the beat grid") // #1411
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

TEST_CASE("[Synth] Minimum note duration") // #1378
{
    api::Synth synth;
    REQUIRE( synth.read<float>("/minimum_note_duration") == 0.0f );
    synth.setOption("/minimum_note_duration", -1.0f);
    synth.render();
    REQUIRE( synth.read<float>("/minimum_note_duration") == 0.0f );

    const auto blocksUntilSilent = [](float minimumNoteDuration) {
        api::Synth other;
        other.setSamplesPerBlock(480);
        other.setOption("/minimum_note_duration", minimumNoteDuration);
        other.load("<region> sample=*sine ampeg_release=0");
        other.noteOn(0, 60, 100);
        other.noteOff(10, 60, 0);
        int numBlocks = 0;
        for (; other.numVoices() > 0 && numBlocks < 100; ++numBlocks)
            other.render();

        return numBlocks;
    };

    // With 100 ms at 48 kHz, a note released after 10 samples has its
    // release postponed by about 10 blocks of 480 samples
    const int baseline = blocksUntilSilent(0.0f);
    REQUIRE( baseline < 100 );
    const int postponed = blocksUntilSilent(0.1f);
    REQUIRE( postponed - baseline >= 8 );
    REQUIRE( postponed - baseline <= 11 );
    // A note longer than the minimum is not affected
    REQUIRE( blocksUntilSilent(0.0001f) == baseline );
}

TEST_CASE("[Synth] The buffer pool does not run dry with crossfades and an amplitude LFO") // #1404
{
    api::Synth synth { R"(
        <region> sample=*noise
        xfin_locc1=0 xfin_hicc1=64 xfout_locc1=64 xfout_hicc1=127
        amplfo_freq=5 amplfo_depth=3 gain_cc1=24
    )" };
    synth.log();
    synth.noteOn(0, 60, 100);
    for (int i = 0; i < 10; ++i) {
        synth.cc(0, 1, 16 + 8 * i);
        synth.render();
    }
    REQUIRE( synth.numVoices() == 1 );
    for (const auto& line : synth.log())
        REQUIRE( line.text.find("No free buffers") == std::string::npos );
}

TEST_CASE("[Synth] hint_sustain_cancels_release only lasts for its file") // #1428
{
    api::Synth synth;
    // Whether the pedal holds a released note again
    const auto pedalHolds = [&synth](const std::string& name, const std::string& control) {
        synth.loadAs(name, control + " <region> sample=*sine ampeg_release=10");
        synth.noteOn(0, 60, 100);
        synth.noteOff(1, 60);
        synth.render();
        synth.cc(0, 64, 127);
        synth.render();
        const int numHeld = synth.numPlayingVoices();
        synth.allSoundOff();
        synth.cc(0, 64, 0);
        return numHeld == 1;
    };
    CHECK(!pedalHolds("plain.sfz", ""));
    CHECK(pedalHolds("on.sfz", "<control> hint_sustain_cancels_release=1"));

    // A file without the hint goes back to the default
    CHECK(!pedalHolds("plain.sfz", ""));

    // ...or to what the host set
    synth.setOption("/sustain_cancels_release", 1.0f);
    CHECK(!pedalHolds("off.sfz", "<control> hint_sustain_cancels_release=0"));
    CHECK(pedalHolds("plain.sfz", ""));
}

TEST_CASE("[Synth] shouldReloadFile false when no file loaded") // #1344
{
    api::Synth synth;
    REQUIRE_FALSE(sfizz_should_reload_file(synth.get()));
}
