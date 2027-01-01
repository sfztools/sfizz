// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Layer.h"
#include "Region.h"
#include "utility/Debug.h"
#include "utility/SwapAndPop.h"
#include <absl/algorithm/container.h>
#include <algorithm>

namespace sfz {

Layer::Layer(int regionNumber, absl::string_view defaultPath, const MidiState& midiState)
    : midiState_(midiState), index_(regionNumber), region_(regionNumber, defaultPath)
{
    initializeActivations();
}

Layer::Layer(const Region& region, const MidiState& midiState)
    : midiState_(midiState), index_(region.getId().number()), region_(region)
{
    initializeActivations();
}

Layer::~Layer()
{
}

void Layer::initializeActivations()
{
    const Region& region = region_;

    lastKeySwitched_ = !region.lastKeyswitch && !region.lastKeyswitchRange;
    downKeySwitched_ = !region.downKeyswitch;
    upKeySwitched_ = true;
    previousKeySwitched_ = !region.usesPreviousKeySwitches();
    sequenceSwitched_ = !region.usesSequenceSwitches;
    pitchSwitched_ = true;
    bpmSwitched_ = true;
    aftertouchSwitched_ = true;
    programSwitched_ = true;
    ccSwitched_.set();
}

void Layer::reserveDelayedReleases()
{
    if (region_.trigger != Trigger::release)
        return;

    // No note triggers the region, and the length would wrap around
    if (!region_.keyRange.isValid())
        return;

    // The range includes its end
    const auto numKeys = static_cast<unsigned>(region_.keyRange.length()) + 1;
    const auto size = std::max(config::delayedReleaseVoices, numKeys);
    delayedSustainReleases_.reserve(size);
    delayedSostenutoReleases_.reserve(size);
}

bool Layer::isSwitchedOn() const noexcept
{
    return lastKeySwitched_ && downKeySwitched_ && upKeySwitched_
        && previousKeySwitched_ && sequenceSwitched_ && pitchSwitched_
        && programSwitched_ && bpmSwitched_ && aftertouchSwitched_ && ccSwitched_.all();
}

void Layer::setSequenceCounter(int numNotes) noexcept
{
    sequenceCounter_ = numNotes;
    // The switch is the one of the last note
    if (numNotes > 0)
        sequenceSwitched_ = ((numNotes - 1) % region_.sequenceLength) == region_.sequencePosition - 1;
}

bool Layer::registerNoteOn(const TriggerEvent& event, float randValue) noexcept
{
    const int noteNumber = event.number;
    float velocity = event.value;
    ASSERT(velocity >= 0.0f && velocity <= 1.0f);

    const Region& region = region_;

    const bool keyOk = region.keyRange.containsWithEnd(event.key);
    if (keyOk) {
        // Sequence activation
        sequenceSwitched_ =
            ((sequenceCounter_++ % region.sequenceLength) == region.sequencePosition - 1);
    }

    const bool polyAftertouchActive =
        region.polyAftertouchRange.containsWithEnd(midiState_.getPolyAftertouch(noteNumber));

    if (!isSwitchedOn() || !polyAftertouchActive)
        return false;

    if (!region.triggerOnNote)
        return false;

    if (region.velocityOverride == VelocityOverride::previous)
        velocity = midiState_.getVelocityOverride();

    const bool velOk = region.velocityRange.containsWithEnd(velocity);
    const bool randOk = region.randRange.contains(randValue) || (randValue >= 1.0f && region.randRange.isValid() && region.randRange.getEnd() >= 1.0f);
    const bool firstLegatoNote = (region.trigger == Trigger::first && midiState_.getActiveNotes() == 1);
    const bool attackTrigger = (region.trigger == Trigger::attack);
    const bool notFirstLegatoNote = (region.trigger == Trigger::legato && midiState_.getActiveNotes() > 1);

    return keyOk && velOk && randOk && (attackTrigger || firstLegatoNote || notFirstLegatoNote);
}

bool Layer::registerNoteOff(const TriggerEvent& event, float randValue) noexcept
{
    const int noteNumber = event.number;
    const float velocity = event.value;
    ASSERT(velocity >= 0.0f && velocity <= 1.0f);

    const Region& region = region_;

    const bool polyAftertouchActive =
        region.polyAftertouchRange.containsWithEnd(midiState_.getPolyAftertouch(noteNumber));

    if (!isSwitchedOn() || !polyAftertouchActive)
        return false;

    if (!region.triggerOnNote)
        return false;

    // Prerequisites

    const bool keyOk = region.keyRange.containsWithEnd(event.key);
    const bool velOk = region.velocityRange.containsWithEnd(velocity);
    const bool randOk = region.randRange.contains(randValue) || (randValue >= 1.0f && region.randRange.isValid() && region.randRange.getEnd() >= 1.0f);

    if (!(velOk && keyOk && randOk))
        return false;

    // Release logic

    if (region.trigger == Trigger::release_key)
        return true;

    if (region.trigger == Trigger::release) {
        const bool sostenutoed = isNoteSostenutoed(noteNumber);

        TriggerEvent delayedRelease = event;
        delayedRelease.value = midiState_.getNoteVelocity(noteNumber);

        if (sostenutoed && !sostenutoPressed_) {
            removeFromSostenutoReleases(noteNumber);
            if (sustainPressed_)
                delaySustainRelease(delayedRelease);
        }

        if (!sostenutoPressed_ || !sostenutoed) {
            if (sustainPressed_)
                delaySustainRelease(delayedRelease);
            else
                return true;
        }
    }

    return false;
}

void Layer::updateCCState(int ccNumber, float ccValue) noexcept
{
    const Region& region = region_;

    if (ccNumber == region.sustainCC)
        sustainPressed_ = region.checkSustain && ccValue >= region.sustainThreshold;

    if (ccNumber == region.sostenutoCC) {
        const bool newState = region.checkSostenuto && ccValue >= region.sostenutoThreshold;
        if (!sostenutoPressed_ && newState)
            storeSostenutoNotes();

        if (!newState && sostenutoPressed_)
            delayedSostenutoReleases_.clear();

        sostenutoPressed_ = newState;
    }

    const auto conditions = region.ccConditions.get(ccNumber);

    if (!conditions)
        return;

    ccSwitched_.set(ccNumber, conditions->containsWithEnd(ccValue));
}

void Layer::syncWithMidiState(float beatsPerMinute) noexcept
{
    // Only these CCs change the state of the layer
    const Region& region = region_;
    updateCCState(region.sustainCC, midiState_.getCCValue(region.sustainCC));
    if (region.sostenutoCC != region.sustainCC)
        updateCCState(region.sostenutoCC, midiState_.getCCValue(region.sostenutoCC));

    for (const auto& condition : region.ccConditions) {
        if (condition.cc != region.sustainCC && condition.cc != region.sostenutoCC)
            updateCCState(condition.cc, midiState_.getCCValue(condition.cc));
    }

    registerPitchWheel(midiState_.getPitchBend());
    registerAftertouch(midiState_.getChannelAftertouch());
    registerTempo(beatsPerMinute);
    registerProgramChange(midiState_.getProgram());
}

bool Layer::registerCC(int ccNumber, float ccValue, float randValue, int extendedArg) noexcept
{
    const Region& region = region_;

    updateCCState(ccNumber, ccValue);

    if (!region.triggerOnCC)
        return false;

    const bool randOk = region.randRange.contains(randValue)
        || (randValue >= 1.0f && region.randRange.isValid() && region.randRange.getEnd() >= 1.0f);

    if (!randOk)
        return false;

    if (auto triggerRange = region.ccTriggers.get(ccNumber)) {
        if (!triggerRange->containsWithEnd(ccValue))
            return false;

        // only respect this polyAT trigger if the note number is one of ours
        if (ccNumber == ExtendedCCs::polyphonicAftertouch && extendedArg >= 0 && !region.keyRange.containsWithEnd(extendedArg)) {
            return false;
        }

        sequenceSwitched_ =
            ((sequenceCounter_++ % region.sequenceLength) == region.sequencePosition - 1);

        if (isSwitchedOn() && (ccNumber == ExtendedCCs::polyphonicAftertouch || ccValue != midiState_.getCCValue(ccNumber)))
            return true;
    }

    return false;
}

void Layer::registerPitchWheel(float pitch) noexcept
{
    pitchSwitched_ = region_.bendRange.containsWithEnd(pitch);
}

void Layer::registerProgramChange(int program) noexcept
{
    programSwitched_ = region_.programRange.containsWithEnd(program);
}

void Layer::registerAftertouch(float aftertouch) noexcept
{
    aftertouchSwitched_ = region_.aftertouchRange.containsWithEnd(aftertouch);
}

void Layer::registerTempo(float beatsPerMinute) noexcept
{
    bpmSwitched_ = region_.bpmRange.containsWithEnd(beatsPerMinute);
}

void Layer::delaySustainRelease(const TriggerEvent& noteOff) noexcept
{
    if (delayedSustainReleases_.size() == delayedSustainReleases_.capacity())
        return;

    delayedSustainReleases_.push_back(noteOff);
}

void Layer::delaySostenutoRelease(const TriggerEvent& noteOff) noexcept
{
    if (delayedSostenutoReleases_.size() == delayedSostenutoReleases_.capacity())
        return;

    delayedSostenutoReleases_.push_back(noteOff);
}

void Layer::removeFromSostenutoReleases(int noteNumber) noexcept
{
    swapAndPopFirst(delayedSostenutoReleases_, [=](const TriggerEvent& noteOff) {
        return noteOff.number == noteNumber;
    });
}

void Layer::storeSostenutoNotes() noexcept
{
    ASSERT(delayedSostenutoReleases_.empty());
    const Region& region = region_;
    for (int note = 0; note < 128; ++note) {
        if (midiState_.isNotePressed(note) && region.keyRange.containsWithEnd(midiState_.getNoteKey(note)))
            delaySostenutoRelease(midiState_.getNoteOffEvent(note));
    }
}


bool Layer::isNoteSustained(int noteNumber) const noexcept
{
    return absl::c_find_if(delayedSustainReleases_, [=](const TriggerEvent& noteOff) {
        return noteOff.number == noteNumber;
    }) != delayedSustainReleases_.end();
}

bool Layer::isNoteSostenutoed(int noteNumber) const noexcept
{
    return absl::c_find_if(delayedSostenutoReleases_, [=](const TriggerEvent& noteOff) {
        return noteOff.number == noteNumber;
    }) != delayedSostenutoReleases_.end();
}

} // namespace sfz
