// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// A voice must begin on its sample's first frame, whether it starts at once,
// later in the block it was triggered in, or in a later block because of a
// region delay.

#include "sfizz/Synth.h"
#include "sfizz/Filesystem.h"
#include "TestHelpers.h"
#include "Catch.h"
#include <catch2/generators/catch_generators.hpp>
#include <string>
#include <vector>

namespace {

constexpr int kSampleRate = 48000;
constexpr int kBlockSize = 256;

std::vector<float> render(const fs::path& sfzPath, const std::string& sfz, int noteDelay, int numFrames)
{
    {
        fs::ofstream stream(sfzPath);
        stream << sfz;
    }
    sfz::Synth synth;
    synth.setSampleRate(kSampleRate);
    synth.setSamplesPerBlock(kBlockSize);
    REQUIRE(synth.loadSfzFile(sfzPath));
    synth.noteOn(noteDelay, 60, 127);

    std::vector<float> output;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(kBlockSize) };
    while (static_cast<int>(output.size()) < numFrames) {
        synth.renderBlock(buffer);
        const auto left = buffer.getConstSpan(0);
        output.insert(output.end(), left.begin(), left.end());
    }
    output.resize(numFrames);
    return output;
}

} // namespace

TEST_CASE("[Voice] A voice begins on its sample's first frame")
{
    TempDir dir { "sfizz_voice_start" };

    // A ramp that is never 0, so the first frame played shows
    constexpr int kSampleFrames = 4096;
    std::vector<float> ramp(kSampleFrames);
    for (int i = 0; i < kSampleFrames; ++i)
        ramp[i] = 0.5f * static_cast<float>(i + 1) / kSampleFrames;

    REQUIRE(writeMonoFloatWav(dir.path / "ramp.wav", ramp, kSampleRate));

    // Region delays in frames: none, within the first block, and starting
    // the voice one and several blocks after its trigger
    const int regionDelay = GENERATE(0, 100, 300, 1000);
    // Where the note is in its block
    const int noteDelay = GENERATE(0, 17);
    CAPTURE(regionDelay, noteDelay);

    const std::string sfz = "<region> sample=ramp.wav pan=-100 amp_veltrack=0 delay="
        + std::to_string(static_cast<double>(regionDelay) / kSampleRate);
    int start = noteDelay + regionDelay;
    const auto output = render(dir.path / "ramp.sfz", sfz, noteDelay, start + 2 * kBlockSize);

    // Nothing before the start (the delay in seconds may round to a frame
    // before), then the ramp from its first frame, each frame one step above
    // the last
    int firstSounding = 0;
    while (firstSounding < static_cast<int>(output.size()) && output[firstSounding] == 0.0f)
        ++firstSounding;

    REQUIRE(firstSounding >= start - 1);
    REQUIRE(firstSounding <= start);
    start = firstSounding;

    const float first = output[start];
    REQUIRE(first > 0.0f);
    for (int i = 1; i < 2 * kBlockSize; ++i) {
        CAPTURE(i);
        CAPTURE(output[start], output[start + 1], output[start + 2]);
        REQUIRE(output[start + i] == Approx(first * (i + 1)).epsilon(1e-3));
    }
}
