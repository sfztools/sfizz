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

} // namespace

TEST_CASE("[SegmentWalker] Normal playback produces finite non-zero output")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("segwalker_normal.sfz"), R"(
        <region> sample=ramp_wave.wav key=60 oscillator=off sample_quality=0
        pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
    )");
    synth.noteOn(0, 60, 127);
    const std::vector<float> out = renderChannel(synth, 0, 4);
    REQUIRE(allFinite(out));
    REQUIRE(rmsEnergy(out) > 0.0);
}

TEST_CASE("[SegmentWalker] Loop continuous produces finite non-zero output")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("segwalker_loop.sfz"), R"(
        <region> sample=looped_flute.wav key=60
        loop_mode=loop_continuous loop_start=100 loop_end=200
        ampeg_attack=0 ampeg_sustain=100 ampeg_release=0.01
    )");
    synth.noteOn(0, 60, 100);
    const std::vector<float> out = renderChannel(synth, 0, 16);
    REQUIRE(allFinite(out));
    REQUIRE(rmsEnergy(out) > 0.0);

    // Voice should still be active after many blocks (looping)
    REQUIRE(synth.getNumActiveVoices() > 0);
}

TEST_CASE("[SegmentWalker] One-shot playback stops at sample end")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("segwalker_oneshot.sfz"), R"(
        <region> sample=kick.wav key=60 loop_mode=one_shot
        ampeg_attack=0 ampeg_sustain=100 ampeg_release=0.001
    )");
    synth.noteOn(0, 60, 100);

    // Render many blocks — the one-shot should finish
    for (int i = 0; i < 300; ++i) {
        sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
        synth.renderBlock(buffer);
    }

    // After enough blocks, the one-shot voice should be done
    REQUIRE(synth.getNumActiveVoices() == 0);
}

TEST_CASE("[SegmentWalker] Transposed playback produces finite output")
{
    // Play at 2x rate (transpose=12) — exercises segment walker at different rates
    sfz::Synth synth;
    synth.loadSfzString(testFile("segwalker_transpose.sfz"), R"(
        <region> sample=ramp_wave.wav key=60 transpose=12 oscillator=off sample_quality=0
        pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
    )");
    synth.noteOn(0, 60, 127);
    const std::vector<float> out = renderChannel(synth, 0, 4);
    REQUIRE(allFinite(out));
    REQUIRE(rmsEnergy(out) > 0.0);
}

TEST_CASE("[SegmentWalker] Loop with crossfade produces finite output")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("segwalker_loop_xf.sfz"), R"(
        <region> sample=looped_flute.wav key=60
        loop_mode=loop_continuous loop_start=100 loop_end=200
        loop_crossfade=0.01
        ampeg_attack=0 ampeg_sustain=100 ampeg_release=0.01
    )");
    synth.noteOn(0, 60, 100);
    const std::vector<float> out = renderChannel(synth, 0, 16);
    REQUIRE(allFinite(out));
    REQUIRE(rmsEnergy(out) > 0.0);
}

TEST_CASE("[SegmentWalker] Downsampled playback (transpose=-12) produces finite output")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("segwalker_downsample.sfz"), R"(
        <region> sample=ramp_wave.wav key=60 transpose=-12 oscillator=off sample_quality=0
        pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
    )");
    synth.noteOn(0, 60, 127);
    const std::vector<float> out = renderChannel(synth, 0, 4);
    REQUIRE(allFinite(out));
    REQUIRE(rmsEnergy(out) > 0.0);
}

TEST_CASE("[SegmentWalker] Stereo sample playback produces finite stereo output")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("segwalker_stereo.sfz"), R"(
        <region> sample=stereo_sample.wav key=60
        ampeg_attack=0 ampeg_sustain=100 ampeg_release=0.01
    )");
    synth.noteOn(0, 60, 100);
    const std::vector<float> left = renderChannel(synth, 0, 4);
    const std::vector<float> right = renderChannel(synth, 1, 4);
    REQUIRE(allFinite(left));
    REQUIRE(allFinite(right));
    REQUIRE(rmsEnergy(left) > 0.0);
    REQUIRE(rmsEnergy(right) > 0.0);
}

TEST_CASE("[SegmentWalker] Loop count limits playback duration")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("segwalker_loop_count.sfz"), R"(
        <region> sample=looped_flute.wav key=60
        loop_mode=loop_continuous loop_start=100 loop_end=200 loop_count=3
        ampeg_attack=0 ampeg_sustain=100 ampeg_release=0.001
    )");
    synth.noteOn(0, 60, 100);

    // Render enough blocks for 3 loops to complete
    for (int i = 0; i < 300; ++i) {
        sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
        synth.renderBlock(buffer);
    }

    // After loop_count loops, the voice should be released
    REQUIRE(synth.getNumActiveVoices() == 0);
}
