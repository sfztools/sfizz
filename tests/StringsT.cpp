// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/effects/impl/ResonantArray.h"
#include "sfizz/effects/impl/ResonantArraySSE.h"
#include "sfizz/effects/impl/ResonantArrayAVX.h"
#include "sfizz/effects/Strings.h"
#include "sfizz/Opcode.h"
#include "cpuid/cpuinfo.hpp"
#include "Catch.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {

constexpr unsigned numFrames = 256;
constexpr unsigned maxStrings = 88;

std::vector<float> makeImpulse()
{
    std::vector<float> input(numFrames, 0.0f);
    input[0] = 1.0f;
    return input;
}

#if SFIZZ_CPU_FAMILY_X86_64 || SFIZZ_CPU_FAMILY_I386
std::vector<float> renderArray(sfz::fx::ResonantArray& array, unsigned numStrings)
{
    // The unused entries hold values that would be heard if they were read
    std::vector<float> pitches(maxStrings, 1000.0f);
    const std::vector<float> bandwidths(maxStrings, 1.0f);
    const std::vector<float> feedbacks(maxStrings, 0.99f);
    const std::vector<float> gains(maxStrings, 1.0f);
    for (unsigned i = 0; i < numStrings; ++i)
        pitches[i] = 100.0f + 40.0f * i;

    array.setSamplesPerBlock(numFrames);
    array.setup(48000.0f, numStrings,
        pitches.data(), bandwidths.data(), feedbacks.data(), gains.data());

    const std::vector<float> input = makeImpulse();
    std::vector<float> output(numFrames);
    array.process(input.data(), output.data(), numFrames);
    return output;
}

// Count the frames which differ, NaN included
unsigned countDifferences(const std::vector<float>& actual, const std::vector<float>& expected)
{
    unsigned count = 0;
    for (unsigned i = 0; i < numFrames; ++i) {
        if (!(std::fabs(actual[i] - expected[i]) < 1e-4f))
            ++count;
    }
    return count;
}

template <class Array>
void checkAgainstScalar()
{
    for (unsigned numStrings = 0; numStrings <= maxStrings; ++numStrings) {
        INFO("Number of strings: " << numStrings);
        sfz::fx::ResonantArrayScalar scalar;
        Array array;
        CHECK(countDifferences(renderArray(array, numStrings), renderArray(scalar, numStrings)) == 0);
    }
}
#endif

} // namespace

#if SFIZZ_CPU_FAMILY_X86_64 || SFIZZ_CPU_FAMILY_I386
TEST_CASE("[Strings] The SSE resonators match the scalar ones for any number of strings")
{
    if (cpuid::cpuinfo().has_sse())
        checkAgainstScalar<sfz::fx::ResonantArraySSE>();
}

TEST_CASE("[Strings] The AVX resonators match the scalar ones for any number of strings")
{
    if (cpuid::cpuinfo().has_avx())
        checkAgainstScalar<sfz::fx::ResonantArrayAVX>();
}
#endif

TEST_CASE("[Strings] The effect resonates for any strings_number")
{
    for (unsigned numStrings = 1; numStrings <= maxStrings; ++numStrings) {
        INFO("strings_number=" << numStrings);
        const std::vector<sfz::Opcode> opcodes {
            { "strings_number", std::to_string(numStrings) },
            { "strings_wet", "100" },
        };
        auto effect = sfz::fx::Strings::makeInstance(opcodes);
        effect->setSampleRate(48000.0);
        effect->setSamplesPerBlock(numFrames);
        effect->clear();

        const std::vector<float> input = makeImpulse();
        std::vector<float> left(numFrames), right(numFrames);
        const float* inputs[] = { input.data(), input.data() };
        float* outputs[] = { left.data(), right.data() };
        effect->process(inputs, outputs, numFrames);

        CHECK(std::all_of(left.begin(), left.end(), [](float x) { return std::isfinite(x); }));
        CHECK(left == right);
        CHECK(left != input);
    }
}
