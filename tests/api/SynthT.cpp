// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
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
