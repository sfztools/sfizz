// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "../ModGenerator.h"
#include "../../VoiceManager.h"

namespace sfz {
class Synth;

class FlexEnvelope;

class FlexEnvelopeSource : public ModGenerator {
public:
    explicit FlexEnvelopeSource(VoiceManager& manager);
    void init(const ModKey& sourceKey, NumericId<Voice> voiceId, unsigned delay) override;
    void release(const ModKey& sourceKey, NumericId<Voice> voiceId, unsigned delay) override;
    void cancelRelease(const ModKey& sourceKey, NumericId<Voice> voiceId, unsigned delay) override;
    bool generate(const ModKey& sourceKey, NumericId<Voice> voiceId, absl::Span<float> buffer) override;
    // Moves the envelope on without computing its points where it can
    // (FlexEnvelope::advance). The buffer is filled only where the envelope
    // was processed after all.
    Discarded generateDiscarded(const ModKey& sourceKey, NumericId<Voice> voiceId, absl::Span<float> buffer) override;

private:
    FlexEnvelope* find(const ModKey& sourceKey, NumericId<Voice> voiceId) const;

    VoiceManager& voiceManager_;
};

} // namespace sfz
