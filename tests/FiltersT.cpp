// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/SfzFilter.h"
#include "sfizz/Synth.h"
#include "sfizz/AudioBuffer.h"
#include "Catch.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <string>
#include <vector>

using namespace Catch::literals;

namespace {

constexpr double kSampleRate = 48000.0;
constexpr unsigned kNumSamples = 4096;

// The gain (in dB) of a filter at some frequencies, from its impulse response.
template <size_t N>
std::array<double, N> filterGains(sfz::FilterType type, double sampleRate,
    float cutoff, float resonance, const std::array<double, N>& frequencies)
{
    sfz::Filter filter;
    filter.setChannels(1);
    filter.setType(type);
    filter.init(sampleRate);
    filter.prepare(cutoff, resonance, 0.0f);

    constexpr unsigned length = 16384;
    std::vector<float> input(length, 0.0f);
    std::vector<float> output(length);
    input[0] = 1.0f;

    const float* inPtr[1] = { input.data() };
    float* outPtr[1] = { output.data() };
    filter.process(inPtr, outPtr, cutoff, resonance, 0.0f, length);

    std::array<double, N> gains;
    for (size_t n = 0; n < N; ++n) {
        const std::complex<double> step = std::polar(1.0, -2.0 * M_PI * frequencies[n] / sampleRate);
        std::complex<double> sum { 0.0 };
        std::complex<double> phasor { 1.0 };
        for (const float sample : output) {
            sum += phasor * static_cast<double>(sample);
            phasor *= step;
        }
        gains[n] = 20.0 * std::log10(std::abs(sum));
    }

    return gains;
}

} // namespace

TEST_CASE("[Filters] 2-pole filters and their cascades match the reference engine")
{
    // Gains in dB of the reference engine, measured with white noise against
    // the same render without a filter.
    struct Measurement {
        sfz::FilterType type;
        int sampleRate;
        float cutoff;
        float resonance;
        std::array<double, 5> gains;
    };

    const std::array<double, 5> frequencies48k { 2500.0, 5000.0, 10000.0, 15000.0, 20000.0 };
    const std::array<double, 5> frequencies96k { 5000.0, 10000.0, 20000.0, 30000.0, 40000.0 };

    const Measurement measurements[] = {
        { sfz::kFilterLpf2p, 48000, 4000.0f, 0.0f, { 1.13, -3.00, -17.79, -29.75, -45.73 } },
        { sfz::kFilterLpf2p, 48000, 10000.0f, 0.0f, { 0.03, 0.01, -2.53, -11.67, -27.45 } },
        { sfz::kFilterLpf2p, 48000, 16000.0f, 0.0f, { -0.21, -0.84, -3.25, -7.52, -16.81 } },
        { sfz::kFilterLpf2p, 48000, 18500.0f, 0.0f, { -0.42, -1.54, -5.02, -9.71, -17.49 } },
        { sfz::kFilterLpf2p, 48000, 20000.0f, 0.0f, { -0.45, -1.66, -5.29, -10.05, -17.81 } },
        { sfz::kFilterLpf2p, 48000, 4000.0f, 3.0f, { 2.26, -0.97, -17.51, -29.68, -45.72 } },
        { sfz::kFilterLpf2p, 48000, 16000.0f, 3.0f, { -0.06, -0.26, -1.28, -4.33, -14.73 } },
        { sfz::kFilterLpf2p, 48000, 10000.0f, 6.0f, { 0.31, 1.33, 3.37, -9.83, -27.20 } },
        { sfz::kFilterLpf2p, 48000, 20000.0f, 6.0f, { -0.04, -0.18, -0.85, -2.76, -9.66 } },
        { sfz::kFilterLpf2p, 48000, 8000.0f, 12.0f, { 0.70, 3.38, 1.28, -15.23, -32.22 } },
        { sfz::kFilterLpf2p, 48000, 16000.0f, 12.0f, { 0.06, 0.27, 1.44, 4.72, -11.75 } },
        { sfz::kFilterLpf2p, 48000, 20000.0f, 12.0f, { 0.02, 0.07, 0.33, 1.06, -3.79 } },
        { sfz::kFilterLpf2p, 48000, 4000.0f, 20.0f, { 4.10, 4.17, -17.16, -29.60, -45.71 } },
        { sfz::kFilterLpf2p, 48000, 20000.0f, 20.0f, { 0.03, 0.12, 0.63, 2.63, 0.42 } },
        { sfz::kFilterLpf2p, 48000, 16000.0f, 30.0f, { 0.08, 0.34, 1.89, 11.65, -11.24 } },
        { sfz::kFilterHpf2p, 48000, 8000.0f, 0.0f, { -21.56, -8.81, 0.11, 0.31, 0.06 } },
        { sfz::kFilterHpf2p, 48000, 20000.0f, 0.0f, { -49.49, -38.17, -27.64, -20.79, -12.68 } },
        { sfz::kFilterHpf2p, 48000, 16000.0f, 6.0f, { -40.82, -28.25, -13.95, -3.50, 0.19 } },
        { sfz::kFilterBpf2p, 48000, 8000.0f, 0.0f, { -9.26, -2.77, -0.93, -6.54, -14.72 } },
        { sfz::kFilterBpf2p, 48000, 20000.0f, 0.0f, { -9.77, -4.71, -1.26, -0.22, -0.05 } },
        { sfz::kFilterBpf2p, 48000, 16000.0f, 6.0f, { -18.40, -12.09, -4.88, -0.23, -4.47 } },
        { sfz::kFilterBrf2p, 48000, 8000.0f, 0.0f, { -0.55, -3.27, -7.14, -1.09, -0.15 } },
        { sfz::kFilterBrf2p, 48000, 20000.0f, 0.0f, { -0.48, -1.79, -5.98, -13.03, -19.69 } },
        { sfz::kFilterBrf2p, 48000, 16000.0f, 6.0f, { -0.06, -0.28, -1.71, -12.89, -1.92 } },
        { sfz::kFilterLpf4p, 48000, 8000.0f, 0.0f, { 0.38, 0.84, -9.66, -32.48, -64.72 } },
        { sfz::kFilterLpf4p, 48000, 20000.0f, 0.0f, { -0.91, -3.32, -10.58, -20.10, -35.63 } },
        { sfz::kFilterLpf4p, 48000, 16000.0f, 6.0f, { 0.03, 0.13, 0.38, -1.93, -26.29 } },
        { sfz::kFilterHpf4p, 48000, 8000.0f, 0.0f, { -43.12, -17.61, 0.22, 0.62, 0.12 } },
        { sfz::kFilterHpf4p, 48000, 20000.0f, 0.0f, { -98.99, -76.35, -55.28, -41.59, -25.37 } },
        { sfz::kFilterHpf4p, 48000, 16000.0f, 6.0f, { -81.64, -56.49, -27.91, -7.00, 0.38 } },
        { sfz::kFilterLpf6p, 48000, 8000.0f, 0.0f, { 0.58, 1.26, -14.49, -48.71, -97.08 } },
        { sfz::kFilterLpf6p, 48000, 20000.0f, 0.0f, { -1.36, -4.98, -15.87, -30.16, -53.44 } },
        { sfz::kFilterLpf6p, 48000, 16000.0f, 6.0f, { 0.05, 0.19, 0.57, -2.89, -39.44 } },
        { sfz::kFilterHpf6p, 48000, 8000.0f, 0.0f, { -64.67, -26.42, 0.34, 0.93, 0.18 } },
        { sfz::kFilterHpf6p, 48000, 20000.0f, 0.0f, { -148.23, -114.52, -82.91, -62.38, -38.05 } },
        { sfz::kFilterHpf6p, 48000, 16000.0f, 6.0f, { -122.51, -84.74, -41.86, -10.51, 0.57 } },
        { sfz::kFilterLpf2p, 96000, 8000.0f, 0.0f, { 1.13, -3.00, -17.79, -29.75, -45.73 } },
        { sfz::kFilterLpf2p, 96000, 30000.0f, 0.0f, { -0.17, -0.69, -2.86, -7.23, -17.79 } },
        { sfz::kFilterLpf2p, 96000, 45000.0f, 0.0f, { -0.45, -1.66, -5.29, -10.05, -17.81 } },
        { sfz::kFilterLpf2p, 48000, 10000.0f, -6.0f, { 0.03, 0.01, -2.53, -11.67, -27.45 } },
    };

    for (const auto& m : measurements) {
        const auto& frequencies = m.sampleRate == 96000 ? frequencies96k : frequencies48k;
        const auto gains = filterGains(m.type, m.sampleRate, m.cutoff, m.resonance, frequencies);
        for (size_t i = 0; i < gains.size(); ++i) {
            // The measurements are not precise this low
            if (m.gains[i] < -120.0)
                continue;

            CAPTURE(m.type, m.sampleRate, m.cutoff, m.resonance, frequencies[i]);
            CHECK(gains[i] == Approx(m.gains[i]).margin(0.1));
        }
    }
}

TEST_CASE("[Filters] A cutoff opcode over 20 kHz has an effect at 96 kHz")
{
    const auto render = [](const std::string& cutoff) {
        sfz::Synth synth;
        synth.setSampleRate(96000.0f);
        synth.setSamplesPerBlock(1024);
        synth.loadSfzString("/filters.sfz",
            "<region> sample=*saw key=60 fil_type=lpf_2p cutoff=" + cutoff);
        sfz::AudioBuffer<float> buffer { 2, 1024 };
        synth.noteOn(0, 60, 127);
        synth.renderBlock(buffer);
        const auto left = buffer.getConstSpan(0);
        return std::vector<float>(left.begin(), left.end());
    };

    const auto at20k = render("20000");
    REQUIRE(std::any_of(at20k.begin(), at20k.end(), [](float x) { return x != 0.0f; }));
    REQUIRE(at20k != render("30000"));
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
