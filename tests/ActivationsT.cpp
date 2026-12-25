// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/Activations.h"
#include "sfizz/Layer.h"
#include "sfizz/MidiState.h"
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

TEST_CASE("[Activations] The lists follow the changes of a region")
{
    sfz::MidiState midiState;
    sfz::Layer layer { 0, "", midiState };
    sfz::Region& region = layer.getRegion();
    region.keyRange = { 60, 62 };
    region.ccConditions[20] = { 0.5f, 1.0f };
    region.upKeyswitch = 30;

    sfz::Activations activations;
    activations.update(layer);
    CHECK(activations.forNote(59).empty());
    CHECK(list(activations.forNote(60)) == Layers { &layer });
    CHECK(list(activations.forNote(62)) == Layers { &layer });
    CHECK(list(activations.forCC(20)) == Layers { &layer });
    CHECK(activations.forCC(64).empty());
    CHECK(activations.upKeyswitch[30] == Layers { &layer });

    // Any number of changes before the update
    region.keyRange = { 10, 20 };
    region.keyRange = { 62, 63 };
    region.ccConditions = decltype(region.ccConditions) {};
    region.trigger = sfz::Trigger::release;
    region.upKeyswitch = 31;
    region.previousKeyswitch = 32;
    activations.update(layer);
    CHECK(activations.forNote(10).empty());
    CHECK(activations.forNote(60).empty());
    CHECK(list(activations.forNote(62)) == Layers { &layer });
    CHECK(list(activations.forNote(63)) == Layers { &layer });
    CHECK(activations.forCC(20).empty());
    CHECK(list(activations.forCC(64)) == Layers { &layer });
    CHECK(activations.upKeyswitch[30].empty());
    CHECK(activations.upKeyswitch[31] == Layers { &layer });
    CHECK(activations.previousKeyswitch == Layers { &layer });

    // An update without a change lists nothing twice
    activations.update(layer);
    CHECK(list(activations.forNote(62)) == Layers { &layer });
}

TEST_CASE("[Activations] The lists stay in the order of the indices")
{
    sfz::MidiState midiState;
    sfz::Layer first { 0, "", midiState };
    sfz::Layer second { 1, "", midiState };
    sfz::Layer third { 2, "", midiState };

    sfz::Activations activations;
    activations.update(third);
    activations.update(first);
    activations.update(second);
    CHECK(list(activations.forNote(60)) == Layers { &first, &second, &third });

    second.getRegion().keyRange = { 0, 10 };
    activations.update(second);
    CHECK(list(activations.forNote(60)) == Layers { &first, &third });

    second.getRegion().keyRange = { 0, 127 };
    activations.update(second);
    CHECK(list(activations.forNote(60)) == Layers { &first, &second, &third });
}
