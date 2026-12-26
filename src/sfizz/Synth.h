// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "AudioSpan.h"
#include "BitArray.h"
#include "Config.h"
#include "Defaults.h"
#include "FilePool.h"
#include "FileSource.h"
#include "Filesystem.h"
#include "Instrument.h"
#include "InstrumentLoader.h"
#include "LabelTable.h"
#include "Messaging.h"
#include "Resources.h"
#include "Voice.h"
#include "utility/FileWatch.h"
#include "utility/Handoff.h"
#include "utility/LeakDetector.h"
#include "utility/NumericId.h"
#include <absl/functional/function_ref.h>
#include <absl/strings/string_view.h>
#include <absl/types/optional.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace sfz {

/**
 * @brief How a saved SFZ file lays out its headers.
 */
enum class SfzExportMode {
    //! Only <region> headers, each with all of its opcodes. Polyphony
    //! limits of <global>, <master> and <group> headers are lost.
    Flat,
    //! A <group> for each loaded group, holding the opcodes all of its
    //! regions share. <global> and <master> are only written to keep their
    //! polyphony limits.
    GroupsOnly,
    //! The loaded <global>, <master> and <group> headers, each holding the
    //! opcodes that all of the regions below it share.
    OriginalStructure,
};

/**
 * @brief This class is the core of the sfizz library. In C++ it is the main point
 * of entry and in C the interface basically maps the functions of the class into
 * C bindings.
 *
 * The JACK client provides an example of how you can use this class as an entry
 * point for your own projects. Just include this header and compile against the
 * static library. If you wish to use the shared library you should rather use the
 * C bindings.
 *
 * The Synth object contains:
 * - The Instrument that it plays, with the regions of the SFZ file and the voices
 *      which play them, and the previous ones until their notes end.
 * - An InstrumentLoader, which makes an instrument from an SFZ file.
 * - Some singleton resources, particularly the midiState which contains the current
 *      midi status (note is on or off, last note velocity, current CC values, ...)
 *      as well as a FilePool that preloads and give access to files.
 *
 * The synth is callback based, in the sense that it renders audio block by block
 * using the renderBlock() function. Between each call to renderBlock() you have to
 * send the relevent events for the block in the form of MIDI events: noteOn(),
 * noteOff(), cc(). You can also send pitchBend(), aftertouch() and bpm()
 * events -- but as of 2019 they are not handled.
 *
 * All events have a delay information, which must be less than the size of the
 * next call to renderBlock() in units of frames or samples. For example, if you
 * will call to render a block of 256 samples, all the events you send to the
 * synth should have a delay parameter strictly lower than 256. Events beyond 256
 * may be completely ignored by the synth as the incoming event buffer is cleared
 * during the renderBlock() call. You SHOULD also feed the midi events in the correct
 * order.
 *
 * The jack_client.cpp file contains examples of the most classical usage of the
 * synth and can be used as a reference.
 */
class Synth final {
public:
    /**
     * @brief Construct a new Synth object with a default number of voices.
     *
     */
    Synth();
    /**
     * @brief Destructor
     */
    ~Synth();
    Synth(const Synth& other) = delete;
    Synth& operator=(const Synth& other) = delete;
    Synth(Synth&& other) = delete;
    Synth& operator=(Synth&& other) = delete;
    /**
     * @brief Processing mode
     */
    enum ProcessMode {
        ProcessLive,
        ProcessFreewheeling,
    };

    /**
     * @brief Replace the current instrument with a new SFZ file.
     *
     * The notes that play keep playing on the previous instrument until they
     * end, and its effects ring out; new notes play on the new instrument.
     * Up to SynthConfig::retiringInstruments previous instruments can play
     * out at once; past that, the switch stops the oldest one.
     *
     * It runs on the control thread while the audio thread renders: the
     * audio thread switches to the new instrument at its next call, and the
     * getters show it at once. The set_ccN values and the hints of the file
     * take effect at the switch. Loading the path of the previous load again
     * keeps the CCs that the host sent, the keyswitch that the player chose if
     * the file still has it, and the round robin positions; replacing it by
     * another path sets all the CCs to the defaults of the new file, and starts
     * from its sw_default. It is not reentrant, so you should not call it from
     * concurrent threads.
     *
     * @param file
     * @param source where the file, the files it includes and its samples are
     *               read from, as long as the instrument plays
     * @return true
     * @return false if the file was not found or no regions were loaded.
     */
    bool loadSfzFile(const fs::path& file,
        std::shared_ptr<const FileSource> source = FileSource::fileSystem());
    /**
     * @brief Replace the current instrument with an SFZ document from memory.
     *
     * This is similar to loadSfzFile() in functionality.
     * This accepts a virtual path name for the imaginary sfz file, which is not
     * required to exist on disk. The purpose of the virtual path is to locate
     * samples with relative paths.
     *
     * @param path The virtual path of the SFZ file, as string.
     * @param text The contents of the virtual SFZ file.
     * @param source where the included files and the samples are read from, as
     *               long as the instrument plays
     *
     * @return @false if no regions were loaded, @true otherwise.
     */
    bool loadSfzString(const fs::path& path, absl::string_view text,
        std::shared_ptr<const FileSource> source = FileSource::fileSystem());

    /**
     * @brief Save the loaded instrument to an SFZ file.
     *
     * The file is written from the regions as they are now, including the
     * changes made after loading. It is a single file without #define or
     * #include, and opcodes left at their default value are not written.
     * Sample and image paths are written relative to the saved file. Loading
     * the saved file gives back the same instrument.
     *
     * @param file the file to write
     * @param mode how the <global>, <master> and <group> headers are laid out
     * @return false if the file could not be written
     */
    bool saveSfzFile(const fs::path& file, SfzExportMode mode = SfzExportMode::GroupsOnly) const;

    /**
     * @brief Write the loaded instrument as SFZ text, like saveSfzFile().
     *
     * @param path the path the text will be saved to; sample and image paths
     *             are written relative to its directory
     * @param mode how the <global>, <master> and <group> headers are laid out
     */
    std::string exportSfzString(const fs::path& path, SfzExportMode mode = SfzExportMode::GroupsOnly) const;

    /**
     * @brief Sets the tuning from a Scala file loaded from the file system.
     *
     * @param  path   The path to the file in Scala format.
     * @return @true when tuning scale loaded OK,
     *         @false if some error occurred.
     */
    bool loadScalaFile(const fs::path& path);
    /**
     * @brief Sets the tuning from a Scala file loaded from memory.
     *
     * @param  text   The contents of the file in Scala format.
     * @return @true when tuning scale loaded OK,
     *         @false if some error occurred.
     */
    bool loadScalaString(const std::string& text);
    /**
     * @brief Sets the keyboard mapping from a KBM file loaded from the file system.
     *
     * @param  path   The path to the file in KBM format.
     * @return @true when keyboard mapping loaded OK,
     *         @false if some error occurred.
     */
    bool loadKbmFile(const fs::path& path);
    /**
     * @brief Sets the keyboard mapping from a KBM file loaded from memory.
     *
     * @param  text   The contents of the file in KBM format.
     * @return @true when keyboard mapping loaded OK,
     *         @false if some error occurred.
     */
    bool loadKbmString(const std::string& text);
    /**
     * @brief Sets the scala root key.
     *
     * @param rootKey The MIDI number of the Scala root key (default 60 for C4).
     */
    void setScalaRootKey(int rootKey);
    /**
     * @brief Gets the scala root key.
     *
     * @return The MIDI number of the Scala root key (default 60 for C4).
     */
    int getScalaRootKey() const;
    /**
     * @brief Sets the reference tuning frequency.
     *
     * @param frequency The frequency which indicates where standard tuning A4 is (default 440 Hz).
     */
    void setTuningFrequency(float frequency);
    /**
     * @brief Gets the reference tuning frequency.
     *
     * @return The frequency which indicates where standard tuning A4 is (default 440 Hz).
     */
    float getTuningFrequency() const;
    /**
     * @brief Configure stretch tuning using a predefined parametric Railsback curve.
     *
     * @param ratio The parameter in domain 0-1.
     */
    void loadStretchTuningByRatio(float ratio);
    /**
     * @brief Get the current number of regions loaded
     *
     * @return int
     */
    int getNumRegions() const noexcept;
    /**
     * @brief Get the current number of groups loaded
     *
     * @return int
     */
    int getNumGroups() const noexcept;
    /**
     * @brief Get the current number of masters loaded
     *
     * @return int
     */
    int getNumMasters() const noexcept;
    /**
     * @brief Get the current number of curves loaded
     *
     * @return int
     */
    int getNumCurves() const noexcept;
    /**
     * @brief Find the layer which is associated with the given identifier.
     *
     * @param id
     * @return Layer*
     */
    Layer* getLayerById(NumericId<Region> id) noexcept;
    /**
     * @brief Find the region which is associated with the given identifier.
     *
     * @param id
     * @return const Region*
     */
    const Region* getRegionById(NumericId<Region> id) const noexcept;
    /**
     * @brief Get a raw view into a specific layer. This is mostly used
     * for testing.
     *
     * @param idx
     * @return const Layer*
     */
    const Layer* getLayerView(int idx) const noexcept;
    /**
     * @brief Get a raw view into a specific region. This is mostly used
     * for testing.
     *
     * @param idx
     * @return const Region*
     */
    const Region* getRegionView(int idx) const noexcept;
    /**
     * @brief Get a raw view into a specific voice. This is mostly used
     * for testing.
     * Call it on the audio thread, or while it does not run. The voices added
     * by setNumVoices() are there after the next call on the audio thread.
     *
     * @param idx
     * @return const Voice*
     */
    const Voice* getVoiceView(int idx) const noexcept;
    /**
     * @brief Whether the voices started by a note-off, then the released
     * notes, give way first at the polyphony (hint_release_voices_yield).
     */
    bool getReleaseVoicesYield() const noexcept;
    /**
     * @brief Get the number of voice slots, which includes the overflow
     * voices fading out past the polyphony. This is mostly used for testing.
     * Call it on the audio thread, or while it does not run.
     */
    int getNumVoiceSlots() const noexcept;
    /**
     * @brief Get a raw view into a voice slot, including the overflow ones.
     * This is mostly used for testing.
     * Call it on the audio thread, or while it does not run.
     */
    const Voice* getVoiceSlotView(int slot) const noexcept;
    /**
     * @brief Get the first voice slot after `slot` whose voice is not free,
     * or -1. This is mostly used for testing.
     * Call it on the audio thread, or while it does not run.
     */
    int nextActiveVoiceSlot(int slot) const noexcept;
    /**
     * @brief Get a raw view into a specific effect bus. This is mostly used
     * for testing.
     * You'll need to include "Effects.h" to resolve the forward declaration.
     *
     * @param idx
     * @param output
     * @return const EffectBus*
     */
    const EffectBus* getEffectBusView(int idx, int output = 0) const noexcept;
    /**
     * @brief Get a raw view into a specific set of regions. This is mostly used
     * for testing.
     * You'll need to include "RegionSet.h" to resolve the forward declaration.
     *
     * @param idx
     * @return const RegionSet*
     */
    const RegionSet* getRegionSetView(int idx) const noexcept;
    /**
     * @brief Get a raw view into a specific polyphony group. This is mostly used
     * for testing.
     * You'll need to include "PolyphonyGroup.h" to resolve the forward declaration.
     *
     * @param idx
     * @return const PolyphonyGroup*
     */
    const PolyphonyGroup* getPolyphonyGroupView(int idx) const noexcept;
    /**
     * @brief Get the number of polyphony groups
     *
     * @return unsigned
     */
    unsigned getNumPolyphonyGroups() const noexcept;
    /**
     * @brief Get a list of unknown opcodes. The lifetime of the
     * string views in the code are linked to the currently loaded
     * sfz file.
     *
     * TODO: change this to strings we don't really care about performance
     * here and this hurts the C interface.
     *
     * @return std::set<absl::string_view>
     */
    const std::vector<std::string>& getUnknownOpcodes() const noexcept;
    /**
     * @brief Get the paths of the files that the last load did not find: the
     * SFZ file itself, the files it includes and its samples.
     *
     * @return const std::vector<std::string>&
     */
    const std::vector<std::string>& getMissingFiles() const noexcept;
    /**
     * @brief Get the number of preloaded samples in the synth
     *
     * @return size_t
     */
    size_t getNumPreloadedSamples() const noexcept;

    /**
     * @brief Set the maximum size of the blocks for the callback. The actual
     * size can be lower in each callback but should not be larger
     * than this value. The audio thread must not run, but another thread can
     * load a file at the same time.
     *
     * @param samplesPerBlock
     */
    void setSamplesPerBlock(int samplesPerBlock) noexcept;
    /**
     * @brief Get the maximum size of the blocks for the callback. The actual
     * size can be lower in each callback but should not be larger
     * than this value.
     */
    int getSamplesPerBlock() const noexcept;
    /**
     * @brief Set the sample rate. If you do not call it it is initialized
     * to sfz::config::defaultSampleRate. The audio thread must not run, but
     * another thread can load a file at the same time.
     *
     * @param sampleRate
     */
    void setSampleRate(float sampleRate) noexcept;
    /**
     * @brief Get the default resampling quality for the given mode.
     *
     * @param mode the processing mode
     *
     * @return the quality setting
     */
    int getSampleQuality(ProcessMode mode);
    /**
     * @brief Set the default resampling quality for the given mode.
     *
     * @param mode the processing mode
     * @param quality the quality setting
     */
    void setSampleQuality(ProcessMode mode, int quality);
    /**
     * @brief Get the default oscillator quality for the given mode.
     *
     * @param mode the processing mode
     *
     * @return the quality setting
     */
    int getOscillatorQuality(ProcessMode mode);
    /**
     * @brief Set the default oscillator quality for the given mode.
     *
     * @param mode the processing mode
     * @param quality the quality setting
     */
    void setOscillatorQuality(ProcessMode mode, int quality);
    /**
     * @brief Set whether pressing the sustain pedal cancels the releases.
     * It can be called while the audio thread renders; the audio thread
     * applies it at its next call.
     *
     * @param value
     */
    void setSustainCancelsRelease(bool value);
    /**
     * @brief Use the levels of sfizz 1.2 and earlier: +3dB make-up gain per
     * pan stage, equal-power width, CC11 connected to amplitude by default,
     * and CC7 and CC10 controlling the volume and the pan unless a region
     * uses them. The CC connections change on the next file load.
     * It can be called while the audio thread renders; the audio thread
     * applies it at its next call.
     *
     * @param value
     */
    void setLegacyLevels(bool value);
    /**
     * @brief Whether the levels of sfizz 1.2 and earlier are used
     */
    bool getLegacyLevels() const noexcept;
    /**
     * @brief Set the minimum duration of a note, in seconds. A note released
     * earlier has its release postponed until it has played this long.
     * 0 (the default) disables it.
     *
     * @param duration
     */
    void setMinimumNoteDuration(float duration) noexcept;
    /**
     * @brief Get the minimum duration of a note, in seconds.
     */
    float getMinimumNoteDuration() const noexcept;
    /**
     * @brief Get the current value for the volume, in dB.
     *
     * @return float
     */
    float getVolume() const noexcept;
    /**
     * @brief Set the value for the volume. This value will be
     * clamped within sfz::default::volumeRange.
     *
     * @param volume
     */
    void setVolume(float volume) noexcept;

    /**
     * @brief Send a note on event to the synth
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to renderBlock().
     * @param noteNumber the midi note number
     * @param velocity the midi note velocity
     */
    void noteOn(int delay, int noteNumber, int velocity) noexcept;
    /**
     * @brief Send a high-precision note on event to the synth
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to renderBlock().
     * @param noteNumber the midi note number
     * @param velocity the normalized midi note velocity, in domain 0 to 1
     */
    void hdNoteOn(int delay, int noteNumber, float velocity) noexcept;
    /**
     * @brief Send a note off event to the synth
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to renderBlock().
     * @param noteNumber the midi note number
     * @param velocity the midi note velocity
     */
    void noteOff(int delay, int noteNumber, int velocity) noexcept;
    /**
     * @brief Send a high-precision note off event to the synth
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to renderBlock().
     * @param noteNumber the midi note number
     * @param velocity the normalized midi note velocity, in domain 0 to 1
     */
    void hdNoteOff(int delay, int noteNumber, float velocity) noexcept;
    /**
     * @brief Send a CC event to the synth
     *
     * @param delay the delay at which the event occurs; this should be lower than the size of
     *              the block in the next call to renderBlock().
     * @param ccNumber the cc number
     * @param ccValue the cc value
     */
    void cc(int delay, int ccNumber, int ccValue) noexcept;
    /**
     * @brief Send a high precision CC event to the synth
     *
     * @param delay the delay at which the event occurs; this should be lower than the size of
     *              the block in the next call to renderBlock().
     * @param ccNumber the cc number
     * @param normValue the normalized cc value, in domain 0 to 1
     */
    void hdcc(int delay, int ccNumber, float normValue) noexcept;
    /**
     * @brief Send a program change event to the synth
     *
     * @param delay the delay at which the event occurs; this should be lower than the size of
     *              the block in the next call to renderBlock().
     * @param ccNumber the program number
     */
    void programChange(int delay, int program) noexcept;
    /**
     * @brief Send a high precision CC automation to the synth
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to renderBlock().
     * @param ccNumber the cc number.
     * @param normValue the normalized cc value, in domain 0 to 1.
     */
    void automateHdcc(int delay, int ccNumber, float normValue) noexcept;
    /**
     * @brief Get the current value of a controller under the current instrument
     *
     * @param ccNumber the cc number
     * @return the current value
     */
    float getHdcc(int ccNumber);
    /**
     * @brief Get the default value of a controller under the current instrument
     *
     * @param ccNumber the cc number
     * @return the default value
     */
    float getDefaultHdcc(int ccNumber);
   /**
     * @brief Send a pitch bend event to the synth
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to
     *              renderBlock().
     * @param pitch the pitch value centered between -8192 and 8192
     */
    void pitchWheel(int delay, int pitch) noexcept;
   /**
     * @brief Send a high-precision pitch bend event to the synth
     *
     * @param delay the delay at which the event occurs; this should be lower
     *              than the size of the block in the next call to
     *              renderBlock().
     * @param pitch the normalized pitch value centered between -1 and 1
     */
    void hdPitchWheel(int delay, float pitch) noexcept;
    /**
     * @brief Send a aftertouch event to the synth
     *
     * @param delay the delay at which the event occurs; this should be lower than the size of
     *              the block in the next call to renderBlock().
     * @param aftertouch the aftertouch value
     */
    void channelAftertouch(int delay, int aftertouch) noexcept;
    /**
     * @brief Send a high precision aftertouch event to the synth
     *
     * @param delay the delay at which the event occurs; this should be lower than the size of
     *              the block in the next call to renderBlock().
     * @param normAftertouch the normalized aftertouch value, in domain 0 to 1
     */
    void hdChannelAftertouch(int delay, float normAftertouch) noexcept;
    /**
     * @brief Send a tempo event to the synth
     *
     * @param delay the delay at which the event occurs; this should be lower than the size of
     *              the block in the next call to renderBlock(), and ordered with respect to
     *              calls to tempo(), timeSignature(), timePosition(), and playbackState().
     * @param secondsPerQuarter the new period of the quarter note
     */
    void tempo(int delay, float secondsPerQuarter) noexcept;
    /**
     * @brief Send a tempo event to the synth
     *
     * @param delay the delay at which the event occurs; this should be lower than the size of
     *              the block in the next call to renderBlock(), and ordered with respect to
     *              calls to tempo(), timeSignature(), timePosition(), and playbackState().
     * @param beatsPerMinute the new tempo, in beats per minute
     */
    void bpmTempo(int delay, float beatsPerMinute) noexcept;
    /**
     * @brief Send a polyphonic aftertouch event to the synth
     *
     * @param delay
     * @param noteNumber
     * @param normAftertouch
     */
    void polyAftertouch(int delay, int noteNumber, int aftertouch) noexcept;
    /**
     * @brief Send a polyphonic aftertouch event to the synth
     *
     * @param delay
     * @param noteNumber
     * @param normAftertouch
     */
    void hdPolyAftertouch(int delay, int noteNumber, float normAftertouch) noexcept;
    /**
     * @brief       Send the time signature.
     *
     * @param delay the delay at which the event occurs; this should be lower than the size of
     *              the block in the next call to renderBlock(), and ordered with respect to
     *              calls to tempo(), timeSignature(), timePosition(), and playbackState().
     * @param beats_per_bar The number of beats per bar, or time signature numerator.
     * @param beat_unit The note corresponding to one beat, or time signature denominator.
     */
    void timeSignature(int delay, int beatsPerBar, int beatUnit);
    /**
     * @brief Send the time position.
     *
     * @param delay the delay at which the event occurs; this should be lower than the size of
     *              the block in the next call to renderBlock(), and ordered with respect to
     *              calls to tempo(), timeSignature(), timePosition(), and playbackState().
     * @param bar The current bar.
     * @param bar_beat The fractional position of the current beat within the bar.
     */
    void timePosition(int delay, int bar, double barBeat);
    /**
     * @brief Send the playback state.
     *
     * @param delay the delay at which the event occurs; this should be lower than the size of
     *              the block in the next call to renderBlock(), and ordered with respect to
     *              calls to tempo(), timeSignature(), timePosition(), and playbackState().
     * @param playback_state The playback state, 1 if playing, 0 if stopped.
     */
    void playbackState(int delay, int playbackState);

    /**
     * @brief Render an block of audio data in the buffer. This call will reset
     * the synth in its waiting state for the next batch of events. The size of
     * the block is integrated in the AudioSpan object. You can build an
     * AudioSpan implicitely from a large number of source objects; check the
     * AudioSpan reference for more precision.
     *
     * @param buffer the buffer to write the next block into; this should be a
     * stereo buffer.
     */
    void renderBlock(AudioSpan<float> buffer) noexcept;

    /**
     * @brief Get the number of active voices, including the voices of the
     * previous instruments that still play out after a load; it can exceed
     * getNumVoices(). Call it on the audio thread, or while it does not run:
     * the audio thread switches and frees instruments.
     *
     * @return int
     */
    int getNumActiveVoices() const noexcept;

    /**
     * @brief Get the active voices as a view, on the audio thread or while
     * it does not run
     *
     * @return std::vector<const Voice*>
     */
    std::vector<const Voice*> getActiveVoices() const noexcept;

    /**
     * @brief Get the total number of voices in the synth (the polyphony)
     *
     * @return int
     */
    int getNumVoices() const noexcept;
    /**
     * @brief Change the number of voices (the polyphony), on the control
     * thread. The audio thread can render meanwhile, and applies the change at
     * its next call. The notes that play go on: with a lower number, they can
     * exceed it until they end.
     *
     * @param numVoices
     */
    void setNumVoices(int numVoices) noexcept;

    /**
     * @brief Set the preloaded file size, on the control thread. This reads
     * the start of the samples again and can take a long time to return. The
     * audio thread can render meanwhile, and gives the new data to the regions
     * at its next call. The notes that play keep the data they have.
     *
     * @param preloadSize
     */
    void setPreloadSize(uint32_t preloadSize) noexcept;

    /**
     * @brief get the current preloaded file size
     *
     * @return Oversampling
     */
    uint32_t getPreloadSize() const noexcept;

    /**
     * @brief Gets the number of allocated buffers.
     *
     * @return  The allocated buffers.
     */
    int getAllocatedBuffers() const noexcept { return Buffer<float>::counter().getNumBuffers(); }

    /**
     * @brief Gets the number of bytes allocated through the buffers
     *
     * @return  The allocated bytes.
     */
    int getAllocatedBytes() const noexcept { return Buffer<float>::counter().getTotalBytes(); }

    /**
     * @brief Enable freewheeling on the synth. This will wait for background
     * loaded files to finish loading before each render callback to ensure that
     * there will be no dropouts.
     *
     */
    void enableFreeWheeling() noexcept;
    /**
     * @brief Disable freewheeling on the synth. You should disable freewheeling
     * before live use of the plugin otherwise the audio thread will lock.
     *
     */
    void disableFreeWheeling() noexcept;

    Resources& getResources() noexcept;
    const Resources& getResources() const noexcept;

    /**
     * @brief Get the instrument currently loaded.
     * The reference is invalidated by the next load or clear.
     */
    Instrument& getInstrument() noexcept;
    const Instrument& getInstrument() const noexcept;
    /**
     * @brief The number of replaced instruments that still play out; the
     * ended ones leave at the end of a block. Used for testing, on the audio
     * thread or while it does not run.
     */
    int getNumRetiringInstruments() const noexcept;

    /**
     * @brief Check if the SFZ should be reloaded.
     *
     * Depending on the platform this can create file descriptors.
     *
     * @return true if any included files (including the root file) have
     *              been modified since the sfz file was loaded.
     * @return false
     */
    bool shouldReloadFile();

    /**
     * @brief Check if the tuning (scala) file should be reloaded.
     *
     * Depending on the platform this can create file descriptors.
     *
     * @return true if a scala file has been loaded and has changed
     * @return false
     */
    bool shouldReloadScala();

    /**
     * @brief Check if the keyboard mapping (KBM) file should be reloaded.
     *
     * Depending on the platform this can create file descriptors.
     *
     * @return true if a KBM file has been loaded and has changed
     * @return false
     */
    bool shouldReloadKbm();

    struct CallbackBreakdown
    {
        double dispatch { 0 };
        double renderMethod { 0 };
        double data { 0 };
        double amplitude { 0 };
        double filters { 0 };
        double panning { 0 };
        double effects { 0 };
    };
    /**
     * @brief View the callback breakdown for the last frame.
     * Call from the real-time thread after a renderBlock call.
     *
     * @return const CallbackBreakdown&
     */
    const CallbackBreakdown& getCallbackBreakdown() const noexcept;

    /**
     * @brief Shuts down the current processing, clear buffers and reset the voices.
     *
     */
    void allSoundOff() noexcept;

    /**
     * @brief Add external definitions prior to loading.
     *
     */
    void addExternalDefinition(const std::string& id, const std::string& value);

    /**
     * @brief Clears external definitions for the next file loading.
     *
     */
    void clearExternalDefinitions();

    /**
     * @brief Get the parser.
     *
     * @return    A reference to the parser.
     */
    Parser& getParser() noexcept;
    /**
     * @brief Get the parser.
     *
     * @return    A reference to the parser.
     */
    const Parser& getParser() const noexcept;

    /**
     * @brief Get the key labels, if any
     *
     * @return const std::vector<NoteNamePair>&
     */
    const std::vector<NoteNamePair>& getKeyLabels() const noexcept;
    /**
     * @brief Get the CC labels, if any
     *
     * @return const std::vector<NoteNamePair>&
     */
    const std::vector<CCNamePair>& getCCLabels() const noexcept;

    /**
     * @brief Get the used CCs
     *
     * @return const std::bitset<config::numCCs>&
     */
    const BitArray<config::numCCs>& getUsedCCs() const noexcept;

    /**
     * @brief Dispatch the incoming message to the synth engine
     * @since 1.0.0
     *
     * @param client       The client sending the message.
     * @param delay        The delay of the message in the block, in samples.
     * @param path         The OSC address pattern.
     * @param sig          The OSC type tag string.
     * @param args         The OSC arguments, whose number and format is determined the type tag string.
     */
    void dispatchMessage(Client& client, int delay, const char* path, const char* sig, const sfizz_arg_t* args);

    /// @brief Subscribe a client to a log, trace or event path (e.g. "/trace/voice/started",
    /// "/trace/voice/*" for direct children, or "/trace//*" for the whole subtree).
    ///
    /// The client's receive callback is invoked from the thread that emits the
    /// message (the real-time thread for traces and keyswitch events) and must
    /// be real-time safe. Subscribing enables the corresponding messages.
    /// @since 1.3.0
    ///
    /// @param path         The log/trace/event path.
    /// @param client       The client receiving the messages.
    void subscribe(absl::string_view path, Client& client);

    /**
     * @brief Unsubscribe from a log, trace or event path.
     * @since 1.3.0
     *
     * @param path         The log/trace/event path.
     */
    void unsubscribe(absl::string_view path);

    /**
     * @brief Enable or disable buffering of text log messages for pumpLog().
     * @since 1.3.0
     *
     * @param enabled      Whether to buffer text log messages.
     */
    void setLogBufferingEnabled(bool enabled);

    /**
     * @brief Pump the buffered text log records to a sink. Control thread only.
     * @since 1.3.0
     *
     * @param sink         The function receiving the log records.
     * @param data         The opaque data pointer passed to the sink.
     * @return             The number of records pumped.
     */
    int pumpLog(sfizz_log_sink_t* sink, void* data);

    /**
     * @brief Number of log records dropped because the buffer was full.
     * @since 1.3.0
     */
    uint64_t droppedLogCount() const noexcept;

private:
    // Answers the messages, with what they read and change in the synth
    friend class MessagingHelper;

    /**
     * @brief Reset all CCs; to be used on CC 121
     *
     * @param delay the delay for the controller reset
     *
     */
    void resetAllControllers(int delay) noexcept;

    // Switching instruments while the audio thread runs. A load builds the
    // instrument aside on the control thread (`loader_`) and publishes it
    // through `instrumentHandoff_`; the audio thread adopts it at its next
    // call, and gives back the instruments it no longer uses.

    /**
     * @brief The settings of the synth that a load starts with, on the control
     * thread.
     */
    InstrumentLoader::Settings getLoadSettings();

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

    // Changing the number of voices or the preload size while the audio thread
    // plays the instrument. The control thread makes the voices and loads the
    // samples, and the audio thread puts them in place at its next call. The
    // notes that play keep their voices and their sample data.
    struct InstrumentUpdate {
        // Instrument::number of the instrument to update
        uint64_t instrumentNumber { 0 };
        // The new polyphony, and the voices to add for it: none if the
        // instrument already has enough
        absl::optional<int> numVoices;
        std::vector<Voice> voices;
        std::vector<std::pair<Region*, FileDataPtr>> samples;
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
    void forEachInstrument(F&& f) const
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
    void forEachRetiringInstrument(F&& f) const
    {
        for (Instrument* retiring : retiring_) {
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
    void forEachActiveVoice(F&& f) const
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
     * @brief Load an SFZ document: replace the instrument with a new one,
     * let the previous one play out if it still sounds, parse with `parse`
     * and finalize.
     *
     * @param path the path of the document, real or virtual
     * @param source where the document, the files it includes and its samples
     *               are read from
     * @param parse calls the parser on the document
     * @return false if the load failed
     */
    bool loadSfz(const fs::path& path, std::shared_ptr<const FileSource> source, absl::FunctionRef<void(Parser&)> parse);

    /**
     * @brief Write the loaded instrument as SFZ text.
     *
     * Implemented in SynthExport.cpp.
     *
     * @param directory the directory the text will be saved in; sample and
     *                  image paths are written relative to it
     * @param mode how the headers of the text are laid out
     */
    std::string exportSfz(const fs::path& directory, SfzExportMode mode) const;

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
     * @brief Resets the callback duration breakdown to 0
     */
    void resetCallbackBreakdown();

    // Singletons passed as references to the voices (declared before the
    // instruments and the loader, so that the logger outlives them)
    Resources resources_;

    // Builds the instruments from the files. Declared before the instruments:
    // its effect factory outlives their effect buses.
    InstrumentLoader loader_ { resources_ };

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

    // Changes of the voices and the preload size
    Handoff<InstrumentUpdate> updateHandoff_;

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

    // The host can change the sample rate and the block size on one thread
    // while another one loads a file: this keeps an instrument or an update
    // from being published with the previous values. Held briefly, and never by
    // the audio thread.
    std::mutex audioSettingsMutex_;
    int samplesPerBlock_ { config::defaultSamplesPerBlock };
    float sampleRate_ { config::defaultSampleRate };
    float volume_ { Default::globalVolume };
    // Atomic for the getters, which any thread can call
    std::atomic<int> numVoices_ { config::numVoices };

    CallbackBreakdown callbackBreakdown_;
    double dispatchDuration_ { 0 };

    absl::optional<std::string> lastPath_;
    std::shared_ptr<const FileSource> lastSource_;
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

    LEAK_DETECTOR(Synth);
};

}
