// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Activations.h"
#include "BitArray.h"
#include "Layer.h"
#include "MidiState.h"
#include "Region.h"

namespace sfz {

namespace {

    using LayerViewVector = Activations::LayerViewVector;

    void addToRange(std::array<LayerViewVector, 128>& lists, const UncheckedRange<uint8_t>& range, Layer& layer)
    {
        for (unsigned key = range.getStart(); key <= range.getEnd() && key < lists.size(); ++key)
            lists[key].push_back(&layer);
    }

    void switchLastKeyswitch(const LayerViewVector& list, bool switched) noexcept
    {
        for (Layer* layer : list) {
            layer->lastKeySwitched_ = switched;
            layer->updateKeySwitched();
        }
    }

    void switchDownKeyswitch(const LayerViewVector& list, bool switched) noexcept
    {
        for (Layer* layer : list) {
            layer->downKeySwitched_ = switched;
            layer->updateKeySwitched();
        }
    }

    void switchUpKeyswitch(const LayerViewVector& list, bool switched) noexcept
    {
        for (Layer* layer : list) {
            layer->upKeySwitched_ = switched;
            layer->updateKeySwitched();
        }
    }

} // namespace

void Activations::add(Layer& layer)
{
    const Region& region = layer.getRegion();
    if (region.sampleMissing)
        return;

    addToRange(notes_, region.keyRange, layer);

    // The range replaces the single keyswitch
    if (region.lastKeyswitchRange)
        addToRange(lastKeyswitch_, *region.lastKeyswitchRange, layer);
    else if (region.lastKeyswitch)
        lastKeyswitch_[*region.lastKeyswitch].push_back(&layer);

    if (region.upKeyswitch)
        upKeyswitch_[*region.upKeyswitch].push_back(&layer);

    if (region.downKeyswitch)
        downKeyswitch_[*region.downKeyswitch].push_back(&layer);

    if (region.previousKeyswitch)
        previousKeyswitch_.push_back(&layer);

    // The same CC can be there for several reasons
    BitArray<config::numCCs> ccs;
    for (const auto& trigger : region.ccTriggers)
        ccs.set(trigger.cc);

    for (const auto& condition : region.ccConditions)
        ccs.set(condition.cc);

    if (region.trigger == Trigger::release) {
        ccs.set(region.sustainCC);
        ccs.set(region.sostenutoCC);
    }

    for (size_t cc = 0; cc < ccs_.size(); ++cc) {
        if (ccs.test(cc))
            ccs_[cc].push_back(&layer);
    }

    resetKeyswitches(layer, nullptr);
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
    const Region& region = layer.getRegion();
    layer.previousKeySwitched_ = !region.previousKeyswitch || region.previousKeyswitch == previousNote_;

    const bool usesLastKeyswitch = region.lastKeyswitchRange || region.lastKeyswitch;
    layer.lastKeySwitched_ = !usesLastKeyswitch || (currentSwitch_ && (region.lastKeyswitchRange
        ? region.lastKeyswitchRange->containsWithEnd(*currentSwitch_)
        : region.lastKeyswitch == currentSwitch_));
    layer.downKeySwitched_ = !region.downKeyswitch
        || (pressedKeys && pressedKeys->isNotePressed(*region.downKeyswitch));
    layer.upKeySwitched_ = !region.upKeyswitch
        || !(pressedKeys && pressedKeys->isNotePressed(*region.upKeyswitch));
    layer.updateKeySwitched();
}

bool Activations::noteOn(int note) noexcept
{
    const bool isSwitch = isLastKeyswitch(note);
    const bool newSwitch = isSwitch && currentSwitch_ != note;
    if (isSwitch)
        playedSwitch_ = static_cast<uint8_t>(note);

    if (newSwitch) {
        if (currentSwitch_)
            switchLastKeyswitch(lastKeyswitch_[*currentSwitch_], false);

        currentSwitch_ = static_cast<uint8_t>(note);
    }

    switchLastKeyswitch(lastKeyswitch_[note], true);
    switchUpKeyswitch(upKeyswitch_[note], false);
    switchDownKeyswitch(downKeyswitch_[note], true);
    return newSwitch;
}

void Activations::setPreviousNote(int note) noexcept
{
    previousNote_ = static_cast<uint8_t>(note);
    for (Layer* layer : previousKeyswitch_)
        layer->previousKeySwitched_ = layer->getRegion().previousKeyswitch == note;
}

void Activations::noteOff(int note) noexcept
{
    switchUpKeyswitch(upKeyswitch_[note], true);
    switchDownKeyswitch(downKeyswitch_[note], false);
}

} // namespace sfz
