// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/SfzFilter.h"
#include "Catch.h"
#include <vector>
#include <cmath>

using namespace Catch::literals;

namespace {

constexpr double kSampleRate = 48000.0;
constexpr unsigned kNumSamples = 4096;
constexpr unsigned kSettleSamples = 2048;

// Measure the gain (in dB) of a filter at a given frequency by processing
// a sine wave and comparing the RMS of the steady-state output to the input.
double measureFilterGain(sfz::FilterType type, float cutoff, float resonance,
    float frequency, double sampleRate = kSampleRate)
{
    sfz::Filter filter;
    filter.setChannels(1);
    filter.setType(type);
    filter.init(sampleRate);
    filter.prepare(cutoff, resonance, 0.0f);

    std::vector<float> input(kNumSamples);
    std::vector<float> output(kNumSamples);

    const double phaseIncrement = 2.0 * M_PI * frequency / sampleRate;
    for (unsigned i = 0; i < kNumSamples; ++i)
        input[i] = static_cast<float>(std::sin(phaseIncrement * i));

    const float *inPtr[1] = { input.data() };
    float *outPtr[1] = { output.data() };
    filter.process(inPtr, outPtr, cutoff, resonance, 0.0f, kNumSamples);

    double inputSum = 0.0;
    double outputSum = 0.0;
    for (unsigned i = kSettleSamples; i < kNumSamples; ++i) {
        inputSum += static_cast<double>(input[i]) * input[i];
        outputSum += static_cast<double>(output[i]) * output[i];
    }

    const double inputRms = std::sqrt(inputSum / (kNumSamples - kSettleSamples));
    const double outputRms = std::sqrt(outputSum / (kNumSamples - kSettleSamples));

    if (inputRms <= 0.0 || outputRms <= 0.0)
        return -INFINITY;

    return 20.0 * std::log10(outputRms / inputRms);
}

} // namespace

TEST_CASE("[Filters] lpf_2p gain at high cutoffs matches reference engine")
{
    // Reference measurements from the reference engine at 48 kHz, resonance=0.
    // Each entry is { cutoff, frequency, expected gain in dB }.
    // The gain is the power in a 1 kHz band around each frequency, relative
    // to the same render without a filter.
    struct TestPoint {
        float cutoff;
        float frequency;
        float expectedDb;
    };

    const TestPoint testPoints[] = {
        // cutoff = 4000
        { 4000.0f,  5000.0f,  -2.5f },
        { 4000.0f, 10000.0f, -17.6f },
        { 4000.0f, 15000.0f, -29.7f },
        { 4000.0f, 20000.0f, -45.6f },
        // cutoff = 10000
        {10000.0f,  5000.0f,   0.2f },
        {10000.0f, 10000.0f,  -2.0f },
        {10000.0f, 15000.0f, -11.4f },
        {10000.0f, 20000.0f, -27.3f },
        // cutoff = 16000
        {16000.0f,  5000.0f,  -0.7f },
        {16000.0f, 10000.0f,  -2.8f },
        {16000.0f, 15000.0f,  -6.8f },
        {16000.0f, 20000.0f, -16.3f },
        // cutoff = 20000
        {20000.0f,  5000.0f,  -1.4f },
        {20000.0f, 10000.0f,  -4.6f },
        {20000.0f, 15000.0f,  -9.2f },
        {20000.0f, 20000.0f, -16.9f },
    };

    for (const auto& tp : testPoints) {
        const double gainDb = measureFilterGain(
            sfz::kFilterLpf2p, tp.cutoff, 0.0f, tp.frequency);

        INFO("cutoff=" << tp.cutoff << " freq=" << tp.frequency
             << " expected=" << tp.expectedDb << " measured=" << gainDb);
        REQUIRE(std::abs(gainDb - tp.expectedDb) <= 0.5);
    }
}

TEST_CASE("[Filters] lpf_2p cutoff above 20 kHz has an effect at 96 kHz")
{
    constexpr double sampleRate = 96000.0;

    // At 96 kHz, a cutoff of 30000 Hz must produce a different response
    // than a cutoff of 20000 Hz. Before the fix, both were clamped to
    // 20000 Hz and produced identical output.
    const double gain20k = measureFilterGain(
        sfz::kFilterLpf2p, 20000.0f, 0.0f, 40000.0f, sampleRate);
    const double gain30k = measureFilterGain(
        sfz::kFilterLpf2p, 30000.0f, 0.0f, 40000.0f, sampleRate);

    INFO("gain at cutoff=20000: " << gain20k << " dB");
    INFO("gain at cutoff=30000: " << gain30k << " dB");
    REQUIRE(std::abs(gain20k - gain30k) > 1.0);
}

TEST_CASE("[Filters] lpf_2p stays stable when cutoff moves quickly")
{
    sfz::Filter filter;
    filter.setChannels(1);
    filter.setType(sfz::kFilterLpf2p);
    filter.init(kSampleRate);

    std::vector<float> input(kNumSamples);
    std::vector<float> output(kNumSamples);

    // White-ish noise input
    uint32_t seed = 22222;
    for (unsigned i = 0; i < kNumSamples; ++i) {
        seed = seed * 1664525 + 1013904223;
        input[i] = static_cast<float>((seed >> 16) & 0xFFFF) / 32768.0f - 1.0f;
    }

    // Sweep the cutoff rapidly across its whole range, sample by sample.
    std::vector<float> cutoffs(kNumSamples);
    std::vector<float> resonances(kNumSamples, 0.0f);
    std::vector<float> gains(kNumSamples, 0.0f);
    for (unsigned i = 0; i < kNumSamples; ++i) {
        const float phase = static_cast<float>(i) / kNumSamples;
        // Sweep from 20 Hz to 96000 Hz and back, several times
        const float sweep = std::abs(std::sin(phase * 8.0f * M_PI));
        cutoffs[i] = 20.0f + sweep * 95980.0f;
        // Also modulate resonance
        resonances[i] = 20.0f * std::sin(phase * 4.0f * M_PI);
    }

    const float *inPtr[1] = { input.data() };
    float *outPtr[1] = { output.data() };
    filter.processModulated(inPtr, outPtr, cutoffs.data(), resonances.data(),
        gains.data(), kNumSamples);

    for (unsigned i = 0; i < kNumSamples; ++i) {
        REQUIRE(std::isfinite(output[i]));
        REQUIRE(std::abs(output[i]) < 1000.0f);
    }
}
