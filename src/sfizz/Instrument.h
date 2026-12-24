// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once

#include "BitArray.h"
#include "CCMap.h"
#include "Config.h"
#include "Curve.h"
#include "Defaults.h"
#include "Effects.h"
#include "Filesystem.h"
#include "LabelTable.h"
#include "Layer.h"
#include "Opcode.h"
#include "RegionSet.h"
#include "SynthConfig.h"
#include "VoiceStealing.h"
#include "modulations/ModMatrix.h"
#include "modulations/sources/Controller.h"
#include "utility/NumericId.h"
#include <absl/types/optional.h>
#include <absl/types/span.h>
#include <array>
#include <memory>
#include <string>
#include <vector>

namespace sfz {

class Logger;
class MidiState;
class ModGenerator;
class Resources;
struct Region;
struct VoiceManager;

/**
 * @brief Everything that a loaded SFZ file defines: its regions and the runtime
 * state built from them.
 *
 * The synth holds the instrument it plays; loading a file builds a new one.
 * What does not depend on the file (voices, MIDI state, sample pool, the
 * parser's working state) stays in the synth.
 */
struct Instrument {
    using LayerPtr = std::unique_ptr<Layer>;
    using RegionSetPtr = std::unique_ptr<RegionSet>;
    using LayerViewVector = std::vector<Layer*>;
    using EffectBusPtr = std::unique_ptr<EffectBus>;

    Instrument(Resources& resources, VoiceManager& voiceManager, double sampleRate, int samplesPerBlock);
    ~Instrument();

    // Declared in destruction order (reverse): modMatrix is destroyed before
    // controllerSource, which is destroyed before curves.
    CurveSet curves { CurveSet::createPredefined() };
    // The controller source keeps a smoother for each CC modulation of the
    // regions; the other modulation sources have no per-file state.
    std::unique_ptr<ControllerSource> controllerSource;
    ModMatrix modMatrix;

    // Regions and their hierarchy
    std::vector<LayerPtr> layers;
    std::vector<RegionSetPtr> sets;
    int numGroups { 0 };
    int numMasters { 0 };

    // Layers to look at for each kind of event
    std::array<LayerViewVector, 128> lastKeyswitchLists;
    std::array<LayerViewVector, 128> downKeyswitchLists;
    std::array<LayerViewVector, 128> upKeyswitchLists;
    LayerViewVector previousKeyswitchLists;
    std::array<LayerViewVector, 128> noteActivationLists;
    std::array<LayerViewVector, config::numCCs> ccActivationLists;

    // Outputs and effect buses; the first index of the buses is the output,
    // then 0 is "main", 1-N are "fx1"-"fxN"
    int numOutputs { 1 };
    std::vector<std::vector<EffectBusPtr>> effectBuses;

    // The <effect> and <sample> headers as they were read, to save them back
    std::vector<std::vector<Opcode>> effectHeaders;
    std::vector<std::vector<Opcode>> sampleHeaders;

    // Names for the CC and notes as set by label_cc, label_key and sw_label
    LabelTable<uint16_t> ccLabels;
    LabelTable<uint8_t> keyLabels;
    LabelTable<uint8_t> keyswitchLabels;

    // Active sw_last keyswitch (set by sw_default or incoming keyswitch notes)
    absl::optional<uint8_t> currentSwitch;

    // Control opcodes
    fs::path rootDirectory;
    std::string rootPath;
    std::string image { "" };
    std::string imageControls { "" };
    int noteOffset { Default::noteOffset };
    int octaveOffset { Default::octaveOffset };
    bool transposeKeyswitches { Default::transposeKeyswitches };
    float minSampleRate { Default::minSampleRate };
    bool ramBased { config::loadInRam };
    StealingAlgorithm stealingAlgorithm { StealingAlgorithm::Oldest };
    bool releaseVoicesYield { Default::releaseVoicesYield };
    SelfChokeMode selfChokeMode { SelfChokeMode::Aria };
    absl::optional<bool> sustainCancelsRelease;
    std::vector<std::string> unknownOpcodes;

    // Distinct sample files that the regions read
    size_t numPreloadedSamples { 0 };

    // What the voices need to play the regions
    struct {
        size_t maxFilters { 0 };
        size_t maxEQs { 0 };
        size_t maxLFOs { 0 };
        size_t maxFlexEGs { 0 };
        bool havePitchEG { false };
        bool haveFilterEG { false };
        bool haveAmplitudeLFO { false };
        bool havePitchLFO { false };
        bool haveFilterLFO { false };
    } settingsPerVoice;

    // CCs: the set_cc values, the ones the regions use, and the ones the
    // file sets (so that omitted effect CCs keep the processor defaults)
    std::array<float, config::numCCs> defaultCCValues {};
    BitArray<config::numCCs> usedCCs;
    BitArray<128> sustainOrSostenuto;
    BitArray<config::numCCs> ccDefinedInFile;
    // CCs named by any opcode of the file, in any header, even an unknown one
    BitArray<config::numCCs> ccMentionedInFile;

    void setSampleRate(double sampleRate);
    void setSamplesPerBlock(int samplesPerBlock) noexcept;

    void addEffectBusesIfNecessary(uint16_t output, double sampleRate, int samplesPerBlock);
    EffectBus& getOrCreateEffectBus(uint16_t output, unsigned index, double sampleRate, int samplesPerBlock);
    absl::Span<const EffectBusPtr> getEffectBusesForOutput(uint16_t output) const noexcept;
    absl::Span<EffectBusPtr> getEffectBusesForOutput(uint16_t output) noexcept;
    void clearEffectBusInputs(unsigned numFrames) noexcept;
    void clearEffectBuses() noexcept;
    void notifyEffectBusesCC(int ccNumber, float value) noexcept;
    void syncEffectCCs(const MidiState& midiState, const BitArray<config::numCCs>& ccChangedByHost);

    /**
     * @brief Whether the CC controls the volume or the pan of the files which
     * don't mention it. Once mentioned it is an ordinary CC, starting at 0.
     */
    static constexpr bool hasImplicitTarget(int ccNumber) noexcept { return ccNumber == 7 || ccNumber == 10; }
    void collectMentionedCCs(const std::vector<Opcode>& opcodes) noexcept;

    void resetDefaultCCValues();
    void setDefaultHdcc(int ccNumber, float value) noexcept;
    void defineFileCC(int ccNumber, float value) noexcept;

    void setCurrentSwitch(uint8_t noteValue) noexcept;
    bool hasActiveKeyswitch(int noteNumber) const noexcept;

    Layer* getLayerById(NumericId<Region> id) const noexcept;

    template <class T>
    static void collectUsedCCsFromCCMap(BitArray<config::numCCs>& usedCCs, const CCMap<T>& map) noexcept
    {
        for (const auto& mod : map)
            usedCCs.set(mod.cc);
    }

    static void collectUsedCCsFromRegion(BitArray<config::numCCs>& usedCCs, const Region& region);
    static void collectUsedCCsFromModulations(BitArray<config::numCCs>& usedCCs, const ModMatrix& mm);
    void collectAllUsedCCs();

    void setupModMatrix(
        ModGenerator& genLFO,
        ModGenerator& genFlexEnvelope,
        ModGenerator& genADSREnvelope,
        ModGenerator& genChannelAftertouch,
        ModGenerator& genPolyAftertouch,
        Logger* logger = nullptr);
};

} // namespace sfz
