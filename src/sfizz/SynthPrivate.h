#pragma once

#include "Synth.h"
#include "Effects.h"
#include "SisterVoiceRing.h"
#include "TriggerEvent.h"
#include "VoiceManager.h"
#include "Layer.h"
#include "BitArray.h"
#include "modulations/sources/ADSREnvelope.h"
#include "modulations/sources/Controller.h"
#include "modulations/sources/FlexEnvelope.h"
#include "modulations/sources/ChannelAftertouch.h"
#include "modulations/sources/PolyAftertouch.h"
#include "modulations/sources/LFO.h"
#include "parser/Parser.h"
#include "parser/ParserListener.h"
#include "utility/FileWatch.h"
#include "FilePool.h"
#include "modulations/ModMatrix.h"
#include "Wavetables.h"
#include <atomic_queue/atomic_queue.h>
#include <atomic>

namespace sfz {

struct Synth::Impl final: public Parser::Listener {
    Impl();
    ~Impl();

    /**
     * @brief The parser callback; this is called by the parent object each time
     * a new region, group, master, global, curve or control set of opcodes
     * appears in the parser
     *
     * @param header the header for the set of opcodes
     * @param members the opcode members
     */
    void onParseFullBlock(const std::string& header, const std::vector<Opcode>& members) final;

    /**
     * @brief The parser callback when an error occurs.
     */
    void onParseError(const SourceRange& range, const std::string& message) final;

    /**
     * @brief The parser callback when a warning occurs.
     */
    void onParseWarning(const SourceRange& range, const std::string& message) final;

    /**
     * @brief Reset all CCs; to be used on CC 121
     *
     * @param delay the delay for the controller reset
     *
     */
    void resetAllControllers(int delay) noexcept;

    /**
     * @brief Remove all regions, resets all voices and clears everything
     * to bring back the synth in its original state.
     *
     * The callback mutex should be taken to call this function.
     */
    void clear();

    /**
     * @brief Helper function to dispatch <global> opcodes
     *
     * @param members the opcodes of the <global> block
     */
    void handleGlobalOpcodes(const std::vector<Opcode>& members);
    /**
     * @brief Helper function to dispatch <master> opcodes
     *
     * @param members the opcodes of the <master> block
     */
    void handleMasterOpcodes(const std::vector<Opcode>& members);
    /**
     * @brief Helper function to dispatch <group> opcodes
     *
     * @param members the opcodes of the <group> block
     */
    void handleGroupOpcodes(const std::vector<Opcode>& members, const std::vector<Opcode>& masterMembers);
    /**
     * @brief Helper function to dispatch <control> opcodes
     *
     * @param members the opcodes of the <control> block
     */
    void handleControlOpcodes(const std::vector<Opcode>& members);
    /**
     * @brief Helper function to dispatch <effect> opcodes
     *
     * @param members the opcodes of the <effect> block
     */
    void handleEffectOpcodes(const std::vector<Opcode>& members);
    /**
     * @brief Helper function to dispatch <effect> opcodes
     *
     * @param members the opcodes of the <effect> block
     */
    void handleSampleOpcodes(const std::vector<Opcode>& members);
    /**
     * @brief Helper function to merge all the currently active opcodes
     * as set by the successive callbacks and create a new region to store
     * in the synth.
     *
     * @param regionOpcodes the opcodes that are specific to the region
     */
    void buildRegion(const std::vector<Opcode>& regionOpcodes);
    /**
     * @brief Resets and possibly changes the number of voices (polyphony) in
     * the synth.
     *
     * @param numVoices
     */
    void resetVoices(int numVoices);
    /**
     * @brief Make the stored settings take effect in all the voices
     */
    void applySettingsPerVoice();

    /**
     * @brief Establish all connections of the modulation matrix.
     */
    void setupModMatrix(const std::vector<std::unique_ptr<Layer>>& layers);

    /**
     * @brief Check all regions and start voices for note on events
     *
     * @param delay
     * @param noteNumber
     * @param velocity
     */
    void noteOnDispatch(int delay, int noteNumber, float velocity) noexcept;

    /**
     * @brief Check all regions and start voices for note off events
     *
     * @param delay
     * @param noteNumber
     * @param velocity
     */
    void noteOffDispatch(int delay, int noteNumber, float velocity) noexcept;

    /**
     * @brief Check all regions and start voices for cc events
     *
     * @param delay
     * @param ccNumber
     * @param value
     * @param extendedArg used for some extendedCC (eg. polyaftertouch note num, etc)
     */
    void ccDispatch(int delay, int ccNumber, float value, int extendedArg=-1) noexcept;

    /**
     * @brief Notify all effect buses of a CC value change, so ARIA-style
     * effects with a param_offset can update their parameters.
     *
     * @param ccNumber the MIDI CC number
     * @param value the normalized value in [0, 1]
     */
    void notifyEffectBusesCC(int ccNumber, float value) noexcept;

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
     * @brief Reset the default CCs
     *
     */
    void resetDefaultCCValues() noexcept;

    /**
     * @brief Prepare before loading a new SFZ file. The behavior of this function
     * is changed by the reloading state.
     *
     * @param path
     */
    void prepareSfzLoad(const fs::path& path);

    /**
     * @brief Finalize SFZ loading, following a successful execution of the
     * parsing step. The behavior of this function is changed by the reloading
     * state.
     */
    void finalizeSfzLoad();

    struct RegionAddition;
    /**
     * @brief Finalize the layers of a load, or of an addition.
     *
     * @return false if the addition can't be done without a full load
     */
    bool finalizeLayers(RegionAddition* addition);

    /**
     * @brief Parse regions to add, and prepare everything the audio thread
     * needs to start using them. Not on the audio thread, which may run
     * concurrently.
     */
    bool prepareAddition(absl::string_view text);
    /**
     * @brief Apply the additions prepared so far. Audio thread, wait-free.
     */
    void commitAdditions() noexcept;
    /**
     * @brief Free the additions which were applied. With `all`, also drop the
     * ones not applied yet, which is only possible while the audio thread is
     * not running.
     */
    void freeAdditions(bool all);
    /**
     * @brief Set the CC, pitch bend, aftertouch, tempo and program state of
     * a layer from the MIDI state.
     */
    void syncLayerWithMidiState(Layer& layer) noexcept;

    /**
     * @brief Set the oversampling factor of the voices from the sample rate
     * and `hint_min_samplerate`. Voices only oversample if the file asks for
     * a minimum sample rate above the current one.
     */
    void updateOversampling();

    /**
     * @brief Write the loaded instrument as SFZ text.
     *
     * Implemented in SynthExport.cpp.
     *
     * @param directory the directory the text will be saved in; sample and
     *                  image paths are written relative to it
     * @param mode how the headers of the text are laid out
     */
    std::string exportSfz(const fs::path& directory, SfzExportMode mode);

    /**
     * @brief Set the current keyswitch. Keyswitches are not affected by
     * octave/note offsets unless hint_transpose_keyswitches is set.
     *
     * @param noteValue
     */
    void setCurrentSwitch(uint8_t noteValue);

    /**
     * @brief Notify the subscribers of SFIZZ_PATH_EVENT_LOADED that a file was loaded
     *
     * @param path the path of the loaded file
     */
    void sendLoadedEvent(const fs::path& path);

    template<class T>
    static void collectUsedCCsFromCCMap(BitArray<config::numCCs>& usedCCs, const CCMap<T> map) noexcept
    {
        for (auto& mod : map)
            usedCCs.set(mod.cc);
    }

    static void collectUsedCCsFromRegion(BitArray<config::numCCs>& usedCCs, const Region& region);
    static void collectUsedCCsFromModulations(BitArray<config::numCCs>& usedCCs, const ModMatrix& mm);

    BitArray<config::numCCs> collectAllUsedCCs();

    const std::string* getKeyLabel(int keyNumber) const;
    void setKeyLabel(int keyNumber, std::string name);
    void clearKeyLabels();
    const std::string* getCCLabel(int ccNumber) const;
    void setCCLabel(int ccNumber, std::string name);
    void clearCCLabels();
    const std::string* getKeyswitchLabel(int swNumber) const;
    void setKeyswitchLabel(int swNumber, std::string name);
    void clearKeyswitchLabels();

    /**
     * @brief Perform a CC event
     *
     * @param delay      The delay
     * @param ccNumber   The CC number
     * @param normValue  The normalized value
     * @param asMidi     Whether to process as a MIDI event
     * @param extendedArg for some extendedCC (eg. polyaftertouch: note num, etc)
     */
    void performHdcc(int delay, int ccNumber, float normValue, bool asMidi, int extendedArg=-1) noexcept;

    /**
     * @brief Set the default value for a CC
     *
     * @param ccNumber
     * @param value
     */
    void setDefaultHdcc(int ccNumber, float value);

    /**
     * @brief Define a CC in the loaded file (set_ccN/set_hdccN): set its
     *      default value and mark it as file-defined so effect parameters
     *      mapped to it are initialized from it.
     *
     * @param ccNumber
     * @param value
     */
    void defineFileCC(int ccNumber, float value);

    /**
     * @brief Check if we have to kill any voice when starting a new one
     *      on the specified region with the specified note/cc number
     *
     * @param region
     * @param delay
     * @param number
     */
    void checkOffGroups(const Region* region, int delay, int number, bool chokedByCC = false);

    /**
     * @brief Mark a layer as removed and notify the subscribers.
     * Only sets an atomic flag on the layer; does not touch shared state
     * read by the real-time thread. Safe to call from any thread.
     *
     * @param index
     * @param delay
     * @return true if the layer existed and was not removed yet
     */
    bool removeLayer(int index, int delay) noexcept;

    /**
     * @brief Whether any non-removed layer uses this note as a sw_last
     * keyswitch. Real-time safe; reads the atomic removed flag on each layer.
     */
    bool hasActiveKeyswitch(int noteNumber) const noexcept;

    /**
     * @brief Resets the callback duration breakdown to 0
     */
    void resetCallbackBreakdown();

    int numGroups_ { 0 };
    int numMasters_ { 0 };
    int numOutputs_ { 1 };

    // Opcode memory; these are used to build regions, as a new region
    // will integrate opcodes from the group, master and global block
    std::vector<Opcode> globalOpcodes_;
    std::vector<Opcode> masterOpcodes_;
    std::vector<Opcode> groupOpcodes_;
    bool globalOpcodesLogged_ { false };
    bool masterOpcodesLogged_ { false };
    bool groupOpcodesLogged_ { false };

    // The <effect> and <sample> headers as they were read, to save them back
    std::vector<std::vector<Opcode>> effectHeaders_;
    std::vector<std::vector<Opcode>> sampleHeaders_;

    // Names for the CC and notes as set by label_cc and label_key
    std::vector<CCNamePair> ccLabels_;
    std::map<int, size_t> ccLabelsMap_;
    std::vector<NoteNamePair> keyLabels_;
    std::map<int, size_t> keyLabelsMap_;
    BitArray<128> sustainOrSostenuto_;
    // Filled while loading, then published with the layer table
    std::vector<NoteNamePair> keyswitchLabels_;
    std::map<int, size_t> keyswitchLabelsMap_;

    // Set as sw_default if present in the file
    absl::optional<uint8_t> currentSwitch_;
    std::vector<std::string> unknownOpcodes_;
    using RegionViewVector = std::vector<Region*>;
    using LayerViewVector = std::vector<Layer*>;
    using VoiceViewVector = std::vector<Voice*>;
    using LayerPtr = std::unique_ptr<Layer>;
    using RegionPtr = std::unique_ptr<Region>;
    using RegionSetPtr = std::unique_ptr<RegionSet>;
    // Singletons passed as references to the voices (declared before voiceManager_ and effectFactory_ so Logger outlives them)
    Resources resources_;

    std::vector<LayerPtr> layers_;
    VoiceManager voiceManager_;

    // These are more general "groups" than sfz and encapsulates the full hierarchy
    RegionSet* currentSet_ { nullptr };
    std::vector<RegionSetPtr> sets_;

    // The layers to look at for each event, read on the audio thread.
    // Held by pointer so that an addition can swap in a new set of lists.
    struct ActivationLists {
        std::array<LayerViewVector, 128> lastKeyswitch;
        std::array<LayerViewVector, 128> downKeyswitch;
        std::array<LayerViewVector, 128> upKeyswitch;
        LayerViewVector previousKeyswitch;
        std::array<LayerViewVector, 128> noteActivation;
        std::array<LayerViewVector, config::numCCs> ccActivation;
        void clear();
    };
    std::unique_ptr<ActivationLists> lists_ { new ActivationLists };

    /**
     * @brief Register a layer in the activation lists for its keys,
     * keyswitches and CCs.
     */
    static void registerActivations(ActivationLists& lists, Layer& layer);

    // Regions added while the audio thread runs: everything the audio thread
    // reads is prepared on the side, and swapped in by commitAdditions().
    // After that, the addition holds what was replaced, until freeAdditions().
    /**
     * @brief Raw pointers to the layers, for the functions that can be called
     * from any thread while the audio thread swaps layers_ on an addition.
     * The published tables are kept until the next load.
     */
    struct LayerTable {
        std::vector<Layer*> layers;
        // The keyswitch labels go with the layers, for the same reason
        std::vector<NoteNamePair> keyswitchLabels;
        std::map<int, size_t> keyswitchLabelsMap;
    };
    std::atomic<const LayerTable*> layerTable_ { nullptr };
    std::vector<std::unique_ptr<LayerTable>> layerTables_;
    void publishLayerTable(std::unique_ptr<LayerTable> table);
    Layer* getLayerFromAnyThread(int index) const noexcept;
    size_t getNumLayersFromAnyThread() const noexcept;

    // The default CCs (7, 10, 11) that the regions of the last load use for
    // something else: added regions don't get their default connections
    BitArray<config::numCCs> ccsUsedByLoadedRegions_;

    struct RegionAddition {
        std::vector<LayerPtr> newLayers;
        // Reserved for all the layers; holds the previous layer vector after the commit
        std::vector<LayerPtr> layers;
        std::unique_ptr<ActivationLists> lists;
        FilePool::Addition files;
        ModMatrix::Addition matrix;
        ControllerSource::Addition smoothers;
        VoiceManager::Addition groups;
        WavetablePool::Addition waves;
        BitArray<config::numCCs> usedCCs;
        BitArray<config::numCCs> sustainOrSostenuto;
        // The layer table to publish, with the previous layers and the new ones
        std::unique_ptr<LayerTable> table;
        // The last sw_default of the block, which applies if there is no
        // current keyswitch yet
        absl::optional<uint8_t> defaultSwitch;
        int firstIndex { 0 };
        // Set by the audio thread when it applies the addition
        std::atomic<bool> applied { false };
    };
    static constexpr unsigned maxPendingAdditions = 16;
    using AdditionQueue = atomic_queue::AtomicQueue2<RegionAddition*, maxPendingAdditions>;
    // Prepared, to apply on the audio thread in order
    AdditionQueue pendingAdditions_;
    // Applied, to free outside of the audio thread
    AdditionQueue appliedAdditions_;
    // The last addition queued, which the next one starts from if it is not
    // applied yet
    RegionAddition* lastQueued_ { nullptr };
    // While the gate is set, the audio thread does not apply additions, so
    // that the state an addition starts from can be copied
    std::atomic<bool> commitGate_ { false };
    std::atomic<bool> committing_ { false };
    // The addition being prepared, if any
    RegionAddition* adding_ { nullptr };
    // Set when the text to add has something an addition can't handle
    bool additionRefused_ { false };

    // Effect factory and buses
    EffectFactory effectFactory_;
    typedef std::unique_ptr<EffectBus> EffectBusPtr;
    std::vector<std::vector<EffectBusPtr>> effectBuses_; // first index is the output, then 0 is "main", 1-N are "fx1"-"fxN"
    const std::vector<EffectBusPtr>& getEffectBusesForOutput(uint16_t numOutput) { return effectBuses_[numOutput]; }
    void initEffectBuses();
    void addEffectBusesIfNecessary(uint16_t output);

    int samplesPerBlock_ { config::defaultSamplesPerBlock };
    float sampleRate_ { config::defaultSampleRate };
    float volume_ { Default::globalVolume };
    int numVoices_ { config::numVoices };
    // The id of the next region to build; never reused before a full load
    int nextRegionId_ { 0 };

    // Distribution used to generate random value for the *rand opcodes
    std::uniform_real_distribution<float> randNoteDistribution_ { 0, 1 };

    // Root path
    std::string rootPath_;

    // Control opcodes
    std::string defaultPath_ { "" };
    std::string image_ { "" };
    std::string image_controls_ { "" };
    int noteOffset_ { Default::noteOffset };
    int octaveOffset_ { Default::octaveOffset };
    bool transposeKeyswitches_ { Default::transposeKeyswitches };
    float minSampleRate_ { Default::minSampleRate };

    // Modulation source generators
    std::unique_ptr<ControllerSource> genController_;
    std::unique_ptr<LFOSource> genLFO_;
    std::unique_ptr<FlexEnvelopeSource> genFlexEnvelope_;
    std::unique_ptr<ADSREnvelopeSource> genADSREnvelope_;
    std::unique_ptr<ChannelAftertouchSource> genChannelAftertouch_;
    std::unique_ptr<PolyAftertouchSource> genPolyAftertouch_;

    // Settings per voice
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
    } settingsPerVoice_;

    CallbackBreakdown callbackBreakdown_;
    double dispatchDuration_ { 0 };

    std::chrono::time_point<std::chrono::high_resolution_clock> lastGarbageCollection_;

    Parser parser_;
    std::string lastPath_;
    FileWatch sfzWatch_;
    bool reloading { false };

    std::array<float, config::numCCs> defaultCCValues_ { };
    BitArray<config::numCCs> currentUsedCCs_;
    BitArray<config::numCCs> changedCCsThisCycle_;
    BitArray<config::numCCs> changedCCsLastCycle_;
    // Effect-parameter CC presence, so omitted CCs keep processor defaults.
    // ccDefinedInFile_ is set by set_ccN/set_hdccN and cleared on each load;
    // ccChangedByHost_ is set by host CC events and persists across loads.
    BitArray<config::numCCs> ccDefinedInFile_;
    BitArray<config::numCCs> ccChangedByHost_;

    bool playheadMoved_ { false };
};

} // namespace sfz
