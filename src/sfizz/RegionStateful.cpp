// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "RegionStateful.h"
#include "ModifierHelpers.h"
#include <cmath>

namespace sfz {

namespace {

float ccMultiplier(int cc, uint8_t curveIndex, bool curveExplicit, const MidiState& midiState, const CurveSet& curveSet) noexcept
{
    const float value = midiState.getCCValue(cc);
    if (curveIndex == Default::curveCC && !curveExplicit)
        return value;

    return curveSet.getCurve(curveIndex).evalCC(cc, value);
}

}

float baseVolumedB(const Region& region, const MidiState& midiState, int noteNumber, RandomGenerators& random) noexcept
{
    auto baseVolumedB = region.volume + random.eventValue(0.0f, region.ampRandom);
    baseVolumedB += region.globalVolume;
    baseVolumedB += region.masterVolume;
    baseVolumedB += region.groupVolume;
    if (region.trigger == Trigger::release || region.trigger == Trigger::release_key)
        baseVolumedB -= region.rtDecay * midiState.getNoteDuration(noteNumber);
    return baseVolumedB;
}


uint64_t sampleOffset(const Region& region, const MidiState& midiState, const CurveSet& curveSet, RandomGenerators& random) noexcept
{
    double finalOffset = region.offset + random.eventInteger(0, region.offsetRandom);
    for (const auto& mod : region.offsetCC)
        finalOffset += static_cast<double>(mod.data.modifier) * ccMultiplier(mod.cc, mod.data.curve, mod.data.curveExplicit, midiState, curveSet);

    const double clampedOffset = clamp(finalOffset,
        static_cast<double>(Default::offset.bounds.getStart()),
        static_cast<double>(Default::offset.bounds.getEnd()));
    return static_cast<uint64_t>(std::llround(clampedOffset));
}

float regionDelay(const Region& region, const MidiState& midiState, const CurveSet& curveSet, RandomGenerators& random) noexcept
{
    float finalDelay { region.delay };
    finalDelay += random.eventValue(0.0f, region.delayRandom);
    for (const auto& mod : region.delayCC)
        finalDelay += mod.data.modifier * ccMultiplier(mod.cc, mod.data.curve, mod.data.curveExplicit, midiState, curveSet);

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

float basePitchVariation(const Region& region, float noteNumber, float velocity, const MidiState& midiState, const CurveSet& curveSet, RandomGenerators& random) noexcept
{
    ASSERT(velocity >= 0.0f && velocity <= 1.0f);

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
    pitchVariationInCents += random.eventValue(0.0f, region.pitchRandom); // random pitch changes
    return centsFactor(pitchVariationInCents);
}

}
