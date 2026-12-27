// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "../ModGenerator.h"
#include "../../VoiceManager.h"
#include <memory>

namespace sfz {

class Resources;
class CurveSet;

class ControllerSource : public ModGenerator {
public:
    /**
     * @param curves the curves of the instrument that owns this source
     */
    ControllerSource(Resources& res, VoiceManager& manager, const CurveSet& curves);
    ~ControllerSource();
    void setSampleRate(double sampleRate) override;
    void setSamplesPerBlock(unsigned count) override;
    void init(const ModKey& sourceKey, NumericId<Voice> voiceId, unsigned delay) override;
    bool generate(const ModKey& sourceKey, NumericId<Voice> voiceId, absl::Span<float> buffer) override;

    /**
     * @brief Generate a cycle of the controller from the per-note CC of a
     * voice's note. The smoothing of the source does not apply.
     *
     * @param constant set to whether every value of the buffer is the same
     * @return false if the note has no value for this CC
     */
    bool generatePerNote(const ModKey& sourceKey, NumericId<Voice> voiceId, absl::Span<float> buffer, bool& constant);

    /**
     * @brief Reset the smoothers to the current controller values.
     */
    void resetSmoothers();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace sfz
