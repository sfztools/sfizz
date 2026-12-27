// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/SfzFilter.h"
#include "Catch.h"
#include <array>
#include <cmath>
#include <vector>

extern "C" {
#include "kiss_fft.h"
}

namespace {

constexpr int sampleRate = 48000;
constexpr int fftSize = 65536;
constexpr std::array<double, 5> bandCenters { 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 };

struct GainExpectation {
    float cutoff;
    std::array<double, bandCenters.size()> gains;
};

std::array<double, bandCenters.size()> measureBandGains(sfz::FilterType type, float cutoff)
{
    sfz::Filter filter;
    filter.setType(type);
    filter.init(sampleRate);
    filter.prepare(cutoff, 0.0f, 0.0f);

    std::vector<float> impulse(fftSize, 0.0f);
    impulse[0] = 1.0f;
    std::vector<float> response(fftSize, 0.0f);
    const float* input = impulse.data();
    float* output = response.data();
    filter.process(&input, &output, cutoff, 0.0f, 0.0f, fftSize);

    std::vector<kiss_fft_cpx> timeData(fftSize);
    for (int i = 0; i < fftSize; ++i) {
        timeData[i].r = response[i];
        timeData[i].i = 0.0f;
    }
    kiss_fft_cfg config = kiss_fft_alloc(fftSize, 0, nullptr, nullptr);
    REQUIRE(config != nullptr);
    std::vector<kiss_fft_cpx> spectrum(fftSize);
    kiss_fft(config, timeData.data(), spectrum.data());
    kiss_fft_free(config);

    std::array<double, bandCenters.size()> gains;
    for (size_t band = 0; band < bandCenters.size(); ++band) {
        const double lowFrequency = bandCenters[band] - 500.0;
        const double highFrequency = bandCenters[band] + 500.0;
        double power = 0.0;
        int binCount = 0;
        for (int bin = 1; bin < fftSize / 2; ++bin) {
            const double frequency = static_cast<double>(bin) * sampleRate / fftSize;
            if (frequency < lowFrequency || frequency > highFrequency)
                continue;

            const double real = spectrum[bin].r;
            const double imaginary = spectrum[bin].i;
            power += real * real + imaginary * imaginary;
            ++binCount;
        }
        REQUIRE(binCount > 0);
        gains[band] = 10.0 * std::log10(power / binCount);
    }
    return gains;
}

void checkBandGains(sfz::FilterType type, const std::array<GainExpectation, 3>& expectations)
{
    for (const auto& expectation : expectations) {
        const auto actual = measureBandGains(type, expectation.cutoff);
        for (size_t band = 0; band < bandCenters.size(); ++band) {
            CAPTURE(expectation.cutoff, bandCenters[band], actual[band]);
            CHECK(actual[band] == Approx(expectation.gains[band]).margin(0.3));
        }
    }
}

} // namespace

TEST_CASE("[Filters] One-pole low-pass gains match the reference engine", "[Filters]")
{
    const std::array<GainExpectation, 3> expectations { {
        { 1000.0f, { -4.9, -9.9, -17.6, -23.1, -27.1 } },
        { 4000.0f, { -0.6, -1.8, -6.1, -10.8, -14.6 } },
        { 8000.0f, { -0.1, -0.4, -2.0, -5.0, -8.0 } },
    } };
    checkBandGains(sfz::kFilterLpf1p, expectations);
}

TEST_CASE("[Filters] One-pole high-pass gains match the reference engine", "[Filters]")
{
    const std::array<GainExpectation, 3> expectations { {
        { 1000.0f, { -2.1, -0.8, -0.4, -0.4, -0.4 } },
        { 4000.0f, { -10.8, -6.3, -2.8, -2.0, -1.7 } },
        { 8000.0f, { -19.3, -14.0, -7.8, -5.2, -4.3 } },
    } };
    checkBandGains(sfz::kFilterHpf1p, expectations);
}

TEST_CASE("[Filters] One-pole filters limit the cutoff like the reference engine", "[Filters]")
{
    // The limit is 0.39 times the sample rate, or 18720 Hz here
    const std::array<double, 5> expected { -43.18, -37.48, -29.80, -24.49, -20.94 };
    const auto actual = measureBandGains(sfz::kFilterHpf1p, 20000.0f);
    for (size_t band = 0; band < bandCenters.size(); ++band) {
        CAPTURE(bandCenters[band], actual[band]);
        CHECK(actual[band] == Approx(expected[band]).margin(0.05));
    }
}
