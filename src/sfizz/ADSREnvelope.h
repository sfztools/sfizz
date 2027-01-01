// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "Region.h"
#include "MidiState.h"
#include "utility/LeakDetector.h"
#include <absl/types/optional.h>
#include <absl/types/span.h>
namespace sfz {
/**
 * @brief Describe an attack/delay/sustain/release envelope that can
 * produce its coefficient in a blockwise manner for SIMD-type operations.
 */

class ADSREnvelope {
public:
    using Float = float;

    explicit ADSREnvelope(const MidiState& state)
    : midiState_(state) {}
    /**
     * @brief Resets the ADSR envelope given a Region, the current midi state, and a delay and
     * trigger velocity
     *
     * @param desc
     * @param region
     * @param curveSet the curves of the instrument the region belongs to
     * @param delay
     * @param velocity
     * @param sampleRate
     * @param perNoteNumber the note whose per-note CCs apply, or -1
     */
    void reset(const EGDescription& desc, const Region& region, const CurveSet& curveSet, int delay, float velocity, float sampleRate, int perNoteNumber = -1) noexcept;
    /**
     * @brief Reset the envelope to idle and release references to the instrument.
     */
    void clear() noexcept;
    /**
     * @brief Get the next block of values for the envelope.
     *
     * @param output
     * @return true if every value of the block is the same
     */
    bool getBlock(absl::Span<Float> output) noexcept;
    /**
     * @brief Set the release time for the envelope, optionally overriding the release shape.
     *        The override is deferred until the release actually starts (enterRelease).
     *
     * @param timeInSeconds
     * @param shape if provided, overrides the release shape for this transition;
     *              if nullopt, the release uses exponential decay (no shape)
     */
    void setReleaseTime(Float timeInSeconds, absl::optional<Float> shape = absl::nullopt) noexcept;
    /**
     * @brief Start the envelope release after a delay.
     *
     * @param releaseDelay the delay before releasing in samples
     */
    void startRelease(int releaseDelay) noexcept;
    /**
     * @brief Cancel a release and get back into sustain.
     *
     * @param delay
     */
    void cancelRelease(int delay) noexcept;
    /**
     * @brief Is the envelope smoothing?
     *
     * @return true
     * @return false
     */
    bool isSmoothing() const noexcept { return currentState != State::Done; }
    /**
     * @brief Is the envelope released?
     *
     * @return true
     * @return false
     */
    bool isReleased() const noexcept { return currentState >= State::Release || shouldRelease; }
    /**
     * @brief Get the remaining delay samples
     *
     * @return int
     */
    int getRemainingDelay() const noexcept { return delay; }

    /**
     * @brief Stop dynamic updates of the EG values.
     *
     */
    void stopDynamicUpdates() { dynamic_ = false; }

private:
    struct SegmentShape {
        bool enabled { false };
        double duration { 1 };
        double rate { 1 };
        double offset { 0 };
        double curve { 0 };
        Float start { 0 };
        int position { 0 };
    };

    struct PendingRelease {
        Float timeInSeconds;
        absl::optional<Float> shape;
    };

    float sampleRate { config::defaultSampleRate };
    int secondsToSamples(Float timeInSeconds) const noexcept;
    Float secondsToLinRate(Float timeInSeconds) const noexcept;
    Float secondsToExpRate(Float timeInSeconds) const noexcept;
    void configureSegment(SegmentShape& segment, absl::optional<Float> shape, Float timeInSeconds) noexcept;
    static void resetSegment(SegmentShape& segment, Float start) noexcept;
    static bool advanceSegment(SegmentShape& segment) noexcept;
    void updateValues(int delay = 0) noexcept;
    bool getBlockInternal(absl::Span<Float> output) noexcept;

    enum class State {
        Delay,
        Attack,
        Hold,
        Decay,
        Sustain,
        Release,
        Fadeout,
        Done
    };
    State currentState { State::Done };
    Float currentValue { 0.0 };
    const EGDescription* desc_ { nullptr };
    const MidiState& midiState_;
    const CurveSet* curveSet_ { nullptr };
    float triggerVelocity_ { 0.0f };
    int perNoteNumber_ { -1 };
    bool dynamic_ { false };
    int delay { 0 };
    Float attackStep { 0 };
    Float decayRate { 0 };
    Float releaseRate { 0 };
    SegmentShape attackShape_;
    SegmentShape decayShape_;
    SegmentShape releaseShape_;
    int hold { 0 };
    Float start { 0 };
    Float sustain { 0 };
    Float sustainThreshold { config::virtuallyZero };
    int releaseDelay { 0 };
    bool shouldRelease { false };
    absl::optional<PendingRelease> pendingRelease_ {};
    bool freeRunning { false };
    Float transitionDelta {};
    LEAK_DETECTOR(ADSREnvelope);
};

}
