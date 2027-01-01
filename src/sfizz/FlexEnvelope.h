// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <absl/types/span.h>
#include <memory>

namespace sfz {
struct FlexEGDescription;
class MidiState;
class CurveSet;

/**
   Flex envelope generator (according to ARIA)
 */
class FlexEnvelope {
public:
    explicit FlexEnvelope(const MidiState& midiState);
    ~FlexEnvelope();

    /**
       Sets the sample rate.
     */
    void setSampleRate(double sampleRate);

    /**
       Attach some control parameters to this EG.
       The control structure is owned by the caller, and the curves are
       those of the instrument the description belongs to.
     */
    void configure(const FlexEGDescription* desc, const CurveSet& curves);

    /**
     * @brief Reset the EG to idle and release references to the instrument.
     */
    void clear() noexcept;

    /**
     * @brief Set the EG to be freeRunning or not
     *
     * @param freeRunning
     */
    void setFreeRunning(bool freeRunning);

    /**
       Start processing an EG as a region is triggered.

       @param perNoteNumber the note whose per-note CCs apply, or -1
     */
    void start(unsigned triggerDelay, int perNoteNumber = -1);

    /**
       Release the EG.
     */
    void release(unsigned releaseDelay);

    /**
       Cancel the release
     */
    void cancelRelease(unsigned delay);

    /**
       Get the remaining delay samples
     */
    unsigned getRemainingDelay() const noexcept;

    /**
       Is the envelope released?
    */
    bool isReleased() const noexcept;

    /**
       Is the envelope finished?
    */
    bool isFinished() const noexcept;

    /**
       Process a cycle of the generator.

       Returns whether every value of the block is the same, as in a sustain
       which has reached its level. False is always correct, only slower for
       what reads the block.
     */
    bool process(absl::Span<float> out);

    /**
       Move the envelope on by a number of frames as process() would: its
       delay, its stage transitions, time and level, without evaluating the
       segment curves per frame, whose output nobody reads.

       The state left behind matches what process() would produce bit for
       bit: the stage time accumulates frame by frame as process() does, and
       only the final frame's level is computed, which is all that carries
       over to the next cycle.

       Exact only for a non-dynamic envelope: a dynamic one re-reads its
       parameters from the MIDI state within the block. Returns false, having
       changed nothing, and the caller processes the cycle in full.
     */
    bool advance(size_t numFrames);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace sfz
