// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "TestHelpers.h"
#include "sfizz/Wavetables.h"
#include "sfizz/FileMetadata.h"
#include "sfizz/FileSource.h"
#include "sfizz/MathHelpers.h"
#include "Catch.h"
#include <catch2/generators/catch_generators.hpp>
#include <iostream>
#include <fstream>
#include <algorithm>
#include <cmath>

TEST_CASE("[Wavetables] Frequency ranges")
{
    int cur_index = std::numeric_limits<int>::min();
    int min_index = std::numeric_limits<int>::max();
    int max_index = std::numeric_limits<int>::min();

    for (int note = 0; note < 128; ++note) {
        double f = midiNoteFrequency(note);

        float fractionalIndex = sfz::MipmapRange::getExactIndexForFrequency(f);
        int index = static_cast<int>(fractionalIndex);

        REQUIRE(index >= 0);
        REQUIRE(static_cast<unsigned>(index) < sfz::MipmapRange::N);

        float lerpFractionalIndex = sfz::MipmapRange::getIndexForFrequency(f);
        int lerpIndex = static_cast<int>(lerpFractionalIndex);

        // approximation should be equal or off by 1 table in worst cases
        bool lerpIndexValid = (lerpIndex - index) == 0 || (lerpIndex - index) == -1;
        REQUIRE(lerpIndexValid);

        REQUIRE(index >= cur_index);
        cur_index = index;

        min_index = std::min(min_index, index);
        max_index = std::max(max_index, index);

        sfz::MipmapRange range = sfz::MipmapRange::getRangeForIndex(index);
        REQUIRE((f >= range.minFrequency || index == 0));
        REQUIRE((f <= range.maxFrequency || index == sfz::MipmapRange::N - 1));
    }

    // check ranges to be decently adjusted to the MIDI frequency range
    REQUIRE(min_index == 0);
    REQUIRE(max_index == sfz::MipmapRange::N - 1);
}

TEST_CASE("[Wavetables] Wavetable sound files: Surge")
{
    sfz::FileMetadataReader reader { testFile("wavetables/surge.wav") };
    sfz::WavetableInfo wt;

    REQUIRE(reader.open());
    REQUIRE(reader.extractWavetableInfo(wt));

    REQUIRE(wt.tableSize == 256);
}

TEST_CASE("[Wavetables] Wavetable sound files: Clm")
{
    sfz::FileMetadataReader reader { testFile("wavetables/clm.wav") };
    sfz::WavetableInfo wt;

    REQUIRE(reader.open());
    REQUIRE(reader.extractWavetableInfo(wt));

    REQUIRE(wt.tableSize == 256);
}

TEST_CASE("[Wavetables] Non-wavetable sound files")
{
    sfz::FileMetadataReader reader { testFile("snare.wav") };
    sfz::WavetableInfo wt;

    REQUIRE(reader.open());
    REQUIRE(!reader.extractWavetableInfo(wt));
}

std::vector<char> readWholeFile(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    std::streamsize size = file.tellg();
    file.seekg(0, std::ios::beg);

    std::vector<char> buffer(size);
    if (!file.read(buffer.data(), size))
        buffer.clear();

    return buffer;

}

TEST_CASE("[Wavetables] Wavetable sound files: Surge, from memory")
{
    auto file = readWholeFile(testFile("wavetables/surge.wav"));
    const auto memoryFile = sfz::openMemory(file.data(), file.size());
    sfz::FileMetadataReader reader { *memoryFile };
    sfz::WavetableInfo wt;

    REQUIRE(reader.open());
    REQUIRE(reader.extractWavetableInfo(wt));

    REQUIRE(wt.tableSize == 256);
}

TEST_CASE("[Wavetables] Wavetable sound files: Clm, from memory")
{
    auto file = readWholeFile(testFile("wavetables/clm.wav"));
    const auto memoryFile = sfz::openMemory(file.data(), file.size());
    sfz::FileMetadataReader reader { *memoryFile };
    sfz::WavetableInfo wt;

    REQUIRE(reader.open());
    REQUIRE(reader.extractWavetableInfo(wt));

    REQUIRE(wt.tableSize == 256);
}

TEST_CASE("[Wavetables] AIFF loop with unnamed markers")
{
    const char data[] =
        "FORM\0\0\0\x3a" "AIFF"
        "INST\0\0\0\x14"
        "\x3c\0\0\x7f\x01\x7f\0\0" // key, detune, key and velocity ranges, gain
        "\0\1\0\1\0\2" // sustain loop: forward, from marker 1 to 2
        "\0\0\0\0\0\0" // no release loop
        "MARK\0\0\0\x12"
        "\0\2" // 2 markers: ID, position, empty name with its padding
        "\0\1\0\0\0\x0a\0\0"
        "\0\2\0\0\0\x14\0\0";
    const std::string file(data, sizeof(data) - 1);

    auto checkLoop = [](sfz::MetadataReader& reader) {
        sfz::InstrumentInfo ins;
        REQUIRE(reader.open());
        REQUIRE(reader.extractInstrument(ins));
        REQUIRE(ins.loop_count == 1);
        REQUIRE(ins.loops[0].mode == sfz::LoopForward);
        REQUIRE(ins.loops[0].start == 10);
        REQUIRE(ins.loops[0].end == 20);
    };

    SECTION("From memory")
    {
        const auto memoryFile = sfz::openMemory(file.data(), file.size());
        sfz::FileMetadataReader reader { *memoryFile };
        checkLoop(reader);
    }

    SECTION("From a file")
    {
        const fs::path path = fs::temp_directory_path() / "sfizz_unnamed_marker_test.aiff";
        std::ofstream(path, std::ios::binary) << file;
        {
            sfz::FileMetadataReader reader { path };
            checkLoop(reader);
        }
        fs::remove(path);
    }
}

TEST_CASE("[Wavetables] Non-wavetable sound files, from memory")
{
    auto file = readWholeFile(testFile("snare.wav"));
    const auto memoryFile = sfz::openMemory(file.data(), file.size());
    sfz::FileMetadataReader reader { *memoryFile };
    sfz::WavetableInfo wt;

    REQUIRE(reader.open());
    REQUIRE(!reader.extractWavetableInfo(wt));
}

TEST_CASE("[Wavetables] Chunk sizes which exceed the sound file")
{
    // With a `long` of 32 bits, 0xfffffff8 is -8, the size of a chunk header.
    // With its padding, 0xffffffff is 0 in 32 bits.
    const uint32_t chunkSize = GENERATE(0x7fffffffu, 0x80000000u, 0xfffffff8u, 0xffffffffu);
    const bool aiff = GENERATE(false, true);
    CAPTURE(chunkSize, aiff);

    std::string file = aiff ? "FORM....AIFF" : "RIFF....WAVE";
    file += "big ";
    for (int i = 0; i < 4; ++i)
        file += static_cast<char>(chunkSize >> (8 * (aiff ? 3 - i : i)));

    // Data of the chunk, which looks like another chunk
    file.append("fake\0\0\0\0", 8);

    SECTION("From memory")
    {
        const auto memoryFile = sfz::openMemory(file.data(), file.size());
        sfz::FileMetadataReader reader { *memoryFile };
        REQUIRE(reader.open());
        REQUIRE(reader.riffChunkCount() == 1);
        REQUIRE(reader.riffChunk(0)->length == chunkSize);
    }

    SECTION("From a file")
    {
        const fs::path path = fs::temp_directory_path() / "sfizz_chunk_size_test.wav";
        std::ofstream(path, std::ios::binary) << file;
        {
            sfz::FileMetadataReader reader { path };
            CHECK(reader.open());
            CHECK(reader.riffChunkCount() == 1);
        }
        fs::remove(path);
    }
}

TEST_CASE("[Wavetables] Oscillator stability at extreme frequencies")
{
    sfz::WavetableOscillator osc;
    osc.init(48000.0);
    osc.setWavetable(sfz::WavetablePool::getWaveSaw());

    const float inf = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    std::array<float, 16> freqs {
        440.0f, 1e6f, 1e12f, 1e20f, 1e38f, inf, -inf, nan,
        -1e12f, -1e-6f, 0.0f, 24000.0f, 1e15f, -1e15f, 1e9f, 440.0f
    };
    std::array<float, 16> detunes;
    detunes.fill(1.0f);
    std::array<float, 16> out {};

    for (int quality = 0; quality <= 3; ++quality) {
        osc.clear();
        osc.setQuality(quality);
        osc.processModulated(freqs.data(), detunes.data(), out.data(), out.size());
        for (float v : out)
            REQUIRE(std::isfinite(v));

        osc.clear();
        osc.process(inf, 1.0f, out.data(), out.size());
        for (float v : out)
            REQUIRE(std::isfinite(v));

        osc.clear();
        osc.process(nan, 1.0f, out.data(), out.size());
        for (float v : out)
            REQUIRE(std::isfinite(v));

        osc.clear();
        osc.process(1e20f, 1.0f, out.data(), out.size());
        for (float v : out)
            REQUIRE(std::isfinite(v));
    }
}
