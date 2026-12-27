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
    float cutoff, float resonance, float gain, const std::array<double, N>& frequencies)
{
    sfz::Filter filter;
    filter.setChannels(1);
    filter.setType(type);
    filter.init(sampleRate);
    filter.prepare(cutoff, resonance, gain);

    constexpr unsigned length = 16384;
    std::vector<float> input(length, 0.0f);
    std::vector<float> output(length);
    input[0] = 1.0f;

    const float* inPtr[1] = { input.data() };
    float* outPtr[1] = { output.data() };
    filter.process(inPtr, outPtr, cutoff, resonance, gain, length);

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

template <size_t N>
std::array<double, N> equalizerGains(sfz::EqType type, double sampleRate,
    float cutoff, float bandwidth, float gain, const std::array<double, N>& frequencies)
{
    sfz::FilterEq filter;
    filter.setChannels(1);
    filter.setType(type);
    filter.init(sampleRate);
    filter.prepare(cutoff, bandwidth, gain);

    constexpr unsigned length = 16384;
    std::vector<float> input(length, 0.0f);
    std::vector<float> output(length);
    input[0] = 1.0f;

    const float* inPtr[1] = { input.data() };
    float* outPtr[1] = { output.data() };
    filter.process(inPtr, outPtr, cutoff, bandwidth, gain, length);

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
        const auto gains = filterGains(m.type, m.sampleRate, m.cutoff, m.resonance, 0.0f, frequencies);
        for (size_t i = 0; i < gains.size(); ++i) {
            // The measurements are not precise this low
            if (m.gains[i] < -120.0)
                continue;

            CAPTURE(m.type, m.sampleRate, m.cutoff, m.resonance, frequencies[i]);
            CHECK(gains[i] == Approx(m.gains[i]).margin(0.1));
        }
    }
}

TEST_CASE("[Filters] Shelf filters match the reference engine")
{
    struct Measurement {
        sfz::FilterType type;
        int sampleRate;
        float cutoff;
        float resonance;
        float gain;
        std::array<double, 6> gains;
    };

    const std::array<double, 6> frequencies48k { 200.0, 1000.0, 2000.0, 3000.0, 5000.0, 10000.0 };
    const std::array<double, 6> cutoffFrequencies48k { 500.0, 2000.0, 5000.0, 10000.0, 15000.0, 20000.0 };
    const std::array<double, 6> frequencies96k { 2000.0, 5000.0, 10000.0, 20000.0, 30000.0, 40000.0 };

    const auto check = [](const std::array<double, 6>& frequencies, const std::vector<Measurement>& measurements) {
        for (const auto& m : measurements) {
            const auto gains = filterGains(m.type, m.sampleRate, m.cutoff, m.resonance, m.gain, frequencies);
            for (size_t i = 0; i < gains.size(); ++i) {
                CAPTURE(m.type, m.sampleRate, m.cutoff, m.resonance, m.gain, frequencies[i]);
                CHECK(gains[i] == Approx(m.gains[i]).margin(0.1));
            }
        }
    };

    check(frequencies48k, {
        { sfz::kFilterLsh, 48000, 2000.0f, 0.0f, 12.0f, { 6.25, 6.01, 6.00, 6.00, 5.98, 5.91 } },
        { sfz::kFilterLsh, 48000, 2000.0f, 0.5f, 12.0f, { 11.84, 9.28, 6.00, 3.93, 1.88, 0.45 } },
        { sfz::kFilterLsh, 48000, 2000.0f, 1.0f, 12.0f, { 12.00, 11.12, 6.00, 2.26, 0.35, 0.01 } },
        { sfz::kFilterLsh, 48000, 2000.0f, 2.0f, 12.0f, { 12.08, 13.37, 6.00, -0.61, -1.05, -0.23 } },
        { sfz::kFilterLsh, 48000, 2000.0f, 4.0f, 12.0f, { 12.12, 15.90, 6.00, -6.99, -2.14, -0.37 } },
        { sfz::kFilterLsh, 48000, 2000.0f, 4.9f, 12.0f, { 12.13, 16.68, 6.00, -13.51, -2.39, -0.39 } },
        { sfz::kFilterHsh, 48000, 2000.0f, 0.0f, 12.0f, { 5.75, 5.99, 6.00, 6.00, 6.02, 6.09 } },
        { sfz::kFilterHsh, 48000, 2000.0f, 0.5f, 12.0f, { 0.16, 2.72, 6.00, 8.07, 10.12, 11.55 } },
        { sfz::kFilterHsh, 48000, 2000.0f, 1.0f, 12.0f, { 0.00, 0.88, 6.00, 9.74, 11.65, 11.99 } },
        { sfz::kFilterHsh, 48000, 2000.0f, 2.0f, 12.0f, { -0.08, -1.37, 6.00, 12.61, 13.05, 12.23 } },
        { sfz::kFilterHsh, 48000, 2000.0f, 4.0f, 12.0f, { -0.12, -3.90, 6.00, 18.99, 14.14, 12.37 } },
        { sfz::kFilterHsh, 48000, 2000.0f, 4.9f, 12.0f, { -0.13, -4.68, 6.00, 25.51, 14.39, 12.39 } },
        { sfz::kFilterLsh, 48000, 2000.0f, 1.0f, -12.0f, { -12.00, -11.12, -6.00, -2.26, -0.35, -0.01 } },
        { sfz::kFilterLsh, 48000, 2000.0f, 1.0f, 6.0f, { 6.00, 5.63, 3.00, 1.01, 0.14, 0.01 } },
        { sfz::kFilterLsh, 48000, 2000.0f, 0.5f, 24.0f, { 23.37, 17.14, 12.00, 8.88, 5.25, 1.65 } },
        { sfz::kFilterHsh, 48000, 2000.0f, 1.0f, -12.0f, { 0.00, -0.88, -6.00, -9.74, -11.65, -11.99 } },
        { sfz::kFilterHsh, 48000, 2000.0f, 1.0f, 24.0f, { 0.01, 2.94, 12.00, 17.99, 22.68, 23.94 } },
    });

    check(cutoffFrequencies48k, {
        { sfz::kFilterLsh, 48000, 500.0f, 1.0f, 12.0f, { 6.00, 0.06, 0.00, 0.00, 0.00, 0.00 } },
        { sfz::kFilterLsh, 48000, 8000.0f, 1.0f, 12.0f, { 12.00, 11.96, 10.44, 3.24, 0.34, 0.01 } },
        { sfz::kFilterLsh, 48000, 16000.0f, 1.0f, 12.0f, { 12.00, 12.00, 11.98, 11.42, 7.49, 0.69 } },
        { sfz::kFilterLsh, 48000, 20000.0f, 1.0f, 12.0f, { 12.00, 12.00, 12.00, 11.91, 10.83, 3.14 } },
        { sfz::kFilterLsh, 48000, 30000.0f, 1.0f, 12.0f, { 12.00, 12.00, 12.00, 11.91, 10.83, 3.14 } },
        { sfz::kFilterHsh, 48000, 500.0f, 1.0f, 12.0f, { 6.00, 11.94, 12.00, 12.00, 12.00, 12.00 } },
        { sfz::kFilterHsh, 48000, 8000.0f, 1.0f, 12.0f, { 0.00, 0.04, 1.56, 8.76, 11.66, 11.99 } },
        { sfz::kFilterHsh, 48000, 16000.0f, 1.0f, 12.0f, { 0.00, 0.00, 0.02, 0.58, 4.51, 11.31 } },
        { sfz::kFilterHsh, 48000, 20000.0f, 1.0f, 12.0f, { 0.00, 0.00, 0.00, 0.09, 1.17, 8.86 } },
        { sfz::kFilterHsh, 48000, 30000.0f, 1.0f, 12.0f, { 0.00, 0.00, 0.00, 0.09, 1.17, 8.86 } },
    });

    check(frequencies96k, {
        { sfz::kFilterLsh, 96000, 8000.0f, 1.0f, 12.0f, { 11.94, 10.18, 3.65, 0.23, 0.02, 0.00 } },
        { sfz::kFilterLsh, 96000, 30000.0f, 1.0f, 12.0f, { 12.00, 12.00, 11.96, 11.02, 6.00, 0.40 } },
        { sfz::kFilterLsh, 96000, 40000.0f, 1.0f, 12.0f, { 12.00, 12.00, 12.00, 11.91, 10.83, 3.14 } },
        { sfz::kFilterHsh, 96000, 8000.0f, 1.0f, 12.0f, { 0.06, 1.82, 8.35, 11.77, 11.98, 12.00 } },
        { sfz::kFilterHsh, 96000, 30000.0f, 1.0f, 12.0f, { 0.00, 0.00, 0.04, 0.98, 6.00, 11.60 } },
        { sfz::kFilterHsh, 96000, 40000.0f, 1.0f, 12.0f, { 0.00, 0.00, 0.00, 0.09, 1.17, 8.86 } },
    });
}

TEST_CASE("[Filters] Shelf filters limit their peak when the slope is too high")
{
    // The reference engine has no valid output there. The highest gain for a
    // slope just under the limit, at 4.9, is 28.4 dB.
    std::array<double, 200> frequencies;
    for (size_t i = 0; i < frequencies.size(); ++i)
        frequencies[i] = 1000.0 + 15.0 * i;

    for (const auto type : { sfz::kFilterLsh, sfz::kFilterHsh }) {
        for (const float resonance : { 5.1f, 6.0f, 40.0f }) {
            const auto gains = filterGains(type, kSampleRate, 2000.0f, resonance, 12.0f, frequencies);
            CAPTURE(type, resonance);
            CHECK(*std::max_element(gains.begin(), gains.end()) < 30.0);
        }
    }
}

TEST_CASE("[Filters] Shelf filters remain finite and bounded")
{
    std::vector<float> input(kNumSamples);
    uint32_t seed = 22222;
    for (unsigned i = 0; i < kNumSamples; ++i) {
        seed = seed * 1664525 + 1013904223;
        input[i] = static_cast<float>((seed >> 16) & 0xFFFF) / 32768.0f - 1.0f;
    }

    const float* inPtr[1] = { input.data() };
    for (const auto type : { sfz::kFilterLsh, sfz::kFilterHsh }) {
        for (const float resonance : { 6.0f, 40.0f }) {
            for (const float gain : { -24.0f, 12.0f, 60.0f }) {
                sfz::Filter filter;
                filter.setChannels(1);
                filter.setType(type);
                filter.init(kSampleRate);
                filter.prepare(2000.0f, resonance, gain);

                std::vector<float> output(kNumSamples);
                float* outPtr[1] = { output.data() };
                filter.process(inPtr, outPtr, 2000.0f, resonance, gain, kNumSamples);
                for (const float sample : output) {
                    CAPTURE(type, resonance, gain);
                    REQUIRE(std::isfinite(sample));
                    REQUIRE(std::abs(sample) < 1e6f);
                }
            }
        }

        std::vector<float> cutoffs(kNumSamples);
        std::vector<float> resonances(kNumSamples);
        std::vector<float> gains(kNumSamples);
        std::vector<float> output(kNumSamples);
        for (unsigned i = 0; i < kNumSamples; ++i) {
            const float phase = static_cast<float>(i) / kNumSamples;
            const float sweep = std::abs(std::sin(phase * 8.0f * M_PI));
            cutoffs[i] = 20.0f + sweep * 95980.0f;
            resonances[i] = 40.0f * std::sin(phase * 4.0f * M_PI);
            gains[i] = 60.0f * std::sin(phase * 6.0f * M_PI);
        }

        sfz::Filter filter;
        filter.setChannels(1);
        filter.setType(type);
        filter.init(kSampleRate);
        float* outPtr[1] = { output.data() };
        filter.processModulated(inPtr, outPtr, cutoffs.data(), resonances.data(), gains.data(), kNumSamples);
        for (const float sample : output) {
            CAPTURE(type);
            REQUIRE(std::isfinite(sample));
            REQUIRE(std::abs(sample) < 1e6f);
        }
    }
}

TEST_CASE("[Filters] Peak filter matches the reference engine")
{
    struct Measurement {
        int sampleRate;
        float cutoff;
        float resonance;
        float gain;
        std::array<double, 6> gains;
    };

    const std::array<double, 6> frequencies48k { 200.0, 1000.0, 2000.0, 3000.0, 5000.0, 10000.0 };
    const std::array<double, 6> cutoffFrequencies48k { 500.0, 2000.0, 5000.0, 10000.0, 15000.0, 20000.0 };
    const std::array<double, 6> frequencies96k { 2000.0, 5000.0, 10000.0, 20000.0, 30000.0, 40000.0 };

    const auto check = [](const std::array<double, 6>& frequencies, const std::vector<Measurement>& measurements) {
        for (const auto& m : measurements) {
            const auto gains = filterGains(sfz::kFilterPeq, m.sampleRate, m.cutoff, m.resonance, m.gain, frequencies);
            for (size_t i = 0; i < gains.size(); ++i) {
                CAPTURE(m.sampleRate, m.cutoff, m.resonance, m.gain, frequencies[i]);
                CHECK(gains[i] == Approx(m.gains[i]).margin(0.1));
            }
        }
    };

    check(frequencies48k, {
        { 48000, 2000.0f, 0.1f, 12.0f, { 0.00, 0.03, 12.00, 0.11, 0.02, 0.00 } },
        { 48000, 2000.0f, 0.5f, 12.0f, { 0.02, 0.79, 12.00, 2.08, 0.40, 0.06 } },
        { 48000, 2000.0f, 1.0f, 12.0f, { 0.08, 2.53, 12.00, 5.12, 1.42, 0.25 } },
        { 48000, 2000.0f, 2.0f, 12.0f, { 0.36, 6.03, 12.00, 8.82, 4.15, 1.02 } },
        { 48000, 2000.0f, 4.0f, 12.0f, { 1.84, 10.06, 12.00, 11.27, 8.71, 4.02 } },
        { 48000, 2000.0f, 6.0f, 12.0f, { 4.92, 11.47, 12.00, 11.82, 10.96, 7.80 } },
        { 48000, 2000.0f, 12.0f, 12.0f, { 11.66, 11.99, 12.00, 12.00, 11.98, 11.89 } },
        { 48000, 2000.0f, 20.0f, 12.0f, { 12.00, 12.00, 12.00, 12.00, 12.00, 12.00 } },
        { 48000, 2000.0f, 1.0f, -12.0f, { -0.08, -2.53, -12.00, -5.12, -1.42, -0.25 } },
        { 48000, 2000.0f, 4.0f, -12.0f, { -1.84, -10.06, -12.00, -11.27, -8.71, -4.02 } },
        { 48000, 2000.0f, 1.0f, 6.0f, { 0.03, 1.14, 6.00, 2.51, 0.61, 0.10 } },
        { 48000, 2000.0f, 2.0f, 24.0f, { 1.36, 12.05, 24.00, 16.34, 9.23, 3.29 } },
    });

    check(cutoffFrequencies48k, {
        { 48000, 500.0f, 1.0f, 12.0f, { 12.00, 0.53, 0.08, 0.01, 0.00, 0.00 } },
        { 48000, 8000.0f, 1.0f, 12.0f, { 0.04, 0.64, 4.70, 8.02, 1.90, 0.29 } },
        { 48000, 16000.0f, 1.0f, 12.0f, { 0.02, 0.32, 1.84, 6.18, 11.62, 6.55 } },
        { 48000, 18000.0f, 1.0f, 12.0f, { 0.02, 0.38, 2.05, 6.05, 10.43, 10.66 } },
        { 48000, 19000.0f, 1.0f, 12.0f, { 0.03, 0.43, 2.26, 6.28, 10.23, 11.56 } },
        { 48000, 20000.0f, 1.0f, 12.0f, { 0.03, 0.43, 2.26, 6.28, 10.23, 11.56 } },
        { 48000, 30000.0f, 1.0f, 12.0f, { 0.03, 0.43, 2.26, 6.28, 10.23, 11.56 } },
    });

    check(frequencies96k, {
        { 96000, 8000.0f, 1.0f, 12.0f, { 0.56, 4.44, 8.20, 1.20, 0.29, 0.05 } },
        { 96000, 30000.0f, 1.0f, 12.0f, { 0.08, 0.49, 1.86, 6.59, 12.00, 4.66 } },
        { 96000, 40000.0f, 1.0f, 12.0f, { 0.11, 0.66, 2.26, 6.28, 10.23, 11.56 } },
    });
}

TEST_CASE("[Filters] Peak filter leaves the sound as it is with a non-positive resonance")
{
    std::vector<float> input(kNumSamples);
    uint32_t seed = 22222;
    for (unsigned i = 0; i < kNumSamples; ++i) {
        seed = seed * 1664525 + 1013904223;
        input[i] = static_cast<float>((seed >> 16) & 0xFFFF) / 32768.0f - 1.0f;
    }

    for (const float resonance : { 0.0f, -1.0f }) {
        sfz::Filter filter;
        filter.setChannels(1);
        filter.setType(sfz::kFilterPeq);
        filter.init(kSampleRate);
        filter.prepare(2000.0f, resonance, 12.0f);

        std::vector<float> output(kNumSamples);
        const float* inPtr[1] = { input.data() };
        float* outPtr[1] = { output.data() };
        filter.process(inPtr, outPtr, 2000.0f, resonance, 12.0f, kNumSamples);
        for (unsigned i = 0; i < kNumSamples; ++i) {
            CAPTURE(resonance, i);
            REQUIRE(output[i] == Approx(input[i]).margin(1e-6));
        }
    }
}

TEST_CASE("[Filters] Peak filter does not click when its resonance reaches zero")
{
    // A sine at the cutoff has a second difference of about 0.0017 at 0 dB, and
    // 0.0068 at 12 dB. A jump in the output is much higher.
    std::vector<float> input(kNumSamples);
    std::vector<float> output(kNumSamples);
    const std::vector<float> cutoffs(kNumSamples, 1000.0f);
    const std::vector<float> gains(kNumSamples, 12.0f);
    std::vector<float> resonances(kNumSamples, 2.0f);
    for (unsigned i = 0; i < kNumSamples; ++i)
        input[i] = 0.1f * static_cast<float>(std::sin(2.0 * M_PI * 1000.0 * i / kSampleRate));

    // Try several phases of the sine
    for (unsigned offset = 0; offset < 48; offset += 6) {
        const unsigned change = kNumSamples / 2 + offset;
        std::fill(resonances.begin(), resonances.begin() + change, 2.0f);
        std::fill(resonances.begin() + change, resonances.end(), 0.0f);

        sfz::Filter filter;
        filter.setChannels(1);
        filter.setType(sfz::kFilterPeq);
        filter.init(kSampleRate);
        filter.prepare(1000.0f, 2.0f, 12.0f);
        const float* inPtr[1] = { input.data() };
        float* outPtr[1] = { output.data() };
        filter.processModulated(inPtr, outPtr, cutoffs.data(), resonances.data(), gains.data(), kNumSamples);

        float highest = 0.0f;
        for (unsigned i = kNumSamples / 4; i < kNumSamples; ++i)
            highest = std::max(highest, std::abs(output[i] - 2.0f * output[i - 1] + output[i - 2]));
        CAPTURE(offset);
        CHECK(highest < 0.01f);
    }
}

TEST_CASE("[Filters] Peak filter remains finite and bounded when modulated")
{
    std::vector<float> input(kNumSamples);
    std::vector<float> output(kNumSamples);
    std::vector<float> cutoffs(kNumSamples);
    std::vector<float> resonances(kNumSamples);
    std::vector<float> gains(kNumSamples);
    uint32_t seed = 22222;
    for (unsigned i = 0; i < kNumSamples; ++i) {
        seed = seed * 1664525 + 1013904223;
        input[i] = static_cast<float>((seed >> 16) & 0xFFFF) / 32768.0f - 1.0f;
        const float phase = static_cast<float>(i) / kNumSamples;
        const float sweep = std::abs(std::sin(phase * 8.0f * M_PI));
        cutoffs[i] = 20.0f + sweep * 95980.0f;
        resonances[i] = 40.0f * std::sin(phase * 4.0f * M_PI);
        gains[i] = 60.0f * std::sin(phase * 6.0f * M_PI);
    }

    sfz::Filter filter;
    filter.setChannels(1);
    filter.setType(sfz::kFilterPeq);
    filter.init(kSampleRate);
    const float* inPtr[1] = { input.data() };
    float* outPtr[1] = { output.data() };
    filter.processModulated(inPtr, outPtr, cutoffs.data(), resonances.data(), gains.data(), kNumSamples);
    for (const float sample : output) {
        REQUIRE(std::isfinite(sample));
        REQUIRE(std::abs(sample) < 1e6f);
    }
}

TEST_CASE("[Filters] Equalizer peak bands match the reference engine")
{
    struct Measurement {
        int sampleRate;
        float frequency;
        float bandwidth;
        float gain;
        std::array<double, 5> gains;
    };

    const std::array<double, 5> frequencies48k { 2000.0, 5000.0, 10000.0, 15000.0, 20000.0 };
    const std::array<double, 5> frequencies96k { 5000.0, 10000.0, 20000.0, 30000.0, 40000.0 };

    const auto check = [](const std::array<double, 5>& frequencies, const std::vector<Measurement>& measurements) {
        for (const auto& m : measurements) {
            const auto gains = equalizerGains(sfz::kEqPeak, m.sampleRate, m.frequency, m.bandwidth, m.gain, frequencies);
            for (size_t i = 0; i < gains.size(); ++i) {
                CAPTURE(m.sampleRate, m.frequency, m.bandwidth, m.gain, frequencies[i]);
                CHECK(gains[i] == Approx(m.gains[i]).margin(0.1));
            }
        }
    };

    check(frequencies48k, {
        { 48000, 16000.0f, 1.0f, 12.0f, { 0.32, 1.84, 6.18, 11.62, 6.55 } },
        { 48000, 18000.0f, 1.0f, 12.0f, { 0.38, 2.05, 6.05, 10.43, 10.66 } },
        { 48000, 18700.0f, 1.0f, 12.0f, { 0.43, 2.25, 6.27, 10.23, 11.54 } },
        { 48000, 19000.0f, 1.0f, 12.0f, { 0.43, 2.26, 6.28, 10.23, 11.56 } },
        { 48000, 20000.0f, 1.0f, 12.0f, { 0.43, 2.26, 6.28, 10.23, 11.56 } },
        { 48000, 21000.0f, 1.0f, 12.0f, { 0.43, 2.26, 6.28, 10.23, 11.56 } },
        { 48000, 22000.0f, 1.0f, 12.0f, { 0.43, 2.26, 6.28, 10.23, 11.56 } },
        { 48000, 30000.0f, 1.0f, 12.0f, { 0.43, 2.26, 6.28, 10.23, 11.56 } },
        { 48000, 20000.0f, 1.0f, -12.0f, { -0.43, -2.26, -6.28, -10.23, -11.56 } },
        { 48000, 20000.0f, 0.1f, 12.0f, { 0.00, 0.02, 0.10, 0.61, 2.32 } },
        { 48000, 20000.0f, 4.0f, 12.0f, { 11.83, 11.98, 12.00, 12.00, 12.00 } },
        { 48000, 22000.0f, 2.0f, -24.0f, { -9.07, -16.28, -21.30, -23.45, -23.88 } },
        { 48000, 10000.0f, 4.0f, 12.0f, { 6.63, 10.87, 12.00, 11.26, 7.61 } },
        { 48000, 10000.0f, 6.0f, 12.0f, { 10.49, 11.81, 12.00, 11.88, 10.91 } },
        { 48000, 10000.0f, 8.0f, 12.0f, { 11.73, 11.97, 12.00, 11.98, 11.81 } },
        { 48000, 18700.0f, 4.0f, 12.0f, { 11.83, 11.97, 12.00, 12.00, 12.00 } },
        { 48000, 18700.0f, 6.0f, 12.0f, { 11.99, 12.00, 12.00, 12.00, 12.00 } },
        { 48000, 18700.0f, 8.0f, 12.0f, { 12.00, 12.00, 12.00, 12.00, 12.00 } },
    });

    check(frequencies96k, {
        { 96000, 36000.0f, 1.0f, 12.0f, { 0.58, 2.05, 6.05, 10.43, 10.66 } },
        { 96000, 37400.0f, 1.0f, 12.0f, { 0.65, 2.25, 6.27, 10.23, 11.54 } },
        { 96000, 38000.0f, 1.0f, 12.0f, { 0.66, 2.26, 6.28, 10.23, 11.56 } },
        { 96000, 40000.0f, 1.0f, 12.0f, { 0.66, 2.26, 6.28, 10.23, 11.56 } },
        { 96000, 48000.0f, 1.0f, 12.0f, { 0.66, 2.26, 6.28, 10.23, 11.56 } },
    });
}

TEST_CASE("[Filters] Equalizers remain finite and bounded when modulated")
{
    std::vector<float> input(kNumSamples);
    std::vector<float> output(kNumSamples);
    std::vector<float> cutoffs(kNumSamples);
    std::vector<float> bandwidths(kNumSamples);
    std::vector<float> gains(kNumSamples);
    uint32_t seed = 22222;
    for (unsigned i = 0; i < kNumSamples; ++i) {
        seed = seed * 1664525 + 1013904223;
        input[i] = static_cast<float>((seed >> 16) & 0xFFFF) / 32768.0f - 1.0f;
        const float phase = static_cast<float>(i) / kNumSamples;
        const float sweep = std::abs(std::sin(phase * 8.0f * M_PI));
        cutoffs[i] = 20.0f + sweep * 95980.0f;
        bandwidths[i] = 24.0f * std::abs(std::sin(phase * 4.0f * M_PI));
        gains[i] = 60.0f * std::sin(phase * 6.0f * M_PI);
    }

    const float* inPtr[1] = { input.data() };
    float* outPtr[1] = { output.data() };
    for (const auto type : { sfz::kEqPeak, sfz::kEqLshelf, sfz::kEqHshelf }) {
        sfz::FilterEq filter;
        filter.setChannels(1);
        filter.setType(type);
        filter.init(kSampleRate);
        filter.processModulated(inPtr, outPtr, cutoffs.data(), bandwidths.data(), gains.data(), kNumSamples);
        for (const float sample : output) {
            CAPTURE(type);
            REQUIRE(std::isfinite(sample));
            REQUIRE(std::abs(sample) < 1e6f);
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
