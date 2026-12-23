// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Instrument.h"
#include "Logger.h"
#include "MathHelpers.h"
#include "MidiState.h"
#include "Region.h"
#include "SIMDHelpers.h"
#include "utility/Debug.h"
#include <absl/memory/memory.h>
#include <algorithm>

namespace sfz {

Instrument::Instrument(Resources& resources, double sampleRate, int samplesPerBlock, int numVoices)
    : controllerSource(absl::make_unique<ControllerSource>(resources, voiceManager, curves))
    , genLFO(absl::make_unique<LFOSource>(voiceManager))
    , genFlexEnvelope(absl::make_unique<FlexEnvelopeSource>(voiceManager))
    , genADSREnvelope(absl::make_unique<ADSREnvelopeSource>(voiceManager))
    , genChannelAftertouch(absl::make_unique<ChannelAftertouchSource>(voiceManager, resources.getMidiState()))
    , genPolyAftertouch(absl::make_unique<PolyAftertouchSource>(voiceManager, resources.getMidiState()))
{
    voiceManager.setLogger(&resources.getLogger());
    resetVoices(resources, numVoices, sampleRate, samplesPerBlock);
    modMatrix.setSampleRate(sampleRate);
    modMatrix.setSamplesPerBlock(samplesPerBlock);
    resetDefaultCCValues();
    addEffectBusesIfNecessary(0, sampleRate, samplesPerBlock);
}

Instrument::~Instrument()
{
    // The voices hold views on the regions and the sample data
    voiceManager.reset();
}

void Instrument::resetVoices(Resources& resources, int numVoices, double sampleRate, int samplesPerBlock)
{
    for (auto& set : sets)
        set->removeAllVoices();

    voiceManager.requireNumVoices(numVoices, resources);

    for (auto& voice : voiceManager) {
        voice.setSampleRate(static_cast<float>(sampleRate));
        voice.setSamplesPerBlock(samplesPerBlock);
    }

    applySettingsPerVoice();
}

void Instrument::applySettingsPerVoice()
{
    for (auto& voice : voiceManager) {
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
}

bool Instrument::stillSounds() const noexcept
{
    if (voiceManager.getNumActiveVoices() > 0)
        return true;

    for (const auto& outputBuses : effectBuses) {
        for (const auto& bus : outputBuses) {
            if (bus && bus->numEffects() > 0)
                return true;
        }
    }

    return false;
}

void Instrument::updateRetirement(bool silentBlock, int numFrames, float sampleRate) noexcept
{
    if (voiceManager.getNumActiveVoices() > 0) {
        retirement.silentFrames = 0;
        retirement.tailFrames = 0;
        return;
    }

    retirement.silentFrames = silentBlock ? retirement.silentFrames + numFrames : 0;
    retirement.tailFrames += numFrames;

    if (!stillSounds()
        || retirement.silentFrames >= static_cast<int>(config::retiringSilence * sampleRate)
        || retirement.tailFrames >= static_cast<int>(config::maxEffectTail * sampleRate))
        retirement.playingOut = false;
}

void Instrument::setSampleRate(double sampleRate)
{
    for (auto& voice : voiceManager)
        voice.setSampleRate(static_cast<float>(sampleRate));

    modMatrix.setSampleRate(sampleRate);
    for (auto& outputBuses : effectBuses) {
        for (auto& bus : outputBuses) {
            if (bus)
                bus->setSampleRate(sampleRate);
        }
    }
}

void Instrument::setSamplesPerBlock(int samplesPerBlock) noexcept
{
    for (auto& voice : voiceManager)
        voice.setSamplesPerBlock(samplesPerBlock);

    modMatrix.setSamplesPerBlock(samplesPerBlock);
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
    for (const Layer* layer : lastKeyswitchLists[noteNumber]) {
        if (!layer->isRemoved())
            return true;
    }

    return false;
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
    collectUsedCCsFromModulations(used, modMatrix);
    usedCCs = used;
}

void Instrument::setupModMatrix(Logger* logger)
{
    ModMatrix& mm = modMatrix;

    for (const LayerPtr& layerPtr : layers) {
        const Region& region = layerPtr->getRegion();

        for (const Region::Connection& conn : region.connections) {
            // skip CC connections which only carry smoothcc/stepcc/curvecc
            // parameters and were never given an explicit oncc depth
            if (!conn.sourceDepthSet)
                continue;

            ModGenerator* gen = nullptr;

            ModKey sourceKey = conn.source;
            ModKey targetKey = conn.target;

            // normalize the stepcc to 0-1
            if (sourceKey.id() == ModId::Controller) {
                ModKey::Parameters p = sourceKey.parameters();
                p.step = (conn.sourceDepth <= 0.0f) ? 0.0f :
                    (p.step / conn.sourceDepth);
                sourceKey = ModKey::createCC(p.cc, p.curve, p.smooth, p.step);
            }

            switch (sourceKey.id()) {
            case ModId::Controller:
            case ModId::PerVoiceController:
                gen = controllerSource.get();
                break;
            case ModId::AmpLFO:
            case ModId::PitchLFO:
            case ModId::FilLFO:
            case ModId::LFO:
                gen = genLFO.get();
                break;
            case ModId::Envelope:
                gen = genFlexEnvelope.get();
                break;
            case ModId::AmpEG:
            case ModId::PitchEG:
            case ModId::FilEG:
                gen = genADSREnvelope.get();
                break;
            case ModId::ChannelAftertouch:
                gen = genChannelAftertouch.get();
                break;
            case ModId::PolyAftertouch:
                gen = genPolyAftertouch.get();
                break;
            default:
                if (logger)
                    logger->log(LogMessage::Warning, "Unknown type of source generator");
                break;
            }

            ASSERT(gen);
            if (!gen)
                continue;

            ModMatrix::SourceId source = mm.registerSource(sourceKey, *gen);
            ModMatrix::TargetId target = mm.registerTarget(targetKey);

            ASSERT(source);
            if (!source) {
                if (logger)
                    logger->log(LogMessage::Warning, "Failed to register modulation source");
                continue;
            }

            ASSERT(target);
            if (!target) {
                if (logger)
                    logger->log(LogMessage::Warning, "Failed to register modulation target");
                continue;
            }

            if (!mm.connect(source, target, conn.sourceDepth, conn.sourceDepthMod, conn.velToDepth)) {
                if (logger)
                    logger->log(LogMessage::Warning, "Failed to connect modulation source and target");
                ASSERTFALSE;
            }
        }
    }

    mm.init();
}

} // namespace sfz
