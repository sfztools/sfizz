// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// `hint_min_samplerate` opts into oversampling the sample playback, so that the
// frequencies which pitching a sample up pushes past the Nyquist frequency are
// filtered out instead of folding back into the audible range.

#include "ApiHelpers.h"
#include <cmath>
#include <string>
#include <vector>

namespace {

constexpr double sineFrequency = 15000.0;

// A looped sine: 16 frames hold exactly 5 periods
std::vector<float> makeSine()
{
    std::vector<float> frames(4800);
    for (size_t i = 0; i < frames.size(); ++i)
        frames[i] = 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * sineFrequency * i / api::Synth::sampleRate));

    return frames;
}

// Plays the sine at another frequency
std::string regionAt(double frequency)
{
    const double cents = 1200.0 * std::log2(frequency / sineFrequency);
    return "<region> sample=sine.wav key=60 loop_mode=loop_continuous loop_start=0 loop_end=4799"
        " amp_veltrack=0 sample_quality=10 tune=" + std::to_string(cents) + "\n";
}

// Level of the output, once the voice settled
double levelOf(api::Synth& synth)
{
    synth.allSoundOff();
    synth.noteOn(0, 60, 100);
    synth.render();
    const double level = api::rms(synth.render());
    synth.allSoundOff();
    return level;
}

// The smallest factor for which a sine 3 kHz under the oversampled rate folds
// back to 3 kHz: a larger one filters it out
int oversampling(int sampleRate, const std::string& control)
{
    for (int factor = 1; factor <= 16; factor *= 2) {
        api::Synth synth;
        synth.addSample("sine.wav", makeSine());
        // The rate may change after the load
        synth.load(control + regionAt(factor * sampleRate - 3000.0));
        synth.setSampleRate(sampleRate);
        if (levelOf(synth) > 0.03)
            return factor;
    }

    return 0;
}

} // namespace

TEST_CASE("[Min sample rate] No oversampling unless the file asks for it", "[sample][host][oversampling]") // #1368
{
    REQUIRE(oversampling(44100, "") == 1);
}

TEST_CASE("[Min sample rate] The factor is the smallest power of 2 reaching the hint", "[sample][host]") // #1368
{
    const std::string hint = "<control> hint_min_samplerate=96000\n";
    REQUIRE(oversampling(44100, hint) == 4);
    REQUIRE(oversampling(48000, hint) == 2);
    REQUIRE(oversampling(96000, hint) == 1);
    REQUIRE(oversampling(8000, hint) == 8); // capped
}

TEST_CASE("[Min sample rate] Loading a file without the hint stops oversampling", "[sample][host][oversampling]") // #1368
{
    const std::string region = regionAt(api::Synth::sampleRate - 3000.0);
    api::Synth synth;
    synth.addSample("sine.wav", makeSine());
    synth.load("<control> hint_min_samplerate=96000\n" + region);
    REQUIRE(levelOf(synth) < 0.01);
    synth.load(region);
    REQUIRE(levelOf(synth) > 0.03);
}

TEST_CASE("[Min sample rate] The buffers follow a block size change after the load", "[sample][host]") // #1440
{
    api::Synth synth;
    synth.addTestFile("ramp_wave.wav");
    synth.setSamplesPerBlock(256);
    synth.load(R"(
        <control> hint_min_samplerate=96000
        <region> sample=ramp_wave.wav oscillator=off loop_mode=loop_continuous
    )");

    // The voice reads twice the new block size from the buffer pool
    synth.setSamplesPerBlock(2048);
    synth.noteOn(0, 60, 100);
    REQUIRE(api::rms(synth.render()) > 0.0);
}

TEST_CASE("[Min sample rate] Oversampling filters out what pitching up folds back", "[sample][host][pitch][oversampling]") // #1368
{
    const auto level = [](const std::string& control, double frequency) {
        api::Synth synth;
        synth.addSample("sine.wav", makeSine());
        synth.load(control + regionAt(frequency));
        return levelOf(synth);
    };
    const std::string hint = "<control> hint_min_samplerate=96000\n";

    // Without pitching, the 15 kHz sine plays alike
    const double plain = level("", sineFrequency);
    REQUIRE(plain > 0.1);
    REQUIRE(level(hint, sineFrequency) == Approx(plain).epsilon(0.05));

    // An octave up, the sine goes to 30 kHz, which folds back to 18 kHz unless
    // the playback is oversampled
    const double plainUp = level("", 2.0 * sineFrequency);
    REQUIRE(plainUp > 0.1);
    REQUIRE(level(hint, 2.0 * sineFrequency) < 0.01 * plainUp);
}
