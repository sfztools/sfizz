// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "SynthPrivate.h"
#include "Config.h"
#include "utility/GrowInto.h"
#include "utility/Debug.h"
#include "utility/Macros.h"
#include "utility/U8Strings.h"
#include "modulations/ModId.h"
#include "modulations/ModKey.h"
#include "modulations/ModMatrix.h"
#include "PolyphonyGroup.h"
#include "Region.h"
#include "RegionSet.h"
#include "Resources.h"
#include "BufferPool.h"
#include "FilePool.h"
#include "Logger.h"
#include "Wavetables.h"
#include "Tuning.h"
#include "BeatClock.h"
#include "Metronome.h"
#include "SynthConfig.h"
#include "ScopedFTZ.h"
#include "utility/Base64.h"
#include "utility/StringViewHelpers.h"
#include "utility/Timing.h"
#include "Voice.h"
#include "Interpolators.h"
#include "parser/Parser.h"
#include <absl/algorithm/container.h>
#include <absl/container/flat_hash_set.h>
#include <absl/memory/memory.h>
#include <absl/strings/str_cat.h>
#include <absl/strings/str_replace.h>
#include <absl/types/optional.h>
#include <absl/types/span.h>
#include <algorithm>
#include <chrono>
#include <iostream>
#include <iterator>
#include <random>
#include <tuple>
#include <utility>

namespace sfz {

// unless set to permissive, the loader rejects sfz files with errors
static constexpr bool loaderParsesPermissively = true;

Synth::Synth()
: impl_(new Impl) // NOLINT: (paul) I don't get why clang-tidy complains here
{
}

// Need to define the dtor after Impl has been defined
Synth::~Synth()
{

}

Synth::Impl::Impl()
{
    initializeSIMDDispatchers();
    initializeInterpolators();

    parser_.setListener(this);
    effectFactory_.registerStandardEffectTypes();
    effectFactory_.setLogger(&resources_.getLogger());
    instrument_ = new Instrument(resources_, sampleRate_, samplesPerBlock_, numVoices_);
    controlInstrument_ = instrument_;
    controlVoiceSlots_ = VoiceManager::getNumSlots(numVoices_);
    resetAllControllers(0);
    // Start from settled controllers rather than ramps toward the defaults
    resources_.getMidiState().flushEvents();
    publishLoadSettings();
}

Synth::Impl::~Impl()
{
    resources_.getLogger().unsubscribeAll();
    dropRetiringInstruments();
    delete instrument_;
}

void Synth::Impl::onParseFullBlock(const std::string& header, const std::vector<Opcode>& members)
{
    const auto newRegionSet = [&](OpcodeScope level) {
        auto parent = currentSet_;
        while (parent && parent->getLevel() >= level)
            parent = parent->getParent();

        building_->sets.emplace_back(new RegionSet(parent, level));
        currentSet_ = building_->sets.back().get();
    };

    const uint64_t headerHash = hash(header);
    if (addingRegions_ && headerHash != hash("global") && headerHash != hash("master")
        && headerHash != hash("group") && headerHash != hash("region")) {
        resources_.getLogger().log(LogMessage::Error, "Cannot add a <%s> along with regions", header.c_str());
        otherHeaderFound_ = true;
        return;
    }

    building_->collectMentionedCCs(members);

    switch (headerHash) {
    case hash("global"):
        globalOpcodes_ = members;
        globalOpcodesLogged_ = false;
        newRegionSet(OpcodeScope::kOpcodeScopeGlobal);
        groupOpcodes_.clear();
        groupOpcodesLogged_ = false;
        masterOpcodes_.clear();
        masterOpcodesLogged_ = false;
        handleGlobalOpcodes(members);
        break;
    case hash("control"):
        defaultPath_.clear(); // Always reset on a new control header
        handleControlOpcodes(members);
        break;
    case hash("master"):
        masterOpcodes_ = members;
        masterOpcodesLogged_ = false;
        newRegionSet(OpcodeScope::kOpcodeScopeMaster);
        groupOpcodes_.clear();
        groupOpcodesLogged_ = false;
        handleMasterOpcodes(members);
        building_->controlRegions.numMasters++;
        break;
    case hash("group"):
        groupOpcodes_ = members;
        groupOpcodesLogged_ = false;
        newRegionSet(OpcodeScope::kOpcodeScopeGroup);
        handleGroupOpcodes(members, masterOpcodes_);
        building_->controlRegions.numGroups++;
        break;
    case hash("region"):
        buildRegion(members);
        break;
    case hash("curve"):
        building_->curves.addCurveFromHeader(members);
        break;
    case hash("effect"):
        building_->effectHeaders.push_back(members);
        handleEffectOpcodes(members);
        break;
    case hash("sample"):
        building_->sampleHeaders.push_back(members);
        handleSampleOpcodes(members);
        break;
    default:
        resources_.getLogger().log(LogMessage::Warning, "Unknown header: %s", header.c_str());
    }
}

void Synth::Impl::onParseError(const SourceRange& range, const std::string& message)
{
    const auto relativePath = range.start.filePath->lexically_relative(parser_.originalDirectory());
    resources_.getLogger().log(LogMessage::Error, "Parse error in %s at line %d: %s",
        u8EncodedString(relativePath).c_str(), static_cast<int>(range.start.lineNumber + 1), message.c_str());
}

void Synth::Impl::onParseWarning(const SourceRange& range, const std::string& message)
{
    const auto relativePath = range.start.filePath->lexically_relative(parser_.originalDirectory());
    resources_.getLogger().log(LogMessage::Warning, "Parse warning in %s at line %d: %s",
        u8EncodedString(relativePath).c_str(), static_cast<int>(range.start.lineNumber + 1), message.c_str());
}

void Synth::Impl::buildRegion(const std::vector<Opcode>& regionOpcodes)
{
    const int regionNumber = building_->nextRegionId++;
    MidiState& midiState = resources_.getMidiState();
    Layer* lastLayer = new Layer(regionNumber, defaultPath_, midiState);
    building_->layers.emplace_back(lastLayer);
    Region* lastRegion = &lastLayer->getRegion();

    //
    auto parseOpcodes = [&](const std::vector<Opcode>& opcodes, bool logWarnings) {
        for (auto& opcode : opcodes) {
            const auto unknown = absl::c_find_if(building_->unknownOpcodes, [&](absl::string_view sv) { return sv.compare(opcode.name) == 0; });
            if (unknown != building_->unknownOpcodes.end())
                continue;

            switch (lastRegion->parseOpcode(opcode)) {
            case Region::ParseResult::Ok:
                break;
            case Region::ParseResult::UnknownOpcode:
                building_->unknownOpcodes.emplace_back(opcode.name);
                break;
            case Region::ParseResult::UnknownValue:
                if (logWarnings)
                    resources_.getLogger().log(LogMessage::Warning, "Unknown value '%s' for opcode '%s'", opcode.value.c_str(), opcode.name.c_str());
                break;
            }
        }
    };

    parseOpcodes(globalOpcodes_, !globalOpcodesLogged_);
    globalOpcodesLogged_ = true;
    parseOpcodes(masterOpcodes_, !masterOpcodesLogged_);
    masterOpcodesLogged_ = true;
    parseOpcodes(groupOpcodes_, !groupOpcodesLogged_);
    groupOpcodesLogged_ = true;
    parseOpcodes(regionOpcodes, true);

    // Constrain the velocity range to the velocity crossfades, as voices
    // outside the crossfade ranges would have zero gain
    if (lastRegion->crossfadeVelInRange != Default::crossfadeVelInRange) {
        lastRegion->velocityRange.setStart(
            std::max(lastRegion->velocityRange.getStart(), lastRegion->crossfadeVelInRange.getStart()));
    }
    if (lastRegion->crossfadeVelOutRange != Default::crossfadeVelOutRange
        && lastRegion->crossfadeVelOutRange.length() > normalize7Bits(1)) {
        lastRegion->velocityRange.setEnd(
            std::min(lastRegion->velocityRange.getEnd(), lastRegion->crossfadeVelOutRange.getEnd()));
    }

    // Create the amplitude envelope
    if (!lastRegion->flexAmpEG)
        lastRegion->getOrCreateConnection(
            ModKey::createNXYZ(ModId::AmpEG, lastRegion->id),
            ModKey::createNXYZ(ModId::MasterAmplitude, lastRegion->id)).sourceDepth = 1.0f;
    else
        lastRegion->getOrCreateConnection(
            ModKey::createNXYZ(ModId::Envelope, lastRegion->id, *lastRegion->flexAmpEG),
            ModKey::createNXYZ(ModId::MasterAmplitude, lastRegion->id)).sourceDepth = 1.0f;

    if (building_->octaveOffset != 0 || building_->noteOffset != 0)
        lastRegion->offsetAllKeys(building_->octaveOffset * 12 + building_->noteOffset, building_->transposeKeyswitches);

    if (lastRegion->defaultSwitch)
        building_->setCurrentSwitch(*lastRegion->defaultSwitch);

    // A combination of group= and polyphony= on a region sets the group
    // polyphony; polyphony= alone is the region's own limit
    absl::optional<unsigned> groupPolyphony;
    if (lastRegion->group != Default::group && lastRegion->polyphony != config::maxVoices)
        groupPolyphony = lastRegion->polyphony;

    building_->addPolyphonyGroup(lastRegion->group, groupPolyphony);

    if (currentSet_ != nullptr) {
        lastRegion->parent = currentSet_;
        currentSet_->addRegion(lastRegion);
    }

    lastLayer->reserveDelayedReleases();

    // Initialize status of Key switches, CC switches, etc
    lastLayer->initializeActivations();
}

void Synth::Impl::startBuilding(int numVoices)
{
    float sampleRate;
    int samplesPerBlock;
    {
        std::lock_guard<std::mutex> lock { audioSettingsMutex_ };
        sampleRate = sampleRate_;
        samplesPerBlock = samplesPerBlock_;
    }

    building_ = absl::make_unique<Instrument>(resources_, sampleRate, samplesPerBlock, numVoices);
    building_->fileNumber = lastFileNumber_;
    currentSet_ = nullptr;
    globalOpcodes_.clear();
    masterOpcodes_.clear();
    groupOpcodes_.clear();
    globalOpcodesLogged_ = false;
    masterOpcodesLogged_ = false;
    groupOpcodesLogged_ = false;
}

void Synth::Impl::publish(std::unique_ptr<Instrument> instrument)
{
    // The host can have changed these since startBuilding(). It can't do it
    // anymore before the instrument is published, and then it applies them to
    // the instrument itself.
    std::lock_guard<std::mutex> lock { audioSettingsMutex_ };
    if (instrument->settingsPerVoice.sampleRate != sampleRate_) {
        instrument->setSampleRate(sampleRate_);
        updateOversampling(*instrument);
    }

    if (instrument->settingsPerVoice.samplesPerBlock != samplesPerBlock_)
        instrument->setSamplesPerBlock(samplesPerBlock_);

    instrument->number = ++publishedCount_;
    *instrument->regions = instrument->controlRegions;
    controlInstrument_ = instrument.get();
    controlVoiceSlots_ = VoiceManager::getNumSlots(numVoices_);
    instrumentHandoff_.publish(std::move(instrument));
}

void Synth::Impl::freeReplacedInstruments()
{
    instrumentHandoff_.deleteReturned();
    updateHandoff_.deleteReturned();
    // A sample rate change on another thread goes through the removed layers
    std::lock_guard<std::mutex> lock { audioSettingsMutex_ };
    controlInstrument().freeRemovedLayers();
}

std::unique_ptr<Synth::Impl::InstrumentUpdate> Synth::Impl::startUpdate()
{
    // Take back an update that the audio thread did not apply yet, and add to
    // it. An update for a replaced instrument goes.
    std::unique_ptr<InstrumentUpdate> update = updateHandoff_.withdraw();
    const uint64_t number = controlInstrument().number;
    if (!update || update->instrumentNumber != number) {
        update = absl::make_unique<InstrumentUpdate>();
        update->instrumentNumber = number;
    }

    update->number = ++updateCount_;
    return update;
}

void Synth::Impl::applyUpdate(InstrumentUpdate& update) noexcept
{
    // A load can replace the instrument before its update gets here; the new
    // one was built with the new settings
    if (update.instrumentNumber != instrument_->number)
        return;

    if (update.numVoices)
        instrument_->voiceManager.changeNumVoices(*update.numVoices, absl::MakeSpan(update.voices));

    if (update.regions)
        applyRegions(update);

    // This drops the references of the regions on their previous data,
    // while the file pool still has one
    for (auto& sample : update.samples)
        sample.first->sampleData = std::move(sample.second);

    // The control thread can free the removed layers from here, once their
    // voices end
    instrument_->lastUpdate.store(update.number, std::memory_order_release);
}

void Synth::Impl::applyRegions(InstrumentUpdate& update) noexcept
{
    Instrument& instrument = *instrument_;
    VoiceManager& voiceManager = instrument.voiceManager;

    for (size_t i = 0; i < update.processors.size(); ++i)
        voiceManager[i].takeProcessors(update.processors[i]);

    growInto(instrument.effectBuses, update.effectBuses);
    VoiceManager::addPolyphonyGroups(voiceManager.getPolyphonyGroups(), update.polyphonyGroups);
    if (!update.heldCCs.empty())
        instrument.heldCCs.swap(update.heldCCs);

    // sw_default only sets the keyswitch to start with
    if (update.currentSwitch && !instrument.currentSwitch) {
        instrument.currentSwitch = update.currentSwitch;
        for (Layer* layer : instrument.regions->layers) {
            if (layer != nullptr)
                layer->registerLastKeyswitch(*instrument.currentSwitch);
        }
    }

    for (Layer* layer : update.removed)
        instrument.activationLists.remove(*layer);

    // The new layers start as if they had seen the events so far
    instrument.activationLists.takeRoom(update.activationLists);
    const float tempo = static_cast<float>(resources_.getBeatClock().getBeatsPerSecond());
    for (Layer* layer : update.added) {
        layer->resetKeyswitches(instrument.currentSwitch);
        layer->syncWithMidiState(tempo);
        const size_t index = static_cast<size_t>(layer->getIndex());
        if (index < instrument.regions->layers.size() && instrument.regions->layers[index] != nullptr)
            layer->takeOver(*instrument.regions->layers[index]);

        instrument.activationLists.add(*layer);
    }

    instrument.regions.swap(update.regions);
}

void Synth::Impl::adoptPendingInstrument() noexcept
{
    applyHostSettings();
    resources_.getTuning().adoptPending();

    // Take the update first: its instrument was published before it, so it is
    // either the current one or in the pending slot by now
    InstrumentUpdate* update = updateHandoff_.take();

    if (Instrument* next = instrumentHandoff_.take()) {
        const bool sameFile = next->fileNumber == instrument_->fileNumber;
        playOut(instrument_);
        instrument_ = next;
        activateInstrument(sameFile);
    }

    if (update != nullptr) {
        applyUpdate(*update);
        updateHandoff_.giveBack(update);
    }
}

void Synth::Impl::resetInstruments() noexcept
{
    // Another thread can be loading a file, so this only does what the audio
    // thread could: the next load frees the instruments. Free the slots first,
    // so that the current instrument does not look for room.
    stopRetiringInstruments();
    adoptPendingInstrument();
    stopRetiringInstruments();
}

void Synth::Impl::publishLoadSettings() noexcept
{
    const SynthConfig& synthConfig = resources_.getSynthConfig();
    legacyLevels_.store(synthConfig.legacyLevels, std::memory_order_relaxed);
}

void Synth::Impl::applyHostSettings() noexcept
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

void Synth::Impl::playOut(Instrument* previous) noexcept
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

void Synth::Impl::activateInstrument(bool sameFile) noexcept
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
    instrument.resetSmoothers();
    const float tempo = static_cast<float>(resources_.getBeatClock().getBeatsPerSecond());
    for (Layer* layer : instrument.regions->layers) {
        if (layer != nullptr)
            layer->syncWithMidiState(tempo);
    }

    instrument.syncEffectCCs(midiState, ccChangedByHost_);

    // A file without the hint goes back to the host's setting
    synthConfig.sustainCancelsRelease = instrument.sustainCancelsRelease.value_or(
        hostSustainCancelsRelease_.load(std::memory_order_relaxed));
}

void Synth::Impl::handBackEndedInstruments() noexcept
{
    for (Instrument*& retiring : retiring_) {
        if (retiring != nullptr && !retiring->retirement.playingOut) {
            instrumentHandoff_.giveBack(retiring);
            retiring = nullptr;
        }
    }
}

void Synth::Impl::dropRetiringInstruments()
{
    for (Instrument*& retiring : retiring_) {
        delete retiring;
        retiring = nullptr;
    }
}

void Synth::Impl::setCCFromFile(int cc, float value) noexcept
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

void Synth::Impl::stopRetiringInstruments() noexcept
{
    for (Instrument*& retiring : retiring_) {
        if (retiring == nullptr)
            continue;

        retiring->forEachActiveVoice([](Voice& voice) { voice.reset(); });
        instrumentHandoff_.giveBack(retiring);
        retiring = nullptr;
    }
}

void Synth::Impl::handleMasterOpcodes(const std::vector<Opcode>& members)
{
    for (auto& rawMember : members) {
        const Opcode member = rawMember.cleanUp(kOpcodeScopeMaster);

        switch (member.lettersOnlyHash) {
        case hash("polyphony"):
            ASSERT(currentSet_ != nullptr);
            currentSet_->setPolyphonyLimit(member.read(Default::polyphony));
            break;
        case hash("sw_default"):
            building_->setCurrentSwitch(member.read(Default::key));
            break;
        }
    }
}

void Synth::Impl::handleGlobalOpcodes(const std::vector<Opcode>& members)
{
    for (auto& rawMember : members) {
        const Opcode member = rawMember.cleanUp(kOpcodeScopeGlobal);

        switch (member.lettersOnlyHash) {
        case hash("polyphony"):
            ASSERT(currentSet_ != nullptr);
            currentSet_->setPolyphonyLimit(member.read(Default::polyphony));
            break;
        case hash("sw_default"):
            building_->setCurrentSwitch(member.read(Default::key));
            break;
        case hash("volume"):
            // FIXME : Probably best not to mess with this and let the host control the volume
            // setValueFromOpcode(member, volume, OldDefault::volumeRange);
            break;
        }
    }
}

void Synth::Impl::handleGroupOpcodes(const std::vector<Opcode>& members, const std::vector<Opcode>& masterMembers)
{
    absl::optional<int64_t> groupIdx;
    absl::optional<unsigned> maxPolyphony;

    const auto parseOpcode = [&](const Opcode& rawMember) {
        const Opcode member = rawMember.cleanUp(kOpcodeScopeGroup);

        switch (member.lettersOnlyHash) {
        case hash("group"):
            groupIdx = member.read(Default::group);
            break;
        case hash("polyphony"):
            maxPolyphony = member.read(Default::polyphony);
            break;
        case hash("sw_default"):
            building_->setCurrentSwitch(member.read(Default::key));
            break;
        }
    };

    for (auto& member : masterMembers)
        parseOpcode(member);

    for (auto& member : members)
        parseOpcode(member);

    // With group=, polyphony= limits the polyphony group; without it, the
    // <group> header itself
    if (groupIdx) {
        building_->addPolyphonyGroup(*groupIdx, maxPolyphony);
    } else if (maxPolyphony) {
        ASSERT(currentSet_ != nullptr);
        currentSet_->setPolyphonyLimit(*maxPolyphony);
    }
}

void Synth::Impl::handleControlOpcodes(const std::vector<Opcode>& members)
{
    auto readBool = [this](const Opcode& opc, OpcodeSpec<bool> spec) {
        auto result = opc.readOptional(spec);
        if (!result && !opc.value.empty())
            resources_.getLogger().log(LogMessage::Warning, "Unknown value '%s' for opcode '%s'", opc.value.c_str(), opc.name.c_str());

        return result.value_or(spec);
    };

    for (auto& rawMember : members) {
        const Opcode member = rawMember.cleanUp(kOpcodeScopeControl);

        switch (member.lettersOnlyHash) {
        case hash("set_cc&"):
            if (Default::ccNumber.bounds.containsWithEnd(member.parameters.back())) {
                const auto ccNumber = member.parameters.back();
                const auto value = member.read(Default::loCC);
                building_->defineFileCC(ccNumber, value);
            }
            break;
        case hash("set_hdcc&"):
            if (Default::ccNumber.bounds.containsWithEnd(member.parameters.back())) {
                const auto ccNumber = member.parameters.back();
                const auto value = member.read(Default::loNormalized);
                building_->defineFileCC(ccNumber, value);
            }
            break;
        case hash("label_cc&"):
            if (Default::ccNumber.bounds.containsWithEnd(member.parameters.back()))
                building_->ccLabels.set(member.parameters.back(), std::string(member.value));
            break;
        case hash("label_key&"):
            if (member.parameters.back() <= Default::key.bounds.getEnd()) {
                const auto noteNumber = static_cast<uint8_t>(member.parameters.back());
                building_->keyLabels.set(noteNumber, member.value);
            }
            break;
        case hash("default_path"):
            defaultPath_ = absl::StrReplaceAll(trim(member.value), { { "\\", "/" } });
            resources_.getLogger().log(LogMessage::Info, "Changing default sample path to '%s'", defaultPath_.c_str());
            break;
        case hash("image"):
            building_->image = absl::StrCat(defaultPath_, absl::StrReplaceAll(trim(member.value), { { "\\", "/" } }));
            break;
        case hash("image_controls"):
            building_->imageControls = absl::StrCat(defaultPath_, absl::StrReplaceAll(trim(member.value), { { "\\", "/" } }));
            break;
        case hash("note_offset"):
            building_->noteOffset = member.read(Default::noteOffset);
            break;
        case hash("octave_offset"):
            building_->octaveOffset = member.read(Default::octaveOffset);
            break;
        case hash("hint_ram_based"):
            building_->ramBased = readBool(member, Default::ramBased);
            break;
        case hash("hint_stealing"):
            switch(hash(member.value)) {
            case hash("first"):
                building_->stealingAlgorithm = StealingAlgorithm::First;
                break;
            case hash("oldest"):
                building_->stealingAlgorithm = StealingAlgorithm::Oldest;
                break;
            case hash("envelope_and_age"):
                building_->stealingAlgorithm = StealingAlgorithm::EnvelopeAndAge;
                break;
            default:
                resources_.getLogger().log(LogMessage::Warning, "Unsupported value for hint_stealing: %s", member.value.c_str());
            }
            break;
        case hash("hint_release_voices_yield"):
            building_->releaseVoicesYield = readBool(member, Default::releaseVoicesYield);
            break;
        case hash("hint_sustain_cancels_release"):
            building_->sustainCancelsRelease = readBool(member, Default::sustainCancelsRelease);
            break;
        case hash("hint_self_choke"):
            switch(hash(member.value)) {
            case hash("aria"):
                building_->selfChokeMode = SelfChokeMode::Aria;
                break;
            case hash("cakewalk"):
                building_->selfChokeMode = SelfChokeMode::Cakewalk;
                break;
            default:
                resources_.getLogger().log(LogMessage::Warning, "Unsupported value for hint_self_choke: %s", member.value.c_str());
            }
            break;
        case hash("hint_transpose_keyswitches"):
            building_->transposeKeyswitches = readBool(member, Default::transposeKeyswitches);
            break;
        case hash("hint_min_samplerate"):
            building_->minSampleRate = member.read(Default::minSampleRate);
            break;
        default:
            // Unsupported control opcode
            resources_.getLogger().log(LogMessage::Warning, "Unsupported control opcode: %s", member.name.c_str());
        }
    }
}


void Synth::Impl::handleEffectOpcodes(const std::vector<Opcode>& rawMembers)
{
    absl::string_view busName { "main" };
    uint16_t output { Default::output };

    std::vector<Opcode> members;
    members.reserve(rawMembers.size());
    for (const Opcode& opcode : rawMembers) {
        if (opcode.lettersOnlyHash == hash("output"))
            output = opcode.read(Default::output);

        members.push_back(opcode.cleanUp(kOpcodeScopeEffect));
    }

    const float sampleRate = building_->settingsPerVoice.sampleRate;
    const int samplesPerBlock = building_->settingsPerVoice.samplesPerBlock;
    building_->addEffectBusesIfNecessary(output, sampleRate, samplesPerBlock);

    auto getOrCreateBus = [this, output, sampleRate, samplesPerBlock](unsigned index) -> EffectBus& {
        return building_->getOrCreateEffectBus(output, index, sampleRate, samplesPerBlock);
    };

    for (const Opcode& opcode : members) {
        switch (opcode.lettersOnlyHash) {
        case hash("bus"):
            busName = opcode.value;
            break;

            // note(jpc): gain opcodes are linear volumes in % units

        case hash("directtomain"):
            getOrCreateBus(0).setGainToMain(opcode.read(Default::effect));
            break;

        case hash("fx&tomain"): // fx&tomain
            {
                const auto busIndex = opcode.parameters.front();
                if (busIndex < 1 || busIndex > config::maxEffectBuses)
                    break;

                getOrCreateBus(busIndex).setGainToMain(opcode.read(Default::effect));
            }
            break;

        case hash("fx&tomix"): // fx&tomix
            {
                const auto busIndex = opcode.parameters.front();
                if (busIndex < 1 || busIndex > config::maxEffectBuses)
                    break;

                getOrCreateBus(busIndex).setGainToMix(opcode.read(Default::effect));
            }
            break;
        }
    }

    unsigned busIndex;
    if (busName.empty() || busName == "main")
        busIndex = 0;
    else if (busName.size() > 2 && busName.substr(0, 2) == "fx" && absl::SimpleAtoi(busName.substr(2), &busIndex) && busIndex >= 1 && busIndex <= config::maxEffectBuses) {
        // an effect bus fxN, with N usually in [1,4]
    } else {
        resources_.getLogger().log(LogMessage::Warning, "Unsupported effect bus: %.*s", static_cast<int>(busName.size()), busName.data());
        return;
    }

    // create the effect and add it (initial CC sync happens in finalizeSfzLoad)
    auto fx = effectFactory_.makeEffect(members);
    fx->setSampleRate(sampleRate);
    fx->setSamplesPerBlock(samplesPerBlock);

    getOrCreateBus(busIndex).addEffect(std::move(fx));
}

void Synth::Impl::handleSampleOpcodes(const std::vector<Opcode>& rawMembers)
{
    absl::string_view name { "" };
    bool hasData { false };
    absl::string_view sampleData;

    for (const Opcode& opcode : rawMembers) {
        switch (opcode.lettersOnlyHash) {
        case hash("name"):
            name = opcode.value;
            break;
        case hash("base&data"):
            if (opcode.parameters.front() == 64)
                sampleData = opcode.value;
            break;
        case hash("data"):
            hasData = true;
            break;
        }
    }

    if (name.empty())
        return;

    if (hasData && sampleData.empty()) {
        resources_.getLogger().log(LogMessage::Warning, "Sample '%.*s' data is not base64-encoded; use base64data= instead of data=", static_cast<int>(name.size()), name.data());
        return;
    }

    if (sampleData.empty())
        return;

    auto data = decodeBase64(sampleData);
    FileId id { std::string(name) };
    if (FileDataPtr fileData = FileLoader::loadFromMemory(id, data, &resources_.getLogger()))
        building_->embeddedSamples.insert_or_assign(id, std::move(fileData));
}

bool Synth::Impl::loadSfz(const fs::path& path, absl::FunctionRef<void(Parser&)> parse)
{
    // Runs on the control thread while the audio thread may render: build
    // the instrument aside, then hand it over for the audio thread to switch
    // to at its next call
    // When the slots for the replaced instruments are full, the switch
    // stops the oldest one
    freeReplacedInstruments();

    std::string newPath = path.string();
    if (lastPath_ == newPath) {
        resources_.getLogger().log(LogMessage::Info, "Reloading the current file");
    } else {
        // The first file replaces none, and keeps the CCs already sent
        if (lastPath_)
            ++lastFileNumber_;

        lastPath_ = std::move(newPath);
    }

    // The current instrument keeps its samples loaded while it plays, so
    // the new one shares the files they have in common
    startBuilding(numVoices_);
    defaultPath_.clear();
    sfzWatch_.clear();
    parse(parser_);

    // permissive parsing for compatibility
    bool success = loaderParsesPermissively || parser_.getErrorCount() == 0;
    success = success && !building_->layers.empty();

    if (success) {
        finalizeSfzLoad();
    } else {
        resources_.getLogger().log(LogMessage::Error, "Loading failed");
        parser_.clear();
        // A failed load leaves an empty instrument, as before. The regions added
        // to it find their samples from the path of the file.
        startBuilding(numVoices_);
        building_->rootDirectory = parser_.originalDirectory();
        building_->rootPath = u8EncodedString(building_->rootDirectory);
    }

    publish(std::move(building_));

    // The subscribers that query the synth see the new instrument
    Logger& logger = resources_.getLogger();
    if (success && logger.hasSubscribers(LogMessage::Loaded)) {
        const std::string pathString = u8EncodedString(path);
        logger.send(LogMessage::Loaded, pathString.c_str(),
            static_cast<int32_t>(controlInstrument().layers.size()));
    }

    return success;
}

bool Synth::loadSfzFile(const fs::path& file)
{
    Impl& impl = *impl_;
    return impl.loadSfz(file, [&file](Parser& parser) {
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

bool Synth::loadSfzString(const fs::path& path, absl::string_view text)
{
    Impl& impl = *impl_;
    return impl.loadSfz(path, [&path, text](Parser& parser) {
        parser.parseString(path, text);
    });
}

void Synth::Impl::finalizeSfzLoad()
{
    building_->rootDirectory = parser_.originalDirectory();
    // a string representation used for OSC purposes
    building_->rootPath = u8EncodedString(building_->rootDirectory);

    // The CCs with an implicit target start at 0 once the file mentions them
    const bool legacyLevels = legacyLevels_.load(std::memory_order_relaxed);
    for (int cc : Instrument::implicitCCs) {
        if (!legacyLevels && building_->ccMentionedInFile.test(cc) && !building_->ccDefinedInFile.test(cc))
            building_->setDefaultHdcc(cc, 0.0f);
    }

    // The set_ccN values, the MIDI state the layers start from and the
    // synth-wide hints are applied when the audio thread switches to the
    // instrument (activateInstrument()), since they touch what it reads.
    building_->applyVoiceHints();

    prepareRegions();

    std::vector<Layer*> layers;
    for (const LayerPtr& layer : building_->layers) {
        layer->setIndex(static_cast<int>(layers.size()));
        layer->modulations = building_->modulations;
        layers.push_back(layer.get());
        building_->activationLists.add(*layer);
    }

    building_->addPreloads(building_->layers, resources_.getFilePool());
    building_->updateControlRegions();
    sfzWatch_.watchAll(parser_.getIncludedFiles());

    updateOversampling(*building_);
    building_->applySettingsPerVoice();
    building_->addEffectBusesIfNecessary(building_->controlRegions.numOutputs,
        building_->settingsPerVoice.sampleRate, building_->settingsPerVoice.samplesPerBlock);
    BitArray<config::numCCs> effectCCs;
    for (const auto& outputBuses : building_->effectBuses) {
        for (const auto& bus : outputBuses) {
            if (!bus)
                continue;

            building_->hasEffects = building_->hasEffects || bus->numEffects() > 0;
            bus->collectUsedCCs(effectCCs);
        }
    }

    building_->modulations->connect(layers, &resources_.getLogger());
    building_->heldCCs = building_->makeHeldCCs(effectCCs);
}

void Synth::Impl::prepareRegions()
{
    WavetablePool wavePool;
    wavePool.setLogger(&resources_.getLogger());

    FileLoader loader {
        resources_.getFilePool(),
        building_->rootDirectory,
        preloadSize_,
        building_->ramBased,
        building_->embeddedSamples,
        &resources_.getLogger()
    };

    size_t currentRegionIndex = 0;
    size_t currentRegionCount = building_->layers.size();

    struct PendingSample {
        uint32_t maxOffset { 0 };
        bool forceFull { false };
        FileDataPtr data;
    };
    absl::flat_hash_map<sfz::FileId, PendingSample> filesToLoad;

    auto removeCurrentRegion = [this, &currentRegionIndex, &currentRegionCount]() {
        Layer* layer = building_->layers[currentRegionIndex].get();
        const Region& region = layer->getRegion();
        resources_.getLogger().log(LogMessage::Debug, "Removing the region with sample %s", region.sampleId.filename().c_str());

        // buildRegion() registered the region there, do not leave it dangling
        if (region.parent != nullptr)
            region.parent->removeRegion(&region);

        building_->layers.erase(building_->layers.begin() + currentRegionIndex);
        --currentRegionCount;
    };

    FlexEGs::clearUnusedCurves();

    // Pass 1: resolve sample paths and accumulate maxOffset/forceFull without audio I/O.
    while (currentRegionIndex < currentRegionCount) {
        Region& region = building_->layers[currentRegionIndex]->getRegion();
        if (!region.isGenerator()) {
            if (!loader.checkSampleId(region.sampleId)) {
                removeCurrentRegion();
                continue;
            }

            auto& entry = filesToLoad[region.sampleId];
            if (region.isOscillator())
                entry.forceFull = true;
            else
                entry.maxOffset = max(entry.maxOffset, region.getMaxOffset());
        }

        ++currentRegionIndex;
    }

    // Pass 2: open and load each unique sample file once.
    for (auto& kv : filesToLoad)
        kv.second.data = loader.loadFile(kv.first, kv.second.maxOffset, kv.second.forceFull);

    // Pass 3: configure regions using the loaded FileData.
    Instrument::RegionTable& table = building_->controlRegions;
    currentRegionIndex = 0;
    while (currentRegionIndex < currentRegionCount) {
        Layer& layer = *building_->layers[currentRegionIndex];
        Region& region = layer.getRegion();

        FileDataPtr sampleData;

        if (!region.isGenerator()) {
            PendingSample& pending = filesToLoad[region.sampleId];
            if (!pending.data) {
                removeCurrentRegion();
                continue;
            }

            sampleData = pending.data;
            region.hasWavetableSample = sampleData->information.wavetable.has_value();

            if (sampleData->information.end < config::wavetableMaxFrames) {
                if (!sampleData->fullyLoaded) {
                    sampleData = loader.loadFile(region.sampleId, 0, true);
                    if (!sampleData) {
                        removeCurrentRegion();
                        continue;
                    }

                    pending.data = sampleData;
                }

                bool allZeros = true;
                int numChannels = sampleData->information.numChannels;
                for (int i = 0; i < numChannels; ++i) {
                    allZeros &= allWithin(sampleData->preloadedData.getConstSpan(i),
                        -config::virtuallyZero, config::virtuallyZero);
                }

                if (allZeros) {
                    region.sampleId = FileId("*silence");
                    region.hasWavetableSample = false;
                    sampleData.reset();
                }
            }
        }

        if (!region.isOscillator()) {
            const FileInformation& info = sampleData->information;
            region.sampleEnd = min(region.sampleEnd, info.end);
            region.fileSampleEnd = info.end;

            if (info.hasLoop) {
                region.fileLoopRange.emplace(info.loopStart, info.loopEnd);
                if (region.loopRange.getStart() == Default::loopStart)
                    region.loopRange.setStart(info.loopStart);

                if (region.loopRange.getEnd() == Default::loopEnd)
                    region.loopRange.setEnd(info.loopEnd);

                if (!region.loopMode)
                    region.loopMode = LoopMode::loop_continuous;
            }

            if (region.isRelease() && !region.loopMode)
                region.loopMode = LoopMode::one_shot;

            if (region.loopRange.getEnd() == Default::loopEnd)
                region.loopRange.setEnd(region.sampleEnd);

            // if range is invalid, disable the loop
            if (!region.loopRange.isValid())
                region.loopMode = absl::nullopt;

            if (info.numChannels == 2)
                region.hasStereoSample = true;

            if (region.pitchKeycenterFromSample)
                region.pitchKeycenter = info.rootKey;

            region.sampleData = std::move(sampleData);
        }
        else if (!region.isGenerator()) {
            region.waveData = wavePool.createFileWave(loader, region.sampleId.filename());
            if (!region.waveData) {
                removeCurrentRegion();
                continue;
            }
        }

        if (building_->currentSwitch)
            layer.registerLastKeyswitch(*building_->currentSwitch);

        if (region.lastKeyswitch && region.keyswitchLabel)
            table.keyswitchLabels.set(*region.lastKeyswitch, *region.keyswitchLabel);

        if (region.lastKeyswitchRange) {
            auto& range = *region.lastKeyswitchRange;
            if (region.keyswitchLabel) {
                for (uint8_t note = range.getStart(), end = range.getEnd(); note <= end; note++)
                    table.keyswitchLabels.set(note, *region.keyswitchLabel);
            }
        }

        // Set the default frequencies on equalizers if needed
        if (region.equalizers.size() > 0
            && region.equalizers[0].frequency == Default::eqFrequency) {
            region.equalizers[0].frequency = Default::defaultEQFreq[0];
            if (region.equalizers.size() > 1
                && region.equalizers[1].frequency == Default::eqFrequency) {
                region.equalizers[1].frequency = Default::defaultEQFreq[1];
                if (region.equalizers.size() > 2
                    && region.equalizers[2].frequency == Default::eqFrequency) {
                    region.equalizers[2].frequency = Default::defaultEQFreq[2];
                }
            }
        }

        if (!region.velocityPoints.empty())
            region.velCurve = Curve::buildFromVelcurvePoints(
                region.velocityPoints, Curve::Interpolator::Linear);

        building_->settingsPerVoice.addRegion(region);
        table.numOutputs = max(region.output + 1, table.numOutputs);

        ++currentRegionIndex;
    }

    // Remove bad regions with unknown files
    if (currentRegionCount < building_->layers.size()) {
        resources_.getLogger().log(LogMessage::Debug, "Removing %zu out of %zu regions",
            building_->layers.size() - currentRegionCount, building_->layers.size());
    }
    building_->layers.resize(currentRegionCount);

    // The CCs used in the regions, without the default controllers yet
    BitArray<config::numCCs> usedCCs;
    for (const LayerPtr& layer : building_->layers)
        usedCCs = usedCCs | Instrument::findUsedCCs(layer->getRegion());

    // connect default controllers, except if the file has these CC. The legacy
    // levels only look at the ones used by the regions.
    const auto connectImplicitCC = [](Region& region, const ModKey& source, ModId target) {
        Region::Connection& connection = region.getOrCreateConnection(source, ModKey::createNXYZ(target, region.id));
        connection.sourceDepth = 1.0f;
        connection.implicitCC = true;
    };
    const bool legacyLevels = legacyLevels_.load(std::memory_order_relaxed);
    BitArray<config::numCCs>& takenCCs = building_->ccWithoutImplicitTarget;
    takenCCs = takenCCs | (legacyLevels ? usedCCs : building_->ccMentionedInFile);
    for (const LayerPtr& layerPtr : building_->layers) {
        Region& region = layerPtr->getRegion();
        constexpr unsigned defaultSmoothness = 10;
        if (!takenCCs.test(7))
            connectImplicitCC(region, ModKey::createCC(7, 4, defaultSmoothness, 0), ModId::Amplitude);

        if (!takenCCs.test(10))
            connectImplicitCC(region, ModKey::createCC(10, 1, defaultSmoothness, 0), ModId::Pan);

        if (legacyLevels && !takenCCs.test(11))
            connectImplicitCC(region, ModKey::createCC(11, 4, defaultSmoothness, 0), ModId::Amplitude);

        layerPtr->usedCCs = Instrument::findUsedCCs(region);
        layerPtr->pedalCCs.set(region.sustainCC);
        layerPtr->pedalCCs.set(region.sostenutoCC);
    }
}

void Synth::Impl::removeLayer(size_t index, InstrumentUpdate& update)
{
    Instrument& instrument = controlInstrument();
    LayerPtr layer = std::move(instrument.layers[index]);
    Region& region = layer->getRegion();

    // Messages can change the region on the audio thread, but not what this reads
    if (region.parent != nullptr)
        region.parent->removeRegion(&region);

    instrument.removePreload(region);
    const auto ofRegion = [&region](const std::pair<Region*, FileDataPtr>& sample) { return sample.first == &region; };
    update.samples.erase(std::remove_if(update.samples.begin(), update.samples.end(), ofRegion), update.samples.end());

    // The audio thread never sees a layer which was still waiting in the update
    const auto waiting = absl::c_find(update.added, layer.get());
    if (waiting != update.added.end()) {
        update.added.erase(waiting);
        return;
    }

    update.removed.push_back(layer.get());
    instrument.removedLayers.push_back({ std::move(layer), update.number });
}

bool Synth::Impl::addRegions(absl::string_view text, absl::optional<size_t> replaced)
{
    // Runs on the control thread while the audio thread may render: the regions
    // are made here, and the audio thread adds them to the instrument it plays
    freeReplacedInstruments();
    Instrument& instrument = controlInstrument();
    Logger& logger = resources_.getLogger();

    // Read the text into an instrument of its own, set up like the current one
    startBuilding(0);
    const std::unique_ptr<Instrument>& source = building_;
    source->noteOffset = instrument.noteOffset;
    source->octaveOffset = instrument.octaveOffset;
    source->transposeKeyswitches = instrument.transposeKeyswitches;
    source->ramBased = instrument.ramBased;
    source->rootDirectory = instrument.rootDirectory;
    source->embeddedSamples = instrument.embeddedSamples;
    source->unknownOpcodes = instrument.unknownOpcodes;
    source->ccWithoutImplicitTarget = instrument.ccWithoutImplicitTarget;
    source->nextRegionId = instrument.nextRegionId;

    // The name has no directory, to stay in the one of the loaded file
    addingRegions_ = true;
    otherHeaderFound_ = false;
    parser_.parseString("added regions", text);
    addingRegions_ = false;

    const size_t numRegions = source->layers.size();
    bool success = !otherHeaderFound_ && (loaderParsesPermissively || parser_.getErrorCount() == 0);
    if (success && (replaced ? numRegions != 1 : numRegions == 0)) {
        logger.log(LogMessage::Error, "Expected %s region, found %zu", replaced ? "one" : "at least one", numRegions);
        success = false;
    }

    if (success) {
        prepareRegions();
        success = source->layers.size() == numRegions;
    }

    if (!success) {
        logger.log(LogMessage::Error, "The regions were not changed");
        building_.reset();
        return false;
    }

    std::lock_guard<std::mutex> lock { audioSettingsMutex_ };
    std::unique_ptr<InstrumentUpdate> update = startUpdate();

    // Where the regions go
    if (replaced) {
        Layer& layer = *source->layers.front();
        layer.setIndex(static_cast<int>(*replaced));
        if (const LayerPtr& previous = instrument.layers[*replaced]) {
            RegionSet* parent = previous->getRegion().parent;
            if (source->sets.empty() && parent != nullptr) {
                layer.getRegion().parent = parent;
                parent->addRegion(&layer.getRegion());
            }

            removeLayer(*replaced, *update);
        }
    } else {
        for (size_t i = 0; i < numRegions; ++i)
            source->layers[i]->setIndex(static_cast<int>(instrument.layers.size() + i));

        instrument.layers.resize(instrument.layers.size() + numRegions);
    }

    // Their modulations, apart from those that the audio thread uses
    auto modulations = std::make_shared<ModulationSet>(resources_, instrument.voiceManager, instrument.curves);
    modulations->setSampleRate(sampleRate_);
    modulations->setSamplesPerBlock(samplesPerBlock_);
    std::vector<Layer*> added;
    for (const LayerPtr& layer : source->layers) {
        layer->modulations = modulations;
        added.push_back(layer.get());
    }
    modulations->connect(added, &logger);

    // What they need from the instrument
    bool needsProcessors = false;
    for (Layer* layer : added)
        needsProcessors = instrument.settingsPerVoice.addRegion(layer->getRegion()) || needsProcessors;

    if (needsProcessors)
        update->processors = instrument.makeVoices(resources_, 0, controlVoiceSlots_);

    Instrument::RegionTable& table = instrument.controlRegions;
    const Instrument::RegionTable& addedTable = source->controlRegions;
    if (addedTable.numOutputs > table.numOutputs) {
        table.numOutputs = addedTable.numOutputs;
        update->effectBuses.clear();
        Instrument::addEffectBuses(update->effectBuses, table.numOutputs, sampleRate_, samplesPerBlock_);
    }

    table.numGroups += addedTable.numGroups;
    table.numMasters += addedTable.numMasters;
    for (const auto& label : addedTable.keyswitchLabels.entries())
        table.keyswitchLabels.set(label.first, label.second);

    if (source->currentSwitch)
        update->currentSwitch = source->currentSwitch;

    VoiceManager::addPolyphonyGroups(update->polyphonyGroups, source->voiceManager.getPolyphonyGroups());

    // Hand them over
    instrument.nextRegionId = source->nextRegionId;
    instrument.unknownOpcodes = std::move(source->unknownOpcodes);
    instrument.addPreloads(source->layers, resources_.getFilePool());
    std::move(source->sets.begin(), source->sets.end(), std::back_inserter(instrument.sets));
    for (LayerPtr& layer : source->layers) {
        const auto index = static_cast<size_t>(layer->getIndex());
        instrument.layers[index] = std::move(layer);
    }
    building_.reset();

    instrument.updateControlRegions();
    std::vector<Instrument::HeldCC> heldCCs = instrument.makeHeldCCs();
    if (!heldCCs.empty())
        update->heldCCs = std::move(heldCCs);

    // A list never has more layers than the instrument. Round up, so that the
    // next additions find enough room.
    constexpr size_t roomStep = 64;
    const size_t room = (instrument.layers.size() / roomStep + 1) * roomStep;
    update->added.insert(update->added.end(), added.begin(), added.end());
    for (const Layer* layer : added)
        update->activationLists.reserveFor(*layer, room);

    update->regions = absl::make_unique<Instrument::RegionTable>(table);
    updateHandoff_.publish(std::move(update));
    return true;
}

bool Synth::addRegions(absl::string_view text)
{
    return impl_->addRegions(text, {});
}

bool Synth::replaceRegion(int index, absl::string_view text)
{
    if (index < 0 || index >= getNumRegions())
        return false;

    return impl_->addRegions(text, static_cast<size_t>(index));
}

bool Synth::removeRegion(int index)
{
    if (index < 0 || getLayerView(index) == nullptr)
        return false;

    Impl& impl = *impl_;
    impl.freeReplacedInstruments();
    std::lock_guard<std::mutex> lock { impl.audioSettingsMutex_ };
    std::unique_ptr<Impl::InstrumentUpdate> update = impl.startUpdate();
    impl.removeLayer(static_cast<size_t>(index), *update);

    Instrument& instrument = impl.controlInstrument();
    instrument.updateControlRegions();
    update->regions = absl::make_unique<Instrument::RegionTable>(instrument.controlRegions);
    impl.updateHandoff_.publish(std::move(update));
    return true;
}

void Synth::Impl::changeActivation(Layer& layer, absl::FunctionRef<void(Region&)> change)
{
    Region& region = layer.getRegion();
    const auto keyswitches = [&region] {
        return std::make_tuple(region.lastKeyswitch, region.lastKeyswitchRange,
            region.upKeyswitch, region.downKeyswitch, region.previousKeyswitch);
    };

    const auto previousKeyswitches = keyswitches();
    instrument_->activationLists.remove(layer);
    change(region);
    instrument_->activationLists.add(layer);
    layer.reserveDelayedReleases();

    if (keyswitches() != previousKeyswitches) {
        region.usesKeySwitches = region.lastKeyswitch || region.lastKeyswitchRange || region.downKeyswitch;
        region.usesPreviousKeySwitches = region.previousKeyswitch.has_value();
        layer.resetKeyswitches(instrument_->currentSwitch);
    }

    layer.syncWithMidiState(static_cast<float>(resources_.getBeatClock().getBeatsPerSecond()));
}

void Synth::Impl::updateOversampling(Instrument& instrument)
{
    int factor = 1;
    while (factor < config::maxOversampling && instrument.settingsPerVoice.sampleRate * factor < instrument.minSampleRate)
        factor *= 2;

    if (factor != instrument.oversampling)
        resources_.getLogger().log(LogMessage::Info, "Oversampling sample playback by %d", factor);

    // The buffer pool is sized for the largest factor, so that a load never
    // has to resize it while the audio thread uses it
    instrument.oversampling = factor;
}

bool Synth::loadScalaFile(const fs::path& path)
{
    Impl& impl = *impl_;
    return impl.resources_.getTuning().loadScalaFile(path);
}

bool Synth::loadScalaString(const std::string& text)
{
    Impl& impl = *impl_;
    return impl.resources_.getTuning().loadScalaString(text);
}

bool Synth::loadKbmFile(const fs::path& path)
{
    Impl& impl = *impl_;
    return impl.resources_.getTuning().loadKbmFile(path);
}

bool Synth::loadKbmString(const std::string& text)
{
    Impl& impl = *impl_;
    return impl.resources_.getTuning().loadKbmString(text);
}

void Synth::setScalaRootKey(int rootKey)
{
    Impl& impl = *impl_;
    impl.resources_.getTuning().setScalaRootKey(rootKey);
}

int Synth::getScalaRootKey() const
{
    Impl& impl = *impl_;
    return impl.resources_.getTuning().getScalaRootKey();
}

void Synth::setTuningFrequency(float frequency)
{
    Impl& impl = *impl_;
    impl.resources_.getTuning().setTuningFrequency(frequency);
}

float Synth::getTuningFrequency() const
{
    Impl& impl = *impl_;
    return impl.resources_.getTuning().getTuningFrequency();
}

void Synth::loadStretchTuningByRatio(float ratio)
{
    Impl& impl = *impl_;
    SFIZZ_CHECK(ratio >= 0.0f && ratio <= 1.0f);
    ratio = clamp(ratio, 0.0f, 1.0f);

    absl::optional<StretchTuning>& stretch = impl.resources_.getStretch();
    if (ratio > 0.0f)
        stretch = StretchTuning::createRailsbackFromRatio(ratio);
    else
        stretch.reset();
}

int Synth::getNumActiveVoices() const noexcept
{
    Impl& impl = *impl_;

    return impl.getNumActiveVoices();
}

std::vector<const Voice*> Synth::getActiveVoices() const noexcept
{
    Impl& impl = *impl_;
    std::vector<const Voice*> voices;
    impl.forEachInstrument([&](Instrument& instrument) {
        const auto instrumentVoices = instrument.voiceManager.getActiveVoices();
        voices.insert(voices.end(), instrumentVoices.begin(), instrumentVoices.end());
    });
    return voices;
}

void Synth::setSamplesPerBlock(int samplesPerBlock) noexcept
{
    Impl& impl = *impl_;
    ASSERT(samplesPerBlock <= config::maxBlockSize);

    std::lock_guard<std::mutex> lock { impl.audioSettingsMutex_ };
    impl.samplesPerBlock_ = samplesPerBlock;
    impl.resetInstruments();

    impl.resources_.setSamplesPerBlock(samplesPerBlock);
    impl.instrument_->setSamplesPerBlock(samplesPerBlock);
}

int Synth::getSamplesPerBlock() const noexcept
{
    Impl& impl = *impl_;
    return impl.samplesPerBlock_;
}

void Synth::setSampleRate(float sampleRate) noexcept
{
    Impl& impl = *impl_;

    std::lock_guard<std::mutex> lock { impl.audioSettingsMutex_ };
    impl.sampleRate_ = sampleRate;
    impl.resetInstruments();

    impl.resources_.setSampleRate(sampleRate);
    impl.instrument_->setSampleRate(sampleRate);
    impl.updateOversampling(*impl.instrument_);
}

void Synth::renderBlock(AudioSpan<float> buffer) noexcept
{
    Impl& impl = *impl_;
    ScopedFTZ ftz;
    impl.adoptPendingInstrument();
    auto& callbackBreakdown = impl.callbackBreakdown_;
    impl.resetCallbackBreakdown();
    callbackBreakdown.dispatch = impl.dispatchDuration_;
    impl.dispatchDuration_ = 0.0;

    { // Silence buffer
        ScopedTiming logger { callbackBreakdown.renderMethod };
        buffer.fill(0.0f);
    }

    const size_t numFrames = buffer.getNumFrames();
    if (numFrames < 1) {
        CHECKFALSE;
        return;
    }

    const SynthConfig& synthConfig = impl.resources_.getSynthConfig();
    FilePool& filePool = impl.resources_.getFilePool();
    BufferPool& bufferPool = impl.resources_.getBufferPool();

    if (synthConfig.freeWheeling) {
        // The files stay loaded until the synth runs live again, then the
        // background garbage thread frees the idle ones.
        filePool.waitForBackgroundLoading();
    }

    auto tempSpan = bufferPool.getStereoBuffer(numFrames);
    auto tempMixSpan = bufferPool.getStereoBuffer(numFrames);
    if (!tempSpan || !tempMixSpan) {
        impl.resources_.getLogger().log(LogMessage::Warning, "Could not get a temporary buffer; exiting callback");
        return;
    }

    BeatClock& bc = impl.resources_.getBeatClock();
    bc.beginCycle(numFrames);

    MidiState& midiState = impl.resources_.getMidiState();

    const bool resetSmoothers = impl.playheadMoved_ && bc.isPlaying();
    if (resetSmoothers) {
        midiState.flushEvents();
        impl.forEachRetiringInstrument([](Instrument& retiring) { retiring.finishHeldCCRamps(); });
        impl.playheadMoved_ = false;
    }

    impl.forEachInstrumentWithCCs([&](Instrument& instrument) {
        if (resetSmoothers)
            instrument.resetSmoothers();

        const bool silent = impl.renderInstrument(instrument, buffer, *tempSpan, *tempMixSpan);
        if (instrument.retirement.playingOut)
            instrument.updateRetirement(silent, static_cast<int>(numFrames), synthConfig);
    });

    // Apply the master volume
    buffer.applyGain(db2mag(impl.volume_));

    // Process the metronome (debugging tool for host time info)
    constexpr bool metronomeEnabled = false;
    if (metronomeEnabled) {
        Metronome& metro = impl.resources_.getMetronome();
        metro.processAdding(
            bc.getRunningBeatNumber().data(), bc.getRunningBeatsPerBar().data(),
            buffer.getChannel(0), buffer.getChannel(1), numFrames);
    }

    // Advance the clock to the end of cycle
    bc.endCycle();

    // Update sets of changed CCs
    impl.changedCCsLastCycle_ = impl.changedCCsThisCycle_;
    impl.changedCCsThisCycle_.clear();

    { // Clear events and advance midi time
        ScopedTiming logger { impl.callbackBreakdown_.dispatch, ScopedTiming::Operation::addToDuration };
        midiState.advanceTime(buffer.getNumFrames());
        impl.forEachRetiringInstrument([numFrames](Instrument& retiring) {
            retiring.flushHeldCCs(static_cast<int>(numFrames));
        });
    }

    impl.handBackEndedInstruments();

    ASSERT(!hasNanInf(buffer.getConstSpan(0)));
    ASSERT(!hasNanInf(buffer.getConstSpan(1)));
    SFIZZ_CHECK(isReasonableAudio(buffer.getConstSpan(0)));
    SFIZZ_CHECK(isReasonableAudio(buffer.getConstSpan(1)));
}

bool Synth::Impl::renderInstrument(Instrument& instrument, AudioSpan<float> buffer,
    AudioSpan<float> tempSpan, AudioSpan<float> tempMixSpan) noexcept
{
    const size_t numFrames = buffer.getNumFrames();
    instrument.beginCycle(static_cast<unsigned>(numFrames));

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

            ModulationSet& modulations = *voice.getLayer()->modulations;
            instrument.beginModulations(modulations, static_cast<unsigned>(numFrames));
            ModMatrix& mm = modulations.modMatrix;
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
        for (int i = 0; i < instrument.regions->numOutputs; ++i) {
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
    instrument.endCycle();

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
    Impl& impl = *impl_;
    impl.adoptPendingInstrument();
    ScopedTiming logger { impl.dispatchDuration_, ScopedTiming::Operation::addToDuration };

    if (!impl.instrument_->hasActiveKeyswitch(noteNumber))
        impl.resources_.getMidiState().noteOnEvent(delay, noteNumber, normalizedVelocity);

    impl.noteOnDispatch(delay, noteNumber, normalizedVelocity);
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
    Impl& impl = *impl_;
    impl.adoptPendingInstrument();
    ScopedTiming logger { impl.dispatchDuration_, ScopedTiming::Operation::addToDuration };

    // FIXME: Some keyboards (e.g. Casio PX5S) can send a real note-off velocity. In this case, do we have a
    // way in sfz to specify that a release trigger should NOT use the note-on velocity?
    // auto replacedVelocity = (velocity == 0 ? getNoteVelocity(noteNumber) : velocity);
    MidiState& midiState = impl.resources_.getMidiState();

    // A keyswitch note was not recorded as pressed. Check the key state
    // rather than the keyswitches, which may have changed with a load
    // since the key went down.
    if (midiState.isNotePressed(noteNumber))
        midiState.noteOffEvent(delay, noteNumber, normalizedVelocity);

    const auto replacedVelocity = midiState.getNoteVelocity(noteNumber);

    // The voices of the replaced instruments get their note-offs too
    impl.forEachActiveVoice([&](Voice& voice) {
        voice.registerNoteOff(delay, noteNumber, replacedVelocity);
    });

    impl.noteOffDispatch(delay, noteNumber, replacedVelocity);
}

void Synth::Impl::startVoice(Layer* layer, int delay, const TriggerEvent& triggerEvent, SisterVoiceRingBuilder& ring) noexcept
{
    const Region& region = layer->getRegion();

    if (!instrument_->voiceManager.checkPolyphony(&region, delay, triggerEvent))
        return;

    Voice* selectedVoice = instrument_->voiceManager.findFreeVoice();
    if (selectedVoice == nullptr)
        return;

    selectedVoice->reset();
    if (selectedVoice->startVoice(*instrument_, *layer, delay, triggerEvent)) {
        ring.addVoiceToRing(selectedVoice);
    } else {
        // Clean up immediately, so the main render loop doesn't try to process it (and it's also available again)
        selectedVoice->reset();
    }
}

void Synth::Impl::checkOffGroups(const Region* region, int delay, int number, bool chokedByCC)
{
    instrument_->forEachActiveVoice([&](Voice& voice) {
        if (voice.checkOffGroup(region, delay, number)) {
            const TriggerEvent& event = voice.getTriggerEvent();
            if (event.type == TriggerEventType::NoteOn && !chokedByCC)
                noteOffDispatch(delay, event.number, event.value);
        }
    });
}

void Synth::Impl::noteOffDispatch(int delay, int noteNumber, float velocity) noexcept
{
    const auto randValue = randNoteDistribution_(Random::randomGenerator);
    SisterVoiceRingBuilder ring;
    MidiState& midiState = resources_.getMidiState();
    const TriggerEvent triggerEvent { TriggerEventType::NoteOff, noteNumber, velocity };

    constexpr int noteOffExtendedCCs[] { ExtendedCCs::noteOffVelocity, ExtendedCCs::keyboardNoteNumber, ExtendedCCs::unipolarRandom, ExtendedCCs::bipolarRandom };
    for (int cc : noteOffExtendedCCs) {
        for (Layer* layer : instrument_->activationLists.cc[cc]) {
            layer->updateCCState(cc, midiState.getCCValue(cc));
        }
    }

    for (Layer* layer : instrument_->activationLists.upKeyswitch[noteNumber]) {
        layer->keySwitched_ = true;
    }

    for (Layer* layer : instrument_->activationLists.downKeyswitch[noteNumber]) {
        layer->keySwitched_ = false;
    }

    if (resources_.getTuning().isKeyMapped(noteNumber)) {
        for (Layer* layer : instrument_->activationLists.note[noteNumber]) {
            const Region& region = layer->getRegion();
            if (layer->registerNoteOff(noteNumber, velocity, randValue)) {
                if (region.trigger == Trigger::release && !region.rtDead && !instrument_->voiceManager.playingAttackVoice(&region))
                    continue;

                if (region.useTimerRange && !instrument_->voiceManager.withinValidTimerRange(&region, midiState.getInternalClock() + delay, sampleRate_))
                    continue;

                checkOffGroups(&region, delay, noteNumber);
                startVoice(layer, delay, triggerEvent, ring);
            }
        }
    }
}

void Synth::Impl::noteOnDispatch(int delay, int noteNumber, float velocity) noexcept
{
    const auto randValue = randNoteDistribution_(Random::randomGenerator);
    SisterVoiceRingBuilder ring;
    MidiState& midiState = resources_.getMidiState();

    if (instrument_->hasActiveKeyswitch(noteNumber)) {
        if (!instrument_->currentSwitch || *instrument_->currentSwitch != noteNumber) {
            if (instrument_->currentSwitch) {
                for (Layer* layer : instrument_->activationLists.lastKeyswitch[*instrument_->currentSwitch]) {
                    layer->keySwitched_ = false;
                }
            }
            instrument_->currentSwitch = noteNumber;
            resources_.getLogger().send(delay, LogMessage::Keyswitch, static_cast<int32_t>(noteNumber));
        }
    }

    for (Layer* layer : instrument_->activationLists.lastKeyswitch[noteNumber]) {
        layer->keySwitched_ = true;
    }

    for (Layer* layer : instrument_->activationLists.upKeyswitch[noteNumber]) {
        layer->keySwitched_ = false;
    }

    for (Layer* layer : instrument_->activationLists.downKeyswitch[noteNumber]) {
        layer->keySwitched_ = true;
    }

    constexpr int noteOnExtendedCCs[] { ExtendedCCs::noteOnVelocity, ExtendedCCs::keyboardNoteNumber, ExtendedCCs::keyboardNoteGate, ExtendedCCs::unipolarRandom, ExtendedCCs::bipolarRandom, ExtendedCCs::alternate, AriaExtendedCCs::keydelta, AriaExtendedCCs::absoluteKeydelta };
    for (int cc : noteOnExtendedCCs) {
        for (Layer* layer : instrument_->activationLists.cc[cc]) {
            layer->updateCCState(cc, midiState.getCCValue(cc));
        }
    }

    if (resources_.getTuning().isKeyMapped(noteNumber)) {
        for (Layer* layer : instrument_->activationLists.note[noteNumber]) {
            if (layer->registerNoteOn(noteNumber, velocity, randValue)) {
                const Region& region = layer->getRegion();
                if (region.useTimerRange && !instrument_->voiceManager.withinValidTimerRange(&region, midiState.getInternalClock() + delay, sampleRate_))
                    continue;

                checkOffGroups(&region, delay, noteNumber);
                TriggerEvent triggerEvent { TriggerEventType::NoteOn, noteNumber, velocity };
                startVoice(layer, delay, triggerEvent, ring);
            }
        }
    }

    for (Layer* layer : instrument_->activationLists.previousKeyswitch) {
        const Region& region = layer->getRegion();
        layer->previousKeySwitched_ = (region.previousKeyswitch == noteNumber);
    }
}

void Synth::Impl::startDelayedSustainReleases(Layer* layer, int delay, SisterVoiceRingBuilder& ring) noexcept
{
    const Region& region = layer->getRegion();
    const MidiState& midiState = resources_.getMidiState();

    if ((!region.rtDead && !instrument_->voiceManager.playingAttackVoice(&region))
        || (region.useTimerRange && !instrument_->voiceManager.withinValidTimerRange(&region, midiState.getInternalClock() + delay, sampleRate_))) {
        layer->delayedSustainReleases_.clear();
        return;
    }

    for (auto& note: layer->delayedSustainReleases_) {
        const TriggerEvent noteOffEvent { TriggerEventType::NoteOff, note.first, note.second };
        startVoice(layer, delay, noteOffEvent, ring);
    }

    layer->delayedSustainReleases_.clear();
}

void Synth::Impl::startDelayedSostenutoReleases(Layer* layer, int delay, SisterVoiceRingBuilder& ring) noexcept
{
    const Region& region = layer->getRegion();
    const MidiState& midiState = resources_.getMidiState();

    if ((!region.rtDead && !instrument_->voiceManager.playingAttackVoice(&region))
        || (region.useTimerRange && !instrument_->voiceManager.withinValidTimerRange(&region, midiState.getInternalClock() + delay, sampleRate_))) {
        layer->delayedSostenutoReleases_.clear();
        return;
    }

    for (auto& note: layer->delayedSostenutoReleases_) {
        const TriggerEvent noteOffEvent { TriggerEventType::NoteOff, note.first, note.second };
        startVoice(layer, delay, noteOffEvent, ring);
    }
    layer->delayedSostenutoReleases_.clear();
}

void Synth::cc(int delay, int ccNumber, int ccValue) noexcept
{
    const auto normalizedCC = normalizeCC(ccValue);
    hdcc(delay, ccNumber, normalizedCC);
}

void Synth::Impl::ccDispatch(int delay, int ccNumber, float value, int extendedArg) noexcept
{
    SisterVoiceRingBuilder ring;
    TriggerEvent triggerEvent { TriggerEventType::CC, ccNumber, value };
    const auto randValue = randNoteDistribution_(Random::randomGenerator);
    MidiState& midiState = resources_.getMidiState();
    for (Layer* layer : instrument_->activationLists.cc[ccNumber]) {
        const Region& region = layer->getRegion();

        if (region.checkSustain && ccNumber == region.sustainCC && value < region.sustainThreshold)
            startDelayedSustainReleases(layer, delay, ring);

        if (region.checkSostenuto && ccNumber == region.sostenutoCC && value < region.sostenutoThreshold) {
            if (layer->sustainPressed_) {
                for (const auto& v: layer->delayedSostenutoReleases_)
                    layer->delaySustainRelease(v.first, v.second);

                layer->delayedSostenutoReleases_.clear();
            } else {
                startDelayedSostenutoReleases(layer, delay, ring);
            }
        }

        if (layer->registerCC(ccNumber, value, randValue, extendedArg)) {
            if (region.useTimerRange && ! instrument_->voiceManager.withinValidTimerRange(&region, midiState.getInternalClock() + delay, sampleRate_))
                continue;

            checkOffGroups(&region, delay, ccNumber, true);
            startVoice(layer, delay, triggerEvent, ring);
        }
    }
}

void Synth::hdcc(int delay, int ccNumber, float normValue) noexcept
{
    Impl& impl = *impl_;
    impl.adoptPendingInstrument();
    impl.performHdcc(delay, ccNumber, normValue, true);
}

void Synth::automateHdcc(int delay, int ccNumber, float normValue) noexcept
{
    Impl& impl = *impl_;
    impl.adoptPendingInstrument();
    impl.performHdcc(delay, ccNumber, normValue, false);
}

void Synth::Impl::performHdcc(int delay, int ccNumber, float normValue, bool asMidi, int extendedArg) noexcept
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

    ccDispatch(delay, ccNumber, normValue, extendedArg);

    midiState.ccEvent(delay, ccNumber, normValue);
    forEachRetiringInstrument([&](Instrument& retiring) {
        retiring.releaseHeldCC(midiState, delay, ccNumber, normValue);
    });
}

float Synth::getHdcc(int ccNumber)
{
    ASSERT(ccNumber >= 0);
    ASSERT(ccNumber < config::numCCs);
    Impl& impl = *impl_;
    return impl.resources_.getMidiState().getCCValue(ccNumber);
}

float Synth::getDefaultHdcc(int ccNumber)
{
    ASSERT(ccNumber >= 0);
    ASSERT(ccNumber < config::numCCs);
    Impl& impl = *impl_;
    return impl.controlInstrument().defaultCCValues[ccNumber];
}

void Synth::pitchWheel(int delay, int pitch) noexcept
{
    const float normalizedPitch = normalizeBend(float(pitch));
    hdPitchWheel(delay, normalizedPitch);
}

void Synth::hdPitchWheel(int delay, float normalizedPitch) noexcept
{
    Impl& impl = *impl_;
    impl.adoptPendingInstrument();

    ScopedTiming logger { impl.dispatchDuration_, ScopedTiming::Operation::addToDuration };
    impl.resources_.getMidiState().pitchBendEvent(delay, normalizedPitch);

    for (Layer* layer : impl.instrument_->regions->layers) {
        if (layer != nullptr)
            layer->registerPitchWheel(normalizedPitch);
    }

    impl.forEachActiveVoice([&](Voice& voice) {
        voice.registerPitchWheel(delay, normalizedPitch);
    });

    impl.performHdcc(delay, ExtendedCCs::pitchBend, normalizedPitch, false);
}

void Synth::programChange(int delay, int program) noexcept
{
    Impl& impl = *impl_;
    impl.adoptPendingInstrument();
    impl.resources_.getMidiState().programChangeEvent(delay, program);
    for (Layer* layer : impl.instrument_->regions->layers) {
        if (layer != nullptr)
            layer->registerProgramChange(program);
    }
}


void Synth::channelAftertouch(int delay, int aftertouch) noexcept
{
    const float normalizedAftertouch = normalize7Bits(aftertouch);
    hdChannelAftertouch(delay, normalizedAftertouch);
}

void Synth::hdChannelAftertouch(int delay, float normAftertouch) noexcept
{
    Impl& impl = *impl_;
    impl.adoptPendingInstrument();
    ScopedTiming logger { impl.dispatchDuration_, ScopedTiming::Operation::addToDuration };

    impl.resources_.getMidiState().channelAftertouchEvent(delay, normAftertouch);

    for (Layer* layer : impl.instrument_->regions->layers) {
        if (layer != nullptr)
            layer->registerAftertouch(normAftertouch);
    }

    impl.forEachActiveVoice([&](Voice& voice) {
        voice.registerAftertouch(delay, normAftertouch);
    });

    impl.performHdcc(delay, ExtendedCCs::channelAftertouch, normAftertouch, false);
}

void Synth::polyAftertouch(int delay, int noteNumber, int aftertouch) noexcept
{
    const float normalizedAftertouch = normalize7Bits(aftertouch);
    hdPolyAftertouch(delay, noteNumber, normalizedAftertouch);
}

void Synth::hdPolyAftertouch(int delay, int noteNumber, float normAftertouch) noexcept
{
    Impl& impl = *impl_;
    impl.adoptPendingInstrument();
    ScopedTiming logger { impl.dispatchDuration_, ScopedTiming::Operation::addToDuration };

    impl.resources_.getMidiState().polyAftertouchEvent(delay, noteNumber, normAftertouch);

    impl.forEachActiveVoice([&](Voice& voice) {
        voice.registerPolyAftertouch(delay, noteNumber, normAftertouch);
    });

    impl.performHdcc(delay, ExtendedCCs::polyphonicAftertouch, normAftertouch, false, noteNumber);
}

void Synth::tempo(int delay, float secondsPerBeat) noexcept
{
    Impl& impl = *impl_;
    impl.adoptPendingInstrument();
    ScopedTiming logger { impl.dispatchDuration_, ScopedTiming::Operation::addToDuration };

    impl.resources_.getBeatClock().setTempo(delay, secondsPerBeat);
}

void Synth::bpmTempo(int delay, float beatsPerMinute) noexcept
{
    // TODO make this the main tempo function and remove the deprecated other one
    return tempo(delay, 60 / beatsPerMinute);
}

void Synth::timeSignature(int delay, int beatsPerBar, int beatUnit)
{
    Impl& impl = *impl_;
    impl.adoptPendingInstrument();
    ScopedTiming logger { impl.dispatchDuration_, ScopedTiming::Operation::addToDuration };

    impl.resources_.getBeatClock().setTimeSignature(delay, TimeSignature(beatsPerBar, beatUnit));
}

void Synth::timePosition(int delay, int bar, double barBeat)
{
    Impl& impl = *impl_;
    impl.adoptPendingInstrument();
    ScopedTiming logger { impl.dispatchDuration_, ScopedTiming::Operation::addToDuration };

    BeatClock& beatClock = impl.resources_.getBeatClock();

    const auto newPosition = BBT(bar, barBeat);
    const auto newBeatPosition = newPosition.toBeats(beatClock.getTimeSignature());
    const auto currentBeatPosition = beatClock.getLastBeatPosition();
    const auto positionDifference = std::abs(newBeatPosition - currentBeatPosition);
    const auto threshold = config::playheadMovedFrames * beatClock.getBeatsPerFrame();

    if (positionDifference > threshold)
        impl.playheadMoved_ = true;

    beatClock.setTimePosition(delay, newPosition);
}

void Synth::playbackState(int delay, int playbackState)
{
    Impl& impl = *impl_;
    impl.adoptPendingInstrument();
    ScopedTiming logger { impl.dispatchDuration_, ScopedTiming::Operation::addToDuration };

    impl.resources_.getBeatClock().setPlaying(delay, playbackState == 1);
}

int Synth::getNumRegions() const noexcept
{
    Impl& impl = *impl_;
    return static_cast<int>(impl.controlInstrument().layers.size());
}

int Synth::getNumGroups() const noexcept
{
    Impl& impl = *impl_;
    return impl.controlInstrument().controlRegions.numGroups;
}

int Synth::getNumMasters() const noexcept
{
    Impl& impl = *impl_;
    return impl.controlInstrument().controlRegions.numMasters;
}

int Synth::getNumCurves() const noexcept
{
    Impl& impl = *impl_;
    return static_cast<int>(impl.controlInstrument().curves.getNumCurves());
}

const Layer* Synth::getLayerView(int idx) const noexcept
{
    Impl& impl = *impl_;
    const Instrument& instrument = impl.controlInstrument();
    return (size_t)idx < instrument.layers.size() ? instrument.layers[idx].get() : nullptr;
}

const Region* Synth::getRegionView(int idx) const noexcept
{
    const Layer* layer = getLayerView(idx);
    return layer ? &layer->getRegion() : nullptr;
}

const EffectBus* Synth::getEffectBusView(int idx, int output) const noexcept
{
    Impl& impl = *impl_;
    const Instrument& instrument = impl.controlInstrument();
    return (size_t)idx < instrument.effectBuses[output].size() ? instrument.effectBuses[output][idx].get() : nullptr;
}

const RegionSet* Synth::getRegionSetView(int idx) const noexcept
{
    Impl& impl = *impl_;
    const Instrument& instrument = impl.controlInstrument();
    return (size_t)idx < instrument.sets.size() ? instrument.sets[idx].get() : nullptr;
}

const PolyphonyGroup* Synth::getPolyphonyGroupView(int idx) const noexcept
{
    Impl& impl = *impl_;
    return impl.controlInstrument().voiceManager.getPolyphonyGroupView(idx);
}

Layer* Synth::getLayerById(NumericId<Region> id) noexcept
{
    Impl& impl = *impl_;
    return impl.controlInstrument().getLayerById(id);
}

const Region* Synth::getRegionById(NumericId<Region> id) const noexcept
{
    Layer* layer = const_cast<Synth*>(this)->getLayerById(id);
    return layer ? &layer->getRegion() : nullptr;
}

const Voice* Synth::getVoiceView(int idx) const noexcept
{
    Impl& impl = *impl_;
    const int numVoices = std::min(impl.instrument_->voiceManager.getNumRequiredVoices(), getNumVoiceSlots());
    return idx < numVoices ? &impl.instrument_->voiceManager[idx] : nullptr;
}

bool Synth::getReleaseVoicesYield() const noexcept
{
    const Impl& impl = *impl_;
    return impl.controlInstrument().voiceManager.getReleaseVoicesYield();
}

int Synth::getNumVoiceSlots() const noexcept
{
    const Impl& impl = *impl_;
    return static_cast<int>(impl.instrument_->voiceManager.cend() - impl.instrument_->voiceManager.cbegin());
}

const Voice* Synth::getVoiceSlotView(int slot) const noexcept
{
    const Impl& impl = *impl_;
    return slot >= 0 && slot < getNumVoiceSlots() ? &impl.instrument_->voiceManager[static_cast<size_t>(slot)] : nullptr;
}

int Synth::nextActiveVoiceSlot(int slot) const noexcept
{
    return impl_->instrument_->voiceManager.nextActiveSlot(slot);
}

unsigned Synth::getNumPolyphonyGroups() const noexcept
{
    Impl& impl = *impl_;
    return impl.controlInstrument().voiceManager.getNumPolyphonyGroups();
}

const std::vector<std::string>& Synth::getUnknownOpcodes() const noexcept
{
    Impl& impl = *impl_;
    return impl.controlInstrument().unknownOpcodes;
}
size_t Synth::getNumPreloadedSamples() const noexcept
{
    Impl& impl = *impl_;
    return impl.controlInstrument().controlRegions.numPreloadedSamples;
}

int Synth::getSampleQuality(ProcessMode mode)
{
    Impl& impl = *impl_;
    SynthConfig& synthConfig = impl.resources_.getSynthConfig();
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
    Impl& impl = *impl_;
    quality = clamp(quality, 0, 10);
    SynthConfig& synthConfig = impl.resources_.getSynthConfig();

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
    Impl& impl = *impl_;
    SynthConfig& synthConfig = impl.resources_.getSynthConfig();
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
    Impl& impl = *impl_;
    quality = clamp(quality, 0, 3);
    SynthConfig& synthConfig = impl.resources_.getSynthConfig();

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
    Impl& impl = *impl_;
    // The audio thread applies it at its next call
    impl.hostSustainCancelsRelease_.store(value, std::memory_order_relaxed);
    impl.hostSettingsChanged_.fetch_or(Impl::kSustainCancelsReleaseChanged, std::memory_order_release);
}

void Synth::setLegacyLevels(bool value)
{
    // The audio thread applies it at its next call, and the next load
    // reads it
    Impl& impl = *impl_;
    impl.legacyLevels_.store(value, std::memory_order_relaxed);
    impl.hostSettingsChanged_.fetch_or(Impl::kLegacyLevelsChanged, std::memory_order_release);
}

bool Synth::getLegacyLevels() const noexcept
{
    return impl_->legacyLevels_.load(std::memory_order_relaxed);
}

void Synth::setMinimumNoteDuration(float duration) noexcept
{
    impl_->resources_.getSynthConfig().minimumNoteDuration =
        Default::minimumNoteDuration.bounds.clamp(duration);
}

float Synth::getMinimumNoteDuration() const noexcept
{
    return impl_->resources_.getSynthConfig().minimumNoteDuration;
}

float Synth::getVolume() const noexcept
{
    Impl& impl = *impl_;
    return impl.volume_;
}
void Synth::setVolume(float volume) noexcept
{
    Impl& impl = *impl_;
    impl.volume_ = Default::volume.bounds.clamp(volume);
}

int Synth::getNumVoices() const noexcept
{
    Impl& impl = *impl_;
    return impl.numVoices_;
}

void Synth::setNumVoices(int numVoices) noexcept
{
    ASSERT(numVoices > 0);
    Impl& impl = *impl_;

    // fast path
    if (numVoices == impl.numVoices_)
        return;

    // Runs on the control thread while the audio thread may render: the new
    // voices are made here, and the audio thread adds them to the instrument
    // it plays. The voices that play stay as they are.
    impl.freeReplacedInstruments();
    impl.numVoices_ = numVoices;

    // The host must not change the sample rate or the block size after the new
    // voices get them from the instrument and before they are published, or
    // these voices would keep the previous values
    std::lock_guard<std::mutex> lock { impl.audioSettingsMutex_ };
    std::unique_ptr<Impl::InstrumentUpdate> update = impl.startUpdate();
    update->numVoices = numVoices;

    // After a lower polyphony, the instrument still has all its voices
    const int numSlots = VoiceManager::getNumSlots(numVoices);
    if (numSlots > impl.controlVoiceSlots_) {
        std::vector<Voice> voices = impl.controlInstrument().makeVoices(
            impl.resources_, impl.controlVoiceSlots_, numSlots);
        update->voices.insert(update->voices.end(),
            std::make_move_iterator(voices.begin()), std::make_move_iterator(voices.end()));
        impl.controlVoiceSlots_ = numSlots;
    }

    impl.updateHandoff_.publish(std::move(update));
}

void Synth::Impl::resetCallbackBreakdown()
{
    callbackBreakdown_ = CallbackBreakdown();
}

void Synth::setPreloadSize(uint32_t preloadSize) noexcept
{
    Impl& impl = *impl_;
    if (preloadSize == impl.preloadSize_)
        return;

    // Runs on the control thread while the audio thread may render: the
    // samples are loaded here, and the audio thread hands them to the regions
    // of the instrument it plays. The voices that play keep the data they have.
    impl.freeReplacedInstruments();
    const bool shrinking = preloadSize < impl.preloadSize_;
    impl.preloadSize_ = preloadSize;

    Instrument& instrument = impl.controlInstrument();
    if (instrument.ramBased || instrument.preloads.empty())
        return;

    FilePool& filePool = impl.resources_.getFilePool();
    FileLoader loader {
        filePool,
        instrument.rootDirectory,
        preloadSize,
        instrument.ramBased,
        instrument.embeddedSamples,
        &impl.resources_.getLogger()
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
    std::lock_guard<std::mutex> lock { impl.audioSettingsMutex_ };
    std::unique_ptr<Impl::InstrumentUpdate> update = impl.startUpdate();
    update->samples.clear();
    for (const Instrument::Preload& preload : instrument.preloads) {
        for (Region* region : preload.regions)
            update->samples.emplace_back(region, preload.data);
    }

    // The pool takes its references first, so that the audio thread never
    // drops the last one
    for (FileDataPtr& data : replaced)
        filePool.releaseWhenUnused(std::move(data));

    impl.updateHandoff_.publish(std::move(update));
}

uint32_t Synth::getPreloadSize() const noexcept
{
    Impl& impl = *impl_;
    return impl.preloadSize_;
}

void Synth::enableFreeWheeling() noexcept
{
    Impl& impl = *impl_;
    if (impl.resources_.setFreeWheeling(true))
        impl.resources_.getLogger().log(LogMessage::Debug, "Enabling freewheeling");
}
void Synth::disableFreeWheeling() noexcept
{
    Impl& impl = *impl_;
    if (impl.resources_.setFreeWheeling(false))
        impl.resources_.getLogger().log(LogMessage::Debug, "Disabling freewheeling");
}

void Synth::Impl::resetAllControllers(int delay) noexcept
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

    for (Layer* layer : instrument_->regions->layers) {
        if (layer == nullptr)
            continue;

        for (int cc = 0; cc < config::numCCs; ++cc)
            layer->updateCCState(cc, defaultCCValues[cc]);
    }
}

bool Synth::shouldReloadFile()
{
    Impl& impl = *impl_;
    return impl.sfzWatch_.hasChanged();
}

bool Synth::shouldReloadScala()
{
    Impl& impl = *impl_;
    return impl.resources_.getTuning().shouldReloadScala();
}

bool Synth::shouldReloadKbm()
{
    Impl& impl = *impl_;
    return impl.resources_.getTuning().shouldReloadKbm();
}

const Synth::CallbackBreakdown& Synth::getCallbackBreakdown() const noexcept
{
    Impl& impl = *impl_;
    return impl.callbackBreakdown_;
}


void Synth::allSoundOff() noexcept
{
    Impl& impl = *impl_;
    // Silence first, so that an instrument switch now has nothing to play out
    for (auto& voice : impl.instrument_->voiceManager)
        voice.reset();

    impl.instrument_->clearEffectBuses();
    impl.stopRetiringInstruments();
    impl.adoptPendingInstrument();
}

void Synth::addExternalDefinition(const std::string& id, const std::string& value)
{
    Impl& impl = *impl_;
    impl.parser_.addExternalDefinition(id, value);
}

void Synth::clearExternalDefinitions()
{
    Impl& impl = *impl_;
    impl.parser_.clearExternalDefinitions();
}

const BitArray<config::numCCs>& Synth::getUsedCCs() const noexcept
{
    Impl& impl = *impl_;
    return impl.controlInstrument().controlRegions.usedCCs;
}

void sfz::Synth::subscribe(absl::string_view path, Client& client)
{
    Impl& impl = *impl_;
    impl.resources_.getLogger().subscribe(path, client);
}

void sfz::Synth::unsubscribe(absl::string_view path)
{
    Impl& impl = *impl_;
    impl.resources_.getLogger().unsubscribe(path);
}

void sfz::Synth::setLogBufferingEnabled(bool enabled)
{
    Impl& impl = *impl_;
    impl.resources_.getLogger().setBufferingEnabled(enabled);
}

int sfz::Synth::pumpLog(sfizz_log_sink_t* sink, void* data)
{
    Impl& impl = *impl_;
    return impl.resources_.getLogger().pump(sink, data);
}

uint64_t sfz::Synth::droppedLogCount() const noexcept
{
    Impl& impl = *impl_;
    return impl.resources_.getLogger().droppedCount();
}

Parser& Synth::getParser() noexcept
{
    Impl& impl = *impl_;
    return impl.parser_;
}

const Parser& Synth::getParser() const noexcept
{
    Impl& impl = *impl_;
    return impl.parser_;
}

const std::vector<NoteNamePair>& Synth::getKeyLabels() const noexcept
{
    Impl& impl = *impl_;
    return impl.controlInstrument().keyLabels.entries();
}

const std::vector<CCNamePair>& Synth::getCCLabels() const noexcept
{
    Impl& impl = *impl_;
    return impl.controlInstrument().ccLabels.entries();
}

Resources& Synth::getResources() noexcept
{
    Impl& impl = *impl_;
    return impl.resources_;
}

const Resources& Synth::getResources() const noexcept
{
    Impl& impl = *impl_;
    return impl.resources_;
}

Instrument& Synth::getInstrument() noexcept
{
    Impl& impl = *impl_;
    return impl.controlInstrument();
}

const Instrument& Synth::getInstrument() const noexcept
{
    Impl& impl = *impl_;
    return impl.controlInstrument();
}

int Synth::getNumRetiringInstruments() const noexcept
{
    Impl& impl = *impl_;
    return static_cast<int>(std::count_if(impl.retiring_.begin(), impl.retiring_.end(),
        [](const Instrument* instrument) { return instrument != nullptr; }));
}

} // namespace sfz
