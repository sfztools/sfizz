// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "LFO.h"
#include "LFODescription.h"
#include "MathHelpers.h"
#include "SIMDHelpers.h"
#include "Config.h"
#include "Resources.h"
#include "RandomGenerators.h"
#include "BufferPool.h"
#include "BeatClock.h"
#include "MidiState.h"
#include "modulations/ModMatrix.h"
#include "modulations/ModKey.h"
#include "modulations/ModId.h"
#include <array>
#include <algorithm>
#include <cmath>

namespace sfz {

struct LFO::Impl {
    explicit Impl(Resources& resources)
        : resources_(resources),
          sampleRate_(config::defaultSampleRate),
          desc_(&LFODescription::getDefault())
    {
    }

    Resources& resources_;
    ModMatrix* modMatrix_ { nullptr };
    float sampleRate_ = 0;

    // control
    const LFODescription* desc_ = nullptr;
    ModMatrix::TargetId beatsKeyId;
    ModMatrix::TargetId freqKeyId;
    ModMatrix::TargetId phaseKeyId;

    // state
    size_t delayFramesLeft_ = 0;
    float fadeTime_ = 0;
    float fadePosition_ = 0;
    std::array<float, config::maxLFOSubs> subPhases_ {{}};
    std::array<float, config::maxLFOSubs> sampleHoldMem_ {{}};
    std::array<int, config::maxLFOSubs> sampleHoldState_ {{}};
    // One for each subwaveform, or their order would depend on the block size
    std::array<fast_rand, config::maxLFOSubs> sampleHoldRandom_ {{}};
};

LFO::LFO(Resources& resources)
    : impl_(new Impl(resources))
{
}

LFO::~LFO()
{
}

void LFO::setSampleRate(double sampleRate)
{
    impl_->sampleRate_ = sampleRate;
}

void LFO::configure(const LFODescription* desc, ModMatrix& modMatrix)
{
    Impl& impl = *impl_;
    impl.modMatrix_ = &modMatrix;
    impl.desc_ = desc ? desc : &LFODescription::getDefault();
    impl.beatsKeyId = modMatrix.findTarget(desc->beatsKey);
    impl.freqKeyId = modMatrix.findTarget(desc->freqKey);
    impl.phaseKeyId = modMatrix.findTarget(desc->phaseKey);
}

void LFO::clear() noexcept
{
    Impl& impl = *impl_;
    impl.modMatrix_ = nullptr;
    impl.desc_ = nullptr;
    impl.beatsKeyId = {};
    impl.freqKeyId = {};
    impl.phaseKeyId = {};
    impl.delayFramesLeft_ = 0;
    impl.fadeTime_ = 0;
    impl.fadePosition_ = 0;
}

void LFO::start(unsigned triggerDelay, int perNoteNumber)
{
    Impl& impl = *impl_;
    const LFODescription& desc = *impl.desc_;
    const float sampleRate = impl.sampleRate_;
    const VoiceCCs state { impl.resources_.getMidiState(), perNoteNumber };

    impl.subPhases_.fill(0.0f);
    impl.sampleHoldMem_.fill(0.0f);
    impl.sampleHoldState_.fill(0);

    const bool sampleAndHold = std::any_of(desc.sub.begin(), desc.sub.end(),
        [](const LFODescription::Sub& sub) { return sub.wave == LFOWave::RandomSH; });
    if (sampleAndHold) {
        const uint32_t seed = impl.resources_.getRandom().nextLFOSeed();
        for (unsigned i = 0; i < config::maxLFOSubs; ++i)
            impl.sampleHoldRandom_[i].seed(mixSeed(seed, i));
    }

    float delay = desc.delay;
    for (const auto& mod: desc.delayCC)
        delay += mod.data * state.getCCValue(mod.cc);

    size_t delayFrames = (delay > 0) ? static_cast<size_t>(std::ceil(sampleRate * delay)) : 0u;
    impl.delayFramesLeft_ = triggerDelay + delayFrames;

    float fade = desc.fade;
    for (const auto& mod: desc.fadeCC)
        fade += mod.data * state.getCCValue(mod.cc);

    impl.fadeTime_ = fade;
    impl.fadePosition_ = (fade > 0) ? 0.0f : 1.0f;
}

template <>
inline float LFO::eval<LFOWave::Triangle>(float phase)
{
    float y = -4 * phase + 2;
    y = (phase < 0.25f) ? (4 * phase) : y;
    y = (phase > 0.75f) ? (4 * phase - 4) : y;
    return y;
}

template <>
inline float LFO::eval<LFOWave::Sine>(float phase)
{
    float x = phase + phase - 1;
    return -4 * x * (1 - std::fabs(x));
}

// Pulse and Square levels
static constexpr float loPulse = 0.0f; // 0 in ARIA, -1 in Cakewalk
static constexpr float hiPulse = 1.0f;

template <>
inline float LFO::eval<LFOWave::Pulse75>(float phase)
{
    return (phase < 0.75f) ? hiPulse : loPulse;
}

template <>
inline float LFO::eval<LFOWave::Square>(float phase)
{
    return (phase < 0.5f) ? hiPulse : loPulse;
}

template <>
inline float LFO::eval<LFOWave::Pulse25>(float phase)
{
    return (phase < 0.25f) ? hiPulse : loPulse;
}

template <>
inline float LFO::eval<LFOWave::Pulse12_5>(float phase)
{
    return (phase < 0.125f) ? hiPulse : loPulse;
}

template <>
inline float LFO::eval<LFOWave::Ramp>(float phase)
{
    return 2 * phase - 1;
}

template <>
inline float LFO::eval<LFOWave::Saw>(float phase)
{
    return 1 - 2 * phase;
}

template <LFOWave W>
void LFO::processWave(unsigned nth, absl::Span<float> out, const float* phaseIn)
{
    Impl& impl = *impl_;
    const LFODescription& desc = *impl.desc_;
    const LFODescription::Sub& sub = desc.sub[nth];
    const size_t numFrames = out.size();

    const float offset = sub.offset;
    const float scale = sub.scale;

    for (size_t i = 0; i < numFrames; ++i) {
        float phase = phaseIn[i];
        out[i] += offset + scale * eval<W>(phase);
    }
}

template <LFOWave W>
void LFO::processSH(unsigned nth, absl::Span<float> out, const float* phaseIn)
{
    Impl& impl = *impl_;
    const LFODescription& desc = *impl.desc_;
    const LFODescription::Sub& sub = desc.sub[nth];
    const size_t numFrames = out.size();

    const float offset = sub.offset;
    const float scale = sub.scale;
    float sampleHoldValue = impl.sampleHoldMem_[nth];
    int sampleHoldState = impl.sampleHoldState_[nth];
    fast_rand& random = impl.sampleHoldRandom_[nth];

    for (size_t i = 0; i < numFrames; ++i) {
        out[i] += offset + scale * sampleHoldValue;

        // TODO(jpc) lfoN_count: number of repetitions

        float phase = phaseIn[i];

        int oldState = sampleHoldState;
        sampleHoldState = phase > 0.5f;

        // value updates twice every period
        if (sampleHoldState != oldState) {
            std::uniform_real_distribution<float> dist(-1.0f, +1.0f);
            sampleHoldValue = dist(random);
        }
    }

    impl.sampleHoldMem_[nth] = sampleHoldValue;
    impl.sampleHoldState_[nth] = sampleHoldState;
}

void LFO::processSteps(absl::Span<float> out, const float* phaseIn)
{
    unsigned nth = 0;
    Impl& impl = *impl_;
    const LFODescription& desc = *impl.desc_;
    const LFODescription::Sub& sub = desc.sub[nth];
    const size_t numFrames = out.size();

    const LFODescription::StepSequence& seq = *desc.seq;
    const float* steps = seq.steps.data();
    unsigned numSteps = seq.steps.size();

    if (numSteps <= 0)
        return;

    const float offset = sub.offset;
    const float scale = sub.scale;

    for (size_t i = 0; i < numFrames; ++i) {
        float phase = phaseIn[i];
        float step = steps[static_cast<int>(phase * numSteps)];
        out[i] += offset + scale * step;
    }
}

void LFO::process(absl::Span<float> out)
{
    Impl& impl = *impl_;
    const LFODescription& desc = *impl.desc_;
    BufferPool& pool = impl.resources_.getBufferPool();
    size_t numFrames = out.size();

    fill(out, 0.0f);

    size_t skipFrames = std::min(numFrames, impl.delayFramesLeft_);
    if (skipFrames > 0) {
        impl.delayFramesLeft_ -= skipFrames;
        out.remove_prefix(skipFrames);
        numFrames -= skipFrames;
    }

    unsigned subno = 0;
    const unsigned countSubs = desc.sub.size();

    if (countSubs < 1)
        return;

    auto phasesTemp = pool.getBuffer(numFrames);
    if (!phasesTemp) {
        ASSERTFALSE;
        fill(out, 0.0f);
        return;
    }

    absl::Span<float> phases = *phasesTemp;

    if (desc.seq) {
        generatePhase(0, phases);
        processSteps(out, phases.data());
        ++subno;
    }

    for (; subno < countSubs; ++subno) {
        generatePhase(subno, phases);
        switch (desc.sub[subno].wave) {
        case LFOWave::Triangle:
            processWave<LFOWave::Triangle>(subno, out, phases.data());
            break;
        case LFOWave::Sine:
            processWave<LFOWave::Sine>(subno, out, phases.data());
            break;
        case LFOWave::Pulse75:
            processWave<LFOWave::Pulse75>(subno, out, phases.data());
            break;
        case LFOWave::Square:
            processWave<LFOWave::Square>(subno, out, phases.data());
            break;
        case LFOWave::Pulse25:
            processWave<LFOWave::Pulse25>(subno, out, phases.data());
            break;
        case LFOWave::Pulse12_5:
            processWave<LFOWave::Pulse12_5>(subno, out, phases.data());
            break;
        case LFOWave::Ramp:
            processWave<LFOWave::Ramp>(subno, out, phases.data());
            break;
        case LFOWave::Saw:
            processWave<LFOWave::Saw>(subno, out, phases.data());
            break;
        case LFOWave::RandomSH:
            processSH<LFOWave::RandomSH>(subno, out, phases.data());
            break;
        }
    }

    processFadeIn(out);
}

bool LFO::advance(size_t numFrames)
{
    Impl& impl = *impl_;
    const LFODescription& desc = *impl.desc_;
    ModMatrix& modMatrix = *impl.modMatrix_;

    if (impl.resources_.getBeatClock().isPlaying() && desc.beats > 0)
        return false;

    for (const LFODescription::Sub& sub : desc.sub) {
        if (sub.wave == LFOWave::RandomSH)
            return false;
    }

    // A rate or phase modulation which is constant over the block, a static
    // CC offset for instance, leaves the phase on the course process() would
    // take: the rate offset folds into the base frequency, as generatePhase()
    // does, and a phase offset does not move the state at all. A varying one,
    // a moving CC or an envelope, does, and the block is processed in full.
    // The beats modulation matters only with a playing beat clock, declined
    // above.
    float baseFreq = desc.freq;
    const Modulation freqMod = modMatrix.getModulation(impl.freqKeyId);
    if (freqMod) {
        if (!freqMod.constant)
            return false;

        baseFreq += freqMod[0];
    }

    const Modulation phaseMod = modMatrix.getModulation(impl.phaseKeyId);
    if (phaseMod && !phaseMod.constant)
        return false;

    const size_t skipFrames = std::min(numFrames, impl.delayFramesLeft_);
    impl.delayFramesLeft_ -= skipFrames;
    numFrames -= skipFrames;
    if (numFrames == 0 || desc.sub.empty())
        return true;

    // The phases generatePhase() leaves after numFrames frames, for every
    // subwaveform, including the first one which the step sequencer reads
    const float samplePeriod = 1.0f / impl.sampleRate_;
    for (size_t nth = 0; nth < desc.sub.size(); ++nth) {
        const float incr = desc.sub[nth].ratio * samplePeriod * baseFreq;
        impl.subPhases_[nth] = wrapPhase(impl.subPhases_[nth] + static_cast<float>(numFrames) * incr);
    }

    // The fade-in as processFadeIn() moves it, frame by frame
    float fadePosition = impl.fadePosition_;
    if (fadePosition < 1.0f) {
        const float fadeStep = samplePeriod / impl.fadeTime_;
        for (size_t i = 0; i < numFrames && fadePosition < 1; ++i)
            fadePosition = std::min(1.0f, fadePosition + fadeStep);

        impl.fadePosition_ = fadePosition;
    }

    return true;
}

void LFO::processFadeIn(absl::Span<float> out)
{
    Impl& impl = *impl_;
    const float samplePeriod = 1.0f / impl.sampleRate_;
    size_t numFrames = out.size();

    float fadePosition = impl.fadePosition_;
    if (fadePosition >= 1.0f)
        return;

    const float fadeTime = impl.fadeTime_;
    const float fadeStep = samplePeriod / fadeTime;

    for (size_t i = 0; i < numFrames && fadePosition < 1; ++i) {
        out[i] *= fadePosition;
        fadePosition = std::min(1.0f, fadePosition + fadeStep);
    }

    impl.fadePosition_ = fadePosition;
}

void LFO::generatePhase(unsigned nth, absl::Span<float> phases)
{
    Impl& impl = *impl_;
    BufferPool& bufferPool = impl.resources_.getBufferPool();
    BeatClock& beatClock = impl.resources_.getBeatClock();
    ModMatrix& modMatrix = *impl.modMatrix_;
    const LFODescription& desc = *impl.desc_;
    const LFODescription::Sub& sub = desc.sub[nth];
    const float samplePeriod = 1.0f / impl.sampleRate_;
    float baseFreq = desc.freq;
    const float beats = desc.beats;
    const float phaseOffset = desc.phase0;
    const float ratio = sub.ratio;
    float phase = impl.subPhases_[nth];
    const size_t numFrames = phases.size();

    // TODO(jpc) lfoN_count: number of repetitions

    // modulations
    // Note(jpc) we might switch between beats and frequency, if host
    //           switches play state on and off; continually generate both.
    const Modulation beatsMod = modMatrix.getModulation(impl.beatsKeyId);
    const Modulation freqMod = modMatrix.getModulation(impl.freqKeyId);
    const Modulation phaseMod = modMatrix.getModulation(impl.phaseKeyId);

    if (beatClock.isPlaying() && beats > 0) {
        // generate using the beat clock
        float beatRatio = (ratio > 0) ? (1.0f / ratio) : 0.0f;

        if (!beatsMod)
            beatClock.calculatePhase(beats * beatRatio, phases.data());
        else {
            auto temp = bufferPool.getBuffer(numFrames);
            if (!temp) {
                ASSERTFALSE;
                beatClock.calculatePhase(beats * beatRatio, phases.data());
            }
            else {
                fill(*temp, beats);
                add(absl::MakeConstSpan(beatsMod.data, numFrames), *temp);
                applyGain1(beatRatio, *temp);
                beatClock.calculatePhaseModulated(temp->data(), phases.data());
            }
        }
    }
    else {
        // generate using the frequency
        // A rate offset which is constant over the block, a static CC for
        // instance, folds into the base frequency: the phase is then a
        // function of the frames alone, as without modulation, and advance()
        // steps it at that rate. Only a varying offset keeps the accumulation.
        if (freqMod && freqMod.constant)
            baseFreq += freqMod[0];

        if (!freqMod || freqMod.constant) {
            // Each frame's phase from the block's first, not from the frame
            // before it, so that the loop has no dependency between frames
            // and vectorizes. The phases are wrapped below, with the offset.
            const float incr = ratio * samplePeriod * baseFreq;
            for (size_t i = 0; i < numFrames; ++i)
                phases[i] = phase + static_cast<float>(i) * incr;
            phase = wrapPhase(phase + static_cast<float>(numFrames) * incr);
        }
        else {
            for (size_t i = 0; i < numFrames; ++i) {
                phases[i] = phase;
                float incr = ratio * samplePeriod * (baseFreq + freqMod[i]);
                phase = wrapPhase(phase + incr);
            }
        }

    }

    // apply phase offsets
    if (!phaseMod) {
        for (size_t i = 0; i < numFrames; ++i)
            phases[i] = wrapPhase(phases[i] + phaseOffset);
    } else {
        for (size_t i = 0; i < numFrames; ++i)
            phases[i] = wrapPhase(phases[i] + phaseOffset + phaseMod[i]);
    }

    impl.subPhases_[nth] = phase;
}

} // namespace sfz
