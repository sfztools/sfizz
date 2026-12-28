// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/Layer.h"
#include "sfizz/Region.h"
#include "TestHelpers.h"
#include "sfizz/RandomGenerators.h"
#include "Catch.h"
using namespace sfz::literals;

TEST_CASE("Region activation", "Region tests")
{
    sfz::RandomGenerators random;
    sfz::MidiState midiState { random };
    sfz::Region region { 0 };

    region.parseOpcode({ "sample", "*sine" });
    SECTION("Basic state")
    {
        sfz::Layer layer { region, midiState };
        layer.updateCCState(4, 0_norm);
        REQUIRE(layer.isSwitchedOn());
    }

    SECTION("Single CC range")
    {
        region.parseOpcode({ "locc4", "56" });
        region.parseOpcode({ "hicc4", "59" });
        sfz::Layer layer { region, midiState };
        layer.updateCCState(4, 0_norm);
        REQUIRE(!layer.isSwitchedOn());
        layer.updateCCState(4, 57_norm);
        REQUIRE(layer.isSwitchedOn());
        layer.updateCCState(4, 56_norm);
        REQUIRE(layer.isSwitchedOn());
        layer.updateCCState(4, 59_norm);
        REQUIRE(layer.isSwitchedOn());
        layer.updateCCState(4, 43_norm);
        REQUIRE(!layer.isSwitchedOn());
        layer.updateCCState(4, 65_norm);
        REQUIRE(!layer.isSwitchedOn());
        layer.updateCCState(6, 57_norm);
        REQUIRE(!layer.isSwitchedOn());
    }

    SECTION("Multiple CC ranges")
    {
        region.parseOpcode({ "locc4", "56" });
        region.parseOpcode({ "hicc4", "59" });
        region.parseOpcode({ "locc54", "18" });
        region.parseOpcode({ "hicc54", "27" });
        sfz::Layer layer { region, midiState };
        layer.updateCCState(4, 0_norm);
        layer.updateCCState(54, 0_norm);
        REQUIRE(!layer.isSwitchedOn());
        layer.updateCCState(4, 57_norm);
        REQUIRE(!layer.isSwitchedOn());
        layer.updateCCState(54, 19_norm);
        REQUIRE(layer.isSwitchedOn());
        layer.updateCCState(54, 17_norm);
        REQUIRE(!layer.isSwitchedOn());
        layer.updateCCState(54, 27_norm);
        REQUIRE(layer.isSwitchedOn());
        layer.updateCCState(4, 56_norm);
        REQUIRE(layer.isSwitchedOn());
        layer.updateCCState(4, 59_norm);
        REQUIRE(layer.isSwitchedOn());
        layer.updateCCState(54, 2_norm);
        REQUIRE(!layer.isSwitchedOn());
        layer.updateCCState(54, 26_norm);
        REQUIRE(layer.isSwitchedOn());
        layer.updateCCState(4, 65_norm);
        REQUIRE(!layer.isSwitchedOn());
    }

    SECTION("Bend ranges")
    {
        region.parseOpcode({ "lobend", "56" });
        region.parseOpcode({ "hibend", "243" });
        sfz::Layer layer { region, midiState };
        layer.registerPitchWheel(0);
        REQUIRE(!layer.isSwitchedOn());
        layer.registerPitchWheel(sfz::normalizeBend(56));
        REQUIRE(layer.isSwitchedOn());
        layer.registerPitchWheel(sfz::normalizeBend(243));
        REQUIRE(layer.isSwitchedOn());
        layer.registerPitchWheel(sfz::normalizeBend(245));
        REQUIRE(!layer.isSwitchedOn());
    }

    SECTION("Aftertouch ranges")
    {
        region.parseOpcode({ "lochanaft", "56" });
        region.parseOpcode({ "hichanaft", "68" });
        sfz::Layer layer { region, midiState };
        layer.registerAftertouch(sfz::normalize7Bits(0));
        REQUIRE(!layer.isSwitchedOn());
        layer.registerAftertouch(sfz::normalize7Bits(56));
        REQUIRE(layer.isSwitchedOn());
        layer.registerAftertouch(sfz::normalize7Bits(68));
        REQUIRE(layer.isSwitchedOn());
        layer.registerAftertouch(sfz::normalize7Bits(98));
        REQUIRE(!layer.isSwitchedOn());
    }

    SECTION("BPM ranges")
    {
        region.parseOpcode({ "lobpm", "56" });
        region.parseOpcode({ "hibpm", "68" });
        sfz::Layer layer { region, midiState };
        layer.registerTempo(30.0f);
        REQUIRE(!layer.isSwitchedOn());
        layer.registerTempo(66.7f);
        REQUIRE(layer.isSwitchedOn());
        layer.registerTempo(59.4f);
        REQUIRE(layer.isSwitchedOn());
        layer.registerTempo(54.5f);
        REQUIRE(!layer.isSwitchedOn());
        layer.registerTempo(56.0f);
        REQUIRE(layer.isSwitchedOn());
        layer.registerTempo(68.0f);
        REQUIRE(layer.isSwitchedOn());
        layer.registerTempo(69.0f);
        REQUIRE(!layer.isSwitchedOn());
    }

    SECTION("Sequences: length 2, default position")
    {
        region.parseOpcode({ "seq_length", "2" });
        region.parseOpcode({ "seq_position", "1" });
        region.parseOpcode({ "key", "40" });
        sfz::Layer layer { region, midiState };
        REQUIRE(!layer.isSwitchedOn());
        layer.registerNoteOn(40, 64_norm, 0.5f);
        REQUIRE(layer.isSwitchedOn());
        layer.registerNoteOff(40, 0_norm, 0.5f);
        REQUIRE(layer.isSwitchedOn());
        layer.registerNoteOn(40, 64_norm, 0.5f);
        REQUIRE(!layer.isSwitchedOn());
        layer.registerNoteOff(40, 0_norm, 0.5f);
        REQUIRE(!layer.isSwitchedOn());
        layer.registerNoteOn(40, 64_norm, 0.5f);
        REQUIRE(layer.isSwitchedOn());
        layer.registerNoteOff(40, 0_norm, 0.5f);
        REQUIRE(layer.isSwitchedOn());
    }
    SECTION("Sequences: length 2, position 2")
    {
        region.parseOpcode({ "seq_length", "2" });
        region.parseOpcode({ "seq_position", "2" });
        region.parseOpcode({ "key", "40" });
        sfz::Layer layer { region, midiState };
        REQUIRE(!layer.isSwitchedOn());
        layer.registerNoteOn(40, 64_norm, 0.5f);
        REQUIRE(!layer.isSwitchedOn());
        layer.registerNoteOff(40, 0_norm, 0.5f);
        REQUIRE(!layer.isSwitchedOn());
        layer.registerNoteOn(40, 64_norm, 0.5f);
        REQUIRE(layer.isSwitchedOn());
        layer.registerNoteOff(40, 0_norm, 0.5f);
        REQUIRE(layer.isSwitchedOn());
        layer.registerNoteOn(40, 64_norm, 0.5f);
        REQUIRE(!layer.isSwitchedOn());
        layer.registerNoteOff(40, 0_norm, 0.5f);
        REQUIRE(!layer.isSwitchedOn());
    }
    SECTION("Sequences: length 3, position 2")
    {
        region.parseOpcode({ "seq_length", "3" });
        region.parseOpcode({ "seq_position", "2" });
        region.parseOpcode({ "key", "40" });
        sfz::Layer layer { region, midiState };
        REQUIRE(!layer.isSwitchedOn());
        layer.registerNoteOn(40, 64_norm, 0.5f);
        REQUIRE(!layer.isSwitchedOn());
        layer.registerNoteOff(40, 0_norm, 0.5f);
        REQUIRE(!layer.isSwitchedOn());
        layer.registerNoteOn(40, 64_norm, 0.5f);
        REQUIRE(layer.isSwitchedOn());
        layer.registerNoteOff(40, 0_norm, 0.5f);
        REQUIRE(layer.isSwitchedOn());
        layer.registerNoteOn(40, 64_norm, 0.5f);
        REQUIRE(!layer.isSwitchedOn());
        layer.registerNoteOff(40, 0_norm, 0.5f);
        REQUIRE(!layer.isSwitchedOn());
        layer.registerNoteOn(40, 64_norm, 0.5f);
        REQUIRE(!layer.isSwitchedOn());
        layer.registerNoteOff(40, 0_norm, 0.5f);
        REQUIRE(!layer.isSwitchedOn());
    }
}
