// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <algorithm>
#include <string>
#include <vector>

using Catch::Approx;

namespace {

/// The envelope of the amplitude, every 10 ms from the start of the note. The
/// key is released after some of these steps, or stays down with -1.
std::vector<float> envelope(const std::string& opcodes, int numSteps, int releaseStep, int cc1 = 0, int cc2 = 0)
{
    INFO( opcodes );
    constexpr int step { api::Synth::sampleRate / 100 };
    const auto render = [&](const std::string& ampeg) {
        api::Synth synth;
        synth.setSamplesPerBlock(step);
        synth.addConstantSample("constant.wav", 5.0f);
        synth.load("<curve> curve_index=7 v000=0 v063=0 v127=1 <region> sample=constant.wav key=60 " + ampeg);
        synth.cc(0, 1, cc1);
        synth.cc(0, 2, cc2);
        synth.noteOn(0, 60, 127);
        std::vector<float> output = synth.render(releaseStep < 0 ? numSteps : releaseStep);
        if (releaseStep >= 0) {
            synth.noteOff(0, 60);
            const std::vector<float> release = synth.render(numSteps - releaseStep);
            output.insert(output.end(), release.begin(), release.end());
        }
        return output;
    };

    const float level = api::peak(render("ampeg_release=100"));
    const std::vector<float> output = render("eg1_ampeg=1 " + opcodes);
    std::vector<float> steps;
    for (size_t i = 0; i < output.size(); i += step)
        steps.push_back(output[i] / level);

    return steps;
}

/// Compares the envelope at an interval, in steps of 10 ms
void requireLevels(const std::vector<float>& levels, size_t interval, const std::vector<float>& expected, float margin = 0.01f)
{
    REQUIRE( levels.size() > interval * (expected.size() - 1) );
    for (size_t i = 0; i < expected.size(); ++i) {
        CAPTURE( i );
        CHECK( levels[i * interval] == Approx(expected[i]).margin(margin) );
    }
}

} // namespace

TEST_CASE("[FlexEG] Values", "[envelope]") // #388
{
    api::Synth synth { R"(
        <region> sample=*sine
        eg1_amplitude=1
        eg1_time1=.1  eg1_level1=.25
        eg1_time2=.2  eg1_level2=1
        eg1_time3=.2  eg1_level3=.5 eg1_sustain=3
        eg1_time4=.4  eg1_level4=1
        <region> sample=*sine
        eg3_time2=.1  eg3_level2=.25
    )" };
    const auto requirePoint = [&synth](const std::string& envelope, int number, float time, float level) {
        const std::string point = envelope + "/point" + std::to_string(number);
        CAPTURE( point );
        REQUIRE( synth.read<float>(point + "/time") == Approx(time) );
        REQUIRE( synth.read<float>(point + "/level") == Approx(level) );
    };
    requirePoint("/region0/eg0", 0, 0.1f, 0.25f);
    requirePoint("/region0/eg0", 1, 0.2f, 1.0f);
    requirePoint("/region0/eg0", 2, 0.2f, 0.5f);
    requirePoint("/region0/eg0", 3, 0.4f, 1.0f);
    REQUIRE_FALSE( synth.replied("/region0/eg0/point4/time") );
    REQUIRE_FALSE( synth.replied("/region0/eg1/point0/time") );

    // The envelopes and the points before the ones of the file
    REQUIRE_FALSE( synth.replied("/region1/eg0/point0/time") );
    REQUIRE_FALSE( synth.replied("/region1/eg1/point0/time") );
    requirePoint("/region1/eg2", 0, 0.0f, 0.0f);
    requirePoint("/region1/eg2", 1, 0.1f, 0.25f);
    REQUIRE_FALSE( synth.replied("/region1/eg2/point2/time") );
}

TEST_CASE("[FlexEG] Attack and sustain", "[envelope]") // #388
{
    const std::string opcodes { "eg1_time1=.5 eg1_level1=.25 eg1_time2=0.5 eg1_level2=1 eg1_sustain=2" };
    requireLevels(envelope(opcodes, 151, -1), 10,
        { 0.0f, 0.05f, 0.1f, 0.15f, 0.2f, 0.25f, 0.4f, 0.55f, 0.7f, 0.85f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f });
}

TEST_CASE("[FlexEG] Release", "[envelope][release]") // #388
{
    const std::string opcodes { "eg1_time1=.5 eg1_level1=.25 eg1_time2=0.5 eg1_level2=1 eg1_sustain=2" };

    SECTION("At once, without a point after the sustain")
    {
        const std::vector<float> levels = envelope(opcodes, 200, 150);
        REQUIRE( levels[149] == Approx(1.0f).margin(0.01f) );
        REQUIRE( api::peak({ levels.begin() + 151, levels.end() }) < 0.01f );
    }

    SECTION("With a point after the sustain")
    {
        requireLevels(envelope(opcodes + " eg1_time3=0.5 eg1_level3=0", 251, 150), 10, {
            0.0f, 0.05f, 0.1f, 0.15f, 0.2f,
            0.25f, 0.4f, 0.55f, 0.7f, 0.85f,
            1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
            0.8f, 0.6f, 0.4f, 0.2f, 0.0f,
            0.0f, 0.0f, 0.0f, 0.0f, 0.0f
        });
    }
}

TEST_CASE("[FlexEG] Shapes", "[envelope]") // #388
{
    requireLevels(envelope(R"(
        eg1_time1=.5  eg1_level1=.25 eg1_shape1=2
        eg1_time2=0.5  eg1_level2=1 eg1_shape2=0.5
        eg1_time3=0.5  eg1_level3=0 eg1_shape3=4
        eg1_sustain=2
    )", 251, 150), 10, {
        0.0f, 0.002f, 0.016f, 0.054f, 0.128f,
        0.25f, 0.317f, 0.44f, 0.6f, 0.787f,
        1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
        1.0f, 0.99f, 0.922f, 0.672f, 0.0f,
        0.0f, 0.0f, 0.0f, 0.0f, 0.0f
    }, 0.02f);
}

TEST_CASE("[FlexEG] Zero delay transitions", "[envelope]") // #458
{
    requireLevels(envelope(R"(
        eg1_time1=0  eg1_level1=1
        eg1_time2=1  eg1_level2=0
        eg1_time3=1  eg1_level3=.5 eg1_sustain=3
        eg1_time4=1  eg1_level4=1
    )", 251, -1), 50, { 1.0f, 0.5f, 0.0f, 0.25f, 0.5f, 0.5f });
}

TEST_CASE("[FlexEG] Early release", "[envelope]") // #460
{
    const std::string opcodes { R"(
        eg1_time1=1.0  eg1_level1=1.0
        eg1_time2=1.0  eg1_level2=1.0 eg1_sustain=2
        eg1_time3=1.0  eg1_level3=0.0
    )" };
    // A normal release: up 1s, sustain 1s, down 1s
    requireLevels(envelope(opcodes, 301, 200), 50, { 0.0f, 0.5f, 1.0f, 1.0f, 1.0f, 0.5f, 0.0f });
    // A fast release: up 1s, down 1s
    requireLevels(envelope(opcodes, 201, 100), 50, { 0.0f, 0.5f, 1.0f, 0.5f, 0.0f });
    // A faster release: up 0.5s, down 0.5s
    requireLevels(envelope(opcodes, 101, 50), 50, { 0.0f, 0.5f, 0.25f });
}

TEST_CASE("[FlexEG] Free-running flex AmpEG (no sustain)", "[envelope]") // #528
{
    const std::string points { R"(
        eg1_ampeg=1
        eg1_time1=0    eg1_level1=1
        eg1_time2=0.03 eg1_level2=0.6
        eg1_time3=0.06 eg1_level3=0.3
        eg1_time4=0.12 eg1_level4=0.1
        eg1_time5=0.3  eg1_level5=0
    )" };
    api::Synth synth { "<region> sample=*noise key=60 loop_mode=one_shot " + points
        + "<region> sample=*noise key=62 loop_mode=one_shot eg1_sustain=5 " + points
        + "<region> sample=*noise key=64 eg1_sustain=5 " + points };
    const auto numVoicesAtTheEnd = [&synth](int key) {
        synth.noteOn(0, key, 0);
        synth.render();
        REQUIRE( synth.numVoices() == 1 );
        synth.renderSeconds(0.6f);
        return synth.numVoices();
    };
    REQUIRE( numVoicesAtTheEnd(60) == 0 );
    REQUIRE( numVoicesAtTheEnd(62) == 0 );
    REQUIRE( numVoicesAtTheEnd(64) == 1 );
    synth.noteOff(0, 64); // The release has no duration
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
}

TEST_CASE("[FlexEG] Modulation of time and level", "[envelope]") // #930
{
    const auto levels = [](int cc1, int cc2) {
        return envelope(R"(
            eg1_time1=0           eg1_level1=1
            eg1_time2=0.8         eg1_level2=0.5 eg1_sustain=2
            eg1_time2_oncc1=-0.8  eg1_level2_oncc2=0.5
        )", 101, -1, cc1, cc2);
    };
    requireLevels(levels(0, 0), 20, { 1.0f, 0.875f, 0.75f, 0.625f, 0.5f, 0.5f });
    requireLevels(levels(64, 0), 20, { 1.0f, 0.75f, 0.5f, 0.5f, 0.5f, 0.5f });
    requireLevels(levels(127, 0), 20, { 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f });
    requireLevels(levels(0, 64), 20, { 1.0f, 0.9375f, 0.875f, 0.8125f, 0.75f, 0.75f });
    requireLevels(levels(0, 127), 20, { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f });
}

TEST_CASE("[FlexEG] Segment curves with egN_curveX", "[envelope]") // #1376
{
    // The curve 7 stays low for the first half of the segment, and the release
    // is linear
    requireLevels(envelope(R"(
        eg1_time1=1 eg1_level1=1 eg1_curve1=7
        eg1_time2=1 eg1_level2=0
        eg1_sustain=1
    )", 221, 120), 10, {
        0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
        0.01f, 0.21f, 0.41f, 0.61f, 0.8f,
        1.0f, 1.0f, 1.0f,
        0.9f, 0.8f, 0.7f, 0.6f, 0.5f, 0.4f, 0.3f, 0.2f, 0.1f, 0.0f
    }, 0.02f);
}

TEST_CASE("[FlexEG] Out-of-range sustain outputs zero", "[envelope]")
{
    const auto render = [](const std::string& opcodes) {
        api::Synth synth { "<region> sample=*sine key=60 " + opcodes };
        synth.noteOn(0, 60, 100);
        constexpr int blocks = (api::Synth::sampleRate + api::Synth::blockSize - 1) / api::Synth::blockSize;
        return synth.renderStereo(blocks);
    };
    const std::string points { "eg1_level0=-1 eg1_level1=0.5 eg1_time1=0.72 " };
    const auto plain = render("");

    const auto validPitch = render("eg1_pitch=300 " + points + "eg1_sustain=1");
    const auto invalidPitch = render("eg1_pitch=300 " + points + "eg1_sustain=2");
    REQUIRE( api::maxDifference(validPitch, plain) > 0.01f );
    CHECK( api::maxDifference(invalidPitch, plain) == 0.0f );

    const auto validAmplitude = render("eg1_amplitude=100 " + points + "eg1_sustain=1");
    const auto invalidAmplitude = render("eg1_amplitude=100 " + points + "eg1_sustain=2");
    REQUIRE( api::peak(validAmplitude) > 0.01f );
    CHECK( api::peak(invalidAmplitude) == 0.0f );
}
