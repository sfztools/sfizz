// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <string>
#include <vector>

using namespace api::literals;
using api::OSC;

TEST_CASE("[Keyswitches] Normal lastKeyswitch range") // #526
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

TEST_CASE("[Keyswitches] No lastKeyswitch range") // #526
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

TEST_CASE("[Keyswitches] Out of lastKeyswitch range") // #526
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

TEST_CASE("[Keyswitches] Overlapping key and lastKeyswitch range") // #526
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

TEST_CASE("[Keyswitches] sw_down, in range") // #526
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

TEST_CASE("[Keyswitches] sw_down, out of range") // #526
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

TEST_CASE("[Keyswitches] sw_up, in range") // #526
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

TEST_CASE("[Keyswitches] sw_up, out of range") // #526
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

TEST_CASE("[Keyswitches] sw_default is not affected by octave_offset") // #1336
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

TEST_CASE("[Keyswitches] Keyswitches are not affected by octave_offset") // #1336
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

TEST_CASE("[Keyswitches] hint_transpose_keyswitches transposes the keyswitches") // #1336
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
