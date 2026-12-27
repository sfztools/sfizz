// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <catch2/generators/catch_generators.hpp>
#include <string>
#include <vector>

using Catch::Approx;

TEST_CASE("[Voice] A voice begins on its sample's first frame", "[sample]") // #1387
{
    // Also when it starts later in the block it was triggered in, or in a later
    // block because of a region delay.
    constexpr int blockSize = 256;

    // A ramp that is never 0, so the first frame played shows
    std::vector<float> ramp;
    for (int i = 1; i <= 4096; ++i)
        ramp.push_back(static_cast<float>(4 * i) / 32767.0f);

    // Region delays in frames: none, within the first block, and starting
    // the voice one and several blocks after its trigger
    const int regionDelay = GENERATE(0, 100, 300, 1000);
    // Where the note is in its block
    const int noteDelay = GENERATE(0, 17);
    CAPTURE(regionDelay, noteDelay);

    api::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    synth.addSample("ramp.wav", ramp);
    synth.load("<region> sample=ramp.wav pan=-100 amp_veltrack=0 delay="
        + std::to_string(static_cast<double>(regionDelay) / api::Synth::sampleRate));
    synth.noteOn(noteDelay, 60, 127);
    const int start = noteDelay + regionDelay;
    const std::vector<float> output = synth.render(start / blockSize + 3);

    // Nothing before the start (the delay in seconds may round to a frame
    // before), then the ramp from its first frame, each frame one step above
    // the last
    int first = 0;
    while (first < static_cast<int>(output.size()) && output[first] == 0.0f)
        ++first;

    REQUIRE(first >= start - 1);
    REQUIRE(first <= start);
    REQUIRE(output[first] > 0.0f);
    for (int i = 1; i < 2 * blockSize; ++i) {
        CAPTURE(i);
        REQUIRE(output[first + i] == Approx(output[first] * (i + 1)).epsilon(1e-3));
    }
}
