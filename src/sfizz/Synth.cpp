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
#include <thread>
#include <absl/algorithm/container.h>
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
    initEffectBuses();
    voiceManager_.setLogger(&resources_.getLogger());
    effectFactory_.setLogger(&resources_.getLogger());
    resetVoices(config::numVoices);
    resetDefaultCCValues();
    resetAllControllers(0);

    // modulation sources
    MidiState& midiState = resources_.getMidiState();
    genController_.reset(new ControllerSource(resources_, voiceManager_));
    genLFO_.reset(new LFOSource(voiceManager_));
    genFlexEnvelope_.reset(new FlexEnvelopeSource(voiceManager_));
    genADSREnvelope_.reset(new ADSREnvelopeSource(voiceManager_));
    genChannelAftertouch_.reset(new ChannelAftertouchSource(voiceManager_, midiState));
    genPolyAftertouch_.reset(new PolyAftertouchSource(voiceManager_, midiState));
}

Synth::Impl::~Impl()
{
    freeAdditions(true);
    resources_.getLogger().unsubscribeAll();
    voiceManager_.reset();
    resources_.getFilePool().emptyFileLoadingQueues();
}

void Synth::Impl::onParseFullBlock(const std::string& header, const std::vector<Opcode>& members)
{
    const auto newRegionSet = [&](OpcodeScope level) {
        auto parent = currentSet_;
        while (parent && parent->getLevel() >= level)
            parent = parent->getParent();

        sets_.emplace_back(new RegionSet(parent, level));
        currentSet_ = sets_.back().get();
    };

    if (adding_ != nullptr) {
        switch (hash(header)) {
        case hash("global"):
        case hash("master"):
        case hash("group"):
        case hash("region"):
            break;
        default:
            resources_.getLogger().log(LogMessage::Error,
                "Regions can't be added with a <%s> header, only with <global>, <master>, <group> and <region>",
                header.c_str());
            additionRefused_ = true;
            return;
        }
    }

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
        defaultPath_ = ""; // Always reset on a new control header
        handleControlOpcodes(members);
        break;
    case hash("master"):
        masterOpcodes_ = members;
        masterOpcodesLogged_ = false;
        newRegionSet(OpcodeScope::kOpcodeScopeMaster);
        groupOpcodes_.clear();
        groupOpcodesLogged_ = false;
        handleMasterOpcodes(members);
        numMasters_++;
        break;
    case hash("group"):
        groupOpcodes_ = members;
        groupOpcodesLogged_ = false;
        newRegionSet(OpcodeScope::kOpcodeScopeGroup);
        handleGroupOpcodes(members, masterOpcodes_);
        numGroups_++;
        break;
    case hash("region"):
        buildRegion(members);
        break;
    case hash("curve"):
        resources_.getCurves().addCurveFromHeader(members);
        break;
    case hash("effect"):
        effectHeaders_.push_back(members);
        handleEffectOpcodes(members);
        break;
    case hash("sample"):
        sampleHeaders_.push_back(members);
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
    const int regionNumber = nextRegionId_++;
    MidiState& midiState = resources_.getMidiState();
    Layer* lastLayer = new Layer(regionNumber, defaultPath_, midiState);
    if (adding_ != nullptr)
        adding_->newLayers.emplace_back(lastLayer);
    else
        layers_.emplace_back(lastLayer);
    Region* lastRegion = &lastLayer->getRegion();

    //
    auto parseOpcodes = [&](const std::vector<Opcode>& opcodes, bool logWarnings) {
        for (auto& opcode : opcodes) {
            const auto unknown = absl::c_find_if(unknownOpcodes_, [&](absl::string_view sv) { return sv.compare(opcode.name) == 0; });
            if (unknown != unknownOpcodes_.end())
                continue;

            switch (lastRegion->parseOpcode(opcode)) {
            case Region::ParseResult::Ok:
                break;
            case Region::ParseResult::UnknownOpcode:
                unknownOpcodes_.emplace_back(opcode.name);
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

    if (octaveOffset_ != 0 || noteOffset_ != 0)
        lastRegion->offsetAllKeys(octaveOffset_ * 12 + noteOffset_, transposeKeyswitches_);

    if (lastRegion->defaultSwitch)
        setCurrentSwitch(*lastRegion->defaultSwitch);

    // There was a combination of group= and polyphony= on a region, so set the group polyphony
    if (lastRegion->group != Default::group && lastRegion->polyphony != config::maxVoices) {
        voiceManager_.setGroupPolyphony(lastRegion->group, lastRegion->polyphony);
    } else {
        // Just check that there are enough polyphony groups
        voiceManager_.ensureNumPolyphonyGroups(lastRegion->group);
    }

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

void Synth::Impl::ActivationLists::clear()
{
    for (auto& list : lastKeyswitch)
        list.clear();
    for (auto& list : downKeyswitch)
        list.clear();
    for (auto& list : upKeyswitch)
        list.clear();
    for (auto& list : noteActivation)
        list.clear();
    for (auto& list : ccActivation)
        list.clear();
    previousKeyswitch.clear();
}

void Synth::Impl::registerActivations(ActivationLists& lists, Layer& layer)
{
    const Region& region = layer.getRegion();

    if (region.lastKeyswitch)
        lists.lastKeyswitch[*region.lastKeyswitch].push_back(&layer);

    if (region.lastKeyswitchRange) {
        auto& range = *region.lastKeyswitchRange;
        for (uint8_t note = range.getStart(), end = range.getEnd(); note <= end; note++)
            lists.lastKeyswitch[note].push_back(&layer);
    }

    if (region.upKeyswitch)
        lists.upKeyswitch[*region.upKeyswitch].push_back(&layer);

    if (region.downKeyswitch)
        lists.downKeyswitch[*region.downKeyswitch].push_back(&layer);

    if (region.previousKeyswitch)
        lists.previousKeyswitch.push_back(&layer);

    for (auto note = 0; note < 128; note++) {
        if (region.keyRange.containsWithEnd(note))
            lists.noteActivation[note].push_back(&layer);
    }

    for (int cc = 0; cc < config::numCCs; cc++) {
        if (region.ccTriggers.contains(cc)
            || region.ccConditions.contains(cc)
            || (cc == region.sustainCC && region.trigger == Trigger::release)
            || (cc == region.sostenutoCC && region.trigger == Trigger::release))
            lists.ccActivation[cc].push_back(&layer);
    }
}

void Synth::Impl::addEffectBusesIfNecessary(uint16_t output)
{
    while (effectBuses_.size() <= output) {
        // Add output
        effectBuses_.emplace_back();
        auto& buses = effectBuses_.back();
        // Add an empty main bus on output
        buses.emplace_back(new EffectBus);
        buses[0]->setGainToMain(1.0);
        buses[0]->setSamplesPerBlock(samplesPerBlock_);
        buses[0]->setSampleRate(sampleRate_);
        buses[0]->clearInputs(samplesPerBlock_);
    }
}

void Synth::Impl::initEffectBuses()
{
    effectBuses_.clear();
    addEffectBusesIfNecessary(0);
}

void Synth::Impl::clear()
{
    FilePool& filePool = resources_.getFilePool();
    MidiState& midiState = resources_.getMidiState();

    // Clear the background queues before removing everyone
    filePool.waitForBackgroundLoading();
    freeAdditions(true);
    layerTable_.store(nullptr, std::memory_order_release);
    layerTables_.clear();

    voiceManager_.reset();
    lists_->clear();

    currentSet_ = nullptr;
    sets_.clear();
    layers_.clear();
    resources_.clearNonState();
    rootPath_.clear();
    numGroups_ = 0;
    numMasters_ = 0;
    numOutputs_ = 1;
    nextRegionId_ = 0;
    noteOffset_ = 0;
    octaveOffset_ = 0;
    transposeKeyswitches_ = Default::transposeKeyswitches;
    minSampleRate_ = Default::minSampleRate;
    resources_.getSynthConfig().selfChokeMode = SelfChokeMode::Aria;
    currentSwitch_ = absl::nullopt;
    defaultPath_ = "";
    image_ = "";
    midiState.resetNoteStates();
    midiState.flushEvents();
    filePool.setRamLoading(config::loadInRam);
    clearCCLabels();
    currentUsedCCs_.clear();
    sustainOrSostenuto_.clear();
    changedCCsThisCycle_.clear();
    changedCCsLastCycle_.clear();
    ccDefinedInFile_.clear();
    clearKeyLabels();
    clearKeyswitchLabels();
    globalOpcodes_.clear();
    masterOpcodes_.clear();
    groupOpcodes_.clear();
    globalOpcodesLogged_ = false;
    masterOpcodesLogged_ = false;
    groupOpcodesLogged_ = false;
    effectHeaders_.clear();
    sampleHeaders_.clear();
    unknownOpcodes_.clear();
    sfzWatch_.clear();
    playheadMoved_ = false;

    initEffectBuses();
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
            setCurrentSwitch(member.read(Default::key));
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
            setCurrentSwitch(member.read(Default::key));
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
            setCurrentSwitch(member.read(Default::key));
            break;
        }
    };

    for (auto& member : masterMembers)
        parseOpcode(member);

    for (auto& member : members)
        parseOpcode(member);

    if (groupIdx && maxPolyphony) {
        voiceManager_.setGroupPolyphony(*groupIdx, *maxPolyphony);
    } else if (maxPolyphony) {
        ASSERT(currentSet_ != nullptr);
        currentSet_->setPolyphonyLimit(*maxPolyphony);
    } else if (groupIdx) {
        voiceManager_.ensureNumPolyphonyGroups(*groupIdx);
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
                defineFileCC(ccNumber, value);
                if (!reloading) {
                    resources_.getMidiState().ccEvent(0, ccNumber, value, false);
                    notifyEffectBusesCC(ccNumber, value);
                }
            }
            break;
        case hash("set_hdcc&"):
            if (Default::ccNumber.bounds.containsWithEnd(member.parameters.back())) {
                const auto ccNumber = member.parameters.back();
                const auto value = member.read(Default::loNormalized);
                defineFileCC(ccNumber, value);
                if (!reloading) {
                    resources_.getMidiState().ccEvent(0, ccNumber, value, false);
                    notifyEffectBusesCC(ccNumber, value);
                }
            }
            break;
        case hash("label_cc&"):
            if (Default::ccNumber.bounds.containsWithEnd(member.parameters.back()))
                setCCLabel(member.parameters.back(), std::string(member.value));
            break;
        case hash("label_key&"):
            if (member.parameters.back() <= Default::key.bounds.getEnd()) {
                const auto noteNumber = static_cast<uint8_t>(member.parameters.back());
                setKeyLabel(noteNumber, member.value);
            }
            break;
        case hash("default_path"):
            defaultPath_ = absl::StrReplaceAll(trim(member.value), { { "\\", "/" } });
            resources_.getLogger().log(LogMessage::Info, "Changing default sample path to '%s'", defaultPath_.c_str());
            break;
        case hash("image"):
            image_ = absl::StrCat(defaultPath_, absl::StrReplaceAll(trim(member.value), { { "\\", "/" } }));
            break;
        case hash("image_controls"):
            image_controls_ = absl::StrCat(defaultPath_, absl::StrReplaceAll(trim(member.value), { { "\\", "/" } }));
            break;
        case hash("note_offset"):
            noteOffset_ = member.read(Default::noteOffset);
            break;
        case hash("octave_offset"):
            octaveOffset_ = member.read(Default::octaveOffset);
            break;
        case hash("hint_ram_based"):
        {
            FilePool& filePool = resources_.getFilePool();
            filePool.setRamLoading(readBool(member, Default::ramBased));
        } break;
        case hash("hint_stealing"):
            switch(hash(member.value)) {
            case hash("first"):
                voiceManager_.setStealingAlgorithm(StealingAlgorithm::First);
                break;
            case hash("oldest"):
                voiceManager_.setStealingAlgorithm(StealingAlgorithm::Oldest);
                break;
            case hash("envelope_and_age"):
                voiceManager_.setStealingAlgorithm(StealingAlgorithm::EnvelopeAndAge);
                break;
            default:
                resources_.getLogger().log(LogMessage::Warning, "Unsupported value for hint_stealing: %s", member.value.c_str());
            }
            break;
        case hash("hint_release_voices_yield"):
            voiceManager_.setReleaseVoicesYield(readBool(member, Default::releaseVoicesYield));
            break;
        case hash("hint_sustain_cancels_release"):
        {
            SynthConfig& config = resources_.getSynthConfig();
            config.sustainCancelsRelease = readBool(member, Default::sustainCancelsRelease);
        }
            break;
        case hash("hint_self_choke"):
        {
            SynthConfig& config = resources_.getSynthConfig();
            switch(hash(member.value)) {
            case hash("aria"):
                config.selfChokeMode = SelfChokeMode::Aria;
                break;
            case hash("cakewalk"):
                config.selfChokeMode = SelfChokeMode::Cakewalk;
                break;
            default:
                resources_.getLogger().log(LogMessage::Warning, "Unsupported value for hint_self_choke: %s", member.value.c_str());
            }
        }
            break;
        case hash("hint_transpose_keyswitches"):
            transposeKeyswitches_ = readBool(member, Default::transposeKeyswitches);
            break;
        case hash("hint_min_samplerate"):
            minSampleRate_ = member.read(Default::minSampleRate);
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

    addEffectBusesIfNecessary(output);

    auto getOrCreateBus = [this, output](unsigned index) -> EffectBus& {
        if (index + 1 > effectBuses_[output].size())
            effectBuses_[output].resize(index + 1);
        EffectBusPtr& bus = effectBuses_[output][index];
        if (!bus) {
            bus.reset(new EffectBus);
            bus->setSampleRate(sampleRate_);
            bus->setSamplesPerBlock(samplesPerBlock_);
            bus->clearInputs(samplesPerBlock_);
        }
        return *bus;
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

    // create the effect and add it
    auto fx = effectFactory_.makeEffect(members);
    fx->setSampleRate(sampleRate_);
    fx->setSamplesPerBlock(samplesPerBlock_);

    // Apply initial CC values for ARIA-style effects with param_offset.
    // Only CCs explicitly present (via set_ccN/set_hdccN in the file, or a
    // prior host CC event) are applied; omitted CCs keep the processor's
    // constructor defaults. An explicit zero is applied as zero.
    const int paramOffset = fx->paramOffset();
    const int numParams = fx->numParams();
    if (paramOffset >= 0 && numParams > 0) {
        MidiState& midiState = resources_.getMidiState();
        for (int i = 0; i < numParams; ++i) {
            const int ccNumber = paramOffset + i;
            if (ccNumber >= 0 && ccNumber < config::numCCs
                && (ccDefinedInFile_.test(ccNumber) || ccChangedByHost_.test(ccNumber)))
                fx->setCC(ccNumber, midiState.getCCValue(ccNumber));
        }
    }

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
    FilePool& filePool = resources_.getFilePool();
    FileId id { std::string(name) };
    filePool.loadFromRam(id, data);
}

void Synth::Impl::resetDefaultCCValues() noexcept
{
    fill(absl::MakeSpan(defaultCCValues_), 0.0f);
    setDefaultHdcc(7, normalizeCC(100));
    setDefaultHdcc(10, 0.5f);
    setDefaultHdcc(11, 1.0f);

    setCCLabel(7, "Volume");
    setCCLabel(10, "Pan");
    setCCLabel(11, "Expression");
}

void Synth::Impl::prepareSfzLoad(const fs::path& path)
{
    auto newPath_ = path.string();
    reloading = (lastPath_ == newPath_);

    clear();

    if (reloading)
        resources_.getLogger().log(LogMessage::Info, "Reloading the current file");

    if (!reloading) {

        // Clear the background queues and clear the filePool
        auto& filePool = resources_.getFilePool();
        filePool.waitForBackgroundLoading();
        filePool.clear();

        // Set the default hdcc to their default
        resetDefaultCCValues();

        // Store the new path
        lastPath_ = std::move(newPath_);
    }
}

bool Synth::loadSfzFile(const fs::path& file)
{
    Impl& impl = *impl_;
    impl.prepareSfzLoad(file);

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
    bool success = true;
    Parser& parser = impl.parser_;
    parser.parseFile(realFile);

    // permissive parsing for compatibility
    if (!loaderParsesPermissively)
        success = parser.getErrorCount() == 0;

    success = success && !impl.layers_.empty();

    if (!success) {
        impl.resources_.getLogger().log(LogMessage::Error, "Loading failed");
        auto& filePool = impl.resources_.getFilePool();
        parser.clear();
        filePool.clear();
        return false;
    }

    impl.finalizeSfzLoad();
    impl.sendLoadedEvent(file);
    return true;
}

bool Synth::loadSfzString(const fs::path& path, absl::string_view text)
{
    Impl& impl = *impl_;
    impl.prepareSfzLoad(path);

    bool success = true;
    Parser& parser = impl.parser_;
    parser.parseString(path, text);

    // permissive parsing for compatibility
    if (!loaderParsesPermissively)
        success = parser.getErrorCount() == 0;

    success = success && !impl.layers_.empty();

    if (!success) {
        auto& filePool = impl.resources_.getFilePool();
        impl.resources_.getLogger().log(LogMessage::Error, "Loading failed");
        parser.clear();
        filePool.clear();
        return false;
    }

    impl.finalizeSfzLoad();
    impl.sendLoadedEvent(path);
    return true;
}

bool Synth::addSfzString(absl::string_view text)
{
    Impl& impl = *impl_;
    return impl.prepareAddition(text);
}

bool Synth::Impl::prepareAddition(absl::string_view text)
{
    freeAdditions(false);

    Logger& logger = resources_.getLogger();
    if (pendingAdditions_.was_size() >= maxPendingAdditions - 1) {
        logger.log(LogMessage::Error, "Too many regions additions are waiting for the audio thread");
        return false;
    }

    std::unique_ptr<RegionAddition> addition { new RegionAddition };
    FilePool& filePool = resources_.getFilePool();
    ModMatrix& mm = resources_.getModMatrix();
    WavetablePool& wavePool = resources_.getWavePool();
    const LayerTable* baseTable = nullptr;

    {
        // Hold the additions while copying the state to start from: the live
        // state, or the one of the last addition if it is not applied yet.
        // The audio thread only changes that state when it applies one.
        commitGate_.store(true, std::memory_order_seq_cst);
        while (committing_.load(std::memory_order_seq_cst))
            std::this_thread::yield();

        struct GateRelease {
            std::atomic<bool>& gate;
            ~GateRelease() { gate.store(false, std::memory_order_release); }
        } gateRelease { commitGate_ };

        const RegionAddition* base = lastQueued_;
        if (base != nullptr && base->applied.load(std::memory_order_acquire))
            base = nullptr;

        baseTable = base ? base->table.get() : layerTable_.load(std::memory_order_acquire);
        if (baseTable == nullptr || baseTable->layers.empty()) {
            logger.log(LogMessage::Error, "Regions can only be added to a loaded instrument");
            return false;
        }

        addition->firstIndex = static_cast<int>(baseTable->layers.size());
        addition->table.reset(new LayerTable);
        addition->table->keyswitchLabels = baseTable->keyswitchLabels;
        addition->table->keyswitchLabelsMap = baseTable->keyswitchLabelsMap;
        addition->lists.reset(new ActivationLists(base ? *base->lists : *lists_));
        addition->usedCCs = base ? base->usedCCs : currentUsedCCs_;
        filePool.beginAddition(addition->files, base ? &base->files : nullptr);
        mm.beginAddition(addition->matrix, base ? &base->matrix : nullptr);
        genController_->beginAddition(addition->smoothers, base ? &base->smoothers : nullptr);
        voiceManager_.beginAddition(addition->groups, base ? &base->groups : nullptr);
        wavePool.beginAddition(addition->waves, base ? &base->waves : nullptr);
    }

    adding_ = addition.get();
    additionRefused_ = false;

    // The added regions start from the <global> and <control> state, in a
    // hierarchy of their own under the <global> set
    masterOpcodes_.clear();
    masterOpcodesLogged_ = false;
    groupOpcodes_.clear();
    groupOpcodesLogged_ = false;
    while (currentSet_ != nullptr && currentSet_->getLevel() != OpcodeScope::kOpcodeScopeGlobal)
        currentSet_ = currentSet_->getParent();

    Parser& parser = parser_;
    parser.parseString(lastPath_, text);

    bool success = !additionRefused_;
    if (!loaderParsesPermissively)
        success = success && parser.getErrorCount() == 0;

    success = success && finalizeLayers(addition.get());
    success = success && !addition->newLayers.empty();

    adding_ = nullptr;
    wavePool.endAddition();
    voiceManager_.endAddition();
    genController_->endAddition();
    mm.endAddition();
    filePool.endAddition(success);

    if (!success) {
        logger.log(LogMessage::Error, "Adding regions failed");
        return false;
    }

    const size_t numLayers = baseTable->layers.size() + addition->newLayers.size();
    addition->layers.reserve(numLayers);
    addition->table->layers.reserve(numLayers);
    addition->table->layers = baseTable->layers;
    for (const LayerPtr& layer : addition->newLayers)
        addition->table->layers.push_back(layer.get());

    if (!pendingAdditions_.try_push(addition.get())) {
        // Can't happen: the size was checked, and only this thread pushes
        ASSERTFALSE;
        return false;
    }

    lastQueued_ = addition.release();
    return true;
}

void Synth::Impl::commitAdditions() noexcept
{
    if (pendingAdditions_.was_empty())
        return;

    // Leave the additions for the next block while the control thread copies
    // the state that the next addition starts from
    committing_.store(true, std::memory_order_seq_cst);
    if (commitGate_.load(std::memory_order_seq_cst)) {
        committing_.store(false, std::memory_order_release);
        return;
    }

    RegionAddition* addition = nullptr;
    while (pendingAdditions_.try_pop(addition)) {
        resources_.getFilePool().commitAddition(addition->files);
        resources_.getModMatrix().commitAddition(addition->matrix);
        genController_->commitAddition(addition->smoothers);
        voiceManager_.commitAddition(addition->groups);
        resources_.getWavePool().commitAddition(addition->waves);
        lists_.swap(addition->lists);

        // The vector was reserved for all the layers
        std::vector<LayerPtr>& layers = addition->layers;
        for (LayerPtr& layer : layers_)
            layers.push_back(std::move(layer));
        for (LayerPtr& layer : addition->newLayers) {
            Layer& newLayer = *layer;
            const Region& region = newLayer.getRegion();
            syncLayerWithMidiState(newLayer);
            if (currentSwitch_) {
                if (region.lastKeyswitch)
                    newLayer.keySwitched_ = (*currentSwitch_ == *region.lastKeyswitch);
                else if (region.lastKeyswitchRange)
                    newLayer.keySwitched_ = region.lastKeyswitchRange->containsWithEnd(*currentSwitch_);
            }
            layers.push_back(std::move(layer));
        }
        layers_.swap(layers);
        layerTable_.store(addition->table.get(), std::memory_order_release);

        currentUsedCCs_ = addition->usedCCs;
        for (int cc = 0; cc < config::numCCs; ++cc) {
            if (addition->sustainOrSostenuto.test(cc))
                sustainOrSostenuto_.set(cc);
        }

        const auto count = static_cast<int32_t>(layers_.size()) - addition->firstIndex;
        resources_.getLogger().send(LogMessage::RegionsAdded, static_cast<int32_t>(addition->firstIndex), count);

        // A sw_default applies like a keyswitch press if there is no
        // current keyswitch
        if (!currentSwitch_ && addition->defaultSwitch) {
            const uint8_t sw = *addition->defaultSwitch;
            currentSwitch_ = sw;
            for (Layer* layer : lists_->lastKeyswitch[sw]) {
                if (!layer->isRemoved())
                    layer->keySwitched_ = true;
            }
            resources_.getLogger().send(LogMessage::Keyswitch, static_cast<int32_t>(sw));
        }

        addition->applied.store(true, std::memory_order_release);
        if (!appliedAdditions_.try_push(addition)) {
            // Can't happen, as there are never more additions than pending
            // ones: leak rather than free on the audio thread
            ASSERTFALSE;
        }
    }

    committing_.store(false, std::memory_order_release);
}

void Synth::Impl::syncLayerWithMidiState(Layer& layer) noexcept
{
    const MidiState& midiState = resources_.getMidiState();
    for (int cc = 0; cc < config::numCCs; cc++)
        layer.updateCCState(cc, midiState.getCCValue(cc));

    layer.registerPitchWheel(midiState.getPitchBend());
    layer.registerAftertouch(midiState.getChannelAftertouch());
    layer.registerTempo(static_cast<float>(resources_.getBeatClock().getBeatsPerSecond()));
    layer.registerProgramChange(midiState.getProgram());
}

void Synth::Impl::freeAdditions(bool all)
{
    RegionAddition* addition = nullptr;
    while (appliedAdditions_.try_pop(addition)) {
        // The table was published: keep it for the threads that may read it
        layerTables_.push_back(std::move(addition->table));
        if (addition == lastQueued_)
            lastQueued_ = nullptr;
        delete addition;
    }

    if (all) {
        while (pendingAdditions_.try_pop(addition))
            delete addition;
        lastQueued_ = nullptr;
    }
}

void Synth::Impl::publishLayerTable(std::unique_ptr<LayerTable> table)
{
    layerTable_.store(table.get(), std::memory_order_release);
    layerTables_.push_back(std::move(table));
}

Layer* Synth::Impl::getLayerFromAnyThread(int index) const noexcept
{
    const LayerTable* table = layerTable_.load(std::memory_order_acquire);
    if (!table || index < 0 || static_cast<size_t>(index) >= table->layers.size())
        return nullptr;

    return table->layers[index];
}

size_t Synth::Impl::getNumLayersFromAnyThread() const noexcept
{
    const LayerTable* table = layerTable_.load(std::memory_order_acquire);
    return table ? table->layers.size() : 0;
}

void Synth::Impl::sendLoadedEvent(const fs::path& path)
{
    Logger& logger = resources_.getLogger();
    if (!logger.hasSubscribers(LogMessage::Loaded))
        return;

    const std::string pathString = u8EncodedString(path);
    logger.send(LogMessage::Loaded, pathString.c_str(), static_cast<int32_t>(layers_.size()));
}

void Synth::Impl::setCurrentSwitch(uint8_t noteValue)
{
    const uint8_t value = transposeKeyswitches_ ?
        offsetAndClampKey(noteValue, 12 * octaveOffset_ + noteOffset_) : noteValue;

    // The audio thread owns the current switch once the instrument plays
    if (adding_ != nullptr)
        adding_->defaultSwitch = value;
    else
        currentSwitch_ = value;
}

void Synth::Impl::finalizeSfzLoad()
{
    const fs::path& rootDirectory = parser_.originalDirectory();
    resources_.getFilePool().setRootDirectory(rootDirectory);

    // a string representation used for OSC purposes
    rootPath_ = u8EncodedString(rootDirectory);

    FlexEGs::clearUnusedCurves();
    finalizeLayers(nullptr);

    std::unique_ptr<LayerTable> table { new LayerTable };
    table->layers.reserve(layers_.size());
    for (const LayerPtr& layer : layers_)
        table->layers.push_back(layer.get());
    table->keyswitchLabels = keyswitchLabels_;
    table->keyswitchLabelsMap = keyswitchLabelsMap_;
    publishLayerTable(std::move(table));
    sfzWatch_.watchAll(parser_.getIncludedFiles());
}

bool Synth::Impl::finalizeLayers(RegionAddition* addition)
{
    FilePool& filePool = resources_.getFilePool();
    WavetablePool& wavePool = resources_.getWavePool();
    Logger& logger = resources_.getLogger();
    const bool adding = addition != nullptr;
    // When adding, only the new layers are finalized here, and they go to
    // the side lists of the addition
    std::vector<LayerPtr>& layers = adding ? addition->newLayers : layers_;
    ActivationLists& lists = adding ? *addition->lists : *lists_;
    const size_t firstIndex = adding ? static_cast<size_t>(addition->firstIndex) : 0;

    size_t currentRegionIndex = 0;
    size_t currentRegionCount = layers.size();

    absl::flat_hash_map<sfz::FileId, int64_t> filesToLoad;

    auto removeCurrentRegion = [this, &layers, &currentRegionIndex, &currentRegionCount]() {
        Layer* layer = layers[currentRegionIndex].get();
        const Region& region = layer->getRegion();
        resources_.getLogger().log(LogMessage::Debug, "Removing the region with sample %s", region.sampleId->filename().c_str());

        // buildRegion() registered the region in its set, do not leave it dangling
        if (region.parent != nullptr)
            region.parent->removeRegion(&region);

        layers.erase(layers.begin() + currentRegionIndex);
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
    int numOutputs = numOutputs_;

    while (currentRegionIndex < currentRegionCount) {
        Layer& layer = *layers[currentRegionIndex];
        Region& region = layer.getRegion();

        absl::optional<FileInformation> fileInformation;

        if (!region.isGenerator()) {
            if (!filePool.checkSampleId(*region.sampleId)) {
                removeCurrentRegion();
                continue;
            }

            fileInformation = filePool.getFileInformation(*region.sampleId);
            if (!fileInformation) {
                removeCurrentRegion();
                continue;
            }

            region.hasWavetableSample = fileInformation->wavetable.has_value();

            if (fileInformation->end < config::wavetableMaxFrames) {
                auto sample = filePool.loadFile(*region.sampleId);
                bool allZeros = true;
                int numChannels = sample->information.numChannels;
                for (int i = 0; i < numChannels; ++i) {
                    allZeros &= allWithin(sample->preloadedData.getConstSpan(i),
                        -config::virtuallyZero, config::virtuallyZero);
                }

                if (allZeros) {
                    region.sampleId.reset(new FileId("*silence"));
                    region.hasWavetableSample = false;
                }
            }
        }

        if (!region.isOscillator()) {
            region.sampleEnd = min(region.sampleEnd, fileInformation->end);
            region.fileSampleEnd = fileInformation->end;

            if (fileInformation->hasLoop) {
                region.fileLoopRange.emplace(fileInformation->loopStart, fileInformation->loopEnd);
                if (region.loopRange.getStart() == Default::loopStart)
                    region.loopRange.setStart(fileInformation->loopStart);

                if (region.loopRange.getEnd() == Default::loopEnd)
                    region.loopRange.setEnd(fileInformation->loopEnd);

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

            if (fileInformation->numChannels == 2)
                region.hasStereoSample = true;

            if (region.pitchKeycenterFromSample)
                region.pitchKeycenter = fileInformation->rootKey;

            // TODO: adjust with LFO targets
            const auto maxOffset = [region]() {
                uint64_t sumOffsetCC = region.offset + region.offsetRandom;
                for (const auto& offsets : region.offsetCC)
                    sumOffsetCC += offsets.data;
                return Default::offsetMod.bounds.clamp(sumOffsetCC);
            }();

            auto& toLoad = filesToLoad[*region.sampleId];
            toLoad = max(toLoad, maxOffset);
        }
        else if (!region.isGenerator()) {
            const std::string filename { region.sampleId->filename() };
            if (!wavePool.createFileWave(filePool, filename)) {
                removeCurrentRegion();
                continue;
            }
        }

        // Added layers get their switch state when they are applied
        if (region.lastKeyswitch) {
            if (currentSwitch_ && !adding)
                layer.keySwitched_ = (*currentSwitch_ == *region.lastKeyswitch);

            if (region.keyswitchLabel)
                setKeyswitchLabel(*region.lastKeyswitch, *region.keyswitchLabel);
        }

        if (region.lastKeyswitchRange) {
            auto& range = *region.lastKeyswitchRange;
            if (currentSwitch_ && !adding)
                layer.keySwitched_ = range.containsWithEnd(*currentSwitch_);

            if (region.keyswitchLabel) {
                for (uint8_t note = range.getStart(), end = range.getEnd(); note <= end; note++)
                    setKeyswitchLabel(note, *region.keyswitchLabel);
            }
        }

        registerActivations(lists, layer);

        // Defaults. The audio thread may be changing the MIDI state while
        // regions are added: their layers are synced when they are applied.
        if (!adding)
            syncLayerWithMidiState(layer);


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
        numOutputs = max(region.output + 1, numOutputs);

        ++currentRegionIndex;
    }

    if (adding) {
        // The voices and effect buses can't grow while the audio thread runs
        const auto& current = settingsPerVoice_;
        const bool fits = maxFilters <= current.maxFilters
            && maxEQs <= current.maxEQs
            && maxLFOs <= current.maxLFOs
            && maxFlexEGs <= current.maxFlexEGs
            && (!havePitchEG || current.havePitchEG)
            && (!haveFilterEG || current.haveFilterEG)
            && (!haveAmplitudeLFO || current.haveAmplitudeLFO)
            && (!havePitchLFO || current.havePitchLFO)
            && (!haveFilterLFO || current.haveFilterLFO);
        if (!fits) {
            logger.log(LogMessage::Error, "The added regions need more filters, equalizers, LFOs or envelopes per voice than the instrument: load it again instead");
            return false;
        }
        if (numOutputs > numOutputs_) {
            logger.log(LogMessage::Error, "The added regions use more outputs than the instrument: load it again instead");
            return false;
        }
    } else {
        numOutputs_ = numOutputs;
    }

    // Reset the preload call count to check for unused preloaded samples
    // when reloading
    if (reloading && !adding)
        filePool.resetPreloadCallCounts();

    for (const auto& toLoad: filesToLoad)
        filePool.preloadFile(toLoad.first, toLoad.second);

    filePool.forgetReadFileInformation();

    // Remove preloaded data with no linked regions
    if (reloading && !adding)
        filePool.removeUnusedPreloadedData();

    // Remove bad regions with unknown files
    if (currentRegionCount < layers.size()) {
        logger.log(LogMessage::Debug, "Removing %zu out of %zu regions",
            layers.size() - currentRegionCount, layers.size());
    }
    layers.resize(currentRegionCount);
    for (size_t i = 0; i < layers.size(); ++i)
        layers[i]->setIndex(static_cast<int>(firstIndex + i));

    // collect all CCs used in regions, with matrix not yet connected
    BitArray<config::numCCs> usedCCs;
    for (const LayerPtr& layerPtr : layers) {
        const Region& region = layerPtr->getRegion();
        collectUsedCCsFromRegion(usedCCs, region);
        for (const Region::Connection& connection : region.connections) {
            if (connection.sourceDepthSet && connection.source.id() == ModId::Controller)
                usedCCs.set(connection.source.parameters().cc);
        }
    }
    // connect default controllers, except if these CC are already used.
    // Added regions follow the choice of the load, whose regions are
    // already connected.
    for (int cc : { 7, 10, 11 }) {
        if (adding)
            usedCCs.set(cc, usedCCs.test(cc) || ccsUsedByLoadedRegions_.test(cc));
        else
            ccsUsedByLoadedRegions_.set(cc, usedCCs.test(cc));
    }

    for (const LayerPtr& layerPtr : layers) {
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

    if (adding) {
        setupModMatrix(layers);
        for (const LayerPtr& layerPtr : layers) {
            const Region& region = layerPtr->getRegion();
            collectUsedCCsFromRegion(addition->usedCCs, region);
            for (const Region::Connection& connection : region.connections) {
                if (connection.sourceDepthSet && connection.source.id() == ModId::Controller)
                    addition->usedCCs.set(connection.source.parameters().cc);
            }
            addition->sustainOrSostenuto.set(region.sustainCC);
            addition->sustainOrSostenuto.set(region.sostenutoCC);
        }
        return true;
    }

    settingsPerVoice_.maxFilters = maxFilters;
    settingsPerVoice_.maxEQs = maxEQs;
    settingsPerVoice_.maxLFOs = maxLFOs;
    settingsPerVoice_.maxFlexEGs = maxFlexEGs;
    settingsPerVoice_.havePitchEG = havePitchEG;
    settingsPerVoice_.haveFilterEG = haveFilterEG;
    settingsPerVoice_.haveAmplitudeLFO = haveAmplitudeLFO;
    settingsPerVoice_.havePitchLFO = havePitchLFO;
    settingsPerVoice_.haveFilterLFO = haveFilterLFO;

    applySettingsPerVoice();
    updateOversampling();
    addEffectBusesIfNecessary(numOutputs_);
    setupModMatrix(layers_);

    // cache the set of used CCs for future access
    currentUsedCCs_ = collectAllUsedCCs();
    return true;
}

bool Synth::Impl::removeLayer(int index, int delay) noexcept
{
    Layer* layer = getLayerFromAnyThread(index);
    if (!layer || !layer->markRemoved())
        return false;

    resources_.getLogger().send(delay, LogMessage::RegionRemoved, static_cast<int32_t>(index));
    return true;
}

bool Synth::Impl::hasActiveKeyswitch(int noteNumber) const noexcept
{
    for (const Layer* layer : lists_->lastKeyswitch[noteNumber]) {
        if (!layer->isRemoved())
            return true;
    }
    return false;
}

void Synth::Impl::updateOversampling()
{
    int factor = 1;
    while (factor < config::maxOversampling && sampleRate_ * factor < minSampleRate_)
        factor *= 2;

    SynthConfig& synthConfig = resources_.getSynthConfig();
    if (factor == synthConfig.oversampling)
        return;

    synthConfig.oversampling = factor;
    // The voices read their samples into buffers of `factor` times the block size
    resources_.getBufferPool().setBufferSize(samplesPerBlock_ * factor);
    resources_.getLogger().log(LogMessage::Info, "Oversampling sample playback by %d", factor);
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

    int activeVoices = static_cast<int>(impl.voiceManager_.getNumActiveVoices());

    // do not count overflow voices which are over limit
    return (config::overflowVoiceMultiplier > 1) ?
        std::min(impl.numVoices_, activeVoices) : activeVoices;
}

std::vector<const Voice*> Synth::getActiveVoices() const noexcept
{
    Impl& impl = *impl_;
    return impl.voiceManager_.getActiveVoices();
}

void Synth::setSamplesPerBlock(int samplesPerBlock) noexcept
{
    Impl& impl = *impl_;
    ASSERT(samplesPerBlock <= config::maxBlockSize);

    impl.samplesPerBlock_ = samplesPerBlock;
    for (auto& voice : impl.voiceManager_)
        voice.setSamplesPerBlock(samplesPerBlock);

    impl.resources_.setSamplesPerBlock(samplesPerBlock);

    for (int i = 0; i < impl.numOutputs_; ++i) {
        for (auto& bus : impl.getEffectBusesForOutput(i)) {
            if (bus)
                bus->setSamplesPerBlock(samplesPerBlock);
        }
    }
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
    for (auto& voice : impl.voiceManager_)
        voice.setSampleRate(sampleRate);

    impl.resources_.setSampleRate(sampleRate);
    impl.updateOversampling();

    for (int i = 0; i < impl.numOutputs_; ++i) {
        for (auto& bus : impl.getEffectBusesForOutput(i)) {
            if (bus)
                bus->setSampleRate(sampleRate);
        }
    }
}

void Synth::renderBlock(AudioSpan<float> buffer) noexcept
{
    Impl& impl = *impl_;
    ScopedFTZ ftz;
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

    // Regions added since the last block can trigger from now on
    impl.commitAdditions();

    const SynthConfig& synthConfig = impl.resources_.getSynthConfig();
    FilePool& filePool = impl.resources_.getFilePool();
    BufferPool& bufferPool = impl.resources_.getBufferPool();

    if (synthConfig.freeWheeling) {
        // The files stay loaded until the synth runs live again, then the
        // garbage collection frees the idle ones.
        filePool.waitForBackgroundLoading();
    } else {
        const auto now = highResNow();
        const auto timeSinceLastCollection =
            std::chrono::duration_cast<std::chrono::seconds>(now - impl.lastGarbageCollection_);

        if (timeSinceLastCollection.count() > config::fileClearingPeriod) {
            impl.lastGarbageCollection_ = now;
            filePool.triggerGarbageCollection();
        }
    }

    auto tempSpan = bufferPool.getStereoBuffer(numFrames);
    auto tempMixSpan = bufferPool.getStereoBuffer(numFrames);
    if (!tempSpan || !tempMixSpan) {
        impl.resources_.getLogger().log(LogMessage::Warning, "Could not get a temporary buffer; exiting callback");
        return;
    }

    ModMatrix& mm = impl.resources_.getModMatrix();
    mm.beginCycle(numFrames);

    BeatClock& bc = impl.resources_.getBeatClock();
    bc.beginCycle(numFrames);

    MidiState& midiState = impl.resources_.getMidiState();

    if (impl.playheadMoved_ && bc.isPlaying()) {
        midiState.flushEvents();
        impl.genController_->resetSmoothers();
        impl.playheadMoved_ = false;
    }

    { // Clear effect busses
        ScopedTiming logger { callbackBreakdown.effects };
        for (int i = 0; i < impl.numOutputs_; ++i) {
            for (auto& bus : impl.getEffectBusesForOutput(i)) {
                if (bus)
                    bus->clearInputs(numFrames);
            }
        }
    }

    { // Main render block
        ScopedTiming logger { callbackBreakdown.renderMethod, ScopedTiming::Operation::addToDuration };

        impl.voiceManager_.forEachActiveVoice([&](Voice& voice) {
            mm.beginVoice(voice.getId(), voice.getRegion()->getId(), voice.getTriggerEvent().value);

            const Region* region = voice.getRegion();
            ASSERT(region != nullptr);
            const auto& effectBuses = impl.getEffectBusesForOutput(region->output);

            voice.renderBlock(*tempSpan);
            for (size_t i = 0, n = effectBuses.size(); i < n; ++i) {
                if (auto& bus = effectBuses[i]) {
                    float addGain = region->getGainToEffectBus(i);
                    bus->addToInputs(*tempSpan, addGain, numFrames);
                }
            }
            callbackBreakdown.data += voice.getLastDataDuration();
            callbackBreakdown.amplitude += voice.getLastAmplitudeDuration();
            callbackBreakdown.filters += voice.getLastFilterDuration();
            callbackBreakdown.panning += voice.getLastPanningDuration();

            mm.endVoice();

            if (voice.toBeCleanedUp())
                voice.reset();
        });
    }

    { // Apply effect buses
        // -- note(jpc) there is always a "main" bus which is initially empty.
        //    without any <effect>, the signal is just going to flow through it.
        ScopedTiming logger { callbackBreakdown.effects, ScopedTiming::Operation::addToDuration };

        const int numChannels = static_cast<int>(buffer.getNumChannels());
        for (int i = 0; i < impl.numOutputs_; ++i) {
            tempMixSpan->fill(0.0f);
            const auto outputStart = numChannels == 0 ? 0 : (2 * i) % numChannels;
            auto outputSpan = buffer.getStereoSpan(outputStart);
            const auto& effectBuses = impl.getEffectBusesForOutput(i);
            for (auto& bus : effectBuses) {
                if (bus) {
                    bus->process(numFrames);
                    bus->mixOutputsTo(outputSpan, *tempMixSpan, numFrames);
                }
            }

            // Add the Mix output (fxNtomix opcodes)
            // -- note(jpc) the purpose of the Mix output is not known.
            //    perhaps it's designed as extension point for custom processing?
            //    as default behavior, it adds itself to the Main signal.
            outputSpan.add(*tempMixSpan);
        }
    }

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

    // Perform any remaining modulators
    mm.endCycle();

    // Advance the clock to the end of cycle
    bc.endCycle();

    // Update sets of changed CCs
    impl.changedCCsLastCycle_ = impl.changedCCsThisCycle_;
    impl.changedCCsThisCycle_.clear();

    { // Clear events and advance midi time
        ScopedTiming logger { impl.callbackBreakdown_.dispatch, ScopedTiming::Operation::addToDuration };
        midiState.advanceTime(buffer.getNumFrames());
    }

    ASSERT(!hasNanInf(buffer.getConstSpan(0)));
    ASSERT(!hasNanInf(buffer.getConstSpan(1)));
    SFIZZ_CHECK(isReasonableAudio(buffer.getConstSpan(0)));
    SFIZZ_CHECK(isReasonableAudio(buffer.getConstSpan(1)));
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
    ScopedTiming logger { impl.dispatchDuration_, ScopedTiming::Operation::addToDuration };

    if (!impl.hasActiveKeyswitch(noteNumber))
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
    ScopedTiming logger { impl.dispatchDuration_, ScopedTiming::Operation::addToDuration };

    // FIXME: Some keyboards (e.g. Casio PX5S) can send a real note-off velocity. In this case, do we have a
    // way in sfz to specify that a release trigger should NOT use the note-on velocity?
    // auto replacedVelocity = (velocity == 0 ? getNoteVelocity(noteNumber) : velocity);
    MidiState& midiState = impl.resources_.getMidiState();

    if (!impl.hasActiveKeyswitch(noteNumber))
        midiState.noteOffEvent(delay, noteNumber, normalizedVelocity);

    const auto replacedVelocity = midiState.getNoteVelocity(noteNumber);

    impl.voiceManager_.forEachActiveVoice([&](Voice& voice) {
        voice.registerNoteOff(delay, noteNumber, replacedVelocity);
    });

    impl.noteOffDispatch(delay, noteNumber, replacedVelocity);
}

void Synth::Impl::startVoice(Layer* layer, int delay, const TriggerEvent& triggerEvent, SisterVoiceRingBuilder& ring) noexcept
{
    const Region& region = layer->getRegion();

    if (!voiceManager_.checkPolyphony(&region, delay, triggerEvent))
        return;

    Voice* selectedVoice = voiceManager_.findFreeVoice();
    if (selectedVoice == nullptr)
        return;

    selectedVoice->reset();
    if (selectedVoice->startVoice(layer, delay, triggerEvent)) {
        ring.addVoiceToRing(selectedVoice);
    } else {
        // Clean up immediately, so the main render loop doesn't try to process it (and it's also available again)
        selectedVoice->reset();
    }
}

void Synth::Impl::checkOffGroups(const Region* region, int delay, int number, bool chokedByCC)
{
    voiceManager_.forEachActiveVoice([&](Voice& voice) {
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
        for (Layer* layer : lists_->ccActivation[cc]) {
            if (layer->isRemoved())
                continue;

            layer->updateCCState(cc, midiState.getCCValue(cc));
        }
    }

    for (Layer* layer : lists_->upKeyswitch[noteNumber]) {
        if (layer->isRemoved())
            continue;

        layer->keySwitched_ = true;
    }

    for (Layer* layer : lists_->downKeyswitch[noteNumber]) {
        if (layer->isRemoved())
            continue;

        layer->keySwitched_ = false;
    }

    if (resources_.getTuning().isKeyMapped(noteNumber)) {
        for (Layer* layer : lists_->noteActivation[noteNumber]) {
            if (layer->isRemoved())
                continue;

            const Region& region = layer->getRegion();
            if (layer->registerNoteOff(noteNumber, velocity, randValue)) {
                if (region.trigger == Trigger::release && !region.rtDead && !voiceManager_.playingAttackVoice(&region))
                    continue;

                if (region.useTimerRange && !voiceManager_.withinValidTimerRange(&region, midiState.getInternalClock() + delay, sampleRate_))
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

    if (hasActiveKeyswitch(noteNumber)) {
        if (!currentSwitch_ || *currentSwitch_ != noteNumber) {
            if (currentSwitch_) {
                for (Layer* layer : lists_->lastKeyswitch[*currentSwitch_]) {
                    if (layer->isRemoved())
                        continue;

                    layer->keySwitched_ = false;
                }
            }
            currentSwitch_ = noteNumber;
            resources_.getLogger().send(delay, LogMessage::Keyswitch, static_cast<int32_t>(noteNumber));
        }
    }

    for (Layer* layer : lists_->lastKeyswitch[noteNumber]) {
        if (layer->isRemoved())
            continue;

        layer->keySwitched_ = true;
    }

    for (Layer* layer : lists_->upKeyswitch[noteNumber]) {
        if (layer->isRemoved())
            continue;

        layer->keySwitched_ = false;
    }

    for (Layer* layer : lists_->downKeyswitch[noteNumber]) {
        if (layer->isRemoved())
            continue;

        layer->keySwitched_ = true;
    }

    constexpr int noteOnExtendedCCs[] { ExtendedCCs::noteOnVelocity, ExtendedCCs::keyboardNoteNumber, ExtendedCCs::keyboardNoteGate, ExtendedCCs::unipolarRandom, ExtendedCCs::bipolarRandom, ExtendedCCs::alternate, AriaExtendedCCs::keydelta, AriaExtendedCCs::absoluteKeydelta };
    for (int cc : noteOnExtendedCCs) {
        for (Layer* layer : lists_->ccActivation[cc]) {
            if (layer->isRemoved())
                continue;

            layer->updateCCState(cc, midiState.getCCValue(cc));
        }
    }

    if (resources_.getTuning().isKeyMapped(noteNumber)) {
        for (Layer* layer : lists_->noteActivation[noteNumber]) {
            if (layer->isRemoved())
                continue;

            if (layer->registerNoteOn(noteNumber, velocity, randValue)) {
                const Region& region = layer->getRegion();
                if (region.useTimerRange && !voiceManager_.withinValidTimerRange(&region, midiState.getInternalClock() + delay, sampleRate_))
                    continue;

                checkOffGroups(&region, delay, noteNumber);
                TriggerEvent triggerEvent { TriggerEventType::NoteOn, noteNumber, velocity };
                startVoice(layer, delay, triggerEvent, ring);
            }
        }
    }

    for (Layer* layer : lists_->previousKeyswitch) {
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

    if ((!region.rtDead && !voiceManager_.playingAttackVoice(&region))
        || (region.useTimerRange && !voiceManager_.withinValidTimerRange(&region, midiState.getInternalClock() + delay, sampleRate_))) {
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

    if ((!region.rtDead && !voiceManager_.playingAttackVoice(&region))
        || (region.useTimerRange && !voiceManager_.withinValidTimerRange(&region, midiState.getInternalClock() + delay, sampleRate_))) {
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
    for (Layer* layer : lists_->ccActivation[ccNumber]) {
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
            if (region.useTimerRange && ! voiceManager_.withinValidTimerRange(&region, midiState.getInternalClock() + delay, sampleRate_))
                continue;

            checkOffGroups(&region, delay, ccNumber, true);
            startVoice(layer, delay, triggerEvent, ring);
        }
    }
}

void Synth::Impl::notifyEffectBusesCC(int ccNumber, float value) noexcept
{
    for (auto& outputBuses : effectBuses_) {
        for (auto& bus : outputBuses) {
            if (bus)
                bus->setCC(ccNumber, value);
        }
    }
}

void Synth::hdcc(int delay, int ccNumber, float normValue) noexcept
{
    Impl& impl = *impl_;
    impl.performHdcc(delay, ccNumber, normValue, true);
}

void Synth::automateHdcc(int delay, int ccNumber, float normValue) noexcept
{
    Impl& impl = *impl_;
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
            for (auto& voice : voiceManager_)
                voice.reset();
            midiState.allNotesOff(delay);
            return;
        }
    }

    voiceManager_.forEachActiveVoice([&](Voice& voice) {
        voice.registerCC(delay, ccNumber, normValue);
    });

    ccDispatch(delay, ccNumber, normValue, extendedArg);

    notifyEffectBusesCC(ccNumber, normValue);

    midiState.ccEvent(delay, ccNumber, normValue);
}

void Synth::Impl::setDefaultHdcc(int ccNumber, float value)
{
    ASSERT(ccNumber >= 0);
    ASSERT(ccNumber < config::numCCs);
    defaultCCValues_[ccNumber] = value;
}

void Synth::Impl::defineFileCC(int ccNumber, float value)
{
    setDefaultHdcc(ccNumber, value);
    ccDefinedInFile_.set(ccNumber);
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
    return impl.defaultCCValues_[ccNumber];
}

void Synth::pitchWheel(int delay, int pitch) noexcept
{
    const float normalizedPitch = normalizeBend(float(pitch));
    hdPitchWheel(delay, normalizedPitch);
}

void Synth::hdPitchWheel(int delay, float normalizedPitch) noexcept
{
    Impl& impl = *impl_;

    ScopedTiming logger { impl.dispatchDuration_, ScopedTiming::Operation::addToDuration };
    impl.resources_.getMidiState().pitchBendEvent(delay, normalizedPitch);

    for (const Impl::LayerPtr& layer : impl.layers_) {
        layer->registerPitchWheel(normalizedPitch);
    }

    impl.voiceManager_.forEachActiveVoice([&](Voice& voice) {
        voice.registerPitchWheel(delay, normalizedPitch);
    });

    impl.performHdcc(delay, ExtendedCCs::pitchBend, normalizedPitch, false);
}

void Synth::programChange(int delay, int program) noexcept
{
    Impl& impl = *impl_;
    impl.resources_.getMidiState().programChangeEvent(delay, program);
    for (const Impl::LayerPtr& layer : impl.layers_)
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
    ScopedTiming logger { impl.dispatchDuration_, ScopedTiming::Operation::addToDuration };

    impl.resources_.getMidiState().channelAftertouchEvent(delay, normAftertouch);

    for (const Impl::LayerPtr& layerPtr : impl.layers_) {
        layerPtr->registerAftertouch(normAftertouch);
    }

    impl.voiceManager_.forEachActiveVoice([&](Voice& voice) {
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
    ScopedTiming logger { impl.dispatchDuration_, ScopedTiming::Operation::addToDuration };

    impl.resources_.getMidiState().polyAftertouchEvent(delay, noteNumber, normAftertouch);

    impl.voiceManager_.forEachActiveVoice([&](Voice& voice) {
        voice.registerPolyAftertouch(delay, noteNumber, normAftertouch);
    });

    impl.performHdcc(delay, ExtendedCCs::polyphonicAftertouch, normAftertouch, false, noteNumber);
}

void Synth::tempo(int delay, float secondsPerBeat) noexcept
{
    Impl& impl = *impl_;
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
    ScopedTiming logger { impl.dispatchDuration_, ScopedTiming::Operation::addToDuration };

    impl.resources_.getBeatClock().setTimeSignature(delay, TimeSignature(beatsPerBar, beatUnit));
}

void Synth::timePosition(int delay, int bar, double barBeat)
{
    Impl& impl = *impl_;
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
    ScopedTiming logger { impl.dispatchDuration_, ScopedTiming::Operation::addToDuration };

    impl.resources_.getBeatClock().setPlaying(delay, playbackState == 1);
}

int Synth::getNumRegions() const noexcept
{
    Impl& impl = *impl_;
    return static_cast<int>(impl.getNumLayersFromAnyThread());
}

int Synth::getNumGroups() const noexcept
{
    Impl& impl = *impl_;
    return impl.numGroups_;
}

int Synth::getNumMasters() const noexcept
{
    Impl& impl = *impl_;
    return impl.numMasters_;
}

int Synth::getNumCurves() const noexcept
{
    Impl& impl = *impl_;
    return static_cast<int>(impl.resources_.getCurves().getNumCurves());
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
        for (const auto& pair : impl.ccLabels_) {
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
        const Impl::LayerTable* table = impl.layerTable_.load(std::memory_order_acquire);
        for (const auto& pair : table ? table->keyswitchLabels : std::vector<NoteNamePair> {}) {
            pugi::xml_node nn = nnl.append_child("Note");
            nn.append_attribute("Number").set_value(std::to_string(pair.first).c_str());
            nn.append_attribute("Name").set_value(pair.second.c_str());
        }
        for (const auto& pair : impl.keyLabels_) {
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
    return (size_t)idx < impl.layers_.size() ? impl.layers_[idx].get() : nullptr;
}

const Region* Synth::getRegionView(int idx) const noexcept
{
    const Layer* layer = getLayerView(idx);
    return layer ? &layer->getRegion() : nullptr;
}

const EffectBus* Synth::getEffectBusView(int idx, int output) const noexcept
{
    Impl& impl = *impl_;
    return (size_t)idx < impl.effectBuses_[output].size() ? impl.effectBuses_[output][idx].get() : nullptr;
}

const RegionSet* Synth::getRegionSetView(int idx) const noexcept
{
    Impl& impl = *impl_;
    return (size_t)idx < impl.sets_.size() ? impl.sets_[idx].get() : nullptr;
}

const PolyphonyGroup* Synth::getPolyphonyGroupView(int idx) const noexcept
{
    Impl& impl = *impl_;
    return impl.voiceManager_.getPolyphonyGroupView(idx);
}

Layer* Synth::getLayerById(NumericId<Region> id) noexcept
{
    Impl& impl = *impl_;
    const size_t size = impl.layers_.size();

    if (size == 0 || !id.valid())
        return nullptr;

    // search a sequence of ordered identifiers with potential gaps
    size_t index = static_cast<size_t>(id.number());
    index = std::min(index, size - 1);

    while (index > 0 && impl.layers_[index]->getRegion().getId().number() > id.number())
        --index;

    return (impl.layers_[index]->getRegion().getId() == id) ?
        impl.layers_[index].get() : nullptr;
}

const Region* Synth::getRegionById(NumericId<Region> id) const noexcept
{
    Layer* layer = const_cast<Synth*>(this)->getLayerById(id);
    return layer ? &layer->getRegion() : nullptr;
}

bool Synth::removeRegion(int index) noexcept
{
    Impl& impl = *impl_;
    return impl.removeLayer(index, 0);
}

bool Synth::isRegionRemoved(int index) const noexcept
{
    Impl& impl = *impl_;
    const Layer* layer = impl.getLayerFromAnyThread(index);
    return layer && layer->isRemoved();
}

const Voice* Synth::getVoiceView(int idx) const noexcept
{
    Impl& impl = *impl_;
    return idx < impl.numVoices_ ? &impl.voiceManager_[idx] : nullptr;
}

bool Synth::getReleaseVoicesYield() const noexcept
{
    const Impl& impl = *impl_;
    return impl.voiceManager_.getReleaseVoicesYield();
}

int Synth::getNumVoiceSlots() const noexcept
{
    const Impl& impl = *impl_;
    return static_cast<int>(impl.voiceManager_.cend() - impl.voiceManager_.cbegin());
}

const Voice* Synth::getVoiceSlotView(int slot) const noexcept
{
    const Impl& impl = *impl_;
    return slot >= 0 && slot < getNumVoiceSlots() ? &impl.voiceManager_[static_cast<size_t>(slot)] : nullptr;
}

int Synth::nextActiveVoiceSlot(int slot) const noexcept
{
    return impl_->voiceManager_.nextActiveSlot(slot);
}

unsigned Synth::getNumPolyphonyGroups() const noexcept
{
    Impl& impl = *impl_;
    return impl.voiceManager_.getNumPolyphonyGroups();
}

const std::vector<std::string>& Synth::getUnknownOpcodes() const noexcept
{
    Impl& impl = *impl_;
    return impl.unknownOpcodes_;
}
size_t Synth::getNumPreloadedSamples() const noexcept
{
    Impl& impl = *impl_;
    return impl.resources_.getFilePool().getNumPreloadedSamples();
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
    impl_->resources_.getSynthConfig().sustainCancelsRelease = value;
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

    impl.resetVoices(numVoices);
}

void Synth::Impl::resetVoices(int numVoices)
{
    numVoices_ = numVoices;

    for (auto& set : sets_)
        set->removeAllVoices();

    voiceManager_.requireNumVoices(numVoices_, resources_);

    for (auto& voice : voiceManager_) {
        voice.setSampleRate(this->sampleRate_);
        voice.setSamplesPerBlock(this->samplesPerBlock_);
    }

    applySettingsPerVoice();
}

void Synth::Impl::resetCallbackBreakdown()
{
    callbackBreakdown_ = CallbackBreakdown();
}

void Synth::Impl::applySettingsPerVoice()
{
    for (auto& voice : voiceManager_) {
        voice.setMaxFiltersPerVoice(settingsPerVoice_.maxFilters);
        voice.setMaxEQsPerVoice(settingsPerVoice_.maxEQs);
        voice.setMaxLFOsPerVoice(settingsPerVoice_.maxLFOs);
        voice.setMaxFlexEGsPerVoice(settingsPerVoice_.maxFlexEGs);
        voice.setPitchEGEnabledPerVoice(settingsPerVoice_.havePitchEG);
        voice.setFilterEGEnabledPerVoice(settingsPerVoice_.haveFilterEG);
        voice.setAmplitudeLFOEnabledPerVoice(settingsPerVoice_.haveAmplitudeLFO);
        voice.setPitchLFOEnabledPerVoice(settingsPerVoice_.havePitchLFO);
        voice.setFilterLFOEnabledPerVoice(settingsPerVoice_.haveFilterLFO);
    }
}

void Synth::Impl::setupModMatrix(const std::vector<LayerPtr>& layers)
{
    ModMatrix& mm = resources_.getModMatrix();

    for (const LayerPtr& layerPtr : layers) {
        const Region& region = layerPtr->getRegion();

        for (const Region::Connection& conn : region.connections) {
            // skip CC connections which only carry smoothcc/stepcc/curvecc
            // parameters and were never given an explicit oncc depth
            if (!conn.sourceDepthSet)
                continue;

            ModGenerator* gen = nullptr;

            ModKey sourceKey = conn.source;
            ModKey targetKey = conn.target;

            // normalize the stepcc to 0-1
            if (sourceKey.id() == ModId::Controller) {
                ModKey::Parameters p = sourceKey.parameters();
                p.step = (conn.sourceDepth <= 0.0f) ? 0.0f :
                    (p.step / conn.sourceDepth);
                sourceKey = ModKey::createCC(p.cc, p.curve, p.smooth, p.step);
            }

            switch (sourceKey.id()) {
            case ModId::Controller:
            case ModId::PerVoiceController:
                gen = genController_.get();
                break;
            case ModId::AmpLFO:
            case ModId::PitchLFO:
            case ModId::FilLFO:
            case ModId::LFO:
                gen = genLFO_.get();
                break;
            case ModId::Envelope:
                gen = genFlexEnvelope_.get();
                break;
            case ModId::AmpEG:
            case ModId::PitchEG:
            case ModId::FilEG:
                gen = genADSREnvelope_.get();
                break;
            case ModId::ChannelAftertouch:
                gen = genChannelAftertouch_.get();
                break;
            case ModId::PolyAftertouch:
                gen = genPolyAftertouch_.get();
                break;
            default:
                resources_.getLogger().log(LogMessage::Warning, "Unknown type of source generator");
                break;
            }

            ASSERT(gen);
            if (!gen)
                continue;

            ModMatrix::SourceId source = mm.registerSource(sourceKey, *gen);
            ModMatrix::TargetId target = mm.registerTarget(targetKey);

            ASSERT(source);
            if (!source) {
                resources_.getLogger().log(LogMessage::Warning, "Failed to register modulation source");
                continue;
            }

            ASSERT(target);
            if (!target) {
                resources_.getLogger().log(LogMessage::Warning, "Failed to register modulation target");
                continue;
            }

            if (!mm.connect(source, target, conn.sourceDepth, conn.sourceDepthMod, conn.velToDepth)) {
                resources_.getLogger().log(LogMessage::Warning, "Failed to connect modulation source and target");
                ASSERTFALSE;
            }
        }
    }

    mm.init();
}

void Synth::setPreloadSize(uint32_t preloadSize) noexcept
{
    Impl& impl = *impl_;
    FilePool& filePool = impl.resources_.getFilePool();

    // fast path
    if (preloadSize == filePool.getPreloadSize())
        return;

    filePool.setPreloadSize(preloadSize);
}

uint32_t Synth::getPreloadSize() const noexcept
{
    Impl& impl = *impl_;
    return impl.resources_.getFilePool().getPreloadSize();
}

void Synth::enableFreeWheeling() noexcept
{
    Impl& impl = *impl_;
    SynthConfig& synthConfig = impl.resources_.getSynthConfig();
    if (!synthConfig.freeWheeling) {
        synthConfig.freeWheeling = true;
        impl.resources_.getLogger().log(LogMessage::Debug, "Enabling freewheeling");
    }
}
void Synth::disableFreeWheeling() noexcept
{
    Impl& impl = *impl_;
    SynthConfig& synthConfig = impl.resources_.getSynthConfig();
    if (synthConfig.freeWheeling) {
        synthConfig.freeWheeling = false;
        impl.resources_.getLogger().log(LogMessage::Debug, "Disabling freewheeling");
    }
}

void Synth::Impl::resetAllControllers(int delay) noexcept
{
    MidiState& midiState = resources_.getMidiState();
    midiState.pitchBendEvent(delay, 0.0f);
    for (int cc = 0; cc < config::numCCs; ++cc)
        midiState.ccEvent(delay, cc, defaultCCValues_[cc]);

    voiceManager_.forEachActiveVoice([&](Voice& voice) {
        voice.registerPitchWheel(delay, 0);
        for (int cc = 0; cc < config::numCCs; ++cc)
            voice.registerCC(delay, cc, defaultCCValues_[cc]);
    });

    for (const LayerPtr& layerPtr : layers_) {
        Layer& layer = *layerPtr;
        for (int cc = 0; cc < config::numCCs; ++cc)
            layer.updateCCState(cc, defaultCCValues_[cc]);
    }

    for (int cc = 0; cc < config::numCCs; ++cc)
        notifyEffectBusesCC(cc, defaultCCValues_[cc]);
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
    for (auto& voice : impl.voiceManager_)
        voice.reset();
    for (int i = 0; i < impl.numOutputs_; ++i) {
        for (auto& effectBus : impl.getEffectBusesForOutput(i))
            if (effectBus)
                effectBus->clear();
    }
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
    return impl.currentUsedCCs_;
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

void Synth::Impl::collectUsedCCsFromRegion(BitArray<config::numCCs>& usedCCs, const Region& region)
{
    collectUsedCCsFromCCMap(usedCCs, region.delayCC);
    collectUsedCCsFromCCMap(usedCCs, region.offsetCC);
    collectUsedCCsFromCCMap(usedCCs, region.endCC);
    collectUsedCCsFromCCMap(usedCCs, region.loopStartCC);
    collectUsedCCsFromCCMap(usedCCs, region.loopEndCC);
    collectUsedCCsFromCCMap(usedCCs, region.amplitudeEG.ccAttack);
    collectUsedCCsFromCCMap(usedCCs, region.amplitudeEG.ccRelease);
    collectUsedCCsFromCCMap(usedCCs, region.amplitudeEG.ccDecay);
    collectUsedCCsFromCCMap(usedCCs, region.amplitudeEG.ccDelay);
    collectUsedCCsFromCCMap(usedCCs, region.amplitudeEG.ccHold);
    collectUsedCCsFromCCMap(usedCCs, region.amplitudeEG.ccStart);
    collectUsedCCsFromCCMap(usedCCs, region.amplitudeEG.ccSustain);

    collectUsedCCsFromCCMap(usedCCs, region.ampVeltrackCC);
    collectUsedCCsFromCCMap(usedCCs, region.pitchVeltrackCC);
    for (const auto& filter: region.filters)
        collectUsedCCsFromCCMap(usedCCs, filter.veltrackCC);

    if (region.pitchEG) {
        collectUsedCCsFromCCMap(usedCCs, region.pitchEG->ccAttack);
        collectUsedCCsFromCCMap(usedCCs, region.pitchEG->ccRelease);
        collectUsedCCsFromCCMap(usedCCs, region.pitchEG->ccDecay);
        collectUsedCCsFromCCMap(usedCCs, region.pitchEG->ccDelay);
        collectUsedCCsFromCCMap(usedCCs, region.pitchEG->ccHold);
        collectUsedCCsFromCCMap(usedCCs, region.pitchEG->ccStart);
        collectUsedCCsFromCCMap(usedCCs, region.pitchEG->ccSustain);
    }

    if (region.filterEG) {
        collectUsedCCsFromCCMap(usedCCs, region.filterEG->ccAttack);
        collectUsedCCsFromCCMap(usedCCs, region.filterEG->ccRelease);
        collectUsedCCsFromCCMap(usedCCs, region.filterEG->ccDecay);
        collectUsedCCsFromCCMap(usedCCs, region.filterEG->ccDelay);
        collectUsedCCsFromCCMap(usedCCs, region.filterEG->ccHold);
        collectUsedCCsFromCCMap(usedCCs, region.filterEG->ccStart);
        collectUsedCCsFromCCMap(usedCCs, region.filterEG->ccSustain);
    }

    for (const LFODescription& lfo : region.lfos) {
        collectUsedCCsFromCCMap(usedCCs, lfo.phaseCC);
        collectUsedCCsFromCCMap(usedCCs, lfo.delayCC);
        collectUsedCCsFromCCMap(usedCCs, lfo.fadeCC);
    }
    for (const FlexEGDescription& flexEG : region.flexEGs) {
        for (const FlexEGPoint& point : flexEG.points) {
            collectUsedCCsFromCCMap(usedCCs, point.ccTime);
            collectUsedCCsFromCCMap(usedCCs, point.ccLevel);
        }
    }
    collectUsedCCsFromCCMap(usedCCs, region.ccConditions);
    collectUsedCCsFromCCMap(usedCCs, region.ccTriggers);
    collectUsedCCsFromCCMap(usedCCs, region.crossfadeCCInRange);
    collectUsedCCsFromCCMap(usedCCs, region.crossfadeCCOutRange);
}

void Synth::Impl::collectUsedCCsFromModulations(BitArray<config::numCCs>& usedCCs, const ModMatrix& mm)
{
    class CCSourceCollector : public ModMatrix::KeyVisitor {
    public:
        explicit CCSourceCollector(BitArray<config::numCCs>& used)
            : used_(used)
        {
        }

        bool visit(const ModKey& key) override
        {
            if (key.id() == ModId::Controller)
                used_.set(key.parameters().cc);
            return true;
        }
        BitArray<config::numCCs>& used_;
    };

    CCSourceCollector vtor(usedCCs);
    mm.visitSources(vtor);
}

BitArray<config::numCCs> Synth::Impl::collectAllUsedCCs()
{
    BitArray<config::numCCs> used;
    for (const LayerPtr& layerPtr : layers_) {
        collectUsedCCsFromRegion(used, layerPtr->getRegion());
        sustainOrSostenuto_.set(layerPtr->region_.sustainCC);
        sustainOrSostenuto_.set(layerPtr->region_.sostenutoCC);
    }
    collectUsedCCsFromModulations(used, resources_.getModMatrix());
    return used;
}

const std::string* Synth::Impl::getKeyLabel(int keyNumber) const
{
    auto it = keyLabelsMap_.find(keyNumber);
    return (it == keyLabelsMap_.end()) ? nullptr : &keyLabels_[it->second].second;
}

void Synth::Impl::setKeyLabel(int keyNumber, std::string name)
{
    auto it = keyLabelsMap_.find(keyNumber);
    if (it != keyLabelsMap_.end())
        keyLabels_[it->second].second = std::move(name);
    else {
        size_t index = keyLabels_.size();
        keyLabels_.emplace_back(keyNumber, std::move(name));
        keyLabelsMap_[keyNumber] = index;
    }
}

const std::string* Synth::Impl::getCCLabel(int ccNumber) const
{
    auto it = ccLabelsMap_.find(ccNumber);
    return (it == ccLabelsMap_.end()) ? nullptr : &ccLabels_[it->second].second;
}

void Synth::Impl::setCCLabel(int ccNumber, std::string name)
{
    auto it = ccLabelsMap_.find(ccNumber);
    if (it != ccLabelsMap_.end())
        ccLabels_[it->second].second = std::move(name);
    else {
        size_t index = ccLabels_.size();
        ccLabels_.emplace_back(ccNumber, std::move(name));
        ccLabelsMap_[ccNumber] = index;
    }
}

const std::string* Synth::Impl::getKeyswitchLabel(int swNumber) const
{
    const LayerTable* table = layerTable_.load(std::memory_order_acquire);
    if (!table)
        return nullptr;

    auto it = table->keyswitchLabelsMap.find(swNumber);
    return (it == table->keyswitchLabelsMap.end()) ? nullptr : &table->keyswitchLabels[it->second].second;
}

void Synth::Impl::setKeyswitchLabel(int swNumber, std::string name)
{
    // While adding, the labels go to the table that the addition publishes
    auto& labels = adding_ ? adding_->table->keyswitchLabels : keyswitchLabels_;
    auto& labelsMap = adding_ ? adding_->table->keyswitchLabelsMap : keyswitchLabelsMap_;
    auto it = labelsMap.find(swNumber);
    if (it != labelsMap.end())
        labels[it->second].second = std::move(name);
    else {
        size_t index = labels.size();
        labels.emplace_back(swNumber, std::move(name));
        labelsMap[swNumber] = index;
    }
}

void Synth::Impl::clearKeyLabels()
{
    keyLabels_.clear();
    keyLabelsMap_.clear();
}

void Synth::Impl::clearCCLabels()
{
    ccLabels_.clear();
    ccLabelsMap_.clear();
}

void Synth::Impl::clearKeyswitchLabels()
{
    keyswitchLabels_.clear();
    keyswitchLabelsMap_.clear();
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
    return impl.keyLabels_;
}

const std::vector<CCNamePair>& Synth::getCCLabels() const noexcept
{
    Impl& impl = *impl_;
    return impl.ccLabels_;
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

} // namespace sfz
