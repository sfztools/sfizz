#include "FilterPool.h"
#include "Region.h"
#include "Resources.h"
#include "BufferPool.h"
#include "SIMDHelpers.h"
#include "utility/SwapAndPop.h"
#include <absl/algorithm/container.h>
#include <thread>
#include <chrono>

sfz::FilterHolder::FilterHolder(Resources& resources)
: resources(resources)
{
    filter = absl::make_unique<Filter>();
    filter->init(config::defaultSampleRate);
}

void sfz::FilterHolder::reset()
{
    filter->clear();
    modMatrix = nullptr;
    description = nullptr;
    prepared = false;
}

void sfz::FilterHolder::setup(ModMatrix& modMatrix, const CurveSet& curves, const Region& region, unsigned filterId, int noteNumber, float velocity, int perNoteNumber)
{
    ASSERT(velocity >= 0.0f && velocity <= 1.0f);
    ASSERT(filterId < region.filters.size());

    this->modMatrix = &modMatrix;
    this->description = &region.filters[filterId];
    filter->setType(description->type);
    filter->setChannels(region.isStereo() ? 2 : 1);

    // Setup the base values
    baseCutoff = description->cutoff;
    if (description->random != 0) {
        fast_real_distribution<float> dist { 0.0f, description->random };
        baseCutoff *= centsFactor(dist(Random::randomGenerator));
    }
    const auto keytrack = description->keytrack * float(noteNumber - description->keycenter);
    baseCutoff *= centsFactor(keytrack);

    const VoiceCCs ccs { resources.getMidiState(), perNoteNumber };
    auto veltrack = description->veltrack;
    for (const auto& mod : description->veltrackCC) {
        const auto& curve = curves.getCurve(mod.data.curve);
        const float value = ccs.getCCValue(mod.cc);
        veltrack += curve.evalCC(mod.cc, value) * mod.data.modifier;
    }
    baseCutoff *= centsFactor(veltrack * velocity);
    baseCutoff = Default::filterCutoff.bounds.clamp(baseCutoff);

    baseGain = description->gain;
    baseResonance = description->resonance;

    gainTarget = modMatrix.findTarget(ModKey::createNXYZ(ModId::FilGain, region.id, filterId));
    cutoffTarget = modMatrix.findTarget(ModKey::createNXYZ(ModId::FilCutoff, region.id, filterId));
    resonanceTarget = modMatrix.findTarget(ModKey::createNXYZ(ModId::FilResonance, region.id, filterId));

    // Disable smoothing of the parameters on the first call
    prepared = false;
}

void sfz::FilterHolder::process(const float** inputs, float** outputs, unsigned numFrames)
{
    if (numFrames == 0)
        return;

    if (description == nullptr) {
        for (unsigned channelIdx = 0; channelIdx < filter->channels(); channelIdx++)
            copy<float>({ inputs[channelIdx], numFrames }, { outputs[channelIdx], numFrames });
        return;
    }

    ModMatrix& mm = *modMatrix;

    const Modulation cutoffMod = mm.getModulation(cutoffTarget);
    const Modulation resonanceMod = mm.getModulation(resonanceTarget);
    const Modulation gainMod = mm.getModulation(gainTarget);

    if (cutoffMod.constant && resonanceMod.constant && gainMod.constant) {
        // Configure the filter once for the whole block
        float cutoff = baseCutoff;
        if (cutoffMod)
            cutoff *= centsFactor(cutoffMod[0]);
        cutoff = clamp(cutoff, Default::filterCutoff.bounds.getStart(), Default::filterCutoff.bounds.getEnd());
        const float resonance = resonanceMod ? baseResonance + resonanceMod[0] : baseResonance;
        const float gain = gainMod ? baseGain + gainMod[0] : baseGain;

        if (!prepared) {
            filter->prepare(cutoff, resonance, gain);
            prepared = true;
        }

        filter->process(inputs, outputs, cutoff, resonance, gain, numFrames);
        return;
    }

    BufferPool& bufferPool = resources.getBufferPool();
    auto cutoffSpan = bufferPool.getBuffer(numFrames);
    auto resonanceSpan = bufferPool.getBuffer(numFrames);
    auto gainSpan = bufferPool.getBuffer(numFrames);

    if (!cutoffSpan || !resonanceSpan || !gainSpan)
        return;

    fill<float>(*cutoffSpan, baseCutoff);
    if (cutoffMod) {
        for (size_t i = 0; i < numFrames; ++i)
            (*cutoffSpan)[i] *= centsFactor(cutoffMod[i]);
    }
    sfz::clampAll(*cutoffSpan, Default::filterCutoff.bounds);

    fill<float>(*resonanceSpan, baseResonance);
    if (resonanceMod)
        add<float>(resonanceMod.span(numFrames), *resonanceSpan);

    fill<float>(*gainSpan, baseGain);
    if (gainMod)
        add<float>(gainMod.span(numFrames), *gainSpan);

    if (!prepared) {
        filter->prepare(cutoffSpan->front(), resonanceSpan->front(), gainSpan->front());
        prepared = true;
    }

    filter->processModulated(
        inputs,
        outputs,
        cutoffSpan->data(),
        resonanceSpan->data(),
        gainSpan->data(),
        numFrames
    );
}


void sfz::FilterHolder::setSampleRate(float sampleRate)
{
    filter->init(static_cast<double>(sampleRate));
}
