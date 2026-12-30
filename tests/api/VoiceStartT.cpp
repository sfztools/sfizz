// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <catch2/generators/catch_generators.hpp>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using Catch::Approx;

namespace {

std::string delayInSeconds(double samples)
{
    std::ostringstream value;
    value << std::setprecision(17) << samples / api::Synth::sampleRate;
    return value.str();
}

std::vector<float> renderDelay(int cc, const std::string& opcodes, bool withCurve)
{
    api::Synth synth;
    std::string sfz = "<control> set_cc110=" + std::to_string(cc) + "\n";
    if (withCurve)
        sfz += "<global> delay_curvecc110=10\n";

    sfz += "<region> sample=*sine key=60 pan=-100 amp_veltrack=0\n";
    sfz += "<region> sample=*sine key=60 pan=-100 amp_veltrack=0 " + opcodes + "\n";
    if (withCurve)
        sfz += "<curve> curve_index=10 v000=1 v060=0 v127=0\n";

    synth.load(sfz);
    synth.noteOn(0, 60, 89);
    return synth.render(2);
}

}

TEST_CASE("[Voice] A voice begins on its sample's first frame", "[sample]") // #1387
{
    // Also when it starts later in the block it was triggered in, or in a later
    // block because of a region delay.
    constexpr int blockSize = 256;

    // A ramp that is never 0, so the first frame played shows
    std::vector<float> ramp;
    for (int i = 1; i <= 4096; ++i)
        ramp.push_back(static_cast<float>(4 * i) / 32767.0f);

    const double regionDelay = GENERATE(0.0, 3.51, 7.51, 100.0, 112.0, 115.51, 300.0, 1000.0);
    const int noteDelay = GENERATE(0, 17);
    CAPTURE(regionDelay, noteDelay);

    api::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    synth.addSample("ramp.wav", ramp);
    synth.load("<region> sample=ramp.wav pan=-100 amp_veltrack=0 delay=" + delayInSeconds(regionDelay));
    synth.noteOn(noteDelay, 60, 127);
    const int start = noteDelay + static_cast<int>(std::lround(regionDelay));
    const std::vector<float> output = synth.render(start / blockSize + 3);

    int first = 0;
    while (first < static_cast<int>(output.size()) && output[first] == 0.0f)
        ++first;

    REQUIRE(first == start);
    REQUIRE(output[first] > 0.0f);
    for (int i = 1; i < 2 * blockSize; ++i) {
        CAPTURE(i);
        REQUIRE(output[first + i] == Approx(output[first] * (i + 1)).epsilon(1e-3));
    }
}

TEST_CASE("[Voice] Region delay conversion rounds once and preserves the event delay", "[sample][delay]")
{
    const double target = GENERATE(114.292913, 230.51, 562.5);
    const int noteDelay = GENERATE(0, 17);
    CAPTURE(target, noteDelay);

    api::Synth synth;
    synth.load("<region> sample=*sine key=60 delay=" + delayInSeconds(target));
    synth.noteOn(noteDelay, 60, 89);

    CHECK(synth.readVoice<int32_t>("remaining_delay") == noteDelay + std::lround(target));
}

TEST_CASE("[Voice] CC-modulated region delays round to the nearest sample", "[sample][delay]")
{
    const std::pair<int, int> test = GENERATE(
        std::make_pair(1, 8),
        std::make_pair(64, 484));
    CAPTURE(test.first, test.second);

    api::Synth synth;
    synth.load("<control> set_cc110=" + std::to_string(test.first) + "\n"
        "<region> sample=*sine key=60 delay_oncc110=0.02");
    synth.noteOn(0, 60, 89);

    CHECK(synth.readVoice<int32_t>("remaining_delay") == test.second);
}

TEST_CASE("[Voice] Delay curves replace normalized CC as the modulation multiplier", "[sample][delay][curve]")
{
    const std::pair<int, std::string> test = GENERATE(
        std::make_pair(0, std::string("delay=0.02")),
        std::make_pair(30, std::string("delay=0.01")),
        std::make_pair(60, std::string("delay=0")),
        std::make_pair(63, std::string("delay=0")),
        std::make_pair(127, std::string("delay=0")));
    CAPTURE(test.first);

    const std::vector<float> curved = renderDelay(test.first, "delay_oncc110=0.02", true);
    const std::vector<float> expected = renderDelay(test.first, test.second, false);
    CHECK(api::maxDifference(curved, expected) == Approx(0.0f).margin(1e-6f));
}

TEST_CASE("[Voice] Delay modulation remains linear without an explicit curve", "[sample][delay][curve]")
{
    const std::vector<float> modulated = renderDelay(63, "delay_oncc110=0.02", false);
    const std::string expectedDelay = "delay=" + delayInSeconds(960.0 * 63.0 / 127.0);
    const std::vector<float> expected = renderDelay(63, expectedDelay, false);
    CHECK(api::maxDifference(modulated, expected) == Approx(0.0f).margin(1e-6f));
}

TEST_CASE("[Voice] Curve zero is evaluated only when explicitly selected", "[sample][delay][curve]")
{
    const std::pair<std::string, int> test = GENERATE(
        std::make_pair(std::string("delay_oncc110=0.02 delay_curvecc110=0"), 0),
        std::make_pair(std::string("delay_oncc110=0.02"), 960));
    CAPTURE(test.first);

    api::Synth synth;
    synth.load("<control> set_cc110=127\n<region> sample=*sine key=60 " + test.first
        + "\n<curve> curve_index=0 v000=0 v127=0");
    synth.noteOn(0, 60, 89);

    CHECK(synth.readVoice<int32_t>("remaining_delay") == test.second);
}
