// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Voice.h"
#include "Layer.h"
#include "Instrument.h"
#include "AudioBuffer.h"
#include <algorithm>
#include <cmath>
#include "BeatClock.h"
#include "Config.h"
#include "Defaults.h"
#include "EQPool.h"
#include "FilterPool.h"
#include "FlexEnvelope.h"
#include "Interpolators.h"
#include "LFO.h"
#include "MathHelpers.h"
#include "ModifierHelpers.h"
#include "RegionStateful.h"
#include "TriggerEvent.h"
#include "modulations/ModId.h"
#include "modulations/ModKey.h"
#include "modulations/ModMatrix.h"
#include "OnePoleFilter.h"
#include "OversamplerHelpers.h"
#include "Panning.h"
#include "PowerFollower.h"
#include "RandomGenerators.h"
#include "SfzHelpers.h"
#include "SIMDHelpers.h"
#include "Smoothers.h"
#include "FilePool.h"
#include "Wavetables.h"
#include "Tuning.h"
#include "BufferPool.h"
#include "Logger.h"
#include "SynthConfig.h"
#include "utility/Macros.h"
#include <absl/algorithm/container.h>
#include <absl/types/span.h>
#include <random>

namespace sfz {

struct Voice::Impl
{
    Impl() = delete;
    Impl(int voiceNumber, Resources& resources);
    /**
     * @brief Fill a span with data from a file source. This is the first step
     * in rendering each block of data.
     *
     * @param buffer
     * @param oversampling the number of frames of the buffer for each output frame
     */
    void fillWithData(AudioSpan<float> buffer, int oversampling = 1) noexcept;
    /**
     * @brief Fill a span with data from a file source, read at `oversampling`
     * times the sample rate then decimated. The frequencies which pitching up
     * the sample pushes above the Nyquist frequency are then filtered out
     * instead of folding back. Opted into by `hint_min_samplerate`.
     *
     * @param buffer
     * @param oversampling
     */
    void fillWithOversampledData(AudioSpan<float> buffer, int oversampling) noexcept;
    /**
     * @brief Fill a span with data from a generator source. This is the first step
     * in rendering each block of data.
     *
     * @param buffer
     */
    void fillWithGenerator(AudioSpan<float> buffer) noexcept;

    /**
     * @brief How interpolators read the frames beyond the loop boundaries.
     *
     * While a voice loops, the signal it plays repeats [start, end]: after
     * the loop end comes the loop start and, once the voice has wrapped,
     * before the loop start comes the loop end (issue #1091).
     */
    struct LoopSeam {
        int start { 0 };
        int end { 0 };
        // Taps after the loop end read from the loop start
        bool wrapsAfterEnd { false };
        // Taps before the loop start read from the loop end
        bool wrapsBeforeStart { false };
    };

    /**
     * @brief A source position: a frame and the interpolation coefficient
     *        toward the next one.
     */
    struct SourcePosition {
        int index { 0 };
        float coeff { 0.0f };
    };

    /**
     * @brief A run of output frames which all read the source the same way.
     *
     * Within a segment, no frame crosses the loop end, the sample end, or a
     * boundary of the loop seam or crossfade zones, so the frames are read
     * by one loop without any per-frame checks.
     */
    struct ReadSegment {
        enum Zone : int {
            // Read the source as is
            kPlain,
            // Read from a window around the loop end
            kLoopEnd,
            // Read from a window around the loop start
            kLoopStart,
        };
        // Source channels and their number of frames
        const float* sources[2] {};
        int numSourceFrames { 0 };
        // Output channels, written at frames [first, last)
        float* outputs[2] {};
        unsigned first { 0 };
        unsigned last { 0 };
        // Source positions of the output frames: frame `offset + indices[j]`
        // with the interpolation coefficient `coeffs[j]`. If null, every
        // output frame reads at `constIndex` with `constCoeff`.
        const int* indices { nullptr };
        const float* coeffs { nullptr };
        int64_t offset { 0 };
        int constIndex { 0 };
        float constCoeff { 0.0f };
        Zone zone { kPlain };
        LoopSeam seam;
        // Loop crossfade gains, indexed by output frame, or null if the
        // segment does not crossfade. The faded in signal reads `loopSize`
        // frames before the faded out signal.
        const float* xfOutGain { nullptr };
        const float* xfInGain { nullptr };
        int loopSize { 0 };

        /**
         * @brief Read the output frames [first, last) all at one source
         *        position. Resets the other per-segment fields.
         */
        void hold(unsigned first, unsigned last, int index, float coeff) noexcept
        {
            this->first = first;
            this->last = last;
            indices = nullptr;
            coeffs = nullptr;
            offset = 0;
            constIndex = index;
            constCoeff = coeff;
            xfOutGain = nullptr;
            xfInGain = nullptr;
        }

        /**
         * @brief Read the output frames [first, last) at the source positions
         *        `offset + indices[j]`, with the coefficients `coeffs[j]`.
         *        Resets the other per-segment fields.
         */
        void follow(unsigned first, unsigned last, int64_t offset, const int* indices, const float* coeffs) noexcept
        {
            this->first = first;
            this->last = last;
            this->indices = indices;
            this->coeffs = coeffs;
            this->offset = offset;
            constIndex = 0;
            constCoeff = 0.0f;
            xfOutGain = nullptr;
            xfInGain = nullptr;
        }

        /**
         * @brief Fade out the frames with `outGain`, and fade in the frames
         *        `loopSize` earlier with `inGain`. Both are indexed by output frame.
         */
        void crossfade(const float* outGain, const float* inGain) noexcept
        {
            xfOutGain = outGain;
            xfInGain = inGain;
        }

        /**
         * @brief Source position of an output frame, as a frame and a fraction
         */
        float positionAt(unsigned frame) const noexcept
        {
            if (indices)
                return static_cast<float>(offset + indices[frame]) + coeffs[frame];
            return static_cast<float>(constIndex) + constCoeff;
        }

        /**
         * @brief Source frame and coefficient of the last output frame
         */
        SourcePosition lastPosition() const noexcept
        {
            if (indices)
                return { static_cast<int>(offset + indices[last - 1]), coeffs[last - 1] };
            return { constIndex, constCoeff };
        }
    };

    /**
     * @brief Compute the source positions of the output frames of a block,
     *        relative to the current source position, following the pitch.
     *
     * @param jumps a temporary buffer
     * @param indices the integral parts of the positions
     * @param coeffs the fractional parts of the positions
     */
    void computePositions(absl::Span<float> jumps, absl::Span<int> indices, absl::Span<float> coeffs, int oversampling) noexcept;

    /**
     * @brief Read and interpolate a segment, for a given interpolator and a
     *        number of channels, 1 or 2
     */
    template <InterpolatorModel M, size_t NumChannels>
    static void readSegment(const ReadSegment& segment);

    /**
     * @brief Read and interpolate a segment with an interpolator chosen at runtime
     */
    static void readSegment(const ReadSegment& segment, size_t numChannels, InterpolatorModel model);

    /**
     * @brief Interpolator used for a sample quality level 0-10
     */
    static InterpolatorModel interpolatorForQuality(int quality) noexcept;

    /**
     * @brief Get a S-shaped curve that is applicable to loop crossfading.
     */
    static const Curve& getSCurve();

    /**
     * @brief Compute the amplitude envelope, applied as a gain to a mono
     * or stereo buffer
     *
     * @param modulationSpan
     * @return true if the envelope is constant over the block
     */
    bool amplitudeEnvelope(absl::Span<float> modulationSpan) noexcept;

    /**
     * @brief Apply the crossfade envelope to a span.
     *
     * @param modulationSpan
     * @return true if the crossfade gain is constant over the block
     */
    bool applyCrossfades(absl::Span<float> modulationSpan) noexcept;
    void resetCrossfades() noexcept;

    /**
     * @brief Compute the pan, width and position envelopes
     *
     * @param stereo whether the source is stereo: a mono source is only panned
     * @return true if the envelopes that apply to the source are constant
     *         over the block
     */
    bool panEnvelopes(absl::Span<float> pan, absl::Span<float> width, absl::Span<float> position, bool stereo) noexcept;
    /**
     * @brief Apply the pan, width and position stages to a stereo source
     */
    void panStereo(absl::Span<const float> pan, absl::Span<const float> width, absl::Span<const float> position,
        absl::Span<float> leftBuffer, absl::Span<float> rightBuffer) const noexcept;
    /**
     * @brief Pan a mono source in the left buffer to the left and right buffers
     */
    void panMono(absl::Span<const float> pan, absl::Span<float> leftBuffer, absl::Span<float> rightBuffer) const noexcept;
    /**
     * @brief Amplitude, crossfade, pan, width and position stages, applied
     *        after the filters, as one pass when the pan doesn't move
     *
     * @param buffer the voice buffer, with a mono source in its left channel
     *               if not stereo
     * @param stereo whether the source is stereo
     */
    void gainStage(AudioSpan<float> buffer, bool stereo) noexcept;
    /**
     * @brief Amplitude stage for a mono source
     *
     * @param buffer
     */
    void filterStageMono(AudioSpan<float> buffer) noexcept;
    void filterStageStereo(AudioSpan<float> buffer) noexcept;
    /**
     * @brief Compute the pitch envelope. This envelope is meant to multiply
     * the frequency parameter for each sample (which translates to floating
     * point intervals for sample-based voices, or phases for generators)
     *
     * @param pitchSpan
     * @return true if the pitch is constant over the block
     */
    bool pitchEnvelope(absl::Span<float> pitchSpan) noexcept;
    /**
     * @brief Add the changes of the pitch of the note since its start, in cents
     *
     * @param pitchSpan
     * @return whether the change is constant over the span
     */
    bool addGlide(absl::Span<float> pitchSpan) noexcept;

    /**
     * @brief Initialize frequency and gain coefficients for the oscillators.
     */
    void setupOscillatorUnison();
    void updateChannelPowers(AudioSpan<float> buffer);

    /**
     * @brief Modify the voice state and notify any listeners.
     */
    void switchState(State s);

    /**
     * @brief Save the modulation targets to avoid recomputing them in every callback.
     * Must be called during startVoice() ideally.
     */
    void saveModulationTargets(const Region* region) noexcept;

    /**
     * @brief Get the sample quality determined by the active region.
     *
     * @return int
     */
    int getCurrentSampleQuality() const noexcept;
    /**
     * @brief Get the oscillator quality determined by the active region.
     *
     * @return int
     */
    int getCurrentOscillatorQuality() const noexcept;
    /**
     * @brief Reset the loop information
     *
     */
    void resetLoopInformation() noexcept;
    /**
     * @brief Read the loop information data from the region.
     * This requires that the region and promise is properly set.
     *
     */
    void updateLoopInformation() noexcept;

    /**
     * @brief Check whether the voice is released
     *
     * @return true
     * @return false
     */
    bool released() const noexcept;

    /**
     * @brief Release the voice after a given delay
     *
     * @param delay
     */
    void release(int delay) noexcept;

    /**
     * @brief Off the voice (steal). This will respect the off mode of the region
     *      and set the envelopes if necessary.
     *
     * @param delay
     * @param fast whether to apply a fast release regardless of the off mode
     */
    void off(int delay, bool fast = false) noexcept;

    /**
     * @brief Setup the extended CC values for the voice
     *
     */
    void updateExtendedCCValues() noexcept;

    const NumericId<Voice> id_;
    StateListener* stateListener_ = nullptr;

    const Layer* layer_ { nullptr };
    const Region* region_ { nullptr };

    State state_ { State::idle };
    bool noteIsOff_ { false };
    bool offed_ { false };
    bool fastOffed_ { false };
    bool releaseSent_ { false }; // the release event was sent for this note
    enum class SustainState { Up, Sustaining };
    SustainState sustainState_ { SustainState::Up };
    enum class SostenutoState { Up, Sustaining, PreviouslyDown };
    SostenutoState sostenutoState_ { SostenutoState::Up };

    TriggerEvent triggerEvent_;
    absl::optional<int> triggerDelay_;

    float speedRatio_ { 1.0 };
    float pitchRatio_ { 1.0 };
    float baseVolumedB_ { 0.0 };
    float baseGain_ { 1.0 };
    float baseFrequency_ { 440.0 };
    uint8_t pitchKeycenter_ { Default::key };

    // The pitch of the note can change after its start
    float startPitch_ { 0.0 };
    float glideInCents_ { 0.0 };
    unsigned noteOnCount_ { 0 };

    float floatPositionOffset_ { 0.0f };
    int sourcePosition_ { 0 };
    int initialDelay_ { 0 };
    int age_ { 0 };
    // Whether the voice has yet to render a frame from its sample. This is not
    // age_ == 0: the age counts from the trigger, so a voice that a region
    // delay starts in a later block is already older than 0 by then.
    bool firstFill_ { true };
    uint32_t count_ { 1 };
    int sampleEnd_ { 0 };
    int sampleSize_ { 0 };

    struct {
        int start { 0 };
        int end { 0 };
        int size { 0 };
        int xfSize { 0 };
        int xfOutStart { 0 };
        int xfInStart { 0 };
        uint32_t restarts { 0 };
    } loop_;

    FileDataHolder currentPromise_;

    int samplesPerBlock_ { config::defaultSamplesPerBlock };
    float sampleRate_ { config::defaultSampleRate };
    unsigned startTimestamp_ { 0 };

    Resources& resources_;

    std::vector<FilterHolder> filters_;
    std::vector<EQHolder> equalizers_;
    std::vector<std::unique_ptr<LFO>> lfos_;
    std::vector<std::unique_ptr<FlexEnvelope>> flexEGs_;

    std::unique_ptr<LFO> lfoAmplitude_;
    std::unique_ptr<LFO> lfoPitch_;
    std::unique_ptr<LFO> lfoFilter_;

    // The instrument of the region being played, set when the voice starts
    Instrument* instrument_ { nullptr };

    ADSREnvelope egAmplitude_ { resources_.getMidiState() };
    std::unique_ptr<ADSREnvelope> egPitch_;
    std::unique_ptr<ADSREnvelope> egFilter_;

    WavetableOscillator waveOscillators_[config::oscillatorsPerVoice];

    // unison of oscillators
    unsigned waveUnisonSize_ { 0 };
    float waveDetuneRatio_[config::oscillatorsPerVoice] {};
    float waveLeftGain_[config::oscillatorsPerVoice] {};
    float waveRightGain_[config::oscillatorsPerVoice] {};

    // Seeded when a voice starts
    fast_rand noiseGenerator_;
    fast_real_distribution<float> uniformNoiseDist_ { -config::uniformNoiseBounds, config::uniformNoiseBounds };
    fast_gaussian_generator<float> gaussianNoiseDist_ { 0.0f, config::noiseVariance };

    Smoother gainSmoother_;
    Smoother bendSmoother_;
    Smoother xfadeSmoother_;
    void resetSmoothers() noexcept;

    ModMatrix::TargetId masterAmplitudeTarget_;
    ModMatrix::TargetId amplitudeTarget_;
    ModMatrix::TargetId volumeTarget_;
    ModMatrix::TargetId panTarget_;
    ModMatrix::TargetId positionTarget_;
    ModMatrix::TargetId widthTarget_;
    ModMatrix::TargetId pitchTarget_;
    ModMatrix::TargetId oscillatorDetuneTarget_;
    ModMatrix::TargetId oscillatorModDepthTarget_;

    bool followPower_ { false };
    PowerFollower powerFollower_;

    // Decimate the oversampled sample playback, if any
    std::array<Downsampler, 2> downsamplers_;

    ExtendedCCValues extendedCCValues_;
};

Voice::Voice(int voiceNumber, Resources& resources)
: impl_(new Impl(voiceNumber, resources))
{

}

// Need to define the dtor after Impl has been defined
Voice::~Voice()
{

}

Voice::Voice(Voice&& other) noexcept {
    impl_ = std::move(other.impl_);

    if (other.nextSisterVoice_ != &other) {
        nextSisterVoice_ = other.nextSisterVoice_;
        other.nextSisterVoice_ = &other;
        nextSisterVoice_->setPreviousSisterVoice(this);
    } else {
        nextSisterVoice_ = this;
    }

    if (other.previousSisterVoice_ != &other) {
        previousSisterVoice_ = other.previousSisterVoice_;
        other.previousSisterVoice_ = &other;
        previousSisterVoice_->setNextSisterVoice(this);
    } else {
        previousSisterVoice_ = this;
    }
}

Voice& Voice::operator=(Voice&& other) noexcept {
    impl_ = std::move(other.impl_);

    if (other.nextSisterVoice_ != &other) {
        nextSisterVoice_ = other.nextSisterVoice_;
        other.nextSisterVoice_ = &other;
        nextSisterVoice_->setPreviousSisterVoice(this);
    } else {
        nextSisterVoice_ = this;
    }

    if (other.previousSisterVoice_ != &other) {
        previousSisterVoice_ = other.previousSisterVoice_;
        other.previousSisterVoice_ = &other;
        previousSisterVoice_->setNextSisterVoice(this);
    } else {
        previousSisterVoice_ = this;
    }

    return *this;
}

Voice::Impl::Impl(int voiceNumber, Resources& resources)
: id_ { voiceNumber }, stateListener_(nullptr), resources_(resources)
{
    for (unsigned i = 0; i < config::filtersPerVoice; ++i)
        filters_.emplace_back(resources);

    for (unsigned i = 0; i < config::eqsPerVoice; ++i)
        equalizers_.emplace_back(resources);

    for (WavetableOscillator& osc : waveOscillators_)
        osc.init(sampleRate_);

    gainSmoother_.setSmoothing(config::gainSmoothing, sampleRate_);
    xfadeSmoother_.setSmoothing(config::xfadeSmoothing, sampleRate_);

    // prepare curves
    getSCurve();
}

const ExtendedCCValues& Voice::getExtendedCCValues() const noexcept
{
    Impl& impl = *impl_;
    return impl.extendedCCValues_;
}

void Voice::Impl::updateExtendedCCValues() noexcept
{
    MidiState& midiState = resources_.getMidiState();
    // The value of the trigger event is the velocity of the note on
    extendedCCValues_.noteOffVelocity = triggerEvent_.type == TriggerEventType::NoteOff ?
        midiState.getNoteOffVelocity(triggerEvent_.number) : 0.0f;
    extendedCCValues_.unipolar = midiState.getCCValue(ExtendedCCs::unipolarRandom);
    extendedCCValues_.bipolar = midiState.getCCValue(ExtendedCCs::bipolarRandom);
    extendedCCValues_.alternate = midiState.getCCValue(ExtendedCCs::alternate);
    extendedCCValues_.noteGate = midiState.getCCValue(ExtendedCCs::keyboardNoteGate);
    extendedCCValues_.keydelta = midiState.getCCValue(AriaExtendedCCs::keydelta);
}

bool Voice::startVoice(Instrument& instrument, Layer& layer, int delay, const TriggerEvent& event) noexcept
{
    Impl& impl = *impl_;
    ASSERT(event.value >= 0.0f && event.value <= 1.0f);

    Resources& resources = impl.resources_;
    MidiState& midiState = resources.getMidiState();
    CurveSet& curveSet = instrument.curves;
    RandomGenerators& random = resources.getRandom();

    impl.instrument_ = &instrument;
    impl.layer_ = &layer;
    const Region& region = layer.getRegion();
    impl.region_ = &region;

    impl.triggerEvent_ = event;
    if (impl.triggerEvent_.type == TriggerEventType::CC) {
        impl.triggerEvent_.number = region.pitchKeycenter;
        impl.triggerEvent_.key = region.pitchKeycenter;
    }

    const int perNoteNumber = impl.triggerEvent_.perNoteNumber();
    const VoiceCCs ccs { midiState, perNoteNumber };

    if (region.velocityOverride == VelocityOverride::previous)
        impl.triggerEvent_.value = midiState.getVelocityOverride();

    if (region.disabled()) {
        impl.switchState(State::cleanMeUp);
        return false;
    }

    ASSERT(delay >= 0);
    if (delay < 0)
        delay = 0;

    impl.triggerDelay_ = delay;
    impl.firstFill_ = true;
    const double delaySamples = static_cast<double>(regionDelay(region, ccs, curveSet, random)) * impl.sampleRate_;
    impl.initialDelay_ = delay + static_cast<int>(std::llround(delaySamples));
    if (region.syncBeats > 0.0f) {
        const BeatClock& beatClock = resources.getBeatClock();
        if (beatClock.isPlaying()) {
            const double beatsPerFrame = beatClock.getBeatsPerFrame();
            const double rawPosition = beatClock.getBeatPositionAt(delay);
            const double noteBeatPosition = std::round(rawPosition * 65536.0) / 65536.0;
            const double targetBeat = std::ceil(noteBeatPosition / region.syncBeats) * region.syncBeats + region.syncOffset;
            const double waitBeats = std::max(0.0, targetBeat - noteBeatPosition);
            impl.initialDelay_ += static_cast<int>(waitBeats / beatsPerFrame);
        }
    }
    impl.startTimestamp_ = midiState.getInternalClock() + impl.initialDelay_; // need to set this before switchState

    impl.switchState(State::playing);

    impl.updateExtendedCCValues();

    if (region.isOscillator()) {
        const WavetableMulti* wave = nullptr;
        if (!region.isGenerator())
            wave = region.waveData.get();
        else {
            switch (hash(region.sampleId.filename())) {
            default:
            case hash("*silence"):
                break;
            case hash("*noise"):
                impl.noiseGenerator_.seed(random.nextNoiseSeed());
                break;
            case hash("*gnoise"):
                impl.gaussianNoiseDist_.seed(random.nextNoiseSeed());
                break;
            case hash("*sine"):
                wave = WavetablePool::getWaveSin();
                break;
            case hash("*triangle"): // fallthrough
            case hash("*tri"):
                wave = WavetablePool::getWaveTriangle();
                break;
            case hash("*square"):
                wave = WavetablePool::getWaveSquare();
                break;
            case hash("*saw"):
                wave = WavetablePool::getWaveSaw();
                break;
            }
        }
        const float phase = region.getPhase(random);
        const int quality =
            region.oscillatorQuality.value_or(Default::oscillatorQuality);
        for (WavetableOscillator& osc : impl.waveOscillators_) {
            osc.setWavetable(wave);
            osc.setPhase(phase);
            osc.setQuality(quality);
        }
        impl.setupOscillatorUnison();
    } else {
        FilePool& filePool = resources.getFilePool();
        // When freewheeling, the synth waits for the background loaders at
        // the next block, and a file the loaders cannot take loads here
        const bool canLoadNow = resources.getSynthConfig().freeWheeling;
        impl.currentPromise_ = filePool.getFilePromise(region.sampleData, canLoadNow, resources.getLoggerPtr());
        if (!impl.currentPromise_) {
            impl.switchState(State::cleanMeUp);
            return false;
        }
        impl.updateLoopInformation();
        impl.speedRatio_ = static_cast<float>(impl.currentPromise_->information.sampleRate / impl.sampleRate_);
        impl.sourcePosition_ = sampleOffset(region, ccs, curveSet, random);
        if (instrument.oversampling > 1) {
            for (Downsampler& downsampler : impl.downsamplers_)
                downsampler.clear();
        }
    }

    // do Scala retuning and reconvert the frequency into a 12TET key number,
    // unless the note has its own pitch
    Tuning& tuning = resources.getTuning();
    const absl::optional<float> notePitch = impl.triggerEvent_.pitch;
    const float numberRetuned = notePitch ? *notePitch : tuning.getKeyFractional12TET(impl.triggerEvent_.key);
    impl.startPitch_ = numberRetuned;
    impl.noteOnCount_ = midiState.getNoteOnCount(perNoteNumber);
    impl.glideInCents_ = 0.0f;

    impl.pitchRatio_ = basePitchVariation(region, numberRetuned, impl.triggerEvent_.value, ccs, curveSet, random);

    // apply stretch tuning if set
    absl::optional<StretchTuning>& stretch = resources.getStretch();
    if (stretch && !notePitch)
        impl.pitchRatio_ *= stretch->getRatioForFractionalKey(numberRetuned);

    impl.pitchKeycenter_ = region.pitchKeycenter;
    impl.baseVolumedB_ = baseVolumedB(region, midiState, impl.triggerEvent_.number, random);
    impl.baseGain_ = region.getBaseGain();
    if (impl.triggerEvent_.type != TriggerEventType::CC || region.velocityOverride == VelocityOverride::previous)
        impl.baseGain_ *= noteGain(region, impl.triggerEvent_.key, impl.triggerEvent_.value, ccs, curveSet);

    impl.gainSmoother_.reset();
    impl.resetCrossfades();

    for (unsigned i = 0; i < region.filters.size(); ++i) {
        impl.filters_[i].setup(*instrument.modMatrix, instrument.curves, region, i, impl.triggerEvent_.key, impl.triggerEvent_.value, perNoteNumber);
    }

    for (unsigned i = 0; i < region.equalizers.size(); ++i) {
        impl.equalizers_[i].setup(*instrument.modMatrix, region, i, impl.triggerEvent_.key, impl.triggerEvent_.value);
    }

    impl.baseFrequency_ = notePitch
        ? 440.0f * centsFactor(config::centPerSemitone * (*notePitch - 69.0f))
        : tuning.getFrequencyOfKey(impl.triggerEvent_.key);
    impl.sampleEnd_ = int(sampleEnd(region, ccs));
    impl.sampleSize_ = impl.sampleEnd_- impl.sourcePosition_ - 1;
    impl.bendSmoother_.setSmoothing(region.bendSmooth, impl.sampleRate_);
    impl.bendSmoother_.reset(region.getBendInCents(midiState.getPitchBend() + midiState.getPerNotePitchBend(perNoteNumber)));

    instrument.modMatrix->initVoice(impl.id_, region.getId(), impl.initialDelay_);
    impl.saveModulationTargets(&region);

    if (region.checkSustain) {
        const bool sustainPressed =
            midiState.getCCValue(region.sustainCC) >= region.sustainThreshold;
        impl.sustainState_ =
            sustainPressed ? Impl::SustainState::Sustaining : Impl::SustainState::Up;
    }

    if (region.checkSostenuto) {
        const bool sostenutoPressed =
            midiState.getCCValue(region.sostenutoCC) >= region.sostenutoThreshold;
        impl.sostenutoState_ =
            sostenutoPressed ? Impl::SostenutoState::PreviouslyDown : Impl::SostenutoState::Up;
    }

    Logger& logger = resources.getLogger();
    if (logger.hasSubscribers(LogMessage::VoiceParams)) {
        logger.send(delay, LogMessage::VoiceParams, impl.id_.number(),
                    mag2db(std::max(impl.baseGain_, config::virtuallyZero)), impl.pitchRatio_, impl.baseFrequency_);
    }

    return true;
}

int Voice::Impl::getCurrentSampleQuality() const noexcept
{
    return (region_ && region_->sampleQuality) ?
        *region_->sampleQuality : resources_.getSynthConfig().currentSampleQuality();
}

int Voice::Impl::getCurrentOscillatorQuality() const noexcept
{
    return (region_ && region_->oscillatorQuality) ?
        *region_->oscillatorQuality : resources_.getSynthConfig().currentOscillatorQuality();
}

int Voice::getCurrentOscillatorQuality() const noexcept
{
    Impl& impl = *impl_;
    return impl.getCurrentOscillatorQuality();
}

bool Voice::isFree() const noexcept
{
    Impl& impl = *impl_;
    return (impl.state_ == State::idle);
}

void Voice::release(int delay) noexcept
{
    Impl& impl = *impl_;
    impl.release(delay);
}

void Voice::Impl::release(int delay) noexcept
{
    if (state_ != State::playing)
        return;

    if (!region_->flexAmpEG) {
        if (egAmplitude_.getRemainingDelay() > delay)
            switchState(State::cleanMeUp);
    }
    else {
        if (flexEGs_[*region_->flexAmpEG]->getRemainingDelay() > static_cast<unsigned>(delay))
            switchState(State::cleanMeUp);
    }

    ModMatrix& modMatrix = *instrument_->modMatrix;
    modMatrix.releaseVoice(id_, region_->getId(), delay);

    // A released voice can be released again, e.g. when it is stolen
    if (state_ == State::playing && !releaseSent_) {
        releaseSent_ = true;
        resources_.getLogger().send(delay, LogMessage::VoiceReleased, id_.number());
    }
}

void Voice::off(int delay, bool fast) noexcept
{
    Impl& impl = *impl_;
    impl.off(delay, fast);
}

void Voice::Impl::off(int delay, bool fast) noexcept
{
    if (!region_->flexAmpEG) {
        if (fast) {
            egAmplitude_.setReleaseTime(Default::offTime);
        } else if (region_->offMode != OffMode::normal) {
            const float offTime = (region_->offMode == OffMode::time)
                ? region_->offTime : Default::offTime;
            egAmplitude_.setReleaseTime(offTime, region_->offShape);
        }
        egAmplitude_.stopDynamicUpdates();
    }
    else {
        // TODO(jpc): Flex AmpEG
    }

    offed_ = true;
    fastOffed_ = fastOffed_ || fast || region_->offMode != OffMode::normal;
    release(delay);
}

void Voice::registerNoteOff(int delay, int noteNumber, float velocity) noexcept
{
    ASSERT(velocity >= 0.0 && velocity <= 1.0);
    UNUSED(velocity);
    Impl& impl = *impl_;

    if (impl.region_ == nullptr)
        return;

    if (impl.state_ != State::playing)
        return;

    if (impl.triggerEvent_.number == noteNumber && impl.triggerEvent_.type == TriggerEventType::NoteOn) {
        impl.noteIsOff_ = true;

        // Releasing a choked voice again would postpone its end
        if (impl.offed_)
            return;

        if (impl.region_->loopMode == LoopMode::one_shot)
            return;

        const bool sustainPedalReleaseCondition = !impl.region_->checkSustain
            || impl.sustainState_ != Impl::SustainState::Sustaining;

        const bool sostenutoPedalReleaseCondition = !impl.region_->checkSostenuto
            || impl.sostenutoState_ != Impl::SostenutoState::Sustaining;

        // Postpone the release of notes shorter than the minimum duration
        const float minimumNoteDuration = impl.resources_.getSynthConfig().minimumNoteDuration;
        if (minimumNoteDuration > 0.0f) {
            const float noteDuration = impl.resources_.getMidiState().getNoteDuration(noteNumber, delay);
            if (noteDuration < minimumNoteDuration)
                delay += static_cast<int>((minimumNoteDuration - noteDuration) * impl.sampleRate_);
        }

        if (sustainPedalReleaseCondition && sostenutoPedalReleaseCondition)
            release(delay);
    }
}

void Voice::registerCC(int delay, int ccNumber, float ccValue) noexcept
{
    Impl& impl = *impl_;
    if (impl.region_ == nullptr)
        return;

    const Region& region = *impl.region_;

    if (impl.state_ != State::playing)
        return;

    if (ccNumber != region.sustainCC && ccNumber != region.sostenutoCC)
        return;

    if (region.checkSustain && (ccNumber == region.sostenutoCC)) {
        if (ccValue < region.sostenutoThreshold) {
            impl.sostenutoState_ = Impl::SostenutoState::Up;
        } else if (impl.sostenutoState_ == Impl::SostenutoState::Up) {
            impl.sostenutoState_ = Impl::SostenutoState::Sustaining;
        }
    }

    if (region.checkSostenuto && (ccNumber == region.sustainCC)) {
        if (ccValue < region.sustainThreshold) {
            impl.sustainState_ = Impl::SustainState::Up;
        } else {
            impl.sustainState_ = Impl::SustainState::Sustaining;
        }
    }

    const bool sustainPedalReleaseCondition = !region.checkSustain
        || (impl.sustainState_ != Impl::SustainState::Sustaining);

    const bool sostenutoPedalReleaseCondition = !region.checkSostenuto
        || (impl.sostenutoState_ != Impl::SostenutoState::Sustaining);

    if (impl.noteIsOff_ && region.loopMode != LoopMode::one_shot
        && sostenutoPedalReleaseCondition && sustainPedalReleaseCondition)
        release(delay);

    if (region.checkSustain && (impl.sustainState_ == Impl::SustainState::Sustaining)
        && impl.resources_.getSynthConfig().sustainCancelsRelease
        && impl.released() && (region.trigger != Trigger::release && region.trigger != Trigger::release_key) ) {
        ModMatrix& modMatrix = *impl.instrument_->modMatrix;
        modMatrix.cancelRelease(impl.id_, impl.region_->getId(), delay);
        if (impl.releaseSent_) {
            impl.releaseSent_ = false;
            impl.resources_.getLogger().send(delay, LogMessage::VoiceReleaseCancelled, impl.id_.number());
        }
    }
}

void Voice::registerPitchWheel(int delay, float pitch) noexcept
{
    Impl& impl = *impl_;
    if (impl.state_ != State::playing)
        return;
    UNUSED(delay);
    UNUSED(pitch);
}

void Voice::registerAftertouch(int delay, float aftertouch) noexcept
{
    // TODO
    UNUSED(delay);
    UNUSED(aftertouch);
}

void Voice::registerPolyAftertouch(int delay, int noteNumber, float aftertouch) noexcept
{
    Impl& impl = *impl_;
    if (impl.state_ != State::playing)
        return;

    if (!(impl.triggerEvent_.type == TriggerEventType::NoteOn || impl.triggerEvent_.type == TriggerEventType::NoteOff)
        || impl.triggerEvent_.number != noteNumber)
        return;

    // TODO
    UNUSED(delay);
    UNUSED(aftertouch);
}

void Voice::registerTempo(int delay, float secondsPerQuarter) noexcept
{
    // TODO
    UNUSED(delay);
    UNUSED(secondsPerQuarter);
}

void Voice::setSampleRate(float sampleRate) noexcept
{
    Impl& impl = *impl_;
    impl.sampleRate_ = sampleRate;
    impl.gainSmoother_.setSmoothing(config::gainSmoothing, sampleRate);
    impl.xfadeSmoother_.setSmoothing(config::xfadeSmoothing, sampleRate);

    for (WavetableOscillator& osc : impl.waveOscillators_)
        osc.init(sampleRate);

    for (auto& eg : impl.flexEGs_)
        eg->setSampleRate(sampleRate);

    for (auto& lfo : impl.lfos_)
        lfo->setSampleRate(sampleRate);
    if (auto* lfo = impl.lfoAmplitude_.get())
        lfo->setSampleRate(sampleRate);
    if (auto* lfo = impl.lfoPitch_.get())
        lfo->setSampleRate(sampleRate);
    if (auto* lfo = impl.lfoFilter_.get())
        lfo->setSampleRate(sampleRate);

    for (auto& filter : impl.filters_)
        filter.setSampleRate(sampleRate);

    for (auto& eq : impl.equalizers_)
        eq.setSampleRate(sampleRate);

    impl.powerFollower_.setSampleRate(sampleRate);
}

void Voice::setSamplesPerBlock(int samplesPerBlock) noexcept
{
    Impl& impl = *impl_;
    impl.samplesPerBlock_ = samplesPerBlock;
    impl.powerFollower_.setSamplesPerBlock(samplesPerBlock);
}

void Voice::renderBlock(AudioSpan<float, 2> buffer) noexcept
{
    Impl& impl = *impl_;
    ASSERT(static_cast<int>(buffer.getNumFrames()) <= impl.samplesPerBlock_);
    buffer.fill(0.0f);

    const Region* region = impl.region_;
    if (region == nullptr || region->disabled())
        return;

    const auto delay = min(static_cast<size_t>(impl.initialDelay_), buffer.getNumFrames());
    auto delayed_buffer = buffer.subspan(delay);
    impl.initialDelay_ -= static_cast<int>(delay);

    { // Fill buffer with raw data
        const int oversampling = impl.instrument_->oversampling;
        if (region->isOscillator())
            impl.fillWithGenerator(delayed_buffer);
        else if (oversampling > 1)
            impl.fillWithOversampledData(delayed_buffer, oversampling);
        else
            impl.fillWithData(delayed_buffer);
    }

    if (region->isStereo()) {
        impl.filterStageStereo(buffer);
        impl.gainStage(buffer, true);
    } else {
        impl.filterStageMono(buffer);
        impl.gainStage(buffer, false);
    }

    if (!region->flexAmpEG) {
        if (!impl.egAmplitude_.isSmoothing())
            impl.switchState(State::cleanMeUp);
    }
    else {
        if (impl.flexEGs_[*region->flexAmpEG]->isFinished())
            impl.switchState(State::cleanMeUp);
    }

    impl.powerFollower_.process(buffer);

    impl.age_ += buffer.getNumFrames();
    if (impl.triggerDelay_) {
        // Should be OK but just in case;
        impl.age_ = max(impl.age_ - *impl.triggerDelay_, 0);
        impl.triggerDelay_ = absl::nullopt;
    }

#if 0
    ASSERT(!hasNanInf(buffer.getConstSpan(0)));
    ASSERT(!hasNanInf(buffer.getConstSpan(1)));
    SFIZZ_CHECK(isReasonableAudio(buffer.getConstSpan(0)));
    SFIZZ_CHECK(isReasonableAudio(buffer.getConstSpan(1)));
#endif
}

void Voice::Impl::resetCrossfades() noexcept
{
    float xfadeValue { 1.0f };
    const auto xfCurve = region_->crossfadeCCCurve;

    const VoiceCCs ccs { resources_.getMidiState(), triggerEvent_.perNoteNumber() };

    for (const auto& mod : region_->crossfadeCCInRange) {
        const auto value = ccs.getCCValue(mod.cc);
        xfadeValue *= crossfadeIn(mod.data, value, xfCurve);
    }

    for (const auto& mod : region_->crossfadeCCOutRange) {
        const auto value = ccs.getCCValue(mod.cc);
        xfadeValue *= crossfadeOut(mod.data, value, xfCurve);
    }

    xfadeSmoother_.reset(xfadeValue);
}

bool Voice::Impl::applyCrossfades(absl::Span<float> modulationSpan) noexcept
{
    // No crossfade: the gain is 1
    if (region_->crossfadeCCInRange.empty() && region_->crossfadeCCOutRange.empty())
        return true;

    const auto numSamples = modulationSpan.size();
    const auto xfCurve = region_->crossfadeCCCurve;

    MidiState& midiState = resources_.getMidiState();
    BufferPool& bufferPool = resources_.getBufferPool();

    auto tempSpan = bufferPool.getBuffer(numSamples);
    auto xfadeSpan = bufferPool.getBuffer(numSamples);

    if (!tempSpan || !xfadeSpan)
        return false;

    fill<float>(*xfadeSpan, 1.0f);

    bool canShortcut = true;
    for (const auto& mod : region_->crossfadeCCInRange) {
        const auto& events = midiState.getCCEvents(mod.cc, triggerEvent_.perNoteNumber());
        canShortcut &= (events.size() == 1);
        linearEnvelope(events, *tempSpan, [&](float x) {
            return crossfadeIn(mod.data, x, xfCurve);
        });
        applyGain<float>(*tempSpan, *xfadeSpan);
    }

    for (const auto& mod : region_->crossfadeCCOutRange) {
        const auto& events = midiState.getCCEvents(mod.cc, triggerEvent_.perNoteNumber());
        canShortcut &= (events.size() == 1);
        linearEnvelope(events, *tempSpan, [&](float x) {
            return crossfadeOut(mod.data, x, xfCurve);
        });
        applyGain<float>(*tempSpan, *xfadeSpan);
    }

    const bool copied = xfadeSmoother_.process(*xfadeSpan, *xfadeSpan, canShortcut);
    applyGain<float>(*xfadeSpan, modulationSpan);
    return canShortcut && copied;
}


bool Voice::Impl::amplitudeEnvelope(absl::Span<float> modulationSpan) noexcept
{
    const auto numSamples = modulationSpan.size();

    ModMatrix& mm = *instrument_->modMatrix;

    // Amplitude EG
    const Modulation ampeg = mm.getModulation(masterAmplitudeTarget_);
    ASSERT(ampeg);
    if (ampeg)
        copy(absl::MakeConstSpan(ampeg.data, numSamples), modulationSpan);
    else
        fill<float>(modulationSpan, 1.0f);

    // Amplitude envelope
    applyGain1<float>(baseGain_, modulationSpan);
    const Modulation amplitude = mm.getModulation(amplitudeTarget_);
    if (amplitude) {
        for (size_t i = 0; i < numSamples; ++i)
            modulationSpan[i] *= amplitude[i];
    }

    // Volume envelope
    applyGain1<float>(db2mag(baseVolumedB_), modulationSpan);
    const Modulation volume = mm.getModulation(volumeTarget_);
    if (volume) {
        for (size_t i = 0; i < numSamples; ++i)
            modulationSpan[i] *= db2mag(volume[i]);
    }

    const bool constant = ampeg.constant && amplitude.constant && volume.constant;

    // Smooth the gain transitions
    const bool copied = gainSmoother_.process(modulationSpan, modulationSpan, constant);
    return constant && copied;
}

bool Voice::Impl::panEnvelopes(absl::Span<float> pan, absl::Span<float> width, absl::Span<float> position, bool stereo) noexcept
{
    ModMatrix& mm = *instrument_->modMatrix;
    const auto envelope = [&mm](absl::Span<float> output, float base, NumericId<ModMatrix::TargetIdTag> target) -> bool {
        fill(output, base);
        if (output.empty())
            return true;
        const Modulation mod = mm.getModulation(target);
        if (mod) {
            for (size_t i = 0; i < output.size(); ++i)
                output[i] += mod[i];
        }
        return mod.constant;
    };
    const bool constantPan = envelope(pan, region_->pan, panTarget_);
    const bool constantWidth = envelope(width, region_->width, widthTarget_);
    const bool constantPosition = envelope(position, region_->position, positionTarget_);
    return constantPan && (!stereo || (constantWidth && constantPosition));
}

void Voice::Impl::panStereo(absl::Span<const float> pan, absl::Span<const float> width, absl::Span<const float> position,
    absl::Span<float> leftBuffer, absl::Span<float> rightBuffer) const noexcept
{
    const bool balance = region_->panLaw == PanLaw::balance;
    if (balance)
        panBalance(pan, leftBuffer, rightBuffer);
    else
        applyPan(pan, leftBuffer, rightBuffer);

    const WidthLaw widthLaw = region_->widthLaw.value_or(
        resources_.getSynthConfig().legacyLevels ? WidthLaw::power : WidthLaw::linear);
    if (widthLaw == WidthLaw::power)
        sfz::width(width, leftBuffer, rightBuffer);
    else
        widthLinear(width, leftBuffer, rightBuffer);

    if (balance) {
        // Unity at center, no make-up gain
        panBalance(position, leftBuffer, rightBuffer);
        return;
    }
    applyPan(position, leftBuffer, rightBuffer);

    // The pan and position stages are -3dB each at center. By default only
    // one stage is compensated (+3dB), so a centered stereo region is -3dB
    // overall, like a mono one. Legacy levels compensate both stages (+6dB).
    const float makeup = resources_.getSynthConfig().legacyLevels ?
        1.9952623149688797f : 1.4125375446227544f;
    applyGain1(makeup, leftBuffer);
    applyGain1(makeup, rightBuffer);
}

void Voice::Impl::panMono(absl::Span<const float> pan, absl::Span<float> leftBuffer, absl::Span<float> rightBuffer) const noexcept
{
    // Prepare for stereo output
    copy<float>(leftBuffer, rightBuffer);

    if (region_->panLaw == PanLaw::balance) {
        // Unity at center, no make-up gain
        panBalance(pan, leftBuffer, rightBuffer);
        return;
    }

    applyPan(pan, leftBuffer, rightBuffer);

    // By default, keep the -3dB of the pan law at center (unity when hard
    // panned). Legacy levels add +3dB to compensate for the pan stage.
    if (resources_.getSynthConfig().legacyLevels) {
        applyGain1(1.4125375446227544f, leftBuffer);
        applyGain1(1.4125375446227544f, rightBuffer);
    }
}

void Voice::Impl::gainStage(AudioSpan<float> buffer, bool stereo) noexcept
{
    const auto numSamples = buffer.getNumFrames();
    const auto leftBuffer = buffer.getSpan(0);
    const auto rightBuffer = buffer.getSpan(1);

    BufferPool& bufferPool = resources_.getBufferPool();
    auto gainBuffer = bufferPool.getBuffer(numSamples);
    auto panBuffer = bufferPool.getBuffer(numSamples);
    auto widthBuffer = bufferPool.getBuffer(numSamples);
    auto positionBuffer = bufferPool.getBuffer(numSamples);
    if (!gainBuffer || !panBuffer || !widthBuffer || !positionBuffer)
        return;

    absl::Span<float> gain = *gainBuffer;
    bool constantGain = amplitudeEnvelope(gain);
    constantGain &= applyCrossfades(gain);
    const bool constantPan = panEnvelopes(*panBuffer, *widthBuffer, *positionBuffer, stereo);

    if (!constantPan) {
        // Moving pan, width or position: apply the stages one by one
        applyGain<float>(gain, leftBuffer);
        if (stereo) {
            applyGain<float>(gain, rightBuffer);
            panStereo(*panBuffer, *widthBuffer, *positionBuffer, leftBuffer, rightBuffer);
        } else {
            panMono(*panBuffer, leftBuffer, rightBuffer);
        }
        return;
    }

    // The pan, width and position stages are linear in the left and right
    // inputs: with constant envelopes, they reduce to a 2x2 matrix, which is
    // the output of the stages for a left-only and a right-only input.
    float left[2] = { 1.0f, 0.0f };
    float right[2] = { 0.0f, 1.0f };
    const float pan2[2] = { (*panBuffer)[0], (*panBuffer)[0] };
    if (stereo) {
        const float width2[2] = { (*widthBuffer)[0], (*widthBuffer)[0] };
        const float position2[2] = { (*positionBuffer)[0], (*positionBuffer)[0] };
        panStereo(pan2, width2, position2, left, right);
    } else {
        panMono(absl::MakeConstSpan(pan2, 1), absl::MakeSpan(left, 1), absl::MakeSpan(right, 1));
    }

    // Apply the gain and the matrix in one pass
    const float* g = gain.data();
    float* l = leftBuffer.data();
    float* r = rightBuffer.data();
    if (constantGain && numSamples > 0) {
        const float g0 = g[0];
        if (stereo) {
            const float ll = left[0], lr = left[1], rl = right[0], rr = right[1];
            for (size_t i = 0; i < numSamples; ++i) {
                const float inL = l[i] * g0;
                const float inR = r[i] * g0;
                l[i] = ll * inL + lr * inR;
                r[i] = rl * inL + rr * inR;
            }
        } else {
            const float gl = left[0], gr = right[0];
            for (size_t i = 0; i < numSamples; ++i) {
                const float in = l[i] * g0;
                l[i] = gl * in;
                r[i] = gr * in;
            }
        }
    } else if (stereo) {
        const float ll = left[0], lr = left[1], rl = right[0], rr = right[1];
        for (size_t i = 0; i < numSamples; ++i) {
            const float inL = l[i] * g[i];
            const float inR = r[i] * g[i];
            l[i] = ll * inL + lr * inR;
            r[i] = rl * inL + rr * inR;
        }
    } else {
        const float gl = left[0], gr = right[0];
        for (size_t i = 0; i < numSamples; ++i) {
            const float in = l[i] * g[i];
            l[i] = gl * in;
            r[i] = gr * in;
        }
    }
}

void Voice::Impl::filterStageMono(AudioSpan<float> buffer) noexcept
{
    const auto numSamples = buffer.getNumFrames();
    const auto leftBuffer = buffer.getSpan(0);
    const float* inputChannel[1] { leftBuffer.data() };
    float* outputChannel[1] { leftBuffer.data() };
    for (unsigned i = 0; i < region_->filters.size(); ++i) {
        filters_[i].process(inputChannel, outputChannel, numSamples);
    }

    for (unsigned i = 0; i < region_->equalizers.size(); ++i) {
        equalizers_[i].process(inputChannel, outputChannel, numSamples);
    }
}

void Voice::Impl::filterStageStereo(AudioSpan<float> buffer) noexcept
{
    const auto numSamples = buffer.getNumFrames();
    const auto leftBuffer = buffer.getSpan(0);
    const auto rightBuffer = buffer.getSpan(1);

    const float* inputChannels[2] { leftBuffer.data(), rightBuffer.data() };
    float* outputChannels[2] { leftBuffer.data(), rightBuffer.data() };

    for (unsigned i = 0; i < region_->filters.size(); ++i) {
        filters_[i].process(inputChannels, outputChannels, numSamples);
    }

    for (unsigned i = 0; i < region_->equalizers.size(); ++i) {
        equalizers_[i].process(inputChannels, outputChannels, numSamples);
    }
}

void Voice::Impl::computePositions(absl::Span<float> jumps, absl::Span<int> indices, absl::Span<float> coeffs, int oversampling) noexcept
{
    const size_t numSamples = jumps.size();
    // The pitch has one value per output frame, which holds over the
    // `oversampling` frames read for it
    const size_t numOutputFrames = numSamples / static_cast<size_t>(oversampling);
    absl::Span<float> pitch = jumps.first(numOutputFrames); // temporary, replaced by the jumps
    const bool constantPitch = pitchEnvelope(pitch);

    // Cap per-sample jumps, so positions stay within the exact integers of float32
    static constexpr float maxJump = static_cast<float>(maxInterpolationJump);
    float baseRatio = pitchRatio_ * speedRatio_ / static_cast<float>(oversampling);
    if (!std::isfinite(baseRatio) || baseRatio < 0.0f)
        baseRatio = 0.0f;

    const auto jumpForPitch = [baseRatio](float cents) -> float {
        const float jump = baseRatio * centsFactor(cents);
        return (jump >= 0.0f) ? min(maxJump, jump) : 0.0f;
    };

    // The pitch is mostly constant over the block, or over runs of frames:
    // compute the jump once for each run.
    const float firstPitch = pitch[0];
    const float constantJump = constantPitch ? jumpForPitch(firstPitch) : 0.0f;
    if (constantPitch) {
        fill<float>(jumps, constantJump);
    } else {
        float runPitch = firstPitch;
        float runJump = jumpForPitch(runPitch);
        for (size_t i = 0; i < numOutputFrames; ++i) {
            if (pitch[i] != runPitch) {
                runPitch = pitch[i];
                runJump = jumpForPitch(runPitch);
            }
            jumps[i] = runJump;
        }

        // Hold each jump over its oversampled frames, from the last frame
        // since the jumps of the output frames are in the first ones
        if (oversampling > 1) {
            for (size_t i = numSamples; i-- > 0;)
                jumps[i] = jumps[i / static_cast<size_t>(oversampling)];
        }
    }

    // Take the first sample if the voice just started
    if (firstFill_)
        jumps.front() = 0.0f;

    // Sum the positions in double: a float running sum over a block is off by
    // about 1e-3 frames, which shows as phase noise above the error of the
    // sinc interpolators. The positions never decrease.
    constexpr double maxPosition = static_cast<double>(maxInterpolationJump);
    constexpr float maxCoeff = 0x1.fffffep-1f;
    const auto setPosition = [&](size_t i, double position) {
        position = min(position, maxPosition);
        const int index = static_cast<int>(position);
        indices[i] = index;
        coeffs[i] = min(static_cast<float>(position - index), maxCoeff);
    };

    const double firstPosition = double { floatPositionOffset_ } + double { jumps.front() };
    if (constantPitch) {
        // No running sum, so no error building up over the block. The loop
        // is the same as setPosition(), written so that it vectorizes.
        const double jump = constantJump;
        int* indexData = indices.data();
        float* coeffData = coeffs.data();
        setPosition(0, firstPosition);
        for (int i = 1, n = static_cast<int>(numSamples); i < n; ++i) {
            const double position = min(firstPosition + jump * static_cast<double>(i), maxPosition);
            const int index = static_cast<int>(position);
            indexData[i] = index;
            coeffData[i] = min(static_cast<float>(position - static_cast<double>(index)), maxCoeff);
        }
    } else {
        double position = firstPosition;
        setPosition(0, position);
        for (size_t i = 1; i < numSamples; ++i) {
            position += jumps[i];
            setPosition(i, position);
        }
    }
}

/**
 * @brief First frame from `first` on whose index is outside [lo, hi], or the
 *        number of frames if there is none.
 */
static unsigned endOfRange(absl::Span<const int> indices, unsigned first, int64_t lo, int64_t hi)
{
    constexpr int64_t intMin = std::numeric_limits<int>::min();
    constexpr int64_t intMax = std::numeric_limits<int>::max();
    const int lo32 = static_cast<int>(clamp(lo, intMin, intMax));
    const int hi32 = static_cast<int>(clamp(hi, intMin, intMax));
    const unsigned size = static_cast<unsigned>(indices.size());
    unsigned end = first;

    // Check chunks of frames at once, which the compiler vectorizes, then
    // the frames of the chunk which leaves the range
    constexpr unsigned chunkSize = 16;
    while (end + chunkSize <= size) {
        int inRange = 1;
        for (unsigned k = 0; k < chunkSize; ++k)
            inRange &= int(indices[end + k] >= lo32) & int(indices[end + k] <= hi32);
        if (!inRange)
            break;

        end += chunkSize;
    }
    while (end < size && indices[end] >= lo32 && indices[end] <= hi32)
        ++end;

    return end;
}

void Voice::Impl::fillWithOversampledData(AudioSpan<float> buffer, int oversampling) noexcept
{
    const size_t numFrames = buffer.getNumFrames();
    if (numFrames == 0)
        return;

    BufferPool& bufferPool = resources_.getBufferPool();
    auto oversampled = bufferPool.getStereoBuffer(numFrames * oversampling);
    if (!oversampled)
        return;

    oversampled->fill(0.0f);
    fillWithData(*oversampled, oversampling);

    auto temp = bufferPool.getBuffer(numFrames * oversampling);
    if (!temp)
        return;

    const size_t numChannels = region_->isStereo() ? 2 : 1;
    for (size_t c = 0; c < numChannels; ++c) {
        downsamplers_[c].process(oversampling, oversampled->getConstSpan(c).data(), buffer.getSpan(c).data(),
            static_cast<int>(numFrames), temp->data(), static_cast<int>(temp->size()));
    }
}

void Voice::Impl::fillWithData(AudioSpan<float> buffer, int oversampling) noexcept
{
    const size_t numSamples = buffer.getNumFrames();
    if (numSamples == 0)
        return;

    if (!currentPromise_) {
        resources_.getLogger().log(LogMessage::Warning, "Missing promise during fillWithData");
        return;
    }

    auto source = currentPromise_->getData();
    if (source.getNumFrames() == 0) {
        resources_.getLogger().log(LogMessage::Warning, "Empty source in promise");
        return;
    }

    const InterpolatorModel model = interpolatorForQuality(getCurrentSampleQuality());
    const InterpolatorSupport support = interpolatorSupport(model);

    // While the file is still streaming, the frames past those published are
    // being written by the loader: stop early enough that the interpolator's
    // taps stay within the published frames.
    const int numPublished = static_cast<int>(source.getNumFrames());
    const bool streaming = numPublished <= int(currentPromise_->information.end);
    const int lastReadable = streaming ? numPublished - 1 - support.last : numPublished - 1;
    const auto sampleEnd = max(0, min(int(sampleEnd_), int(currentPromise_->information.end), lastReadable));
    const int64_t basePos = max(int64_t { 0 }, static_cast<int64_t>(sourcePosition_));

    // An offset at or past the end of the sample mutes the voice (issue #1302).
    // Later on, a voice can be on the last frame because its loop ends there.
    if (firstFill_ && basePos >= sampleEnd) {
        switchState(State::cleanMeUp);
        return;
    }

    BufferPool& bufferPool = resources_.getBufferPool();
    const CurveSet& curves = instrument_->curves;

    // Source positions of the output frames, relative to the current source
    // position: the integral frame and the interpolation coefficient
    auto jumpBuffer = bufferPool.getBuffer(numSamples);
    auto indexBuffer = bufferPool.getIndexBuffer(numSamples);
    auto coeffBuffer = bufferPool.getBuffer(numSamples);
    if (!jumpBuffer || !indexBuffer || !coeffBuffer)
        return;
    const absl::Span<const int> indices = *indexBuffer;
    const absl::Span<const float> coeffs = *coeffBuffer;
    computePositions(*jumpBuffer, *indexBuffer, *coeffBuffer, oversampling);
    firstFill_ = false;

    // Update loop characteristics with the current CC state
    updateLoopInformation();
    const auto loop = this->loop_;

    // Looping logic
    const bool hasLoopSamples = loop.size > 0 && loop.start >= 0
        && loop.end >= loop.start
        && static_cast<size_t>(loop.end) < source.getNumFrames();
    const bool loopCountReached = region_->loopCount && loop_.restarts >= *region_->loopCount;
    const bool loopContinuous = (region_->loopMode == LoopMode::loop_continuous);
    const bool loopSustain = (region_->loopMode == LoopMode::loop_sustain) && !released();
    const bool shouldLoop = hasLoopSamples && (loopSustain || loopContinuous) && !loopCountReached;
    const bool shouldCrossfade = shouldLoop && loop.xfSize > 0;

    /*
               loop start             loop end
                   v                      |
                  /|---------------|\     |
                /  |               |  \   |
              /    |               |    \ v
            /------|---------------|------\
            ^                      ^
        xfin start            xfout start
            <------>               <------>
           xfade size             xfade size
     */

    // Crossfade gains, for a position going from 0 to 1 over the crossfade
    const Curve& sCurve = getSCurve();
    const auto crossfadeIn = [&](float x) -> float {
        if constexpr (config::loopXfadeCurve == 2)
            return sCurve.evalNormalized(x);
        else if constexpr (config::loopXfadeCurve == 1)
            return curves.getCurve(5).evalNormalized(x);
        else
            return clamp(x, 0.0f, 1.0f);
    };
    const auto crossfadeOut = [&](float x) -> float {
        if constexpr (config::loopXfadeCurve == 1)
            return curves.getCurve(6).evalNormalized(x);
        else
            return crossfadeIn(1.0f - x);
    };

    SpanHolder<absl::Span<float>> xfInGainBuffer;
    SpanHolder<absl::Span<float>> xfOutGainBuffer;
    if (shouldCrossfade) {
        xfInGainBuffer = bufferPool.getBuffer(numSamples);
        xfOutGainBuffer = bufferPool.getBuffer(numSamples);
        if (!xfInGainBuffer || !xfOutGainBuffer)
            return;
    }

    // Frames are read in segments: a segment ends where the voice wraps
    // around the loop, reaches the sample end, or crosses into a zone which
    // is read differently (the loop seam windows, the crossfade).
    ReadSegment segment;
    const size_t numChannels = (source.getNumChannels() == 1 || buffer.getNumChannels() == 1) ? 1 : 2;
    for (size_t c = 0; c < numChannels; ++c) {
        segment.sources[c] = source.getConstSpan(c).data();
        segment.outputs[c] = buffer.getChannel(c);
    }
    segment.numSourceFrames = static_cast<int>(source.getNumFrames());
    segment.loopSize = loop.size;

    // Interpolating at the positions [endZoneFirst, loop end] reads past the
    // loop end, and at [loop start, startZoneLast] reads before the loop start.
    const int64_t endZoneFirst = int64_t { loop.end } - support.last + 1;
    const int64_t startZoneLast = int64_t { loop.start } - support.first - 1;
    const auto zoneAt = [&](const LoopSeam& seam, int64_t index) {
        if (seam.wrapsAfterEnd && index >= endZoneFirst && index <= seam.end)
            return ReadSegment::kLoopEnd;
        if (seam.wrapsBeforeStart && index >= seam.start && index <= startZoneLast)
            return ReadSegment::kLoopStart;
        return ReadSegment::kPlain;
    };

    // Once it does not loop, whether the voice plays behind a loop it played:
    // frames before the loop start read from the loop end
    const bool wrappedAfterLoop = shouldLoop || (hasLoopSamples && loop_.restarts > 0);
    const bool canRestartCount = region_->sampleCount && !region_->shouldLoop()
        && sampleSize_ > 0 && sampleSize_ <= sampleEnd
        && static_cast<size_t>(sampleEnd_) < source.getNumFrames();
    const int64_t sampleSize = sampleSize_;

    // Source frames skipped back by loop or count restarts within this block
    int64_t skipped = 0;
    bool looping = shouldLoop;
    // Source position of the last frame read
    SourcePosition lastPosition;

    unsigned i = 0;
    while (i < numSamples) {
        int64_t offset = basePos - skipped;
        int64_t pos = offset + indices[i];

        // Range of source frames that the segment may read at
        int64_t lo = 0;
        int64_t hi = 0;
        bool stopsLooping = false;

        if (looping) {
            if (pos > loop.end) {
                const int64_t loopSize = loop.size;
                const int64_t restarts = (pos - loop.end - 1) / loopSize + 1;
                if (region_->loopCount) {
                    // Not reached yet, otherwise we would not be looping
                    const int64_t remaining = static_cast<int64_t>(*region_->loopCount) - loop_.restarts;
                    if (restarts > remaining) {
                        // Skip the remaining loops: this frame is past the loop end on the last pass
                        skipped += remaining * loopSize;
                        loop_.restarts = *region_->loopCount;
                        looping = false;
                        continue;
                    }
                }
                pos -= restarts * loopSize;
                skipped += restarts * loopSize;
                offset = basePos - skipped;
                const uint64_t totalRestarts = static_cast<uint64_t>(loop_.restarts) + static_cast<uint64_t>(restarts);
                loop_.restarts = static_cast<uint32_t>(min(totalRestarts, static_cast<uint64_t>(std::numeric_limits<uint32_t>::max())));
            }

            // On the last restart, play on past the loop end
            stopsLooping = region_->loopCount && loop_.restarts >= *region_->loopCount;
            segment.seam = { loop.start, loop.end, true, loop_.restarts > 0 };
            hi = loop.end;
        } else {
            if (pos >= sampleEnd && canRestartCount && count_ < *region_->sampleCount) {
                const int64_t excess = pos - sampleEnd;
                const int64_t neededRestarts = excess / sampleSize + 1;
                const int64_t remaining = static_cast<int64_t>(*region_->sampleCount - count_);
                const int64_t restarts = min(neededRestarts, remaining);
                pos -= restarts * sampleSize;
                skipped += restarts * sampleSize;
                offset = basePos - skipped;
                count_ += static_cast<uint32_t>(restarts);
            }

            segment.seam = { loop.start, loop.end, false, wrappedAfterLoop };

            if (pos >= sampleEnd) {
                // The rest of the block holds at the sample end
                off(int(i) / oversampling, true);
                segment.hold(i, static_cast<unsigned>(numSamples), sampleEnd, 0x1.fffffep-1f);
                segment.zone = zoneAt(segment.seam, sampleEnd);
                readSegment(segment, numChannels, model);
                lastPosition = segment.lastPosition();
                break;
            }

            hi = sampleEnd - 1;
        }

        const LoopSeam& seam = segment.seam;
        const int64_t index = max(pos, int64_t { 0 });

        // Zone of the first frame, and frames where the zone may change
        const auto boundary = [&](int64_t b) {
            if (b <= index)
                lo = max(lo, b);
            else
                hi = min(hi, b - 1);
        };

        if (seam.wrapsAfterEnd)
            boundary(endZoneFirst);
        if (seam.wrapsBeforeStart) {
            boundary(seam.start);
            boundary(startZoneLast + 1);
        }
        bool crossfade = false;
        if (looping && shouldCrossfade) {
            boundary(loop.xfOutStart);
            crossfade = index >= loop.xfOutStart;
        }

        if (pos < 0) {
            // Clamped to the first frame: read it alone
            segment.hold(i, i + 1, 0, coeffs[i]);
        } else {
            // Extend the segment over the next frames in the range
            const unsigned end = stopsLooping ? i + 1 : endOfRange(indices, i + 1, lo - offset, hi - offset);
            segment.follow(i, end, offset, indices.data(), coeffs.data());
        }
        segment.zone = zoneAt(seam, index);

        if (crossfade) {
            // Fade out the signal nearing the loop end, and fade in the signal
            // preceding the loop start, which the loop start continues.
            float* xfInGain = xfInGainBuffer->data();
            float* xfOutGain = xfOutGainBuffer->data();
            for (unsigned j = segment.first; j < segment.last; ++j) {
                const float xfPos = (segment.positionAt(j) - float(loop.xfOutStart)) / float(loop.xfSize);
                xfInGain[j] = crossfadeIn(xfPos);
                xfOutGain[j] = crossfadeOut(xfPos);
            }
            segment.crossfade(xfOutGain, xfInGain);
        }

        readSegment(segment, numChannels, model);
        lastPosition = segment.lastPosition();

        if (stopsLooping)
            looping = false;

        i = segment.last;
    }

    sourcePosition_ = lastPosition.index;
    floatPositionOffset_ = lastPosition.coeff;

#if 1
    ASSERT(!hasNanInf(buffer.getConstSpan(0)));
    ASSERT(!hasNanInf(buffer.getConstSpan(1)));
    SFIZZ_CHECK(isReasonableAudio(buffer.getConstSpan(0)));
    SFIZZ_CHECK(isReasonableAudio(buffer.getConstSpan(1)));
#endif
}


/**
 * @brief Copy the frames [first, first + size) of a source, as a voice playing
 *        across the loop seam reads them.
 */
static void copyAcrossLoopSeam(
    const float* source, int numFrames, int first, int size,
    int loopStart, int loopEnd, bool wrapsBeforeStart, bool wrapsAfterEnd, float* output)
{
    const int loopSize = loopEnd - loopStart + 1;
    // Position within the loop of the frame read when wrapping
    int phase = (first - loopStart) % loopSize;
    if (phase < 0)
        phase += loopSize;

    for (int i = 0, pos = first; i < size; ++i, ++pos) {
        const bool wraps = (pos < loopStart) ? wrapsBeforeStart : (pos > loopEnd && wrapsAfterEnd);
        if (wraps)
            output[i] = source[loopStart + phase];
        else
            output[i] = (pos >= 0 && pos < numFrames) ? source[pos] : 0.0f;

        phase = (phase + 1 < loopSize) ? phase + 1 : 0;
    }
}

#if SIMDE_NATURAL_VECTOR_SIZE_GE(128)
/**
 * @brief Gather the source values an interpolator reads for 4 frames, into
 *        rows: `rows[k]` holds the values at `frames[j] + k`, lane j for frame j.
 */
template <int NumRows>
static inline void gatherRowsX4(const float* source, const int64_t* frames, simde__m128* rows)
{
    const float* f0 = source + frames[0];
    const float* f1 = source + frames[1];
    const float* f2 = source + frames[2];
    const float* f3 = source + frames[3];
    if constexpr (NumRows == 2) {
        // Two consecutive values per frame
        const simde__m128 a = simde_mm_loadh_pi(simde_mm_loadl_pi(simde_mm_setzero_ps(),
            reinterpret_cast<const simde__m64*>(f0)), reinterpret_cast<const simde__m64*>(f1));
        const simde__m128 b = simde_mm_loadh_pi(simde_mm_loadl_pi(simde_mm_setzero_ps(),
            reinterpret_cast<const simde__m64*>(f2)), reinterpret_cast<const simde__m64*>(f3));
        rows[0] = simde_mm_shuffle_ps(a, b, SIMDE_MM_SHUFFLE(2, 0, 2, 0));
        rows[1] = simde_mm_shuffle_ps(a, b, SIMDE_MM_SHUFFLE(3, 1, 3, 1));
    } else {
        static_assert(NumRows == 4, "Gathers 2 or 4 rows");
        rows[0] = simde_mm_loadu_ps(f0);
        rows[1] = simde_mm_loadu_ps(f1);
        rows[2] = simde_mm_loadu_ps(f2);
        rows[3] = simde_mm_loadu_ps(f3);
        SIMDE_MM_TRANSPOSE4_PS(rows[0], rows[1], rows[2], rows[3]);
    }
}
#endif

template <InterpolatorModel M, size_t NumChannels>
void Voice::Impl::readSegment(const ReadSegment& segment)
{
    constexpr InterpolatorSupport support = interpolatorSupport(M);
    constexpr int windowSize = (support.last - support.first) + max(support.last, -support.first);
    const LoopSeam& seam = segment.seam;
    const int numFrames = segment.numSourceFrames;

    // Near the loop seam, copy what the voice plays around the seam into
    // windows, and interpolate from there.
    float windows[NumChannels][windowSize];
    const float* bases[NumChannels] {};
    int64_t baseFirst = 0; // source frame at bases[c][0]
    switch (segment.zone) {
    case ReadSegment::kPlain:
        for (size_t c = 0; c < NumChannels; ++c)
            bases[c] = segment.sources[c];
        break;
    case ReadSegment::kLoopEnd:
        baseFirst = seam.end - support.last + 1 + support.first;
        for (size_t c = 0; c < NumChannels; ++c) {
            copyAcrossLoopSeam(segment.sources[c], numFrames, static_cast<int>(baseFirst), windowSize,
                seam.start, seam.end, seam.wrapsBeforeStart, true, windows[c]);
            bases[c] = windows[c];
        }
        break;
    case ReadSegment::kLoopStart:
        baseFirst = seam.start + support.first;
        for (size_t c = 0; c < NumChannels; ++c) {
            copyAcrossLoopSeam(segment.sources[c], numFrames, static_cast<int>(baseFirst), windowSize,
                seam.start, seam.end, true, seam.wrapsAfterEnd, windows[c]);
            bases[c] = windows[c];
        }
        break;
    }

    // In a crossfade, the faded in signal reads the frames before the loop
    // start, as they are; after the loop end, they are read from the loop
    // start, which happens for loops shorter than the interpolator.
    const bool crossfade = segment.xfInGain != nullptr;
    const int64_t xfInEndZoneFirst = int64_t { seam.end } - support.last + 1;
    const int64_t xfInWindowFirst = xfInEndZoneFirst + support.first;
    const bool xfInMayWrap = crossfade && seam.start - 1 >= xfInEndZoneFirst;
    float xfInWindows[NumChannels][windowSize];
    if (xfInMayWrap) {
        for (size_t c = 0; c < NumChannels; ++c)
            copyAcrossLoopSeam(segment.sources[c], numFrames, static_cast<int>(xfInWindowFirst), windowSize,
                seam.start, seam.end, false, true, xfInWindows[c]);
    }

    const int maxIndex = numFrames - 1;
    float* const* outputs = segment.outputs;
    const int* indices = segment.indices;
    const float* coeffs = segment.coeffs;
    unsigned j = segment.first;
    const unsigned last = segment.last;

#if SIMDE_NATURAL_VECTOR_SIZE_GE(128)
    // Interpolate 4 frames at a time, lane j of each vector for frame j
    if constexpr (InterpolatorX4<M>::available) {
        using X4 = InterpolatorX4<M>;
        if (indices && !xfInMayWrap) {
            const int64_t shift = segment.offset - baseFirst + X4::first;
            const int64_t xfInShift = segment.offset - segment.loopSize + X4::first;
            for (; j + 4 <= last; j += 4) {
                const typename X4::Coeffs k = X4::prepare(simde_mm_loadu_ps(&coeffs[j]));
                int64_t frames[4];
                int64_t xfInFrames[4];
                for (int l = 0; l < 4; ++l) {
                    frames[l] = shift + indices[j + l];
                    xfInFrames[l] = xfInShift + indices[j + l];
                }

                for (size_t c = 0; c < NumChannels; ++c) {
                    simde__m128 rows[X4::numRows];
                    gatherRowsX4<X4::numRows>(bases[c], frames, rows);
                    simde__m128 y = X4::apply(k, rows);
                    if (crossfade) {
                        y = simde_mm_mul_ps(y, simde_mm_loadu_ps(&segment.xfOutGain[j]));
                        gatherRowsX4<X4::numRows>(segment.sources[c], xfInFrames, rows);
                        const simde__m128 xfIn = X4::apply(k, rows);
                        y = simde_mm_add_ps(y, simde_mm_mul_ps(simde_mm_loadu_ps(&segment.xfInGain[j]), xfIn));
                    }
                    simde_mm_storeu_ps(&outputs[c][j], y);
                }
            }
        }
    }
#endif

    // Interpolate the other frames one at a time
    for (; j < last; ++j) {
        const int64_t index = indices ? segment.offset + indices[j] : segment.constIndex;
        const float coeff = coeffs ? coeffs[j] : segment.constCoeff;
        ASSERT(index >= 0 && index <= maxIndex);

        const float* frames[NumChannels];
        float output[NumChannels];
        for (size_t c = 0; c < NumChannels; ++c)
            frames[c] = bases[c] + (index - baseFirst);
        interpolateChannels<M, NumChannels>(frames, coeff, output);

        if (crossfade) {
            const int64_t xfInIndex = index - segment.loopSize;
            ASSERT(xfInIndex >= 0);
            const bool xfInWraps = xfInIndex >= xfInEndZoneFirst;
            const float* xfInFrames[NumChannels];
            float xfInOutput[NumChannels];
            for (size_t c = 0; c < NumChannels; ++c) {
                xfInFrames[c] = xfInWraps
                    ? &xfInWindows[c][xfInIndex - xfInWindowFirst]
                    : &segment.sources[c][clamp<int64_t>(xfInIndex, 0, maxIndex)];
            }
            interpolateChannels<M, NumChannels>(xfInFrames, coeff, xfInOutput);
            for (size_t c = 0; c < NumChannels; ++c) {
                output[c] = output[c] * segment.xfOutGain[j];
                output[c] += segment.xfInGain[j] * xfInOutput[c];
            }
        }

        for (size_t c = 0; c < NumChannels; ++c)
            outputs[c][j] = output[c];
    }
}

void Voice::Impl::readSegment(const ReadSegment& segment, size_t numChannels, InterpolatorModel model)
{
#define SFIZZ_READ_SEGMENT_CASE(M)                    \
    case M:                                           \
        if (numChannels == 1)                         \
            readSegment<M, 1>(segment);               \
        else                                          \
            readSegment<M, 2>(segment);               \
        break;

    switch (model) {
    SFIZZ_READ_SEGMENT_CASE(kInterpolatorNearest)
    SFIZZ_READ_SEGMENT_CASE(kInterpolatorLinear)
    SFIZZ_READ_SEGMENT_CASE(kInterpolatorHermite3)
    SFIZZ_READ_SEGMENT_CASE(kInterpolatorBspline3)
    SFIZZ_READ_SEGMENT_CASE(kInterpolatorSinc8)
    SFIZZ_READ_SEGMENT_CASE(kInterpolatorSinc12)
    SFIZZ_READ_SEGMENT_CASE(kInterpolatorSinc16)
    SFIZZ_READ_SEGMENT_CASE(kInterpolatorSinc24)
    SFIZZ_READ_SEGMENT_CASE(kInterpolatorSinc36)
    SFIZZ_READ_SEGMENT_CASE(kInterpolatorSinc48)
    SFIZZ_READ_SEGMENT_CASE(kInterpolatorSinc60)
    SFIZZ_READ_SEGMENT_CASE(kInterpolatorSinc72)
    }

#undef SFIZZ_READ_SEGMENT_CASE
}

InterpolatorModel Voice::Impl::interpolatorForQuality(int quality) noexcept
{
    // B-spline has a faster decay of aliasing than Hermite, but no zero-crossings
    // at integer positions. Hermite is preferred for its lower pass-band attenuation.
    switch (clamp(quality, 0, 10)) {
    case 0:
        return kInterpolatorNearest;
    case 1:
        return kInterpolatorLinear;
    case 2:
        return kInterpolatorHermite3;
    case 3:
        return kInterpolatorSinc8;
    case 4:
        return kInterpolatorSinc12;
    case 5:
        return kInterpolatorSinc16;
    case 6:
        return kInterpolatorSinc24;
    case 7:
        return kInterpolatorSinc36;
    case 8:
        return kInterpolatorSinc48;
    case 9:
        return kInterpolatorSinc60;
    default:
        return kInterpolatorSinc72;
    }
}

const Curve& Voice::Impl::getSCurve()
{
    static const Curve curve = []() -> Curve {
        constexpr unsigned N = Curve::NumValues;
        float values[N];
        for (unsigned i = 0; i < N; ++i) {
            double x = i / double(N - 1);
            values[i] = float((1.0 - std::cos(M_PI * x)) * 0.5);
        }
        return Curve::buildFromPoints(values);
    }();
    return curve;
}

void Voice::Impl::fillWithGenerator(AudioSpan<float> buffer) noexcept
{
    const auto leftSpan = buffer.getSpan(0);
    const auto rightSpan  = buffer.getSpan(1);

    if (region_->sampleId.filename() == "*noise") {
        auto gen = [&]() {
            return uniformNoiseDist_(noiseGenerator_);
        };
        absl::c_generate(leftSpan, gen);
        absl::c_generate(rightSpan, gen);
    } else if (region_->sampleId.filename() == "*gnoise") {
        // You need to wrap in a lambda, otherwise generate will
        // make a copy of the gaussian distribution *along with its state*
        // leading to periodic behavior....
        auto gen = [&]() {
            return gaussianNoiseDist_();
        };
        absl::c_generate(leftSpan, gen);
        absl::c_generate(rightSpan, gen);
    } else {
        const size_t numFrames = buffer.getNumFrames();

        BufferPool& bufferPool = resources_.getBufferPool();
        ModMatrix& modMatrix = *instrument_->modMatrix;

        auto frequencies = bufferPool.getBuffer(numFrames);
        if (!frequencies)
            return;

        absl::Span<float> pitch = *frequencies; // temporary
        pitchEnvelope(pitch);

        const float keycenterFrequency = midiNoteFrequency(pitchKeycenter_);
        const float baseRatio = pitchRatio_ * keycenterFrequency;

        for (size_t i = 0; i < numFrames; ++i)
            (*frequencies)[i] = baseRatio * centsFactor(pitch[i]);

        auto detuneSpan = bufferPool.getBuffer(numFrames);
        if (!detuneSpan)
            return;

        const int oscillatorMode = region_->oscillatorMode;
        const int oscillatorMulti = region_->oscillatorMulti;
        const int quality = getCurrentOscillatorQuality();

        if (oscillatorMode <= 0 && oscillatorMulti < 2) {
            // single oscillator
            auto tempSpan = bufferPool.getBuffer(numFrames);
            if (!tempSpan)
                return;

            WavetableOscillator& osc = waveOscillators_[0];
            osc.setQuality(quality);
            fill(*detuneSpan, 1.0f);
            osc.processModulated(frequencies->data(), detuneSpan->data(), tempSpan->data(), buffer.getNumFrames());
            copy<float>(*tempSpan, leftSpan);
            copy<float>(*tempSpan, rightSpan);
        }
        else if (oscillatorMode <= 0 && oscillatorMulti >= 3) {
            // unison oscillator
            auto tempSpan = bufferPool.getBuffer(numFrames);
            auto tempLeftSpan = bufferPool.getBuffer(numFrames);
            auto tempRightSpan = bufferPool.getBuffer(numFrames);
            if (!tempSpan || !tempLeftSpan || !tempRightSpan)
                return;

            const float* detuneMod = modMatrix.getModulation(oscillatorDetuneTarget_).data;
            for (unsigned u = 0, uSize = waveUnisonSize_; u < uSize; ++u) {
                WavetableOscillator& osc = waveOscillators_[u];
                osc.setQuality(quality);
                if (!detuneMod)
                    fill(*detuneSpan, waveDetuneRatio_[u]);
                else {
                    for (size_t i = 0; i < numFrames; ++i)
                        (*detuneSpan)[i] = centsFactor(detuneMod[i]);
                    applyGain1(waveDetuneRatio_[u], *detuneSpan);
                }
                osc.processModulated(frequencies->data(), detuneSpan->data(), tempSpan->data(), numFrames);
                if (u == 0) {
                    applyGain1<float>(waveLeftGain_[u], *tempSpan, *tempLeftSpan);
                    applyGain1<float>(waveRightGain_[u], *tempSpan, *tempRightSpan);
                }
                else {
                    multiplyAdd1<float>(waveLeftGain_[u], *tempSpan, *tempLeftSpan);
                    multiplyAdd1<float>(waveRightGain_[u], *tempSpan, *tempRightSpan);
                }
            }

            copy<float>(*tempLeftSpan, leftSpan);
            copy<float>(*tempRightSpan, rightSpan);
        }
        else {
            // modulated oscillator
            auto tempSpan = bufferPool.getBuffer(numFrames);
            if (!tempSpan)
                return;

            WavetableOscillator& oscCar = waveOscillators_[0];
            WavetableOscillator& oscMod = waveOscillators_[1];
            oscCar.setQuality(quality);
            oscMod.setQuality(quality);

            // compute the modulator
            auto modulatorSpan = bufferPool.getBuffer(numFrames);
            if (!modulatorSpan)
                return;

            const float* detuneMod = modMatrix.getModulation(oscillatorDetuneTarget_).data;
            if (!detuneMod)
                fill(*detuneSpan, waveDetuneRatio_[1]);
            else {
                for (size_t i = 0; i < numFrames; ++i)
                    (*detuneSpan)[i] = centsFactor(detuneMod[i]);
                applyGain1(waveDetuneRatio_[1], *detuneSpan);
            }

            oscMod.processModulated(frequencies->data(), detuneSpan->data(), modulatorSpan->data(), numFrames);

            // scale the modulator
            const float oscillatorModDepth = region_->oscillatorModDepth;
            if (oscillatorModDepth != 1.0f)
                applyGain1(oscillatorModDepth, *modulatorSpan);
            const float* modDepthMod = modMatrix.getModulation(oscillatorModDepthTarget_).data;
            if (modDepthMod)
                applyGain(absl::MakeConstSpan(modDepthMod, numFrames), *modulatorSpan);

            // compute carrier×modulator
            switch (region_->oscillatorMode) {
            case 0: // RM synthesis
            default:
                fill(*detuneSpan, 1.0f);
                oscCar.processModulated(frequencies->data(), detuneSpan->data(), tempSpan->data(), buffer.getNumFrames());
                applyGain<float>(*modulatorSpan, *tempSpan);
                break;

            case 1: // PM synthesis
                // Note(jpc): not implemented, just do FM instead
                goto fm_synthesis;
                break;

            case 2: // FM synthesis
            fm_synthesis:
                fill(*detuneSpan, 1.0f);
                multiplyAdd<float>(*modulatorSpan, *frequencies, *frequencies);
                oscCar.processModulated(frequencies->data(), detuneSpan->data(), tempSpan->data(), buffer.getNumFrames());
                break;
            }

            copy<float>(*tempSpan, leftSpan);
            copy<float>(*tempSpan, rightSpan);
        }
    }

#if 0
    ASSERT(!hasNanInf(buffer.getConstSpan(0)));
    ASSERT(!hasNanInf(buffer.getConstSpan(1)));
    SFIZZ_CHECK(isReasonableAudio(buffer.getConstSpan(0)));
    SFIZZ_CHECK(isReasonableAudio(buffer.getConstSpan(1)));
#endif
}

bool Voice::released() const noexcept
{
    Impl& impl = *impl_;
    return impl.released();
}

bool Voice::releasing() const noexcept
{
    Impl& impl = *impl_;
    return impl.releaseSent_ || impl.released();
}

bool Voice::Impl::released() const noexcept
{
    if (!region_ || state_ != State::playing)
        return true;


    if (!region_->flexAmpEG)
        return egAmplitude_.isReleased();
    else
        return flexEGs_[*region_->flexAmpEG]->isReleased();
}

bool Voice::checkOffGroup(const Region* other, int delay, int noteNumber) noexcept
{
    Impl& impl = *impl_;
    const Layer* layer = impl.layer_;
    const Region* region = impl.region_;
    if (region == nullptr || other == nullptr)
        return false;

    if (impl.offed_)
        return false;

    const bool cakewalkSelfChoke = impl.instrument_->selfChokeMode == SelfChokeMode::Cakewalk;
    if (region->offBy && *region->offBy == other->group
        && (!cakewalkSelfChoke
            || region->group != other->group || !layer->ccSwitched_.all() || noteNumber != impl.triggerEvent_.number)) {
        off(delay);
        return true;
    }

    return false;
}

void Voice::reset() noexcept
{
    Impl& impl = *impl_;
    impl.switchState(State::idle);
    impl.instrument_ = nullptr;
    impl.layer_ = nullptr;
    impl.region_ = nullptr;
    impl.currentPromise_.reset();
    impl.sourcePosition_ = 0;
    impl.age_ = 0;
    impl.firstFill_ = true;
    impl.count_ = 1;
    impl.floatPositionOffset_ = 0.0f;
    impl.noteIsOff_ = false;
    impl.sostenutoState_ = Impl::SostenutoState::Up;
    impl.offed_ = false;
    impl.fastOffed_ = false;
    impl.releaseSent_ = false;

    impl.resetLoopInformation();

    impl.powerFollower_.clear();

    for (auto& filter : impl.filters_)
        filter.reset();

    for (auto& eq : impl.equalizers_)
        eq.reset();

    impl.egAmplitude_.clear();
    if (impl.egPitch_)
        impl.egPitch_->clear();

    if (impl.egFilter_)
        impl.egFilter_->clear();

    for (auto& eg : impl.flexEGs_) {
        if (eg)
            eg->clear();
    }

    for (auto& lfo : impl.lfos_) {
        if (lfo)
            lfo->clear();
    }

    if (impl.lfoAmplitude_)
        impl.lfoAmplitude_->clear();

    if (impl.lfoPitch_)
        impl.lfoPitch_->clear();

    if (impl.lfoFilter_)
        impl.lfoFilter_->clear();

    for (WavetableOscillator& osc : impl.waveOscillators_) {
        osc.setWavetable(nullptr);
        osc.clear();
    }

    removeVoiceFromRing();
}

void Voice::Impl::resetLoopInformation() noexcept
{
    loop_.start = 0;
    loop_.end = 0;
    loop_.size = 0;
    loop_.xfSize = 0;
    loop_.xfOutStart = 0;
    loop_.xfInStart = 0;
    loop_.restarts = 0;
}

void Voice::Impl::updateLoopInformation() noexcept
{
    if (!region_ || !currentPromise_)
        return;

    if (!region_->shouldLoop())
        return;

    const Region& region = *region_;
    const VoiceCCs ccs { resources_.getMidiState(), triggerEvent_.perNoteNumber() };
    const FileInformation& info = currentPromise_->information;
    const double rate = info.sampleRate;

    const int64_t start = static_cast<int64_t>(loopStart(region, ccs));
    const int64_t end = max(static_cast<int64_t>(loopEnd(region, ccs)), start);
    const int64_t size = end + 1 - start;
    const int64_t maxInt = std::numeric_limits<int>::max();

    loop_.start = static_cast<int>(min(start, maxInt));
    loop_.end = static_cast<int>(min(end, maxInt));
    loop_.size = static_cast<int>(min(size, maxInt));

    const int maxXfSize = min(loop_.start, loop_.size);
    const double rawXfSize = max(0.0, static_cast<double>(region.loopCrossfade) * rate);
    // Clamp the crossfade to the loop size and the part available before the loop starts
    loop_.xfSize = (rawXfSize >= static_cast<double>(maxXfSize))
        ? maxXfSize
        : static_cast<int>(lroundPositive(rawXfSize));
    loop_.xfOutStart = static_cast<int>(min(end + 1 - loop_.xfSize, maxInt));
    loop_.xfInStart = loop_.start - loop_.xfSize;
}

void Voice::setNextSisterVoice(Voice* voice) noexcept
{
    // Should never be null
    ASSERT(voice);
    nextSisterVoice_ = voice;
}

void Voice::setPreviousSisterVoice(Voice* voice) noexcept
{
    // Should never be null
    ASSERT(voice);
    previousSisterVoice_ = voice;
}

void Voice::removeVoiceFromRing() noexcept
{
    previousSisterVoice_->setNextSisterVoice(nextSisterVoice_);
    nextSisterVoice_->setPreviousSisterVoice(previousSisterVoice_);
    previousSisterVoice_ = this;
    nextSisterVoice_ = this;
}

float Voice::getAveragePower() const noexcept
{
    Impl& impl = *impl_;
    if (impl.followPower_)
        return impl.powerFollower_.getAveragePower();
    else
        return 0.0f;
}

bool Voice::eligibleForRelease() const noexcept
{
    Impl& impl = *impl_;
    return impl.state_ == State::playing && !impl.fastOffed_;
}

bool Voice::noteIsOff() const noexcept
{
    Impl& impl = *impl_;
    return impl.noteIsOff_;
}

bool Voice::offedOrFree() const noexcept
{
    Impl& impl = *impl_;
    if (impl.state_ != State::playing)
        return true;

    return impl.offed_;
}

void Voice::setMaxFiltersPerVoice(size_t numFilters)
{
    Impl& impl = *impl_;
    if (numFilters == impl.filters_.size())
        return;

    impl.filters_.clear();
    for (unsigned i = 0; i < numFilters; ++i) {
        impl.filters_.emplace_back(impl.resources_);
        impl.filters_.back().setSampleRate(impl.sampleRate_);
    }
}

void Voice::setMaxEQsPerVoice(size_t numFilters)
{
    Impl& impl = *impl_;
    if (numFilters == impl.equalizers_.size())
        return;

    impl.equalizers_.clear();
    for (unsigned i = 0; i < numFilters; ++i) {
        impl.equalizers_.emplace_back(impl.resources_);
        impl.equalizers_.back().setSampleRate(impl.sampleRate_);
    }
}

void Voice::setMaxLFOsPerVoice(size_t numLFOs)
{
    Impl& impl = *impl_;
    Resources& resources = impl.resources_;

    impl.lfos_.resize(numLFOs);

    for (size_t i = 0; i < numLFOs; ++i) {
        auto lfo = absl::make_unique<LFO>(resources);
        lfo->setSampleRate(impl.sampleRate_);
        impl.lfos_[i] = std::move(lfo);
    }
}

void Voice::setMaxFlexEGsPerVoice(size_t numFlexEGs)
{
    Impl& impl = *impl_;
    Resources& resources = impl.resources_;

    impl.flexEGs_.resize(numFlexEGs);

    for (size_t i = 0; i < numFlexEGs; ++i) {
        auto eg = absl::make_unique<FlexEnvelope>(resources.getMidiState());
        eg->setSampleRate(impl.sampleRate_);
        impl.flexEGs_[i] = std::move(eg);
    }
}

void Voice::setPitchEGEnabledPerVoice(bool havePitchEG)
{
    Impl& impl = *impl_;
    if (havePitchEG)
        impl.egPitch_.reset(new ADSREnvelope(impl.resources_.getMidiState()));
    else
        impl.egPitch_.reset();
}

void Voice::setFilterEGEnabledPerVoice(bool haveFilterEG)
{
    Impl& impl = *impl_;
    if (haveFilterEG)
        impl.egFilter_.reset(new ADSREnvelope(impl.resources_.getMidiState()));
    else
        impl.egFilter_.reset();
}

void Voice::setAmplitudeLFOEnabledPerVoice(bool haveAmplitudeLFO)
{
    Impl& impl = *impl_;
    Resources& res = impl.resources_;
    if (haveAmplitudeLFO) {
        LFO* lfo = new LFO(res);
        impl.lfoAmplitude_.reset(lfo);
        lfo->setSampleRate(impl.sampleRate_);
    }
    else
        impl.lfoAmplitude_.reset();
}

void Voice::setPitchLFOEnabledPerVoice(bool havePitchLFO)
{
    Impl& impl = *impl_;
    Resources& res = impl.resources_;
    if (havePitchLFO) {
        LFO* lfo = new LFO(res);
        impl.lfoPitch_.reset(lfo);
        lfo->setSampleRate(impl.sampleRate_);
    }
    else
        impl.lfoPitch_.reset();
}

void Voice::setFilterLFOEnabledPerVoice(bool haveFilterLFO)
{
    Impl& impl = *impl_;
    Resources& res = impl.resources_;
    if (haveFilterLFO) {
        LFO* lfo = new LFO(res);
        impl.lfoFilter_.reset(lfo);
        lfo->setSampleRate(impl.sampleRate_);
    }
    else
        impl.lfoFilter_.reset();
}

void Voice::Impl::setupOscillatorUnison()
{
    const int m = region_->oscillatorMulti;
    const float d = region_->oscillatorDetune;

    // 3-9: unison mode, 1: normal/RM, 2: PM/FM
    if (m < 3 || region_->oscillatorMode > 0) {
        waveUnisonSize_ = 1;
        // carrier
        waveDetuneRatio_[0] = 1.0;
        waveLeftGain_[0] = 1.0;
        waveRightGain_[0] = 1.0;
        // modulator
        const float modDepth = region_->oscillatorModDepth;
        waveDetuneRatio_[1] = centsFactor(d);
        waveLeftGain_[1] = modDepth;
        waveRightGain_[1] = modDepth;
        return;
    }

    // oscillator count, aka. unison size
    waveUnisonSize_ = m;

    // detune (cents)
    float detunes[config::oscillatorsPerVoice];
    detunes[0] = 0.0;
    detunes[1] = -d;
    detunes[2] = +d;
    for (int i = 3; i < m; ++i) {
        int n = (i - 1) / 2;
        detunes[i] = d * ((i & 1) ? -0.25f : +0.25f) * float(n);
    }

    // detune (ratio)
    for (int i = 0; i < m; ++i)
        waveDetuneRatio_[i] = centsFactor(detunes[i]);

    // gains
    waveLeftGain_[0] = 0.0;
    waveRightGain_[m - 1] = 0.0;
    for (int i = 0; i < m - 1; ++i) {
        float g = 1.0f - float(i) / float(m - 1);
        waveLeftGain_[m - 1 - i] = g;
        waveRightGain_[i] = g;
    }

}

void Voice::Impl::switchState(State s)
{
    if (s != state_) {
        const State prevState = state_;
        state_ = s;
        Logger& logger = resources_.getLogger();
        if (s == State::playing)
            logger.send(triggerDelay_.value_or(0), LogMessage::VoiceStarted, id_.number(), layer_ ? layer_->getIndex() : -1, triggerEvent_.number, triggerEvent_.value, static_cast<int32_t>(triggerEvent_.type));
        else if (prevState == State::playing && (s == State::idle || s == State::cleanMeUp))
            logger.send(LogMessage::VoiceEnded, id_.number());

        if (stateListener_)
            stateListener_->onVoiceStateChanging(id_, s);
    }
}

bool Voice::Impl::pitchEnvelope(absl::Span<float> pitchSpan) noexcept
{
    const size_t numFrames = pitchSpan.size();

    const MidiState& midiState = resources_.getMidiState();
    const EventVector& events = midiState.getPitchEvents(triggerEvent_.perNoteNumber());
    const auto bendLambda = [this](float bend) {
        return region_->getBendInCents(bend);
    };

    if (region_->bendStep > 1.0f)
        linearEnvelope(events, pitchSpan, bendLambda, region_->bendStep);
    else
        linearEnvelope(events, pitchSpan, bendLambda);
    const bool constantBend = events.size() == 1;
    const bool copied = bendSmoother_.process(pitchSpan, pitchSpan, constantBend);
    const bool constantGlide = addGlide(pitchSpan);

    ModMatrix& mm = *instrument_->modMatrix;

    const Modulation mod = mm.getModulation(pitchTarget_);
    if (mod)
        add<float>(mod.span(numFrames), pitchSpan);

    return constantBend && copied && constantGlide && mod.constant;
}

bool Voice::Impl::addGlide(absl::Span<float> pitchSpan) noexcept
{
    const MidiState& midiState = resources_.getMidiState();
    const int note = triggerEvent_.perNoteNumber();

    // Once the note starts again, its pitch is the one of the new voices
    if (midiState.getNotePitch(note) && midiState.getNoteOnCount(note) == noteOnCount_) {
        const EventVector& events = midiState.getNotePitchEvents(note);
        const auto toCents = [this](float pitch) {
            return region_->pitchKeytrack * (pitch - startPitch_);
        };

        glideInCents_ = toCents(events.back().value);
        if (events.size() > 1) {
            auto glide = resources_.getBufferPool().getBuffer(pitchSpan.size());
            if (glide) {
                linearEnvelope(events, *glide, toCents);
                add<float>(*glide, pitchSpan);
                return false;
            }
        }
    }

    if (glideInCents_ != 0.0f)
        add1<float>(glideInCents_, pitchSpan);

    return true;
}

void Voice::Impl::resetSmoothers() noexcept
{
    bendSmoother_.reset(0.0f);
    gainSmoother_.reset(0.0f);
}

void Voice::Impl::saveModulationTargets(const Region* region) noexcept
{
    ModMatrix& mm = *instrument_->modMatrix;
    masterAmplitudeTarget_ = mm.findTarget(ModKey::createNXYZ(ModId::MasterAmplitude, region->getId()));
    amplitudeTarget_ = mm.findTarget(ModKey::createNXYZ(ModId::Amplitude, region->getId()));
    volumeTarget_ = mm.findTarget(ModKey::createNXYZ(ModId::Volume, region->getId()));
    panTarget_ = mm.findTarget(ModKey::createNXYZ(ModId::Pan, region->getId()));
    positionTarget_ = mm.findTarget(ModKey::createNXYZ(ModId::Position, region->getId()));
    widthTarget_ = mm.findTarget(ModKey::createNXYZ(ModId::Width, region->getId()));
    pitchTarget_ = mm.findTarget(ModKey::createNXYZ(ModId::Pitch, region->getId()));
    oscillatorDetuneTarget_ = mm.findTarget(ModKey::createNXYZ(ModId::OscillatorDetune, region->getId()));
    oscillatorModDepthTarget_ = mm.findTarget(ModKey::createNXYZ(ModId::OscillatorModDepth, region->getId()));
}

void Voice::enablePowerFollower() noexcept
{
    Impl& impl = *impl_;
    impl.followPower_ = true;
    impl.powerFollower_.clear();
}

void Voice::disablePowerFollower() noexcept
{
    Impl& impl = *impl_;
    impl.followPower_ = false;
}

float Voice::getSampleRate() const noexcept
{
    Impl& impl = *impl_;
    return impl.sampleRate_;
}

bool Voice::toBeCleanedUp() const
{
    Impl& impl = *impl_;
    return impl.state_ == State::cleanMeUp;
}

void Voice::setStateListener(StateListener *l) noexcept
{
    Impl& impl = *impl_;
    impl.stateListener_ = l;
}

NumericId<Voice> Voice::getId() const noexcept
{
    Impl& impl = *impl_;
    return impl.id_;
}

const TriggerEvent& Voice::getTriggerEvent() const noexcept
{
    Impl& impl = *impl_;
    return impl.triggerEvent_;
}

const Region* Voice::getRegion() const noexcept
{
    Impl& impl = *impl_;
    return impl.region_;
}

Instrument* Voice::getInstrument() const noexcept
{
    Impl& impl = *impl_;
    return impl.instrument_;
}

int Voice::getRemainingDelay() const noexcept
{
    Impl& impl = *impl_;
    return impl.initialDelay_;
}

int Voice::getSourcePosition() const noexcept
{
    Impl& impl = *impl_;
    return impl.sourcePosition_;
}

uint32_t Voice::getLoopRestarts() const noexcept
{
    Impl& impl = *impl_;
    return impl.loop_.restarts;
}

unsigned Voice::getStartTimestampSamples() const noexcept
{
    Impl& impl = *impl_;
    return impl.startTimestamp_;
}

LFO* Voice::getLFO(size_t index)
{
    Impl& impl = *impl_;
    return impl.lfos_[index].get();
}

FlexEnvelope* Voice::getFlexEG(size_t index)
{
    Impl& impl = *impl_;
    return impl.flexEGs_[index].get();
}

int Voice::getAge() const noexcept
{
    Impl& impl = *impl_;
    return impl.age_;
}

LFO* Voice::getAmplitudeLFO()
{
    Impl& impl = *impl_;
    return impl.lfoAmplitude_.get();
}

LFO* Voice::getPitchLFO()
{
    Impl& impl = *impl_;
    return impl.lfoPitch_.get();
}

LFO* Voice::getFilterLFO()
{
    Impl& impl = *impl_;
    return impl.lfoFilter_.get();
}

ADSREnvelope* Voice::getAmplitudeEG()
{
    Impl& impl = *impl_;
    return &impl.egAmplitude_;
}

ADSREnvelope* Voice::getPitchEG()
{
    Impl& impl = *impl_;
    return impl.egPitch_.get();
}

ADSREnvelope* Voice::getFilterEG()
{
    Impl& impl = *impl_;
    return impl.egFilter_.get();
}

const TriggerEvent& Voice::getTriggerEvent()
{
    Impl& impl = *impl_;
    return impl.triggerEvent_;
}

} // namespace sfz
