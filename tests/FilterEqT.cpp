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

std::vector<float> renderLeft(sfz::Synth& synth, int numBlocks = 1)
{
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    std::vector<float> output;
    for (int block = 0; block < numBlocks; ++block) {
        synth.renderBlock(buffer);
        const auto left = buffer.getConstSpan(0);
        output.insert(output.end(), left.begin(), left.end());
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

TEST_CASE("[FilterEq] Filter fast-path: zero-depth CC modulation matches no modulation")
{
    constexpr int numBlocks = 4;

    // Reference: filter with no modulation at all
    sfz::Synth refSynth;
    refSynth.loadSfzString(testFile("filter_fastpath_ref.sfz"), R"(
        <region> sample=*saw key=60 fil_type=lpf_2p cutoff=1000 resonance=2
    )");
    refSynth.noteOn(0, 60, 100);
    const std::vector<float> ref = renderLeft(refSynth, numBlocks);
    REQUIRE(allFinite(ref));
    REQUIRE(rmsEnergy(ref) > 0.0);

    // Same filter with zero-depth CC modulation on all three parameters.
    // The modulation is constant (zero), so the fast-path must produce identical output.
    sfz::Synth ccSynth;
    ccSynth.loadSfzString(testFile("filter_fastpath_cc.sfz"), R"(
        <region> sample=*saw key=60 fil_type=lpf_2p cutoff=1000 resonance=2
        cutoff_oncc20=0 resonance_oncc21=0 fil_gain_oncc22=0
    )");
    ccSynth.cc(0, 20, 64);
    ccSynth.cc(0, 21, 100);
    ccSynth.cc(0, 22, 32);
    ccSynth.noteOn(0, 60, 100);
    const std::vector<float> cc = renderLeft(ccSynth, numBlocks);
    REQUIRE(allFinite(cc));

    REQUIRE_FALSE(outputsDiffer(ref, cc, 1e-6f));
}

TEST_CASE("[FilterEq] Filter fast-path: output changes with constant CC value")
{
    // Verify the fast-path correctly reads the constant modulation value.
    // A non-zero modulation depth means different CC values give different cutoffs.
    sfz::Synth synthLow;
    synthLow.loadSfzString(testFile("filter_cc_low.sfz"), R"(
        <region> sample=*saw key=60 fil_type=lpf_2p cutoff=500 resonance=0 cutoff_oncc20=2000
    )");
    synthLow.cc(0, 20, 0);
    synthLow.noteOn(0, 60, 100);
    const std::vector<float> lowOut = renderLeft(synthLow, 4);
    REQUIRE(allFinite(lowOut));
    REQUIRE(rmsEnergy(lowOut) > 0.0);

    sfz::Synth synthHigh;
    synthHigh.loadSfzString(testFile("filter_cc_high.sfz"), R"(
        <region> sample=*saw key=60 fil_type=lpf_2p cutoff=500 resonance=0 cutoff_oncc20=2000
    )");
    synthHigh.cc(0, 20, 127);
    synthHigh.noteOn(0, 60, 100);
    const std::vector<float> highOut = renderLeft(synthHigh, 4);
    REQUIRE(allFinite(highOut));
    REQUIRE(rmsEnergy(highOut) > 0.0);

    REQUIRE(outputsDiffer(lowOut, highOut));
}

TEST_CASE("[FilterEq] Filter with time-varying modulation exercises per-sample path")
{
    // An envelope modulating the cutoff forces the per-sample path.
    // Verify the output is finite and non-zero (the path executes correctly).
    sfz::Synth synth;
    synth.loadSfzString(testFile("filter_per_sample.sfz"), R"(
        <region> sample=*saw key=60 fil_type=lpf_2p cutoff=500 resonance=2
        eg01_cutoff=5000 eg01_time1=0.001 eg01_level1=1 eg01_time2=0.1 eg01_level2=0
    )");
    synth.noteOn(0, 60, 100);
    const std::vector<float> out = renderLeft(synth, 8);
    REQUIRE(allFinite(out));
    REQUIRE(rmsEnergy(out) > 0.0);
}

TEST_CASE("[FilterEq] EQ fast-path: zero-depth CC modulation matches no modulation")
{
    constexpr int numBlocks = 4;

    sfz::Synth refSynth;
    refSynth.loadSfzString(testFile("eq_fastpath_ref.sfz"), R"(
        <region> sample=*saw key=60 eq1_type=peak eq1_frequency=2000 eq1_bandwidth=1 eq1_gain=6
    )");
    refSynth.noteOn(0, 60, 100);
    const std::vector<float> ref = renderLeft(refSynth, numBlocks);
    REQUIRE(allFinite(ref));
    REQUIRE(rmsEnergy(ref) > 0.0);

    sfz::Synth ccSynth;
    ccSynth.loadSfzString(testFile("eq_fastpath_cc.sfz"), R"(
        <region> sample=*saw key=60 eq1_type=peak eq1_frequency=2000 eq1_bandwidth=1 eq1_gain=6
        eq1_frequency_oncc20=0 eq1_bandwidth_oncc21=0 eq1_gain_oncc22=0
    )");
    ccSynth.cc(0, 20, 64);
    ccSynth.cc(0, 21, 100);
    ccSynth.cc(0, 22, 32);
    ccSynth.noteOn(0, 60, 100);
    const std::vector<float> cc = renderLeft(ccSynth, numBlocks);
    REQUIRE(allFinite(cc));

    REQUIRE_FALSE(outputsDiffer(ref, cc, 1e-6f));
}

TEST_CASE("[FilterEq] EQ fast-path: output changes with constant CC value")
{
    sfz::Synth synthLow;
    synthLow.loadSfzString(testFile("eq_cc_low.sfz"), R"(
        <region> sample=*saw key=60 eq1_type=peak eq1_frequency=1000 eq1_bandwidth=1 eq1_gain=0
        eq1_gain_oncc20=12
    )");
    synthLow.cc(0, 20, 0);
    synthLow.noteOn(0, 60, 100);
    const std::vector<float> lowOut = renderLeft(synthLow, 4);
    REQUIRE(allFinite(lowOut));

    sfz::Synth synthHigh;
    synthHigh.loadSfzString(testFile("eq_cc_high.sfz"), R"(
        <region> sample=*saw key=60 eq1_type=peak eq1_frequency=1000 eq1_bandwidth=1 eq1_gain=0
        eq1_gain_oncc20=12
    )");
    synthHigh.cc(0, 20, 127);
    synthHigh.noteOn(0, 60, 100);
    const std::vector<float> highOut = renderLeft(synthHigh, 4);
    REQUIRE(allFinite(highOut));

    REQUIRE(outputsDiffer(lowOut, highOut));
}

TEST_CASE("[FilterEq] EQ with time-varying modulation exercises per-sample path")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("eq_per_sample.sfz"), R"(
        <region> sample=*saw key=60 eq1_type=peak eq1_frequency=1000 eq1_bandwidth=1 eq1_gain=0
        eg01_eq1_gain=12 eg01_time1=0.001 eg01_level1=1 eg01_time2=0.1 eg01_level2=0
    )");
    synth.noteOn(0, 60, 100);
    const std::vector<float> out = renderLeft(synth, 8);
    REQUIRE(allFinite(out));
    REQUIRE(rmsEnergy(out) > 0.0);
}
