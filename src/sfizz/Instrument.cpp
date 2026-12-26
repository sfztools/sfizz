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

void Instrument::changeGroup(Region& region, int64_t group)
{
    if (region.group == group)
        return;

    addPolyphonyGroup(static_cast<int>(group));
    PolyphonyGroup& previous = voiceManager.getPolyphonyGroup(static_cast<int>(region.group));
    PolyphonyGroup& next = voiceManager.getPolyphonyGroup(static_cast<int>(group));
    region.group = group;
    forEachActiveVoice([&](Voice& voice) {
        if (voice.getRegion() == &region) {
            previous.removeVoice(&voice);
            next.registerVoice(&voice);
        }
    });
}

void Instrument::changeActivation(Layer& layer, absl::FunctionRef<void(Region&)> change)
{
    change(layer.getRegion());
    activations.update(layer, &layer.midiState_);
    const size_t maxDelayedReleases = layer.maxDelayedReleases();
    spareDelayedReleases_.makeRoomFor(layer.delayedSustainReleases_, maxDelayedReleases);
    spareDelayedReleases_.makeRoomFor(layer.delayedSostenutoReleases_, maxDelayedReleases);
    layer.reserveDelayedReleases();
    layer.syncWithMidiState(static_cast<float>(resources_.getBeatClock().getBeatsPerSecond()));
}

size_t Instrument::addFilter(Region& region)
{
    spareFilters_.makeRoom(region.filters);
    region.filters.emplace_back();
    maxFiltersAfterAdditions_ = max(maxFiltersAfterAdditions_, region.filters.size());
    equipVoicesForAdditions();
    return region.filters.size() - 1;
}

size_t Instrument::addEQ(Region& region)
{
    spareEQs_.makeRoom(region.equalizers);
    region.equalizers.emplace_back();
    maxEQsAfterAdditions_ = max(maxEQsAfterAdditions_, region.equalizers.size());
    equipVoicesForAdditions();
    return region.equalizers.size() - 1;
}

size_t Instrument::addFlexEG(Region& region)
{
    // The voices need no envelope for it: they only run the ones that the
    // modulation matrix knows, and messages can't connect the new one
    spareFlexEGs_.makeRoom(region.flexEGs);
    region.flexEGs.emplace_back();
    addFlexEGPoint(region.flexEGs.back());
    forEachActiveVoice([&](Voice& voice) {
        if (voice.getRegion() == &region)
            voice.updateFlexEGDescriptions();
    });
    return region.flexEGs.size() - 1;
}

size_t Instrument::addFlexEGPoint(FlexEGDescription& eg)
{
    spareFlexEGPoints_.makeRoom(eg.points);
    eg.points.emplace_back();
    return eg.points.size() - 2;
}

void Instrument::changeFlexEGShape(FlexEGPoint& point, float shape)
{
    std::shared_ptr<Curve> added;
    if (!point.needsSpareCurve()) {
        point.changeShape(shape, added);
    } else if (numSpareShapeCurves_ > 0) {
        point.changeShape(shape, spareShapeCurves_[--numSpareShapeCurves_]);
    } else {
        added = std::make_shared<Curve>();
        point.changeShape(shape, added);
    }
}

void Instrument::changeKeyswitchLabel(Region& region, absl::string_view label)
{
    if (!region.keyswitchLabel)
        region.keyswitchLabel.emplace();

    std::string& current = *region.keyswitchLabel;
    if (current.capacity() < label.size() && numSpareLabels_ > 0
        && spareLabels_[numSpareLabels_ - 1].capacity() >= label.size())
        current.swap(spareLabels_[--numSpareLabels_]);

    current.assign(label.data(), label.size());
}

void Instrument::reserveAdditions()
{
    activations.reserveAdditions(min(layers.size(), size_t { config::spareActivations }));
    voiceManager.reservePolyphonyGroups(config::sparePolyphonyGroups);
    // For the sustain and the sostenuto pedal, over any key range
    spareDelayedReleases_.reset(2 * min(layers.size(), size_t { config::spareReleaseRegions }),
        max(size_t { config::delayedReleaseVoices }, size_t { 128 }));

    spareLabels_.clear();
    spareLabels_.resize(min(layers.size(), size_t { config::spareLabels }));
    for (std::string& label : spareLabels_)
        label.reserve(config::spareLabelLength);

    numSpareLabels_ = spareLabels_.size();

    const size_t numRegions = min(layers.size(), size_t { config::spareRegions });
    spareFilters_.reset(numRegions, config::spareRegionCapacity);
    spareEQs_.reset(numRegions, config::spareRegionCapacity);
    spareFlexEGs_.reset(numRegions, config::spareRegionCapacity);
    spareFlexEGPoints_.reset(
        min(layers.size() * config::spareEnvelopesPerRegion, size_t { config::spareEnvelopes }),
        config::spareEnvelopeCapacity);

    std::apply([&](auto&... spares) {
        (spares.reset(config::spareCCMaps, config::spareRegionCapacity), ...);
    }, spareCCs_);

    spareShapeCurves_.clear();
    numSpareShapeCurves_ = min(layers.size() * config::spareEnvelopeCapacity, size_t { config::spareShapes });
    for (size_t i = 0; i < numSpareShapeCurves_; ++i)
        spareShapeCurves_.push_back(std::make_shared<Curve>());
}

void Instrument::equipVoicesForAdditions()
{
    if (maxFiltersAfterAdditions_ > settingsPerVoice.maxFilters + config::filtersPerVoice) {
        for (Voice& voice : voiceManager)
            voice.setMaxFiltersPerVoice(maxFiltersAfterAdditions_);
    }

    if (maxEQsAfterAdditions_ > settingsPerVoice.maxEQs + config::eqsPerVoice) {
        for (Voice& voice : voiceManager)
            voice.setMaxEQsPerVoice(maxEQsAfterAdditions_);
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

void Instrument::checkOffGroups(const Region* region, int delay, int number, bool chokedByCC)
{
    forEachActiveVoice([&](Voice& voice) {
        if (voice.checkOffGroup(region, delay, number)) {
            const TriggerEvent& event = voice.getTriggerEvent();
            if (event.type == TriggerEventType::NoteOn && !chokedByCC)
                noteOffDispatch(delay, event.number, event.value);
        }
    });
}

void Instrument::noteOffDispatch(int delay, int noteNumber, float velocity) noexcept
{
    const auto randValue = randNoteDistribution_(Random::randomGenerator);
    SisterVoiceRingBuilder ring;
    MidiState& midiState = resources_.getMidiState();
    const TriggerEvent triggerEvent { TriggerEventType::NoteOff, noteNumber, velocity };

    constexpr int noteOffExtendedCCs[] { ExtendedCCs::noteOffVelocity, ExtendedCCs::keyboardNoteNumber, ExtendedCCs::unipolarRandom, ExtendedCCs::bipolarRandom };
    for (int cc : noteOffExtendedCCs) {
        for (Layer* layer : activations.forCC(cc)) {
            layer->updateCCState(cc, midiState.getCCValue(cc));
        }
    }

    activations.noteOff(noteNumber);

    if (resources_.getTuning().isKeyMapped(noteNumber)) {
        for (Layer* layer : activations.forNote(noteNumber)) {
            const Region& region = layer->getRegion();
            if (layer->registerNoteOff(noteNumber, velocity, randValue)) {
                if (region.trigger == Trigger::release && !region.rtDead && !voiceManager.playingAttackVoice(&region))
                    continue;

                if (region.useTimerRange && !voiceManager.withinValidTimerRange(&region, midiState.getInternalClock() + delay, settingsPerVoice.sampleRate))
                    continue;

                checkOffGroups(&region, delay, noteNumber);
                startVoice(layer, delay, triggerEvent, ring);
            }
        }
    }
}

void Instrument::noteOnDispatch(int delay, int noteNumber, float velocity) noexcept
{
    const auto randValue = randNoteDistribution_(Random::randomGenerator);
    SisterVoiceRingBuilder ring;
    MidiState& midiState = resources_.getMidiState();

    if (activations.noteOn(noteNumber))
        resources_.getLogger().send(delay, LogMessage::Keyswitch, static_cast<int32_t>(noteNumber));

    constexpr int noteOnExtendedCCs[] { ExtendedCCs::noteOnVelocity, ExtendedCCs::keyboardNoteNumber, ExtendedCCs::keyboardNoteGate, ExtendedCCs::unipolarRandom, ExtendedCCs::bipolarRandom, ExtendedCCs::alternate, AriaExtendedCCs::keydelta, AriaExtendedCCs::absoluteKeydelta };
    for (int cc : noteOnExtendedCCs) {
        for (Layer* layer : activations.forCC(cc)) {
            layer->updateCCState(cc, midiState.getCCValue(cc));
        }
    }

    if (resources_.getTuning().isKeyMapped(noteNumber)) {
        for (Layer* layer : activations.forNote(noteNumber)) {
            if (layer->registerNoteOn(noteNumber, velocity, randValue)) {
                const Region& region = layer->getRegion();
                if (region.useTimerRange && !voiceManager.withinValidTimerRange(&region, midiState.getInternalClock() + delay, settingsPerVoice.sampleRate))
                    continue;

                checkOffGroups(&region, delay, noteNumber);
                TriggerEvent triggerEvent { TriggerEventType::NoteOn, noteNumber, velocity };
                startVoice(layer, delay, triggerEvent, ring);
            }
        }
    }

    activations.setPreviousNote(noteNumber);
}

void Instrument::startDelayedSustainReleases(Layer* layer, int delay, SisterVoiceRingBuilder& ring) noexcept
{
    const Region& region = layer->getRegion();
    const MidiState& midiState = resources_.getMidiState();

    if ((!region.rtDead && !voiceManager.playingAttackVoice(&region))
        || (region.useTimerRange && !voiceManager.withinValidTimerRange(&region, midiState.getInternalClock() + delay, settingsPerVoice.sampleRate))) {
        layer->delayedSustainReleases_.clear();
        return;
    }

    for (auto& note: layer->delayedSustainReleases_) {
        const TriggerEvent noteOffEvent { TriggerEventType::NoteOff, note.first, note.second };
        startVoice(layer, delay, noteOffEvent, ring);
    }

    layer->delayedSustainReleases_.clear();
}

void Instrument::startDelayedSostenutoReleases(Layer* layer, int delay, SisterVoiceRingBuilder& ring) noexcept
{
    const Region& region = layer->getRegion();
    const MidiState& midiState = resources_.getMidiState();

    if ((!region.rtDead && !voiceManager.playingAttackVoice(&region))
        || (region.useTimerRange && !voiceManager.withinValidTimerRange(&region, midiState.getInternalClock() + delay, settingsPerVoice.sampleRate))) {
        layer->delayedSostenutoReleases_.clear();
        return;
    }

    for (auto& note: layer->delayedSostenutoReleases_) {
        const TriggerEvent noteOffEvent { TriggerEventType::NoteOff, note.first, note.second };
        startVoice(layer, delay, noteOffEvent, ring);
    }
    layer->delayedSostenutoReleases_.clear();
}

void Instrument::ccDispatch(int delay, int ccNumber, float value, int extendedArg) noexcept
{
    SisterVoiceRingBuilder ring;
    TriggerEvent triggerEvent { TriggerEventType::CC, ccNumber, value };
    const auto randValue = randNoteDistribution_(Random::randomGenerator);
    MidiState& midiState = resources_.getMidiState();
    for (Layer* layer : activations.forCC(ccNumber)) {
        const Region& region = layer->getRegion();

        if (region.checkSustain && ccNumber == region.sustainCC && value < region.sustainThreshold)
            startDelayedSustainReleases(layer, delay, ring);

        if (region.checkSostenuto && ccNumber == region.sostenutoCC && value < region.sostenutoThreshold) {
            if (layer->sustainPressed_) {
                for (const auto& v: layer->delayedSostenutoReleases_)
                    layer->delaySustainRelease(v.first, v.second);

                layer->delayedSostenutoReleases_.clear();
            } else {
                startDelayedSostenutoReleases(layer, delay, ring);
            }
        }

        if (layer->registerCC(ccNumber, value, randValue, extendedArg)) {
            if (region.useTimerRange && !voiceManager.withinValidTimerRange(&region, midiState.getInternalClock() + delay, settingsPerVoice.sampleRate))
                continue;

            checkOffGroups(&region, delay, ccNumber, true);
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
    voice.setMaxFiltersPerVoice(settingsPerVoice.maxFilters + config::filtersPerVoice);
    voice.setMaxEQsPerVoice(settingsPerVoice.maxEQs + config::eqsPerVoice);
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

    for (const auto& outputBuses : effectBuses) {
        for (const auto& bus : outputBuses) {
            if (bus)
                bus->collectUsedCCs(ccs);
        }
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
    setDefaultHdcc(11, 1.0f);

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
    const size_t size = layers.size();
    if (size == 0 || !id.valid())
        return nullptr;

    // search a sequence of ordered identifiers with potential gaps
    size_t index = static_cast<size_t>(id.number());
    index = std::min(index, size - 1);

    while (index > 0 && layers[index]->getRegion().getId().number() > id.number())
        --index;

    return (layers[index]->getRegion().getId() == id) ?
        layers[index].get() : nullptr;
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
        collectUsedCCsFromRegion(used, layerPtr->getRegion());
        sustainOrSostenuto.set(layerPtr->region_.sustainCC);
        sustainOrSostenuto.set(layerPtr->region_.sostenutoCC);
    }
    collectUsedCCsFromModulations(used, *modMatrix);
    usedCCs = used;
}

} // namespace sfz
