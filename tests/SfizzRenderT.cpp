// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Catch.h"
#include <st_audiofile_libs.h>
#include <fmidi/fmidi.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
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
#if defined(_WIN32)
    // cmd.exe /c strips the outer quotes of a command that starts with one;
    // wrap the whole command in an extra pair of quotes to keep them intact.
    int rc = std::system(("\"" + command + "\"").c_str());
#else
    int rc = std::system(command.c_str());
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

// Minimal SMF fixture writer; fmidi only exposes reading and serialization of
// existing files, not construction.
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

void requireMidiMessages(const fs::path& path, const std::vector<std::vector<uint8_t>>& expected)
{
    fmidi_smf_u smf { fmidi_smf_file_read(path.string().c_str()) };
    REQUIRE(smf);
    const auto* info = fmidi_smf_get_info(smf.get());
    REQUIRE(info);
    REQUIRE(info->track_count == 1);
    std::vector<std::vector<uint8_t>> messages;
    fmidi_track_iter_t it;
    fmidi_smf_track_begin(&it, 0);
    while (const fmidi_event_t* evt = fmidi_smf_track_next(smf.get(), &it)) {
        if (evt->type == fmidi_event_message)
            messages.emplace_back(evt->data, evt->data + evt->datalen);
    }
    REQUIRE(messages == expected);
}

void writeWavSample(const fs::path& path, double frequency, uint32_t sampleRate, double seconds)
{
    const drwav_uint64 numFrames = static_cast<drwav_uint64>(sampleRate * seconds);
    std::vector<drwav_int16> pcm(numFrames);
    for (drwav_uint64 i = 0; i < numFrames; ++i) {
        double t = static_cast<double>(i) / sampleRate;
        pcm[i] = static_cast<drwav_int16>(12000.0 * std::sin(2.0 * 3.14159265358979 * frequency * t));
    }
    drwav_data_format format {};
    format.container = drwav_container_riff;
    format.format = DR_WAVE_FORMAT_PCM;
    format.channels = 1;
    format.sampleRate = sampleRate;
    format.bitsPerSample = 16;
    drwav wav;
#if !defined(_WIN32)
    REQUIRE(drwav_init_file_write(&wav, path.string().c_str(), &format, nullptr));
#else
    REQUIRE(drwav_init_file_write_w(&wav, path.c_str(), &format, nullptr));
#endif
    drwav_write_pcm_frames(&wav, numFrames, pcm.data());
    drwav_uninit(&wav);
}

void writeSfzFile(const fs::path& path, const std::string& sample, int lokey, int hikey)
{
    std::ofstream stream(path);
    stream << "<region> sample=" << sample << " lokey=" << lokey << " hikey=" << hikey
           << " lovel=0 hivel=127\n";
}

struct WavInfo {
    bool valid { false };
    unsigned channels { 0 };
    uint64_t frames { 0 };
    int peak { 0 };
};

WavInfo inspectWav(const fs::path& path)
{
    WavInfo info;
    unsigned int channels = 0;
    unsigned int sampleRate = 0;
    drwav_uint64 frames = 0;
    drwav_int16* samples = drwav_open_file_and_read_pcm_frames_s16(
        path.string().c_str(), &channels, &sampleRate, &frames, nullptr);
    if (!samples)
        return info;
    info.valid = true;
    info.channels = channels;
    info.frames = frames;
    for (drwav_uint64 i = 0; i < frames * channels; ++i)
        info.peak = std::max(info.peak, std::abs(static_cast<int>(samples[i])));
    drwav_free(samples, nullptr);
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
    const std::vector<std::pair<uint32_t, std::vector<uint8_t>>> events {
        { 0, { 0xC0, 5 } },
        { 0, { 0x90, 60, 100 } },
        { 0, { 0x99, 36, 100 } },
        { 0, { 0x9F, 72, 100 } },
        { 240, { 0x80, 60, 0 } },
        { 0, { 0x89, 36, 0 } },
        { 0, { 0x8F, 72, 0 } },
        { 0, { 0xFF, 0x2F, 0 } },
    };
    writeMidiFile(dir.path / "in.mid", events);
    requireMidiMessages(dir.path / "in.mid", {
        { 0xC0, 5 }, { 0x90, 60, 100 }, { 0x99, 36, 100 }, { 0x9F, 72, 100 },
        { 0x80, 60, 0 }, { 0x89, 36, 0 }, { 0x8F, 72, 0 },
    });

    const auto wav = dir.path / "out.wav";
    const int rc = runRender("--sfz " + quote(dir.path / "main.sfz") + " --midi " + quote(dir.path / "in.mid")
        + " --wav " + quote(wav) + " -s 8000");
    REQUIRE(rc == 0);
    const auto info = inspectWav(wav);
    REQUIRE(info.valid);
    REQUIRE(info.channels == 2);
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
    requireMidiMessages(dir.path / "in.mid", {
        { 0x99, 36, 100 }, { 0x89, 36, 0 },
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
        const auto wav = dir.path / "percussion.wav";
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
