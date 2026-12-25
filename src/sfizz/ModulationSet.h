// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once

#include "modulations/ModMatrix.h"
#include "modulations/sources/ADSREnvelope.h"
#include "modulations/sources/ChannelAftertouch.h"
#include "modulations/sources/Controller.h"
#include "modulations/sources/FlexEnvelope.h"
#include "modulations/sources/LFO.h"
#include "modulations/sources/PolyAftertouch.h"
#include <absl/types/span.h>
#include <cstdint>

namespace sfz {

class CurveSet;
class Logger;
class Resources;
struct Layer;
struct VoiceManager;

/**
 * @brief The modulations of some regions of an instrument: their matrix and its
 * sources.
 *
 * The regions of a file share one. The regions which are added later get their
 * own, so that the audio thread goes on using the others in the meantime.
 */
class ModulationSet {
public:
    /**
     * @param voiceManager the voices of the instrument
     * @param curves the curves of the instrument
     */
    ModulationSet(Resources& resources, VoiceManager& voiceManager, const CurveSet& curves);

    /**
     * @brief Connect the modulations of the regions. Call it once.
     */
    void connect(absl::Span<Layer* const> layers, Logger* logger = nullptr);

    void setSampleRate(double sampleRate);
    void setSamplesPerBlock(unsigned samplesPerBlock);

    /**
     * @brief End the smoothing of the controllers
     *
     * @param cycle the last cycle, for the next one to go on from here
     */
    void resetSmoothers(uint64_t cycle);

    // What the voices, their filters and their LFOs need from the matrix. See
    // ModMatrix for what each one does.
    using TargetId = ModMatrix::TargetId;
    TargetId findTarget(const ModKey& key) const { return modMatrix_.findTarget(key); }
    Modulation getModulation(TargetId target) { return modMatrix_.getModulation(target); }
    void initVoice(NumericId<Voice> voice, NumericId<Region> region, unsigned delay) { modMatrix_.initVoice(voice, region, delay); }
    void releaseVoice(NumericId<Voice> voice, NumericId<Region> region, unsigned delay) { modMatrix_.releaseVoice(voice, region, delay); }
    void cancelRelease(NumericId<Voice> voice, NumericId<Region> region, unsigned delay) { modMatrix_.cancelRelease(voice, region, delay); }

    /**
     * @brief Take part in a block, if the set does not already. The instrument
     * numbers its blocks: a set whose voices did not play in the last one starts
     * from the current controller values.
     */
    void beginCycle(uint64_t cycle, unsigned numFrames);
    /**
     * @brief End the block, if the set takes part in it and did not end it yet
     */
    void endCycle(uint64_t cycle);
    void beginVoice(NumericId<Voice> voice, NumericId<Region> region, float triggerValue) { modMatrix_.beginVoice(voice, region, triggerValue); }
    void endVoice() { modMatrix_.endVoice(); }

    const ModMatrix& getMatrix() const noexcept { return modMatrix_; }

private:
    // The controller source keeps a smoother for each CC modulation of the
    // regions. The other sources keep no state of their own, but find the
    // voices they modulate in the voice manager.
    ControllerSource controllerSource_;
    LFOSource genLFO_;
    FlexEnvelopeSource genFlexEnvelope_;
    ADSREnvelopeSource genADSREnvelope_;
    ChannelAftertouchSource genChannelAftertouch_;
    PolyAftertouchSource genPolyAftertouch_;
    // Declared after the sources, which outlive it
    ModMatrix modMatrix_;

    // The last cycles which began and ended for this set
    uint64_t begunCycle_ { 0 };
    uint64_t endedCycle_ { 0 };
};

} // namespace sfz
