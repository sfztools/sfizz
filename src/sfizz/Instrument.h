// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once

#include "Config.h"
#include "Curve.h"
#include "Defaults.h"
#include "Effects.h"
#include "FilePool.h"
#include "Layer.h"
#include "RegionSet.h"
#include "Synth.h"
#include "BitArray.h"
#include "modulations/ModMatrix.h"
#include "modulations/sources/Controller.h"
#include "parser/Parser.h"
#include <array>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace sfz {

/**
 * @brief Everything that a loaded SFZ file defines: its regions and the state
 * built from them.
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

    // Modulations of the regions, and the curves they use. Voices reach them
    // through Resources, which points to the ones of the current instrument.
    ModMatrix modMatrix;
    CurveSet curves { CurveSet::createPredefined() };
    // The controller source keeps a smoother for each CC modulation of the
    // regions; the other modulation sources have no per-file state
    std::unique_ptr<ControllerSource> controllerSource;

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
    std::vector<CCNamePair> ccLabels;
    std::map<int, size_t> ccLabelsMap;
    std::vector<NoteNamePair> keyLabels;
    std::map<int, size_t> keyLabelsMap;
    std::vector<NoteNamePair> keyswitchLabels;
    std::map<int, size_t> keyswitchLabelsMap;

    // Control opcodes
    std::string rootPath;
    std::string defaultPath { "" };
    std::string image { "" };
    std::string imageControls { "" };
    int noteOffset { Default::noteOffset };
    int octaveOffset { Default::octaveOffset };
    bool transposeKeyswitches { Default::transposeKeyswitches };
    float minSampleRate { Default::minSampleRate };
    bool ramBased { config::loadInRam };
    std::vector<std::string> unknownOpcodes;

    // Samples embedded with <sample>, handed to the file loader at the end of the load
    absl::flat_hash_map<FileId, FileDataPtr> embeddedSamples;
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
    std::array<float, config::numCCs> defaultCCValues { };
    BitArray<config::numCCs> usedCCs;
    BitArray<128> sustainOrSostenuto;
    BitArray<config::numCCs> ccDefinedInFile;
};

} // namespace sfz
