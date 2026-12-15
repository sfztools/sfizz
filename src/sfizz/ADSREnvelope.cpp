// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ADSREnvelope.h"
#include "Config.h"
#include "SIMDHelpers.h"
#include "MathHelpers.h"

namespace sfz {

using Float = ADSREnvelope::Float;

int ADSREnvelope::secondsToSamples(Float timeInSeconds) const noexcept
{
    if (timeInSeconds <= 0)
        return Float(0);

    return static_cast<int>(timeInSeconds * sampleRate);
};

Float ADSREnvelope::secondsToLinRate(Float timeInSeconds) const noexcept
{
    if (timeInSeconds <= 0)
        return Float(1);

    return 1 / (sampleRate * timeInSeconds);
};

Float ADSREnvelope::secondsToExpRate(Float timeInSeconds) const noexcept
{
    if (timeInSeconds <= 0)
        return Float(0.0);

    timeInSeconds = std::max(Float(Default::offTime), timeInSeconds);
    return std::exp(Float(-9.0) / (timeInSeconds * sampleRate));
};

void ADSREnvelope::reset(const EGDescription& desc, const Region& region, int delay, float velocity, float sampleRate) noexcept
{
    this->sampleRate = sampleRate;
    desc_ = &desc;
    dynamic_ = desc.dynamic;
    triggerVelocity_ = velocity;
    currentState = State::Delay;
    this->delay = delay + secondsToSamples(desc_->getDelay(midiState_, curveSet_, triggerVelocity_, delay));
    updateValues(delay);
    releaseDelay = 0;
    shouldRelease = false;
    freeRunning = (
        (this->sustain <= Float(config::sustainFreeRunningThreshold))
        || (region.loopMode == LoopMode::one_shot && region.isOscillator())
    );
    currentValue = this->start;
}

void ADSREnvelope::updateValues(int delay) noexcept
{
    this->attackStep = secondsToLinRate(desc_->getAttack(midiState_, curveSet_, triggerVelocity_, delay));
    this->decayRate = secondsToExpRate(desc_->getDecay(midiState_, curveSet_, triggerVelocity_, delay));
    this->releaseRate = secondsToExpRate(desc_->getRelease(midiState_, curveSet_, triggerVelocity_, delay));
    if (currentState < State::Hold)
        this->hold = secondsToSamples(desc_->getHold(midiState_, curveSet_, triggerVelocity_, delay));

    this->sustain = clamp(desc_->getSustain(midiState_, curveSet_, triggerVelocity_, delay), 0.0f, 1.0f);
    this->start = clamp(desc_->getStart(midiState_, curveSet_, triggerVelocity_, delay), 0.0f, 1.0f);
    sustainThreshold = this->sustain + config::virtuallyZero;
}

bool ADSREnvelope::getBlock(absl::Span<Float> output) noexcept
{
    if (dynamic_) {
        bool constant = true;
        int processed = 0;
        int remaining = static_cast<int>(output.size());
        while(remaining > 0) {
            updateValues(processed);
            int chunkSize = min(config::processChunkSize, remaining);
            constant &= getBlockInternal(output.subspan(processed, chunkSize));
            constant = constant && output[processed] == output[0];
            processed += chunkSize;
            remaining -= chunkSize;
        }
        return constant;
    }

    return getBlockInternal(output);
}

bool ADSREnvelope::getBlockInternal(absl::Span<Float> output) noexcept
{
    State currentState = this->currentState;
    Float currentValue = this->currentValue;
    bool shouldRelease = this->shouldRelease;
    int releaseDelay = this->releaseDelay;
    Float transitionDelta = this->transitionDelta;

    // Whether the block holds a single value: only the delay, hold, settled
    // sustain and done segments are flat.
    bool constant = true;
    bool hasValue = false;
    Float constantValue = 0;
    const auto flatSegment = [&](size_t count, bool flat, Float value) {
        if (count == 0)
            return;
        if (!flat || (hasValue && value != constantValue))
            constant = false;
        hasValue = true;
        constantValue = value;
    };

    while (!output.empty()) {
        size_t count = 0;
        size_t size = output.size();

        if (shouldRelease) {
            if (releaseDelay > 0) {
                // prevent computing the segment further than release point
                size = std::min<size_t>(size, releaseDelay);
            } else if (releaseDelay == 0 && delay <= 0) {
                if (delay < 0) {
                    // release takes effect this frame
                    currentState = State::Release;
                } else {
                    // release takes effect the next frame
                    size = 1;
                }
                releaseDelay = -1;
            } else if (releaseDelay == -1 && currentState < State::Release && delay <= 0) {
                // release takes effect this frame
                currentState = State::Release;
            }
        }

        Float previousValue;

        switch (currentState) {
        case State::Delay:
            while (count < size && delay-- > 0) {
                currentValue = start;
                output[count++] = currentValue;
            }
            flatSegment(count, true, start);
            if (delay <= 0)
                currentState = State::Attack;
            break;
        case State::Attack:
            while (count < size && (currentValue += attackStep) < 1)
                output[count++] = currentValue;
            flatSegment(count, false, 0);
            if (currentValue >= 1) {
                currentValue = 1;
                currentState = State::Hold;
            }
            break;
        case State::Hold:
            while (count < size && hold-- > 0)
                output[count++] = currentValue;
            flatSegment(count, true, currentValue);
            if (hold <= 0)
                currentState = State::Decay;
            break;
        case State::Decay:
            while (count < size && (currentValue *= decayRate) > sustain)
                output[count++] = currentValue;
            flatSegment(count, false, 0);
            if (currentValue <= sustainThreshold) {
                currentState = State::Sustain;
                currentValue = std::max(sustain, currentValue);
                transitionDelta = (sustain - currentValue) / (sampleRate * config::egTransitionTime);
            }
            break;
        case State::Sustain:
            if (!shouldRelease && freeRunning) {
                shouldRelease = true;
                break;
            }
            {
                const bool settled = !(currentValue > sustain);
                while (count < size) {
                    if (currentValue > sustain)
                        currentValue += transitionDelta;
                    output[count++] = currentValue;
                }
                flatSegment(count, settled, currentValue);
            }
            break;
        case State::Release:
            previousValue = currentValue;
            while (count < size && (currentValue *= releaseRate) > config::egReleaseThreshold)
                output[count++] = previousValue = currentValue;
            flatSegment(count, false, 0);
            if (currentValue <= config::egReleaseThreshold) {
                currentState = State::Fadeout;
                currentValue = previousValue;
                transitionDelta = -max(config::egReleaseThreshold, currentValue)
                    / (sampleRate * config::egTransitionTime);
            }
            break;
        case State::Fadeout:
            while (count < size && (currentValue += transitionDelta) > 0)
                output[count++] = currentValue;
            flatSegment(count, false, 0);
            if (currentValue <= 0) {
                currentState = State::Done;
                currentValue = 0;
            }
            break;
        default:
            count = size;
            currentValue = 0.0;
            sfz::fill(output, currentValue);
            flatSegment(count, true, currentValue);
            break;
        }

        if (shouldRelease)
            releaseDelay = std::max(-1, releaseDelay - static_cast<int>(count));

        output.remove_prefix(count);
    }

    this->currentState = currentState;
    this->currentValue = currentValue;
    this->shouldRelease = shouldRelease;
    this->releaseDelay = releaseDelay;
    this->transitionDelta = transitionDelta;

    ASSERT(!hasNanInf(output));
    return constant;
}

void ADSREnvelope::startRelease(int releaseDelay) noexcept
{
    shouldRelease = true;
    this->releaseDelay = releaseDelay;
}

void ADSREnvelope::cancelRelease(int delay) noexcept
{
    (void)delay;
    currentState = State::Sustain;
    shouldRelease = false;
    this->releaseDelay = -1;
}

void ADSREnvelope::setReleaseTime(Float timeInSeconds) noexcept
{
    releaseRate = secondsToExpRate(timeInSeconds);
}

}
