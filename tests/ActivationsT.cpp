// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/Activations.h"
#include "sfizz/Layer.h"
#include "sfizz/MidiState.h"
#include "sfizz/RandomGenerators.h"
#include "sfizz/Region.h"
#include "Catch.h"
#include <vector>

namespace {

using Layers = std::vector<sfz::Layer*>;

Layers list(absl::Span<sfz::Layer* const> layers)
{
    return { layers.begin(), layers.end() };
}

} // namespace

TEST_CASE("[Activations] The layers are listed for the events of their regions")
{
    sfz::RandomGenerators random;
    sfz::MidiState midiState { random };
    sfz::Layer first { 0, "", midiState };
    sfz::Layer second { 1, "", midiState };
    sfz::Layer third { 2, "", midiState };
    sfz::Layer missing { 3, "", midiState };
    first.getRegion().keyRange = { 60, 62 };
    first.getRegion().ccConditions[20] = { 0.5f, 1.0f };
    // Both a trigger and a condition: listed once
    second.getRegion().keyRange = { 62, 127 };
    second.getRegion().ccConditions[20] = { 0.5f, 1.0f };
    second.getRegion().ccTriggers[20] = { 0.5f, 1.0f };
    third.getRegion().keyRange = { 62, 61 };
    third.getRegion().trigger = sfz::Trigger::release;
    missing.getRegion().sampleMissing = true;
    missing.getRegion().lastKeyswitch = 30;

    sfz::Activations activations;
    for (sfz::Layer* layer : { &first, &second, &third, &missing })
        activations.add(*layer);

    CHECK(activations.forNote(59).empty());
    CHECK(list(activations.forNote(60)) == Layers { &first });
    CHECK(list(activations.forNote(62)) == Layers { &first, &second });
    CHECK(list(activations.forNote(127)) == Layers { &second });
    CHECK(list(activations.forCC(20)) == Layers { &first, &second });
    CHECK(list(activations.forCC(64)) == Layers { &third });
    CHECK(list(activations.forCC(66)) == Layers { &third });
    CHECK(activations.forCC(21).empty());
    CHECK(!activations.isLastKeyswitch(30));
}

TEST_CASE("[Activations] The keyswitches follow the notes")
{
    sfz::RandomGenerators random;
    sfz::MidiState midiState { random };
    sfz::Layer layer { 0, "", midiState };
    sfz::Region& region = layer.getRegion();
    sfz::Activations activations;

    SECTION("No keyswitch")
    {
        activations.add(layer);
        CHECK(layer.isSwitchedOn());
    }

    SECTION("sw_last")
    {
        region.lastKeyswitchRange = { 30, 31 };
        activations.add(layer);
        CHECK(!layer.isSwitchedOn());
        CHECK(activations.isLastKeyswitch(31));
        CHECK(!activations.isLastKeyswitch(32));

        CHECK(activations.noteOn(31));
        CHECK(!activations.noteOn(31));
        activations.noteOff(31);
        CHECK(layer.isSwitchedOn());
        CHECK(activations.getCurrentSwitch() == 31);

        // Not a keyswitch
        CHECK(!activations.noteOn(40));
        CHECK(activations.getCurrentSwitch() == 31);
    }

    SECTION("sw_default")
    {
        activations.setCurrentSwitch(30);
        sfz::Layer second { 1, "", midiState };
        sfz::Layer third { 2, "", midiState };
        region.lastKeyswitch = 30;
        second.getRegion().lastKeyswitch = 31;
        third.getRegion().lastKeyswitchRange = { 29, 31 };
        activations.add(layer);
        activations.add(second);
        activations.add(third);
        CHECK(layer.isSwitchedOn());
        CHECK(!second.isSwitchedOn());
        CHECK(third.isSwitchedOn());
    }

    SECTION("sw_down")
    {
        region.downKeyswitch = 30;
        activations.add(layer);
        CHECK(!layer.isSwitchedOn());
        activations.noteOn(30);
        CHECK(layer.isSwitchedOn());
        activations.noteOff(30);
        CHECK(!layer.isSwitchedOn());

        // The key is already down
        midiState.noteOnEvent(0, 30, 1.0f);
        activations.resetKeyswitches(layer, &midiState);
        CHECK(layer.isSwitchedOn());
    }

    SECTION("sw_up")
    {
        region.upKeyswitch = 35;
        activations.add(layer);
        CHECK(layer.isSwitchedOn());
        activations.noteOn(35);
        CHECK(!layer.isSwitchedOn());
        activations.noteOff(35);
        CHECK(layer.isSwitchedOn());

        // The key is already down
        midiState.noteOnEvent(0, 35, 1.0f);
        activations.resetKeyswitches(layer, &midiState);
        CHECK(!layer.isSwitchedOn());
    }

    SECTION("sw_previous")
    {
        region.previousKeyswitch = 50;
        activations.add(layer);
        CHECK(!layer.isSwitchedOn());
        activations.noteOn(50);
        CHECK(!layer.isSwitchedOn());
        activations.setPreviousNote(50);
        CHECK(layer.isSwitchedOn());
        activations.setPreviousNote(51);
        CHECK(!layer.isSwitchedOn());
    }

    SECTION("Combined keyswitches")
    {
        sfz::Layer other { 1, "", midiState };
        region.lastKeyswitch = 30;
        region.downKeyswitch = 35;
        region.upKeyswitch = 36;
        other.getRegion().lastKeyswitch = 31;
        activations.setCurrentSwitch(30);
        activations.add(layer);
        activations.add(other);
        CHECK(!layer.isSwitchedOn());

        midiState.noteOnEvent(0, 35, 1.0f);
        activations.resetKeyswitches(layer, &midiState);
        CHECK(layer.isSwitchedOn());

        midiState.noteOnEvent(0, 36, 1.0f);
        activations.resetKeyswitches(layer, &midiState);
        CHECK(!layer.isSwitchedOn());

        midiState.noteOffEvent(0, 36, 0.0f);
        activations.resetKeyswitches(layer, &midiState);
        CHECK(layer.isSwitchedOn());

        activations.noteOn(31);
        CHECK(!layer.isSwitchedOn());
        activations.resetKeyswitches(layer, &midiState);
        CHECK(!layer.isSwitchedOn());
    }
}

TEST_CASE("[Activations] The keyswitches of the previous version of a file")
{
    sfz::RandomGenerators random;
    sfz::MidiState midiState { random };
    sfz::Layer layer { 0, "", midiState };
    layer.getRegion().lastKeyswitchRange = { 30, 33 };
    sfz::Activations previous;
    previous.add(layer);
    previous.noteOn(31);

    sfz::Layer first { 0, "", midiState };
    sfz::Layer second { 1, "", midiState };
    first.getRegion().lastKeyswitch = 30;
    second.getRegion().lastKeyswitch = 31;
    sfz::Activations activations;
    activations.setCurrentSwitch(30);
    activations.add(first);
    activations.add(second);
    CHECK(first.isSwitchedOn());

    activations.keepKeyswitches(previous);
    activations.resetKeyswitches(first, &midiState);
    activations.resetKeyswitches(second, &midiState);
    CHECK(!first.isSwitchedOn());
    CHECK(second.isSwitchedOn());
}
