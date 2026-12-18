// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "utility/NumericId.h"
#include <absl/types/span.h>
#include <cstdint>

namespace sfz {

class ModKey;
class Voice;

/**
 * @brief Generator for modulation sources
 */
class ModGenerator {
public:
    virtual ~ModGenerator() {}

    /**
     * @brief Set the sample rate
     */
    virtual void setSampleRate(double sampleRate) { (void)sampleRate; }

    /**
     * @brief Set the maximum block size
     */
    virtual void setSamplesPerBlock(unsigned count) { (void)count; }

    /**
     * @brief Initialize the generator.
     *
     * @param sourceKey identifier of the source to initialize
     * @param voiceId the particular voice to initialize, if per-voice
     * @param delay the frame time when it happens
     */
    virtual void init(const ModKey& sourceKey, NumericId<Voice> voiceId, unsigned delay) = 0;

    /**
     * @brief Send the generator a release notification.
     *
     * @param sourceKey identifier of the source to release
     * @param voiceId the particular voice to initialize, if per-voice
     * @param delay the frame time when it happens
     */
    virtual void release(const ModKey& sourceKey, NumericId<Voice> voiceId, unsigned delay) { (void)sourceKey; (void)voiceId; (void)delay; }

    /**
     * @brief Cancel the release and get back into sustain
     *
     * @param sourceKey identifier of the source to release
     * @param voiceId the particular voice to initialize, if per-voice
     * @param delay the frame time when it happens
     */
    virtual void cancelRelease(const ModKey& sourceKey, NumericId<Voice> voiceId, unsigned delay) { (void)sourceKey; (void)voiceId; (void)delay; }

    /**
     * @brief Generate a cycle of the modulator
     *
     * @param sourceKey source key
     * @param voiceNum voice number if the generator is per-voice, otherwise undefined
     * @param buffer output buffer
     * @return true if every value of the buffer is the same. Returning false
     *         is always correct, but it makes the consumers process the
     *         buffer frame by frame.
     */
    virtual bool generate(const ModKey& sourceKey, NumericId<Voice> voiceNum, absl::Span<float> buffer) = 0;

    /**
     * @brief Result of a discarded generation: whether the buffer holds the
     * cycle's data, and whether every value of it is the same.
     */
    struct Discarded {
        bool filled;
        bool constant;
    };

    /**
     * @brief Advance the generator by a number of frames
     * This is called instead of `generate` in case the output is discarded.
     * It can be overriden with a faster implementation if wanted.
     *
     * @param sourceKey source key
     * @param voiceNum voice number if the generator is per-voice, otherwise undefined
     * @param buffer writable spare buffer, contents will be discarded
     * @return a source whose buffer is filled must not be generated a second
     *         time in the same cycle: a discarded LFO further in the loop
     *         reads its modulation targets, which this source may feed.
     */
    virtual Discarded generateDiscarded(const ModKey& sourceKey, NumericId<Voice> voiceNum, absl::Span<float> buffer)
    {
        const bool constant = generate(sourceKey, voiceNum, buffer);
        return { true, constant };
    }
};

} // namespace sfz
