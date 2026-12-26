// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <string>
#include <vector>

// From #1403. The voices have a faster path for the modulations which stay the
// same within a block.

namespace {

api::Synth::Stereo renderNote(const std::string& opcodes, int numBlocks = 4)
{
    api::Synth synth { "<region> sample=*saw key=60 " + opcodes };
    synth.cc(0, 20, 64);
    synth.noteOn(0, 60, 100);
    api::Synth::Stereo output = synth.renderStereo(numBlocks);
    REQUIRE( api::allFinite(output.left) );
    REQUIRE( api::allFinite(output.right) );
    REQUIRE( api::rms(output.left) + api::rms(output.right) > 0.0 );
    return output;
}

void requireSame(const api::Synth::Stereo& a, const api::Synth::Stereo& b)
{
    REQUIRE( api::maxDifference(a.left, b.left) <= 1e-6f );
    REQUIRE( api::maxDifference(a.right, b.right) <= 1e-6f );
}

} // namespace

TEST_CASE("[ModConstant] The output scales with the amplitude")
{
    const double full = api::rms(renderNote("amplitude=100").left);
    REQUIRE( api::rms(renderNote("amplitude=50").left) == Approx(0.5 * full).epsilon(0.01) );
    REQUIRE( api::rms(renderNote("amplitude=25").left) == Approx(0.25 * full).epsilon(0.01) );
}

TEST_CASE("[ModConstant] The pan moves the output to a side")
{
    const api::Synth::Stereo left = renderNote("pan=-100");
    const api::Synth::Stereo right = renderNote("pan=100");
    REQUIRE( api::rms(left.left) > api::rms(left.right) );
    REQUIRE( api::rms(right.right) > api::rms(right.left) );
}

TEST_CASE("[ModConstant] A modulation with a depth of zero changes nothing")
{
    requireSame(renderNote("pan=-100"), renderNote("pan=-100 pan_oncc20=0"));
    requireSame(renderNote("transpose=12"), renderNote("transpose=12 pitch_oncc20=0"));
}

TEST_CASE("[ModConstant] An LFO changes the amplitude within a block")
{
    const std::vector<float> plain = renderNote("", 16).left;
    const std::vector<float> modulated = renderNote("lfo1_freq=5 lfo1_amplitude=50", 16).left;
    REQUIRE( api::maxDifference(plain, modulated) > 1e-3f );
}

TEST_CASE("[ModConstant] The output keeps its level in the sustain of the envelope")
{
    const std::vector<float> output = renderNote("ampeg_attack=0.001 ampeg_decay=0.001 ampeg_sustain=100", 26).left;
    const auto level = [&output](int block) {
        // Over 8 blocks, as a period of the wave does not fit in one
        const auto start = output.begin() + block * api::Synth::blockSize;
        return api::rms({ start, start + 8 * api::Synth::blockSize });
    };
    REQUIRE( level(10) == Approx(level(18)).epsilon(0.01) );
}
