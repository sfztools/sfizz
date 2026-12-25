#pragma once

#include "Synth.h"
#include "Effects.h"
#include "SisterVoiceRing.h"
#include "TriggerEvent.h"
#include "Layer.h"
#include "FilePool.h"
#include "Instrument.h"
#include "BitArray.h"
#include <absl/functional/function_ref.h>
#include <atomic>
#include <algorithm>
#include <array>
#include <mutex>
#include "parser/Parser.h"
#include "parser/ParserListener.h"
#include "utility/FileWatch.h"
#include "utility/Handoff.h"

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

    // Switching instruments while the audio thread runs. A load builds the
    // instrument aside on the control thread (`building_`) and publishes it
    // through `instrumentHandoff_`; the audio thread adopts it at its next
    // call, and gives back the instruments it no longer uses.

    /**
     * @brief Start building an empty instrument and clear the parsing state of
     * its headers.
     */
    void startBuilding(int numVoices);

    /**
     * @brief Hand an instrument over to the audio thread, on the control
     * thread. It replaces a pending instrument the audio thread did not
     * adopt yet.
     */
    void publish(std::unique_ptr<Instrument> instrument);

    /**
     * @brief Delete the instruments and the updates that the audio thread
     * handed back, on the control thread.
     */
    void freeReplacedInstruments();

    // Changing the number of voices, the preload size or the regions while the
    // audio thread plays the instrument. The control thread makes the voices,
    // the layers and their processors and loads the samples, and the audio
    // thread puts them in place at its next call. The notes that play keep
    // their voices, their regions and their sample data.
    struct InstrumentUpdate {
        // Instrument::number of the instrument to update
        uint64_t instrumentNumber { 0 };
        // Increases with each update, for Instrument::lastUpdate
        uint64_t number { 0 };
        // The new polyphony, and the voices to add for it: none if the
        // instrument already has enough
        absl::optional<int> numVoices;
        std::vector<Voice> voices;
        std::vector<std::pair<Region*, FileDataPtr>> samples;

        // The regions to put in place, or null if they did not change. The
        // instrument owns the layers (see Instrument::layers).
        std::unique_ptr<Instrument::RegionTable> regions;
        std::vector<Layer*> added;
        std::vector<Layer*> removed;
        // What the added regions need from the instrument: sw_default,
        // polyphony groups, room in the activation lists, and, only if there
        // are more than before, held CCs, outputs, and voices to take the
        // missing filters, EQs, LFOs and envelopes from
        absl::optional<uint8_t> currentSwitch;
        VoiceManager::PolyphonyGroups polyphonyGroups;
        ActivationLists activationLists;
        std::vector<Instrument::HeldCC> heldCCs;
        std::vector<std::vector<Instrument::EffectBusPtr>> effectBuses;
        std::vector<Voice> processors;
    };

    /**
     * @brief Get an update for the newest instrument to add changes to, on the
     * control thread. It has the changes that the audio thread did not apply yet.
     */
    std::unique_ptr<InstrumentUpdate> startUpdate();

    /**
     * @brief Apply an update to the current instrument if it is for this one,
     * on the audio thread.
     */
    void applyUpdate(InstrumentUpdate& update) noexcept;
    void applyRegions(InstrumentUpdate& update) noexcept;

    /**
     * @brief Add the regions of an SFZ text to the newest instrument, on the
     * control thread. If one of them can't be loaded, nothing changes.
     *
     * @param replaced the index of the region that the text replaces with a
     *                 single one, or none to add the regions after the others
     * @return false if nothing changed
     */
    bool addRegions(absl::string_view text, absl::optional<size_t> replaced);

    /**
     * @brief Take a layer of the newest instrument out, on the control thread,
     * leaving its index empty. It is freed when the audio thread is done with it.
     */
    void removeLayer(size_t index, InstrumentUpdate& update);

    /**
     * @brief Apply the host settings and the loaded tuning, then switch to
     * the published instrument if there is one, and apply the published
     * update, on the audio thread. The previous instrument plays out (see
     * playOut()).
     */
    void adoptPendingInstrument() noexcept;

    /**
     * @brief Stop the replaced instruments and switch to the published one
     * without playing out the current one; only while the audio thread does
     * not run, for the sample rate and block size changes. Another thread can
     * load a file at the same time.
     */
    void resetInstruments() noexcept;

    /**
     * @brief Publish the settings that a load reads and the audio thread
     * may change, on the audio thread.
     */
    void publishLoadSettings() noexcept;

    /**
     * @brief Apply the settings that the host changed from another thread
     * (legacy levels, sustain cancels release), on the audio thread.
     */
    void applyHostSettings() noexcept;

    /**
     * @brief Let a replaced instrument play out in a free slot. When the
     * slots are full, the oldest replaced instrument stops and gives up
     * its slot. With no slots, the instrument stops.
     */
    void playOut(Instrument* previous) noexcept;

    /**
     * @brief Bring the MIDI state and the synth-wide settings in line with
     * the instrument just adopted, on the audio thread.
     *
     * @param sameFile whether the replaced instrument came from the same file,
     *                 in which case the CCs that the host sent stay
     */
    void activateInstrument(bool sameFile) noexcept;

    /**
     * @brief Hand the replaced instruments that ended back to the control
     * thread, on the audio thread.
     */
    void handBackEndedInstruments() noexcept;

    /**
     * @brief Delete the replaced instruments; only while the audio thread
     * does not run.
     */
    void dropRetiringInstruments();

    /**
     * @brief The newest instrument a load published, for the getters on the
     * control thread. The audio thread does not change it, and only a load
     * replaces it.
     */
    Instrument& controlInstrument() noexcept { return *controlInstrument_; }
    const Instrument& controlInstrument() const noexcept { return *controlInstrument_; }

    /**
     * @brief Stop the voices of the replaced instruments, on the audio
     * thread; they leave their slots at once, and the next load frees them.
     */
    void stopRetiringInstruments() noexcept;

    /**
     * @brief Call f on the current instrument, then on each replaced
     * instrument that still plays out.
     */
    template <class F>
    void forEachInstrument(F&& f)
    {
        f(*instrument_);
        forEachRetiringInstrument(f);
    }

    /**
     * @brief Same as above, with the CC values of each instrument in the MIDI
     * state during its call. Only for the audio thread, whenever f reads CCs.
     * Calls to this do not nest.
     */
    template <class F>
    void forEachInstrumentWithCCs(F&& f)
    {
        f(*instrument_);
        forEachRetiringInstrument([&](Instrument& retiring) {
            MidiState& midiState = resources_.getMidiState();
            retiring.swapHeldCCs(midiState);
            f(retiring);
            retiring.swapHeldCCs(midiState);
        });
    }

    /**
     * @brief Call f on each replaced instrument that still plays out.
     */
    template <class F>
    void forEachRetiringInstrument(F&& f)
    {
        for (auto& retiring : retiring_) {
            if (retiring && retiring->retirement.playingOut)
                f(*retiring);
        }
    }

    /**
     * @brief Set a CC to the default of the instrument the audio thread
     * switches to. The replaced instruments that still play out keep their
     * value, and any ramp in progress.
     */
    void setCCFromFile(int cc, float value) noexcept;

    /**
     * @brief Call f on each active voice, of the current instrument and of
     * the replaced instruments that still play out. The MIDI state has the CC
     * values of the current instrument.
     */
    template <class F>
    void forEachActiveVoice(F&& f)
    {
        forEachInstrument([&f](Instrument& instrument) {
            instrument.forEachActiveVoice(f);
        });
    }

    /**
     * @brief Render the voices and effects of an instrument, adding them to
     * the output buffer.
     *
     * @return true if the instrument added nothing above the silence level
     */
    bool renderInstrument(Instrument& instrument, AudioSpan<float> buffer,
        AudioSpan<float> tempSpan, AudioSpan<float> tempMixSpan) noexcept;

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
     * @brief Change what decides which events reach the region of a layer of
     * the current instrument, on the audio thread: its keys, CCs, keyswitches,
     * trigger or conditions. The layer then listens to the new events, and its
     * switches follow the current MIDI state.
     *
     * This can allocate, like the messages which call it.
     *
     * @param change changes the region of the layer
     */
    void changeActivation(Layer& layer, absl::FunctionRef<void(Region&)> change);

    /**
     * @brief Load an SFZ document: replace the instrument with a new one,
     * let the previous one play out if it still sounds, parse with `parse`
     * and finalize.
     *
     * @param path the path of the document, real or virtual
     * @param parse calls the parser on the document
     * @return false if the load failed
     */
    bool loadSfz(const fs::path& path, absl::FunctionRef<void(Parser&)> parse);

    /**
     * @brief The number of active voices, of the current instrument and of
     * the replaced ones, not counting the overflow voices of each.
     */
    int getNumActiveVoices() noexcept
    {
        int activeVoices = 0;
        forEachInstrument([&](Instrument& instrument) {
            activeVoices += instrument.getNumActiveVoices();
        });
        return activeVoices;
    }

    /**
     * @brief Finalize SFZ loading, following a successful execution of the
     * parsing step.
     */
    void finalizeSfzLoad();

    /**
     * @brief Load the samples of the regions being built and complete their
     * settings. The regions whose samples can't be loaded are dropped.
     */
    void prepareRegions();

    /**
     * @brief Set the oversampling factor of the voices from the sample rate
     * and `hint_min_samplerate`. Voices only oversample if the file asks for
     * a minimum sample rate above the current one.
     */
    void updateOversampling(Instrument& instrument);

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
     * @brief Check if we have to kill any voice when starting a new one
     *      on the specified region with the specified note/cc number
     *
     * @param region
     * @param delay
     * @param number
     */
    void checkOffGroups(const Region* region, int delay, int number, bool chokedByCC = false);


    /**
     * @brief Resets the callback duration breakdown to 0
     */
    void resetCallbackBreakdown();

    // Parse-time working state (not part of the loaded Instrument)
    std::vector<Opcode> globalOpcodes_;
    std::vector<Opcode> masterOpcodes_;
    std::vector<Opcode> groupOpcodes_;
    bool globalOpcodesLogged_ { false };
    bool masterOpcodesLogged_ { false };
    bool groupOpcodesLogged_ { false };
    std::string defaultPath_;
    // While parsing regions to add, which can't come with the other headers
    bool addingRegions_ { false };
    bool otherHeaderFound_ { false };

    using RegionViewVector = std::vector<Region*>;
    using VoiceViewVector = std::vector<Voice*>;
    using LayerPtr = std::unique_ptr<Layer>;
    using RegionPtr = std::unique_ptr<Region>;
    using RegionSetPtr = std::unique_ptr<RegionSet>;
    // Singletons passed as references to the voices (declared before the
    // instrument and effectFactory_ so Logger outlives them)
    Resources resources_;

    // These are more general "groups" than sfz and encapsulates the full hierarchy
    RegionSet* currentSet_ { nullptr };

    // Effect factory and buses
    EffectFactory effectFactory_;

    // The loaded instrument (declared after the effect factory, which
    // outlives its effect buses)
    // The instrument the audio thread plays, which it owns (deleted through
    // instrumentHandoff_ or by the destructor)
    Instrument* instrument_ { nullptr };

    // Instruments that a load replaced while they still sounded; the render
    // goes on playing their voices and effect tails until they end. Owned
    // by the audio thread.
    std::array<Instrument*, config::maxRetiringInstruments> retiring_ {};

    // Instruments that a load publishes. The current one, the published one, and
    // the retiring ones are all that can be alive.
    Handoff<Instrument, 4 * (config::maxRetiringInstruments + 2)> instrumentHandoff_;
    // The newest published instrument, for the control thread getters only
    Instrument* controlInstrument_ { nullptr };
    // The voices that this instrument has, with those of a pending update
    int controlVoiceSlots_ { 0 };
    // Counts the instruments, for Instrument::number
    uint64_t publishedCount_ { 0 };
    // The instrument a load is building, on the control thread
    std::unique_ptr<Instrument> building_;

    // Changes of the voices, the preload size and the regions
    Handoff<InstrumentUpdate> updateHandoff_;
    // Counts the updates, for InstrumentUpdate::number
    uint64_t updateCount_ { 0 };

    // Counts the instruments that started to play out, to find the oldest
    uint64_t retirementCount_ { 0 };
    // SynthConfig::legacyLevels for the control thread: set by
    // setLegacyLevels(), or by the audio thread after a message
    std::atomic<bool> legacyLevels_ { false };
    // Set by the host setters, one bit per setting; the audio thread then
    // applies the settings that changed
    enum : unsigned {
        kLegacyLevelsChanged = 1 << 0,
        kSustainCancelsReleaseChanged = 1 << 1,
    };
    std::atomic<unsigned> hostSettingsChanged_ { 0 };

    typedef std::unique_ptr<EffectBus> EffectBusPtr;

    // The host can change the sample rate and the block size on one thread
    // while another one loads a file or changes its regions: this keeps an
    // instrument or an update from being published with the previous values,
    // and the layers from changing in the meantime. Held briefly, and never by
    // the audio thread.
    std::mutex audioSettingsMutex_;
    int samplesPerBlock_ { config::defaultSamplesPerBlock };
    float sampleRate_ { config::defaultSampleRate };
    float volume_ { Default::globalVolume };
    // Atomic for the getters, which any thread can call
    std::atomic<int> numVoices_ { config::numVoices };

    // Distribution used to generate random value for the *rand opcodes
    std::uniform_real_distribution<float> randNoteDistribution_ { 0, 1 };

    CallbackBreakdown callbackBreakdown_;
    double dispatchDuration_ { 0 };

    Parser parser_;
    absl::optional<std::string> lastPath_;
    // Instrument::fileNumber of the last load
    uint64_t lastFileNumber_ { 0 };
    FileWatch sfzWatch_;

    std::atomic<uint32_t> preloadSize_ { config::preloadSize };
    // Set by setSustainCancelsRelease(); a file's hint_sustain_cancels_release
    // replaces it until the next load
    std::atomic<bool> hostSustainCancelsRelease_ { Default::sustainCancelsRelease };

    BitArray<config::numCCs> changedCCsThisCycle_;
    BitArray<config::numCCs> changedCCsLastCycle_;
    // The CCs that the host sent since another file was loaded, or since it
    // reset the controllers. They keep their values when the file is reloaded,
    // and the effect CCs in neither this nor the file keep the processor
    // defaults.
    BitArray<config::numCCs> ccChangedByHost_;

    bool playheadMoved_ { false };
};

} // namespace sfz
