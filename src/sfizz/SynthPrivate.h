#pragma once

#include "Synth.h"
#include "Effects.h"
#include "SisterVoiceRing.h"
#include "TriggerEvent.h"
#include "VoiceManager.h"
#include "Layer.h"
#include "Instrument.h"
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
     * @brief Free the sample files of the current instrument, after a failed load.
     */
    void dropInstrumentFiles();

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
    void setupModMatrix();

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
    const std::string* getCCLabel(int ccNumber) const;
    void setCCLabel(int ccNumber, std::string name);
    const std::string* getKeyswitchLabel(int swNumber) const;
    void setKeyswitchLabel(int swNumber, std::string name);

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

    // Opcode memory; these are used to build regions, as a new region
    // will integrate opcodes from the group, master and global block
    std::vector<Opcode> globalOpcodes_;
    std::vector<Opcode> masterOpcodes_;
    std::vector<Opcode> groupOpcodes_;
    bool globalOpcodesLogged_ { false };
    bool masterOpcodesLogged_ { false };
    bool groupOpcodesLogged_ { false };

    // Set as sw_default if present in the file
    absl::optional<uint8_t> currentSwitch_;
    using RegionViewVector = std::vector<Region*>;
    using LayerViewVector = std::vector<Layer*>;
    using VoiceViewVector = std::vector<Voice*>;
    using LayerPtr = std::unique_ptr<Layer>;
    using RegionPtr = std::unique_ptr<Region>;
    using RegionSetPtr = std::unique_ptr<RegionSet>;
    // Singletons passed as references to the voices (declared before voiceManager_ and effectFactory_ so Logger outlives them)
    Resources resources_;

    VoiceManager voiceManager_;

    // These are more general "groups" than sfz and encapsulates the full hierarchy
    RegionSet* currentSet_ { nullptr };

    // Effect factory and buses
    EffectFactory effectFactory_;

    // The loaded instrument (declared after the effect factory, which
    // outlives its effect buses)
    std::unique_ptr<Instrument> instrument_ { new Instrument };

    typedef std::unique_ptr<EffectBus> EffectBusPtr;
    const std::vector<EffectBusPtr>& getEffectBusesForOutput(uint16_t numOutput) { return instrument_->effectBuses[numOutput]; }
    void initEffectBuses();
    /**
     * @brief Make the voices and modulation sources use the matrix and curves
     * of an instrument, set to the current sample rate and block size.
     */
    void useInstrument(Instrument& instrument);
    void addEffectBusesIfNecessary(uint16_t output);

    int samplesPerBlock_ { config::defaultSamplesPerBlock };
    float sampleRate_ { config::defaultSampleRate };
    float volume_ { Default::globalVolume };
    int numVoices_ { config::numVoices };

    // Distribution used to generate random value for the *rand opcodes
    std::uniform_real_distribution<float> randNoteDistribution_ { 0, 1 };

    // Modulation source generators
    std::unique_ptr<LFOSource> genLFO_;
    std::unique_ptr<FlexEnvelopeSource> genFlexEnvelope_;
    std::unique_ptr<ADSREnvelopeSource> genADSREnvelope_;
    std::unique_ptr<ChannelAftertouchSource> genChannelAftertouch_;
    std::unique_ptr<PolyAftertouchSource> genPolyAftertouch_;

    CallbackBreakdown callbackBreakdown_;
    double dispatchDuration_ { 0 };

    std::chrono::time_point<std::chrono::high_resolution_clock> lastGarbageCollection_;

    Parser parser_;
    std::string lastPath_;
    FileWatch sfzWatch_;
    bool reloading { false };

    BitArray<config::numCCs> changedCCsThisCycle_;
    BitArray<config::numCCs> changedCCsLastCycle_;
    // Set by host CC events, persists across loads, so that the effect CCs
    // that the file does not set keep the processor defaults
    BitArray<config::numCCs> ccChangedByHost_;

    bool playheadMoved_ { false };
};

} // namespace sfz
