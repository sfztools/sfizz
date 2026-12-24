// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "SynthPrivate.h"
#include "Config.h"
#include "utility/Debug.h"
#include "utility/Macros.h"
#include "utility/U8Strings.h"
#include "modulations/ModId.h"
#include "modulations/ModKey.h"
#include "modulations/ModMatrix.h"
#include "PolyphonyGroup.h"
#include "pugixml.hpp"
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
#include "utility/XmlHelpers.h"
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
#include <random>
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
    controlInstrument_.store(instrument_);
    resetAllControllers(0);
}

Synth::Impl::~Impl()
{
    resources_.getLogger().unsubscribeAll();
    dropRetiringInstruments();
    delete pending_.exchange(nullptr);
    delete instrument_;
    freeReplacedInstruments();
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

    switch (hash(header)) {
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
        building_->numMasters++;
        break;
    case hash("group"):
        groupOpcodes_ = members;
        groupOpcodesLogged_ = false;
        newRegionSet(OpcodeScope::kOpcodeScopeGroup);
        handleGroupOpcodes(members, masterOpcodes_);
        building_->numGroups++;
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
    int regionNumber = static_cast<int>(building_->layers.size());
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

    if (lastRegion->lastKeyswitch)
        building_->lastKeyswitchLists[*lastRegion->lastKeyswitch].push_back(lastLayer);

    if (lastRegion->lastKeyswitchRange) {
        auto& range = *lastRegion->lastKeyswitchRange;
        for (uint8_t note = range.getStart(), end = range.getEnd(); note <= end; note++)
            building_->lastKeyswitchLists[note].push_back(lastLayer);
    }

    if (lastRegion->upKeyswitch)
        building_->upKeyswitchLists[*lastRegion->upKeyswitch].push_back(lastLayer);

    if (lastRegion->downKeyswitch)
        building_->downKeyswitchLists[*lastRegion->downKeyswitch].push_back(lastLayer);

    if (lastRegion->previousKeyswitch)
        building_->previousKeyswitchLists.push_back(lastLayer);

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

    // Adapt the size of the delayed releases to avoid allocating later on
    if (lastRegion->trigger == Trigger::release) {
        const auto keyLength = static_cast<unsigned>(lastRegion->keyRange.length());
        const auto size = max(config::delayedReleaseVoices, keyLength);
        lastLayer->delayedSustainReleases_.reserve(size);
        lastLayer->delayedSostenutoReleases_.reserve(size);
    }

    // Initialize status of Key switches, CC switches, etc
    lastLayer->initializeActivations();
}

void Synth::Impl::startBuilding()
{
    building_ = absl::make_unique<Instrument>(resources_, sampleRate_, samplesPerBlock_, numVoices_);
    currentSet_ = nullptr;
    globalOpcodes_.clear();
    masterOpcodes_.clear();
    groupOpcodes_.clear();
    globalOpcodesLogged_ = false;
    masterOpcodesLogged_ = false;
    groupOpcodesLogged_ = false;
    defaultPath_.clear();
    embeddedSamples_.clear();
    sfzWatch_.clear();
}

void Synth::Impl::publish(std::unique_ptr<Instrument> instrument)
{
    Instrument* published = instrument.release();
    controlInstrument_.store(published, std::memory_order_release);

    // A pending instrument that the audio thread never picked up comes back;
    // free it at the next load, in case a removeRegion() call still looks
    // at it
    stalePending_.reset(pending_.exchange(published, std::memory_order_acq_rel));
}

void Synth::Impl::freeReplacedInstruments()
{
    Instrument* instrument = nullptr;
    while (toFree_.try_pop(instrument))
        delete instrument;
}

bool Synth::Impl::adoptPendingInstrument() noexcept
{
    if (pending_.load(std::memory_order_relaxed) == nullptr)
        return false;

    Instrument* next = pending_.exchange(nullptr, std::memory_order_acq_rel);
    if (next == nullptr)
        return false;

    playOut(instrument_);
    instrument_ = next;
    activateInstrument();
    updateRetirementStatus();
    return true;
}

void Synth::Impl::playOut(Instrument* previous) noexcept
{
    const auto numSlots = static_cast<size_t>(resources_.getSynthConfig().retiringInstruments);
    if (numSlots > 0 && previous->stillSounds()) {
        for (size_t i = 0; i < numSlots && i < retiring_.size(); ++i) {
            if (retiring_[i] == nullptr) {
                previous->startRetirement();
                retiring_[i] = previous;
                return;
            }
        }

        // The control thread checks for room before a load, but the slots
        // may have filled since
        resources_.getLogger().log(LogMessage::Warning,
            "No room to let the replaced instrument play out; stopping its notes");
    }

    previous->forEachActiveVoice([](Voice& voice) { voice.reset(); });
    freeLater(previous);
}

void Synth::Impl::freeLater(Instrument* instrument) noexcept
{
    // The queue holds more instruments than can be alive at once
    const bool pushed = toFree_.try_push(instrument);
    ASSERT(pushed);
    (void)pushed;
}

void Synth::Impl::activateInstrument() noexcept
{
    Instrument& instrument = *instrument_;
    MidiState& midiState = resources_.getMidiState();
    SynthConfig& synthConfig = resources_.getSynthConfig();

    // Start from settled controllers, as a load did before it could run
    // while the audio thread plays
    resources_.clearNonState();
    midiState.flushEvents();
    changedCCsThisCycle_.clear();
    changedCCsLastCycle_.clear();
    playheadMoved_ = false;

    // Apply the file-defined set_ccN/set_hdccN values. A CC that the host set
    // keeps its value, so that the controls do not jump under the player's
    // hands, and so do the voices still playing.
    const BitArray<config::numCCs> ccsToSet = instrument.ccDefinedInFile & ~ccChangedByHost_;
    for (int cc = 0; cc < config::numCCs; ++cc) {
        if (ccsToSet.test(cc))
            midiState.ccEvent(0, cc, instrument.defaultCCValues[cc], false);
    }

    // The layers, the smoothed controllers and the effects start from the
    // current MIDI state
    instrument.controllerSource.resetSmoothers();
    const float tempo = static_cast<float>(resources_.getBeatClock().getBeatsPerSecond());
    for (const LayerPtr& layer : instrument.layers)
        layer->syncWithMidiState(tempo);

    instrument.syncEffectCCs(midiState, ccChangedByHost_);

    // A file without the hint goes back to the host's setting
    synthConfig.sustainCancelsRelease = instrument.sustainCancelsRelease.value_or(
        hostSustainCancelsRelease_.load(std::memory_order_relaxed));
    synthConfig.oversampling = instrument.oversampling;
}

void Synth::Impl::updateRetirementStatus() noexcept
{
    int playingOut = 0;
    for (Instrument*& retiring : retiring_) {
        if (retiring == nullptr)
            continue;

        if (retiring->retirement.playingOut) {
            ++playingOut;
        } else {
            freeLater(retiring);
            retiring = nullptr;
        }
    }

    numPlayingOut_.store(playingOut, std::memory_order_relaxed);
    currentSounds_.store(instrument_->stillSounds(), std::memory_order_relaxed);
}

void Synth::Impl::dropRetiringInstruments()
{
    for (Instrument*& retiring : retiring_) {
        delete retiring;
        retiring = nullptr;
    }

    numPlayingOut_.store(0, std::memory_order_relaxed);
}

void Synth::Impl::stopRetiringInstruments() noexcept
{
    for (auto& retiring : retiring_) {
        if (!retiring || !retiring->retirement.playingOut)
            continue;

        retiring->forEachActiveVoice([](Voice& voice) { voice.reset(); });
        retiring->retirement.playingOut = false;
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

    building_->addEffectBusesIfNecessary(output, sampleRate_, samplesPerBlock_);

    auto getOrCreateBus = [this, output](unsigned index) -> EffectBus& {
        return building_->getOrCreateEffectBus(output, index, sampleRate_, samplesPerBlock_);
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
    fx->setSampleRate(sampleRate_);
    fx->setSamplesPerBlock(samplesPerBlock_);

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
        embeddedSamples_.insert_or_assign(id, std::move(fileData));
}

bool Synth::Impl::loadSfz(const fs::path& path, absl::FunctionRef<void(Parser&)> parse)
{
    // Runs on the control thread while the audio thread may render: build
    // the instrument aside, then hand it over for the audio thread to switch
    // to at its next call
    freeReplacedInstruments();
    stalePending_.reset();

    // Refuse the load while the current instrument would need room to play
    // out and the host-allowed slots are full
    const int numSlots = resources_.getSynthConfig().retiringInstruments;
    if (numSlots > 0 && currentSounds_.load(std::memory_order_relaxed)
        && numPlayingOut_.load(std::memory_order_relaxed) >= numSlots) {
        resources_.getLogger().log(LogMessage::Error,
            "Loading refused: too many replaced instruments are still playing");
        return false;
    }

    std::string newPath = path.string();
    if (lastPath_ == newPath)
        resources_.getLogger().log(LogMessage::Info, "Reloading the current file");
    else
        lastPath_ = std::move(newPath);

    // The current instrument keeps its samples loaded while it plays, so
    // the new one shares the files they have in common
    startBuilding();
    parse(parser_);

    // permissive parsing for compatibility
    bool success = loaderParsesPermissively || parser_.getErrorCount() == 0;
    success = success && !building_->layers.empty();

    if (success) {
        finalizeSfzLoad();
        Logger& logger = resources_.getLogger();
        if (logger.hasSubscribers(LogMessage::Loaded)) {
            const std::string pathString = u8EncodedString(path);
            logger.send(LogMessage::Loaded, pathString.c_str(),
                static_cast<int32_t>(building_->layers.size()));
        }
    } else {
        resources_.getLogger().log(LogMessage::Error, "Loading failed");
        parser_.clear();
        // A failed load leaves an empty instrument, as before
        startBuilding();
    }

    publish(std::move(building_));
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

namespace {

uint32_t computeRegionMaxOffset(const Region& region) noexcept
{
    uint64_t sumOffsetCC = region.offset + region.offsetRandom;
    for (const auto& offsets : region.offsetCC)
        sumOffsetCC += offsets.data;

    return static_cast<uint32_t>(Default::offsetMod.bounds.clamp(sumOffsetCC));
}

} // namespace

void Synth::Impl::finalizeSfzLoad()
{
    FilePool& filePool = resources_.getFilePool();
    WavetablePool wavePool;
    wavePool.setLogger(&resources_.getLogger());

    const fs::path& rootDirectory = parser_.originalDirectory();
    FileLoader loader {
        filePool,
        rootDirectory,
        preloadSize_,
        building_->ramBased,
        std::move(embeddedSamples_),
        &resources_.getLogger()
    };

    building_->rootDirectory = rootDirectory;
    // a string representation used for OSC purposes
    building_->rootPath = u8EncodedString(rootDirectory);

    // The set_ccN values, the MIDI state the layers start from and the
    // synth-wide hints are applied when the audio thread switches to the
    // instrument (activateInstrument()), since they touch what it reads.
    building_->applyVoiceHints();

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

        // buildRegion() registered the layer in these, do not leave it dangling
        auto forget = [layer](LayerViewVector& list) {
            list.erase(std::remove(list.begin(), list.end(), layer), list.end());
        };
        for (auto& list : building_->lastKeyswitchLists)
            forget(list);
        for (auto& list : building_->upKeyswitchLists)
            forget(list);
        for (auto& list : building_->downKeyswitchLists)
            forget(list);
        forget(building_->previousKeyswitchLists);
        if (region.parent != nullptr)
            region.parent->removeRegion(&region);

        building_->layers.erase(building_->layers.begin() + currentRegionIndex);
        --currentRegionCount;
    };

    size_t maxFilters { 0 };
    size_t maxEQs { 0 };
    size_t maxLFOs { 0 };
    size_t maxFlexEGs { 0 };
    bool havePitchEG { false };
    bool haveFilterEG { false };
    bool haveAmplitudeLFO { false };
    bool havePitchLFO { false };
    bool haveFilterLFO { false };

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
                entry.maxOffset = max(entry.maxOffset, computeRegionMaxOffset(region));
        }

        ++currentRegionIndex;
    }

    // Pass 2: open and load each unique sample file once.
    for (auto& kv : filesToLoad)
        kv.second.data = loader.loadFile(kv.first, kv.second.maxOffset, kv.second.forceFull);

    // Pass 3: configure regions using the loaded FileData.
    absl::flat_hash_set<const FileData*> uniqueSamples;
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
            if (region.sampleData)
                uniqueSamples.insert(region.sampleData.get());
        }
        else if (!region.isGenerator()) {
            region.waveData = wavePool.createFileWave(loader, region.sampleId.filename());
            if (!region.waveData) {
                removeCurrentRegion();
                continue;
            }
        }

        if (region.lastKeyswitch) {
            if (building_->currentSwitch)
                layer.keySwitched_ = (*building_->currentSwitch == *region.lastKeyswitch);

            if (region.keyswitchLabel)
                building_->keyswitchLabels.set(*region.lastKeyswitch, *region.keyswitchLabel);
        }

        if (region.lastKeyswitchRange) {
            auto& range = *region.lastKeyswitchRange;
            if (building_->currentSwitch)
                layer.keySwitched_ = range.containsWithEnd(*building_->currentSwitch);

            if (region.keyswitchLabel) {
                for (uint8_t note = range.getStart(), end = range.getEnd(); note <= end; note++)
                    building_->keyswitchLabels.set(note, *region.keyswitchLabel);
            }
        }

        for (auto note = 0; note < 128; note++) {
            if (region.keyRange.containsWithEnd(note))
                building_->noteActivationLists[note].push_back(&layer);
        }

        for (int cc = 0; cc < config::numCCs; cc++) {
            if (region.ccTriggers.contains(cc)
                || region.ccConditions.contains(cc)
                || (cc == region.sustainCC && region.trigger == Trigger::release)
                || (cc == region.sostenutoCC && region.trigger == Trigger::release))
                building_->ccActivationLists[cc].push_back(&layer);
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

        maxFilters = max(maxFilters, region.filters.size());
        maxEQs = max(maxEQs, region.equalizers.size());
        maxLFOs = max(maxLFOs, region.lfos.size());
        maxFlexEGs = max(maxFlexEGs, region.flexEGs.size());
        havePitchEG = havePitchEG || region.pitchEG != absl::nullopt;
        haveFilterEG = haveFilterEG || region.filterEG != absl::nullopt;
        haveAmplitudeLFO = haveAmplitudeLFO || region.amplitudeLFO != absl::nullopt;
        havePitchLFO = havePitchLFO || region.pitchLFO != absl::nullopt;
        haveFilterLFO = haveFilterLFO || region.filterLFO != absl::nullopt;
        building_->numOutputs = max(region.output + 1, building_->numOutputs);

        ++currentRegionIndex;
    }

    building_->numPreloadedSamples = uniqueSamples.size();

    // Remove bad regions with unknown files
    if (currentRegionCount < building_->layers.size()) {
        resources_.getLogger().log(LogMessage::Debug, "Removing %zu out of %zu regions",
            building_->layers.size() - currentRegionCount, building_->layers.size());
    }
    building_->layers.resize(currentRegionCount);
    for (size_t i = 0; i < building_->layers.size(); ++i)
        building_->layers[i]->setIndex(static_cast<int>(i));

    // collect all CCs used in regions, with matrix not yet connected
    BitArray<config::numCCs> usedCCs;
    for (const LayerPtr& layerPtr : building_->layers) {
        const Region& region = layerPtr->getRegion();
        Instrument::collectUsedCCsFromRegion(usedCCs, region);
        for (const Region::Connection& connection : region.connections) {
            if (connection.sourceDepthSet && connection.source.id() == ModId::Controller)
                usedCCs.set(connection.source.parameters().cc);
        }
    }
    // connect default controllers, except if these CC are already used
    for (const LayerPtr& layerPtr : building_->layers) {
        Region& region = layerPtr->getRegion();
        constexpr unsigned defaultSmoothness = 10;
        if (!usedCCs.test(7)) {
            region.getOrCreateConnection(
                ModKey::createCC(7, 4, defaultSmoothness, 0),
                ModKey::createNXYZ(ModId::Amplitude, region.id)).sourceDepth = 1.0f;
        }
        if (!usedCCs.test(10)) {
            region.getOrCreateConnection(
                ModKey::createCC(10, 1, defaultSmoothness, 0),
                ModKey::createNXYZ(ModId::Pan, region.id)).sourceDepth = 1.0f;
        }
        if (resources_.getSynthConfig().legacyLevels && !usedCCs.test(11)) {
            region.getOrCreateConnection(
                ModKey::createCC(11, 4, defaultSmoothness, 0),
                ModKey::createNXYZ(ModId::Amplitude, region.id)).sourceDepth = 1.0f;
        }
    }

    sfzWatch_.watchAll(parser_.getIncludedFiles());

    building_->settingsPerVoice.maxFilters = maxFilters;
    building_->settingsPerVoice.maxEQs = maxEQs;
    building_->settingsPerVoice.maxLFOs = maxLFOs;
    building_->settingsPerVoice.maxFlexEGs = maxFlexEGs;
    building_->settingsPerVoice.havePitchEG = havePitchEG;
    building_->settingsPerVoice.haveFilterEG = haveFilterEG;
    building_->settingsPerVoice.haveAmplitudeLFO = haveAmplitudeLFO;
    building_->settingsPerVoice.havePitchLFO = havePitchLFO;
    building_->settingsPerVoice.haveFilterLFO = haveFilterLFO;

    updateOversampling(*building_);
    building_->applySettingsPerVoice();
    building_->addEffectBusesIfNecessary(building_->numOutputs, sampleRate_, samplesPerBlock_);
    for (const auto& outputBuses : building_->effectBuses) {
        for (const auto& bus : outputBuses)
            building_->hasEffects = building_->hasEffects || (bus && bus->numEffects() > 0);
    }
    building_->setupModMatrix(&resources_.getLogger());

    // cache the set of used CCs for future access
    building_->collectAllUsedCCs();
}

bool Synth::Impl::removeLayer(Instrument& instrument, int index, int delay) noexcept
{
    if (index < 0 || static_cast<size_t>(index) >= instrument.layers.size())
        return false;

    if (!instrument.layers[index]->markRemoved())
        return false;

    resources_.getLogger().send(delay, LogMessage::RegionRemoved, static_cast<int32_t>(index));
    return true;
}

void Synth::Impl::updateOversampling(Instrument& instrument)
{
    int factor = 1;
    while (factor < config::maxOversampling && sampleRate_ * factor < instrument.minSampleRate)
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

    impl.samplesPerBlock_ = samplesPerBlock;
    impl.adoptPendingInstrument();
    impl.dropRetiringInstruments();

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

    impl.sampleRate_ = sampleRate;
    impl.adoptPendingInstrument();
    impl.dropRetiringInstruments();

    impl.resources_.setSampleRate(sampleRate);
    impl.instrument_->setSampleRate(sampleRate);
    impl.updateOversampling(*impl.instrument_);
    impl.resources_.getSynthConfig().oversampling = impl.instrument_->oversampling;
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
        impl.playheadMoved_ = false;
    }

    impl.forEachInstrument([&](Instrument& instrument) {
        if (resetSmoothers)
            instrument.controllerSource.resetSmoothers();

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
    }

    impl.updateRetirementStatus();

    ASSERT(!hasNanInf(buffer.getConstSpan(0)));
    ASSERT(!hasNanInf(buffer.getConstSpan(1)));
    SFIZZ_CHECK(isReasonableAudio(buffer.getConstSpan(0)));
    SFIZZ_CHECK(isReasonableAudio(buffer.getConstSpan(1)));
}

bool Synth::Impl::renderInstrument(Instrument& instrument, AudioSpan<float> buffer,
    AudioSpan<float> tempSpan, AudioSpan<float> tempMixSpan) noexcept
{
    const size_t numFrames = buffer.getNumFrames();
    ModMatrix& mm = instrument.modMatrix;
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
        for (Layer* layer : instrument_->ccActivationLists[cc]) {
            if (layer->isRemoved())
                continue;

            layer->updateCCState(cc, midiState.getCCValue(cc));
        }
    }

    for (Layer* layer : instrument_->upKeyswitchLists[noteNumber]) {
        if (layer->isRemoved())
            continue;

        layer->keySwitched_ = true;
    }

    for (Layer* layer : instrument_->downKeyswitchLists[noteNumber]) {
        if (layer->isRemoved())
            continue;

        layer->keySwitched_ = false;
    }

    if (resources_.getTuning().isKeyMapped(noteNumber)) {
        for (Layer* layer : instrument_->noteActivationLists[noteNumber]) {
            if (layer->isRemoved())
                continue;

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
                for (Layer* layer : instrument_->lastKeyswitchLists[*instrument_->currentSwitch]) {
                    if (layer->isRemoved())
                        continue;

                    layer->keySwitched_ = false;
                }
            }
            instrument_->currentSwitch = noteNumber;
            resources_.getLogger().send(delay, LogMessage::Keyswitch, static_cast<int32_t>(noteNumber));
        }
    }

    for (Layer* layer : instrument_->lastKeyswitchLists[noteNumber]) {
        if (layer->isRemoved())
            continue;

        layer->keySwitched_ = true;
    }

    for (Layer* layer : instrument_->upKeyswitchLists[noteNumber]) {
        if (layer->isRemoved())
            continue;

        layer->keySwitched_ = false;
    }

    for (Layer* layer : instrument_->downKeyswitchLists[noteNumber]) {
        if (layer->isRemoved())
            continue;

        layer->keySwitched_ = true;
    }

    constexpr int noteOnExtendedCCs[] { ExtendedCCs::noteOnVelocity, ExtendedCCs::keyboardNoteNumber, ExtendedCCs::keyboardNoteGate, ExtendedCCs::unipolarRandom, ExtendedCCs::bipolarRandom, ExtendedCCs::alternate, AriaExtendedCCs::keydelta, AriaExtendedCCs::absoluteKeydelta };
    for (int cc : noteOnExtendedCCs) {
        for (Layer* layer : instrument_->ccActivationLists[cc]) {
            if (layer->isRemoved())
                continue;

            layer->updateCCState(cc, midiState.getCCValue(cc));
        }
    }

    if (resources_.getTuning().isKeyMapped(noteNumber)) {
        for (Layer* layer : instrument_->noteActivationLists[noteNumber]) {
            if (layer->isRemoved())
                continue;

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

    for (Layer* layer : instrument_->previousKeyswitchLists) {
        if (layer->isRemoved())
            continue;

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
    for (Layer* layer : instrument_->ccActivationLists[ccNumber]) {
        if (layer->isRemoved())
            continue;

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
    forEachInstrument([&](Instrument& instrument) {
        instrument.forEachActiveVoice([&](Voice& voice) {
            voice.registerCC(delay, ccNumber, normValue);
        });
        instrument.notifyEffectBusesCC(ccNumber, normValue);
    });

    ccDispatch(delay, ccNumber, normValue, extendedArg);

    midiState.ccEvent(delay, ccNumber, normValue);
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

    for (const Impl::LayerPtr& layer : impl.instrument_->layers) {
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
    for (const Impl::LayerPtr& layer : impl.instrument_->layers)
        layer->registerProgramChange(program);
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

    for (const Impl::LayerPtr& layerPtr : impl.instrument_->layers) {
        layerPtr->registerAftertouch(normAftertouch);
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
    return impl.controlInstrument().numGroups;
}

int Synth::getNumMasters() const noexcept
{
    Impl& impl = *impl_;
    return impl.controlInstrument().numMasters;
}

int Synth::getNumCurves() const noexcept
{
    Impl& impl = *impl_;
    return static_cast<int>(impl.controlInstrument().curves.getNumCurves());
}

std::string Synth::exportMidnam(absl::string_view model) const
{
    Impl& impl = *impl_;
    pugi::xml_document doc;
    absl::string_view manufacturer = config::midnamManufacturer;

    if (model.empty())
        model = config::midnamModel;

    doc.append_child(pugi::node_doctype).set_value("MIDINameDocument PUBLIC"
                                                   " \"-//MIDI Manufacturers Association//DTD MIDINameDocument 1.0//EN\""
                                                   " \"http://www.midi.org/dtds/MIDINameDocument10.dtd\"");

    pugi::xml_node root = doc.append_child("MIDINameDocument");

    root.append_child(pugi::node_comment)
        .set_value("Generated by Sfizz for the current instrument");

    root.append_child("Author");

    pugi::xml_node device = root.append_child("MasterDeviceNames");
    device.append_child("Manufacturer")
        .append_child(pugi::node_pcdata)
        .set_value(std::string(manufacturer).c_str());
    device.append_child("Model")
        .append_child(pugi::node_pcdata)
        .set_value(std::string(model).c_str());

    {
        pugi::xml_node devmode = device.append_child("CustomDeviceMode");
        devmode.append_attribute("Name").set_value("Default");

        pugi::xml_node nsas = devmode.append_child("ChannelNameSetAssignments");
        for (unsigned c = 0; c < 16; ++c) {
            pugi::xml_node nsa = nsas.append_child("ChannelNameSetAssign");
            nsa.append_attribute("Channel").set_value(std::to_string(c + 1).c_str());
            nsa.append_attribute("NameSet").set_value("Play");
        }
    }

    {
        pugi::xml_node chns = device.append_child("ChannelNameSet");
        chns.append_attribute("Name").set_value("Play");

        pugi::xml_node acs = chns.append_child("AvailableForChannels");
        for (unsigned c = 0; c < 16; ++c) {
            pugi::xml_node ac = acs.append_child("AvailableChannel");
            ac.append_attribute("Channel").set_value(std::to_string(c + 1).c_str());
            ac.append_attribute("Available").set_value("true");
        }

        chns.append_child("UsesControlNameList")
            .append_attribute("Name")
            .set_value("Controls");
        chns.append_child("UsesNoteNameList")
            .append_attribute("Name")
            .set_value("Notes");
    }

    {
        auto anonymousCCs = getUsedCCs();

        pugi::xml_node cns = device.append_child("ControlNameList");
        cns.append_attribute("Name").set_value("Controls");
        for (const auto& pair : impl.controlInstrument().ccLabels.entries()) {
            anonymousCCs.set(pair.first, false);
            if (pair.first < 128) {
                pugi::xml_node cn = cns.append_child("Control");
                cn.append_attribute("Type").set_value("7bit");
                cn.append_attribute("Number").set_value(std::to_string(pair.first).c_str());
                cn.append_attribute("Name").set_value(pair.second.c_str());
            }
        }

        for (unsigned i = 0, n = std::min<unsigned>(128, anonymousCCs.bit_size()); i < n; ++i) {
            if (anonymousCCs.test(i)) {
                pugi::xml_node cn = cns.append_child("Control");
                cn.append_attribute("Type").set_value("7bit");
                cn.append_attribute("Number").set_value(std::to_string(i).c_str());
                cn.append_attribute("Name").set_value(("Unnamed CC " + std::to_string(i)).c_str());
            }
        }
    }

    {
        pugi::xml_node nnl = device.append_child("NoteNameList");
        nnl.append_attribute("Name").set_value("Notes");
        for (const auto& pair : impl.controlInstrument().keyswitchLabels.entries()) {
            pugi::xml_node nn = nnl.append_child("Note");
            nn.append_attribute("Number").set_value(std::to_string(pair.first).c_str());
            nn.append_attribute("Name").set_value(pair.second.c_str());
        }
        for (const auto& pair : impl.controlInstrument().keyLabels.entries()) {
            pugi::xml_node nn = nnl.append_child("Note");
            nn.append_attribute("Number").set_value(std::to_string(pair.first).c_str());
            nn.append_attribute("Name").set_value(pair.second.c_str());
        }
    }

    string_xml_writer writer;
    doc.save(writer);
    return std::move(writer.str());
}

const Layer* Synth::getLayerView(int idx) const noexcept
{
    Impl& impl = *impl_;
    return (size_t)idx < impl.controlInstrument().layers.size() ? impl.controlInstrument().layers[idx].get() : nullptr;
}

const Region* Synth::getRegionView(int idx) const noexcept
{
    const Layer* layer = getLayerView(idx);
    return layer ? &layer->getRegion() : nullptr;
}

const EffectBus* Synth::getEffectBusView(int idx, int output) const noexcept
{
    Impl& impl = *impl_;
    return (size_t)idx < impl.controlInstrument().effectBuses[output].size() ? impl.controlInstrument().effectBuses[output][idx].get() : nullptr;
}

const RegionSet* Synth::getRegionSetView(int idx) const noexcept
{
    Impl& impl = *impl_;
    return (size_t)idx < impl.controlInstrument().sets.size() ? impl.controlInstrument().sets[idx].get() : nullptr;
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

bool Synth::removeRegion(int index) noexcept
{
    Impl& impl = *impl_;
    return impl.removeLayer(impl.controlInstrument(), index, 0);
}

bool Synth::isRegionRemoved(int index) const noexcept
{
    Impl& impl = *impl_;
    return index >= 0 && static_cast<size_t>(index) < impl.controlInstrument().layers.size()
        && impl.controlInstrument().layers[index]->isRemoved();
}

const Voice* Synth::getVoiceView(int idx) const noexcept
{
    Impl& impl = *impl_;
    return idx < impl.numVoices_ ? &impl.instrument_->voiceManager[idx] : nullptr;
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
    return impl.controlInstrument().numPreloadedSamples;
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
    impl.hostSustainCancelsRelease_ = value;
    impl.resources_.getSynthConfig().sustainCancelsRelease = value;
}

void Synth::setLegacyLevels(bool value)
{
    impl_->resources_.getSynthConfig().legacyLevels = value;
}

bool Synth::getLegacyLevels() const noexcept
{
    return impl_->resources_.getSynthConfig().legacyLevels;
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

    impl.numVoices_ = numVoices;
    impl.adoptPendingInstrument();
    impl.instrument_->resetVoices(impl.resources_, numVoices);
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

    impl.preloadSize_ = preloadSize;
    impl.adoptPendingInstrument();

    if (impl.instrument_->ramBased || impl.instrument_->layers.empty())
        return;

    // Reset active voices before replacing region sampleData so no active
    // FileDataHolder can reference a retired FileData.
    for (auto& voice : impl.instrument_->voiceManager)
        voice.reset();

    for (auto& set : impl.instrument_->sets)
        set->removeAllVoices();

    struct PendingReload {
        uint32_t maxOffset { 0 };
        std::vector<Region*> regions;
    };
    absl::flat_hash_map<FileId, PendingReload> filesToReload;
    for (const Impl::LayerPtr& layerPtr : impl.instrument_->layers) {
        Region& region = layerPtr->getRegion();
        if (region.isOscillator() || !region.sampleData || region.sampleData->key.path.empty())
            continue;

        auto& entry = filesToReload[region.sampleId];
        entry.maxOffset = max(entry.maxOffset, computeRegionMaxOffset(region));
        entry.regions.push_back(&region);
        // Drop the old handle before reloading so shrinking preloadSize
        // releases memory and does not reuse the larger cached buffer.
        region.sampleData.reset();
    }

    if (filesToReload.empty())
        return;

    FileLoader loader {
        impl.resources_.getFilePool(),
        impl.instrument_->rootDirectory,
        impl.preloadSize_,
        impl.instrument_->ramBased,
        {},
        &impl.resources_.getLogger()
    };

    for (auto& kv : filesToReload) {
        FileDataPtr data = loader.loadFile(kv.first, kv.second.maxOffset);
        for (Region* r : kv.second.regions)
            r->sampleData = data;
    }

    absl::flat_hash_set<const FileData*> uniqueSamples;
    for (const Impl::LayerPtr& layerPtr : impl.instrument_->layers) {
        const Region& region = layerPtr->getRegion();
        if (region.sampleData)
            uniqueSamples.insert(region.sampleData.get());
    }
    impl.instrument_->numPreloadedSamples = uniqueSamples.size();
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
    midiState.pitchBendEvent(delay, 0.0f);
    for (int cc = 0; cc < config::numCCs; ++cc)
        midiState.ccEvent(delay, cc, instrument_->defaultCCValues[cc]);

    forEachActiveVoice([&](Voice& voice) {
        voice.registerPitchWheel(delay, 0);
        for (int cc = 0; cc < config::numCCs; ++cc)
            voice.registerCC(delay, cc, instrument_->defaultCCValues[cc]);
    });

    for (const LayerPtr& layerPtr : instrument_->layers) {
        Layer& layer = *layerPtr;
        for (int cc = 0; cc < config::numCCs; ++cc)
            layer.updateCCState(cc, instrument_->defaultCCValues[cc]);
    }

    forEachInstrument([this](Instrument& instrument) {
        for (int cc = 0; cc < config::numCCs; ++cc)
            instrument.notifyEffectBusesCC(cc, instrument_->defaultCCValues[cc]);
    });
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
    for (auto& voice : impl.instrument_->voiceManager)
        voice.reset();

    impl.instrument_->clearEffectBuses();

    impl.stopRetiringInstruments();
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
    return impl.controlInstrument().usedCCs;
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
