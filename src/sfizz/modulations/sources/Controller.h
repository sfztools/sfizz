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

class ControllerSource : public ModGenerator {
public:
    explicit ControllerSource(Resources& res, VoiceManager& manager);
    ~ControllerSource();
    void setSampleRate(double sampleRate) override;
    void setSamplesPerBlock(unsigned count) override;
    void init(const ModKey& sourceKey, NumericId<Voice> voiceId, unsigned delay) override;
    bool generate(const ModKey& sourceKey, NumericId<Voice> voiceId, absl::Span<float> buffer) override;

    /**
     * @brief Reset the smoothers.
     */
    void resetSmoothers();

    /**
     * @brief Smoothers for the controller sources of regions added while the
     * audio thread runs (see ModMatrix::Addition).
     *
     * beginAddition() makes init() put the smoothers of new sources in a copy
     * of the smoother map, and commitAddition() swaps it in on the audio
     * thread without allocating, after bringing over the current state of the
     * smoothers that were running.
     */
    class Addition {
    public:
        Addition();
        ~Addition();
    private:
        friend class ControllerSource;
        struct Map;
        std::unique_ptr<Map> map_;
    };
    //! With a base, start from the smoothers of an addition that is not
    //! committed yet, which must be committed first.
    void beginAddition(Addition& addition, const Addition* base = nullptr);
    void endAddition();
    void commitAddition(Addition& addition) noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace sfz
