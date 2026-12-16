// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// `hint_min_samplerate` opts into oversampling the sample playback, so that the
// frequencies which pitching a sample up pushes past the Nyquist frequency are
// filtered out instead of folding back into the audible range.

#include "sfizz/Synth.h"
#include "sfizz/SynthConfig.h"
#include "sfizz/Filesystem.h"
#include "TestHelpers.h"
#include "Catch.h"
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr int kSampleRate = 48000;

int oversampling(sfz::Synth& synth)
{
    return synth.getResources().getSynthConfig().oversampling;
}

// Write a mono 32-bit float WAV file at kSampleRate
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

// A looped sine at 15 kHz: 16 frames hold exactly 5 periods
std::vector<float> makeSine()
{
    std::vector<float> frames(4800);
    for (size_t i = 0; i < frames.size(); ++i)
        frames[i] = 0.5f * static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 15000.0 * i / kSampleRate));

    return frames;
}

// RMS of the left output once the voice settled
float renderRms(const fs::path& sfzPath, const std::string& sfz, int key)
{
    {
        fs::ofstream stream(sfzPath);
        stream << sfz;
    }
    constexpr int blockSize = 256;
    sfz::Synth synth;
    synth.setSampleRate(kSampleRate);
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzFile(sfzPath));
    synth.noteOn(0, key, 127);

    sfz::AudioBuffer<float> buffer { 2, blockSize };
    for (int i = 0; i < 4; ++i)
        synth.renderBlock(buffer);

    double sum = 0.0;
    for (float x : buffer.getConstSpan(0))
        sum += double(x) * double(x);

    return static_cast<float>(std::sqrt(sum / blockSize));
}

} // namespace

TEST_CASE("[Min sample rate] No oversampling unless the file asks for it")
{
    sfz::Synth synth;
    synth.setSampleRate(44100);
    synth.loadSfzString(testFile("min_samplerate.sfz"), R"(
        <region> sample=*sine
    )");
    REQUIRE(oversampling(synth) == 1);
}

TEST_CASE("[Min sample rate] The factor is the smallest power of 2 reaching the hint")
{
    sfz::Synth synth;
    synth.setSampleRate(44100);
    synth.loadSfzString(testFile("min_samplerate.sfz"), R"(
        <control> hint_min_samplerate=96000
        <region> sample=*sine
    )");
    REQUIRE(oversampling(synth) == 4);

    synth.setSampleRate(48000);
    REQUIRE(oversampling(synth) == 2);

    synth.setSampleRate(96000);
    REQUIRE(oversampling(synth) == 1);

    synth.setSampleRate(8000);
    REQUIRE(oversampling(synth) == 8); // capped

    // Loading a file without the hint stops oversampling
    synth.loadSfzString(testFile("min_samplerate.sfz"), R"(
        <region> sample=*sine
    )");
    REQUIRE(oversampling(synth) == 1);
}

TEST_CASE("[Min sample rate] Oversampling filters out what pitching up folds back")
{
    TempDir dir { "sfizz_min_samplerate" };
    writeWav(dir.path / "sine.wav", makeSine());
    const std::string region = R"(
        <region> sample=sine.wav pitch_keycenter=60 loop_mode=loop_continuous
            loop_start=0 loop_end=4799 amp_veltrack=0 sample_quality=10
    )";
    const std::string hint = "<control> hint_min_samplerate=96000\n";

    // At the key center, the 15 kHz sine plays alike
    const float plain = renderRms(dir.path / "plain.sfz", region, 60);
    const float oversampled = renderRms(dir.path / "oversampled.sfz", hint + region, 60);
    REQUIRE(plain > 0.1f);
    REQUIRE(oversampled == Approx(plain).epsilon(0.05));

    // An octave up, the sine goes to 30 kHz, which folds back to 18 kHz unless
    // the playback is oversampled
    const float plainUp = renderRms(dir.path / "plain.sfz", region, 72);
    const float oversampledUp = renderRms(dir.path / "oversampled.sfz", hint + region, 72);
    REQUIRE(plainUp > 0.1f);
    REQUIRE(oversampledUp < 0.01f * plainUp);
}
