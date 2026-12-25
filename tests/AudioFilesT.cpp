// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "AudioSpan.h"
#include "absl/types/span.h"
#include "sfizz/Synth.h"
#include "TestHelpers.h"
#include "Catch.h"
#include "st_audiofile.hpp"
#include <algorithm>
#include <vector>
#include <fstream>
using namespace Catch::literals;

void compareFiles(const fs::path& lFile, const fs::path& rFile)
{
    auto l_file = ST_AudioFile();
    auto r_file = ST_AudioFile();
#if defined(_WIN32)
    l_file.open_file_w(lFile.wstring().c_str());
    r_file.open_file_w(rFile.wstring().c_str());
#else
    l_file.open_file(lFile.string().c_str());
    r_file.open_file(rFile.string().c_str());
#endif
    CHECK(l_file.get_channels() == 1);
    CHECK(r_file.get_channels() == 1);
    std::vector<float> wav (l_file.get_frame_count());
    std::vector<float> flac (r_file.get_frame_count());
    l_file.read_f32(wav.data(), l_file.get_frame_count());
    r_file.read_f32(flac.data(), r_file.get_frame_count());
    REQUIRE( approxEqual<float>(wav, flac) );
}

TEST_CASE("[AudioFiles] Compare Flac and WAV")
{
    compareFiles(testFile("kick.wav"),
        testFile("kick.flac"));
}

#if !defined(SFIZZ_USE_SNDFILE)
TEST_CASE("[AudioFiles] Compare WV and WAV")
{
    compareFiles(testFile("kick.wav"),
        testFile("kick.wv"));
}
#endif

#if !defined(SFIZZ_USE_SNDFILE)
static int fileType(const fs::path& path)
{
    auto file = ST_AudioFile();
#if defined(_WIN32)
    file.open_file_w(path.wstring().c_str());
#else
    file.open_file(path.string().c_str());
#endif
    return file ? file.get_type() : -1;
}

TEST_CASE("[AudioFiles] Files open whatever their extension")
{
    const TempDir tempDir { "sfizz_audiofile_extension_test" };
    const fs::path& dir = tempDir.path;

    struct Case { const char* source; const char* name; int type; };
    const Case cases[] = {
        { "kick.wav", "kick.wav", st_audio_file_wav },
        { "kick.flac", "kick.FLAC", st_audio_file_flac },
        { "kick.wv", "kick.Wv", st_audio_file_wv },
        // Mismatched or missing extensions fall back to probing all formats
        { "kick.flac", "kick_flac.wav", st_audio_file_flac },
        { "kick.wav", "kick_wav.flac", st_audio_file_wav },
        { "kick.wv", "kick_wv.aiff", st_audio_file_wv },
        { "kick.wav", "kick_wav", st_audio_file_wav },
        { "kick.flac", "kick.d/flac", st_audio_file_flac },
    };
    fs::create_directories(dir / "kick.d");
    for (const Case& c : cases) {
        INFO(c.name);
        const fs::path copy = dir / fs::u8path(c.name);
        fs::copy_file(testFile(c.source), copy, fs::copy_options::overwrite_existing);
        REQUIRE( fileType(copy) == c.type );
        compareFiles(testFile("kick.wav"), copy);
    }
}

TEST_CASE("[AudioFiles] AIFF files")
{
    const TempDir tempDir { "sfizz_aiff_test" };
    const fs::path path = tempDir.path / "tiny.aiff";

    const unsigned char bytes[] = {
        'F', 'O', 'R', 'M', 0, 0, 0, 54, 'A', 'I', 'F', 'F',
        // 1 channel, 4 frames, 16 bits, 44.1 kHz as an 80-bit float
        'C', 'O', 'M', 'M', 0, 0, 0, 18,
        0, 1, 0, 0, 0, 4, 0, 16,
        0x40, 0x0e, 0xac, 0x44, 0, 0, 0, 0, 0, 0,
        // The samples, after an offset and a block size of 0
        'S', 'S', 'N', 'D', 0, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0, 0,
        0x00, 0x00, 0x40, 0x00, 0x80, 0x00, 0x00, 0x01
    };
    {
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes), sizeof(bytes));
    }

    auto file = ST_AudioFile();
#if defined(_WIN32)
    file.open_file_w(path.wstring().c_str());
#else
    file.open_file(path.string().c_str());
#endif
    REQUIRE( file );
    REQUIRE( file.get_type() == st_audio_file_aiff );
    REQUIRE( file.get_channels() == 1 );
    REQUIRE( file.get_sample_rate() == 44100.0f );
    REQUIRE( file.get_frame_count() == 4 );

    std::vector<int16_t> samples(4);
    REQUIRE( file.read_s16(samples.data(), samples.size()) == samples.size() );
    REQUIRE( samples == std::vector<int16_t> { 0, 16384, -32768, 1 } );
}
#endif

#if !defined(SFIZZ_USE_SNDFILE)
// Write the frames of a mono 16-bit WAV as headerless little-endian PCM
static void writeRawPcm(const fs::path& source, const fs::path& output, int bytesPerSample)
{
    auto file = ST_AudioFile();
#if defined(_WIN32)
    file.open_file_w(source.wstring().c_str());
#else
    file.open_file(source.string().c_str());
#endif
    REQUIRE( file );
    std::vector<int16_t> samples(file.get_frame_count());
    file.read_s16(samples.data(), samples.size());
    std::ofstream out(output, std::ios::binary);
    for (int16_t sample : samples) {
        const auto value = static_cast<uint16_t>(sample);
        if (bytesPerSample == 3)
            out.put(0);
        out.put(static_cast<char>(value & 0xff));
        out.put(static_cast<char>(value >> 8));
    }
}

TEST_CASE("[AudioFiles] ARIA raw PCM files")
{
    const TempDir tempDir { "sfizz_raw_pcm_test" };
    const fs::path& dir = tempDir.path;

    // 1 channel, 16 bits (0x10), 44.1 kHz (0x2c)
    const fs::path raw16 = dir / "kick_0001102c.audio";
    writeRawPcm(testFile("kick.wav"), raw16, 2);
    // 1 channel, 24 bits (0x18), 44.1 kHz (0x2c), upper case digits
    const fs::path raw24 = dir / "kick_0001182C.audio";
    writeRawPcm(testFile("kick.wav"), raw24, 3);

    for (const fs::path& raw : { raw16, raw24 }) {
        INFO(raw.filename().string());
        auto file = ST_AudioFile();
        file.open_file(raw.string().c_str());
        REQUIRE( file );
        REQUIRE( file.get_type() == st_audio_file_raw_pcm );
        REQUIRE( file.get_channels() == 1 );
        REQUIRE( file.get_sample_rate() == 44100.0f );
        REQUIRE( file.get_frame_count() == 44012 );
        compareFiles(testFile("kick.wav"), raw);

        // Seek and read the tail, which ends before the requested count
        std::vector<int16_t> tail(100);
        REQUIRE( file.seek(44000) );
        REQUIRE( file.read_s16(tail.data(), 100) == 12 );
    }

    // Names that do not encode a supported format are not read as raw PCM
    // (the other decoders may still accept the bytes, as they did before)
    for (const char* name : { "kick_0003102c.audio", "kick_0001202c.audio",
                              "kick_00011022.audio", "kick_0001102g.audio", "kick.audio" }) {
        INFO(name);
        fs::copy_file(raw16, dir / name, fs::copy_options::overwrite_existing);
        REQUIRE( fileType(dir / name) != st_audio_file_raw_pcm );
    }

    // A size that is not a whole number of frames is rejected
    fs::copy_file(raw16, dir / "odd_0002182c.audio", fs::copy_options::overwrite_existing);
    REQUIRE( fileType(dir / "odd_0002182c.audio") != st_audio_file_raw_pcm );
}

TEST_CASE("[AudioFiles] ARIA raw PCM files in regions")
{
    const TempDir tempDir { "sfizz_raw_pcm_region_test" };
    const fs::path& dir = tempDir.path;
    writeRawPcm(testFile("kick.wav"), dir / "kick_0001102c.audio", 2);

    sfz::Synth synth;
    synth.loadSfzString(dir / "raw.sfz", "<region> sample=kick_0001102c.audio");
    REQUIRE( synth.getNumRegions() == 1 );
    REQUIRE( synth.getNumPreloadedSamples() == 1 );
    REQUIRE( synth.getRegionView(0)->sampleEnd == 44011 );
}
#endif

struct CompareOutputOpts
{
    int note { 60 };
    int delay { 0 };
    int velocity { 127 };
    float sampleRate { 48000.0f };
    int samplesPerBlock { 1024 };
};

/**
 * @brief Compare the outputs of 2 sfz files with a given set of options, for a single note pressed.
 *
 * @param lFile
 * @param rFile
 * @param opts
 */
void compareOutputs(const std::string& lFile, const std::string& rFile, CompareOutputOpts opts)
{
    sfz::Synth lSynth;
    sfz::Synth rSynth;
    lSynth.enableFreeWheeling();
    rSynth.enableFreeWheeling();
    lSynth.setSampleRate(opts.sampleRate);
    rSynth.setSampleRate(opts.sampleRate);
    lSynth.setSamplesPerBlock(opts.samplesPerBlock);
    rSynth.setSamplesPerBlock(opts.samplesPerBlock);
    sfz::AudioBuffer<float> lBuffer { 2, static_cast<unsigned>(lSynth.getSamplesPerBlock()) };
    sfz::AudioBuffer<float> rBuffer { 2, static_cast<unsigned>(rSynth.getSamplesPerBlock()) };
    sfz::AudioSpan<float> lSpan { lBuffer };
    sfz::AudioSpan<float> rSpan { rBuffer };
    lSynth.loadSfzString(testFile("l.sfz"), lFile);
    rSynth.loadSfzString(testFile("r.sfz"), rFile);
    lSynth.noteOn(opts.delay, opts.note, opts.velocity);
    rSynth.noteOn(opts.delay, opts.note, opts.velocity);
    lSynth.renderBlock(lSpan);
    rSynth.renderBlock(rSpan);
    REQUIRE( numPlayingVoices(lSynth) == 1 );
    REQUIRE( numPlayingVoices(rSynth) == 1 );
    REQUIRE( approxEqual(lSpan.getConstSpan(0), rSpan.getConstSpan(0)) );
    REQUIRE( approxEqual(lSpan.getConstSpan(1), rSpan.getConstSpan(1)) );
    while (numPlayingVoices(lSynth) == 1) {
        REQUIRE( numPlayingVoices(rSynth) == 1 );
        lSynth.renderBlock(lSpan);
        rSynth.renderBlock(rSpan);
        REQUIRE( approxEqual(lSpan.getConstSpan(0), rSpan.getConstSpan(0)) );
        REQUIRE( approxEqual(lSpan.getConstSpan(1), rSpan.getConstSpan(1)) );
    }
}

// FIXME: these fail somewhat randomly

#if 0
TEST_CASE("[AudioFiles] Sanity check (native sample rate)")
{
    std::string lFile = "<region> sample=kick.wav key=60";
    std::string rFile = "<region> sample=kick.wav key=60";
    CompareOutputOpts opts;
    opts.sampleRate = 44100.0f;
    compareOutputs(lFile, rFile, opts);
}

#if !defined(SFIZZ_USE_SNDFILE)
TEST_CASE("[AudioFiles] Wavpack file (native sample rate)")
{
    std::string lFile = "<region> sample=kick.wav key=60";
    std::string rFile = "<region> sample=kick.wv key=60";
    CompareOutputOpts opts;
    opts.sampleRate = 44100.0f;
    compareOutputs(lFile, rFile, opts);
}

TEST_CASE("[AudioFiles] Wavpack file (resampled)")
{
    std::string lFile = "<region> sample=kick.wav key=60";
    std::string rFile = "<region> sample=kick.wv key=60";
    CompareOutputOpts opts;
    opts.sampleRate = 48000.0f;
    compareOutputs(lFile, rFile, opts);
}
#endif

TEST_CASE("[AudioFiles] Flac file (native sample rate)")
{
    std::string lFile = "<region> sample=kick.wav key=60";
    std::string rFile = "<region> sample=kick.flac key=60";
    CompareOutputOpts opts;
    opts.sampleRate = 44100.0f;
    compareOutputs(lFile, rFile, opts);
}

TEST_CASE("[AudioFiles] Flac file (resampled)")
{
    std::string lFile = "<region> sample=kick.wav key=60";
    std::string rFile = "<region> sample=kick.flac key=60";
    CompareOutputOpts opts;
    opts.sampleRate = 48000.0f;
    compareOutputs(lFile, rFile, opts);
}
#endif

TEST_CASE("[Files] Embedded sample data")
{
    sfz::Synth synth1;
    sfz::Synth synth2;

    synth1.enableFreeWheeling();
    synth2.enableFreeWheeling();

    synth1.setSamplesPerBlock(256);
    synth2.setSamplesPerBlock(256);

    synth1.loadSfzFile(testFile("kick.sfz"));
    synth2.loadSfzFile(testFile("kick_embedded.sfz"));

    REQUIRE(synth1.getNumPreloadedSamples() == 1);
    REQUIRE(synth2.getNumPreloadedSamples() == 1);

    sfz::AudioBuffer<float> buffer1 { 2, 256 };
    sfz::AudioBuffer<float> buffer2 { 2, 256 };
    std::vector<float> tmp1 (buffer1.getNumFrames());
    std::vector<float> tmp2 (buffer2.getNumFrames());

    synth1.noteOn(0, 60, 100);
    synth2.noteOn(0, 60, 100);

    for (unsigned i = 0; i < 100; ++i) {
        synth1.renderBlock(buffer1);
        synth2.renderBlock(buffer2);

        const auto left1 = buffer1.getConstSpan(0);
        const auto left2 = buffer2.getConstSpan(0);
        std::copy(left1.begin(), left1.end(), tmp1.begin());
        std::copy(left2.begin(), left2.end(), tmp2.begin());
        REQUIRE(tmp1 == tmp2);

        const auto right1 = buffer1.getConstSpan(1);
        const auto right2 = buffer2.getConstSpan(1);
        std::copy(right1.begin(), right1.end(), tmp1.begin());
        std::copy(right2.begin(), right2.end(), tmp2.begin());
        REQUIRE(tmp1 == tmp2);
    }
}
