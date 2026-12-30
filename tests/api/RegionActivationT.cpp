// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <string>
#include <vector>

using namespace api::literals;
using api::OSC;

namespace {

// The keys of the regions which their keyswitches let play. The notes don't
// switch anything, as they are out of the range of the keyswitches.
std::vector<int> switchedOnKeys(api::Synth& synth)
{
    synth.allSoundOff();
    const auto keys = synth.slots("/key/slots");
    for (int key : keys)
        synth.noteOn(0, key, 64);

    const auto playing = synth.keys();
    for (int key : keys)
        synth.noteOff(0, key);

    synth.allSoundOff();
    return playing;
}

} // namespace

TEST_CASE("[Keyswitches] Normal lastKeyswitch range", "[trigger][keyswitch]") // #526
{
    api::Synth synth;
    synth.load(R"(
        <global> sw_lokey=40 sw_hikey=42 sw_default=40
        <region> sw_last=40 key=60 sample=*sine
        <region> sw_last=41 key=62 sample=*saw
    )");
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 62, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 41, 64);
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 62, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 2);
}

TEST_CASE("[Keyswitches] No lastKeyswitch range", "[trigger][keyswitch]") // #526
{
    api::Synth synth;
    synth.load(R"(
        <region> sw_last=40 key=60 sample=*sine
        <region> sw_last=41 key=62 sample=*saw
    )");
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 0);
    synth.noteOn(0, 62, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 0);
    synth.noteOn(0, 40, 64);
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 62, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 41, 64);
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 62, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 2);
}

TEST_CASE("[Keyswitches] Out of lastKeyswitch range", "[trigger][keyswitch]") // #526
{
    api::Synth synth;
    synth.load(R"(
        <global> sw_lokey=40 sw_hikey=42 sw_default=40
        <region> sw_last=40 key=60 sample=*sine
        <region> sw_last=43 key=62 sample=*saw
    )");
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 62, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 43, 64);
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 62, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 2);
}

TEST_CASE("[Keyswitches] Overlapping key and lastKeyswitch range", "[trigger][keyswitch]") // #526
{
    api::Synth synth;
    synth.load(R"(
        <global> sw_lokey=1 sw_hikey=127 sw_default=40
        <region> sw_last=40 key=60 sample=*sine
        <region> sw_last=41 key=62 sample=*saw
    )");
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 62, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 41, 64);
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 62, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 2);
    synth.noteOn(0, 43, 64);
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 2);
    synth.noteOn(0, 62, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 3);
}

TEST_CASE("[Keyswitches] sw_down, in range", "[trigger][keyswitch]") // #526
{
    api::Synth synth;
    synth.load(R"(
        <global> sw_lokey=1 sw_hikey=127 sw_default=40
        <region> sw_down=40 key=60 sample=*sine
    )");
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 0);
    synth.noteOn(0, 40, 64);
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOff(0, 40, 64);
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
}

TEST_CASE("[Keyswitches] sw_down, out of range", "[trigger][keyswitch]") // #526
{
    api::Synth synth;
    synth.load(R"(
        <global> sw_lokey=1 sw_hikey=10 sw_default=40
        <region> sw_down=40 key=60 sample=*sine
    )");
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 0);
    synth.noteOn(0, 40, 64);
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOff(0, 40, 64);
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
}

TEST_CASE("[Keyswitches] sw_up, in range", "[trigger][keyswitch]") // #526
{
    api::Synth synth;
    synth.load(R"(
        <global> sw_lokey=1 sw_hikey=127 sw_default=40
        <region> sw_up=40 key=60 sample=*sine
    )");
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 40, 64);
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOff(0, 40, 64);
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 2);
}

TEST_CASE("[Keyswitches] sw_up, out of range", "[trigger][keyswitch]") // #526
{
    api::Synth synth;
    synth.load(R"(
        <global> sw_lokey=1 sw_hikey=10 sw_default=40
        <region> sw_up=40 key=60 sample=*sine
    )");
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 40, 64);
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOff(0, 40, 64);
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 2);
}

TEST_CASE("[Keyswitches] sw_last and sw_down are cumulative", "[trigger][keyswitch]")
{
    api::Synth synth;
    synth.load(R"(
        <global> sw_default=40
        <region> sw_last=40 key=60 sample=*sine
        <region> sw_last=40 sw_down=45 key=60 sample=*saw
        <region> sw_last=41 key=60 sample=*tri
    )");

    SECTION("sw_default active, sw_down never pressed") {
        REQUIRE(api::samplesOfNote(synth, 60) == std::vector<std::string> { "*sine" });
    }

    SECTION("sw_down pressed and released while sw_last is active") {
        synth.noteOn(0, 45, 64);
        REQUIRE(api::samplesOfNote(synth, 60) == std::vector<std::string> { "*saw", "*sine" });
        synth.noteOff(0, 45);
        REQUIRE(api::samplesOfNote(synth, 60) == std::vector<std::string> { "*sine" });
    }

    SECTION("sw_down held while sw_last is inactive, then sw_last pressed") {
        synth.noteOn(0, 41, 64);
        synth.noteOn(0, 45, 64);
        REQUIRE(api::samplesOfNote(synth, 60) == std::vector<std::string> { "*tri" });
        synth.noteOn(0, 40, 64);
        REQUIRE(api::samplesOfNote(synth, 60) == std::vector<std::string> { "*saw", "*sine" });
    }

    SECTION("Switching sw_last away while sw_down is held") {
        synth.noteOn(0, 45, 64);
        REQUIRE(api::samplesOfNote(synth, 60) == std::vector<std::string> { "*saw", "*sine" });
        synth.noteOn(0, 41, 64);
        REQUIRE(api::samplesOfNote(synth, 60) == std::vector<std::string> { "*tri" });
    }
}

TEST_CASE("[Keyswitches] sw_last and sw_up are cumulative", "[trigger][keyswitch]")
{
    api::Synth synth;
    synth.load(R"(
        <global> sw_default=40
        <region> sw_last=40 key=60 sample=*sine
        <region> sw_last=40 sw_up=45 key=60 sample=*saw
        <region> sw_last=41 key=60 sample=*tri
    )");

    SECTION("sw_up never pressed") {
        REQUIRE(api::samplesOfNote(synth, 60) == std::vector<std::string> { "*saw", "*sine" });
    }

    SECTION("sw_up held and released while sw_last is active") {
        synth.noteOn(0, 45, 64);
        REQUIRE(api::samplesOfNote(synth, 60) == std::vector<std::string> { "*sine" });
        synth.noteOff(0, 45);
        REQUIRE(api::samplesOfNote(synth, 60) == std::vector<std::string> { "*saw", "*sine" });
    }

    SECTION("sw_up released while sw_last is inactive") {
        synth.noteOn(0, 41, 64);
        synth.noteOn(0, 45, 64);
        synth.noteOff(0, 45);
        REQUIRE(api::samplesOfNote(synth, 60) == std::vector<std::string> { "*tri" });
    }
}

TEST_CASE("[Keyswitches] sw_last range and sw_down are cumulative", "[trigger][keyswitch]")
{
    api::Synth synth;
    synth.load(R"(
        <region> sw_lolast=40 sw_hilast=42 sw_down=45 key=60 sample=*sine
        <region> sw_last=43 key=60 sample=*tri
    )");

    SECTION("sw_down alone does not activate") {
        synth.noteOn(0, 45, 64);
        REQUIRE(api::samplesOfNote(synth, 60).empty());
    }

    SECTION("sw_last range alone does not activate") {
        synth.noteOn(0, 41, 64);
        REQUIRE(api::samplesOfNote(synth, 60).empty());
    }

    SECTION("Both sw_last range and sw_down active") {
        synth.noteOn(0, 45, 64);
        synth.noteOn(0, 41, 64);
        REQUIRE(api::samplesOfNote(synth, 60) == std::vector<std::string> { "*sine" });
        synth.noteOn(0, 43, 64);
        REQUIRE(api::samplesOfNote(synth, 60) == std::vector<std::string> { "*tri" });
    }
}

TEST_CASE("[Keyswitches] sw_down and sw_up are cumulative", "[trigger][keyswitch]")
{
    api::Synth synth;
    synth.load(R"(
        <region> sw_down=40 sw_up=41 key=60 sample=*sine
    )");

    REQUIRE(api::samplesOfNote(synth, 60).empty());
    synth.noteOn(0, 41, 64);
    synth.noteOff(0, 41);
    REQUIRE(api::samplesOfNote(synth, 60).empty());
    synth.noteOn(0, 40, 64);
    REQUIRE(api::samplesOfNote(synth, 60) == std::vector<std::string> { "*sine" });
    synth.noteOn(0, 41, 64);
    REQUIRE(api::samplesOfNote(synth, 60).empty());
    synth.noteOff(0, 41);
    REQUIRE(api::samplesOfNote(synth, 60) == std::vector<std::string> { "*sine" });
    synth.noteOff(0, 40);
    REQUIRE(api::samplesOfNote(synth, 60).empty());
}

TEST_CASE("[Keyswitches] sw_default is not affected by octave_offset", "[trigger][keyswitch]") // #1336
{
    api::Synth synth;

    SECTION("In <global>") {
        synth.load(R"(
            <control> octave_offset=1 note_offset=-1
            <global> sw_default=48
            <region> sample=*sine
        )");
        REQUIRE( synth.read<int32_t>("/sw/last/current") == 48 );
    }

    SECTION("In <master>") {
        synth.load(R"(
            <control> octave_offset=1 note_offset=-1
            <master> sw_default=48
            <region> sample=*sine
        )");
        REQUIRE( synth.read<int32_t>("/sw/last/current") == 48 );
    }

    SECTION("In <group>") {
        synth.load(R"(
            <control> octave_offset=1 note_offset=-1
            <group> sw_default=48
            <region> sample=*sine
        )");
        REQUIRE( synth.read<int32_t>("/sw/last/current") == 48 );
    }

    SECTION("In <region>") {
        synth.load(R"(
            <control> octave_offset=1 note_offset=-1
            <region> sample=*sine sw_default=48
        )");
        REQUIRE( synth.read<int32_t>("/sw/last/current") == 48 );
    }

    SECTION("With hint_transpose_keyswitches") {
        synth.load(R"(
            <control> octave_offset=1 note_offset=-1 hint_transpose_keyswitches=1
            <global> sw_default=48
            <region> sample=*sine
        )");
        REQUIRE( synth.read<int32_t>("/sw/last/current") == 59 );
    }

    SECTION("With hint_transpose_keyswitches and negative overflow clamps to 0") {
        synth.load(R"(
            <control> octave_offset=-5 hint_transpose_keyswitches=1
            <global> sw_default=12
            <region> sw_last=12 key=60 sample=*sine
            <region> sw_last=24 key=62 sample=*saw
        )");
        REQUIRE( synth.read<int32_t>("/sw/last/current") == 0 );
        // Switching away must not index out of bounds
        synth.noteOn(0, 12, 100);
        synth.noteOn(0, 2, 100);
        REQUIRE(synth.numVoices() == 1);
    }
}

TEST_CASE("[Keyswitches] Keyswitches are not affected by octave_offset", "[trigger][keyswitch]") // #1336
{
    api::Synth synth;
    synth.load(R"(
        <control> octave_offset=1
        <region> sw_last=40 key=60 sample=*sine
        <region> sw_last=41 key=62 sample=*saw
    )");
    // The regions respond one octave higher due to octave_offset
    synth.noteOn(0, 72, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 0);
    // The transposed keyswitch key does not act as a keyswitch
    synth.noteOn(0, 52, 64);
    synth.noteOn(0, 72, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 0);
    // The original keyswitch key activates the first region
    synth.noteOn(0, 40, 64);
    synth.noteOn(0, 72, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 74, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 41, 64);
    synth.noteOn(0, 72, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 74, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 2);
}

TEST_CASE("[Keyswitches] hint_transpose_keyswitches transposes the keyswitches", "[trigger][keyswitch]") // #1336
{
    api::Synth synth;
    synth.load(R"(
        <control> octave_offset=1 hint_transpose_keyswitches=1
        <region> sw_last=40 key=60 sample=*sine
        <region> sw_last=41 key=62 sample=*saw
    )");
    // Regions and keyswitches are both transposed one octave up
    synth.noteOn(0, 72, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 0);
    synth.noteOn(0, 52, 64);
    synth.noteOn(0, 72, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 74, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 53, 64);
    synth.noteOn(0, 72, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 74, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 2);
}

TEST_CASE("[Keyswitches] Regions without their sample leave no keyswitch behind", "[trigger][keyswitch]") // #1487
{
    api::Synth synth;
    synth.load(R"(
        <global> sw_lokey=40 sw_hikey=42 sw_default=40
        <region> sw_last=40 key=60 sample=*sine
        <region> sw_last=41 key=60 sample=does_not_exist.wav
        <region> sw_up=42 key=61 sample=does_not_exist.wav
        <region> sw_down=43 key=61 sample=does_not_exist.wav
        <region> sw_previous=44 key=61 sample=does_not_exist.wav
        <group> sw_lolast=45 sw_hilast=46
        <region> key=60 sample=does_not_exist.wav
    )", 1);
    REQUIRE(synth.numRegions() == 6);

    // None of these notes switch anything anymore
    for (int note : { 41, 42, 43, 44, 45, 46 }) {
        synth.noteOn(0, note, 64);
        synth.noteOff(1, note, 0);
    }

    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "*sine" });
}

TEST_CASE("[Keyswitches] sw_default", "[trigger][keyswitch]") // #526
{
    api::Synth synth;
    synth.load(R"(
        <global> sw_lokey=30 sw_hikey=50 sw_default=40
        <region> sw_last=41 key=51 sample=*sine
        <region> sw_last=40 key=52 sample=*sine
        <region> sw_last=41 key=53 sample=*sine
        <region> sw_last=40 key=54 sample=*sine
    )");
    REQUIRE( synth.numRegions() == 4 );
    REQUIRE( switchedOnKeys(synth) == std::vector<int> { 52, 54 } );
}

TEST_CASE("[Keyswitches] sw_default and playing with switches", "[trigger][keyswitch]") // #526
{
    api::Synth synth;
    synth.load(R"(
        <global> sw_lokey=30 sw_hikey=50 sw_default=40
        <region> sw_last=41 key=51 sample=*sine
        <region> sw_last=40 key=52 sample=*sine
        <region> sw_last=41 key=53 sample=*sine
        <region> sw_last=40 key=54 sample=*sine
    )");
    REQUIRE( synth.numRegions() == 4 );
    REQUIRE( switchedOnKeys(synth) == std::vector<int> { 52, 54 } );
    synth.noteOn(0, 41, 64);
    synth.noteOff(0, 41, 0);
    synth.render();
    REQUIRE( switchedOnKeys(synth) == std::vector<int> { 51, 53 } );
    synth.noteOn(0, 40, 64);
    synth.noteOff(0, 40, 64);
    synth.render();
    REQUIRE( switchedOnKeys(synth) == std::vector<int> { 52, 54 } );
}

TEST_CASE("[Keyswitches] sw_lolast and sw_hilast", "[trigger][keyswitch]") // #526
{
    api::Synth synth;
    synth.load(R"(
        <region> sw_lolast=57 sw_hilast=59 key=70 sample=*saw
        <region> sw_lolast=60 sw_hilast=62 key=72 sample=*sine
    )");
    REQUIRE( switchedOnKeys(synth).empty() );
    synth.noteOn(0, 51, 64);
    synth.render();
    REQUIRE( switchedOnKeys(synth).empty() );
    synth.noteOn(0, 57, 64);
    synth.render();
    REQUIRE( switchedOnKeys(synth) == std::vector<int> { 70 } );
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE( switchedOnKeys(synth) == std::vector<int> { 72 } );
    synth.noteOn(0, 58, 64);
    synth.render();
    REQUIRE( switchedOnKeys(synth) == std::vector<int> { 70 } );
    synth.noteOn(0, 61, 64);
    synth.render();
    REQUIRE( switchedOnKeys(synth) == std::vector<int> { 72 } );
    synth.noteOn(0, 59, 64);
    synth.render();
    REQUIRE( switchedOnKeys(synth) == std::vector<int> { 70 } );
    synth.noteOn(0, 62, 64);
    synth.render();
    REQUIRE( switchedOnKeys(synth) == std::vector<int> { 72 } );
}

TEST_CASE("[Keyswitches] sw_lolast and sw_hilast with sw_last", "[trigger][keyswitch]") // #526
{
    api::Synth synth;
    synth.load(R"(
        <region> sw_last=40 sw_lolast=57 sw_hilast=59 key=70 sample=*saw
        <region> sw_lolast=60 sw_hilast=62 sw_last=41 key=72 sample=*sine
    )");
    REQUIRE( switchedOnKeys(synth).empty() );
    synth.noteOn(0, 40, 64);
    synth.render();
    REQUIRE( switchedOnKeys(synth).empty() );
    synth.noteOn(0, 41, 64);
    synth.render();
    REQUIRE( switchedOnKeys(synth).empty() );
    synth.noteOn(0, 57, 64);
    synth.render();
    REQUIRE( switchedOnKeys(synth) == std::vector<int> { 70 } );
    synth.noteOn(0, 41, 64);
    synth.render();
    REQUIRE( switchedOnKeys(synth) == std::vector<int> { 70 } );
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE( switchedOnKeys(synth) == std::vector<int> { 72 } );
    synth.noteOn(0, 40, 64);
    synth.render();
    REQUIRE( switchedOnKeys(synth) == std::vector<int> { 72 } );
}

TEST_CASE("[Keyswitches] sw_lolast and sw_hilast with sw_default", "[trigger][keyswitch]") // #526
{
    api::Synth synth;
    synth.load(R"(
        <global> sw_default=58
        <region> sw_lolast=57 sw_hilast=59 key=70 sample=*saw
        <region> sw_lolast=60 sw_hilast=62 key=72 sample=*sine
    )");
    REQUIRE( switchedOnKeys(synth) == std::vector<int> { 70 } );
}

TEST_CASE("[Keyswitches] Multiple sw_default", "[trigger][keyswitch]") // #531
{
    api::Synth synth;
    synth.load(R"(
        <global> sw_default=60
        <region> sw_last=60 key=70 sample=*saw
        <group> sw_default=58
        <region> sw_last=59 key=72 sample=*saw
        <master> sw_default=59
        <region> sw_last=62 key=73 sample=*saw
    )");
    // Only the last one is taken into account
    REQUIRE( switchedOnKeys(synth) == std::vector<int> { 72 } );
}

TEST_CASE("[Keyswitches] Multiple sw_default, in region", "[trigger][keyswitch]") // #531
{
    api::Synth synth;
    synth.load(R"(
        <global> sw_default=60
        <region> sw_last=58 key=70 sample=*saw
        <region> sw_default=58 sw_last=59 key=72 sample=*saw
    )");
    REQUIRE( switchedOnKeys(synth) == std::vector<int> { 70 } );
}

TEST_CASE("[Keyswitches] sw_previous in range", "[trigger][keyswitch]") // #526
{
    api::Synth synth;
    synth.load(R"(
        <region> sample=*saw sw_previous=60 lokey=50 hikey=70
    )");
    // Note: sforzando seems to activate by default if sw_previous is indeed 60,
    // but not any other value. As it does not seem really useful at this point
    // the test assumes that sw_previous regions are disabled by default
    synth.noteOn(0, 51, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 0);
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 0);
    synth.noteOn(0, 51, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 2);
}

TEST_CASE("[Keyswitches] sw_previous out of range", "[trigger][keyswitch]") // #526
{
    // The behavior is the same in this case, regardless of the keyrange
    api::Synth synth;
    synth.load(R"(
        <region> sample=*saw sw_previous=60 lokey=50 hikey=55
    )");
    synth.noteOn(0, 51, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 0);
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 0);
    synth.noteOn(0, 51, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    synth.noteOn(0, 61, 64);
    synth.render();
    synth.noteOn(0, 51, 64);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
}

TEST_CASE("[Region activation] Polyphonic aftertouch", "[trigger]") // #764
{
    api::Synth synth;
    SECTION("Basic sequence, note on")
    {
        synth.load(R"(
            <region> sample=*saw lokey=48 hikey=60
            <region> lopolyaft=50 hipolyaft=100 sample=*sine lokey=36 hikey=47
        )");
        synth.noteOn(0, 50, 100);
        REQUIRE( synth.numVoices() == 1);
        synth.noteOn(1, 40, 100);
        REQUIRE( synth.numVoices() == 1); // no notes playing
        synth.polyAftertouch(2, 40, 80);
        synth.noteOn(3, 40, 100);
        REQUIRE( synth.numVoices() == 2);
    }

    SECTION("Basic sequence, note off, no polyaft set")
    {
        synth.load(R"(
            <region> sample=*saw
            <region> lopolyaft=50 hipolyaft=100 sample=*sine trigger=release
        )");
        synth.noteOn(0, 50, 100);
        REQUIRE( synth.numVoices() == 1);
        synth.noteOff(1, 50, 0);
        REQUIRE( synth.numVoices() == 1); // no note off playing
    }

    SECTION("Basic sequence, note off")
    {
        synth.load(R"(
            <region> sample=*saw
            <region> lopolyaft=50 hipolyaft=100 sample=*sine trigger=release
        )");
        synth.noteOn(0, 50, 100);
        REQUIRE( synth.numVoices() == 1);
        synth.polyAftertouch(2, 50, 80);
        synth.noteOff(3, 50, 0);
        REQUIRE( synth.numVoices() == 2);
    }
}

TEST_CASE("[Region activation] Program change", "[trigger]") // #1058
{
    api::Synth synth;

    SECTION("Default value") {
        synth.load(R"(
            <region> sample=*saw
        )");
        synth.noteOn(0, 51, 64);
        synth.render();
        REQUIRE(synth.numPlayingVoices() == 1);
        synth.programChange(0, 45);
        synth.noteOn(0, 53, 64);
        synth.render();
        REQUIRE(synth.numPlayingVoices() == 2);
    }

    SECTION("Change range") {
        synth.load(R"(
            <region> sample=*saw hiprog=2
            <region> sample=*sine loprog=1 hiprog=126
            <region> sample=*tri loprog=-1 hiprog=200
        )");
        synth.noteOn(0, 51, 64);
        synth.render();
        REQUIRE(synth.playingSamples() == std::vector<std::string> { "*saw", "*tri" });
        synth.programChange(0, 5);
        synth.noteOn(0, 53, 64);
        synth.render();
        REQUIRE(synth.playingSamples() == std::vector<std::string> { "*saw", "*sine", "*tri", "*tri" });
        synth.programChange(0, 127);
        synth.noteOn(0, 54, 64);
        synth.render();
        REQUIRE(synth.playingSamples() == std::vector<std::string> { "*saw", "*sine", "*tri", "*tri", "*tri" });
    }
}

TEST_CASE("[Keyswitches] sw_default works at a global level", "[trigger][keyswitch]") // #349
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

TEST_CASE("[Keyswitches] sw_default works at a master level", "[trigger][keyswitch]") // #349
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

TEST_CASE("[Keyswitches] sw_default works at a group level", "[trigger][keyswitch]") // #349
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

TEST_CASE("[Keyswitches] Trigger from aftertouch extended CC", "[trigger][keyswitch][cc][extended]") // #630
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
