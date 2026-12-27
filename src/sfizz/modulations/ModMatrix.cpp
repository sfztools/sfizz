// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ModMatrix.h"
#include "ModId.h"
#include "ModKey.h"
#include "ModGenerator.h"
#include "sources/ADSREnvelope.h"
#include "sources/ChannelAftertouch.h"
#include "sources/Controller.h"
#include "sources/FlexEnvelope.h"
#include "sources/LFO.h"
#include "sources/PolyAftertouch.h"
#include "../Layer.h"
#include "../Logger.h"
#include "../Region.h"
#include "../Resources.h"
#include "../VoiceManager.h"
#include "Buffer.h"
#include "Config.h"
#include "SIMDHelpers.h"
#include "utility/Debug.h"
#include <absl/container/flat_hash_map.h>
#include <absl/strings/str_cat.h>
#include <absl/strings/string_view.h>
#include <algorithm>
#include <array>
#include <map>
#include <vector>

namespace sfz {

struct ModMatrix::Impl {
    Impl(Resources& resources, VoiceManager& voiceManager, const CurveSet& curves)
        : controllerSource_(resources, voiceManager, curves)
        , lfoSource_(voiceManager)
        , flexEnvelopeSource_(voiceManager)
        , adsrEnvelopeSource_(voiceManager)
        , channelAftertouchSource_(voiceManager, resources.getMidiState())
        , polyAftertouchSource_(voiceManager, resources.getMidiState())
    {
    }

    // The controller source keeps a smoother for each CC modulation of the
    // regions. The other sources keep no state of their own, but find the
    // voices they modulate in the voice manager.
    ControllerSource controllerSource_;
    LFOSource lfoSource_;
    FlexEnvelopeSource flexEnvelopeSource_;
    ADSREnvelopeSource adsrEnvelopeSource_;
    ChannelAftertouchSource channelAftertouchSource_;
    PolyAftertouchSource polyAftertouchSource_;

    /**
     * @brief The generator of a source, or null if it is not a source
     */
    ModGenerator* findGenerator(ModId id) noexcept;

    std::array<ModGenerator*, 6> generators() noexcept
    {
        return { &controllerSource_, &lfoSource_, &flexEnvelopeSource_,
            &adsrEnvelopeSource_, &channelAftertouchSource_, &polyAftertouchSource_ };
    }

    double sampleRate_ {};
    uint32_t samplesPerBlock_ {};

    uint32_t numFrames_ {};
    NumericId<Voice> currentVoiceId_ {};
    NumericId<Region> currentRegionId_ {};

    float currentVoiceTriggerValue_ {};

    struct Source {
        ModKey key;
        ModGenerator* gen {};
        bool bufferReady {};
        bool constant {};
        uint32_t buffer {}; // index in buffers_
    };

    struct ConnectionData {
        float sourceDepth_ {};
        ModKey sourceDepthMod_ {};
        TargetId sourceDepthModId_ {};
        float velToDepth_ {};
    };

    struct Target {
        ModKey key;
        // Ordered by source index: the sources are summed in this order, and a
        // hash map's iteration order depends on the address of its table, so
        // two synths with the same patch could round differently
        std::map<uint32_t, ConnectionData> connectedSources;
        bool bufferReady {};
        bool constant {};
        uint32_t buffer {}; // index in buffers_
    };

    absl::flat_hash_map<ModKey, uint32_t> sourceIndex_;
    absl::flat_hash_map<ModKey, uint32_t> targetIndex_;

    std::vector<uint32_t> sourceIndicesForGlobal_;
    std::vector<uint32_t> targetIndicesForGlobal_;

    // The regions of the matrix have ids from the first to the last one, and
    // the vectors below start from the first
    int firstRegionIdx_ { -1 };
    int maxRegionIdx_ { -1 };
    void registerRegion(NumericId<Region> region) noexcept;
    size_t regionIndex(NumericId<Region> region) const noexcept
    {
        const auto index = static_cast<size_t>(region.number() - firstRegionIdx_);
        ASSERT(index < sourceIndicesForRegion_.size());
        return index;
    }
    std::vector<std::vector<uint32_t>> sourceIndicesForRegion_;
    std::vector<std::vector<uint32_t>> targetIndicesForRegion_;

    std::vector<Source> sources_;
    std::vector<Target> targets_;

    // The buffers of the global sources and targets, then those of the region
    // of the current voice. A single voice is processed at a time, so all the
    // regions share the latter.
    std::vector<Buffer<float>> buffers_;
    // The per-note CCs of the current voice, for one connection at a time
    Buffer<float> perNoteBuffer_;
    absl::Span<float> getBuffer(uint32_t index) noexcept { return { buffers_[index].data(), numFrames_ }; }
};

void ModMatrix::Impl::registerRegion(NumericId<Region> region) noexcept
{
    if (!region)
        return;

    firstRegionIdx_ = firstRegionIdx_ < 0 ? region.number() : std::min(firstRegionIdx_, region.number());
    maxRegionIdx_ = std::max(maxRegionIdx_, region.number());
}

ModGenerator* ModMatrix::Impl::findGenerator(ModId id) noexcept
{
    switch (id) {
    case ModId::Controller:
    case ModId::PerVoiceController:
        return &controllerSource_;
    case ModId::AmpLFO:
    case ModId::PitchLFO:
    case ModId::FilLFO:
    case ModId::LFO:
        return &lfoSource_;
    case ModId::Envelope:
        return &flexEnvelopeSource_;
    case ModId::AmpEG:
    case ModId::PitchEG:
    case ModId::FilEG:
        return &adsrEnvelopeSource_;
    case ModId::ChannelAftertouch:
        return &channelAftertouchSource_;
    case ModId::PolyAftertouch:
        return &polyAftertouchSource_;
    default:
        return nullptr;
    }
}

ModMatrix::ModMatrix(Resources& resources, VoiceManager& voiceManager, const CurveSet& curves)
    : impl_(new Impl(resources, voiceManager, curves))
{
    setSampleRate(config::defaultSampleRate);
    setSamplesPerBlock(config::defaultSamplesPerBlock);
}

ModMatrix::~ModMatrix()
{
}

void ModMatrix::setSampleRate(double sampleRate)
{
    Impl& impl = *impl_;

    if (impl.sampleRate_ == sampleRate)
        return;

    impl.sampleRate_ = sampleRate;

    for (ModGenerator* generator : impl.generators())
        generator->setSampleRate(sampleRate);
}

void ModMatrix::setSamplesPerBlock(unsigned samplesPerBlock)
{
    Impl& impl = *impl_;

    if (impl.samplesPerBlock_ == samplesPerBlock)
        return;

    impl.samplesPerBlock_ = samplesPerBlock;

    for (ModGenerator* generator : impl.generators())
        generator->setSamplesPerBlock(samplesPerBlock);

    for (Buffer<float>& buffer : impl.buffers_)
        buffer.resize(samplesPerBlock);

    impl.perNoteBuffer_.resize(samplesPerBlock);
}

void ModMatrix::connectRegions(absl::Span<const std::unique_ptr<Layer>> layers, Logger* logger)
{
    for (const std::unique_ptr<Layer>& layer : layers) {
        const Region& region = layer->getRegion();
        if (region.sampleMissing)
            continue;

        for (const Region::Connection& conn : region.connections) {
            // skip CC connections which only carry smoothcc/stepcc/curvecc
            // parameters and were never given an explicit oncc depth
            if (!conn.sourceDepthSet)
                continue;

            ModKey sourceKey = conn.source;
            ModKey targetKey = conn.target;

            // normalize the stepcc to 0-1
            if (sourceKey.id() == ModId::Controller) {
                ModKey::Parameters p = sourceKey.parameters();
                p.step = (conn.sourceDepth <= 0.0f) ? 0.0f :
                    (p.step / conn.sourceDepth);
                sourceKey = ModKey::createCC(p.cc, p.curve, p.smooth, p.step);
            }

            ModGenerator* gen = impl_->findGenerator(sourceKey.id());
            ASSERT(gen);
            if (!gen) {
                if (logger)
                    logger->log(LogMessage::Warning, "Unknown type of source generator");
                continue;
            }

            const SourceId source = registerSource(sourceKey, *gen);
            const TargetId target = registerTarget(targetKey);

            ASSERT(source);
            if (!source) {
                if (logger)
                    logger->log(LogMessage::Warning, "Failed to register modulation source");
                continue;
            }

            ASSERT(target);
            if (!target) {
                if (logger)
                    logger->log(LogMessage::Warning, "Failed to register modulation target");
                continue;
            }

            if (!connect(source, target, conn.sourceDepth, conn.sourceDepthMod, conn.velToDepth)) {
                if (logger)
                    logger->log(LogMessage::Warning, "Failed to connect modulation source and target");
                ASSERTFALSE;
            }
        }
    }

    init();
}

void ModMatrix::resetSmoothers()
{
    impl_->controllerSource_.resetSmoothers();
}

ModMatrix::SourceId ModMatrix::registerSource(const ModKey& key, ModGenerator& gen)
{
    Impl& impl = *impl_;

    auto it = impl.sourceIndex_.find(key);
    if (it != impl.sourceIndex_.end()) {
        ASSERT(&gen == impl.sources_[it->second].gen);
        return SourceId(it->second);
    }

    SourceId id(static_cast<int>(impl.sources_.size()));
    impl.sources_.emplace_back();

    Impl::Source &source = impl.sources_.back();
    source.key = key;
    source.gen = &gen;
    source.bufferReady = false;

    impl.sourceIndex_[key] = id.number();
    impl.registerRegion(key.region());

    return id;
}

ModMatrix::TargetId ModMatrix::registerTarget(const ModKey& key)
{
    Impl& impl = *impl_;

    auto it = impl.targetIndex_.find(key);
    if (it != impl.targetIndex_.end())
        return TargetId(it->second);

    TargetId id(static_cast<int>(impl.targets_.size()));
    impl.targets_.emplace_back();

    Impl::Target &target = impl.targets_.back();
    target.key = key;
    target.bufferReady = false;

    impl.targetIndex_[key] = id.number();
    impl.registerRegion(key.region());

    return id;
}

ModMatrix::SourceId ModMatrix::findSource(const ModKey& key) const
{
    Impl& impl = *impl_;

    auto it = impl.sourceIndex_.find(key);
    if (it == impl.sourceIndex_.end())
        return {};

    return SourceId(it->second);
}

ModMatrix::TargetId ModMatrix::findTarget(const ModKey& key) const
{
    Impl& impl = *impl_;

    auto it = impl.targetIndex_.find(key);
    if (it == impl.targetIndex_.end())
        return {};

    return TargetId(it->second);
}

bool ModMatrix::connect(SourceId sourceId, TargetId targetId, float sourceDepth, const ModKey& sourceDepthMod, float velToDepth)
{
    Impl& impl = *impl_;
    unsigned sourceIndex = sourceId.number();
    unsigned targetIndex = targetId.number();

    if (sourceIndex >= impl.sources_.size() || targetIndex >= impl.targets_.size())
        return false;

    TargetId sourceDepthModId;
    // We need to register the target _before_ taking a reference to target.connectedSources
    // because if the targets_ vector is reallocated, all targets' connected sources will be moved
    // and conn will point to freed memory.
    if (sourceDepthMod)
        sourceDepthModId = registerTarget(sourceDepthMod);

    Impl::Target& target = impl.targets_[targetIndex];
    Impl::ConnectionData& conn = target.connectedSources[sourceIndex];
    conn.sourceDepth_ = sourceDepth;
    conn.sourceDepthMod_ = sourceDepthMod;

    if (sourceDepthModId.valid())
        conn.sourceDepthModId_ = sourceDepthModId;

    conn.velToDepth_ = velToDepth;

    return true;
}

void ModMatrix::init()
{
    Impl& impl = *impl_;

    if (impl.maxRegionIdx_ >= 0) {
        const size_t numRegions = impl.maxRegionIdx_ - impl.firstRegionIdx_ + 1;
        impl.sourceIndicesForRegion_.resize(numRegions);
        impl.targetIndicesForRegion_.resize(numRegions);
    }

    for (unsigned i = 0; i < impl.sources_.size(); ++i) {
        Impl::Source& source = impl.sources_[i];
        const int flags = source.key.flags();
        if (flags & kModIsPerCycle) {
            ASSERT(!source.key.region());
            source.gen->init(source.key, {}, 0);
            impl.sourceIndicesForGlobal_.push_back(i);
        }
        else if (flags & kModIsPerVoice) {
            ASSERT(source.key.region());
            impl.sourceIndicesForRegion_[impl.regionIndex(source.key.region())].push_back(i);
        }
    }

    for (unsigned i = 0; i < impl.targets_.size(); ++i) {
        Impl::Target& target = impl.targets_[i];
        const int flags = target.key.flags();
        if (flags & kModIsPerCycle) {
            ASSERT(!target.key.region());
            impl.targetIndicesForGlobal_.push_back(i);
        }
        else if (flags & kModIsPerVoice) {
            ASSERT(target.key.region());
            impl.targetIndicesForRegion_[impl.regionIndex(target.key.region())].push_back(i);
        }
    }

    // Number the buffers, and make as many as the largest region needs
    uint32_t numGlobal = 0;
    for (auto idx : impl.sourceIndicesForGlobal_)
        impl.sources_[idx].buffer = numGlobal++;
    for (auto idx : impl.targetIndicesForGlobal_)
        impl.targets_[idx].buffer = numGlobal++;

    uint32_t numBuffers = numGlobal;
    for (size_t region = 0; region < impl.sourceIndicesForRegion_.size(); ++region) {
        uint32_t next = numGlobal;
        for (auto idx : impl.sourceIndicesForRegion_[region])
            impl.sources_[idx].buffer = next++;
        for (auto idx : impl.targetIndicesForRegion_[region])
            impl.targets_[idx].buffer = next++;

        numBuffers = std::max(numBuffers, next);
    }

    impl.buffers_.resize(numBuffers);
    for (Buffer<float>& buffer : impl.buffers_)
        buffer.resize(impl.samplesPerBlock_);
}

void ModMatrix::initVoice(NumericId<Voice> voiceId, NumericId<Region> regionId, unsigned delay)
{
    Impl& impl = *impl_;
    ASSERT(regionId);

    const auto idNumber = impl.regionIndex(regionId);
    for (auto idx: impl.sourceIndicesForRegion_[idNumber]) {
        const Impl::Source& source = impl.sources_[idx];
        source.gen->init(source.key, voiceId, delay);
    }
}

void ModMatrix::releaseVoice(NumericId<Voice> voiceId, NumericId<Region> regionId, unsigned delay)
{
    Impl& impl = *impl_;

    ASSERT(regionId);

    const auto idNumber = impl.regionIndex(regionId);
    for (auto idx: impl.sourceIndicesForRegion_[idNumber]) {
        const Impl::Source& source = impl.sources_[idx];
        source.gen->release(source.key, voiceId, delay);
    }
}

void ModMatrix::cancelRelease(NumericId<Voice> voiceId, NumericId<Region> regionId, unsigned delay)
{
    Impl& impl = *impl_;

    ASSERT(regionId);

    const auto idNumber = impl.regionIndex(regionId);
    for (auto idx: impl.sourceIndicesForRegion_[idNumber]) {
        const Impl::Source& source = impl.sources_[idx];
        source.gen->cancelRelease(source.key, voiceId, delay);
    }
}

void ModMatrix::beginCycle(unsigned numFrames)
{
    Impl& impl = *impl_;

    impl.numFrames_ = numFrames;

    for (auto idx: impl.sourceIndicesForGlobal_) {
        Impl::Source& source = impl.sources_[idx];
        source.bufferReady = false;
    }
    for (auto idx: impl.targetIndicesForGlobal_) {
        Impl::Target& target = impl.targets_[idx];
        target.bufferReady = false;
    }
}

void ModMatrix::endCycle()
{
    Impl& impl = *impl_;

    for (auto idx: impl.sourceIndicesForGlobal_) {
        Impl::Source& source = impl.sources_[idx];
        if (!source.bufferReady) {
            absl::Span<float> buffer = impl.getBuffer(source.buffer);
            const ModGenerator::Discarded discarded = source.gen->generateDiscarded(source.key, {}, buffer);
            source.bufferReady = discarded.filled;
            source.constant = discarded.constant;
        }
    }

    impl.numFrames_ = 0;
}

void ModMatrix::beginVoice(NumericId<Voice> voiceId, NumericId<Region> regionId, float triggerValue)
{
    Impl& impl = *impl_;

    impl.currentVoiceId_ = voiceId;
    impl.currentRegionId_ = regionId;

    impl.currentVoiceTriggerValue_ = triggerValue;

    ASSERT(regionId);

    const auto idNumber = impl.regionIndex(regionId);
    for (auto idx: impl.sourceIndicesForRegion_[idNumber]) {
        Impl::Source& source = impl.sources_[idx];
        source.bufferReady = false;
    }

    for (auto idx: impl.targetIndicesForRegion_[idNumber]) {
        Impl::Target& target = impl.targets_[idx];
        target.bufferReady = false;
    }
}

void ModMatrix::endVoice()
{
    Impl& impl = *impl_;
    const NumericId<Voice> voiceId = impl.currentVoiceId_;
    const NumericId<Region> regionId = impl.currentRegionId_;

    ASSERT(regionId);

    const auto idNumber = impl.regionIndex(regionId);

    for (auto idx: impl.sourceIndicesForRegion_[idNumber]) {
        Impl::Source& source = impl.sources_[idx];
        if (!source.bufferReady) {
            absl::Span<float> buffer = impl.getBuffer(source.buffer);
            // A discarded source which filled its buffer must not be generated
            // a second time: a discarded LFO further in the loop reads its
            // rate and phase targets, which this source may feed.
            const ModGenerator::Discarded discarded = source.gen->generateDiscarded(source.key, voiceId, buffer);
            source.bufferReady = discarded.filled;
            source.constant = discarded.constant;
        }
    }

    impl.currentVoiceId_ = {};
    impl.currentRegionId_ = {};

    impl.currentVoiceTriggerValue_ = 0.0f;
}

static bool allZero(const Modulation& values, uint32_t numFrames) noexcept
{
    if (values.constant)
        return values[0] == 0.0f;

    for (uint32_t i = 0; i < numFrames; ++i) {
        if (values[i] != 0.0f)
            return false;
    }

    return true;
}

/**
 * @brief Add or multiply a source into the buffer of a target, depending on
 * the target flags. The first source replaces the contents of the buffer.
 */
static void combineSource(int targetFlags, bool isFirstSource, float sourceDepth, const Modulation& sourceDepthMod, absl::Span<const float> sourceBuffer, absl::Span<float> buffer) noexcept
{
    const auto numFrames = static_cast<uint32_t>(buffer.size());

    if (isFirstSource) {
        if (sourceDepth == 1 && !sourceDepthMod)
            copy(absl::Span<const float>(sourceBuffer), buffer);
        else if (!sourceDepthMod) {
            for (uint32_t i = 0; i < numFrames; ++i)
                buffer[i] = sourceDepth * sourceBuffer[i];
        }
        else if (targetFlags & kModIsMultiplicative) {
            for (uint32_t i = 0; i < numFrames; ++i)
                buffer[i] = (sourceDepth * sourceDepthMod[i]) * sourceBuffer[i];
        }
        else {
            ASSERT(targetFlags & kModIsAdditive);
            for (uint32_t i = 0; i < numFrames; ++i)
                buffer[i] = (sourceDepth + sourceDepthMod[i]) * sourceBuffer[i];
        }
    }
    else {
        if (targetFlags & kModIsMultiplicative) {
            if (!sourceDepthMod)
                multiplyMul1<float>(sourceDepth, sourceBuffer, buffer);
            else {
                for (uint32_t i = 0; i < numFrames; ++i)
                    buffer[i] *= (sourceDepth * sourceDepthMod[i]) * sourceBuffer[i];
            }
        }
        else {
            ASSERT(targetFlags & kModIsAdditive);
            if (!sourceDepthMod)
                multiplyAdd1<float>(sourceDepth, sourceBuffer, buffer);
            else {
                for (uint32_t i = 0; i < numFrames; ++i)
                    buffer[i] += (sourceDepth + sourceDepthMod[i]) * sourceBuffer[i];
            }
        }
    }
}

Modulation ModMatrix::getModulation(TargetId targetId)
{
    if (!validTarget(targetId))
        return {};

    Impl& impl = *impl_;
    const NumericId<Region> regionId = impl.currentRegionId_;
    const float triggerValue = impl.currentVoiceTriggerValue_;
    const uint32_t targetIndex = targetId.number();
    Impl::Target &target = impl.targets_[targetIndex];
    const int targetFlags = target.key.flags();

    const uint32_t numFrames = impl.numFrames_;
    absl::Span<float> buffer = impl.getBuffer(target.buffer);

    // only accept per-voice targets of the same region
    if ((targetFlags & kModIsPerVoice) && regionId != target.key.region())
        return {};

    // check if already processed
    if (target.bufferReady)
        return { buffer.data(), target.constant };

    // set the ready flag to prevent a cycle
    // in case there is, be sure to initialize the buffer
    target.bufferReady = true;
    target.constant = false;

    // the target is constant over the block if all its sources and their
    // depth modulations are
    bool targetConstant = true;

    auto sourcesPos = target.connectedSources.begin();
    auto sourcesEnd = target.connectedSources.end();
    bool isFirstSource = true;

    // generate sources in their dedicated buffers
    // then add or multiply, depending on target flags
    while (sourcesPos != sourcesEnd) {
        Impl::Source &source = impl.sources_[sourcesPos->first];
        const int sourceFlags = source.key.flags();

        // only accept per-voice sources of the same region
        bool useThisSource = true;
        if (sourceFlags & kModIsPerVoice)
            useThisSource = (regionId == source.key.region());

        float sourceDepth = sourcesPos->second.sourceDepth_;
        Modulation sourceDepthMod;
        if (useThisSource) {
            if (sourceFlags & kModIsPerVoice) {
                const float velToDepth = sourcesPos->second.velToDepth_;
                sourceDepth += triggerValue * velToDepth;
            }

            sourceDepthMod = getModulation(sourcesPos->second.sourceDepthModId_);

            // A connection to an additive target which adds nothing for the
            // whole cycle, with a depth of zero and its depth controllers at
            // rest, leaves its source alone. If nothing else reads the source,
            // endVoice() moves it on with generateDiscarded(). On a
            // multiplicative target, a depth of zero is a gain of zero.
            if ((targetFlags & kModIsAdditive) && sourceDepth == 0.0f
                && (!sourceDepthMod || allZero(sourceDepthMod, numFrames)))
                useThisSource = false;
        }

        if (useThisSource) {
            absl::Span<float> sourceBuffer = impl.getBuffer(source.buffer);

            // unless source is already done, process it
            if (!source.bufferReady) {
                source.constant = source.gen->generate(source.key, impl.currentVoiceId_, sourceBuffer);
                source.bufferReady = true;
            }
            targetConstant = targetConstant && source.constant && sourceDepthMod.constant;

            combineSource(targetFlags, isFirstSource, sourceDepth, sourceDepthMod, sourceBuffer, buffer);
            isFirstSource = false;

            // the common controllers also apply to each voice with the CCs of
            // its note
            bool constant = true;
            absl::Span<float> perNoteBuffer { impl.perNoteBuffer_.data(), numFrames };
            if (source.key.id() == ModId::Controller && (targetFlags & kModIsPerVoice)
                && impl.controllerSource_.generatePerNote(source.key, impl.currentVoiceId_, perNoteBuffer, constant)) {
                combineSource(targetFlags, false, sourceDepth, sourceDepthMod, perNoteBuffer, buffer);
                targetConstant = targetConstant && constant;
            }
        }

        ++sourcesPos;
    }

    // if there were no source, fill output with the neutral element
    if (isFirstSource) {
        if (targetFlags & kModIsMultiplicative)
            fill(buffer, 1.0f);
        else {
            ASSERT(targetFlags & kModIsAdditive);
            fill(buffer, 0.0f);
        }
    }

    target.constant = targetConstant;
    return { buffer.data(), targetConstant };
}

bool ModMatrix::validTarget(TargetId id) const
{
    return static_cast<unsigned>(id.number()) < impl_->targets_.size();
}

bool ModMatrix::validSource(SourceId id) const
{
    return static_cast<unsigned>(id.number()) < impl_->sources_.size();
}

std::string ModMatrix::toDotGraph() const
{
    const Impl& impl = *impl_;

    struct Edge {
        std::string source;
        std::string target;
    };

    // collect all connections as string pairs
    std::vector<Edge> edges;
    for (const Impl::Target& target : impl.targets_) {
        for (const auto& cs : target.connectedSources) {
            const Impl::Source& source = impl.sources_[cs.first];
            Edge e;
            e.source = source.key.toString();
            e.target = target.key.toString();
            edges.push_back(std::move(e));
        }
    }

    // alphabetic sort, to produce stable output for unit testing
    auto compare = [](const Edge& a, const Edge& b) -> bool {
        std::pair<absl::string_view, absl::string_view> aa{a.source, a.target};
        std::pair<absl::string_view, absl::string_view> bb{b.source, b.target};
        return aa < bb;
    };
    std::sort(edges.begin(), edges.end(), compare);

    // write dot graph
    std::string dot;
    dot.reserve(1024);
    absl::StrAppend(&dot, "digraph {" "\n");
    for (const Edge& e : edges) {
        absl::StrAppend(&dot, "\t" "\"", e.source, "\""
                        " -> " "\"", e.target, "\"" "\n");
    }
    absl::StrAppend(&dot, "}" "\n");
    return dot;
}

bool ModMatrix::visitSources(KeyVisitor& vtor) const
{
    const Impl& impl = *impl_;

    for (const Impl::Source& item : impl.sources_) {
        if (!vtor.visit(item.key))
            return false;
    }

    return true;
}

bool ModMatrix::visitTargets(KeyVisitor& vtor) const
{
    const Impl& impl = *impl_;

    for (const Impl::Target& item : impl.targets_) {
        if (!vtor.visit(item.key))
            return false;
    }

    return true;
}

} // namespace sfz
