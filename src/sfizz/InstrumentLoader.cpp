// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "InstrumentLoader.h"
#include "Curve.h"
#include "Defaults.h"
#include "FilePool.h"
#include "FlexEGDescription.h"
#include "Layer.h"
#include "Logger.h"
#include "Region.h"
#include "RegionSet.h"
#include "Resources.h"
#include "SIMDHelpers.h"
#include "SfzHelpers.h"
#include "Wavetables.h"
#include "modulations/ModId.h"
#include "modulations/ModKey.h"
#include "modulations/ModMatrix.h"
#include "utility/Base64.h"
#include "utility/Debug.h"
#include "utility/StringViewHelpers.h"
#include "utility/U8Strings.h"
#include <absl/algorithm/container.h>
#include <absl/container/flat_hash_set.h>
#include <absl/memory/memory.h>
#include <absl/strings/str_cat.h>
#include <absl/strings/str_replace.h>
#include <algorithm>
#include <utility>

namespace sfz {

// unless set to permissive, the loader rejects sfz files with errors
static constexpr bool loaderParsesPermissively = true;

InstrumentLoader::InstrumentLoader(Resources& resources)
    : resources_(resources)
{
    parser_.setListener(this);
    effectFactory_.registerStandardEffectTypes();
    effectFactory_.setLogger(&resources_.getLogger());
}

std::unique_ptr<Instrument> InstrumentLoader::load(const Settings& settings, std::shared_ptr<const FileSource> source, absl::FunctionRef<void(Parser&)> parse)
{
    building_ = absl::make_unique<Instrument>(resources_, settings.sampleRate, settings.samplesPerBlock, settings.numVoices);
    currentSet_ = nullptr;
    globalOpcodes_.clear();
    masterOpcodes_.clear();
    groupOpcodes_.clear();
    globalOpcodesLogged_ = false;
    masterOpcodesLogged_ = false;
    groupOpcodesLogged_ = false;
    defaultPath_.clear();
    embeddedSamples_.clear();

    building_->fileSource = source;
    parser_.setFileSource(std::move(source));
    parse(parser_);

    missingFiles_.clear();
    for (const fs::path& file : parser_.getMissingFiles()) {
        std::string path = building_->fileSource->publicPath(file);
        if (!absl::c_linear_search(missingFiles_, path))
            missingFiles_.push_back(std::move(path));
    }

    // permissive parsing for compatibility
    const bool success = loaderParsesPermissively || parser_.getErrorCount() == 0;
    if (!success || building_->layers.empty()) {
        resources_.getLogger().log(LogMessage::Error, "Loading failed");
        parser_.clear();
        embeddedSamples_.clear();
        building_.reset();
        return {};
    }

    finalize(settings);
    return std::move(building_);
}

void InstrumentLoader::onParseFullBlock(const std::string& header, const std::vector<Opcode>& members)
{
    const auto newRegionSet = [&](OpcodeScope level) {
        auto parent = currentSet_;
        while (parent && parent->getLevel() >= level)
            parent = parent->getParent();

        building_->sets.emplace_back(new RegionSet(parent, level));
        currentSet_ = building_->sets.back().get();
    };

    building_->collectMentionedCCs(members);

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

void InstrumentLoader::onParseError(const SourceRange& range, const std::string& message)
{
    const auto relativePath = range.start.filePath->lexically_relative(parser_.originalDirectory());
    resources_.getLogger().log(LogMessage::Error, "Parse error in %s at line %d: %s",
        u8EncodedString(relativePath).c_str(), static_cast<int>(range.start.lineNumber + 1), message.c_str());
}

void InstrumentLoader::onParseWarning(const SourceRange& range, const std::string& message)
{
    const auto relativePath = range.start.filePath->lexically_relative(parser_.originalDirectory());
    resources_.getLogger().log(LogMessage::Warning, "Parse warning in %s at line %d: %s",
        u8EncodedString(relativePath).c_str(), static_cast<int>(range.start.lineNumber + 1), message.c_str());
}

void InstrumentLoader::buildRegion(const std::vector<Opcode>& regionOpcodes)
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

void InstrumentLoader::handleMasterOpcodes(const std::vector<Opcode>& members)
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

void InstrumentLoader::handleGlobalOpcodes(const std::vector<Opcode>& members)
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

void InstrumentLoader::handleGroupOpcodes(const std::vector<Opcode>& members, const std::vector<Opcode>& masterMembers)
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

void InstrumentLoader::handleControlOpcodes(const std::vector<Opcode>& members)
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
        case hash("hint_note_off_releases_oldest"):
            building_->noteOffReleasesOldest = readBool(member, Default::noteOffReleasesOldest);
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

void InstrumentLoader::handleEffectOpcodes(const std::vector<Opcode>& rawMembers)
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

void InstrumentLoader::handleSampleOpcodes(const std::vector<Opcode>& rawMembers)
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

void InstrumentLoader::finalize(const Settings& settings)
{
    FilePool& filePool = resources_.getFilePool();
    WavetablePool wavePool;
    wavePool.setLogger(&resources_.getLogger());

    const fs::path& rootDirectory = parser_.originalDirectory();
    FileLoader loader {
        filePool,
        rootDirectory,
        settings.preloadSize,
        building_->ramBased,
        std::move(embeddedSamples_),
        &resources_.getLogger(),
        building_->fileSource
    };

    building_->rootDirectory = rootDirectory;
    // a string representation used for OSC purposes
    building_->rootPath = u8EncodedString(rootDirectory);

    const bool legacyLevels = settings.legacyLevels;
    building_->legacyLevels = legacyLevels;
    if (legacyLevels) {
        if (!building_->ccDefinedInFile.test(11))
            building_->setDefaultHdcc(11, 1.0f);
    } else {
        // The CCs with an implicit target start at 0 once the file mentions them
        for (int cc : Instrument::implicitCCs) {
            if (building_->ccMentionedInFile.test(cc) && !building_->ccDefinedInFile.test(cc))
                building_->setDefaultHdcc(cc, 0.0f);
        }
    }

    // The set_ccN values, the MIDI state the layers start from and the
    // synth-wide hints are applied when the audio thread switches to the
    // instrument (activateInstrument()), since they touch what it reads.
    building_->applyVoiceHints();

    struct PendingSample {
        uint32_t maxOffset { 0 };
        bool forceFull { false };
        FileDataPtr data;
    };
    absl::flat_hash_map<sfz::FileId, PendingSample> filesToLoad;

    // These regions stay in the instrument, so that the region numbers follow
    // the file, but nothing triggers them
    size_t numMissingSamples = 0;
    const auto disableRegion = [this, &numMissingSamples](Region& region) {
        resources_.getLogger().log(LogMessage::Debug, "Disabling region %d with sample %s",
            region.getId().number(), region.sampleId.filename().c_str());
        region.sampleMissing = true;
        ++numMissingSamples;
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

    absl::flat_hash_set<std::string> missingSamples;

    // Pass 1: resolve sample paths and accumulate maxOffset/forceFull without audio I/O.
    for (const Instrument::LayerPtr& layer : building_->layers) {
        Region& region = layer->getRegion();
        if (!region.isGenerator()) {
            // Nothing is missing if the file gives no sample
            if (region.sampleId.filename().empty()) {
                disableRegion(region);
                continue;
            }

            if (!loader.checkSampleId(region.sampleId)) {
                const std::string path = building_->fileSource->publicPath(rootDirectory / u8Path(region.sampleId.filename()));
                if (missingSamples.insert(path).second)
                    missingFiles_.push_back(path);

                disableRegion(region);
                continue;
            }

            auto& entry = filesToLoad[region.sampleId];
            if (region.isOscillator())
                entry.forceFull = true;
            else
                entry.maxOffset = max(entry.maxOffset, region.getMaxOffset());
        }
    }

    // Pass 2: open and load each unique sample file once.
    for (auto& kv : filesToLoad)
        kv.second.data = loader.loadFile(kv.first, kv.second.maxOffset, kv.second.forceFull);

    // Pass 3: configure regions using the loaded FileData.
    absl::flat_hash_set<const FileData*> uniqueSamples;
    for (const Instrument::LayerPtr& layer : building_->layers) {
        Region& region = layer->getRegion();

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

        if (region.sampleMissing)
            continue;

        FileDataPtr sampleData;

        if (!region.isGenerator()) {
            PendingSample& pending = filesToLoad[region.sampleId];
            if (!pending.data) {
                disableRegion(region);
                continue;
            }

            sampleData = pending.data;
            region.hasWavetableSample = sampleData->information.wavetable.has_value();

            if (sampleData->information.end < config::wavetableMaxFrames) {
                if (!sampleData->fullyLoaded) {
                    sampleData = loader.loadFile(region.sampleId, 0, true);
                    if (!sampleData) {
                        disableRegion(region);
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
                disableRegion(region);
                continue;
            }
        }

        if (region.lastKeyswitch && region.keyswitchLabel)
            building_->keyswitchLabels.set(*region.lastKeyswitch, *region.keyswitchLabel);

        if (region.lastKeyswitchRange) {
            auto& range = *region.lastKeyswitchRange;
            if (region.keyswitchLabel) {
                for (uint8_t note = range.getStart(), end = range.getEnd(); note <= end; note++)
                    building_->keyswitchLabels.set(note, *region.keyswitchLabel);
            }
        }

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
    }

    building_->numPreloadedSamples = uniqueSamples.size();

    if (numMissingSamples > 0) {
        resources_.getLogger().log(LogMessage::Debug, "Disabled %zu out of %zu regions",
            numMissingSamples, building_->layers.size());
    }
    for (const Instrument::LayerPtr& layer : building_->layers) {
        const Region& region = layer->getRegion();
        building_->activations.add(*layer);
        if (!region.sampleMissing)
            building_->voiceManager.setGroupNotePolyphonyRegion(static_cast<int>(region.group), &region);
    }

    building_->collectPreloads();

    // collect all CCs used in regions, with matrix not yet connected
    BitArray<config::numCCs> usedCCs;
    for (const Instrument::LayerPtr& layerPtr : building_->layers) {
        const Region& region = layerPtr->getRegion();
        if (region.sampleMissing)
            continue;

        Instrument::collectUsedCCsFromRegion(usedCCs, region);
        for (const Region::Connection& connection : region.connections) {
            if (connection.sourceDepthSet && connection.source.id() == ModId::Controller)
                usedCCs.set(connection.source.parameters().cc);
        }
    }
    // connect default controllers, except if the file has these CC. The legacy
    // levels only look at the ones used by the regions.
    const auto connectImplicitCC = [](Region& region, const ModKey& source, ModId target) {
        Region::Connection& connection = region.getOrCreateConnection(source, ModKey::createNXYZ(target, region.id));
        connection.sourceDepth = 1.0f;
        connection.implicitCC = true;
    };
    const BitArray<config::numCCs>& takenCCs = legacyLevels ? usedCCs : building_->ccMentionedInFile;
    for (const Instrument::LayerPtr& layerPtr : building_->layers) {
        Region& region = layerPtr->getRegion();
        if (region.sampleMissing)
            continue;

        constexpr unsigned defaultSmoothness = 10;
        if (!takenCCs.test(7))
            connectImplicitCC(region, ModKey::createCC(7, 4, defaultSmoothness, 0), ModId::Amplitude);

        if (!takenCCs.test(10))
            connectImplicitCC(region, ModKey::createCC(10, 1, defaultSmoothness, 0), ModId::Pan);

        if (legacyLevels && !takenCCs.test(11))
            connectImplicitCC(region, ModKey::createCC(11, 4, defaultSmoothness, 0), ModId::Amplitude);
    }

    building_->settingsPerVoice.maxFilters = maxFilters;
    building_->settingsPerVoice.maxEQs = maxEQs;
    building_->settingsPerVoice.maxLFOs = maxLFOs;
    building_->settingsPerVoice.maxFlexEGs = maxFlexEGs;
    building_->settingsPerVoice.havePitchEG = havePitchEG;
    building_->settingsPerVoice.haveFilterEG = haveFilterEG;
    building_->settingsPerVoice.haveAmplitudeLFO = haveAmplitudeLFO;
    building_->settingsPerVoice.havePitchLFO = havePitchLFO;
    building_->settingsPerVoice.haveFilterLFO = haveFilterLFO;

    building_->updateOversampling();
    building_->applySettingsPerVoice();
    building_->addEffectBusesIfNecessary(building_->numOutputs,
        building_->settingsPerVoice.sampleRate, building_->settingsPerVoice.samplesPerBlock);
    for (const auto& outputBuses : building_->effectBuses) {
        for (const auto& bus : outputBuses)
            building_->hasEffects = building_->hasEffects || (bus && bus->numEffects() > 0);
    }
    building_->modMatrix->connectRegions(building_->layers, &resources_.getLogger());

    // cache the set of used CCs and keys for future access
    building_->collectAllUsedCCs();
    building_->usedKeys.clear();
    building_->lastKeyswitches.clear();
    for (int key = 0; key < 128; ++key) {
        if (!building_->activations.forNote(key).empty())
            building_->usedKeys.set(key);

        if (building_->activations.isLastKeyswitch(key))
            building_->lastKeyswitches.set(key);
    }
    building_->makeHeldCCs();
}

} // namespace sfz
