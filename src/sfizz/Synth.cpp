// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Synth.h"
#include "Config.h"
#include "utility/Debug.h"
#include "utility/Macros.h"
#include "utility/U8Strings.h"
#include "modulations/ModMatrix.h"
#include "PolyphonyGroup.h"
#include "Region.h"
#include "RegionSet.h"
#include "Resources.h"
#include "BufferPool.h"
#include "FilePool.h"
#include "Logger.h"
#include "Tuning.h"
#include "BeatClock.h"
#include "Metronome.h"
#include "SynthConfig.h"
#include "ScopedFTZ.h"
#include "utility/Timing.h"
#include "Voice.h"
#include "Interpolators.h"
#include <absl/memory/memory.h>
#include <absl/types/optional.h>
#include <absl/types/span.h>
#include <algorithm>
#include <iterator>
#include <utility>

namespace sfz {

Synth::Synth()
{
    initializeSIMDDispatchers();
    initializeInterpolators();

    instrument_ = new Instrument(resources_, sampleRate_, samplesPerBlock_, numVoices_);
    controlInstrument_ = instrument_;
    controlVoiceSlots_ = VoiceManager::getNumSlots(numVoices_);
    resetAllControllers(0);
    // Start from settled controllers rather than ramps toward the defaults
    resources_.getMidiState().flushEvents();
    publishLoadSettings();
}

Synth::~Synth()
{
    resources_.getLogger().unsubscribeAll();
    dropRetiringInstruments();
    delete instrument_;
}

InstrumentLoader::Settings Synth::getLoadSettings()
{
    InstrumentLoader::Settings settings;
    settings.numVoices = numVoices_;
    settings.preloadSize = preloadSize_;
    settings.legacyLevels = legacyLevels_.load(std::memory_order_relaxed);

    std::lock_guard<std::mutex> lock { audioSettingsMutex_ };
    settings.sampleRate = sampleRate_;
    settings.samplesPerBlock = samplesPerBlock_;
    return settings;
}

void Synth::publish(std::unique_ptr<Instrument> instrument)
{
    // The host can have changed these since getLoadSettings(). It can't do it
    // anymore before the instrument is published, and then it applies them to
    // the instrument itself.
    std::lock_guard<std::mutex> lock { audioSettingsMutex_ };
    if (instrument->settingsPerVoice.sampleRate != sampleRate_) {
        instrument->setSampleRate(sampleRate_);
        instrument->updateOversampling();
    }

    if (instrument->settingsPerVoice.samplesPerBlock != samplesPerBlock_)
        instrument->setSamplesPerBlock(samplesPerBlock_);

    instrument->number = ++publishedCount_;
    controlInstrument_ = instrument.get();
    controlVoiceSlots_ = VoiceManager::getNumSlots(numVoices_);
    instrumentHandoff_.publish(std::move(instrument));
}

void Synth::freeReplacedInstruments()
{
    instrumentHandoff_.deleteReturned();
    updateHandoff_.deleteReturned();
}

std::unique_ptr<Synth::InstrumentUpdate> Synth::startUpdate()
{
    // Take back an update that the audio thread did not apply yet, and add to
    // it. An update for a replaced instrument goes.
    std::unique_ptr<InstrumentUpdate> update = updateHandoff_.withdraw();
    const uint64_t number = controlInstrument().number;
    if (!update || update->instrumentNumber != number) {
        update = absl::make_unique<InstrumentUpdate>();
        update->instrumentNumber = number;
    }

    return update;
}

void Synth::applyUpdate(InstrumentUpdate& update) noexcept
{
    // A load can replace the instrument before its update gets here; the new
    // one was built with the new settings
    if (update.instrumentNumber != instrument_->number)
        return;

    if (update.numVoices)
        instrument_->voiceManager.changeNumVoices(*update.numVoices, absl::MakeSpan(update.voices));

    // This drops the references of the regions on their previous data,
    // while the file pool still has one
    for (auto& sample : update.samples)
        sample.first->sampleData = std::move(sample.second);
}

void Synth::adoptPendingInstrument() noexcept
{
    applyHostSettings();
    resources_.getTuning().adoptPending();

    // Take the update first: its instrument was published before it, so it is
    // either the current one or in the pending slot by now
    InstrumentUpdate* update = updateHandoff_.take();

    if (Instrument* next = instrumentHandoff_.take()) {
        const bool sameFile = next->fileNumber == instrument_->fileNumber;
        // Before the replaced instrument goes back to the control thread
        next->startFromKeys(sameFile ? instrument_ : nullptr);
        playOut(instrument_);
        instrument_ = next;
        activateInstrument(sameFile);
    }

    if (update != nullptr) {
        applyUpdate(*update);
        updateHandoff_.giveBack(update);
    }
}

void Synth::resetInstruments() noexcept
{
    // Another thread can be loading a file, so this only does what the audio
    // thread could: the next load frees the instruments. Free the slots first,
    // so that the current instrument does not look for room.
    stopRetiringInstruments();
    adoptPendingInstrument();
    stopRetiringInstruments();
}

void Synth::publishLoadSettings() noexcept
{
    const SynthConfig& synthConfig = resources_.getSynthConfig();
    legacyLevels_.store(synthConfig.legacyLevels, std::memory_order_relaxed);
}

void Synth::applyHostSettings() noexcept
{
    // Only the settings that changed, so that a file's hint stays
    if (hostSettingsChanged_.load(std::memory_order_relaxed) == 0)
        return;

    const unsigned changed = hostSettingsChanged_.exchange(0, std::memory_order_acquire);
    SynthConfig& synthConfig = resources_.getSynthConfig();
    if (changed & kLegacyLevelsChanged)
        synthConfig.legacyLevels = legacyLevels_.load(std::memory_order_relaxed);

    if (changed & kSustainCancelsReleaseChanged)
        synthConfig.sustainCancelsRelease = hostSustainCancelsRelease_.load(std::memory_order_relaxed);
}

void Synth::playOut(Instrument* previous) noexcept
{
    const auto numSlots = min(static_cast<size_t>(resources_.getSynthConfig().retiringInstruments),
        retiring_.size());
    if (numSlots == 0 || !previous->stillSounds()) {
        previous->forEachActiveVoice([](Voice& voice) { voice.reset(); });
        instrumentHandoff_.giveBack(previous);
        return;
    }

    // Make room by stopping the instruments that have played out the
    // longest, across every slot in case the host lowered the count
    size_t numTaken = 0;
    for (const Instrument* retiring : retiring_)
        numTaken += retiring != nullptr;

    for (; numTaken >= numSlots; --numTaken) {
        Instrument** oldest = nullptr;
        for (Instrument*& retiring : retiring_) {
            if (retiring && (!oldest || retiring->retirement.order < (*oldest)->retirement.order))
                oldest = &retiring;
        }

        resources_.getLogger().log(LogMessage::Warning,
            "Too many replaced instruments play out; stopping the notes of the oldest");
        (*oldest)->forEachActiveVoice([](Voice& voice) { voice.reset(); });
        instrumentHandoff_.giveBack(*oldest);
        *oldest = nullptr;
    }

    const auto slot = std::find(retiring_.begin(), retiring_.end(), nullptr);
    previous->startRetirement(++retirementCount_);
    *slot = previous;
}

void Synth::activateInstrument(bool sameFile) noexcept
{
    Instrument& instrument = *instrument_;
    MidiState& midiState = resources_.getMidiState();
    SynthConfig& synthConfig = resources_.getSynthConfig();

    // The switch can happen between two events of a block: the events, the
    // ramps and the cycle state of the CCs not set below carry on as they are.

    // Another file starts from its own defaults, as the same CC can have
    // nothing to do with what it was in the previous one: a CC7 which was at 0
    // for some effect would mute a file where it is the volume.
    if (!sameFile)
        ccChangedByHost_.clear();

    // The CCs follow the defaults of the file, except those that the host sent
    // since it was loaded: reloading it does not move the controls under the
    // player's hands. The extended CCs come from the notes, the pitch wheel
    // and the aftertouch, and only change if the file sets them. The replaced
    // instruments that play out keep their values.
    for (int cc = 0; cc < config::numCCs; ++cc) {
        const bool followsFile = !isExtendedCC(cc) || instrument.ccDefinedInFile.test(cc);
        if (followsFile && !ccChangedByHost_.test(cc))
            setCCFromFile(cc, instrument.defaultCCValues[cc]);
    }

    // The layers, the smoothed controllers and the effects start from the
    // current MIDI state
    instrument.modMatrix->resetSmoothers();
    const float beatsPerMinute = static_cast<float>(resources_.getBeatClock().getBeatsPerMinute());
    for (const Instrument::LayerPtr& layer : instrument.layers)
        layer->syncWithMidiState(beatsPerMinute);

    instrument.syncEffectCCs(midiState, ccChangedByHost_);

    // A file without the hint goes back to the host's setting
    synthConfig.sustainCancelsRelease = instrument.sustainCancelsRelease.value_or(
        hostSustainCancelsRelease_.load(std::memory_order_relaxed));
}

void Synth::handBackEndedInstruments() noexcept
{
    for (Instrument*& retiring : retiring_) {
        if (retiring != nullptr && !retiring->retirement.playingOut) {
            instrumentHandoff_.giveBack(retiring);
            retiring = nullptr;
        }
    }
}

void Synth::dropRetiringInstruments()
{
    for (Instrument*& retiring : retiring_) {
        delete retiring;
        retiring = nullptr;
    }
}

void Synth::setCCFromFile(int cc, float value) noexcept
{
    MidiState& midiState = resources_.getMidiState();
    // A CC can be on its way to this value, with a ramp or an event later in
    // the block
    const EventVector& events = midiState.getCCEvents(cc);
    if (events.size() == 1 && events.front().value == value)
        return;

    forEachRetiringInstrument([&](Instrument& retiring) { retiring.holdCC(cc, midiState); });
    midiState.resetCC(cc, value);
}

void Synth::stopRetiringInstruments() noexcept
{
    for (Instrument*& retiring : retiring_) {
        if (retiring == nullptr)
            continue;

        retiring->forEachActiveVoice([](Voice& voice) { voice.reset(); });
        instrumentHandoff_.giveBack(retiring);
        retiring = nullptr;
    }
}

bool Synth::loadSfz(const fs::path& path, std::shared_ptr<const FileSource> source, absl::FunctionRef<void(Parser&)> parse)
{
    // Runs on the control thread while the audio thread may render: build
    // the instrument aside, then hand it over for the audio thread to switch
    // to at its next call
    // When the slots for the replaced instruments are full, the switch
    // stops the oldest one
    freeReplacedInstruments();

    if (lastPath_ == path && lastSource_ && lastSource_->identity() == source->identity()) {
        resources_.getLogger().log(LogMessage::Info, "Reloading the current file");
    } else {
        // The first file replaces none, and keeps the CCs already sent
        if (lastPath_)
            ++lastFileNumber_;

        lastPath_ = path;
    }
    lastSource_ = source;

    // The current instrument keeps its samples loaded while it plays, so
    // the new one shares the files they have in common
    sfzWatch_.clear();
    const InstrumentLoader::Settings settings = getLoadSettings();
    std::unique_ptr<Instrument> instrument = loader_.load(settings, source, parse);
    const bool success = instrument != nullptr;
    if (success) {
        // The other sources tell nothing when their files change
        if (source->hasNativePaths())
            sfzWatch_.watchAll(loader_.getParser().getIncludedFiles());
    } else {
        // A failed load leaves an empty instrument, as before
        instrument = absl::make_unique<Instrument>(
            resources_, settings.sampleRate, settings.samplesPerBlock, settings.numVoices);
    }

    instrument->fileNumber = lastFileNumber_;
    publish(std::move(instrument));

    // The subscribers that query the synth see the new instrument
    Logger& logger = resources_.getLogger();
    if (success && logger.hasSubscribers(LogMessage::Loaded)) {
        const std::string pathString = u8EncodedString(path);
        logger.send(LogMessage::Loaded, pathString.c_str(),
            static_cast<int32_t>(controlInstrument().layers.size()));
    }

    return success;
}

bool Synth::loadSfzFile(const fs::path& file, std::shared_ptr<const FileSource> source)
{
    const bool nativePaths = source->hasNativePaths();
    return loadSfz(file, std::move(source), [&file, nativePaths](Parser& parser) {
        if (!nativePaths) {
            parser.parseFile(file);
            return;
        }

        std::error_code ec;
        fs::path realFile = fs::canonical(file, ec);
        if (ec) {
#if defined(_WIN32)
            // On Windows, paths beyond MAX_PATH can only be resolved with the extended-length prefix
            std::error_code prefixedEc;
            realFile = fs::canonical(extendedLengthPath(file), prefixedEc);
            if (prefixedEc)
                realFile = file;
#else
            realFile = file;
#endif
        }
        parser.parseFile(realFile);
    });
}

bool Synth::loadSfzString(const fs::path& path, absl::string_view text, std::shared_ptr<const FileSource> source)
{
    return loadSfz(path, std::move(source), [&path, text](Parser& parser) {
        parser.parseString(path, text);
    });
}

bool Synth::loadScalaFile(const fs::path& path)
{
    return resources_.getTuning().loadScalaFile(path);
}

bool Synth::loadScalaString(const std::string& text)
{
    return resources_.getTuning().loadScalaString(text);
}

bool Synth::loadKbmFile(const fs::path& path)
{
    return resources_.getTuning().loadKbmFile(path);
}

bool Synth::loadKbmString(const std::string& text)
{
    return resources_.getTuning().loadKbmString(text);
}

void Synth::setScalaRootKey(int rootKey)
{
    resources_.getTuning().setScalaRootKey(rootKey);
}

int Synth::getScalaRootKey() const
{
    return resources_.getTuning().getScalaRootKey();
}

void Synth::setTuningFrequency(float frequency)
{
    resources_.getTuning().setTuningFrequency(frequency);
}

float Synth::getTuningFrequency() const
{
    return resources_.getTuning().getTuningFrequency();
}

void Synth::loadStretchTuningByRatio(float ratio)
{
    SFIZZ_CHECK(ratio >= 0.0f && ratio <= 1.0f);
    ratio = clamp(ratio, 0.0f, 1.0f);

    absl::optional<StretchTuning>& stretch = resources_.getStretch();
    if (ratio > 0.0f)
        stretch = StretchTuning::createRailsbackFromRatio(ratio);
    else
        stretch.reset();
}

int Synth::getNumActiveVoices() const noexcept
{
    int activeVoices = 0;
    forEachInstrument([&](const Instrument& instrument) {
        activeVoices += instrument.getNumActiveVoices();
    });
    return activeVoices;
}

std::vector<const Voice*> Synth::getActiveVoices() const noexcept
{
    std::vector<const Voice*> voices;
    forEachInstrument([&](Instrument& instrument) {
        const auto instrumentVoices = instrument.voiceManager.getActiveVoices();
        voices.insert(voices.end(), instrumentVoices.begin(), instrumentVoices.end());
    });
    return voices;
}

void Synth::setSamplesPerBlock(int samplesPerBlock) noexcept
{
    ASSERT(samplesPerBlock <= config::maxBlockSize);

    std::lock_guard<std::mutex> lock { audioSettingsMutex_ };
    samplesPerBlock_ = samplesPerBlock;
    resetInstruments();

    resources_.setSamplesPerBlock(samplesPerBlock);
    instrument_->setSamplesPerBlock(samplesPerBlock);
}

int Synth::getSamplesPerBlock() const noexcept
{
    return samplesPerBlock_;
}

void Synth::setSampleRate(float sampleRate) noexcept
{
    std::lock_guard<std::mutex> lock { audioSettingsMutex_ };
    sampleRate_ = sampleRate;
    resetInstruments();

    resources_.setSampleRate(sampleRate);
    instrument_->setSampleRate(sampleRate);
    instrument_->updateOversampling();
}

void Synth::renderBlock(AudioSpan<float> buffer) noexcept
{
    ScopedFTZ ftz;
    adoptPendingInstrument();
    resetCallbackBreakdown();
    callbackBreakdown_.dispatch = dispatchDuration_;
    dispatchDuration_ = 0.0;

    { // Silence buffer
        ScopedTiming logger { callbackBreakdown_.renderMethod };
        buffer.fill(0.0f);
    }

    const size_t numFrames = buffer.getNumFrames();
    if (numFrames < 1) {
        CHECKFALSE;
        return;
    }

    const SynthConfig& synthConfig = resources_.getSynthConfig();
    FilePool& filePool = resources_.getFilePool();
    BufferPool& bufferPool = resources_.getBufferPool();

    if (synthConfig.freeWheeling) {
        // The files stay loaded until the synth runs live again, then the
        // background garbage thread frees the idle ones.
        filePool.waitForBackgroundLoading();
    }

    auto tempSpan = bufferPool.getStereoBuffer(numFrames);
    auto tempMixSpan = bufferPool.getStereoBuffer(numFrames);
    if (!tempSpan || !tempMixSpan) {
        resources_.getLogger().log(LogMessage::Warning, "Could not get a temporary buffer; exiting callback");
        return;
    }

    BeatClock& bc = resources_.getBeatClock();
    bc.beginCycle(numFrames);

    MidiState& midiState = resources_.getMidiState();

    const bool resetSmoothers = playheadMoved_ && bc.isPlaying();
    if (resetSmoothers) {
        midiState.flushEvents();
        forEachRetiringInstrument([](Instrument& retiring) { retiring.finishHeldCCRamps(); });
        playheadMoved_ = false;
    }

    forEachInstrumentWithCCs([&](Instrument& instrument) {
        if (resetSmoothers)
            instrument.modMatrix->resetSmoothers();

        const bool silent = renderInstrument(instrument, buffer, *tempSpan, *tempMixSpan);
        if (instrument.retirement.playingOut)
            instrument.updateRetirement(silent, static_cast<int>(numFrames), synthConfig);
    });

    // Apply the master volume
    buffer.applyGain(db2mag(volume_));

    // Process the metronome (debugging tool for host time info)
    constexpr bool metronomeEnabled = false;
    if (metronomeEnabled) {
        Metronome& metro = resources_.getMetronome();
        metro.processAdding(
            bc.getRunningBeatNumber().data(), bc.getRunningBeatsPerBar().data(),
            buffer.getChannel(0), buffer.getChannel(1), numFrames);
    }

    // Advance the clock to the end of cycle
    bc.endCycle();

    // Update sets of changed CCs
    changedCCsLastCycle_ = changedCCsThisCycle_;
    changedCCsThisCycle_.clear();

    { // Clear events and advance midi time
        ScopedTiming logger { callbackBreakdown_.dispatch, ScopedTiming::Operation::addToDuration };
        midiState.advanceTime(buffer.getNumFrames());
        forEachRetiringInstrument([numFrames](Instrument& retiring) {
            retiring.flushHeldCCs(static_cast<int>(numFrames));
        });
    }

    handBackEndedInstruments();

    ASSERT(!hasNanInf(buffer.getConstSpan(0)));
    ASSERT(!hasNanInf(buffer.getConstSpan(1)));
    SFIZZ_CHECK(isReasonableAudio(buffer.getConstSpan(0)));
    SFIZZ_CHECK(isReasonableAudio(buffer.getConstSpan(1)));
}

bool Synth::renderInstrument(Instrument& instrument, AudioSpan<float> buffer,
    AudioSpan<float> tempSpan, AudioSpan<float> tempMixSpan) noexcept
{
    const size_t numFrames = buffer.getNumFrames();
    ModMatrix& mm = *instrument.modMatrix;
    mm.beginCycle(numFrames);

    { // Clear effect busses
        ScopedTiming logger { callbackBreakdown_.effects, ScopedTiming::Operation::addToDuration };
        instrument.clearEffectBusInputs(numFrames);
    }

    { // Main render block
        ScopedTiming logger { callbackBreakdown_.renderMethod, ScopedTiming::Operation::addToDuration };

        if (instrument.hasEffects && instrument.hasActiveVoices())
            instrument.effectsFed = true;

        instrument.forEachActiveVoice([&](Voice& voice) {
            ASSERT(voice.getInstrument() == &instrument);
            const Region* region = voice.getRegion();
            ASSERT(region != nullptr);

            mm.beginVoice(voice.getId(), region->getId(), voice.getTriggerEvent().value);

            const auto effectBuses = instrument.getEffectBusesForOutput(region->output);

            voice.renderBlock(tempSpan);
            for (size_t i = 0, n = effectBuses.size(); i < n; ++i) {
                if (auto& bus = effectBuses[i]) {
                    float addGain = region->getGainToEffectBus(i);
                    bus->addToInputs(tempSpan, addGain, numFrames);
                }
            }
            callbackBreakdown_.data += voice.getLastDataDuration();
            callbackBreakdown_.amplitude += voice.getLastAmplitudeDuration();
            callbackBreakdown_.filters += voice.getLastFilterDuration();
            callbackBreakdown_.panning += voice.getLastPanningDuration();

            mm.endVoice();

            if (voice.toBeCleanedUp())
                voice.reset();
        });
    }

    // Only a replaced instrument whose voices have ended listens to its
    // effect tails; the others mix straight into the output
    const bool checkSilence = instrument.retirement.playingOut
        && !instrument.hasActiveVoices();
    const float silenceLevel = checkSilence ?
        db2mag(resources_.getSynthConfig().retiringSilenceLevel) : 0.0f;
    bool silent = true;
    { // Apply effect buses
        // -- note(jpc) there is always a "main" bus which is initially empty.
        //    without any <effect>, the signal is just going to flow through it.
        ScopedTiming logger { callbackBreakdown_.effects, ScopedTiming::Operation::addToDuration };

        const int numChannels = static_cast<int>(buffer.getNumChannels());
        for (int i = 0; i < instrument.numOutputs; ++i) {
            const auto outputStart = numChannels == 0 ? 0 : (2 * i) % numChannels;
            auto outputSpan = buffer.getStereoSpan(outputStart);
            AudioSpan<float> mainSpan = checkSilence ? tempSpan : AudioSpan<float>(outputSpan);
            if (checkSilence)
                tempSpan.fill(0.0f);

            tempMixSpan.fill(0.0f);
            const auto effectBuses = instrument.getEffectBusesForOutput(static_cast<uint16_t>(i));
            for (auto& bus : effectBuses) {
                if (bus) {
                    bus->process(numFrames);
                    bus->mixOutputsTo(mainSpan, tempMixSpan, numFrames);
                }
            }

            // Add the Mix output (fxNtomix opcodes)
            // -- note(jpc) the purpose of the Mix output is not known.
            //    perhaps it's designed as extension point for custom processing?
            //    as default behavior, it adds itself to the Main signal.
            mainSpan.add(tempMixSpan);

            if (checkSilence) {
                for (size_t c = 0; c < tempSpan.getNumChannels(); ++c) {
                    silent = silent && allWithin(tempSpan.getConstSpan(c),
                        -silenceLevel, silenceLevel);
                }
                outputSpan.add(tempSpan);
            }
        }
    }

    // Perform any remaining modulators
    mm.endCycle();

    return silent;
}

void Synth::noteOn(int delay, int noteNumber, int velocity) noexcept
{
    const float normalizedVelocity = normalizeVelocity(velocity);
    hdNoteOn(delay, noteNumber, normalizedVelocity);
}

void Synth::hdNoteOn(int delay, int noteNumber, float normalizedVelocity) noexcept
{
    ASSERT(noteNumber < 128);
    ASSERT(noteNumber >= 0);
    adoptPendingInstrument();
    ScopedTiming logger { dispatchDuration_, ScopedTiming::Operation::addToDuration };

    if (!instrument_->activations.isLastKeyswitch(noteNumber))
        resources_.getMidiState().noteOnEvent(delay, noteNumber, normalizedVelocity);

    instrument_->noteOnDispatch(delay, noteNumber, normalizedVelocity);
}

void Synth::noteOff(int delay, int noteNumber, int velocity) noexcept
{
    const float normalizedVelocity = normalizeVelocity(velocity);
    hdNoteOff(delay, noteNumber, normalizedVelocity);
}

void Synth::hdNoteOff(int delay, int noteNumber, float normalizedVelocity) noexcept
{
    ASSERT(noteNumber < 128);
    ASSERT(noteNumber >= 0);
    adoptPendingInstrument();
    ScopedTiming logger { dispatchDuration_, ScopedTiming::Operation::addToDuration };

    // FIXME: Some keyboards (e.g. Casio PX5S) can send a real note-off velocity. In this case, do we have a
    // way in sfz to specify that a release trigger should NOT use the note-on velocity?
    // auto replacedVelocity = (velocity == 0 ? getNoteVelocity(noteNumber) : velocity);
    MidiState& midiState = resources_.getMidiState();

    // A keyswitch note was not recorded as pressed. Check the key state
    // rather than the keyswitches, which may have changed with a load
    // since the key went down.
    if (midiState.isNotePressed(noteNumber))
        midiState.noteOffEvent(delay, noteNumber, normalizedVelocity);

    const auto replacedVelocity = midiState.getNoteVelocity(noteNumber);

    // The voices of the replaced instruments get their note-offs too
    forEachActiveVoice([&](Voice& voice) {
        voice.registerNoteOff(delay, noteNumber, replacedVelocity);
    });

    instrument_->noteOffDispatch(delay, noteNumber, replacedVelocity);
}

void Synth::cc(int delay, int ccNumber, int ccValue) noexcept
{
    const auto normalizedCC = normalizeCC(ccValue);
    hdcc(delay, ccNumber, normalizedCC);
}

void Synth::hdcc(int delay, int ccNumber, float normValue) noexcept
{
    adoptPendingInstrument();
    performHdcc(delay, ccNumber, normValue, true);
}

void Synth::automateHdcc(int delay, int ccNumber, float normValue) noexcept
{
    adoptPendingInstrument();
    performHdcc(delay, ccNumber, normValue, false);
}

void Synth::performHdcc(int delay, int ccNumber, float normValue, bool asMidi, int extendedArg) noexcept
{
    ASSERT(ccNumber < config::numCCs);
    ASSERT(ccNumber >= 0);

    ScopedTiming logger { dispatchDuration_, ScopedTiming::Operation::addToDuration };

    changedCCsThisCycle_.set(ccNumber);
    ccChangedByHost_.set(ccNumber);

    MidiState& midiState = resources_.getMidiState();

    if (asMidi) {
        if (ccNumber == config::resetCC) {
            resetAllControllers(delay);
            ccChangedByHost_.clear();
            return;
        }

        if (ccNumber == config::allNotesOffCC || ccNumber == config::allSoundOffCC) {
            for (auto& voice : instrument_->voiceManager)
                voice.reset();

            stopRetiringInstruments();
            midiState.allNotesOff(delay);
            return;
        }
    }

    // The voices and effects of the replaced instruments follow the CCs,
    // the pedals included, but only the current instrument starts voices
    forEachInstrumentWithCCs([&](Instrument& instrument) {
        instrument.forEachActiveVoice([&](Voice& voice) {
            voice.registerCC(delay, ccNumber, normValue);
        });
        instrument.notifyEffectBusesCC(ccNumber, normValue);
    });

    instrument_->ccDispatch(delay, ccNumber, normValue, extendedArg);

    midiState.ccEvent(delay, ccNumber, normValue);
    forEachRetiringInstrument([&](Instrument& retiring) {
        retiring.releaseHeldCC(midiState, delay, ccNumber, normValue);
    });
}

float Synth::getHdcc(int ccNumber)
{
    ASSERT(ccNumber >= 0);
    ASSERT(ccNumber < config::numCCs);
    return resources_.getMidiState().getCCValue(ccNumber);
}

float Synth::getDefaultHdcc(int ccNumber)
{
    ASSERT(ccNumber >= 0);
    ASSERT(ccNumber < config::numCCs);
    return controlInstrument().defaultCCValues[ccNumber];
}

void Synth::pitchWheel(int delay, int pitch) noexcept
{
    const float normalizedPitch = normalizeBend(float(pitch));
    hdPitchWheel(delay, normalizedPitch);
}

void Synth::hdPitchWheel(int delay, float normalizedPitch) noexcept
{
    adoptPendingInstrument();

    ScopedTiming logger { dispatchDuration_, ScopedTiming::Operation::addToDuration };
    resources_.getMidiState().pitchBendEvent(delay, normalizedPitch);

    for (const Instrument::LayerPtr& layer : instrument_->layers) {
        layer->registerPitchWheel(normalizedPitch);
    }

    forEachActiveVoice([&](Voice& voice) {
        voice.registerPitchWheel(delay, normalizedPitch);
    });

    performHdcc(delay, ExtendedCCs::pitchBend, normalizedPitch, false);
}

void Synth::programChange(int delay, int program) noexcept
{
    adoptPendingInstrument();
    resources_.getMidiState().programChangeEvent(delay, program);
    for (const Instrument::LayerPtr& layer : instrument_->layers)
        layer->registerProgramChange(program);
}


void Synth::channelAftertouch(int delay, int aftertouch) noexcept
{
    const float normalizedAftertouch = normalize7Bits(aftertouch);
    hdChannelAftertouch(delay, normalizedAftertouch);
}

void Synth::hdChannelAftertouch(int delay, float normAftertouch) noexcept
{
    adoptPendingInstrument();
    ScopedTiming logger { dispatchDuration_, ScopedTiming::Operation::addToDuration };

    resources_.getMidiState().channelAftertouchEvent(delay, normAftertouch);

    for (const Instrument::LayerPtr& layerPtr : instrument_->layers) {
        layerPtr->registerAftertouch(normAftertouch);
    }

    forEachActiveVoice([&](Voice& voice) {
        voice.registerAftertouch(delay, normAftertouch);
    });

    performHdcc(delay, ExtendedCCs::channelAftertouch, normAftertouch, false);
}

void Synth::polyAftertouch(int delay, int noteNumber, int aftertouch) noexcept
{
    const float normalizedAftertouch = normalize7Bits(aftertouch);
    hdPolyAftertouch(delay, noteNumber, normalizedAftertouch);
}

void Synth::hdPolyAftertouch(int delay, int noteNumber, float normAftertouch) noexcept
{
    adoptPendingInstrument();
    ScopedTiming logger { dispatchDuration_, ScopedTiming::Operation::addToDuration };

    resources_.getMidiState().polyAftertouchEvent(delay, noteNumber, normAftertouch);

    forEachActiveVoice([&](Voice& voice) {
        voice.registerPolyAftertouch(delay, noteNumber, normAftertouch);
    });

    performHdcc(delay, ExtendedCCs::polyphonicAftertouch, normAftertouch, false, noteNumber);
}

void Synth::tempo(int delay, float secondsPerBeat) noexcept
{
    adoptPendingInstrument();
    ScopedTiming logger { dispatchDuration_, ScopedTiming::Operation::addToDuration };

    BeatClock& beatClock = resources_.getBeatClock();
    const double previousTempo = beatClock.getBeatsPerMinute();
    beatClock.setTempo(delay, secondsPerBeat);

    // The hosts can send the same tempo with every block
    const double tempo = beatClock.getBeatsPerMinute();
    if (tempo == previousTempo)
        return;

    for (const Instrument::LayerPtr& layer : instrument_->layers)
        layer->registerTempo(static_cast<float>(tempo));
}

void Synth::bpmTempo(int delay, float beatsPerMinute) noexcept
{
    // TODO make this the main tempo function and remove the deprecated other one
    return tempo(delay, 60 / beatsPerMinute);
}

void Synth::timeSignature(int delay, int beatsPerBar, int beatUnit)
{
    adoptPendingInstrument();
    ScopedTiming logger { dispatchDuration_, ScopedTiming::Operation::addToDuration };

    resources_.getBeatClock().setTimeSignature(delay, TimeSignature(beatsPerBar, beatUnit));
}

void Synth::timePosition(int delay, int bar, double barBeat)
{
    adoptPendingInstrument();
    ScopedTiming logger { dispatchDuration_, ScopedTiming::Operation::addToDuration };

    BeatClock& beatClock = resources_.getBeatClock();

    const auto newPosition = BBT(bar, barBeat);
    const auto newBeatPosition = newPosition.toBeats(beatClock.getTimeSignature());
    const auto currentBeatPosition = beatClock.getLastBeatPosition();
    const auto positionDifference = std::abs(newBeatPosition - currentBeatPosition);
    const auto threshold = config::playheadMovedFrames * beatClock.getBeatsPerFrame();

    if (positionDifference > threshold)
        playheadMoved_ = true;

    beatClock.setTimePosition(delay, newPosition);
}

void Synth::playbackState(int delay, int playbackState)
{
    adoptPendingInstrument();
    ScopedTiming logger { dispatchDuration_, ScopedTiming::Operation::addToDuration };

    resources_.getBeatClock().setPlaying(delay, playbackState == 1);
}

int Synth::getNumRegions() const noexcept
{
    return static_cast<int>(controlInstrument().layers.size());
}

int Synth::getNumGroups() const noexcept
{
    return controlInstrument().numGroups;
}

int Synth::getNumMasters() const noexcept
{
    return controlInstrument().numMasters;
}

int Synth::getNumCurves() const noexcept
{
    return static_cast<int>(controlInstrument().curves.getNumCurves());
}

const Layer* Synth::getLayerView(int idx) const noexcept
{
    const Instrument& instrument = controlInstrument();
    return (size_t)idx < instrument.layers.size() ? instrument.layers[idx].get() : nullptr;
}

const Region* Synth::getRegionView(int idx) const noexcept
{
    const Layer* layer = getLayerView(idx);
    return layer ? &layer->getRegion() : nullptr;
}

const EffectBus* Synth::getEffectBusView(int idx, int output) const noexcept
{
    const Instrument& instrument = controlInstrument();
    return (size_t)idx < instrument.effectBuses[output].size() ? instrument.effectBuses[output][idx].get() : nullptr;
}

const RegionSet* Synth::getRegionSetView(int idx) const noexcept
{
    const Instrument& instrument = controlInstrument();
    return (size_t)idx < instrument.sets.size() ? instrument.sets[idx].get() : nullptr;
}

const PolyphonyGroup* Synth::getPolyphonyGroupView(int idx) const noexcept
{
    return controlInstrument().voiceManager.getPolyphonyGroupView(idx);
}

Layer* Synth::getLayerById(NumericId<Region> id) noexcept
{
    return controlInstrument().getLayerById(id);
}

const Region* Synth::getRegionById(NumericId<Region> id) const noexcept
{
    Layer* layer = const_cast<Synth*>(this)->getLayerById(id);
    return layer ? &layer->getRegion() : nullptr;
}

const Voice* Synth::getVoiceView(int idx) const noexcept
{
    const int numVoices = std::min(instrument_->voiceManager.getNumRequiredVoices(), getNumVoiceSlots());
    return idx < numVoices ? &instrument_->voiceManager[idx] : nullptr;
}

bool Synth::getReleaseVoicesYield() const noexcept
{
    return controlInstrument().voiceManager.getReleaseVoicesYield();
}

int Synth::getNumVoiceSlots() const noexcept
{
    return static_cast<int>(instrument_->voiceManager.cend() - instrument_->voiceManager.cbegin());
}

const Voice* Synth::getVoiceSlotView(int slot) const noexcept
{
    return slot >= 0 && slot < getNumVoiceSlots() ? &instrument_->voiceManager[static_cast<size_t>(slot)] : nullptr;
}

int Synth::nextActiveVoiceSlot(int slot) const noexcept
{
    return instrument_->voiceManager.nextActiveSlot(slot);
}

unsigned Synth::getNumPolyphonyGroups() const noexcept
{
    return controlInstrument().voiceManager.getNumPolyphonyGroups();
}

const std::vector<std::string>& Synth::getUnknownOpcodes() const noexcept
{
    return controlInstrument().unknownOpcodes;
}

const std::vector<std::string>& Synth::getMissingFiles() const noexcept
{
    return loader_.getMissingFiles();
}

size_t Synth::getNumPreloadedSamples() const noexcept
{
    return controlInstrument().numPreloadedSamples;
}

int Synth::getSampleQuality(ProcessMode mode)
{
    SynthConfig& synthConfig = resources_.getSynthConfig();
    switch (mode) {
    case ProcessLive:
        return synthConfig.liveSampleQuality;
    case ProcessFreewheeling:
        return synthConfig.freeWheelingSampleQuality;
    default:
        SFIZZ_CHECK(false);
        return 0;
    }
}

void Synth::setSampleQuality(ProcessMode mode, int quality)
{
    SFIZZ_CHECK(quality >= 0 && quality <= 10);
    quality = clamp(quality, 0, 10);
    SynthConfig& synthConfig = resources_.getSynthConfig();

    switch (mode) {
    case ProcessLive:
        synthConfig.liveSampleQuality = quality;
        break;
    case ProcessFreewheeling:
        // DBG("Set freewheeling quality" << quality);
        synthConfig.freeWheelingSampleQuality = quality;
        break;
    default:
        SFIZZ_CHECK(false);
        break;
    }
}

int Synth::getOscillatorQuality(ProcessMode mode)
{
    SynthConfig& synthConfig = resources_.getSynthConfig();
    switch (mode) {
    case ProcessLive:
        return synthConfig.liveOscillatorQuality;
    case ProcessFreewheeling:
        return synthConfig.freeWheelingOscillatorQuality;
    default:
        SFIZZ_CHECK(false);
        return 0;
    }
}

void Synth::setOscillatorQuality(ProcessMode mode, int quality)
{
    SFIZZ_CHECK(quality >= 0 && quality <= 3);
    quality = clamp(quality, 0, 3);
    SynthConfig& synthConfig = resources_.getSynthConfig();

    switch (mode) {
    case ProcessLive:
        synthConfig.liveOscillatorQuality = quality;
        break;
    case ProcessFreewheeling:
        // DBG("Set freewheeling oscillator quality" << quality);
        synthConfig.freeWheelingOscillatorQuality = quality;
        break;
    default:
        SFIZZ_CHECK(false);
        break;
    }
}

void Synth::setSustainCancelsRelease(bool value)
{
    // The audio thread applies it at its next call
    hostSustainCancelsRelease_.store(value, std::memory_order_relaxed);
    hostSettingsChanged_.fetch_or(kSustainCancelsReleaseChanged, std::memory_order_release);
}

void Synth::setLegacyLevels(bool value)
{
    // The audio thread applies it at its next call, and the next load
    // reads it
    legacyLevels_.store(value, std::memory_order_relaxed);
    hostSettingsChanged_.fetch_or(kLegacyLevelsChanged, std::memory_order_release);
}

bool Synth::getLegacyLevels() const noexcept
{
    return legacyLevels_.load(std::memory_order_relaxed);
}

void Synth::setMinimumNoteDuration(float duration) noexcept
{
    resources_.getSynthConfig().minimumNoteDuration =
        Default::minimumNoteDuration.bounds.clamp(duration);
}

float Synth::getMinimumNoteDuration() const noexcept
{
    return resources_.getSynthConfig().minimumNoteDuration;
}

float Synth::getVolume() const noexcept
{
    return volume_;
}
void Synth::setVolume(float volume) noexcept
{
    volume_ = Default::volume.bounds.clamp(volume);
}

int Synth::getNumVoices() const noexcept
{
    return numVoices_;
}

void Synth::setNumVoices(int numVoices) noexcept
{
    ASSERT(numVoices > 0);

    // fast path
    if (numVoices == numVoices_)
        return;

    // Runs on the control thread while the audio thread may render: the new
    // voices are made here, and the audio thread adds them to the instrument
    // it plays. The voices that play stay as they are.
    freeReplacedInstruments();
    numVoices_ = numVoices;

    // The host must not change the sample rate or the block size after the new
    // voices get them from the instrument and before they are published, or
    // these voices would keep the previous values
    std::lock_guard<std::mutex> lock { audioSettingsMutex_ };
    std::unique_ptr<InstrumentUpdate> update = startUpdate();
    update->numVoices = numVoices;

    // After a lower polyphony, the instrument still has all its voices
    const int numSlots = VoiceManager::getNumSlots(numVoices);
    if (numSlots > controlVoiceSlots_) {
        std::vector<Voice> voices = controlInstrument().makeVoices(controlVoiceSlots_, numSlots);
        update->voices.insert(update->voices.end(),
            std::make_move_iterator(voices.begin()), std::make_move_iterator(voices.end()));
        controlVoiceSlots_ = numSlots;
    }

    updateHandoff_.publish(std::move(update));
}

void Synth::resetCallbackBreakdown()
{
    callbackBreakdown_ = CallbackBreakdown();
}

void Synth::setPreloadSize(uint32_t preloadSize) noexcept
{
    if (preloadSize == preloadSize_)
        return;

    // Runs on the control thread while the audio thread may render: the
    // samples are loaded here, and the audio thread hands them to the regions
    // of the instrument it plays. The voices that play keep the data they have.
    freeReplacedInstruments();
    const bool shrinking = preloadSize < preloadSize_;
    preloadSize_ = preloadSize;

    // Without threads, the samples are always loaded in full
    FilePool& filePool = resources_.getFilePool();
    Instrument& instrument = controlInstrument();
    if (!filePool.usesThreads() || instrument.ramBased || instrument.preloads.empty())
        return;

    FileLoader loader {
        filePool,
        instrument.rootDirectory,
        preloadSize,
        instrument.ramBased,
        {},
        &resources_.getLogger(),
        instrument.fileSource
    };

    // The current data is still in the cache, so a smaller preload has to ask
    // for the exact size to free memory
    std::vector<FileDataPtr> replaced;
    for (Instrument::Preload& preload : instrument.preloads) {
        FileDataPtr data = loader.loadFile(preload.sampleId, preload.maxOffset, false, shrinking);
        // Without the file, the regions play on with what they have
        if (!data || data == preload.data)
            continue;

        replaced.push_back(std::move(preload.data));
        preload.data = std::move(data);
    }

    // The audio thread may not have applied the previous change: give it the
    // data of every region again, and not only what changed now. It can have
    // voices to add too, see setNumVoices().
    std::lock_guard<std::mutex> lock { audioSettingsMutex_ };
    std::unique_ptr<InstrumentUpdate> update = startUpdate();
    update->samples.clear();
    for (const Instrument::Preload& preload : instrument.preloads) {
        for (Region* region : preload.regions)
            update->samples.emplace_back(region, preload.data);
    }

    // The pool takes its references first, so that the audio thread never
    // drops the last one
    for (FileDataPtr& data : replaced)
        filePool.releaseWhenUnused(std::move(data));

    updateHandoff_.publish(std::move(update));
}

uint32_t Synth::getPreloadSize() const noexcept
{
    return preloadSize_;
}

void Synth::enableFreeWheeling() noexcept
{
    if (resources_.setFreeWheeling(true))
        resources_.getLogger().log(LogMessage::Debug, "Enabling freewheeling");
}
void Synth::disableFreeWheeling() noexcept
{
    if (resources_.setFreeWheeling(false))
        resources_.getLogger().log(LogMessage::Debug, "Disabling freewheeling");
}

void Synth::resetAllControllers(int delay) noexcept
{
    MidiState& midiState = resources_.getMidiState();
    const auto& defaultCCValues = instrument_->defaultCCValues;
    midiState.pitchBendEvent(delay, 0.0f);
    for (int cc = 0; cc < config::numCCs; ++cc)
        midiState.ccEvent(delay, cc, defaultCCValues[cc]);

    // The defaults are those of the current file: the replaced instruments
    // keep the values they hold, the pedals included, except for the CCs
    // that the host sent
    forEachRetiringInstrument([&](Instrument& retiring) {
        retiring.resetFollowingCCs(midiState, delay, defaultCCValues);
    });

    forEachInstrumentWithCCs([&](Instrument& instrument) {
        const BitArray<config::numCCs> heldCCs = instrument.getHeldCCs();
        instrument.forEachActiveVoice([&](Voice& voice) {
            voice.registerPitchWheel(delay, 0);
            for (int cc = 0; cc < config::numCCs; ++cc) {
                if (!heldCCs.test(cc))
                    voice.registerCC(delay, cc, defaultCCValues[cc]);
            }
        });

        for (int cc = 0; cc < config::numCCs; ++cc) {
            if (!heldCCs.test(cc))
                instrument.notifyEffectBusesCC(cc, defaultCCValues[cc]);
        }
    });

    for (const Instrument::LayerPtr& layerPtr : instrument_->layers) {
        Layer& layer = *layerPtr;
        for (int cc = 0; cc < config::numCCs; ++cc)
            layer.updateCCState(cc, defaultCCValues[cc]);
    }
}

bool Synth::shouldReloadFile()
{
    return sfzWatch_.hasChanged();
}

bool Synth::shouldReloadScala()
{
    return resources_.getTuning().shouldReloadScala();
}

bool Synth::shouldReloadKbm()
{
    return resources_.getTuning().shouldReloadKbm();
}

const Synth::CallbackBreakdown& Synth::getCallbackBreakdown() const noexcept
{
    return callbackBreakdown_;
}


void Synth::allSoundOff() noexcept
{
    // Silence first, so that an instrument switch now has nothing to play out
    for (auto& voice : instrument_->voiceManager)
        voice.reset();

    instrument_->clearEffectBuses();
    stopRetiringInstruments();
    adoptPendingInstrument();
}

void Synth::addExternalDefinition(const std::string& id, const std::string& value)
{
    loader_.getParser().addExternalDefinition(id, value);
}

void Synth::clearExternalDefinitions()
{
    loader_.getParser().clearExternalDefinitions();
}

const BitArray<config::numCCs>& Synth::getUsedCCs() const noexcept
{
    return controlInstrument().usedCCs;
}

void sfz::Synth::subscribe(absl::string_view path, Client& client)
{
    resources_.getLogger().subscribe(path, client);
}

void sfz::Synth::unsubscribe(absl::string_view path)
{
    resources_.getLogger().unsubscribe(path);
}

void sfz::Synth::setLogBufferingEnabled(bool enabled)
{
    resources_.getLogger().setBufferingEnabled(enabled);
}

int sfz::Synth::pumpLog(sfizz_log_sink_t* sink, void* data)
{
    return resources_.getLogger().pump(sink, data);
}

uint64_t sfz::Synth::droppedLogCount() const noexcept
{
    return resources_.getLogger().droppedCount();
}

Parser& Synth::getParser() noexcept
{
    return loader_.getParser();
}

const Parser& Synth::getParser() const noexcept
{
    return loader_.getParser();
}

const std::vector<NoteNamePair>& Synth::getKeyLabels() const noexcept
{
    return controlInstrument().keyLabels.entries();
}

const std::vector<CCNamePair>& Synth::getCCLabels() const noexcept
{
    return controlInstrument().ccLabels.entries();
}

Resources& Synth::getResources() noexcept
{
    return resources_;
}

const Resources& Synth::getResources() const noexcept
{
    return resources_;
}

Instrument& Synth::getInstrument() noexcept
{
    return controlInstrument();
}

const Instrument& Synth::getInstrument() const noexcept
{
    return controlInstrument();
}

int Synth::getNumRetiringInstruments() const noexcept
{
    return static_cast<int>(std::count_if(retiring_.begin(), retiring_.end(),
        [](const Instrument* instrument) { return instrument != nullptr; }));
}

} // namespace sfz
