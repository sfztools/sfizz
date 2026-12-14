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
#include "Catch.h"
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace {

constexpr int kSampleRate = 44100;
constexpr int kPeriod = 10;

struct TempDir {
    fs::path path;
    TempDir()
    {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() / ("sfizz_loop_seam_" + std::to_string(stamp));
        fs::create_directories(path);
    }
    ~TempDir()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

// Write a mono 32-bit float WAV file. This does not use an audio library, as
// the one sfizz reads with may not write (libsndfile builds have no dr_wav).
void writeWav(const fs::path& path, const std::vector<float>& frames)
{
    std::string bytes;
    const auto put32 = [&bytes](uint32_t value) {
        for (int i = 0; i < 4; ++i)
            bytes.push_back(static_cast<char>((value >> (8 * i)) & 0xff));
    };
    const auto put16 = [&bytes](uint16_t value) {
        bytes.push_back(static_cast<char>(value & 0xff));
        bytes.push_back(static_cast<char>(value >> 8));
    };

    const auto numFrames = static_cast<uint32_t>(frames.size());
    const uint32_t dataSize = numFrames * 4;
    bytes += "RIFF";
    put32(4 + (8 + 16) + (8 + 4) + (8 + dataSize));
    bytes += "WAVE";
    bytes += "fmt ";
    put32(16);
    put16(3); // IEEE float
    put16(1); // channels
    put32(kSampleRate);
    put32(kSampleRate * 4); // bytes per second
    put16(4); // bytes per frame
    put16(32); // bits per sample
    bytes += "fact";
    put32(4);
    put32(numFrames);
    bytes += "data";
    put32(dataSize);
    for (float frame : frames) {
        uint32_t value;
        std::memcpy(&value, &frame, 4);
        put32(value);
    }

    fs::ofstream stream(path, std::ios::binary);
    stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    REQUIRE(stream.good());
}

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

std::vector<float> render(const fs::path& sfzPath, const std::string& sfz, int numFrames, int blockSize)
{
    {
        fs::ofstream stream(sfzPath);
        stream << sfz;
    }
    sfz::Synth synth;
    synth.setSampleRate(kSampleRate);
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzFile(sfzPath));
    synth.noteOn(0, 60, 127);

    std::vector<float> output;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(blockSize) };
    while (static_cast<int>(output.size()) < numFrames) {
        synth.renderBlock(buffer);
        const auto left = buffer.getConstSpan(0);
        output.insert(output.end(), left.begin(), left.end());
    }
    output.resize(numFrames);
    return output;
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

    TempDir dir;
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
        writeWav(dir.path / "looped.wav", makeSample(256, 0, kPeriod));
        writeWav(dir.path / "reference.wav", makeSample(referenceFrames, 0, referenceFrames));

        const auto looped = render(dir.path / "looped.sfz",
            "<region> sample=looped.wav loop_mode=loop_continuous loop_start=0 loop_end=9" + opcodes,
            numOutputFrames, blockSize);
        const auto reference = render(dir.path / "reference.sfz",
            "<region> sample=reference.wav offset=40 loop_mode=no_loop" + opcodes,
            numOutputFrames, blockSize);
        requireEqual(looped, reference, firstFrame, numOutputFrames, 1e-5f);
    }

    SECTION("Loop in the middle of the sample, without crossfade")
    {
        // The case of issue #1091, with no crossfade by default. After the
        // first pass, reading the junk before the loop is a bug.
        writeWav(dir.path / "looped.wav", makeSample(256, 40, 50));
        writeWav(dir.path / "reference.wav", makeSample(referenceFrames, 40, referenceFrames));

        const auto looped = render(dir.path / "looped.sfz",
            "<region> sample=looped.wav offset=40 loop_mode=loop_continuous loop_start=40 loop_end=49"
                + opcodes,
            numOutputFrames, blockSize);
        const auto reference = render(dir.path / "reference.sfz",
            "<region> sample=reference.wav offset=40 loop_mode=no_loop" + opcodes,
            numOutputFrames, blockSize);
        requireEqual(looped, reference, firstFrame, numOutputFrames, 1e-5f);
    }

    SECTION("Loop in the middle of the sample, with crossfade")
    {
        // The crossfade blends in the 40 frames before the loop start, which
        // hold the same sine: the faded signal is the sine itself.
        writeWav(dir.path / "looped.wav", makeSample(256, 0, 120));
        writeWav(dir.path / "reference.wav", makeSample(referenceFrames, 0, referenceFrames));

        const auto looped = render(dir.path / "looped.sfz",
            "<region> sample=looped.wav loop_mode=loop_continuous loop_start=80 loop_end=119"
            " loop_crossfade=0.001"
                + opcodes,
            numOutputFrames, blockSize);
        const auto reference = render(dir.path / "reference.sfz",
            "<region> sample=reference.wav loop_mode=no_loop" + opcodes,
            numOutputFrames, blockSize);
        requireEqual(looped, reference, 0, numOutputFrames, 1e-4f);
    }

    SECTION("Playing on past the loop once the loop count is reached")
    {
        // After the last restart the voice plays through the loop end into
        // the rest of the sample: taps behind it still come from the loop.
        constexpr int loopCount = 6;
        constexpr int sineEnd = 240;
        writeWav(dir.path / "looped.wav", makeSample(256, 40, sineEnd));
        writeWav(dir.path / "reference.wav", makeSample(referenceFrames, 40, referenceFrames));

        const auto looped = render(dir.path / "looped.sfz",
            "<region> sample=looped.wav offset=40 loop_mode=loop_continuous loop_start=40 loop_end=49"
            " loop_crossfade=0 loop_count="
                + std::to_string(loopCount) + opcodes,
            numOutputFrames, blockSize);
        const auto reference = render(dir.path / "reference.sfz",
            "<region> sample=reference.wav offset=40 loop_mode=no_loop" + opcodes,
            numOutputFrames, blockSize);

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
    TempDir dir;
    auto frames = makeSample(64, 0, 0);
    frames[10] = 0.5f;
    writeWav(dir.path / "looped.wav", frames);
    {
        fs::ofstream stream(dir.path / "looped.sfz");
        stream << "<region> sample=looped.wav loop_mode=loop_continuous loop_start=10 loop_end=10"
                  " sample_quality=2 pitch_keycenter=0 pitch_keytrack=1200 transpose=127"
                  " amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100";
    }

    constexpr int blockSize = 1024;
    sfz::Synth synth;
    synth.setSampleRate(kSampleRate);
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzFile(dir.path / "looped.sfz"));
    synth.noteOn(0, 60, 127);

    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(blockSize) };
    synth.renderBlock(buffer);
    float expected = 0.0f;
    for (int block = 1; block < 300; ++block) {
        synth.renderBlock(buffer);
        const auto left = buffer.getConstSpan(0);
        // Past the first block, the voice plays the looped frame and nothing else
        if (block == 1)
            expected = left[0];

        REQUIRE(expected != 0.0f);
        for (size_t i = 0; i < left.size(); ++i) {
            INFO("block " << block << " frame " << i);
            REQUIRE(left[i] == Approx(expected).margin(1e-6f));
        }
    }

    REQUIRE(synth.getNumActiveVoices() == 1);
    REQUIRE(synth.getVoiceView(0)->getLoopRestarts() == std::numeric_limits<uint32_t>::max());
}
