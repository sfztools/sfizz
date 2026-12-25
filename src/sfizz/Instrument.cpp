// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Instrument.h"
#include "FilePool.h"
#include "Logger.h"
#include "MathHelpers.h"
#include "MidiState.h"
#include "Region.h"
#include "Resources.h"
#include "SIMDHelpers.h"
#include "utility/Debug.h"
#include <absl/algorithm/container.h>
#include <absl/container/flat_hash_map.h>
#include <absl/container/flat_hash_set.h>
#include <algorithm>
#include <tuple>

namespace sfz {

Instrument::Instrument(Resources& resources, double sampleRate, int samplesPerBlock, int numVoices)
    : modulations(std::make_shared<ModulationSet>(resources, voiceManager, curves))
{
    voiceManager.setLogger(&resources.getLogger());
    settingsPerVoice.sampleRate = static_cast<float>(sampleRate);
    settingsPerVoice.samplesPerBlock = samplesPerBlock;
    resetVoices(resources, numVoices);
    modulations->setSampleRate(sampleRate);
    modulations->setSamplesPerBlock(samplesPerBlock);
    resetDefaultCCValues();
    addEffectBusesIfNecessary(0, sampleRate, samplesPerBlock);
}

Instrument::~Instrument()
{
    // The voices hold views on the regions and the sample data
    forEachActiveVoice([](Voice& voice) { voice.reset(); });
}

void Instrument::resetVoices(Resources& resources, int numVoices)
{
    for (auto& set : sets)
        set->removeAllVoices();

    voiceManager.requireNumVoices(numVoices, resources);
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

void Instrument::changeActivation(Layer& layer, float tempo, absl::FunctionRef<void(Region&)> change)
{
    Region& region = layer.getRegion();
    const auto keyswitches = [&region] {
        return std::make_tuple(region.lastKeyswitch, region.lastKeyswitchRange,
            region.upKeyswitch, region.downKeyswitch, region.previousKeyswitch);
    };

    const auto previousKeyswitches = keyswitches();
    activationLists.remove(layer);
    change(region);
    activationLists.add(layer);
    layer.reserveDelayedReleases();
    if (keyswitches() != previousKeyswitches)
        layer.resetKeyswitches(currentSwitch);

    layer.syncWithMidiState(tempo);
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

std::vector<Voice> Instrument::makeVoices(Resources& resources, int first, int last)
{
    std::vector<Voice> voices = voiceManager.makeVoices(first, last, resources);
    for (Voice& voice : voices)
        applySettingsPerVoice(voice);

    return voices;
}

void Instrument::addPreloads(absl::Span<const LayerPtr> added, FilePool& filePool)
{
    absl::flat_hash_map<FileId, size_t> indices;
    for (size_t i = 0; i < preloads.size(); ++i)
        indices.emplace(preloads[i].sampleId, i);

    for (const LayerPtr& layer : added) {
        Region& region = layer->getRegion();
        if (region.isOscillator() || !region.sampleData)
            continue;

        const auto inserted = indices.emplace(region.sampleId, preloads.size());
        if (inserted.second) {
            preloads.emplace_back();
            preloads.back().sampleId = region.sampleId;
        }

        Preload& preload = preloads[inserted.first->second];
        if (preload.data != region.sampleData) {
            // The audio thread must not drop the last reference when the regions
            // which have the previous data get another one
            if (preload.data)
                filePool.releaseWhenUnused(std::move(preload.data));

            preload.data = region.sampleData;
        }

        preload.maxOffset = std::max(preload.maxOffset, region.getMaxOffset());
        preload.regions.push_back(&region);
    }
}

void Instrument::removePreload(const Region& region)
{
    for (Preload& preload : preloads)
        preload.regions.erase(std::remove(preload.regions.begin(), preload.regions.end(), &region), preload.regions.end());

    preloads.erase(std::remove_if(preloads.begin(), preloads.end(),
        [](const Preload& preload) { return preload.regions.empty(); }), preloads.end());
}

void Instrument::updateControlRegions()
{
    RegionTable& table = controlRegions;
    table.layers.clear();
    table.usedCCs.clear();
    table.sustainOrSostenuto.clear();
    for (const LayerPtr& layer : layers) {
        table.layers.push_back(layer.get());
        if (!layer)
            continue;

        table.usedCCs = table.usedCCs | layer->usedCCs;
        table.sustainOrSostenuto = table.sustainOrSostenuto | layer->pedalCCs;
    }

    absl::flat_hash_set<const FileData*> samples;
    for (const Preload& preload : preloads)
        samples.insert(preload.data.get());

    table.numPreloadedSamples = samples.size();
}

void Instrument::freeRemovedLayers()
{
    const uint64_t applied = lastUpdate.load(std::memory_order_acquire);
    removedLayers.erase(std::remove_if(removedLayers.begin(), removedLayers.end(),
        [applied](const RemovedLayer& removed) {
            return removed.update <= applied && !removed.layer->hasVoices();
        }), removedLayers.end());
}

void Instrument::resetSmoothers() noexcept
{
    // The other sets start again from the MIDI state at their next cycle
    modulations->controllerSource.resetSmoothers();
    modulations->ended = ++cycle;
}

void Instrument::beginCycle(unsigned numFrames) noexcept
{
    ++cycle;
    beginModulations(*modulations, numFrames);
}

void Instrument::beginModulations(ModulationSet& set, unsigned numFrames) noexcept
{
    if (set.cycle == cycle)
        return;

    // The smoothers of a set do not follow the CCs while none of its voices play
    if (set.ended + 1 != cycle)
        set.controllerSource.resetSmoothers(true);

    set.cycle = cycle;
    set.modMatrix.beginCycle(numFrames);
}

void Instrument::endCycle() noexcept
{
    // Only go through the voices which still play for the sets of the added
    // regions: the control thread can free the others
    modulations->modMatrix.endCycle();
    modulations->ended = cycle;
    forEachActiveVoice([this](Voice& voice) {
        ModulationSet& set = *voice.getLayer()->modulations;
        if (set.cycle == cycle && set.ended != cycle) {
            set.modMatrix.endCycle();
            set.ended = cycle;
        }
    });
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

std::vector<Instrument::HeldCC> Instrument::makeHeldCCs(const BitArray<config::numCCs>& others)
{
    BitArray<config::numCCs> ccs = controlRegions.usedCCs | others;
    const BitArray<128>& pedals = controlRegions.sustainOrSostenuto;
    for (size_t cc = 0; cc < pedals.bit_size(); ++cc) {
        if (pedals.test(cc))
            ccs.set(cc);
    }

    bool hasNewCCs = false;
    for (int cc = 0; cc < config::numCCs; ++cc)
        hasNewCCs = hasNewCCs || (ccs.test(cc) && !controlHeldCCs.test(cc));

    std::vector<HeldCC> held;
    if (!hasNewCCs)
        return held;

    controlHeldCCs = controlHeldCCs | ccs;
    for (int cc = 0; cc < config::numCCs; ++cc) {
        if (controlHeldCCs.test(cc))
            held.push_back({ cc, MidiState::makeEventVector(settingsPerVoice.samplesPerBlock), HeldCC::State::released });
    }

    return held;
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

    // Those of the file, then those of the regions added since
    modulations->setSampleRate(sampleRate);
    forEachLayer([sampleRate](Layer& layer) { layer.modulations->setSampleRate(sampleRate); });
    for (auto& outputBuses : effectBuses) {
        for (auto& bus : outputBuses) {
            if (bus)
                bus->setSampleRate(sampleRate);
        }
    }
}

void Instrument::setSamplesPerBlock(int samplesPerBlock) noexcept
{
    settingsPerVoice.samplesPerBlock = samplesPerBlock;
    for (auto& voice : voiceManager)
        voice.setSamplesPerBlock(samplesPerBlock);

    modulations->setSamplesPerBlock(samplesPerBlock);
    forEachLayer([samplesPerBlock](Layer& layer) { layer.modulations->setSamplesPerBlock(samplesPerBlock); });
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
    addEffectBuses(effectBuses, output, sampleRate, samplesPerBlock);
}

void Instrument::addEffectBuses(std::vector<std::vector<EffectBusPtr>>& effectBuses,
    uint16_t output, double sampleRate, int samplesPerBlock)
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
        currentSwitch = offsetAndClampKey(noteValue, 12 * octaveOffset + noteOffset);
    else
        currentSwitch = noteValue;
}

bool Instrument::hasActiveKeyswitch(int noteNumber) const noexcept
{
    return !activationLists.lastKeyswitch[noteNumber].empty();
}

Layer* Instrument::getLayerById(NumericId<Region> id) const noexcept
{
    // The regions which replaced others are not in the order of their ids
    const auto it = absl::c_find_if(layers, [id](const LayerPtr& layer) {
        return layer && layer->getRegion().getId() == id;
    });
    return id.valid() && it != layers.end() ? it->get() : nullptr;
}

bool Instrument::VoiceSettings::addRegion(const Region& region) noexcept
{
    bool grew = false;
    const auto raise = [&grew](auto& value, auto needed) {
        if (needed > value) {
            value = needed;
            grew = true;
        }
    };

    raise(maxFilters, region.filters.size());
    raise(maxEQs, region.equalizers.size());
    raise(maxLFOs, region.lfos.size());
    raise(maxFlexEGs, region.flexEGs.size());
    raise(havePitchEG, region.pitchEG.has_value());
    raise(haveFilterEG, region.filterEG.has_value());
    raise(haveAmplitudeLFO, region.amplitudeLFO.has_value());
    raise(havePitchLFO, region.pitchLFO.has_value());
    raise(haveFilterLFO, region.filterLFO.has_value());
    return grew;
}

BitArray<config::numCCs> Instrument::findUsedCCs(const Region& region)
{
    BitArray<config::numCCs> usedCCs;
    collectUsedCCsFromRegion(usedCCs, region);
    for (const Region::Connection& connection : region.connections) {
        if (connection.sourceDepthSet && connection.source.id() == ModId::Controller)
            usedCCs.set(connection.source.parameters().cc);
    }

    return usedCCs;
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

} // namespace sfz
