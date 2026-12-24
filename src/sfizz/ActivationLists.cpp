// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ActivationLists.h"
#include "BitArray.h"
#include "Layer.h"
#include <absl/algorithm/container.h>

namespace sfz {

template <class F>
void ActivationLists::forEachListOf(const Layer& layer, F&& f)
{
    const Region& region = layer.getRegion();

    // The range replaces the single keyswitch
    if (region.lastKeyswitchRange) {
        const auto& range = *region.lastKeyswitchRange;
        for (unsigned note = range.getStart(); note <= range.getEnd() && note < lastKeyswitch.size(); ++note)
            f(lastKeyswitch[note]);
    } else if (region.lastKeyswitch) {
        f(lastKeyswitch[*region.lastKeyswitch]);
    }

    if (region.upKeyswitch)
        f(upKeyswitch[*region.upKeyswitch]);

    if (region.downKeyswitch)
        f(downKeyswitch[*region.downKeyswitch]);

    if (region.previousKeyswitch)
        f(previousKeyswitch);

    for (unsigned key = region.keyRange.getStart(); key <= region.keyRange.getEnd() && key < note.size(); ++key)
        f(note[key]);

    BitArray<config::numCCs> ccs;
    for (const auto& trigger : region.ccTriggers)
        ccs.set(trigger.cc);

    for (const auto& condition : region.ccConditions)
        ccs.set(condition.cc);

    if (region.trigger == Trigger::release) {
        ccs.set(region.sustainCC);
        ccs.set(region.sostenutoCC);
    }

    for (size_t i = 0; i < cc.size(); ++i) {
        if (ccs.test(i))
            f(cc[i]);
    }
}

void ActivationLists::add(Layer& layer)
{
    const auto comesBefore = [](int index, const Layer* other) { return index < other->getIndex(); };
    forEachListOf(layer, [&](LayerViewVector& list) {
        list.insert(absl::c_upper_bound(list, layer.getIndex(), comesBefore), &layer);
    });
}

void ActivationLists::remove(Layer& layer) noexcept
{
    forEachListOf(layer, [&](LayerViewVector& list) {
        const auto it = absl::c_find(list, &layer);
        if (it != list.end())
            list.erase(it);
    });
}

void ActivationLists::reserveFor(const Layer& layer, size_t size)
{
    forEachListOf(layer, [size](LayerViewVector& list) { list.reserve(size); });
}

void ActivationLists::takeRoom(ActivationLists& other) noexcept
{
    const auto take = [](LayerViewVector& list, LayerViewVector& larger) {
        if (larger.capacity() <= list.capacity())
            return;

        larger.assign(list.begin(), list.end());
        list.swap(larger);
    };
    const auto takeAll = [&take](auto& lists, auto& larger) {
        for (size_t i = 0; i < lists.size(); ++i)
            take(lists[i], larger[i]);
    };

    takeAll(lastKeyswitch, other.lastKeyswitch);
    takeAll(downKeyswitch, other.downKeyswitch);
    takeAll(upKeyswitch, other.upKeyswitch);
    take(previousKeyswitch, other.previousKeyswitch);
    takeAll(note, other.note);
    takeAll(cc, other.cc);
}

} // namespace sfz
