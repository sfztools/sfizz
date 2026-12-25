// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "../utility/NumericId.h"
#include <absl/types/span.h>
#include <string>
#include <memory>
#include <cstdint>

namespace sfz {

class CurveSet;
class Logger;
class ModKey;
class ModGenerator;
class Resources;
class Voice;
struct Layer;
struct Region;
struct VoiceManager;

/**
 * @brief Modulation matrix
 */
/**
 * @brief The modulation of a target for the current block
 */
struct Modulation {
    // Values for each frame, or null if the target doesn't apply
    float* data { nullptr };
    // Whether every value of `data` is the same over the block
    bool constant { true };

    explicit operator bool() const noexcept { return data != nullptr; }
    float operator[](size_t i) const noexcept { return data[i]; }
    absl::Span<float> span(size_t numFrames) const noexcept { return { data, data ? numFrames : 0 }; }
    // The first value, or `neutral` if the target doesn't apply
    float valueOr(float neutral) const noexcept { return data ? data[0] : neutral; }
};

class ModMatrix {
public:
    /**
     * @param voiceManager the voices of the instrument
     * @param curves the curves of the instrument
     */
    ModMatrix(Resources& resources, VoiceManager& voiceManager, const CurveSet& curves);
    ~ModMatrix();

    struct SourceIdTag;
    struct TargetIdTag;

    //! Identifier of a modulation source
    typedef NumericId<SourceIdTag> SourceId;

    //! Identifier of a modulation target
    typedef NumericId<TargetIdTag> TargetId;

    /**
     * @brief Reset the matrix to the empty state.
     */
    void clear();

    /**
     * @brief Change the sample rate.
     *
     * @param sampleRate new sample rate
     */
    void setSampleRate(double sampleRate);

    /**
     * @brief Resize the modulation buffers.
     *
     * @param samplesPerBlock new block size
     */
    void setSamplesPerBlock(unsigned samplesPerBlock);

    /**
     * @brief Connect the modulations of the regions. Call it once.
     */
    void connectRegions(absl::Span<const std::unique_ptr<Layer>> layers, Logger* logger = nullptr);

    /**
     * @brief Set the smoothed controllers to their current values
     *
     * @param cycle the last cycle, for the next one to go on from here
     */
    void resetSmoothers(uint64_t cycle);

    /**
     * @brief Look up a source by key.
     *
     * @param key source key
     */
    SourceId findSource(const ModKey& key) const;

    /**
     * @brief Look up a target by key.
     *
     * @param key target key
     */
    TargetId findTarget(const ModKey& key) const;

    /**
     * @brief Reinitialize modulation source for a given voice.
     * This must be called first after a voice enters active state.
     */
    void initVoice(NumericId<Voice> voiceId, NumericId<Region> regionId, unsigned delay);

    /**
     * @brief Release modulation source for a given voice.
     * This must be called when a voice enters released state.
     */
    void releaseVoice(NumericId<Voice> voiceId, NumericId<Region> regionId, unsigned delay);

    /**
     * @brief Cancel release for a given voice.
     */
    void cancelRelease(NumericId<Voice> voiceId, NumericId<Region> regionId, unsigned delay);

    /**
     * @brief Start modulation processing for the entire cycle, if the matrix
     * does not take part in it already.
     * This clears all the buffers. The instrument numbers its cycles: a matrix
     * whose voices did not play in the last one starts from the current
     * controller values.
     *
     * @param cycle
     * @param numFrames
     */
    void beginCycle(uint64_t cycle, unsigned numFrames);

    /**
     * @brief End modulation processing for the entire cycle, if the matrix
     * takes part in it and did not end it yet.
     * This performs a dummy run of any unused modulations.
     *
     * @param cycle
     */
    void endCycle(uint64_t cycle);

    /**
     * @brief Start modulation processing for a given voice.
     * This clears all the buffers which are per-voice.
     *
     * @param voiceId the identifier of the current voice
     * @param regionId the identifier of the region of the current voice
     * @param triggerValue the velocity of the current voice
     */
    void beginVoice(NumericId<Voice> voiceId, NumericId<Region> regionId, float triggerValue);

    /**
     * @brief End modulation processing for a given voice.
     * This performs a dummy run of any unused modulations which are per-cycle.
     */
    void endVoice();

    /**
     * @brief Get the modulation of the given target for this block.
     * If the target does not exist, its data is null.
     *
     * @param targetId identifier of the modulation target
     */
    Modulation getModulation(TargetId targetId);

    /**
     * @brief Get the modulation of the given target for this block.
     * Same as `getModulation`, but accepting a key directly.
     *
     * @param targetKey key of the modulation target
     */
    Modulation getModulationByKey(const ModKey& targetKey)
        { return getModulation(findTarget(targetKey)); }

    /**
     * @brief Return whether the target identifier is valid.
     *
     * @param id
     */
    bool validTarget(TargetId id) const;

    /**
     * @brief Return whether the source identifier is valid.
     *
     * @param id
     */
    bool validSource(SourceId id) const;

    /**
     * @brief Get a representation of the matrix written as a Dot graph.
     */
    std::string toDotGraph() const;

    class KeyVisitor {
    public:
        virtual ~KeyVisitor() {}
        /**
         * @brief Visit a key of the modulation matrix.
         *
         * @param key
         * @return true to continue visiting, false to stop
         */
        virtual bool visit(const ModKey& key) = 0;
    };

    /**
     * @brief Visit the keys of all the sources in the matrix.
     *
     * @param vtor a visitor object
     * @return last return code from the visitor
     */
    bool visitSources(KeyVisitor& vtor) const;

    /**
     * @brief Visit the keys of all the sources in the matrix.
     *
     * @param vtor a visitor object
     * @return last return code from the visitor
     */
    bool visitTargets(KeyVisitor& vtor) const;

private:
    /**
     * @brief Register a modulation source inside the matrix.
     * If it is already present, it just returns the existing id.
     *
     * @note Might move the sources_ vector.
     *
     * @param key source key
     * @param gen generator
     * @param flags source flags
     */
    SourceId registerSource(const ModKey& key, ModGenerator& gen);

    /**
     * @brief Register a modulation target inside the matrix.
     *
     * @note Might move the targets_ vector.
     *
     * @param key target key
     * @param region target region
     * @param flags target flags
     */
    TargetId registerTarget(const ModKey& key);

    /**
     * @brief Connect a source and a destination inside the matrix.
     *
     * @param sourceId source of the connection
     * @param targetId target of the connection
     * @param sourceDepth amount which multiplies the source output
     * @param sourceDepthMod optional modulation which adds to the source depth
     * @param velToDepth amount which full velocity adds to the source depth
     * @return true if the connection was successfully made, otherwise false
     */
    bool connect(SourceId sourceId, TargetId targetId, float sourceDepth, const ModKey& sourceDepthMod, float velToDepth);

    /**
     * @brief Reinitialize modulation sources overall.
     * This must be called once after setting up the matrix.
     */
    void init();

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace sfz
