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

constexpr Float ariaSilenceThreshold = 3.16227766e-5f;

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
    return std::exp(Float(-10.3616) / (timeInSeconds * sampleRate));
};

void ADSREnvelope::configureSegment(SegmentShape& segment, absl::optional<Float> shape, Float timeInSeconds) noexcept
{
    segment.enabled = shape.has_value();
    if (!segment.enabled)
        return;

    segment.duration = std::max(1.0, static_cast<double>(timeInSeconds) * sampleRate);
    const Float clamped = clamp(*shape, Float(-100), Float(100));

    if (clamped == 0) {
        segment.rate = 1;
        segment.offset = 1 / segment.duration;
    } else {
        const double s = clamped;
        segment.rate = std::exp(s / segment.duration);
        segment.offset = std::expm1(s / segment.duration) / std::expm1(s);
    }
}

void ADSREnvelope::resetSegment(SegmentShape& segment, Float start) noexcept
{
    segment.curve = 0;
    segment.start = start;
    segment.position = 0;
}

bool ADSREnvelope::advanceSegment(SegmentShape& segment) noexcept
{
    ++segment.position;
    if (segment.position >= segment.duration) {
        segment.curve = 1;
        return true;
    }

    segment.curve = segment.rate * segment.curve + segment.offset;
    return false;
}

void ADSREnvelope::clear() noexcept
{
    currentState = State::Done;
    currentValue = 0.0f;
    desc_ = nullptr;
    curveSet_ = nullptr;
    dynamic_ = false;
    delay = 0;
    releaseDelay = 0;
    shouldRelease = false;
    pendingRelease_.reset();
    freeRunning = false;
}

void ADSREnvelope::reset(const EGDescription& desc, const Region& region, const CurveSet& curveSet, int delay, float velocity, float sampleRate, int perNoteNumber) noexcept
{
    curveSet_ = &curveSet;
    this->sampleRate = sampleRate;
    desc_ = &desc;
    dynamic_ = desc.dynamic;
    triggerVelocity_ = velocity;
    perNoteNumber_ = perNoteNumber;
    currentState = State::Delay;
    this->delay = delay + secondsToSamples(desc_->getDelay(VoiceCCs { midiState_, perNoteNumber_ }, *curveSet_, triggerVelocity_, delay));
    updateValues(delay);
    releaseDelay = 0;
    shouldRelease = false;
    pendingRelease_.reset();
    freeRunning = (
        (this->sustain <= Float(config::sustainFreeRunningThreshold))
        || (region.loopMode == LoopMode::one_shot && region.isOscillator())
    );
    currentValue = this->start;
    resetSegment(attackShape_, currentValue);
    resetSegment(decayShape_, currentValue);
    resetSegment(releaseShape_, currentValue);
}

void ADSREnvelope::updateValues(int delay) noexcept
{
    const VoiceCCs ccs { midiState_, perNoteNumber_ };
    const Float attackTime = desc_->getAttack(ccs, *curveSet_, triggerVelocity_, delay);
    const Float decayTime = desc_->getDecay(ccs, *curveSet_, triggerVelocity_, delay);
    const Float releaseTime = desc_->getRelease(ccs, *curveSet_, triggerVelocity_, delay);
    this->attackStep = secondsToLinRate(attackTime);
    this->decayRate = secondsToExpRate(decayTime);
    this->releaseRate = secondsToExpRate(releaseTime);
    configureSegment(attackShape_, desc_->attackShape, attackTime);
    configureSegment(decayShape_, desc_->decayShape, decayTime);
    configureSegment(releaseShape_, desc_->releaseShape, releaseTime);
    if (currentState < State::Hold)
        this->hold = secondsToSamples(desc_->getHold(ccs, *curveSet_, triggerVelocity_, delay));

    this->sustain = clamp(desc_->getSustain(ccs, *curveSet_, triggerVelocity_, delay), 0.0f, 1.0f);
    this->start = clamp(desc_->getStart(ccs, *curveSet_, triggerVelocity_, delay), 0.0f, 1.0f);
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
    const auto enterDecay = [&]() {
        currentState = State::Decay;
        resetSegment(decayShape_, currentValue);
    };
    const auto enterRelease = [&]() {
        currentState = State::Release;
        if (pendingRelease_) {
            releaseRate = secondsToExpRate(pendingRelease_->timeInSeconds);
            configureSegment(releaseShape_, pendingRelease_->shape, pendingRelease_->timeInSeconds);
            pendingRelease_.reset();
        }
        resetSegment(releaseShape_, currentValue);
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
                    enterRelease();
                } else {
                    // release takes effect the next frame
                    size = 1;
                }
                releaseDelay = -1;
            } else if (releaseDelay == -1 && currentState < State::Release && delay <= 0) {
                // release takes effect this frame
                enterRelease();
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
            if (delay <= 0) {
                currentState = State::Attack;
                resetSegment(attackShape_, currentValue);
            }
            break;
        case State::Attack:
            if (attackShape_.enabled) {
                while (count < size) {
                    const bool last = advanceSegment(attackShape_);
                    currentValue = attackShape_.start + (1 - attackShape_.start) * attackShape_.curve;
                    if (last) {
                        currentValue = 1;
                        currentState = State::Hold;
                    }
                    output[count++] = currentValue;
                    if (last)
                        break;
                }
            } else {
                while (count < size && (currentValue += attackStep) < 1)
                    output[count++] = currentValue;
                if (currentValue >= 1) {
                    currentValue = 1;
                    currentState = State::Hold;
                }
            }
            flatSegment(count, false, 0);
            break;
        case State::Hold:
            while (count < size && hold-- > 0)
                output[count++] = currentValue;
            flatSegment(count, true, currentValue);
            if (hold <= 0)
                enterDecay();
            break;
        case State::Decay:
            if (decayShape_.enabled) {
                while (count < size) {
                    const bool last = advanceSegment(decayShape_);
                    currentValue = last ? 0 : decayShape_.start * (1 - decayShape_.curve);
                    if (currentValue <= sustain)
                        break;
                    output[count++] = currentValue;
                }
            } else {
                while (count < size && (currentValue *= decayRate) > sustain)
                    output[count++] = currentValue;
            }
            flatSegment(count, false, 0);
            if (currentValue <= (decayShape_.enabled ? sustain : sustainThreshold)) {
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
        case State::Release: {
            previousValue = currentValue;
            const Float releaseThreshold = releaseShape_.enabled ? ariaSilenceThreshold : config::egReleaseThreshold;
            if (releaseShape_.enabled) {
                while (count < size) {
                    const bool last = advanceSegment(releaseShape_);
                    currentValue = last ? 0 : releaseShape_.start * (1 - releaseShape_.curve);
                    if (currentValue <= releaseThreshold)
                        break;
                    output[count++] = previousValue = currentValue;
                }
            } else {
                while (count < size && (currentValue *= releaseRate) > releaseThreshold)
                    output[count++] = previousValue = currentValue;
            }
            flatSegment(count, false, 0);
            if (currentValue <= releaseThreshold) {
                if (releaseRate == 0.0f && !releaseShape_.enabled) {
                    currentState = State::Done;
                    currentValue = 0;
                } else {
                    currentState = State::Fadeout;
                    currentValue = previousValue;
                    transitionDelta = -max(releaseThreshold, currentValue)
                        / (sampleRate * config::egTransitionTime);
                }
            }
            break;
        }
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
    pendingRelease_.reset();
}

void ADSREnvelope::setReleaseTime(Float timeInSeconds, absl::optional<Float> shape) noexcept
{
    pendingRelease_ = PendingRelease { timeInSeconds, shape };
}

}
