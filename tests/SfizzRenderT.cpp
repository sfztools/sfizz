// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "TestHelpers.h"
#include "Catch.h"
#include <st_audiofile_libs.h>
#include <absl/strings/str_cat.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <string>
#include <utility>
#include <vector>
#if !defined(_WIN32)
#include <sys/wait.h>
#endif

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

void writeSfzFile(const fs::path& path, const std::string& content)
{
    std::ofstream stream(path);
    stream << content;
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
#if !defined(_WIN32)
    drwav_int16* samples = drwav_open_file_and_read_pcm_frames_s16(
        path.c_str(), &channels, &sampleRate, &frames, nullptr);
#else
    drwav_int16* samples = drwav_open_file_and_read_pcm_frames_s16_w(
        path.c_str(), &channels, &sampleRate, &frames, nullptr);
#endif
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

struct FloatWavInfo {
    bool valid { false };
    unsigned channels { 0 };
    uint64_t frames { 0 };
    unsigned format { 0 };
    unsigned bitsPerSample { 0 };
    std::vector<float> samples;
};

FloatWavInfo inspectFloatWav(const fs::path& path)
{
    FloatWavInfo info;
    drwav wav;
#if !defined(_WIN32)
    const drwav_bool32 initialized = drwav_init_file(&wav, path.c_str(), nullptr);
#else
    const drwav_bool32 initialized = drwav_init_file_w(&wav, path.c_str(), nullptr);
#endif
    if (!initialized)
        return info;

    info.valid = true;
    info.channels = wav.channels;
    info.format = wav.translatedFormatTag;
    info.bitsPerSample = wav.bitsPerSample;
    const drwav_uint64 framesToRead = wav.totalPCMFrameCount;
    info.samples.resize(framesToRead * info.channels);
    info.frames = drwav_read_pcm_frames_f32(&wav, framesToRead, info.samples.data());
    info.samples.resize(info.frames * info.channels);
    drwav_uninit(&wav);
    return info;
}

std::string quote(const fs::path& p)
{
    return "\"" + p.string() + "\"";
}

} // namespace

TEST_CASE("[sfizz_render] help and required arguments", "[sfizz_render]")
{
    TempDir dir("sfizz_render_e2e");
    REQUIRE(runRender("--help") == 0);
    REQUIRE(runRender("") != 0);
    REQUIRE(runRender("--sfz " + quote(dir.path / "x.sfz") + " --wav " + quote(dir.path / "x.wav")) != 0);
}

TEST_CASE("[sfizz_render] renders program change and notes on several channels", "[sfizz_render]")
{
    TempDir dir("sfizz_render_e2e");
    // Region only responds to program 5 so the test verifies Program Change dispatch.
    writeSfzFile(dir.path / "main.sfz",
        "<region> sample=*sine loprog=5 hiprog=5 lokey=0 hikey=127 lovel=0 hivel=127\n");

    SECTION("program change selects matching loprog/hiprog region") {
        writeMidiFile(dir.path / "prog5.mid", {
            { 0, { 0xC0, 5 } },
            { 0, { 0x90, 60, 100 } },
            { 0, { 0x99, 36, 100 } },
            { 0, { 0x9F, 72, 100 } },
            { 240, { 0x80, 60, 0 } },
            { 0, { 0x89, 36, 0 } },
            { 0, { 0x8F, 72, 0 } },
            { 0, { 0xFF, 0x2F, 0 } },
        });
        const auto wav = dir.path / "out_prog5.wav";
        const int rc = runRender("--sfz " + quote(dir.path / "main.sfz") + " --midi " + quote(dir.path / "prog5.mid")
            + " --wav " + quote(wav) + " -s 8000");
        REQUIRE(rc == 0);
        const auto info = inspectWav(wav);
        REQUIRE(info.valid);
        REQUIRE(info.channels == 2);
        REQUIRE(info.frames > 0);
        REQUIRE(info.peak > 1000);
    }

    SECTION("non-matching program change stays silent") {
        writeMidiFile(dir.path / "prog2.mid", {
            { 0, { 0xC0, 2 } },
            { 0, { 0x90, 60, 100 } },
            { 240, { 0x80, 60, 0 } },
            { 0, { 0xFF, 0x2F, 0 } },
        });
        const auto wav = dir.path / "out_prog2.wav";
        const int rc = runRender("--sfz " + quote(dir.path / "main.sfz") + " --midi " + quote(dir.path / "prog2.mid")
            + " --wav " + quote(wav) + " -s 8000");
        REQUIRE(rc == 0);
        const auto info = inspectWav(wav);
        REQUIRE(info.valid);
        REQUIRE(info.peak < 10);
    }
}

TEST_CASE("[sfizz_render] writes digital silence as zero samples", "[sfizz_render]")
{
    TempDir dir("sfizz_render_e2e");
    writeSfzFile(dir.path / "main.sfz",
        "<region> sample=*sine loprog=5 hiprog=5 lokey=0 hikey=127 lovel=0 hivel=127\n");
    writeMidiFile(dir.path / "in.mid", {
        { 0, { 0xC0, 2 } },
        { 0, { 0x90, 60, 100 } },
        { 240, { 0x80, 60, 0 } },
        { 0, { 0xFF, 0x2F, 0 } },
    });
    const auto wav = dir.path / "silence.wav";
    const int rc = runRender("--sfz " + quote(dir.path / "main.sfz") + " --midi " + quote(dir.path / "in.mid")
        + " --wav " + quote(wav) + " -s 8000");
    REQUIRE(rc == 0);
    const auto info = inspectWav(wav);
    REQUIRE(info.valid);
    REQUIRE(info.frames > 0);
    REQUIRE(info.peak == 0);
}

TEST_CASE("[sfizz_render] writes float samples without 16-bit quantization", "[sfizz_render]")
{
    TempDir dir("sfizz_render_e2e");
    writeSfzFile(dir.path / "main.sfz",
        "<region> sample=*sine lokey=0 hikey=127 lovel=0 hivel=127 volume=-60 ampeg_attack=0.001\n");
    writeMidiFile(dir.path / "in.mid", {
        { 0, { 0x90, 60, 100 } },
        { 240, { 0x80, 60, 0 } },
        { 0, { 0xFF, 0x2F, 0 } },
    });
    const std::string base = "--sfz " + quote(dir.path / "main.sfz") + " --midi " + quote(dir.path / "in.mid")
        + " -s 8000 --use-eot";
    const auto pcmWav = dir.path / "pcm.wav";
    const auto floatWav = dir.path / "float.wav";
    REQUIRE(runRender(base + " --wav " + quote(pcmWav)) == 0);
    REQUIRE(runRender(base + " --wav " + quote(floatWav) + " --float") == 0);

    const auto pcm = inspectFloatWav(pcmWav);
    const auto floating = inspectFloatWav(floatWav);
    REQUIRE(pcm.valid);
    REQUIRE(floating.valid);
    REQUIRE(pcm.format == DR_WAVE_FORMAT_PCM);
    REQUIRE(pcm.bitsPerSample == 16);
    REQUIRE(floating.format == DR_WAVE_FORMAT_IEEE_FLOAT);
    REQUIRE(floating.bitsPerSample == 32);
    REQUIRE(pcm.channels == 2);
    REQUIRE(floating.channels == 2);
    REQUIRE(pcm.frames > 0);
    REQUIRE(pcm.samples.size() == floating.samples.size());

    bool hasUnquantizedSample = false;
    for (size_t i = 0; i < pcm.samples.size(); ++i) {
        if (pcm.samples[i] == 0.0f && std::abs(floating.samples[i]) < 1.0f / 32768.0f && floating.samples[i] != 0.0f) {
            hasUnquantizedSample = true;
            break;
        }
    }

    REQUIRE(hasUnquantizedSample);
}

TEST_CASE("[sfizz_render] routes a channel to its own SFZ file", "[sfizz_render]")
{
    TempDir dir("sfizz_render_e2e");
    writeSfzFile(dir.path / "main.sfz", "<region> sample=*sine lokey=61 hikey=127 lovel=0 hivel=127\n");
    writeSfzFile(dir.path / "perc.sfz", "<region> sample=*sine lokey=0 hikey=127 lovel=0 hivel=127\n");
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
        const auto wav = dir.path / "percussion.wav";
        REQUIRE(runRender(base + " --percussion-sfz " + quote(dir.path / "perc.sfz") + " --wav " + quote(wav)) == 0);
        const auto info = inspectWav(wav);
        REQUIRE(info.valid);
        REQUIRE(info.peak > 1000);
    }
}

TEST_CASE("[sfizz_render] rejects invalid channel mappings", "[sfizz_render]")
{
    TempDir dir("sfizz_render_e2e");
    writeSfzFile(dir.path / "main.sfz", "<region> sample=*sine lokey=0 hikey=127 lovel=0 hivel=127\n");
    writeSfzFile(dir.path / "perc.sfz", "<region> sample=*sine lokey=0 hikey=127 lovel=0 hivel=127\n");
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

TEST_CASE("[sfizz_render] enharmonic note names render like their canonical equivalent", "[sfizz_render]")
{
    TempDir dir("sfizz_render_e2e");

    struct NotePair {
        const char* enharmonic;
        const char* canonical;
        uint8_t note;
    };
    const NotePair pairs[] = {
        { "b#4", "c5", 72 },
        { "e#4", "f4", 65 },
        { "cb4", "b3", 59 },
        { "fb4", "e4", 64 },
    };

    for (const auto& pair : pairs) {
        CAPTURE(pair.enharmonic);
        writeSfzFile(dir.path / "enharmonic.sfz", absl::StrCat(
            "<region> sample=*sine lokey=", pair.enharmonic, " hikey=", pair.enharmonic,
            " pitch_keycenter=", pair.enharmonic, " lovel=0 hivel=127\n"));
        writeSfzFile(dir.path / "canonical.sfz", absl::StrCat(
            "<region> sample=*sine lokey=", pair.canonical, " hikey=", pair.canonical,
            " pitch_keycenter=", pair.canonical, " lovel=0 hivel=127\n"));
        writeMidiFile(dir.path / "in.mid", {
            { 0, { 0x90, pair.note, 100 } },
            { 240, { 0x80, pair.note, 0 } },
            { 0, { 0xFF, 0x2F, 0 } },
        });

        const auto enharmonicWav = dir.path / "enharmonic.wav";
        const auto canonicalWav = dir.path / "canonical.wav";
        REQUIRE(runRender("--sfz " + quote(dir.path / "enharmonic.sfz") + " --midi " + quote(dir.path / "in.mid")
            + " --wav " + quote(enharmonicWav) + " -s 8000 --float") == 0);
        REQUIRE(runRender("--sfz " + quote(dir.path / "canonical.sfz") + " --midi " + quote(dir.path / "in.mid")
            + " --wav " + quote(canonicalWav) + " -s 8000 --float") == 0);

        const auto enharmonic = inspectFloatWav(enharmonicWav);
        const auto canonical = inspectFloatWav(canonicalWav);
        REQUIRE(enharmonic.valid);
        REQUIRE(canonical.valid);
        REQUIRE(enharmonic.samples.size() == canonical.samples.size());
        REQUIRE(enharmonic.samples.size() > 0);

        float peak = 0.0f;
        for (size_t i = 0; i < enharmonic.samples.size(); ++i) {
            peak = std::max(peak, std::abs(enharmonic.samples[i]));
            REQUIRE(std::abs(enharmonic.samples[i] - canonical.samples[i]) < 1e-4f);
        }
        REQUIRE(peak > 0.1f);
    }
}

TEST_CASE("[sfizz_render] The seed fixes the random values", "[sfizz_render]")
{
    TempDir dir("sfizz_render_e2e");
    writeSfzFile(dir.path / "main.sfz", "<region> sample=*noise amp_random=12 lokey=0 hikey=127\n");
    writeMidiFile(dir.path / "in.mid", {
        { 0, { 0x90, 60, 100 } },
        { 240, { 0x80, 60, 0 } },
        { 0, { 0xFF, 0x2F, 0 } },
    });
    const auto render = [&](const std::string& args) {
        const auto wav = dir.path / "out.wav";
        REQUIRE(runRender("--sfz " + quote(dir.path / "main.sfz") + " --midi " + quote(dir.path / "in.mid")
            + " --wav " + quote(wav) + " -s 8000 --use-eot --float " + args) == 0);
        const auto info = inspectFloatWav(wav);
        REQUIRE(info.valid);
        REQUIRE(info.frames > 0);
        return info.samples;
    };

    const auto output = render("");
    REQUIRE(render("") == output);
    REQUIRE(render("--seed 0") == output);
    const auto other = render("--seed 7");
    REQUIRE(other != output);
    REQUIRE(render("--seed 7") == other);

    // A channel with its own synth does not play the noise of the others
    writeMidiFile(dir.path / "in.mid", {
        { 0, { 0x99, 60, 100 } },
        { 240, { 0x89, 60, 0 } },
        { 0, { 0xFF, 0x2F, 0 } },
    });
    REQUIRE(render("") == output);
    REQUIRE(render("--percussion-sfz " + quote(dir.path / "main.sfz")) != output);

    const std::string base = "--sfz " + quote(dir.path / "main.sfz") + " --midi " + quote(dir.path / "in.mid")
        + " --wav " + quote(dir.path / "out.wav");
    REQUIRE(runRender(base + " --seed -1") != 0);
    REQUIRE(runRender(base + " --seed 2147483648") != 0);
    REQUIRE(runRender(base + " --seed 2147483647 --percussion-sfz " + quote(dir.path / "main.sfz")) == 0);
}
