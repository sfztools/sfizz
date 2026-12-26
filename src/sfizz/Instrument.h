// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once

#include "Activations.h"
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
#include "SisterVoiceRing.h"
#include "SpareVectors.h"
#include "SynthConfig.h"
#include "TriggerEvent.h"
#include "Voice.h"
#include "VoiceManager.h"
#include "VoiceStealing.h"
#include "modulations/ModMatrix.h"
#include "utility/NumericId.h"
#include <absl/functional/function_ref.h>
#include <absl/strings/string_view.h>
#include <absl/types/optional.h>
#include <absl/types/span.h>
#include <algorithm>
#include <array>
#include <memory>
#include <random>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace sfz {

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
 * depend on the file (MIDI state, sample pool) stays in the synth, and the
 * parser's working state in the InstrumentLoader.
 *
 * Once a load has published the instrument, the audio thread plays it: it owns
 * the voices, the modulations, the activations, the held CCs and the state of
 * the effects, and can change the regions. The preloads are for the control thread only. The
 * rest stays as the load made it, so both threads can read it, apart from the
 * sample rate, the block size and the oversampling: the host only changes these
 * while the audio thread does not run.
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
    // The modulations of the regions
    std::unique_ptr<ModMatrix> modMatrix;

    // Regions and their hierarchy
    std::vector<LayerPtr> layers;
    std::vector<RegionSetPtr> sets;
    int numGroups { 0 };
    int numMasters { 0 };

    // Layers to look at for each kind of event, and their keyswitches
    Activations activations;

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

    // Distinct sample files that the regions read
    size_t numPreloadedSamples { 0 };

    // The sample files which depend on the preload size, with the regions
    // that play them. This is for the control thread: the audio thread can
    // change the regions, so changing the preload size does not read them.
    struct Preload {
        FileId sampleId;
        uint32_t maxOffset { 0 };
        std::vector<Region*> regions;
        // The last one loaded, which the audio thread may not have yet
        std::shared_ptr<FileData> data;
    };
    std::vector<Preload> preloads;

    // What the voices need to play the regions of the file. The control thread
    // reads this to make voices, so what messages add is not counted here.
    struct {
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
    } settingsPerVoice;

    // CCs: the set_cc values, the ones the regions use, and the ones the
    // file sets (so that omitted effect CCs keep the processor defaults)
    std::array<float, config::numCCs> defaultCCValues {};
    BitArray<config::numCCs> usedCCs;
    BitArray<128> sustainOrSostenuto;
    BitArray<config::numCCs> ccDefinedInFile;
    // CCs named by any opcode of the file, in any header, even an unknown one
    BitArray<config::numCCs> ccMentionedInFile;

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

    /**
     * @brief Make the held CCs, all released, once the used CCs are known
     */
    void makeHeldCCs();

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
     * The audio thread calls it. This uses the room made by
     * reserveAdditions(), and only allocates once it runs out.
     *
     * @param change changes the region of the layer
     */
    void changeActivation(Layer& layer, absl::FunctionRef<void(Region&)> change);

    /**
     * @brief Add a filter to a region, for the notes that start from now on:
     * the voices that play go on as they are. The audio thread calls this and
     * the functions below. They use the room made by reserveAdditions(), and
     * only allocate once it runs out.
     *
     * @return the index of the filter in the region
     */
    size_t addFilter(Region& region);
    /**
     * @brief Add an EQ to a region, for the notes that start from now on
     *
     * @return the index of the EQ in the region
     */
    size_t addEQ(Region& region);
    /**
     * @brief Add a flex EG to a region, with its initial point
     *
     * @return the index of the EG in the region
     */
    size_t addFlexEG(Region& region);
    /**
     * @brief Add a point to a flex EG of a region
     *
     * @return the index of the point in the EG, without the initial one
     */
    size_t addFlexEGPoint(FlexEGDescription& eg);
    /**
     * @brief Change the shape of a point of a flex EG. The notes which are on
     * the way to this point keep the previous shape until they reach it.
     */
    void changeFlexEGShape(FlexEGPoint& point, float shape);
    /**
     * @brief Get what a region sets for a CC, or add it if there is nothing yet
     */
    template <class T>
    T& getOrAddCC(CCMap<T>& map, int cc)
    {
        return map.getOrEmplace(cc, std::get<SpareVectors<CCData<T>>>(spareCCs_));
    }
    /**
     * @brief Change the sw_label of a region
     */
    void changeKeyswitchLabel(Region& region, absl::string_view label);
    /**
     * @brief Make room for what the functions above add, once the regions are
     * loaded, on the control thread
     */
    void reserveAdditions();
    /**
     * @brief Give each voice enough filters and EQs for what was added to the
     * regions, on the audio thread. New voices need it too, since the control
     * thread makes them for the file as it was loaded.
     */
    void equipVoicesForAdditions();

    /**
     * @brief Check all regions and start voices for note on events
     *
     * @param delay
     * @param noteNumber
     * @param velocity
     */
    void noteOnDispatch(int delay, int noteNumber, float velocity) noexcept;

    /**
     * @brief Check all regions and start voices for note off events. This does
     * not release the voices of the note.
     *
     * @param delay
     * @param noteNumber
     * @param velocity
     */
    void noteOffDispatch(int delay, int noteNumber, float velocity) noexcept;

    /**
     * @brief Check all regions and start voices for cc events. This does not
     * send the CC to the voices nor to the effects.
     *
     * @param delay
     * @param ccNumber
     * @param value
     * @param extendedArg used for some extendedCC (eg. polyaftertouch note num, etc)
     */
    void ccDispatch(int delay, int ccNumber, float value, int extendedArg=-1) noexcept;

    /**
     * @brief Hand the <control> voice hints (stealing, release voices
     * yielding) to the voice manager
     */
    void applyVoiceHints();

    void setSampleRate(double sampleRate);
    /**
     * @brief Set the oversampling factor of the voices from the sample rate
     * and `hint_min_samplerate`. Voices only oversample if the file asks for
     * a minimum sample rate above the current one.
     */
    void updateOversampling();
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
     * @brief The CCs which control the volume and the pan of the files which
     * don't mention them. Once mentioned they are ordinary CCs, starting at 0.
     */
    static constexpr std::array<int, 2> implicitCCs { 7, 10 };
    void collectMentionedCCs(const std::vector<Opcode>& opcodes) noexcept;

    void resetDefaultCCValues();
    void setDefaultHdcc(int ccNumber, float value) noexcept;
    void defineFileCC(int ccNumber, float value) noexcept;

    void setCurrentSwitch(uint8_t noteValue) noexcept;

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


    /**
     * @brief Replace the voices with numVoices voices (plus the overflow
     * ones), set up for the sample rate, the block size and the regions.
     */
    void resetVoices(int numVoices);
    /**
     * @brief Make voices for the slots from `first` up to `last`, excluded,
     * ready to play the regions. This can run on the control thread while the
     * audio thread plays the instrument, which adds them with
     * VoiceManager::changeNumVoices().
     */
    std::vector<Voice> makeVoices(int first, int last);
    /**
     * @brief Set the voices up for the sample rate and the block size, and
     * size their filters, EQs, LFOs and envelopes for the regions
     */
    void applySettingsPerVoice();
    void applySettingsPerVoice(Voice& voice) const;

    /**
     * @brief List the samples which the regions preload (see preloads), once
     * they are loaded
     */
    void collectPreloads();

private:
    /**
     * @brief Start a voice for a specific region.
     * This will do the needed polyphony checks and voice stealing.
     *
     * @param layer
     * @param delay
     * @param triggerEvent
     * @param ring
     */
    void startVoice(Layer* layer, int delay, const TriggerEvent& triggerEvent, SisterVoiceRingBuilder& ring) noexcept;

    /**
     * @brief Start all delayed sustain release voices of the region if necessary
     *
     * @param layer
     * @param delay
     * @param ring
     */
    void startDelayedSustainReleases(Layer* layer, int delay, SisterVoiceRingBuilder& ring) noexcept;

    /**
     * @brief Start all delayed sostenuto release voices of the region if necessary
     *
     * @param layer
     * @param delay
     * @param ring
     */
    void startDelayedSostenutoReleases(Layer* layer, int delay, SisterVoiceRingBuilder& ring) noexcept;

    /**
     * @brief Check if we have to kill any voice when starting a new one
     *      on the specified region with the specified note/cc number
     *
     * @param region
     * @param delay
     * @param number
     */
    void checkOffGroups(const Region* region, int delay, int number, bool chokedByCC = false);

    Resources& resources_;

    // The most filters and EQs in a region to which messages added some
    size_t maxFiltersAfterAdditions_ { 0 };
    size_t maxEQsAfterAdditions_ { 0 };
    // Room for what messages add to the regions
    SpareVectors<FilterDescription> spareFilters_;
    SpareVectors<EQDescription> spareEQs_;
    SpareVectors<FlexEGDescription> spareFlexEGs_;
    SpareVectors<FlexEGPoint> spareFlexEGPoints_;
    // One for each type of CCMap that messages change
    std::tuple<
        SpareVectors<CCData<float>>,
        SpareVectors<CCData<int64_t>>,
        SpareVectors<CCData<UncheckedRange<float>>>,
        SpareVectors<CCData<ModifierCurvePair<float>>>>
        spareCCs_;
    SpareVectors<std::pair<int, float>> spareDelayedReleases_;
    // Strings for the labels that messages set, then the ones they replaced
    std::vector<std::string> spareLabels_;
    size_t numSpareLabels_ { 0 };
    // Curves for the shapes that messages set, then the ones they replaced
    std::vector<std::shared_ptr<Curve>> spareShapeCurves_;
    size_t numSpareShapeCurves_ { 0 };

    // Distribution used to generate random value for the *rand opcodes
    std::uniform_real_distribution<float> randNoteDistribution_ { 0, 1 };
};

} // namespace sfz
