// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <catch2/generators/catch_generators.hpp>
#include <algorithm>
#include <cmath>
#include <string>

// From #1403. A voice filters its source first, and then applies the gain, the
// crossfades and the pan.

namespace {

api::Synth::Stereo renderNote(const std::string& sfz, int velocity = 100)
{
    api::Synth synth;
    synth.addTestFile("stereo_sample.wav");
    synth.load(sfz);
    synth.noteOn(0, 60, velocity);
    api::Synth::Stereo output = synth.renderStereo(8);
    REQUIRE( api::allFinite(output.left) );
    REQUIRE( api::allFinite(output.right) );
    REQUIRE( api::rms(output.left) > 0.0 );
    return output;
}

} // namespace

TEST_CASE("[VoiceGainStage] The gain applies after the filters")
{
    const char* sfz = GENERATE(
        R"(<region> sample=*saw key=60 fil_type=lpf_2p cutoff=2000 resonance=10
            ampeg_attack=0.001 ampeg_decay=0.1 ampeg_sustain=50)",
        R"(<region> sample=*saw key=60 eq1_type=peak eq1_frequency=2000 eq1_bandwidth=1 eq1_gain=12
            ampeg_attack=0.001 ampeg_decay=0.1 ampeg_sustain=50)",
        R"(<region> sample=*saw key=60 fil_type=lpf_2p cutoff=2000 resonance=5
            xfin_lokey=60 xfin_hikey=60 xfout_lokey=60 xfout_hikey=60)",
        R"(<region> sample=stereo_sample.wav key=60 fil_type=lpf_2p cutoff=2000 resonance=5)");
    CAPTURE(sfz);
    REQUIRE( api::rms(renderNote(sfz).right) > 0.0 );
}

TEST_CASE("[VoiceGainStage] The pan applies with and without filters")
{
    const char* filters = GENERATE("", "fil_type=lpf_2p cutoff=2000 resonance=5",
        "fil_type=lpf_2p cutoff=3000 resonance=5 eq1_type=peak eq1_frequency=1000 eq1_bandwidth=2 eq1_gain=6");
    CAPTURE(filters);
    const std::string sfz = std::string("<region> sample=*saw key=60 amplitude=75 ") + filters;
    const api::Synth::Stereo hardLeft = renderNote(sfz + " pan=-100");
    REQUIRE( api::rms(hardLeft.left) > 2.0 * api::rms(hardLeft.right) );

    const api::Synth::Stereo left = renderNote(sfz + " pan=-30");
    REQUIRE( api::rms(left.right) > 0.0 );
    REQUIRE( api::rms(left.left) > api::rms(left.right) );

    const api::Synth::Stereo right = renderNote(sfz + " pan=30");
    REQUIRE( api::rms(right.right) > api::rms(right.left) );
}

TEST_CASE("[VoiceGainStage] A fast attack does not make a resonant filter ring")
{
    const std::vector<float> output = renderNote(R"(
        <region> sample=*saw key=60 fil_type=lpf_2p cutoff=500 resonance=20
        ampeg_attack=0.0001 ampeg_decay=0.01 ampeg_sustain=100
    )", 127).left;
    REQUIRE( std::abs(*std::max_element(output.begin(), output.end())) < 10.0f );
    REQUIRE( std::abs(*std::min_element(output.begin(), output.end())) < 10.0f );
}
