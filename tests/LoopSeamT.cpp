// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Interpolation around loop boundaries (issue #1091).
//
// A looped voice must sound like the periodic signal it plays: an interpolator
// whose taps cross the loop end has to read from the loop start, and once the
// voice has wrapped, taps before the loop start have to read from the loop end.
// These tests loop one period of a sine wave surrounded by junk and compare the
// output against an unlooped voice playing the same sine over the same span,
// which reads identical values at every tap if the seam is handled.

#include "sfizz/Synth.h"
#include "sfizz/Voice.h"
#include "sfizz/Filesystem.h"
#include "TestHelpers.h"
#include "Catch.h"
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace {

constexpr int kSampleRate = 44100;
constexpr int kPeriod = 10;

// Sine of period kPeriod, phase-aligned to the frame index so that any loop
// starting on a multiple of kPeriod holds whole periods.
float sine(int frame)
{
    return 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * (frame % kPeriod) / kPeriod));
}

// Full-scale content at the Nyquist frequency: any interpolator tap that lands
// on it shows up loudly in the output.
float junk(int frame)
{
    return (frame % 2) ? 0.9f : -0.9f;
}

// Frames in [sineBegin, sineEnd) hold the sine, the others hold junk.
std::vector<float> makeSample(int numFrames, int sineBegin, int sineEnd)
{
    std::vector<float> frames(numFrames);
    for (int i = 0; i < numFrames; ++i)
        frames[i] = (i >= sineBegin && i < sineEnd) ? sine(i) : junk(i);

    return frames;
}

std::string commonOpcodes(int quality, int tune)
{
    return " pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100 sample_quality="
        + std::to_string(quality) + " tune=" + std::to_string(tune);
}

double pitchRatio(int tune)
{
    return std::exp2(tune / 1200.0);
}

// Require the frames [first, last) of both outputs to be equal
void requireEqual(const std::vector<float>& actual, const std::vector<float>& expected,
    size_t first, size_t last, float margin)
{
    REQUIRE(actual.size() >= last);
    REQUIRE(expected.size() >= last);
    for (size_t i = first; i < last; ++i) {
        INFO("frame " << i);
        REQUIRE(actual[i] == Approx(expected[i]).margin(margin));
    }
}

} // namespace

TEST_CASE("[Loop seam] Interpolation reads across the loop seam (issue #1091)")
{
    const int quality = GENERATE(Catch::Generators::range(0, 11));
    // Pitch ratios of about 1.02, 0.51 and 2.04: none land on integer positions
    const int tune = GENERATE(37, -1163, 1237);
    const int blockSize = GENERATE(64, 1024);
    CAPTURE(quality, tune, blockSize);

    TempDir dir { "sfizz_loop_seam" };
    constexpr int numOutputFrames = 1024;
    // Long enough for the unlooped reference to never run out at a 2x rate
    constexpr int referenceFrames = 4096;
    const std::string opcodes = commonOpcodes(quality, tune);

    // Before the first wrap, the looped voice reads what precedes the loop
    // (silence or junk) where the reference reads more sine. Skip the frames
    // which read before position 36, the widest interpolator reach.
    const size_t firstFrame = static_cast<size_t>(std::ceil(36 / pitchRatio(tune)));

    SECTION("Loop at the start of the sample")
    {
        REQUIRE(writeMonoFloatWav(dir.path / "looped.wav", makeSample(256, 0, kPeriod), kSampleRate));
        REQUIRE(writeMonoFloatWav(dir.path / "reference.wav", makeSample(referenceFrames, 0, referenceFrames), kSampleRate));

        const auto looped = renderNote(dir.path / "looped.sfz",
            "<region> sample=looped.wav loop_mode=loop_continuous loop_start=0 loop_end=9" + opcodes,
            kSampleRate, blockSize, numOutputFrames);
        const auto reference = renderNote(dir.path / "reference.sfz",
            "<region> sample=reference.wav offset=40 loop_mode=no_loop" + opcodes,
            kSampleRate, blockSize, numOutputFrames);
        requireEqual(looped, reference, firstFrame, numOutputFrames, 1e-5f);
    }

    SECTION("Loop in the middle of the sample, without crossfade")
    {
        // The case of issue #1091, with no crossfade by default. After the
        // first pass, reading the junk before the loop is a bug.
        REQUIRE(writeMonoFloatWav(dir.path / "looped.wav", makeSample(256, 40, 50), kSampleRate));
        REQUIRE(writeMonoFloatWav(dir.path / "reference.wav", makeSample(referenceFrames, 40, referenceFrames), kSampleRate));

        const auto looped = renderNote(dir.path / "looped.sfz",
            "<region> sample=looped.wav offset=40 loop_mode=loop_continuous loop_start=40 loop_end=49"
                + opcodes,
            kSampleRate, blockSize, numOutputFrames);
        const auto reference = renderNote(dir.path / "reference.sfz",
            "<region> sample=reference.wav offset=40 loop_mode=no_loop" + opcodes,
            kSampleRate, blockSize, numOutputFrames);
        requireEqual(looped, reference, firstFrame, numOutputFrames, 1e-5f);
    }

    SECTION("Loop in the middle of the sample, with crossfade")
    {
        // The crossfade blends in the 40 frames before the loop start, which
        // hold the same sine: the faded signal is the sine itself.
        REQUIRE(writeMonoFloatWav(dir.path / "looped.wav", makeSample(256, 0, 120), kSampleRate));
        REQUIRE(writeMonoFloatWav(dir.path / "reference.wav", makeSample(referenceFrames, 0, referenceFrames), kSampleRate));

        const auto looped = renderNote(dir.path / "looped.sfz",
            "<region> sample=looped.wav loop_mode=loop_continuous loop_start=80 loop_end=119"
            " loop_crossfade=0.001"
                + opcodes,
            kSampleRate, blockSize, numOutputFrames);
        const auto reference = renderNote(dir.path / "reference.sfz",
            "<region> sample=reference.wav loop_mode=no_loop" + opcodes,
            kSampleRate, blockSize, numOutputFrames);
        requireEqual(looped, reference, 0, numOutputFrames, 1e-4f);
    }

    SECTION("Playing on past the loop once the loop count is reached")
    {
        // After the last restart the voice plays through the loop end into
        // the rest of the sample: taps behind it still come from the loop.
        constexpr int loopCount = 6;
        constexpr int sineEnd = 240;
        REQUIRE(writeMonoFloatWav(dir.path / "looped.wav", makeSample(256, 40, sineEnd), kSampleRate));
        REQUIRE(writeMonoFloatWav(dir.path / "reference.wav", makeSample(referenceFrames, 40, referenceFrames), kSampleRate));

        const auto looped = renderNote(dir.path / "looped.sfz",
            "<region> sample=looped.wav offset=40 loop_mode=loop_continuous loop_start=40 loop_end=49"
            " loop_crossfade=0 loop_count="
                + std::to_string(loopCount) + opcodes,
            kSampleRate, blockSize, numOutputFrames);
        const auto reference = renderNote(dir.path / "reference.sfz",
            "<region> sample=reference.wav offset=40 loop_mode=no_loop" + opcodes,
            kSampleRate, blockSize, numOutputFrames);

        // Compare until the interpolator reaches the junk after the sine
        const int sourceFrames = loopCount * kPeriod + (sineEnd - 40) - 36;
        requireEqual(looped, reference, firstFrame, static_cast<size_t>(sourceFrames / pitchRatio(tune)) - 1, 1e-5f);
    }
}

TEST_CASE("[Loop seam] Reads across the seam after billions of loop restarts")
{
    // A 1-frame loop played at the maximum rate restarts about 2^24 times per
    // block, so the restart count passes 2^32 within 300 blocks. It saturates
    // instead of wrapping around, which could land on 0 and make the voice
    // read the frame before the loop again as if it never wrapped.
    TempDir dir { "sfizz_loop_seam" };
    auto frames = makeSample(64, 0, 0);
    frames[10] = 0.5f;
    REQUIRE(writeMonoFloatWav(dir.path / "looped.wav", frames, kSampleRate));
    constexpr int blockSize = 1024;
    constexpr int numBlocks = 300;
    sfz::Synth synth;
    synth.setSampleRate(kSampleRate);
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(dir.path / "looped.sfz",
        "<region> sample=looped.wav loop_mode=loop_continuous loop_start=10 loop_end=10"
        " sample_quality=2 pitch_keycenter=0 pitch_keytrack=1200 transpose=127"
        " amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100"));
    synth.noteOn(0, 60, 127);
    const auto output = renderLeftChannel(synth, numBlocks * blockSize);

    // Past the first block, the voice plays the looped frame and nothing else
    const float expected = output[blockSize];
    REQUIRE(expected != 0.0f);
    for (int i = blockSize; i < numBlocks * blockSize; ++i) {
        INFO("frame " << i);
        REQUIRE(output[i] == Approx(expected).margin(1e-6f));
    }

    REQUIRE(synth.getNumActiveVoices() == 1);
    REQUIRE(synth.getVoiceView(0)->getLoopRestarts() == std::numeric_limits<uint32_t>::max());
}
