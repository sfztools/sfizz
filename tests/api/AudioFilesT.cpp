// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <string>
#include <vector>

/// Plays a sample to its end
static api::Synth::Stereo play(api::Synth& synth, const std::string& sample, int sampleRate)
{
    synth.setSampleRate(sampleRate);
    synth.load("<region> key=60 loop_mode=one_shot sample=" + sample);
    synth.noteOn(0, 60, 127);
    return synth.renderStereo(50);
}

static void requireSameSound(const api::Synth::Stereo& a, const api::Synth::Stereo& b)
{
    REQUIRE( api::peak(a) > 0.01f );
    REQUIRE( api::maxDifference(a, b) < 1e-6f );
}

TEST_CASE("[AudioFiles] The formats sound the same", "[sample]") // #1379
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    synth.addTestFile("kick.flac");
    // Mismatched or missing extensions fall back to probing all formats
    synth.addTestFile("kick.flac", "kick_flac.wav");
    synth.addTestFile("kick.wav", "kick_wav.flac");
    std::vector<std::string> samples { "kick.flac", "kick_flac.wav", "kick_wav.flac" };
#if !defined(SFIZZ_USE_SNDFILE)
    synth.addTestFile("kick.wv");
    synth.addTestFile("kick.wv", "kick_wv.aiff");
    synth.addTestFile("kick.wav", "kick_wav");
    samples.insert(samples.end(), { "kick.wv", "kick_wv.aiff", "kick_wav" });
#endif

    // The rate of the files, and a resampling
    for (int sampleRate : { 44100, 48000 }) {
        const api::Synth::Stereo reference = play(synth, "kick.wav", sampleRate);
        for (const std::string& sample : samples) {
            CAPTURE( sample, sampleRate );
            requireSameSound(play(synth, sample, sampleRate), reference);
        }
    }
}

#if !defined(SFIZZ_USE_SNDFILE)
TEST_CASE("[AudioFiles] ARIA raw PCM files in regions", "[sample]") // #1380
{
    // 1 channel, 16 or 24 bits (0x10 or 0x18), 44.1 kHz (0x2c)
    std::vector<float> frames;
    std::string raw16, raw24;
    for (int i = 0; i < 20000; ++i) {
        const int value = (i % 200) * 100 - 10000;
        frames.push_back(static_cast<float>(value) / 32767.0f);
        const std::string bytes { static_cast<char>(value & 0xff), static_cast<char>((value >> 8) & 0xff) };
        raw16 += bytes;
        raw24 += '\0' + bytes;
    }

    api::Synth synth;
    synth.addSample("ramp.wav", frames);
    synth.addFile("ramp_0001102c.audio", raw16);
    synth.addFile("ramp_0001182C.audio", raw24);
    // As the WAV file is at 48 kHz, each one plays without resampling
    const api::Synth::Stereo reference = play(synth, "ramp.wav", 48000);
    for (const char* sample : { "ramp_0001102c.audio", "ramp_0001182C.audio" }) {
        CAPTURE( sample );
        requireSameSound(play(synth, sample, 44100), reference);
        REQUIRE( synth.read<int64_t>("/region0/end") == 19999 );
    }
}
#endif

TEST_CASE("[AudioFiles] The formats sound the same when they stream", "[sample]")
{
    // When freewheeling, the voices wait for the rest of their file
    const auto playFile = [](const std::string& sample, int preloadSize) {
        api::Synth synth;
        sfizz_set_preload_size(synth.get(), preloadSize);
        sfizz_enable_freewheeling(synth.get());
        synth.addTestFile(sample);
        return play(synth, sample, 44100);
    };
    const api::Synth::Stereo reference = playFile("kick.wav", 10 * api::Synth::sampleRate);
    for (const char* sample : { "kick.wav", "kick.flac",
#if !defined(SFIZZ_USE_SNDFILE)
             "kick.wv",
#endif
         }) {
        CAPTURE( sample );
        requireSameSound(playFile(sample, 1024), reference);
    }
}

TEST_CASE("[AudioFiles] Embedded sample data", "[sample]") // #1041
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    synth.addTestFile("kick.sfz");
    synth.addTestFile("kick_embedded.sfz", "embedded/kick_embedded.sfz"); // Away from the file
    const auto playFile = [&synth](const std::string& path) {
        synth.allSoundOff();
        synth.loadFile(path);
        REQUIRE( synth.numPreloadedSamples() == 1 );
        synth.noteOn(0, 60, 100);
        return synth.renderStereo(25);
    };
    const api::Synth::Stereo reference = playFile("kick.sfz");
    requireSameSound(playFile("embedded/kick_embedded.sfz"), reference);
}
