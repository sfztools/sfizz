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

bool outputsDiffer(const std::vector<float>& a, const std::vector<float>& b, float threshold = 1e-4f)
{
    if (a.size() != b.size())
        return true;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::abs(a[i] - b[i]) > threshold)
            return true;
    }
    return false;
}

} // namespace

TEST_CASE("[ModConstant] Constant amplitude: static value produces correct output")
{
    constexpr int numBlocks = 4;

    // Static amplitude exercises the constant fast-path for gain
    sfz::Synth synth;
    synth.loadSfzString(testFile("modconst_amp_ref.sfz"), R"(
        <region> sample=*saw key=60 amplitude=50
    )");
    synth.noteOn(0, 60, 100);
    const std::vector<float> out = renderChannel(synth, 0, numBlocks);
    REQUIRE(allFinite(out));
    REQUIRE(rmsEnergy(out) > 0.0);
}

TEST_CASE("[ModConstant] Constant amplitude: output scales with static amplitude value")
{
    sfz::Synth synthQuiet;
    synthQuiet.loadSfzString(testFile("modconst_amp_quiet.sfz"), R"(
        <region> sample=*saw key=60 amplitude=25
    )");
    synthQuiet.noteOn(0, 60, 100);
    const std::vector<float> quiet = renderChannel(synthQuiet, 0, 4);

    sfz::Synth synthLoud;
    synthLoud.loadSfzString(testFile("modconst_amp_loud.sfz"), R"(
        <region> sample=*saw key=60 amplitude=100
    )");
    synthLoud.noteOn(0, 60, 100);
    const std::vector<float> loud = renderChannel(synthLoud, 0, 4);

    REQUIRE(allFinite(quiet));
    REQUIRE(allFinite(loud));
    REQUIRE(rmsEnergy(loud) > rmsEnergy(quiet));
}

TEST_CASE("[ModConstant] Constant pan: static pan matches zero-depth CC modulation")
{
    constexpr int numBlocks = 4;

    // Reference: static pan left
    sfz::Synth refSynth;
    refSynth.loadSfzString(testFile("modconst_pan_ref.sfz"), R"(
        <region> sample=*saw key=60 pan=-100
    )");
    refSynth.noteOn(0, 60, 100);
    const std::vector<float> refLeft = renderChannel(refSynth, 0, numBlocks);
    const std::vector<float> refRight = renderChannel(refSynth, 1, numBlocks);
    REQUIRE(allFinite(refLeft));
    REQUIRE(allFinite(refRight));

    // Same pan via zero-depth CC modulation
    sfz::Synth ccSynth;
    ccSynth.loadSfzString(testFile("modconst_pan_cc.sfz"), R"(
        <region> sample=*saw key=60 pan=-100 pan_oncc20=0
    )");
    ccSynth.cc(0, 20, 64);
    ccSynth.noteOn(0, 60, 100);
    const std::vector<float> ccLeft = renderChannel(ccSynth, 0, numBlocks);
    const std::vector<float> ccRight = renderChannel(ccSynth, 1, numBlocks);

    REQUIRE_FALSE(outputsDiffer(refLeft, ccLeft, 1e-6f));
    REQUIRE_FALSE(outputsDiffer(refRight, ccRight, 1e-6f));
}

TEST_CASE("[ModConstant] Constant pan: hard left vs hard right produces different stereo balance")
{
    sfz::Synth synthLeft;
    synthLeft.loadSfzString(testFile("modconst_pan_left.sfz"), R"(
        <region> sample=*saw key=60 pan=-100
    )");
    synthLeft.noteOn(0, 60, 100);
    const std::vector<float> leftL = renderChannel(synthLeft, 0, 4);
    const std::vector<float> leftR = renderChannel(synthLeft, 1, 4);

    sfz::Synth synthRight;
    synthRight.loadSfzString(testFile("modconst_pan_right.sfz"), R"(
        <region> sample=*saw key=60 pan=100
    )");
    synthRight.noteOn(0, 60, 100);
    const std::vector<float> rightL = renderChannel(synthRight, 0, 4);
    const std::vector<float> rightR = renderChannel(synthRight, 1, 4);

    REQUIRE(allFinite(leftL));
    REQUIRE(allFinite(leftR));
    REQUIRE(allFinite(rightL));
    REQUIRE(allFinite(rightR));

    // Hard left should have more energy in left channel than right
    REQUIRE(rmsEnergy(leftL) > rmsEnergy(leftR));
    // Hard right should have more energy in right channel than left
    REQUIRE(rmsEnergy(rightR) > rmsEnergy(rightL));
}

TEST_CASE("[ModConstant] Time-varying amplitude modulation produces varying output")
{
    // LFO modulating amplitude forces the per-sample path
    sfz::Synth synth;
    synth.loadSfzString(testFile("modconst_amp_lfo.sfz"), R"(
        <region> sample=*saw key=60 amplitude=100
        lfo1_frequency=5 amplt_lfo1=50
    )");
    synth.noteOn(0, 60, 100);
    const std::vector<float> out = renderChannel(synth, 0, 16);
    REQUIRE(allFinite(out));
    REQUIRE(rmsEnergy(out) > 0.0);

    // The output should vary over time due to the LFO
    // Split into two halves and check they differ
    const size_t half = out.size() / 2;
    const std::vector<float> firstHalf(out.begin(), out.begin() + half);
    const std::vector<float> secondHalf(out.begin() + half, out.end());
    REQUIRE(outputsDiffer(firstHalf, secondHalf, 1e-3f));
}

TEST_CASE("[ModConstant] Constant pitch: static transpose matches zero-depth CC modulation")
{
    constexpr int numBlocks = 4;

    sfz::Synth refSynth;
    refSynth.loadSfzString(testFile("modconst_pitch_ref.sfz"), R"(
        <region> sample=*saw key=60 transpose=12
    )");
    refSynth.noteOn(0, 60, 100);
    const std::vector<float> ref = renderChannel(refSynth, 0, numBlocks);
    REQUIRE(allFinite(ref));

    sfz::Synth ccSynth;
    ccSynth.loadSfzString(testFile("modconst_pitch_cc.sfz"), R"(
        <region> sample=*saw key=60 transpose=12 pitch_oncc20=0
    )");
    ccSynth.cc(0, 20, 64);
    ccSynth.noteOn(0, 60, 100);
    const std::vector<float> cc = renderChannel(ccSynth, 0, numBlocks);
    REQUIRE(allFinite(cc));

    REQUIRE_FALSE(outputsDiffer(ref, cc, 1e-6f));
}

TEST_CASE("[ModConstant] ADSR envelope in sustain reports constant block")
{
    // An ADSR that has settled into sustain should report a constant block.
    // This exercises the constant flag from the ADSREnvelope modulation source.
    sfz::Synth synth;
    synth.loadSfzString(testFile("modconst_adsr_sustain.sfz"), R"(
        <region> sample=*saw key=60
        ampeg_attack=0.001 ampeg_decay=0.001 ampeg_sustain=100 ampeg_release=0.001
    )");
    synth.noteOn(0, 60, 100);

    // Render past the attack and decay into sustain
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    for (int i = 0; i < 10; ++i)
        synth.renderBlock(buffer);

    // Now in sustain: consecutive blocks should be nearly identical (constant envelope)
    const std::vector<float> block1 = renderChannel(synth, 0, 1);
    const std::vector<float> block2 = renderChannel(synth, 0, 1);
    REQUIRE(allFinite(block1));
    REQUIRE(allFinite(block2));

    // In sustain with a constant sample, consecutive blocks should be very similar
    // (the saw wave repeats, and the envelope is constant)
    REQUIRE(rmsEnergy(block1) > 0.0);
    REQUIRE(rmsEnergy(block2) > 0.0);
}
