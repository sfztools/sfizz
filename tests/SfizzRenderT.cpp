// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Catch.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>
#if !defined(_WIN32)
#include <sys/wait.h>
#endif

namespace fs = std::filesystem;

#ifndef SFIZZ_RENDER_BIN
#define SFIZZ_RENDER_BIN "sfizz_render"
#endif

namespace {

int runCommand(const std::string& command)
{
    int rc = std::system(command.c_str());
#if !defined(_WIN32)
    if (rc != -1 && WIFEXITED(rc))
        rc = WEXITSTATUS(rc);
#endif
    return rc;
}

int runRender(const std::string& args)
{
    return runCommand("\"" SFIZZ_RENDER_BIN "\" " + args);
}

void appendVlq(std::vector<uint8_t>& out, uint32_t value)
{
    uint8_t buffer[5];
    int count = 0;
    buffer[count++] = value & 0x7F;
    value >>= 7;
    while (value != 0) {
        buffer[count++] = 0x80 | (value & 0x7F);
        value >>= 7;
    }
    while (count > 0)
        out.push_back(buffer[--count]);
}

void appendBytes(std::vector<uint8_t>& out, std::initializer_list<uint8_t> bytes)
{
    out.insert(out.end(), bytes.begin(), bytes.end());
}

void writeMidiFile(const fs::path& path, const std::vector<std::pair<uint32_t, std::vector<uint8_t>>>& events)
{
    std::vector<uint8_t> track;
    for (const auto& event : events) {
        appendVlq(track, event.first);
        track.insert(track.end(), event.second.begin(), event.second.end());
    }
    std::vector<uint8_t> file {
        'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1, 0x01, 0xE0,
        'M', 'T', 'r', 'k',
        static_cast<uint8_t>(track.size() >> 24), static_cast<uint8_t>(track.size() >> 16),
        static_cast<uint8_t>(track.size() >> 8), static_cast<uint8_t>(track.size()),
    };
    file.insert(file.end(), track.begin(), track.end());
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(file.data()), file.size());
}

void writeWavSample(const fs::path& path, double frequency, uint32_t sampleRate, double seconds)
{
    const uint32_t numFrames = static_cast<uint32_t>(sampleRate * seconds);
    std::vector<uint8_t> pcm;
    pcm.reserve(numFrames * 2);
    for (uint32_t i = 0; i < numFrames; ++i) {
        double t = static_cast<double>(i) / sampleRate;
        int16_t sample = static_cast<int16_t>(12000.0 * std::sin(2.0 * 3.14159265358979 * frequency * t));
        pcm.push_back(static_cast<uint8_t>(sample & 0xFF));
        pcm.push_back(static_cast<uint8_t>(sample >> 8));
    }
    std::ofstream stream(path, std::ios::binary);
    auto writeU32 = [&](uint32_t v) {
        char b[4] = { static_cast<char>(v & 0xFF), static_cast<char>((v >> 8) & 0xFF),
                      static_cast<char>((v >> 16) & 0xFF), static_cast<char>((v >> 24) & 0xFF) };
        stream.write(b, 4);
    };
    auto writeU16 = [&](uint16_t v) {
        char b[2] = { static_cast<char>(v & 0xFF), static_cast<char>((v >> 8) & 0xFF) };
        stream.write(b, 2);
    };
    stream.write("RIFF", 4);
    writeU32(36 + pcm.size());
    stream.write("WAVEfmt ", 8);
    writeU32(16);
    writeU16(1);
    writeU16(1);
    writeU32(sampleRate);
    writeU32(sampleRate * 2);
    writeU16(2);
    writeU16(16);
    stream.write("data", 4);
    writeU32(pcm.size());
    stream.write(reinterpret_cast<const char*>(pcm.data()), pcm.size());
}

void writeSfzFile(const fs::path& path, const std::string& sample, int lokey, int hikey)
{
    std::ofstream stream(path);
    stream << "<region> sample=" << sample << " lokey=" << lokey << " hikey=" << hikey
           << " lovel=0 hivel=127\n";
}

struct WavInfo {
    bool valid { false };
    uint64_t frames { 0 };
    int peak { 0 };
};

WavInfo inspectWav(const fs::path& path)
{
    WavInfo info;
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
        return info;
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    if (data.size() < 12 || std::memcmp(data.data(), "RIFF", 4) != 0 || std::memcmp(data.data() + 8, "WAVE", 4) != 0)
        return info;
    size_t pos = 12;
    while (pos + 8 <= data.size()) {
        uint32_t chunkSize = static_cast<uint32_t>(data[pos + 4]) | (data[pos + 5] << 8)
            | (data[pos + 6] << 16) | (static_cast<uint32_t>(data[pos + 7]) << 24);
        if (std::memcmp(data.data() + pos, "data", 4) == 0 && pos + 8 + chunkSize <= data.size()) {
            info.valid = true;
            info.frames = chunkSize / 4;
            for (uint32_t i = 0; i + 1 < chunkSize; i += 2) {
                int16_t sample = static_cast<int16_t>(data[pos + 8 + i] | (data[pos + 9 + i] << 8));
                info.peak = std::max(info.peak, std::abs(sample));
            }
            break;
        }
        pos += 8 + chunkSize + (chunkSize & 1);
    }
    return info;
}

struct TempDir {
    fs::path path;
    TempDir()
    {
        path = fs::temp_directory_path()
            / ("sfizz_render_e2e_" + std::to_string(
                   std::chrono::steady_clock::now().time_since_epoch().count()));
        fs::create_directories(path);
    }
    ~TempDir()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    std::string str(const fs::path& p) const { return p.string(); }
};

std::string quote(const fs::path& p)
{
    return "\"" + p.string() + "\"";
}

} // namespace

TEST_CASE("[sfizz_render] help and required arguments", "[sfizz_render]")
{
    TempDir dir;
    REQUIRE(runRender("--help") == 0);
    REQUIRE(runRender("") != 0);
    REQUIRE(runRender("--sfz " + quote(dir.path / "x.sfz") + " --wav " + quote(dir.path / "x.wav")) != 0);
}

TEST_CASE("[sfizz_render] renders program change and notes on several channels", "[sfizz_render]")
{
    TempDir dir;
    writeWavSample(dir.path / "tone.wav", 440.0, 8000, 0.25);
    writeSfzFile(dir.path / "main.sfz", "tone.wav", 0, 127);
    writeMidiFile(dir.path / "in.mid", {
        { 0, { 0xC0, 5 } },
        { 0, { 0x90, 60, 100 } },
        { 0, { 0x99, 36, 100 } },
        { 0, { 0x9F, 72, 100 } },
        { 240, { 0x80, 60, 0 } },
        { 0, { 0x89, 36, 0 } },
        { 0, { 0x8F, 72, 0 } },
        { 0, { 0xFF, 0x2F, 0 } },
    });

    const auto wav = dir.path / "out.wav";
    const int rc = runRender("--sfz " + quote(dir.path / "main.sfz") + " --midi " + quote(dir.path / "in.mid")
        + " --wav " + quote(wav) + " -s 8000");
    REQUIRE(rc == 0);
    const auto info = inspectWav(wav);
    REQUIRE(info.valid);
    REQUIRE(info.frames > 0);
    REQUIRE(info.peak > 1000);
}

TEST_CASE("[sfizz_render] routes a channel to its own SFZ file", "[sfizz_render]")
{
    TempDir dir;
    writeWavSample(dir.path / "tone.wav", 440.0, 8000, 0.25);
    writeWavSample(dir.path / "perc.wav", 220.0, 8000, 0.25);
    writeSfzFile(dir.path / "main.sfz", "tone.wav", 61, 127);
    writeSfzFile(dir.path / "perc.sfz", "perc.wav", 0, 127);
    writeMidiFile(dir.path / "in.mid", {
        { 0, { 0x99, 36, 100 } },
        { 240, { 0x89, 36, 0 } },
        { 0, { 0xFF, 0x2F, 0 } },
    });

    const std::string base = "--sfz " + quote(dir.path / "main.sfz") + " --midi " + quote(dir.path / "in.mid") + " -s 8000";

    SECTION("note on channel 10 is silent without a mapping") {
        const auto wav = dir.path / "plain.wav";
        REQUIRE(runRender(base + " --wav " + quote(wav)) == 0);
        const auto info = inspectWav(wav);
        REQUIRE(info.valid);
        REQUIRE(info.peak < 10);
    }
    SECTION("--channel-sfz 10 renders the percussion file") {
        const auto wav = dir.path / "mapped.wav";
        REQUIRE(runRender(base + " --channel-sfz 10=" + quote(dir.path / "perc.sfz") + " --wav " + quote(wav)) == 0);
        const auto info = inspectWav(wav);
        REQUIRE(info.valid);
        REQUIRE(info.peak > 1000);
    }
    SECTION("--percussion-sfz is equivalent to --channel-sfz 10") {
        const auto wav = dir.path / "perc.wav.out.wav";
        REQUIRE(runRender(base + " --percussion-sfz " + quote(dir.path / "perc.sfz") + " --wav " + quote(wav)) == 0);
        const auto info = inspectWav(wav);
        REQUIRE(info.valid);
        REQUIRE(info.peak > 1000);
    }
}

TEST_CASE("[sfizz_render] rejects invalid channel mappings", "[sfizz_render]")
{
    TempDir dir;
    writeWavSample(dir.path / "tone.wav", 440.0, 8000, 0.25);
    writeSfzFile(dir.path / "main.sfz", "tone.wav", 0, 127);
    writeSfzFile(dir.path / "perc.sfz", "tone.wav", 0, 127);
    writeMidiFile(dir.path / "in.mid", {
        { 0, { 0x90, 60, 100 } },
        { 240, { 0x80, 60, 0 } },
        { 0, { 0xFF, 0x2F, 0 } },
    });
    const std::string base = "--sfz " + quote(dir.path / "main.sfz") + " --midi " + quote(dir.path / "in.mid")
        + " --wav " + quote(dir.path / "out.wav") + " -s 8000";

    REQUIRE(runRender(base + " --channel-sfz 17=" + quote(dir.path / "perc.sfz")) != 0);
    REQUIRE(runRender(base + " --channel-sfz 0=" + quote(dir.path / "perc.sfz")) != 0);
    REQUIRE(runRender(base + " --channel-sfz x=" + quote(dir.path / "perc.sfz")) != 0);
    REQUIRE(runRender(base + " --channel-sfz " + quote(dir.path / "perc.sfz")) != 0);
    REQUIRE(runRender(base + " --channel-sfz 10=" + quote(dir.path / "missing.sfz")) != 0);
    REQUIRE(runRender(base + " --channel-sfz 10=" + quote(dir.path / "perc.sfz")
        + " --percussion-sfz " + quote(dir.path / "perc.sfz")) != 0);
    REQUIRE(runRender(base + " --percussion-sfz " + quote(dir.path / "missing.sfz")) != 0);
}

TEST_CASE("[sfizz_render] writes a callback log", "[sfizz_render]")
{
    TempDir dir;
    writeWavSample(dir.path / "tone.wav", 440.0, 8000, 0.25);
    writeSfzFile(dir.path / "main.sfz", "tone.wav", 0, 127);
    writeMidiFile(dir.path / "in.mid", {
        { 0, { 0x90, 60, 100 } },
        { 240, { 0x80, 60, 0 } },
        { 0, { 0xFF, 0x2F, 0 } },
    });
    const auto log = dir.path / "render.log";
    const int rc = runRender("--sfz " + quote(dir.path / "main.sfz") + " --midi " + quote(dir.path / "in.mid")
        + " --wav " + quote(dir.path / "out.wav") + " --log " + quote(log) + " -s 8000");
    REQUIRE(rc == 0);
    std::ifstream stream(log);
    REQUIRE(stream.good());
    std::string header;
    std::getline(stream, header);
    REQUIRE(header == "Dispatch,RenderMethod,Data,Amplitude,Filters,Panning,Effects,NumVoices,NumSamples");
}
