#include "EQPool.h"
#include "Region.h"
#include "Resources.h"
#include "BufferPool.h"
#include "ModulationSet.h"
#include "SIMDHelpers.h"
#include "utility/SwapAndPop.h"
#include <absl/algorithm/container.h>
#include <thread>

sfz::EQHolder::EQHolder(Resources& resources)
: resources(resources)
{
    eq = absl::make_unique<FilterEq>();
    eq->init(config::defaultSampleRate);
}

void sfz::EQHolder::reset()
{
    eq->clear();
    modulations = nullptr;
    description = nullptr;
    prepared = false;
}

void sfz::EQHolder::setup(ModulationSet& modulations, const Region& region, unsigned eqId, int noteNumber, float velocity)
{
    ASSERT(velocity >= 0.0f && velocity <= 1.0f);
    ASSERT(eqId < region.equalizers.size());

    this->modulations = &modulations;
    this->description = &region.equalizers[eqId];
    eq->setType(description->type);
    eq->setChannels(region.isStereo() ? 2 : 1);

    // Setup the base values
    baseFrequency = description->frequency + velocity * description->vel2frequency;
    const auto keytrack = description->keytrack * float(noteNumber - description->keycenter);
    baseFrequency *= centsFactor(keytrack);
    baseBandwidth = description->bandwidth;
    baseGain = description->gain + velocity * description->vel2gain;

    gainTarget = modulations.findTarget(ModKey::createNXYZ(ModId::EqGain, region.id, eqId));
    bandwidthTarget = modulations.findTarget(ModKey::createNXYZ(ModId::EqBandwidth, region.id, eqId));
    frequencyTarget = modulations.findTarget(ModKey::createNXYZ(ModId::EqFrequency, region.id, eqId));

    // Disables smoothing of the parameters on the first call
    prepared = false;
}

void sfz::EQHolder::process(const float** inputs, float** outputs, unsigned numFrames)
{
    if (description == nullptr) {
        for (unsigned channelIdx = 0; channelIdx < eq->channels(); channelIdx++)
            copy<float>({ inputs[channelIdx], numFrames }, { outputs[channelIdx], numFrames });
        return;
    }

    ModulationSet& mods = *modulations;

    const Modulation frequencyMod = mods.getModulation(frequencyTarget);
    const Modulation bandwidthMod = mods.getModulation(bandwidthTarget);
    const Modulation gainMod = mods.getModulation(gainTarget);

    if (frequencyMod.constant && bandwidthMod.constant && gainMod.constant) {
        // Configure the equalizer once for the whole block
        const float frequency = frequencyMod ? baseFrequency + frequencyMod[0] : baseFrequency;
        const float bandwidth = bandwidthMod ? baseBandwidth + bandwidthMod[0] : baseBandwidth;
        const float gain = gainMod ? baseGain + gainMod[0] : baseGain;

        if (!prepared) {
            eq->prepare(frequency, bandwidth, gain);
            prepared = true;
        }

        eq->process(inputs, outputs, frequency, bandwidth, gain, numFrames);
        return;
    }

    BufferPool& bufferPool = resources.getBufferPool();
    auto frequencySpan = bufferPool.getBuffer(numFrames);
    auto bandwidthSpan = bufferPool.getBuffer(numFrames);
    auto gainSpan = bufferPool.getBuffer(numFrames);

    if (!frequencySpan || !bandwidthSpan || !gainSpan)
        return;

    fill<float>(*frequencySpan, baseFrequency);
    if (frequencyMod)
        add<float>(frequencyMod.span(numFrames), *frequencySpan);

    fill<float>(*bandwidthSpan, baseBandwidth);
    if (bandwidthMod)
        add<float>(bandwidthMod.span(numFrames), *bandwidthSpan);

    fill<float>(*gainSpan, baseGain);
    if (gainMod)
        add<float>(gainMod.span(numFrames), *gainSpan);

    if (!prepared) {
        eq->prepare(frequencySpan->front(), bandwidthSpan->front(), gainSpan->front());
        prepared = true;
    }

    eq->processModulated(
        inputs,
        outputs,
        frequencySpan->data(),
        bandwidthSpan->data(),
        gainSpan->data(),
        numFrames
    );
}

void sfz::EQHolder::setSampleRate(float sampleRate)
{
    eq->init(static_cast<double>(sampleRate));
}
