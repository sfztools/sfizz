// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "RegionStateful.h"
#include "ModifierHelpers.h"

namespace sfz {

float baseVolumedB(const Region& region, const MidiState& midiState, int noteNumber, fast_rand& random) noexcept
{
    fast_real_distribution<float> volumeDistribution { 0.0f, region.ampRandom };
    auto baseVolumedB = region.volume + volumeDistribution(random);
    baseVolumedB += region.globalVolume;
    baseVolumedB += region.masterVolume;
    baseVolumedB += region.groupVolume;
    if (region.trigger == Trigger::release || region.trigger == Trigger::release_key)
        baseVolumedB -= region.rtDecay * midiState.getNoteDuration(noteNumber);
    return baseVolumedB;
}


uint64_t sampleOffset(const Region& region, const MidiState& midiState, fast_rand& random) noexcept
{
    std::uniform_int_distribution<int64_t> offsetDistribution { 0, region.offsetRandom };
    int64_t finalOffset = region.offset + offsetDistribution(random);
    for (const auto& mod: region.offsetCC)
        finalOffset += static_cast<int64_t>(mod.data * midiState.getCCValue(mod.cc));
    return Default::offset.bounds.clamp(finalOffset);
}

float regionDelay(const Region& region, const MidiState& midiState, fast_rand& random) noexcept
{
    fast_real_distribution<float> delayDistribution { 0, region.delayRandom };
    float finalDelay { region.delay };
    finalDelay += delayDistribution(random);
    for (const auto& mod: region.delayCC)
        finalDelay += mod.data * midiState.getCCValue(mod.cc);

    return Default::delay.bounds.clamp(finalDelay);
}

uint32_t sampleEnd(const Region& region, MidiState& midiState) noexcept
{
    int64_t end = region.sampleEnd;
    for (const auto& mod: region.endCC)
        end += static_cast<int64_t>(mod.data * midiState.getCCValue(mod.cc));

    end = clamp(end, int64_t { 0 }, region.sampleEnd);
    return static_cast<uint32_t>(end);
}

uint32_t loopStart(const Region& region, MidiState& midiState) noexcept
{
    auto start = region.loopRange.getStart();
    for (const auto& mod: region.loopStartCC)
        start += static_cast<int64_t>(mod.data * midiState.getCCValue(mod.cc));

    start = clamp(start, int64_t { 0 }, region.sampleEnd);
    return static_cast<uint32_t>(start);
}

uint32_t loopEnd(const Region& region, MidiState& midiState) noexcept
{
    auto end = region.loopRange.getEnd();
    for (const auto& mod: region.loopEndCC)
        end += static_cast<int64_t>(mod.data * midiState.getCCValue(mod.cc));

    end = clamp(end, int64_t { 0 }, region.sampleEnd);
    return static_cast<uint32_t>(end);
}

float noteGain(const Region& region, int noteNumber, float velocity, const MidiState& midiState, const CurveSet& curveSet) noexcept
{
    ASSERT(velocity >= 0.0f && velocity <= 1.0f);

    float baseGain { 1.0f };

    // Amplitude key tracking
    baseGain *= db2mag(region.ampKeytrack * static_cast<float>(noteNumber - region.ampKeycenter));

    // Crossfades related to the note number
    baseGain *= crossfadeIn(region.crossfadeKeyInRange, noteNumber, region.crossfadeKeyCurve);
    baseGain *= crossfadeOut(region.crossfadeKeyOutRange, noteNumber, region.crossfadeKeyCurve);

    // Amplitude velocity tracking
    baseGain *= velocityCurve(region, velocity, midiState, curveSet);

    // Crossfades related to velocity
    baseGain *= crossfadeIn(region.crossfadeVelInRange, velocity, region.crossfadeVelCurve);
    baseGain *= crossfadeOut(region.crossfadeVelOutRange, velocity, region.crossfadeVelCurve);

    return baseGain;
}

float velocityCurve(const Region& region, float velocity, const MidiState& midiState, const CurveSet& curveSet) noexcept
{
    ASSERT(velocity >= 0.0f && velocity <= 1.0f);

    float gain;
    if (region.velCurve)
        gain = region.velCurve->evalNormalized(velocity);
    else
        gain = velocity * velocity;

    float veltrack = region.ampVeltrack;

    for (const auto& mod : region.ampVeltrackCC) {
        const auto& curve = curveSet.getCurve(mod.data.curve);
        const float value = midiState.getCCValue(mod.cc);
        veltrack += curve.evalCC(mod.cc, value) * mod.data.modifier;
    }

    gain = std::fabs(veltrack) * (1.0f - gain);
    gain = (veltrack < 0) ? gain : (1.0f - gain);

    return gain;
}

float basePitchVariation(const Region& region, float noteNumber, float velocity, const MidiState& midiState, const CurveSet& curveSet, fast_rand& random) noexcept
{
    ASSERT(velocity >= 0.0f && velocity <= 1.0f);

    fast_real_distribution<float> pitchDistribution { 0.0f, region.pitchRandom };
    float pitchVariationInCents = region.pitchKeytrack * (noteNumber - float(region.pitchKeycenter)); // note difference with pitch center
    pitchVariationInCents += region.pitch; // sample tuning
    pitchVariationInCents += config::centPerSemitone * region.transpose; // sample transpose

    float veltrack = region.pitchVeltrack;

    for (const auto& mod : region.pitchVeltrackCC) {
        const auto& curve = curveSet.getCurve(mod.data.curve);
        const float value = midiState.getCCValue(mod.cc);
        veltrack += curve.evalCC(mod.cc, value) * mod.data.modifier;
    }

    pitchVariationInCents += velocity * veltrack; // track velocity
    pitchVariationInCents += pitchDistribution(random); // random pitch changes
    return centsFactor(pitchVariationInCents);
}

}
