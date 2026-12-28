// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "TestHelpers.h"
#include "sfizz/Synth.h"
#include "sfizz/Region.h"
#include "sfizz/Layer.h"
#include "sfizz/SfzHelpers.h"
#include "sfizz/RandomGenerators.h"
#include "Catch.h"
using namespace Catch::literals;
using namespace sfz::literals;
using namespace sfz;

// The value to compare with lorand and hirand comes from a random generator, so
// the limits are only visible here
TEST_CASE("Random triggers", "Region triggers")
{
    RandomGenerators random;
    MidiState midiState { random };
    Region region { 0 };

    region.parseOpcode({ "sample", "*sine" });
    SECTION("lorand and hirand")
    {
        region.parseOpcode({ "key", "40" });
        region.parseOpcode({ "lorand", "0.35" });
        region.parseOpcode({ "hirand", "0.40" });
        Layer layer { region, midiState };
        REQUIRE(!layer.registerNoteOn(40, 64_norm, 0.34f));
        REQUIRE(layer.registerNoteOn(40, 64_norm, 0.35f));
        REQUIRE(layer.registerNoteOn(40, 64_norm, 0.36f));
        REQUIRE(layer.registerNoteOn(40, 64_norm, 0.37f));
        REQUIRE(layer.registerNoteOn(40, 64_norm, 0.38f));
        REQUIRE(layer.registerNoteOn(40, 64_norm, 0.39f));
        REQUIRE(!layer.registerNoteOn(40, 64_norm, 0.40f));
        REQUIRE(!layer.registerNoteOn(40, 64_norm, 0.41f));
    }

    SECTION("lorand and hirand on 1.0f")
    {
        region.parseOpcode({ "key", "40" });
        region.parseOpcode({ "lorand", "0.35" });
        Layer layer { region, midiState };
        REQUIRE(!layer.registerNoteOn(40, 64_norm, 0.34f));
        REQUIRE(layer.registerNoteOn(40, 64_norm, 0.35f));
        REQUIRE(layer.registerNoteOn(40, 64_norm, 1.0f));
    }

    SECTION("lorand and hirand with CC triggers")
    {
        region.parseOpcode({ "on_locc47", "64" });
        region.parseOpcode({ "on_hicc47", "68" });
        region.parseOpcode({ "hikey", "-1" });
        region.parseOpcode({ "lorand", "0.35" });
        region.parseOpcode({ "hirand", "0.40" });
        Layer layer { region, midiState };
        REQUIRE(!layer.registerCC(47, 64_norm, 0.0f));
        REQUIRE(!layer.registerCC(47, 64_norm, 0.34f));
        REQUIRE(layer.registerCC(47, 64_norm, 0.35f));
        REQUIRE(layer.registerCC(47, 64_norm, 0.36f));
        REQUIRE(layer.registerCC(47, 64_norm, 0.37f));
        REQUIRE(layer.registerCC(47, 64_norm, 0.38f));
        REQUIRE(layer.registerCC(47, 64_norm, 0.39f));
        REQUIRE(!layer.registerCC(47, 64_norm, 0.40f));
    }
}

TEST_CASE("[Triggers] The sostenuto pedal holds every key of a release region") // #1490
{
    RandomGenerators random;
    MidiState midiState { random };
    Region region { 0 };
    region.parseOpcode({ "sample", "*sine" });
    region.parseOpcode({ "trigger", "release" });

    SECTION("All the keys")
    {
        Layer layer { region, midiState };
        layer.reserveDelayedReleases();
        for (int key = 0; key < 128; ++key)
            midiState.noteOnEvent(0, key, 64_norm);

        layer.updateCCState(region.sostenutoCC, 127_norm);
        CHECK(layer.delayedSostenutoReleases_.size() == 128);
    }

    SECTION("No key")
    {
        region.parseOpcode({ "lokey", "60" });
        region.parseOpcode({ "hikey", "50" });
        Layer layer { region, midiState };
        layer.reserveDelayedReleases();
        CHECK(layer.delayedSostenutoReleases_.capacity() == 0);
    }
}
