// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once

#include "ActivationLists.h"
#include "BitArray.h"
#include "CCMap.h"
#include "Config.h"
#include "Curve.h"
#include "Defaults.h"
#include "Effects.h"
#include "FileId.h"
#include "Filesystem.h"
#include "LabelTable.h"
#include "Layer.h"
#include "Opcode.h"
#include "RegionSet.h"
#include "SynthConfig.h"
#include "Voice.h"
#include "VoiceManager.h"
#include "VoiceStealing.h"
#include "modulations/ModMatrix.h"
#include "utility/NumericId.h"
#include <absl/container/flat_hash_map.h>
#include <absl/functional/function_ref.h>
#include <absl/types/optional.h>
#include <absl/types/span.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace sfz {

class FilePool;
class Logger;
class MidiState;
class Resources;
struct FileData;
struct Region;

/**
 * @brief Everything that a loaded SFZ file defines: its regions and the runtime
 * state built from them.
 *
 * The synth holds the instrument it plays; loading a file builds a new one.
 * Each instrument has its own voices, sized for its regions. What does not
 * depend on the file (MIDI state, sample pool, the parser's working state)
 * stays in the synth.
 */
struct Instrument {
    using LayerPtr = std::unique_ptr<Layer>;
    using RegionSetPtr = std::unique_ptr<RegionSet>;
    using EffectBusPtr = std::unique_ptr<EffectBus>;

    Instrument(Resources& resources, double sampleRate, int samplesPerBlock, int numVoices);
    ~Instrument();

    // Declared in destruction order (reverse): modMatrix is destroyed before
    // the voices and the curves, which its sources use.
    CurveSet curves { CurveSet::createPredefined() };
    // The voices and the polyphony groups
    VoiceManager voiceManager;
    // The modulations of the regions of the file. The layers added later have
    // their own.
    std::shared_ptr<ModMatrix> modMatrix;
    // Counts the rendered blocks, to know which matrices took part in the last one
    uint64_t cycle { 1 };

    // Regions and their hierarchy, for the control thread, which owns them and
    // changes them while the audio thread plays the ones in `audioLayers`. A removed
    // region leaves a null layer, so that the others keep their index.
    std::vector<LayerPtr> layers;
    std::vector<RegionSetPtr> sets;
    // The id of the next region
    int nextRegionId { 0 };

    // The layers in the order of their index, and what their regions make together
    struct LayerTable {
        // One for each index, null for a removed region
        std::vector<Layer*> layers;
        int numGroups { 0 };
        int numMasters { 0 };
        int numOutputs { 1 };
        // Distinct sample files that the regions read
        size_t numPreloadedSamples { 0 };
        BitArray<config::numCCs> usedCCs;
        BitArray<128> sustainOrSostenuto;
        LabelTable<uint8_t> keyswitchLabels;
    };
    // There are two, as the control thread changes the layers while the audio
    // thread goes through them. The audio thread plays audioLayers until it takes
    // an update. The control thread reads controlLayers, which has the changes
    // right away. The audio thread exchanges the pointer: moving a table can
    // allocate, as some standard libraries do for a map.
    std::unique_ptr<LayerTable> audioLayers { new LayerTable };
    LayerTable controlLayers;

    // The layers that the control thread removed. It frees them once the audio
    // thread applied the update which removes them and their voices ended.
    struct RemovedLayer {
        LayerPtr layer;
        uint64_t update { 0 };
    };
    std::vector<RemovedLayer> removedLayers;
    // The last update that the audio thread applied
    std::atomic<uint64_t> lastUpdate { 0 };

    // Layers to look at for each kind of event
    ActivationLists activationLists;

    // Outputs and effect buses; the first index of the buses is the output,
    // then 0 is "main", 1-N are "fx1"-"fxN"
    std::vector<std::vector<EffectBusPtr>> effectBuses;

    // The <effect> and <sample> headers as they were read, to save them back
    std::vector<std::vector<Opcode>> effectHeaders;
    std::vector<std::vector<Opcode>> sampleHeaders;

    // The samples of the <sample> headers
    absl::flat_hash_map<FileId, std::shared_ptr<FileData>> embeddedSamples;

    // Names for the CC and notes as set by label_cc and label_key
    LabelTable<uint16_t> ccLabels;
    LabelTable<uint8_t> keyLabels;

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
    // How many times the voices oversample their sample playback, from
    // minSampleRate and the sample rate; read by the voices of this
    // instrument, so that it does not change under them when another file
    // is loaded
    int oversampling { 1 };
    bool ramBased { config::loadInRam };
    StealingAlgorithm stealingAlgorithm { StealingAlgorithm::Oldest };
    bool releaseVoicesYield { Default::releaseVoicesYield };
    SelfChokeMode selfChokeMode { SelfChokeMode::Aria };
    absl::optional<bool> sustainCancelsRelease;
    std::vector<std::string> unknownOpcodes;

    // The sample files, with the regions that play them. This is for the
    // control thread: the audio thread can change the regions, so changing the
    // preload size does not read them.
    struct Preload {
        FileId sampleId;
        uint32_t maxOffset { 0 };
        std::vector<Region*> regions;
        // The last one loaded, which the audio thread may not have yet
        std::shared_ptr<FileData> data;
    };
    std::vector<Preload> preloads;

    // What the voices need to play the regions
    struct VoiceSettings {
        float sampleRate { config::defaultSampleRate };
        int samplesPerBlock { config::defaultSamplesPerBlock };
        size_t maxFilters { 0 };
        size_t maxEQs { 0 };
        size_t maxLFOs { 0 };
        size_t maxFlexEGs { 0 };
        bool havePitchEG { false };
        bool haveFilterEG { false };
        bool haveAmplitudeLFO { false };
        bool havePitchLFO { false };
        bool haveFilterLFO { false };

        /**
         * @brief Add what a region needs
         *
         * @return whether the voices then need more than before
         */
        bool addRegion(const Region& region) noexcept;
    } settingsPerVoice;

    // CCs: the set_cc values, and the ones the file sets (so that omitted
    // effect CCs keep the processor defaults)
    std::array<float, config::numCCs> defaultCCValues {};
    BitArray<config::numCCs> ccDefinedInFile;
    // CCs named by any opcode of the file, in any header, even an unknown one
    BitArray<config::numCCs> ccMentionedInFile;
    // CCs which have no implicit target, as the file uses them
    BitArray<config::numCCs> ccWithoutImplicitTarget;

    // Whether the file has <effect> processors, and whether voices fed them
    // since the effect buses were last cleared
    bool hasEffects { false };
    bool effectsFed { false };

    // Set while a load replaced the instrument but its voices or effect
    // tails still play
    struct {
        bool playingOut { false };
        // Increases with each instrument that starts to play out
        uint64_t order { 0 };
        int silentFrames { 0 };
        int tailFrames { 0 };
    } retirement;

    // Counts the loads which replaced a file by another one: the instruments of
    // a file and its reloads have the same number
    uint64_t fileNumber { 0 };

    // Identifies the instrument in the synth: each load makes a new one
    uint64_t number { 0 };

    // CCs which a later load changed while this instrument plays out. It
    // keeps the values it was playing with until the host sends these CCs.
    struct HeldCC {
        enum class State {
            held, // Only this instrument has this value
            following, // The host sent the CC, and the ramp from the held value is not over
            released, // The MIDI state has the same value
        };
        int cc;
        EventVector events;
        State state { State::released };
    };
    // One for each CC which this instrument plays with, sorted. They are made
    // on the control thread, so that holding a value allocates nothing.
    std::vector<HeldCC> heldCCs;
    // Which ones there are, for the control thread
    BitArray<config::numCCs> controlHeldCCs;

    /**
     * @brief Make the held CCs, all released, for the CCs of
     * controlLayers, along with the ones there are. The control thread calls it.
     *
     * @param others more CCs, for the effects
     * @return none if there are no new CCs
     */
    std::vector<HeldCC> makeHeldCCs(const BitArray<config::numCCs>& others = {});

    /**
     * @brief Keep the current value of a CC, and its ramp in progress, before
     * a load changes it. Does nothing for the CCs which this instrument does
     * not use. Real-time safe.
     */
    void holdCC(int cc, const MidiState& midiState) noexcept;

    /**
     * @brief The CCs for which this instrument has its own value, and which
     * the host did not send since
     */
    BitArray<config::numCCs> getHeldCCs() const noexcept;

    /**
     * @brief Move a held CC toward the value sent by the host
     */
    void releaseHeldCC(const MidiState& midiState, int delay, int cc, float value) noexcept;

    /**
     * @brief Move the CCs that the host sent, and which still ramp from their
     * held value, toward the values of a controller reset
     */
    void resetFollowingCCs(const MidiState& midiState, int delay,
        const std::array<float, config::numCCs>& values) noexcept;

    /**
     * @brief Exchange the held CCs with those of the MIDI state. Calling it
     * again restores them.
     */
    void swapHeldCCs(MidiState& midiState) noexcept;

    /**
     * @brief Advance the held CCs at the end of a block
     */
    void flushHeldCCs(int numFrames) noexcept;

    /**
     * @brief End the ramps of the held CCs
     */
    void finishHeldCCRamps() noexcept;

    /**
     * @brief The held CC for a CC number, or nullptr if this instrument does
     * not use this CC
     */
    HeldCC* findHeldCC(int cc) noexcept;

    /**
     * @brief Whether the instrument would still be heard if it stopped
     * receiving notes now: it has voices playing, or effects that may ring.
     */
    bool stillSounds() const noexcept;

    /**
     * @brief Start playing out after a load replaced the instrument
     */
    void startRetirement(uint64_t order) noexcept;

    /**
     * @brief Track the effect tail after the last voice ended, from the
     * output of the instrument in this block; stops the play-out once the
     * tail is silent or too long.
     */
    void updateRetirement(bool silentBlock, int numFrames, const SynthConfig& config) noexcept;

    /**
     * @brief Call f on each active voice of the instrument
     */
    template <class F>
    void forEachActiveVoice(F&& f)
    {
        voiceManager.forEachActiveVoice(std::forward<F>(f));
    }

    bool hasActiveVoices() const noexcept { return voiceManager.getNumActiveVoices() > 0; }

    /**
     * @brief The number of active voices, not counting the overflow voices
     * beyond the polyphony
     */
    int getNumActiveVoices() const noexcept
    {
        return std::min(voiceManager.getNumRequiredVoices(),
            static_cast<int>(voiceManager.getNumActiveVoices()));
    }

    /**
     * @brief Declare a polyphony group used by the regions, with its
     * polyphony if the file sets one
     */
    void addPolyphonyGroup(int group, absl::optional<unsigned> polyphony = absl::nullopt);

    /**
     * @brief Change the polyphony group of a region, along with its voices
     */
    void changeGroup(Region& region, int64_t group);

    /**
     * @brief Change what decides which events reach the region of a layer: its
     * keys, CCs, keyswitches, trigger or conditions. The layer then listens to
     * the new events, and its switches follow the current MIDI state.
     *
     * The audio thread calls it. This can allocate, like the messages which
     * use it.
     *
     * @param tempo the value given to Layer::registerTempo()
     * @param change changes the region of the layer
     */
    void changeActivation(Layer& layer, float tempo, absl::FunctionRef<void(Region&)> change);

    /**
     * @brief Hand the <control> voice hints (stealing, release voices
     * yielding) to the voice manager
     */
    void applyVoiceHints();

    void setSampleRate(double sampleRate);
    void setSamplesPerBlock(int samplesPerBlock) noexcept;

    void addEffectBusesIfNecessary(uint16_t output, double sampleRate, int samplesPerBlock);
    /**
     * @brief Make the main buses for outputs up to `output`, included, after
     * the ones there are
     */
    static void addEffectBuses(std::vector<std::vector<EffectBusPtr>>& effectBuses,
        uint16_t output, double sampleRate, int samplesPerBlock);
    EffectBus& getOrCreateEffectBus(uint16_t output, unsigned index, double sampleRate, int samplesPerBlock);
    absl::Span<const EffectBusPtr> getEffectBusesForOutput(uint16_t output) const noexcept;
    absl::Span<EffectBusPtr> getEffectBusesForOutput(uint16_t output) noexcept;
    void clearEffectBusInputs(unsigned numFrames) noexcept;
    void clearEffectBuses() noexcept;
    void notifyEffectBusesCC(int ccNumber, float value) noexcept;
    void syncEffectCCs(const MidiState& midiState, const BitArray<config::numCCs>& ccChangedByHost);

    /**
     * @brief The CCs which control the volume and the pan of the files which
     * don't mention them. Once mentioned they are ordinary CCs, starting at 0.
     */
    static constexpr std::array<int, 2> implicitCCs { 7, 10 };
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

    /**
     * @brief The CCs that a region uses, with those of its modulations
     */
    static BitArray<config::numCCs> findUsedCCs(const Region& region);

    /**
     * @brief Call f on each layer, even the removed ones that may still play;
     * only while the audio thread does not run, or on the control thread
     */
    template <class F>
    void forEachLayer(F&& f)
    {
        for (const LayerPtr& layer : layers) {
            if (layer)
                f(*layer);
        }

        for (const RemovedLayer& removed : removedLayers)
            f(*removed.layer);
    }

    /**
     * @brief Update controlLayers after changing the layers and the
     * preloads. The counts of headers and outputs and the labels stay.
     */
    void updateControlLayers();

    /**
     * @brief Free the removed layers that the audio thread no longer uses
     */
    void freeRemovedLayers();

    /**
     * @brief End the smoothing of the controllers
     */
    void resetSmoothers() noexcept;

    // The modulation matrices render in cycles, one for each block. Those of
    // the added regions only take part when one of their voices plays.
    void beginCycle(unsigned numFrames) noexcept;
    void endCycle() noexcept;

    /**
     * @brief Replace the voices with numVoices voices (plus the overflow
     * ones), set up for the sample rate, the block size and the regions.
     */
    void resetVoices(Resources& resources, int numVoices);
    /**
     * @brief Make voices for the slots from `first` up to `last`, excluded,
     * ready to play the regions. This can run on the control thread while the
     * audio thread plays the instrument, which adds them with
     * VoiceManager::changeNumVoices().
     */
    std::vector<Voice> makeVoices(Resources& resources, int first, int last);
    /**
     * @brief Set the voices up for the sample rate and the block size, and
     * size their filters, EQs, LFOs and envelopes for the regions
     */
    void applySettingsPerVoice();
    void applySettingsPerVoice(Voice& voice) const;

    /**
     * @brief List the samples of new layers (see preloads), once they are
     * loaded and before the audio thread has the layers
     */
    void addPreloads(absl::Span<const LayerPtr> added, FilePool& filePool);
    void removePreload(const Region& region);
};

} // namespace sfz
