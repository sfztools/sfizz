// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "TestHelpers.h"
#include "sfizz/Synth.h"
#include "sfizz/Region.h"
#include "sfizz/Voice.h"
#include "sfizz/parser/Parser.h"
#include "sfizz/parser/ParserListener.h"
#include "sfizz/Filesystem.h"
#include "Catch.h"
#include <absl/strings/str_cat.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#ifndef SFIZZ_SFZ_TEST_SUITE_DIR
#define SFIZZ_SFZ_TEST_SUITE_DIR ""
#endif

namespace {

fs::path sfzSuiteDir()
{
    if (const char* envDir = std::getenv("SFIZZ_SFZ_TEST_SUITE_DIR")) {
        if (envDir[0] != '\0')
            return fs::u8path(envDir);
    }
    return fs::u8path(SFIZZ_SFZ_TEST_SUITE_DIR);
}

struct ParseResult {
    size_t errorCount { 0 };
    size_t warningCount { 0 };
    std::vector<std::string> errors;
    std::vector<std::string> warnings;
};

class ResultCollector : public sfz::ParserListener {
public:
    void onParseError(const sfz::SourceRange&, const std::string& message) override
    {
        result.errors.push_back(message);
    }

    void onParseWarning(const sfz::SourceRange&, const std::string& message) override
    {
        result.warnings.push_back(message);
    }

    ParseResult result;
};

std::vector<fs::path> collectSfzFiles(const fs::path& root)
{
    std::vector<fs::path> files;
    std::error_code ec;
    for (const auto& entry : fs::recursive_directory_iterator(root, ec)) {
        if (ec)
            break;
        if (entry.is_regular_file() && entry.path().extension() == ".sfz")
            files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    return files;
}

fs::path sfzSuiteFile(const std::string& relativePath)
{
    return sfzSuiteDir() / fs::u8path(relativePath);
}

double rmsEnergy(const float* data, size_t count)
{
    if (count == 0)
        return 0.0;
    double sum = 0.0;
    for (size_t i = 0; i < count; ++i)
        sum += static_cast<double>(data[i]) * data[i];
    return std::sqrt(sum / count);
}

double rmsEnergy(const std::vector<float>& data, size_t offset, size_t count)
{
    if (offset >= data.size())
        return 0.0;
    const size_t available = data.size() - offset;
    return rmsEnergy(data.data() + offset, std::min(count, available));
}

// Create a synth configured for rendering suite files in tests.
std::unique_ptr<sfz::Synth> makeSuiteSynth(int sampleRate = 44100, int blockSize = 256)
{
    auto synth = std::make_unique<sfz::Synth>();
    synth->setSampleRate(sampleRate);
    synth->setSamplesPerBlock(blockSize);
    return synth;
}

// Load a suite .sfz file with hint_ram_based=1 injected into a <control> header.
// This fully loads samples into RAM, avoiding disk streaming which cannot keep
// up when rendering faster than real-time in tests. The original file path is
// preserved so relative sample references resolve correctly.
bool loadSuiteFile(sfz::Synth& synth, const fs::path& path)
{
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    if (ec)
        return false;

    fs::ifstream stream(path, std::ios::binary);
    if (!stream)
        return false;

    std::string content(size, '\0');
    stream.read(content.data(), size);

    const std::string withRamLoading = "<control> hint_ram_based=1\n" + content;
    return synth.loadSfzString(path, withRamLoading);
}

// Check if any active voice is playing a sample whose filename contains the given substring.
bool hasActiveSampleContaining(const sfz::Synth& synth, const std::string& substring)
{
    for (const auto* voice : synth.getActiveVoices()) {
        const auto* region = voice->getRegion();
        if (region && region->sampleId
            && region->sampleId->filename().find(substring) != std::string::npos)
            return true;
    }
    return false;
}

} // namespace

TEST_CASE("[sfz_test_suite] suite directory is available", "[sfz_test_suite]")
{
    const fs::path dir = sfzSuiteDir();
    REQUIRE_FALSE(dir.empty());
    REQUIRE(fs::is_directory(dir));
}

TEST_CASE("[sfz_test_suite] all files parse without errors", "[sfz_test_suite]")
{
    const fs::path dir = sfzSuiteDir();
    const auto files = collectSfzFiles(dir);
    REQUIRE_FALSE(files.empty());

    size_t totalErrors = 0;
    size_t totalWarnings = 0;

    for (const auto& file : files) {
        const std::string relative = fs::relative(file, dir).string();
        DYNAMIC_SECTION(relative)
        {
            sfz::Parser parser;
            ResultCollector collector;
            parser.setListener(&collector);
            parser.parseFile(file);

            const ParseResult& result = collector.result;
            totalErrors += result.errors.size();
            totalWarnings += result.warnings.size();

            INFO("Errors: " << result.errors.size() << ", Warnings: " << result.warnings.size());
            for (const auto& msg : result.errors)
                INFO("  error: " << msg);
            for (const auto& msg : result.warnings)
                INFO("  warning: " << msg);

            CHECK(result.errors.empty());
        }
    }

    INFO("Total files: " << files.size() << ", total errors: " << totalErrors << ", total warnings: " << totalWarnings);
}

TEST_CASE("[sfz_test_suite] all files load into Synth", "[sfz_test_suite]")
{
    const fs::path dir = sfzSuiteDir();
    const auto files = collectSfzFiles(dir);
    REQUIRE_FALSE(files.empty());

    size_t loadedCount = 0;
    size_t emptyCount = 0;
    std::vector<std::string> failedFiles;

    for (const auto& file : files) {
        const std::string relative = fs::relative(file, dir).string();
        DYNAMIC_SECTION(relative)
        {
            sfz::Synth synth;
            const bool loaded = synth.loadSfzFile(file);
            const int numRegions = synth.getNumRegions();

            if (loaded) {
                ++loadedCount;
            } else if (numRegions == 0) {
                // File parsed but has no regions (e.g. "20 - nothing.sfz" which is
                // intentionally a comments-only file). This is expected behavior.
                ++emptyCount;
            } else {
                failedFiles.push_back(relative);
            }

            INFO("Loaded: " << loaded << ", Regions: " << numRegions);
            CHECK((loaded || numRegions == 0));
        }
    }

    INFO("Total files: " << files.size() << ", loaded: " << loadedCount
         << ", empty (no regions): " << emptyCount << ", failed: " << failedFiles.size());
    for (const auto& f : failedFiles)
        INFO("  failed: " << f);
}

// ---------------------------------------------------------------------------
// Tier 2: Behavioral tests capturing the spirit of the original manual tests
// ---------------------------------------------------------------------------

TEST_CASE("[sfz_test_suite] amp eg delay silences the first second", "[sfz_test_suite][behavioral]")
{
    // Original test: "Play any note, verify that the delay before the note starts is one second."
    // File: sfz2 basic tests/13 - amplifier eg (main)/00 - amp eg delay.sfz
    //   ampeg_delay=1 ampeg_attack=0.02, sample=440.wav (looped)
    constexpr int sampleRate = 44100;
    auto synth = makeSuiteSynth(sampleRate);
    REQUIRE(loadSuiteFile(*synth, sfzSuiteFile("sfz2 basic tests/13 - amplifier eg (main)/00 - amp eg delay.sfz")));

    synth->noteOn(0, 60, 127);
    const auto output = renderLeftChannel(*synth, 2 * sampleRate);

    // First second: near-silent due to ampeg_delay=1
    const double rmsDelay = rmsEnergy(output, 0, sampleRate);
    INFO("RMS during delay: " << rmsDelay);
    CHECK(rmsDelay < 0.001);

    // Second second: signal present after delay elapses
    const double rmsAfter = rmsEnergy(output, sampleRate, sampleRate);
    INFO("RMS after delay: " << rmsAfter);
    CHECK(rmsAfter > 0.01);
}

TEST_CASE("[sfz_test_suite] amp eg attack ramps up over one second", "[sfz_test_suite][behavioral]")
{
    // Original test: "Play any note, verify that the amplifier attack time is one second."
    // File: sfz2 basic tests/13 - amplifier eg (main)/01 - amp eg attack.sfz
    //   ampeg_attack=1 ampeg_sustain=100, sample=440.wav (looped)
    constexpr int sampleRate = 44100;
    auto synth = makeSuiteSynth(sampleRate);
    REQUIRE(loadSuiteFile(*synth, sfzSuiteFile("sfz2 basic tests/13 - amplifier eg (main)/01 - amp eg attack.sfz")));

    synth->noteOn(0, 60, 127);
    const auto output = renderLeftChannel(*synth, 2 * sampleRate);

    // Early attack (first quarter-second): low amplitude
    const double rmsEarly = rmsEnergy(output, 0, sampleRate / 4);
    // Near full sustain (last half-second of the 2s render): high amplitude
    const double rmsLate = rmsEnergy(output, 3 * sampleRate / 2, sampleRate / 2);

    INFO("RMS early attack: " << rmsEarly << ", RMS late: " << rmsLate);
    CHECK(rmsLate > rmsEarly * 4);
    CHECK(rmsLate > 0.01);
}

TEST_CASE("[sfz_test_suite] amp eg release fades out over one second", "[sfz_test_suite][behavioral]")
{
    // Original test: "Play any note, verify that the amplifier release time is one second."
    // File: sfz2 basic tests/13 - amplifier eg (main)/04 - amp eg release.sfz
    //   ampeg_release=1, sample=440.wav (looped)
    constexpr int sampleRate = 44100;
    auto synth = makeSuiteSynth(sampleRate);
    REQUIRE(loadSuiteFile(*synth, sfzSuiteFile("sfz2 basic tests/13 - amplifier eg (main)/04 - amp eg release.sfz")));

    synth->noteOn(0, 60, 127);
    // Let the note sound for half a second
    auto output = renderLeftChannel(*synth, sampleRate / 2);
    const double rmsPlaying = rmsEnergy(output, 0, output.size());
    INFO("RMS while playing: " << rmsPlaying);
    REQUIRE(rmsPlaying > 0.01);

    // Release and render 1.5 more seconds
    synth->noteOff(0, 60, 0);
    output = renderLeftChannel(*synth, 3 * sampleRate / 2);

    // Right after release: still some signal
    const double rmsEarlyRelease = rmsEnergy(output, 0, sampleRate / 4);
    // After 1+ seconds: near-silent (release=1s elapsed)
    const double rmsLateRelease = rmsEnergy(output, sampleRate + sampleRate / 4, sampleRate / 4);

    INFO("RMS early release: " << rmsEarlyRelease << ", RMS late release: " << rmsLateRelease);
    CHECK(rmsLateRelease < rmsEarlyRelease * 0.1);
}

TEST_CASE("[sfz_test_suite] polyphony group limits concurrent voices", "[sfz_test_suite][behavioral]")
{
    // Original test: group 1 (below c4) has polyphony=7, group 2 (c4 and above) has polyphony=1.
    // File: sfz2 basic tests/04 - voice groups/01 - polyphony.sfz
    auto synth = makeSuiteSynth();
    REQUIRE(loadSuiteFile(*synth, sfzSuiteFile("sfz2 basic tests/04 - voice groups/01 - polyphony.sfz")));

    sfz::AudioBuffer<float> buffer{2, static_cast<unsigned>(synth->getSamplesPerBlock())};

    SECTION("group 2 (c4-b4) allows only 1 voice despite 10 notes")
    {
        // Play 10 notes in the c4-b4 range (MIDI 60-71), all in group 2 with polyphony=1
        for (int note = 60; note < 70; ++note)
            synth->noteOn(0, note, 100);
        synth->renderBlock(buffer);

        const int active = synth->getNumActiveVoices();
        INFO("Active voices after 10 notes in group 2: " << active);
        CHECK(active <= 1);
    }

    SECTION("group 1 (below c4) allows up to 7 voices")
    {
        // Play 10 notes below c4 (MIDI 48-57), all in group 1 with polyphony=7
        for (int note = 48; note < 58; ++note)
            synth->noteOn(0, note, 100);
        synth->renderBlock(buffer);

        const int active = synth->getNumActiveVoices();
        INFO("Active voices after 10 notes in group 1: " << active);
        CHECK(active <= 7);
        CHECK(active > 1);
    }
}

TEST_CASE("[sfz_test_suite] one shot mode ignores note off", "[sfz_test_suite][behavioral]")
{
    // Original test: "Play any key and release it immediately. Verify that the sample
    // plays till the end (1s), regardless of the time the key is pressed."
    // File: sfz2 basic tests/16 - loops/12 - one shot.sfz
    //   loop_mode=one_shot, sample=sweep.wav (3s)
    constexpr int sampleRate = 44100;
    auto synth = makeSuiteSynth(sampleRate);
    REQUIRE(loadSuiteFile(*synth, sfzSuiteFile("sfz2 basic tests/16 - loops/12 - one shot.sfz")));

    synth->noteOn(0, 60, 127);
    synth->noteOff(0, 60, 0); // release immediately

    // Render 2 seconds — the one-shot sample (3s) should still be playing
    const auto output = renderLeftChannel(*synth, 2 * sampleRate);

    // Signal should be present well into the render, past the point where
    // a normally-released voice would have been killed
    const double rmsLate = rmsEnergy(output, sampleRate, sampleRate / 2);
    INFO("RMS 1-1.5s after immediate note-off: " << rmsLate);
    CHECK(rmsLate > 0.001);

    // Voice should still be active
    CHECK(synth->getNumActiveVoices() > 0);
}

TEST_CASE("[sfz_test_suite] loop continuous sustains past sample end", "[sfz_test_suite][behavioral]")
{
    // Original test: "Play and hold any note. The sample should play continuously,
    // as the wave file has a loop defined."
    // File: sfz2 basic tests/16 - loops/00 - loop points from mono wav.sfz
    //   sample="mono looped 1k.wav" (0.5s with embedded loop points)
    constexpr int sampleRate = 44100;
    auto synth = makeSuiteSynth(sampleRate);
    REQUIRE(loadSuiteFile(*synth, sfzSuiteFile("sfz2 basic tests/16 - loops/00 - loop points from mono wav.sfz")));

    synth->noteOn(0, 60, 127);
    // Render 2 seconds — 4x the sample duration (0.5s)
    const auto output = renderLeftChannel(*synth, 2 * sampleRate);

    // First half-second (first playthrough)
    const double rmsFirst = rmsEnergy(output, 0, sampleRate / 2);
    // Second half-second (should be looping)
    const double rmsSecond = rmsEnergy(output, sampleRate / 2, sampleRate / 2);
    // Second full second (well past sample end, still looping)
    const double rmsLater = rmsEnergy(output, sampleRate, sampleRate / 2);

    INFO("RMS first playthrough: " << rmsFirst << ", second: " << rmsSecond << ", later: " << rmsLater);
    REQUIRE(rmsFirst > 0.001);
    // Looping: energy continues past the sample end
    CHECK(rmsSecond > rmsFirst * 0.3);
    CHECK(rmsLater > rmsFirst * 0.3);
}

TEST_CASE("[sfz_test_suite] region select on keyboard range", "[sfz_test_suite][behavioral]")
{
    // Original test: "440.wav will play if incoming notes are in the c3~c4 range.
    // 110.wav will play in the c5~c6 range."
    // File: sfz2 basic tests/02 - input controls/00 - region select on keyboard.sfz
    auto synth = makeSuiteSynth();
    REQUIRE(loadSuiteFile(*synth, sfzSuiteFile("sfz2 basic tests/02 - input controls/00 - region select on keyboard.sfz")));

    sfz::AudioBuffer<float> buffer{2, static_cast<unsigned>(synth->getSamplesPerBlock())};

    SECTION("c3 (note 48) plays 440.wav")
    {
        synth->noteOn(0, 48, 100);
        synth->renderBlock(buffer);
        CHECK(hasActiveSampleContaining(*synth, "440"));
        CHECK_FALSE(hasActiveSampleContaining(*synth, "110"));
    }

    SECTION("c5 (note 72) plays 110.wav")
    {
        synth->noteOn(0, 72, 100);
        synth->renderBlock(buffer);
        CHECK(hasActiveSampleContaining(*synth, "110"));
        CHECK_FALSE(hasActiveSampleContaining(*synth, "440"));
    }

    SECTION("c4 (note 60) plays 440.wav — upper boundary of first region")
    {
        synth->noteOn(0, 60, 100);
        synth->renderBlock(buffer);
        CHECK(hasActiveSampleContaining(*synth, "440"));
    }
}

TEST_CASE("[sfz_test_suite] region select on midi cc", "[sfz_test_suite][behavioral]")
{
    // Original test: "440.wav will play if last cc73 message was in the range 64~90
    // -AND- if last mod wheel message (cc1) was in the range 0~30"
    // File: sfz2 basic tests/02 - input controls/02 - region select on midi cc.sfz
    auto synth = makeSuiteSynth();
    REQUIRE(loadSuiteFile(*synth, sfzSuiteFile("sfz2 basic tests/02 - input controls/02 - region select on midi cc.sfz")));

    sfz::AudioBuffer<float> buffer{2, static_cast<unsigned>(synth->getSamplesPerBlock())};

    SECTION("matching cc73 and cc1 trigger the region")
    {
        synth->hdcc(0, 73, 70.0f / 127.0f); // cc73=70, in range 64-90
        synth->hdcc(0, 1, 15.0f / 127.0f);  // cc1=15, in range 0-30
        synth->noteOn(0, 60, 100);
        synth->renderBlock(buffer);
        CHECK(synth->getNumActiveVoices() > 0);
    }

    SECTION("cc73 out of range prevents triggering")
    {
        synth->hdcc(0, 73, 100.0f / 127.0f); // cc73=100, out of range 64-90
        synth->hdcc(0, 1, 15.0f / 127.0f);   // cc1=15, in range
        synth->noteOn(0, 60, 100);
        synth->renderBlock(buffer);
        CHECK(synth->getNumActiveVoices() == 0);
    }

    SECTION("cc1 out of range prevents triggering")
    {
        synth->hdcc(0, 73, 70.0f / 127.0f);  // cc73=70, in range
        synth->hdcc(0, 1, 50.0f / 127.0f);   // cc1=50, out of range 0-30
        synth->noteOn(0, 60, 100);
        synth->renderBlock(buffer);
        CHECK(synth->getNumActiveVoices() == 0);
    }
}

TEST_CASE("[sfz_test_suite] release trigger plays sample on note off", "[sfz_test_suite][behavioral]")
{
    // Original test: "Play d4, nothing plays. Now play c4, verify the noise playing.
    // Release d4, verify the hihat plays."
    // File: sfz2 basic tests/03 - release triggers/07 - release trigger simple test.sfz
    //   Region 1: key=c4 sample=noise.wav (normal trigger)
    //   Region 2: key=d4 sample=hh.wav trigger=release_key rt_dead=on
    constexpr int sampleRate = 44100;
    auto synth = makeSuiteSynth(sampleRate);
    REQUIRE(loadSuiteFile(*synth, sfzSuiteFile("sfz2 basic tests/03 - release triggers/07 - release trigger simple test.sfz")));

    sfz::AudioBuffer<float> buffer{2, static_cast<unsigned>(synth->getSamplesPerBlock())};

    SECTION("note on d4 does not trigger the release sample")
    {
        synth->noteOn(0, 62, 100); // d4
        synth->renderBlock(buffer);
        // trigger=release_key means the region waits for note off
        CHECK(synth->getNumActiveVoices() == 0);
    }

    SECTION("note off d4 triggers the hihat sample")
    {
        synth->noteOn(0, 62, 100); // d4
        synth->renderBlock(buffer);
        synth->noteOff(0, 62, 0);  // release d4
        synth->renderBlock(buffer);
        // Now the release trigger should have fired
        CHECK(synth->getNumActiveVoices() > 0);
        CHECK(hasActiveSampleContaining(*synth, "hh"));
    }

    SECTION("note on c4 plays the noise sample immediately")
    {
        synth->noteOn(0, 60, 100); // c4
        synth->renderBlock(buffer);
        CHECK(synth->getNumActiveVoices() > 0);
        CHECK(hasActiveSampleContaining(*synth, "noise"));
    }
}

TEST_CASE("[sfz_test_suite] crossfade fade in on cc1", "[sfz_test_suite][behavioral]")
{
    // Original test: "Play any key, nothing will sound. Gradually move the mod
    // wheel (cc1) and verify the fade-in operation on the sample."
    // File: sfz2 basic tests/14 - crossfade/00 - fade in on cc1.sfz
    //   xfin_locc1=0 xfin_hicc1=127
    constexpr int sampleRate = 44100;

    SECTION("cc1=0 produces silence (fade in at minimum)")
    {
        auto synth = makeSuiteSynth(sampleRate);
        REQUIRE(loadSuiteFile(*synth, sfzSuiteFile("sfz2 basic tests/14 - crossfade/00 - fade in on cc1.sfz")));
        synth->hdcc(0, 1, 0.0f); // cc1 = 0
        synth->noteOn(0, 60, 127);
        const auto output = renderLeftChannel(*synth, sampleRate / 2);
        const double rms = rmsEnergy(output, 0, output.size());
        INFO("RMS with cc1=0: " << rms);
        CHECK(rms < 0.001);
    }

    SECTION("cc1=127 produces full volume (fade in at maximum)")
    {
        auto synth = makeSuiteSynth(sampleRate);
        REQUIRE(loadSuiteFile(*synth, sfzSuiteFile("sfz2 basic tests/14 - crossfade/00 - fade in on cc1.sfz")));
        synth->hdcc(0, 1, 1.0f); // cc1 = 127 (normalized)
        synth->noteOn(0, 60, 127);
        const auto output = renderLeftChannel(*synth, sampleRate / 2);
        const double rms = rmsEnergy(output, 0, output.size());
        INFO("RMS with cc1=127: " << rms);
        CHECK(rms > 0.01);
    }

    SECTION("cc1=64 produces intermediate volume")
    {
        auto synth = makeSuiteSynth(sampleRate);
        REQUIRE(loadSuiteFile(*synth, sfzSuiteFile("sfz2 basic tests/14 - crossfade/00 - fade in on cc1.sfz")));
        synth->hdcc(0, 1, 64.0f / 127.0f); // cc1 ≈ midpoint
        synth->noteOn(0, 60, 127);
        const auto output = renderLeftChannel(*synth, sampleRate / 2);
        const double rmsMid = rmsEnergy(output, 0, output.size());
        INFO("RMS with cc1=64: " << rmsMid);
        // Midpoint should be louder than cc1=0 but quieter than cc1=127
        CHECK(rmsMid > 0.001);
        CHECK(rmsMid < 0.5);
    }
}

TEST_CASE("[sfz_test_suite] crossfade fade out on cc1", "[sfz_test_suite][behavioral]")
{
    // Original test: "Play any key, the sample will play. Gradually move the mod
    // wheel (cc1) and verify the fade-out operation on the sample."
    // File: sfz2 basic tests/14 - crossfade/01 - fade out on cc1.sfz
    //   xfout_locc1=0 xfout_hicc1=127
    constexpr int sampleRate = 44100;
    const auto filePath = sfzSuiteFile("sfz2 basic tests/14 - crossfade/01 - fade out on cc1.sfz");

    double rmsAtMin = 0.0;
    double rmsAtMax = 0.0;

    SECTION("cc1=0 produces full volume (fade out at minimum)")
    {
        auto synth = makeSuiteSynth(sampleRate);
        REQUIRE(loadSuiteFile(*synth, filePath));
        synth->hdcc(0, 1, 0.0f); // cc1 = 0
        synth->noteOn(0, 60, 127);
        const auto output = renderLeftChannel(*synth, sampleRate / 2);
        rmsAtMin = rmsEnergy(output, 0, output.size());
        INFO("RMS with cc1=0: " << rmsAtMin);
        CHECK(rmsAtMin > 0.01);
    }

    SECTION("cc1=127 produces near-silence (fade out at maximum)")
    {
        auto synth = makeSuiteSynth(sampleRate);
        REQUIRE(loadSuiteFile(*synth, filePath));
        synth->hdcc(0, 1, 1.0f); // cc1 = 127 (normalized)
        synth->noteOn(0, 60, 127);
        const auto output = renderLeftChannel(*synth, sampleRate / 2);
        rmsAtMax = rmsEnergy(output, 0, output.size());
        INFO("RMS with cc1=127: " << rmsAtMax);
        CHECK(rmsAtMax < 0.01);
    }

    SECTION("fade out reduces volume significantly from min to max cc1")
    {
        // Render at both extremes and compare
        auto synthMin = makeSuiteSynth(sampleRate);
        REQUIRE(loadSuiteFile(*synthMin, filePath));
        synthMin->hdcc(0, 1, 0.0f);
        synthMin->noteOn(0, 60, 127);
        const auto outputMin = renderLeftChannel(*synthMin, sampleRate / 2);
        const double rmsMin = rmsEnergy(outputMin, 0, outputMin.size());

        auto synthMax = makeSuiteSynth(sampleRate);
        REQUIRE(loadSuiteFile(*synthMax, filePath));
        synthMax->hdcc(0, 1, 1.0f);
        synthMax->noteOn(0, 60, 127);
        const auto outputMax = renderLeftChannel(*synthMax, sampleRate / 2);
        const double rmsMax = rmsEnergy(outputMax, 0, outputMax.size());

        INFO("RMS at cc1=0: " << rmsMin << ", RMS at cc1=127: " << rmsMax);
        REQUIRE(rmsMin > 0.01);
        // Fade out should reduce volume to less than 10% of full
        CHECK(rmsMax < rmsMin * 0.1);
    }
}
