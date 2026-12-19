// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/Synth.h"
#include "TestHelpers.h"
#include "Catch.h"
#include <vector>
#include <cmath>

using namespace Catch::literals;
using namespace sfz::literals;

namespace {

std::vector<float> renderChannel(sfz::Synth& synth, int channel, int numBlocks = 1)
{
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    std::vector<float> output;
    for (int block = 0; block < numBlocks; ++block) {
        synth.renderBlock(buffer);
        const auto span = buffer.getConstSpan(channel);
        output.insert(output.end(), span.begin(), span.end());
    }
    return output;
}

bool allFinite(const std::vector<float>& data)
{
    for (float v : data) {
        if (!std::isfinite(v))
            return false;
    }
    return true;
}

double rmsEnergy(const std::vector<float>& data)
{
    double sum = 0.0;
    for (float v : data)
        sum += static_cast<double>(v) * v;
    return std::sqrt(sum / data.size());
}

double peakAmplitude(const std::vector<float>& data)
{
    double peak = 0.0;
    for (float v : data)
        peak = std::max(peak, static_cast<double>(std::abs(v)));
    return peak;
}

} // namespace

TEST_CASE("[VoiceGainStage] Filter + amplitude envelope produces finite output")
{
    // Exercises the new order: filter first, then gain stage.
    // A resonant filter with a fast amplitude envelope.
    sfz::Synth synth;
    synth.loadSfzString(testFile("voice_gain_filter_env.sfz"), R"(
        <region> sample=*saw key=60
        fil_type=lpf_2p cutoff=2000 resonance=10
        ampeg_attack=0.001 ampeg_decay=0.1 ampeg_sustain=50 ampeg_release=0.01
    )");
    synth.noteOn(0, 60, 100);
    const std::vector<float> out = renderChannel(synth, 0, 8);
    REQUIRE(allFinite(out));
    REQUIRE(rmsEnergy(out) > 0.0);
}

TEST_CASE("[VoiceGainStage] Filter + pan produces correct stereo output for mono source")
{
    // Mono source: filter first, then gain+pan in one pass.
    sfz::Synth synthLeft;
    synthLeft.loadSfzString(testFile("voice_gain_pan_left.sfz"), R"(
        <region> sample=*saw key=60
        fil_type=lpf_2p cutoff=2000 resonance=5
        pan=-100
    )");
    synthLeft.noteOn(0, 60, 100);
    const std::vector<float> leftL = renderChannel(synthLeft, 0, 4);
    const std::vector<float> leftR = renderChannel(synthLeft, 1, 4);

    REQUIRE(allFinite(leftL));
    REQUIRE(allFinite(leftR));
    REQUIRE(rmsEnergy(leftL) > 0.0);

    // Hard left: left channel should have significantly more energy
    REQUIRE(rmsEnergy(leftL) > rmsEnergy(leftR) * 2.0);
}

TEST_CASE("[VoiceGainStage] Filter + pan produces correct stereo output for stereo source")
{
    // Stereo source: filter first (stereo), then gain+pan in one pass.
    sfz::Synth synth;
    synth.loadSfzString(testFile("voice_gain_stereo.sfz"), R"(
        <region> sample=stereo_sample.wav key=60
        fil_type=lpf_2p cutoff=2000 resonance=5
        pan=0
    )");
    synth.noteOn(0, 60, 100);
    const std::vector<float> left = renderChannel(synth, 0, 4);
    const std::vector<float> right = renderChannel(synth, 1, 4);

    REQUIRE(allFinite(left));
    REQUIRE(allFinite(right));
    REQUIRE(rmsEnergy(left) > 0.0);
    REQUIRE(rmsEnergy(right) > 0.0);
}

TEST_CASE("[VoiceGainStage] Fast attack with resonant filter does not produce excessive ringing")
{
    // The key behavioral change: applying gain AFTER the filter means a fast
    // attack produces a clean step, not filter ringing.
    // Verify the peak amplitude is bounded (no excessive resonance buildup).
    sfz::Synth synth;
    synth.loadSfzString(testFile("voice_gain_fast_attack.sfz"), R"(
        <region> sample=*saw key=60
        fil_type=lpf_2p cutoff=500 resonance=20
        ampeg_attack=0.0001 ampeg_decay=0.01 ampeg_sustain=100 ampeg_release=0.001
    )");
    synth.noteOn(0, 60, 127);
    const std::vector<float> out = renderChannel(synth, 0, 4);

    REQUIRE(allFinite(out));
    REQUIRE(rmsEnergy(out) > 0.0);

    // The peak should be bounded — a clean step, not unbounded ringing
    const double peak = peakAmplitude(out);
    REQUIRE(peak < 10.0); // Reasonable bound for a filtered saw wave
}

TEST_CASE("[VoiceGainStage] EQ + amplitude envelope produces finite output")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("voice_gain_eq_env.sfz"), R"(
        <region> sample=*saw key=60
        eq1_type=peak eq1_frequency=2000 eq1_bandwidth=1 eq1_gain=12
        ampeg_attack=0.001 ampeg_decay=0.1 ampeg_sustain=50 ampeg_release=0.01
    )");
    synth.noteOn(0, 60, 100);
    const std::vector<float> out = renderChannel(synth, 0, 8);
    REQUIRE(allFinite(out));
    REQUIRE(rmsEnergy(out) > 0.0);
}

TEST_CASE("[VoiceGainStage] Filter and EQ combined with pan produces finite stereo output")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("voice_gain_filter_eq_pan.sfz"), R"(
        <region> sample=*saw key=60
        fil_type=lpf_2p cutoff=3000 resonance=5
        eq1_type=peak eq1_frequency=1000 eq1_bandwidth=2 eq1_gain=6
        pan=30
        ampeg_attack=0.001 ampeg_sustain=100 ampeg_release=0.01
    )");
    synth.noteOn(0, 60, 100);
    const std::vector<float> left = renderChannel(synth, 0, 8);
    const std::vector<float> right = renderChannel(synth, 1, 8);

    REQUIRE(allFinite(left));
    REQUIRE(allFinite(right));
    REQUIRE(rmsEnergy(left) > 0.0);
    REQUIRE(rmsEnergy(right) > 0.0);
}

TEST_CASE("[VoiceGainStage] Crossfade with filter produces finite output")
{
    // Crossfades are applied in the gain stage after filters.
    sfz::Synth synth;
    synth.loadSfzString(testFile("voice_gain_crossfade.sfz"), R"(
        <region> sample=*saw key=60
        fil_type=lpf_2p cutoff=2000 resonance=5
        xfin_lokey=60 xfin_hikey=60 xfout_lokey=60 xfout_hikey=60
        ampeg_attack=0.001 ampeg_sustain=100 ampeg_release=0.01
    )");
    synth.noteOn(0, 60, 100);
    const std::vector<float> out = renderChannel(synth, 0, 8);
    REQUIRE(allFinite(out));
    REQUIRE(rmsEnergy(out) > 0.0);
}

TEST_CASE("[VoiceGainStage] No filter: gain stage still produces correct output")
{
    // Without filters, the gain stage should work as before.
    sfz::Synth synth;
    synth.loadSfzString(testFile("voice_gain_no_filter.sfz"), R"(
        <region> sample=*saw key=60
        amplitude=75 pan=-30
        ampeg_attack=0.001 ampeg_sustain=100 ampeg_release=0.01
    )");
    synth.noteOn(0, 60, 100);
    const std::vector<float> left = renderChannel(synth, 0, 4);
    const std::vector<float> right = renderChannel(synth, 1, 4);

    REQUIRE(allFinite(left));
    REQUIRE(allFinite(right));
    REQUIRE(rmsEnergy(left) > 0.0);
    REQUIRE(rmsEnergy(right) > 0.0);

    // Pan -30 should favor the left channel
    REQUIRE(rmsEnergy(left) > rmsEnergy(right));
}

TEST_CASE("[VoiceGainStage] Velocity crossfade gain ramps in at note-on")
{
    sfz::Synth synth;
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(256);
    synth.loadSfzString(testFile("voice_gain_vel_xfade_ramp.sfz"), R"(
        <region> sample=*sine key=60
        xfin_lovel=63 xfin_hivel=127
        ampeg_attack=0.001 ampeg_sustain=100 ampeg_release=0.01
    )");
    synth.noteOn(0, 60, 96);
    const std::vector<float> out = renderChannel(synth, 0, 8);

    const auto blockRms = [&out](int block) {
        const size_t bs = 256;
        return rmsEnergy(std::vector<float>(out.begin() + block * bs, out.begin() + (block + 1) * bs));
    };

    const double steady = blockRms(6);
    REQUIRE(steady > 0.0);
    REQUIRE(blockRms(0) < 0.5 * steady);
    REQUIRE(blockRms(1) < 0.8 * steady);
    REQUIRE(blockRms(7) == Approx(steady).margin(0.1 * steady));
}

TEST_CASE("[VoiceGainStage] Key crossfade gain ramps in at note-on")
{
    sfz::Synth synth;
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(256);
    synth.loadSfzString(testFile("voice_gain_key_xfade_ramp.sfz"), R"(
        <region> sample=*sine key=60
        xfin_lokey=58 xfin_hikey=62
        ampeg_attack=0.001 ampeg_sustain=100 ampeg_release=0.01
    )");
    synth.noteOn(0, 60, 100);
    const std::vector<float> out = renderChannel(synth, 0, 8);

    const auto blockRms = [&out](int block) {
        const size_t bs = 256;
        return rmsEnergy(std::vector<float>(out.begin() + block * bs, out.begin() + (block + 1) * bs));
    };

    const double steady = blockRms(6);
    REQUIRE(steady > 0.0);
    REQUIRE(blockRms(0) < 0.5 * steady);
    REQUIRE(blockRms(7) == Approx(steady).margin(0.1 * steady));
}

TEST_CASE("[VoiceGainStage] No crossfade opcodes means no note-on gain ramp")
{
    sfz::Synth synth;
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(256);
    synth.loadSfzString(testFile("voice_gain_no_xfade_ramp.sfz"), R"(
        <region> sample=*sine key=60
        ampeg_attack=0.001 ampeg_sustain=100 ampeg_release=0.01
    )");
    synth.noteOn(0, 60, 96);
    const std::vector<float> out = renderChannel(synth, 0, 8);

    const auto blockRms = [&out](int block) {
        const size_t bs = 256;
        return rmsEnergy(std::vector<float>(out.begin() + block * bs, out.begin() + (block + 1) * bs));
    };

    const double steady = blockRms(6);
    REQUIRE(steady > 0.0);
    REQUIRE(blockRms(0) > 0.7 * steady);
}
