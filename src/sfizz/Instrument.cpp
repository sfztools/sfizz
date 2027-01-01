// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Instrument.h"
#include "BeatClock.h"
#include "FilePool.h"
#include "Logger.h"
#include "MathHelpers.h"
#include "MidiState.h"
#include "RandomGenerators.h"
#include "Region.h"
#include "Resources.h"
#include "SIMDHelpers.h"
#include "Tuning.h"
#include "utility/Debug.h"
#include <absl/container/flat_hash_map.h>
#include <algorithm>

namespace sfz {

Instrument::Instrument(Resources& resources, double sampleRate, int samplesPerBlock, int numVoices)
    : modMatrix(new ModMatrix(resources, voiceManager, curves))
    , resources_(resources)
{
    releaseEvents_.reserve(config::maxVoices);
    voiceManager.setLogger(&resources.getLogger());
    settingsPerVoice.sampleRate = static_cast<float>(sampleRate);
    settingsPerVoice.samplesPerBlock = samplesPerBlock;
    resetVoices(numVoices);
    modMatrix->setSampleRate(sampleRate);
    modMatrix->setSamplesPerBlock(samplesPerBlock);
    resetDefaultCCValues();
    addEffectBusesIfNecessary(0, sampleRate, samplesPerBlock);
}

Instrument::~Instrument()
{
    // The voices hold views on the regions and the sample data
    forEachActiveVoice([](Voice& voice) { voice.reset(); });
}

void Instrument::resetVoices(int numVoices)
{
    for (auto& set : sets)
        set->removeAllVoices();

    voiceManager.requireNumVoices(numVoices, resources_);
    applySettingsPerVoice();
}

void Instrument::addPolyphonyGroup(int group, absl::optional<unsigned> polyphony)
{
    if (polyphony)
        voiceManager.setGroupPolyphony(group, *polyphony);
    else
        voiceManager.ensureNumPolyphonyGroups(group);
}

void Instrument::startFromKeys(const Instrument* previousVersion) noexcept
{
    const MidiState& midiState = resources_.getMidiState();
    if (previousVersion != nullptr) {
        activations.keepKeyswitches(previousVersion->activations);
        noteCounts_ = previousVersion->noteCounts_;
    }

    // The number of notes below each key, to count the ones of any range
    std::array<int, 129> notesBelow {};
    for (size_t key = 0; key < noteCounts_.size(); ++key)
        notesBelow[key + 1] = notesBelow[key] + noteCounts_[key];

    for (const LayerPtr& layer : layers) {
        activations.resetKeyswitches(*layer, &midiState);
        const auto& keyRange = layer->getRegion().keyRange;
        if (keyRange.isValid())
            layer->setSequenceCounter(notesBelow[keyRange.getEnd() + 1] - notesBelow[keyRange.getStart()]);
    }
}

void Instrument::startVoice(Layer* layer, int delay, const TriggerEvent& triggerEvent, SisterVoiceRingBuilder& ring) noexcept
{
    const Region& region = layer->getRegion();

    if (!voiceManager.checkPolyphony(&region, delay, triggerEvent))
        return;

    Voice* selectedVoice = voiceManager.findFreeVoice();
    if (selectedVoice == nullptr)
        return;

    selectedVoice->reset();
    if (selectedVoice->startVoice(*this, *layer, delay, triggerEvent)) {
        ring.addVoiceToRing(selectedVoice);
    } else {
        // Clean up immediately, so the main render loop doesn't try to process it (and it's also available again)
        selectedVoice->reset();
    }
}

void Instrument::checkOffGroups(const Region* region, int delay, int number)
{
    forEachActiveVoice([&](Voice& voice) {
        voice.checkOffGroup(region, delay, number);
    });
}

void Instrument::noteOffDispatch(int delay, const TriggerEvent& triggerEvent, bool wasPressed) noexcept
{
    const auto randValue = resources_.getRandom().eventValue(0.0f, 1.0f);
    SisterVoiceRingBuilder ring;
    MidiState& midiState = resources_.getMidiState();
    const int key = triggerEvent.key;

    constexpr int noteOffExtendedCCs[] { ExtendedCCs::noteOffVelocity, ExtendedCCs::keyboardNoteNumber, ExtendedCCs::unipolarRandom, ExtendedCCs::bipolarRandom };
    for (int cc : noteOffExtendedCCs) {
        for (Layer* layer : activations.forCC(cc)) {
            layer->updateCCState(cc, midiState.getCCValue(cc));
        }
    }

    activations.noteOff(key);
    releaseLayers_.clear();

    const auto triggerLayer = [&](Layer* layer, SisterVoiceRingBuilder& targetRing) {
        const Region& region = layer->getRegion();
        if (region.useTimerRange && !voiceManager.withinValidTimerRange(&region, midiState.getInternalClock() + delay, settingsPerVoice.sampleRate))
            return;

        checkOffGroups(&region, delay, triggerEvent.number);
        startVoice(layer, delay, triggerEvent, targetRing);
    };

    // The tuning doesn't apply to a note with its own pitch
    if (triggerEvent.pitch || resources_.getTuning().isKeyMapped(key)) {
        for (Layer* layer : activations.forNote(key)) {
            const Region& region = layer->getRegion();
            if (!wasPressed && region.trigger != Trigger::release_key)
                continue;

            if (!layer->registerNoteOff(triggerEvent, randValue))
                continue;

            if (region.trigger == Trigger::release && !region.rtDead) {
                releaseLayers_.push_back(layer);
                continue;
            }

            triggerLayer(layer, ring);
        }

        if (!releaseLayers_.empty()) {
            forEachActiveVoice([&](Voice& voice) {
                const TriggerEvent attackEvent = voice.getTriggerEvent();
                if (attackEvent.type != TriggerEventType::NoteOn
                    || attackEvent.number != triggerEvent.number || attackEvent.key != key
                    || !voice.eligibleForRelease()) {
                    return;
                }

                SisterVoiceRingBuilder attackRing;
                for (Layer* layer : releaseLayers_) {
                    const Region& region = layer->getRegion();
                    if (!region.velocityRange.containsWithEnd(attackEvent.value))
                        continue;

                    triggerLayer(layer, attackRing);
                }
            });
        }
    }

    releaseLayers_.clear();
}

void Instrument::noteOnDispatch(int delay, const TriggerEvent& triggerEvent) noexcept
{
    const int key = triggerEvent.key;
    const auto randValue = resources_.getRandom().eventValue(0.0f, 1.0f);
    SisterVoiceRingBuilder ring;
    MidiState& midiState = resources_.getMidiState();

    if (activations.noteOn(key))
        resources_.getLogger().send(delay, LogMessage::Keyswitch, static_cast<int32_t>(key));

    constexpr int noteOnExtendedCCs[] { ExtendedCCs::noteOnVelocity, ExtendedCCs::keyboardNoteNumber, ExtendedCCs::keyboardNoteGate, ExtendedCCs::unipolarRandom, ExtendedCCs::bipolarRandom, ExtendedCCs::alternate, AriaExtendedCCs::keydelta, AriaExtendedCCs::absoluteKeydelta };
    for (int cc : noteOnExtendedCCs) {
        for (Layer* layer : activations.forCC(cc)) {
            layer->updateCCState(cc, midiState.getCCValue(cc));
        }
    }

    // The tuning doesn't apply to a note with its own pitch
    if (triggerEvent.pitch || resources_.getTuning().isKeyMapped(key)) {
        ++noteCounts_[key];
        for (Layer* layer : activations.forNote(key)) {
            if (layer->registerNoteOn(triggerEvent, randValue)) {
                const Region& region = layer->getRegion();
                if (region.useTimerRange && !voiceManager.withinValidTimerRange(&region, midiState.getInternalClock() + delay, settingsPerVoice.sampleRate))
                    continue;

                checkOffGroups(&region, delay, triggerEvent.number);
                startVoice(layer, delay, triggerEvent, ring);
            }
        }
    }

    activations.setPreviousNote(key);
}

void Instrument::startDelayedReleases(int delay, SisterVoiceRingBuilder& ring) noexcept
{
    if (delayedReleases_.empty())
        return;

    const MidiState& midiState = resources_.getMidiState();
    releaseEvents_.clear();
    forEachActiveVoice([&](Voice& voice) {
        const TriggerEvent attackEvent = voice.getTriggerEvent();
        if (attackEvent.type == TriggerEventType::NoteOn && voice.eligibleForRelease())
            releaseEvents_.push_back(attackEvent);
    });

    std::sort(releaseEvents_.begin(), releaseEvents_.end(), [](const TriggerEvent& a, const TriggerEvent& b) {
        return a.noteOnId < b.noteOnId;
    });

    size_t writeIdx = 0;
    for (DelayedRelease& entry : delayedReleases_) {
        const Region& region = entry.layer->getRegion();
        if (region.useTimerRange && !voiceManager.withinValidTimerRange(&region, midiState.getInternalClock() + delay, settingsPerVoice.sampleRate)) {
            entry.notes->clear();
            continue;
        }

        if (region.rtDead) {
            for (const TriggerEvent& noteOff : *entry.notes)
                startVoice(entry.layer, delay, noteOff, ring);

            entry.notes->clear();
            continue;
        }

        delayedReleases_[writeIdx++] = entry;
    }

    delayedReleases_.resize(writeIdx);

    for (const TriggerEvent& attackEvent : releaseEvents_) {
        SisterVoiceRingBuilder attackRing;
        for (const DelayedRelease& entry : delayedReleases_) {
            const Region& region = entry.layer->getRegion();
            if (!region.keyRange.containsWithEnd(attackEvent.key)
                || !region.velocityRange.containsWithEnd(attackEvent.value)) {
                continue;
            }

            const auto noteOff = std::find_if(entry.notes->begin(), entry.notes->end(), [&](const TriggerEvent& event) {
                return event.number == attackEvent.number && event.key == attackEvent.key;
            });
            if (noteOff != entry.notes->end()) {
                // The pitch of the note can have changed since its start
                const TriggerEvent noteOffEvent { TriggerEventType::NoteOff, attackEvent.number, attackEvent.value,
                    attackEvent.key, noteOff->pitch };
                startVoice(entry.layer, delay, noteOffEvent, attackRing);
            }
        }
    }

    for (DelayedRelease& entry : delayedReleases_)
        entry.notes->clear();

    delayedReleases_.clear();
    releaseEvents_.clear();
}

void Instrument::ccDispatch(int delay, int ccNumber, float value, int extendedArg) noexcept
{
    SisterVoiceRingBuilder ring;
    TriggerEvent triggerEvent { TriggerEventType::CC, ccNumber, value };
    const auto randValue = resources_.getRandom().eventValue(0.0f, 1.0f);
    MidiState& midiState = resources_.getMidiState();
    delayedReleases_.clear();
    for (Layer* layer : activations.forCC(ccNumber)) {
        const Region& region = layer->getRegion();
        const bool releaseSustain = region.checkSustain && ccNumber == region.sustainCC && value < region.sustainThreshold;
        if (releaseSustain && !layer->delayedSustainReleases_.empty())
            delayedReleases_.push_back({ layer, &layer->delayedSustainReleases_ });

        if (region.checkSostenuto && ccNumber == region.sostenutoCC && value < region.sostenutoThreshold) {
            if (layer->sustainPressed_ && !releaseSustain) {
                for (const TriggerEvent& noteOff : layer->delayedSostenutoReleases_)
                    layer->delaySustainRelease(noteOff);

                layer->delayedSostenutoReleases_.clear();
            } else if (!layer->delayedSostenutoReleases_.empty()) {
                delayedReleases_.push_back({ layer, &layer->delayedSostenutoReleases_ });
            }
        }
    }

    startDelayedReleases(delay, ring);

    for (Layer* layer : activations.forCC(ccNumber)) {
        const Region& region = layer->getRegion();
        if (layer->registerCC(ccNumber, value, randValue, extendedArg)) {
            if (region.useTimerRange && !voiceManager.withinValidTimerRange(&region, midiState.getInternalClock() + delay, settingsPerVoice.sampleRate))
                continue;

            checkOffGroups(&region, delay, ccNumber);
            startVoice(layer, delay, triggerEvent, ring);
        }
    }
}

void Instrument::applyVoiceHints()
{
    voiceManager.setStealingAlgorithm(stealingAlgorithm);
    voiceManager.setReleaseVoicesYield(releaseVoicesYield);
}

void Instrument::applySettingsPerVoice()
{
    for (auto& voice : voiceManager)
        applySettingsPerVoice(voice);
}

void Instrument::applySettingsPerVoice(Voice& voice) const
{
    // Before the LFOs and envelopes, which take the voice's sample rate
    voice.setSampleRate(settingsPerVoice.sampleRate);
    voice.setSamplesPerBlock(settingsPerVoice.samplesPerBlock);
    voice.setMaxFiltersPerVoice(settingsPerVoice.maxFilters);
    voice.setMaxEQsPerVoice(settingsPerVoice.maxEQs);
    voice.setMaxLFOsPerVoice(settingsPerVoice.maxLFOs);
    voice.setMaxFlexEGsPerVoice(settingsPerVoice.maxFlexEGs);
    voice.setPitchEGEnabledPerVoice(settingsPerVoice.havePitchEG);
    voice.setFilterEGEnabledPerVoice(settingsPerVoice.haveFilterEG);
    voice.setAmplitudeLFOEnabledPerVoice(settingsPerVoice.haveAmplitudeLFO);
    voice.setPitchLFOEnabledPerVoice(settingsPerVoice.havePitchLFO);
    voice.setFilterLFOEnabledPerVoice(settingsPerVoice.haveFilterLFO);
}

std::vector<Voice> Instrument::makeVoices(int first, int last)
{
    std::vector<Voice> voices = voiceManager.makeVoices(first, last, resources_);
    for (Voice& voice : voices)
        applySettingsPerVoice(voice);

    return voices;
}

void Instrument::collectPreloads()
{
    releaseLayers_.clear();
    releaseLayers_.reserve(layers.size());
    releaseEvents_.clear();
    delayedReleases_.clear();
    delayedReleases_.reserve(2 * layers.size());
    preloads.clear();
    absl::flat_hash_map<FileId, size_t> indices;
    for (const LayerPtr& layer : layers) {
        Region& region = layer->getRegion();
        // The embedded samples have no path, and are always loaded in full
        if (region.isOscillator() || !region.sampleData || region.sampleData->key.path.empty())
            continue;

        const auto inserted = indices.emplace(region.sampleId, preloads.size());
        if (inserted.second) {
            preloads.emplace_back();
            preloads.back().sampleId = region.sampleId;
            preloads.back().data = region.sampleData;
        }

        Preload& preload = preloads[inserted.first->second];
        preload.maxOffset = std::max(preload.maxOffset, region.getMaxOffset());
        preload.regions.push_back(&region);
    }
}

bool Instrument::stillSounds() const noexcept
{
    return hasActiveVoices() || effectsFed;
}

void Instrument::startRetirement(uint64_t order) noexcept
{
    retirement.playingOut = true;
    retirement.order = order;
    retirement.silentFrames = 0;
    retirement.tailFrames = 0;
}

void Instrument::updateRetirement(bool silentBlock, int numFrames, const SynthConfig& config) noexcept
{
    if (hasActiveVoices()) {
        retirement.silentFrames = 0;
        retirement.tailFrames = 0;
        return;
    }

    retirement.silentFrames = silentBlock ? retirement.silentFrames + numFrames : 0;
    retirement.tailFrames += numFrames;

    if (!effectsFed
        || retirement.silentFrames >= static_cast<int>(config.retiringSilenceTime * settingsPerVoice.sampleRate)
        || retirement.tailFrames >= static_cast<int>(config.retiringMaxTail * settingsPerVoice.sampleRate))
        retirement.playingOut = false;
}

void Instrument::makeHeldCCs()
{
    BitArray<config::numCCs> ccs = usedCCs;
    for (size_t cc = 0; cc < sustainOrSostenuto.bit_size(); ++cc) {
        if (sustainOrSostenuto.test(cc))
            ccs.set(cc);
    }

    heldCCs.clear();
    for (int cc = 0; cc < config::numCCs; ++cc) {
        if (ccs.test(cc))
            heldCCs.push_back({ cc, MidiState::makeEventVector(settingsPerVoice.samplesPerBlock), HeldCC::State::released });
    }
}

Instrument::HeldCC* Instrument::findHeldCC(int cc) noexcept
{
    const auto it = absl::c_lower_bound(heldCCs, cc, [](const HeldCC& held, int number) { return held.cc < number; });
    return it != heldCCs.end() && it->cc == cc ? &*it : nullptr;
}

void Instrument::holdCC(int cc, const MidiState& midiState) noexcept
{
    HeldCC* held = findHeldCC(cc);
    if (held == nullptr)
        return;

    // If the CC was already held, or still ramps from a held value, the
    // instrument has its own events
    if (held->state == HeldCC::State::released) {
        const EventVector& events = midiState.getCCEvents(cc);
        held->events.assign(events.begin(), events.end());
    }

    held->state = HeldCC::State::held;
}

BitArray<config::numCCs> Instrument::getHeldCCs() const noexcept
{
    BitArray<config::numCCs> ccs;
    for (const HeldCC& held : heldCCs) {
        if (held.state == HeldCC::State::held)
            ccs.set(held.cc);
    }

    return ccs;
}

void Instrument::releaseHeldCC(const MidiState& midiState, int delay, int cc, float value) noexcept
{
    HeldCC* held = findHeldCC(cc);
    if (held == nullptr || held->state == HeldCC::State::released)
        return;

    held->state = HeldCC::State::following;
    midiState.ccEvent(held->events, delay, cc, value);
}

void Instrument::resetFollowingCCs(const MidiState& midiState, int delay,
    const std::array<float, config::numCCs>& values) noexcept
{
    for (HeldCC& held : heldCCs) {
        if (held.state == HeldCC::State::following)
            midiState.ccEvent(held.events, delay, held.cc, values[held.cc]);
    }
}

void Instrument::swapHeldCCs(MidiState& midiState) noexcept
{
    for (HeldCC& held : heldCCs) {
        if (held.state != HeldCC::State::released)
            midiState.swapCCEvents(held.cc, held.events);
    }
}

void Instrument::flushHeldCCs(int numFrames) noexcept
{
    for (HeldCC& held : heldCCs) {
        if (held.state == HeldCC::State::released)
            continue;

        const bool ramping = MidiState::flushEvents(held.events, numFrames);
        if (held.state == HeldCC::State::following && !ramping)
            held.state = HeldCC::State::released;
    }
}

void Instrument::finishHeldCCRamps() noexcept
{
    for (HeldCC& held : heldCCs) {
        if (held.state == HeldCC::State::following)
            held.state = HeldCC::State::released;
        else if (held.state == HeldCC::State::held)
            held.events.assign(1, { 0, held.events.back().value });
    }
}

void Instrument::setSampleRate(double sampleRate)
{
    settingsPerVoice.sampleRate = static_cast<float>(sampleRate);
    for (auto& voice : voiceManager)
        voice.setSampleRate(static_cast<float>(sampleRate));

    modMatrix->setSampleRate(sampleRate);
    for (auto& outputBuses : effectBuses) {
        for (auto& bus : outputBuses) {
            if (bus)
                bus->setSampleRate(sampleRate);
        }
    }
}

void Instrument::updateOversampling()
{
    int factor = 1;
    while (factor < config::maxOversampling && settingsPerVoice.sampleRate * factor < minSampleRate)
        factor *= 2;

    if (factor != oversampling)
        resources_.getLogger().log(LogMessage::Info, "Oversampling sample playback by %d", factor);

    // The buffer pool is sized for the largest factor, so that a load never
    // has to resize it while the audio thread uses it
    oversampling = factor;
}

void Instrument::setSamplesPerBlock(int samplesPerBlock) noexcept
{
    settingsPerVoice.samplesPerBlock = samplesPerBlock;
    for (auto& voice : voiceManager)
        voice.setSamplesPerBlock(samplesPerBlock);

    modMatrix->setSamplesPerBlock(samplesPerBlock);
    for (HeldCC& held : heldCCs)
        held.events = MidiState::makeEventVector(samplesPerBlock);

    for (auto& outputBuses : effectBuses) {
        for (auto& bus : outputBuses) {
            if (bus)
                bus->setSamplesPerBlock(samplesPerBlock);
        }
    }
}

void Instrument::addEffectBusesIfNecessary(uint16_t output, double sampleRate, int samplesPerBlock)
{
    while (effectBuses.size() <= output) {
        // Add output
        effectBuses.emplace_back();
        auto& buses = effectBuses.back();
        // Add an empty main bus on output
        buses.emplace_back(new EffectBus);
        buses[0]->setGainToMain(1.0);
        buses[0]->setSamplesPerBlock(samplesPerBlock);
        buses[0]->setSampleRate(sampleRate);
        buses[0]->clearInputs(samplesPerBlock);
    }
}

EffectBus& Instrument::getOrCreateEffectBus(uint16_t output, unsigned index, double sampleRate, int samplesPerBlock)
{
    addEffectBusesIfNecessary(output, sampleRate, samplesPerBlock);
    if (index + 1 > effectBuses[output].size())
        effectBuses[output].resize(index + 1);

    EffectBusPtr& bus = effectBuses[output][index];
    if (!bus) {
        bus.reset(new EffectBus);
        bus->setSampleRate(sampleRate);
        bus->setSamplesPerBlock(samplesPerBlock);
        bus->clearInputs(samplesPerBlock);
    }

    return *bus;
}

absl::Span<const Instrument::EffectBusPtr> Instrument::getEffectBusesForOutput(uint16_t output) const noexcept
{
    if (output >= effectBuses.size())
        return {};

    return absl::MakeConstSpan(effectBuses[output]);
}

absl::Span<Instrument::EffectBusPtr> Instrument::getEffectBusesForOutput(uint16_t output) noexcept
{
    if (output >= effectBuses.size())
        return {};

    return absl::MakeSpan(effectBuses[output]);
}

void Instrument::clearEffectBusInputs(unsigned numFrames) noexcept
{
    for (auto& outputBuses : effectBuses) {
        for (auto& bus : outputBuses) {
            if (bus)
                bus->clearInputs(numFrames);
        }
    }
}

void Instrument::clearEffectBuses() noexcept
{
    for (auto& outputBuses : effectBuses) {
        for (auto& bus : outputBuses) {
            if (bus)
                bus->clear();
        }
    }

    effectsFed = false;
}

void Instrument::notifyEffectBusesCC(int ccNumber, float value) noexcept
{
    for (auto& outputBuses : effectBuses) {
        for (auto& bus : outputBuses) {
            if (bus)
                bus->setCC(ccNumber, value);
        }
    }
}

void Instrument::syncEffectCCs(const MidiState& midiState, const BitArray<config::numCCs>& ccChangedByHost)
{
    const BitArray<config::numCCs> ccsToSync = ccDefinedInFile | ccChangedByHost;
    for (auto& outputBuses : effectBuses) {
        for (auto& bus : outputBuses) {
            if (bus)
                bus->syncInitialCCs(midiState, ccsToSync);
        }
    }
}

void Instrument::resetDefaultCCValues()
{
    fill(absl::MakeSpan(defaultCCValues), 0.0f);
    setDefaultHdcc(7, normalizeCC(100));
    setDefaultHdcc(10, 0.5f);

    ccLabels.set(7, "Volume");
    ccLabels.set(10, "Pan");
    ccLabels.set(11, "Expression");
}

void Instrument::collectMentionedCCs(const std::vector<Opcode>& opcodes) noexcept
{
    for (const Opcode& opcode : opcodes) {
        if (const auto cc = opcode.getTrailingCC())
            ccMentionedInFile.set(*cc);
    }
}

void Instrument::setDefaultHdcc(int ccNumber, float value) noexcept
{
    ASSERT(ccNumber >= 0);
    ASSERT(ccNumber < config::numCCs);
    defaultCCValues[ccNumber] = value;
}

void Instrument::defineFileCC(int ccNumber, float value) noexcept
{
    setDefaultHdcc(ccNumber, value);
    ccDefinedInFile.set(ccNumber);
}

void Instrument::setCurrentSwitch(uint8_t noteValue) noexcept
{
    if (transposeKeyswitches)
        activations.setCurrentSwitch(offsetAndClampKey(noteValue, 12 * octaveOffset + noteOffset));
    else
        activations.setCurrentSwitch(noteValue);
}

Layer* Instrument::getLayerById(NumericId<Region> id) const noexcept
{
    // The identifiers are the indices of the layers
    if (!id.valid() || static_cast<size_t>(id.number()) >= layers.size())
        return nullptr;

    return layers[id.number()].get();
}

void Instrument::collectUsedCCsFromRegion(BitArray<config::numCCs>& usedCCs, const Region& region)
{
    collectUsedCCsFromCCMap(usedCCs, region.delayCC);
    collectUsedCCsFromCCMap(usedCCs, region.offsetCC);
    collectUsedCCsFromCCMap(usedCCs, region.endCC);
    collectUsedCCsFromCCMap(usedCCs, region.loopStartCC);
    collectUsedCCsFromCCMap(usedCCs, region.loopEndCC);
    collectUsedCCsFromCCMap(usedCCs, region.amplitudeEG.ccAttack);
    collectUsedCCsFromCCMap(usedCCs, region.amplitudeEG.ccRelease);
    collectUsedCCsFromCCMap(usedCCs, region.amplitudeEG.ccDecay);
    collectUsedCCsFromCCMap(usedCCs, region.amplitudeEG.ccDelay);
    collectUsedCCsFromCCMap(usedCCs, region.amplitudeEG.ccHold);
    collectUsedCCsFromCCMap(usedCCs, region.amplitudeEG.ccStart);
    collectUsedCCsFromCCMap(usedCCs, region.amplitudeEG.ccSustain);

    collectUsedCCsFromCCMap(usedCCs, region.ampVeltrackCC);
    collectUsedCCsFromCCMap(usedCCs, region.pitchVeltrackCC);
    for (const auto& filter : region.filters)
        collectUsedCCsFromCCMap(usedCCs, filter.veltrackCC);

    if (region.pitchEG) {
        collectUsedCCsFromCCMap(usedCCs, region.pitchEG->ccAttack);
        collectUsedCCsFromCCMap(usedCCs, region.pitchEG->ccRelease);
        collectUsedCCsFromCCMap(usedCCs, region.pitchEG->ccDecay);
        collectUsedCCsFromCCMap(usedCCs, region.pitchEG->ccDelay);
        collectUsedCCsFromCCMap(usedCCs, region.pitchEG->ccHold);
        collectUsedCCsFromCCMap(usedCCs, region.pitchEG->ccStart);
        collectUsedCCsFromCCMap(usedCCs, region.pitchEG->ccSustain);
    }

    if (region.filterEG) {
        collectUsedCCsFromCCMap(usedCCs, region.filterEG->ccAttack);
        collectUsedCCsFromCCMap(usedCCs, region.filterEG->ccRelease);
        collectUsedCCsFromCCMap(usedCCs, region.filterEG->ccDecay);
        collectUsedCCsFromCCMap(usedCCs, region.filterEG->ccDelay);
        collectUsedCCsFromCCMap(usedCCs, region.filterEG->ccHold);
        collectUsedCCsFromCCMap(usedCCs, region.filterEG->ccStart);
        collectUsedCCsFromCCMap(usedCCs, region.filterEG->ccSustain);
    }

    for (const LFODescription& lfo : region.lfos) {
        collectUsedCCsFromCCMap(usedCCs, lfo.phaseCC);
        collectUsedCCsFromCCMap(usedCCs, lfo.delayCC);
        collectUsedCCsFromCCMap(usedCCs, lfo.fadeCC);
    }
    for (const FlexEGDescription& flexEG : region.flexEGs) {
        for (const FlexEGPoint& point : flexEG.points) {
            collectUsedCCsFromCCMap(usedCCs, point.ccTime);
            collectUsedCCsFromCCMap(usedCCs, point.ccLevel);
        }
    }
    collectUsedCCsFromCCMap(usedCCs, region.ccConditions);
    collectUsedCCsFromCCMap(usedCCs, region.ccTriggers);
    collectUsedCCsFromCCMap(usedCCs, region.crossfadeCCInRange);
    collectUsedCCsFromCCMap(usedCCs, region.crossfadeCCOutRange);
}

void Instrument::collectUsedCCsFromModulations(BitArray<config::numCCs>& usedCCs, const ModMatrix& mm)
{
    class CCSourceCollector : public ModMatrix::KeyVisitor {
    public:
        explicit CCSourceCollector(BitArray<config::numCCs>& used)
            : used_(used)
        {
        }

        bool visit(const ModKey& key) override
        {
            if (key.id() == ModId::Controller)
                used_.set(key.parameters().cc);

            return true;
        }
        BitArray<config::numCCs>& used_;
    };

    CCSourceCollector vtor(usedCCs);
    mm.visitSources(vtor);
}

void Instrument::collectAllUsedCCs()
{
    BitArray<config::numCCs> used;
    sustainOrSostenuto.clear();
    for (const LayerPtr& layerPtr : layers) {
        if (layerPtr->getRegion().sampleMissing)
            continue;

        collectUsedCCsFromRegion(used, layerPtr->getRegion());
        sustainOrSostenuto.set(layerPtr->region_.sustainCC);
        sustainOrSostenuto.set(layerPtr->region_.sostenutoCC);
    }
    collectUsedCCsFromModulations(used, *modMatrix);

    for (const auto& outputBuses : effectBuses) {
        for (const auto& bus : outputBuses) {
            if (bus)
                bus->collectUsedCCs(used);
        }
    }

    usedCCs = used;
}

} // namespace sfz
