// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Activations.h"
#include "Layer.h"
#include "MidiState.h"
#include "Region.h"
#include <absl/algorithm/container.h>

namespace sfz {

LayerEvents::LayerEvents(const Region& region) noexcept
{
    if (region.sampleMissing)
        return;

    usesLastKeyswitch = region.lastKeyswitchRange || region.lastKeyswitch;
    upKeyswitch = region.upKeyswitch;
    downKeyswitch = region.downKeyswitch;
    previousKeyswitch = region.previousKeyswitch;

    const auto setRange = [](BitArray<128>& keys, const UncheckedRange<uint8_t>& range) {
        for (unsigned key = range.getStart(); key <= range.getEnd() && key < keys.bit_size(); ++key)
            keys.set(key);
    };

    setRange(notes, region.keyRange);

    // The range replaces the single keyswitch
    if (region.lastKeyswitchRange)
        setRange(lastKeyswitches, *region.lastKeyswitchRange);
    else if (region.lastKeyswitch)
        lastKeyswitches.set(*region.lastKeyswitch);

    for (const auto& trigger : region.ccTriggers)
        ccs.set(trigger.cc);

    for (const auto& condition : region.ccConditions)
        ccs.set(condition.cc);

    if (region.trigger == Trigger::release) {
        ccs.set(region.sustainCC);
        ccs.set(region.sostenutoCC);
    }
}

namespace {

    using LayerViewVector = Activations::LayerViewVector;

    void insertLayer(LayerViewVector& list, Layer& layer)
    {
        const auto comesBefore = [](int index, const Layer* other) { return index < other->getIndex(); };
        list.insert(absl::c_upper_bound(list, layer.getIndex(), comesBefore), &layer);
    }

    void eraseLayer(LayerViewVector& list, const Layer& layer) noexcept
    {
        const auto it = absl::c_find(list, &layer);
        if (it != list.end())
            list.erase(it);
    }

    // Both return whether the lists changed
    template <size_t N>
    bool changeLists(std::array<LayerViewVector, N>& lists, Layer& layer,
        const BitArray<N>& before, const BitArray<N>& after)
    {
        bool changed = false;
        for (size_t i = 0; i < N; ++i) {
            if (before.test(i) == after.test(i))
                continue;

            changed = true;
            if (after.test(i))
                insertLayer(lists[i], layer);
            else
                eraseLayer(lists[i], layer);
        }

        return changed;
    }

    bool changeLists(std::array<LayerViewVector, 128>& lists, Layer& layer,
        absl::optional<uint8_t> before, absl::optional<uint8_t> after)
    {
        if (before == after)
            return false;

        if (before)
            eraseLayer(lists[*before], layer);

        if (after)
            insertLayer(lists[*after], layer);

        return true;
    }

    void switchLayers(const LayerViewVector& list, bool switched) noexcept
    {
        for (Layer* layer : list)
            layer->keySwitched_ = switched;
    }

} // namespace

void Activations::update(Layer& layer, const MidiState* pressedKeys)
{
    const LayerEvents& before = layer.events_;
    const LayerEvents events { layer.getRegion() };
    bool keyswitchesChanged = before.usesLastKeyswitch != events.usesLastKeyswitch
        || before.previousKeyswitch != events.previousKeyswitch;

    if (before.previousKeyswitch && !events.previousKeyswitch)
        eraseLayer(previousKeyswitch_, layer);
    else if (!before.previousKeyswitch && events.previousKeyswitch)
        insertLayer(previousKeyswitch_, layer);

    keyswitchesChanged |= changeLists(lastKeyswitch_, layer, before.lastKeyswitches, events.lastKeyswitches);
    keyswitchesChanged |= changeLists(upKeyswitch_, layer, before.upKeyswitch, events.upKeyswitch);
    keyswitchesChanged |= changeLists(downKeyswitch_, layer, before.downKeyswitch, events.downKeyswitch);
    changeLists(notes_, layer, before.notes, events.notes);
    changeLists(ccs_, layer, before.ccs, events.ccs);

    layer.events_ = events;
    if (keyswitchesChanged)
        resetKeyswitches(layer, pressedKeys);
}

void Activations::keepKeyswitches(const Activations& previous) noexcept
{
    playedSwitch_ = previous.playedSwitch_;
    previousNote_ = previous.previousNote_;
    if (playedSwitch_ && isLastKeyswitch(*playedSwitch_))
        currentSwitch_ = playedSwitch_;
}

void Activations::resetKeyswitches(Layer& layer, const MidiState* pressedKeys) noexcept
{
    const LayerEvents& events = layer.events_;
    layer.previousKeySwitched_ = !events.previousKeyswitch || events.previousKeyswitch == previousNote_;

    if (events.usesLastKeyswitch && currentSwitch_) {
        layer.keySwitched_ = events.lastKeyswitches.test(*currentSwitch_);
        return;
    }

    layer.keySwitched_ = !events.usesLastKeyswitch && !events.downKeyswitch;
    if (pressedKeys == nullptr)
        return;

    if (events.downKeyswitch && pressedKeys->isNotePressed(*events.downKeyswitch))
        layer.keySwitched_ = true;

    if (events.upKeyswitch && pressedKeys->isNotePressed(*events.upKeyswitch))
        layer.keySwitched_ = false;
}

bool Activations::noteOn(int note) noexcept
{
    const bool isSwitch = isLastKeyswitch(note);
    const bool newSwitch = isSwitch && currentSwitch_ != note;
    if (isSwitch)
        playedSwitch_ = static_cast<uint8_t>(note);

    if (newSwitch) {
        if (currentSwitch_)
            switchLayers(lastKeyswitch_[*currentSwitch_], false);

        currentSwitch_ = static_cast<uint8_t>(note);
    }

    switchLayers(lastKeyswitch_[note], true);
    switchLayers(upKeyswitch_[note], false);
    switchLayers(downKeyswitch_[note], true);
    return newSwitch;
}

void Activations::setPreviousNote(int note) noexcept
{
    previousNote_ = static_cast<uint8_t>(note);
    for (Layer* layer : previousKeyswitch_)
        layer->previousKeySwitched_ = layer->events_.previousKeyswitch == note;
}

void Activations::noteOff(int note) noexcept
{
    switchLayers(upKeyswitch_[note], true);
    switchLayers(downKeyswitch_[note], false);
}

} // namespace sfz
