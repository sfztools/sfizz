// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// How the voices go through a sample: its offset, its end, its loops and its count

#include "ApiHelpers.h"
#include <catch2/generators/catch_generators.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <utility>
#include <vector>

TEST_CASE("[Sample] Short empty files are turned into *silence", "[sample]") // #831
{
    api::Synth synth;
    synth.addTestFile("silence.wav");
    synth.load(R"(
        <region> sample=silence.wav
    )");
    REQUIRE( synth.read<std::string>("/region0/sample") == "*silence" );
}

TEST_CASE("[Sample] Sample end modulated to zero does not crash", "[sample][crash]") // #1331
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(128);
    synth.load(R"(
        <region> sample=kick.wav ampeg_release=0.001 end_cc1=-1000000
    )");
    synth.cc(0, 1, 127);
    synth.noteOn(0, 60, 100);
    CHECK(synth.numVoices() == 1);
    synth.render(10);
    CHECK(synth.numVoices() == 0);
}

TEST_CASE("[Sample] Sample count with high pitch or invalid size does not crash", "[sample][pitch][crash]") // #1331
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(128);

    SECTION("High pitch over short range")
    {
        synth.loadAs("sample_count_fast.sfz", R"(
            <region> sample=kick.wav ampeg_release=0.001 offset=10 end=14 count=4 pitch_keycenter=12
        )");
        synth.noteOn(0, 120, 100);
        CHECK(synth.numVoices() == 1);
        synth.render(100);
        CHECK(synth.numVoices() == 0);
    }

    SECTION("Offset past end with count")
    {
        synth.loadAs("sample_count_invalid.sfz", R"(
            <region> sample=kick.wav ampeg_release=0.001 offset=100 end=50 count=4
        )");
        synth.noteOn(0, 60, 100);
        CHECK(synth.numVoices() == 1);
        synth.render(100);
        CHECK(synth.numVoices() == 0);
    }
}

TEST_CASE("[Sample] Loop count exit with large crossfade does not crash", "[sample][loop][crossfade][crash]") // #1331
{
    api::Synth synth;
    synth.addTestFile("looped_flute.wav");
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(128);
    synth.load(R"(
        <region> sample=looped_flute.wav ampeg_release=0.001 loop_mode=loop_continuous loop_start=100 loop_end=105 loop_count=1 loop_crossfade=1.0 end_cc1=-1000000
    )");
    synth.cc(0, 1, 127);
    synth.noteOn(0, 60, 100);
    CHECK(synth.numVoices() == 1);
    synth.render(10);
    synth.noteOff(0, 60, 0);
    synth.render(100);
    CHECK(synth.numVoices() == 0);
}

TEST_CASE("[Sample] sample quality", "[sample]") // #267
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    // Pitched, so that each quality has its own sound. The keys from 0 to 10 have
    // the quality of their number, and the others are 60 without one and 61 with 5.
    std::string sfz = "<global> sample=kick.wav pitch_keytrack=0 tune=350\n"
        "<region> key=60 <region> key=61 sample_quality=5\n";
    for (int quality = 0; quality <= 10; ++quality)
        sfz += "<region> key=" + std::to_string(quality) + " sample_quality=" + std::to_string(quality) + "\n";

    synth.load(sfz);
    const auto play = [&synth](int key) {
        synth.allSoundOff();
        synth.noteOn(0, key, 100);
        return synth.render(2);
    };
    const auto qualityOf = [&play](int key) {
        const auto output = play(key);
        std::vector<int> found;
        for (int quality = 0; quality <= 10; ++quality) {
            if (api::maxDifference(play(quality), output) == 0.0f)
                found.push_back(quality);
        }
        REQUIRE(found.size() == 1);
        return found.front();
    };

    CHECK(qualityOf(60) == 2);
    CHECK(qualityOf(61) == 5);
    sfizz_enable_freewheeling(synth.get());
    CHECK(qualityOf(60) == 10);
    CHECK(qualityOf(61) == 5);

    synth.setOption("/sample_quality", 3);
    synth.setOption("/freewheeling_sample_quality", 8);
    CHECK(qualityOf(60) == 8);
    CHECK(qualityOf(61) == 5);
    sfizz_disable_freewheeling(synth.get());
    CHECK(qualityOf(60) == 3);
    CHECK(qualityOf(61) == 5);
}

TEST_CASE("[Sample] Offset past the sample length mutes the voice instead of crashing (issue #1302)", "[sample][crash]") // #1345
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    synth.addTestFile("looped_flute.wav");
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(128);

    const auto renderAndCheckSilent = [&](int blocks) {
        const api::Synth::Stereo output = synth.renderStereo(blocks);
        REQUIRE(api::allFinite(output));
        REQUIRE(api::peak(output) == 0.0f);
    };

    SECTION("One-shot with offset beyond the sample end")
    {
        synth.loadAs("issue_1302_oneshot.sfz", R"(
            <region> sample=kick.wav ampeg_release=0.001 offset=100000
        )");
        synth.noteOn(0, 60, 100);
        renderAndCheckSilent(10);
        synth.noteOff(0, 60, 0);
        renderAndCheckSilent(100);
    }

    SECTION("Looped sample with offset beyond the sample end")
    {
        synth.loadAs("issue_1302_loop.sfz", R"(
            <region> sample=looped_flute.wav ampeg_release=0.001 offset=1000000 loop_mode=loop_continuous loop_start=100 loop_end=200
        )");
        synth.noteOn(0, 60, 100);
        renderAndCheckSilent(10);
        synth.noteOff(0, 60, 0);
        renderAndCheckSilent(100);
    }

    SECTION("Looped sample with loop count and offset beyond the sample end")
    {
        synth.loadAs("issue_1302_loop_count.sfz", R"(
            <region> sample=looped_flute.wav ampeg_release=0.001 offset=1000000 loop_mode=loop_continuous loop_start=100 loop_end=200 loop_count=3
        )");
        synth.noteOn(0, 60, 100);
        renderAndCheckSilent(10);
        synth.noteOff(0, 60, 0);
        renderAndCheckSilent(100);
    }

    SECTION("Offset pushed beyond the sample end by offset_cc")
    {
        synth.loadAs("issue_1302_offset_cc.sfz", R"(
            <region> sample=kick.wav ampeg_release=0.001 offset_cc1=1000000
        )");
        synth.cc(0, 1, 127);
        synth.noteOn(0, 60, 100);
        renderAndCheckSilent(10);
        synth.noteOff(0, 60, 0);
        renderAndCheckSilent(100);
    }

    SECTION("Same samples without offset still play")
    {
        synth.loadAs("issue_1302_control.sfz", R"(
            <region> sample=kick.wav ampeg_release=0.001
            <region> sample=looped_flute.wav ampeg_release=0.001 loop_mode=loop_continuous loop_start=100 loop_end=200 lovel=0 hivel=127
        )");
        synth.noteOn(0, 60, 100);
        REQUIRE(api::peak(synth.render(20)) > 0.0f);
    }
}

TEST_CASE("[Sample] Extreme pitch shifts do not crash or produce NaN/Inf", "[sample][pitch][crash]") // #1311
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    synth.addTestFile("looped_flute.wav");
    synth.addTestFile("short_non_wavetable.wav");
    synth.addTestFile("stereo_sample.wav");
    synth.addTestFile("wavetables/surge.wav");
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(256);

    const auto renderAndCheckFinite = [&](int blocks) {
        REQUIRE(api::allFinite(synth.renderStereo(blocks)));
    };

    SECTION("Short looped sample with high pitch envelope sweep (issue #1311)")
    {
        synth.loadAs("issue_1311_sweep.sfz", R"(
            <region> sample=short_non_wavetable.wav pitch_keycenter=93
            loop_mode=loop_continuous loop_start=38 loop_end=62
            ampeg_release=0.01
            eg01_pitch=11000 eg01_time1=0 eg01_level1=1 eg01_time2=0.5 eg01_level2=0 eg01_sustain=2
        )");
        for (int note : { 41, 60, 93, 127 }) {
            synth.noteOn(0, note, 100);
            renderAndCheckFinite(20);
            synth.noteOff(0, note, 0);
            renderAndCheckFinite(20);
        }
    }

    SECTION("Overflowing centsFactor on one-shot and normal samples")
    {
        synth.loadAs("extreme_pitch_oneshot.sfz", R"(
            <region> sample=kick.wav loop_mode=one_shot
            pitch_keycenter=0 pitch_keytrack=1200 transpose=127
            pitcheg_depth=12000 pitcheg_attack=0 pitcheg_decay=0.1
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=0.2 eg01_level2=0 eg01_sustain=2
            pitch_oncc1=100000
        )");
        synth.cc(0, 1, 127);
        synth.noteOn(0, 127, 127);
        renderAndCheckFinite(20);
        CHECK(synth.numVoices() == 0);
    }

    SECTION("Overflowing pitch on stereo sample at freewheeling sinc quality")
    {
        sfizz_enable_freewheeling(synth.get());
        synth.loadAs("extreme_pitch_stereo_hq.sfz", R"(
            <region> sample=stereo_sample.wav ampeg_release=0.005
            pitch_keycenter=0 pitch_keytrack=1200 transpose=127
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=0.2 eg01_level2=0 eg01_sustain=2
        )");
        synth.noteOn(0, 127, 127);
        renderAndCheckFinite(10);
        synth.noteOff(0, 127, 0);
        renderAndCheckFinite(20);
        sfizz_disable_freewheeling(synth.get());
    }

    SECTION("Extreme pitch on tiny continuous loop with crossfade (no spin or overflow)")
    {
        synth.loadAs("extreme_pitch_tiny_loop.sfz", R"(
            <region> sample=looped_flute.wav key=60 ampeg_release=0.005
            loop_mode=loop_continuous loop_start=100 loop_end=101 loop_crossfade=1.0
            pitch_keycenter=0 pitch_keytrack=1200 transpose=127
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0 eg01_sustain=2
            <region> sample=looped_flute.wav key=61 ampeg_release=0.005
            loop_mode=loop_continuous loop_start=0 loop_end=0 loop_crossfade=1000000
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0 eg01_sustain=2
            <region> sample=looped_flute.wav key=62 ampeg_release=0.005
            loop_mode=loop_continuous loop_start=10 loop_end=10 loop_crossfade=1000000
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0 eg01_sustain=2
        )");
        for (int note : { 60, 61, 62 }) {
            synth.noteOn(0, note, 127);
            renderAndCheckFinite(10);
            synth.noteOff(0, note, 0);
            renderAndCheckFinite(20);
        }
    }

    SECTION("Extreme pitch on loop_sustain and loop_count")
    {
        synth.loadAs("extreme_pitch_loop_sustain_count.sfz", R"(
            <region> sample=looped_flute.wav key=60 ampeg_release=0.005
            loop_mode=loop_sustain loop_start=0 loop_end=3 loop_crossfade=0.5
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0 eg01_sustain=2
            <region> sample=looped_flute.wav key=61 ampeg_release=0.005
            loop_mode=loop_continuous loop_start=50 loop_end=55 loop_count=3 loop_crossfade=0.5
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0 eg01_sustain=2
        )");
        synth.noteOn(0, 60, 100);
        renderAndCheckFinite(10);
        synth.noteOff(0, 60, 0);
        renderAndCheckFinite(20);

        synth.noteOn(0, 61, 100);
        renderAndCheckFinite(20);
        synth.noteOff(0, 61, 0);
        renderAndCheckFinite(20);
    }

    SECTION("Extreme pitch on sample count with large count (no spin or overflow)")
    {
        synth.loadAs("extreme_pitch_count.sfz", R"(
            <region> sample=kick.wav ampeg_release=0.005
            offset=10 end=15 count=1000000
            pitch_keycenter=0 pitch_keytrack=1200 transpose=127
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0 eg01_sustain=2
        )");
        synth.noteOn(0, 127, 100);
        renderAndCheckFinite(20);
        synth.noteOff(0, 127, 0);
        renderAndCheckFinite(20);
    }

    SECTION("Large offset near INT_MAX does not overflow sourcePosition")
    {
        synth.loadAs("extreme_offset.sfz", R"(
            <region> sample=kick.wav key=60 ampeg_release=0.005
            offset=2147483640
            eg01_pitch=12000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0 eg01_sustain=2
            <region> sample=looped_flute.wav key=61 ampeg_release=0.005
            offset=2147483640 loop_mode=loop_continuous loop_start=100 loop_end=200
            eg01_pitch=12000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0 eg01_sustain=2
        )");
        for (int note : { 60, 61 }) {
            synth.noteOn(0, note, 100);
            renderAndCheckFinite(10);
            synth.noteOff(0, note, 0);
            renderAndCheckFinite(20);
        }
    }

    SECTION("Opposing extreme static and dynamic pitch do not produce NaN")
    {
        synth.loadAs("opposing_extreme_pitch.sfz", R"(
            <region> sample=looped_flute.wav ampeg_release=0.005
            loop_mode=loop_continuous loop_start=100 loop_end=200
            pitch_keycenter=0 pitch_keytrack=1200 transpose=127
            eg01_pitch=-200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0 eg01_sustain=2
        )");
        synth.noteOn(0, 127, 100);
        renderAndCheckFinite(10);
        synth.noteOff(0, 127, 0);
        renderAndCheckFinite(20);
    }

    SECTION("Extreme negative pitch sweep")
    {
        synth.loadAs("extreme_negative_pitch.sfz", R"(
            <region> sample=looped_flute.wav ampeg_release=0.005
            loop_mode=loop_continuous loop_start=100 loop_end=200
            pitch_keycenter=127 pitch_keytrack=1200 transpose=-127
            eg01_pitch=-200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0 eg01_sustain=2
        )");
        synth.noteOn(0, 0, 100);
        renderAndCheckFinite(10);
        synth.noteOff(0, 0, 0);
        renderAndCheckFinite(20);
    }

    SECTION("Extreme pitch on wavetable oscillators (single, unison, FM, file)")
    {
        synth.loadAs("extreme_pitch_osc.sfz", R"(
            <region> sample=*sine key=60 ampeg_release=0.005
            pitch_keycenter=0 pitch_keytrack=1200 transpose=127
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0 eg01_sustain=2
            <region> sample=*saw key=61 ampeg_release=0.005
            oscillator_multi=5 oscillator_detune=12000
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0 eg01_sustain=2
            <region> sample=*sine key=62 ampeg_release=0.005
            oscillator_mode=2 oscillator_mod_depth=10000
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0 eg01_sustain=2
            <region> sample=wavetables/surge.wav key=63 ampeg_release=0.005
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0 eg01_sustain=2
        )");
        for (int note : { 60, 61, 62, 63 }) {
            synth.noteOn(0, note, 127);
            renderAndCheckFinite(10);
            synth.noteOff(0, note, 0);
            renderAndCheckFinite(20);
        }
    }

    SECTION("Extreme pitch with filter cutoff modulation")
    {
        synth.loadAs("extreme_pitch_filter.sfz", R"(
            <region> sample=kick.wav key=60 ampeg_release=0.005
            fil_type=lpf_2p cutoff=1000 resonance=10
            eg01_pitch=200000 eg01_cutoff=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0 eg01_sustain=2
            <region> sample=kick.wav key=61 ampeg_release=0.005
            fil_type=lpf_2p cutoff=0 resonance=10
            eg01_pitch=200000 eg01_cutoff=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0 eg01_sustain=2
        )");
        for (int note : { 60, 61 }) {
            synth.noteOn(0, note, 127);
            renderAndCheckFinite(10);
            synth.noteOff(0, note, 0);
            renderAndCheckFinite(20);
        }
    }
}

TEST_CASE("[Sample] Normal sample looping and count playback behavior", "[sample][loop]") // #1334
{
    constexpr int sampleRate = 44100;
    constexpr float pi = 3.14159265f;

    // Render ramp_wave.wav (1024 strictly increasing frames at 44100 Hz) unlooped
    // in a single block as a sample-accurate reference for verifying indices and crossfades.
    std::vector<float> ref;
    {
        api::Synth refSynth;
        refSynth.addTestFile("ramp_wave.wav");
        refSynth.setSampleRate(sampleRate);
        refSynth.load(R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
        )");
        refSynth.noteOn(0, 60, 127);
        ref = refSynth.render();
        REQUIRE(ref.size() == 1024);
        for (size_t i = 1; i + 1 < ref.size(); ++i)
            REQUIRE(ref[i] > ref[i - 1]);
    }

    SECTION("loop_continuous wraps accurately at 1x, 2x, 0.5x, and multi-wrap rates")
    {
        constexpr int blockSize = 512;
        api::Synth synth;
        synth.addTestFile("ramp_wave.wav");
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);

        // 1x rate, loop_start=0 loop_end=99 (loop.size=100, xfSize=0)
        synth.loadAs("loop_cont_1x.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
            loop_mode=loop_continuous loop_start=0 loop_end=99
        )");
        synth.noteOn(0, 60, 127);
        auto out1x = synth.render();
        REQUIRE(synth.numVoices() == 1);
        REQUIRE(synth.readVoice<int32_t>("source_position") == ((blockSize - 1) % 100));
        for (size_t i = 0; i < out1x.size(); ++i)
            REQUIRE(out1x[i] == Approx(ref[i % 100]).margin(1e-5f));

        // 2x rate (transpose=12), loop_start=0 loop_end=99
        // A load lets the previous note play out; stop it to hear the new one alone
        synth.allSoundOff();
        synth.loadAs("loop_cont_2x.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 transpose=12 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
            loop_mode=loop_continuous loop_start=0 loop_end=99
        )");
        synth.noteOn(0, 60, 127);
        auto out2x = synth.render();
        REQUIRE(synth.readVoice<int32_t>("source_position") == ((2 * (blockSize - 1)) % 100));
        for (size_t i = 0; i < out2x.size(); ++i)
            REQUIRE(out2x[i] == Approx(ref[(2 * i) % 100]).margin(1e-5f));

        // 0.5x rate (transpose=-12, linear interpolation), loop_start=0 loop_end=99
        // A load lets the previous note play out; stop it to hear the new one alone
        synth.allSoundOff();
        synth.loadAs("loop_cont_half.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=1
            pitch_keycenter=60 transpose=-12 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
            loop_mode=loop_continuous loop_start=0 loop_end=99
        )");
        synth.noteOn(0, 60, 127);
        auto outHalf = synth.render();
        REQUIRE(synth.readVoice<int32_t>("source_position") == (((blockSize - 1) / 2) % 100));
        for (size_t i = 0; i < outHalf.size(); i += 2) {
            const size_t srcIdx = (i / 2) % 100;
            REQUIRE(outHalf[i] == Approx(ref[srcIdx]).margin(1e-5f));
        }

        // 16x rate (transpose=48) over a 10-frame loop (multi-wrap every single sample)
        // A load lets the previous note play out; stop it to hear the new one alone
        synth.allSoundOff();
        synth.loadAs("loop_cont_16x.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 transpose=48 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
            loop_mode=loop_continuous loop_start=0 loop_end=9
        )");
        synth.noteOn(0, 60, 127);
        auto out16x = synth.render();
        REQUIRE(synth.readVoice<int32_t>("source_position") == ((16 * (blockSize - 1)) % 10));
        for (size_t i = 0; i < out16x.size(); ++i)
            REQUIRE(out16x[i] == Approx(ref[(16 * i) % 10]).margin(1e-5f));
    }

    SECTION("loop_continuous advances seamlessly across consecutive blocks from block 0")
    {
        constexpr int blockSize = 64;
        api::Synth synth;
        synth.addTestFile("ramp_wave.wav");
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);
        synth.loadAs("loop_cont_multiblock.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
            loop_mode=loop_continuous loop_start=0 loop_end=99
        )");
        synth.noteOn(0, 60, 127);

        for (int b = 0; b < 5; ++b) {
            auto block = synth.render();
            for (int i = 0; i < blockSize; ++i) {
                const int sampleIdx = b * blockSize + i;
                REQUIRE(block[i] == Approx(ref[sampleIdx % 100]).margin(1e-5f));
            }
            REQUIRE(synth.readVoice<int32_t>("source_position") == (((b + 1) * blockSize - 1) % 100));
        }
    }

    SECTION("loop_continuous with loop_start > 0 applies S-curve crossfade and repeats seamlessly")
    {
        constexpr int blockSize = 512;
        api::Synth synth;
        synth.addTestFile("ramp_wave.wav");
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);
        // loop_start=100, loop_end=199 -> loop.size=100
        // loop_crossfade=0.001 at 44100 Hz -> xfSize=44, xfOutStart=156, xfInStart=56
        synth.loadAs("loop_cont_xfade.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
            loop_mode=loop_continuous loop_start=100 loop_end=199 loop_crossfade=0.001
        )");
        synth.noteOn(0, 60, 127);
        auto out = synth.render();

        // Pre-crossfade lead-in: frames 0..155 match reference verbatim
        for (int i = 0; i < 156; ++i)
            REQUIRE(out[i] == Approx(ref[i]).margin(1e-5f));

        // Crossfade region: frames 156..199 blend ref[156+k] out and ref[56+k] in with S-curve
        for (int k = 0; k < 44; ++k) {
            const float t = static_cast<float>(k) / 44.0f;
            const float wIn = 0.5f * (1.0f - std::cos(pi * t));
            const float wOut = 1.0f - wIn;
            const float expected = wOut * ref[156 + k] + wIn * ref[56 + k];
            REQUIRE(out[156 + k] == Approx(expected).margin(1e-3f));
        }

        // After wrap at sample 200: plays loop body 100..155 verbatim, then repeats crossfade 156..199
        for (int i = 0; i < 56; ++i)
            REQUIRE(out[200 + i] == Approx(ref[100 + i]).margin(1e-5f));

        for (int k = 0; k < 44; ++k)
            REQUIRE(out[256 + k] == Approx(out[156 + k]).margin(1e-5f));

        // Subsequent wraps match identically
        for (int i = 0; i < 56; ++i)
            REQUIRE(out[300 + i] == Approx(ref[100 + i]).margin(1e-5f));

        for (int k = 0; k < 44; ++k)
            REQUIRE(out[356 + k] == Approx(out[156 + k]).margin(1e-5f));

        REQUIRE(synth.readVoice<int32_t>("source_position") == 111);
    }

    SECTION("loop_count executes exact restarts then exits cleanly to sample end")
    {
        constexpr int blockSize = 512;
        api::Synth synth;
        synth.addTestFile("ramp_wave.wav");
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);

        // No crossfade (loop_start=0, loop_end=49, loop.size=50), end=199, loop_count=2
        // Expected trajectory: 0..49 (pass 0), 0..49 (restart 1), 0..199 (restart 2 -> exit to end)
        synth.loadAs("loop_count_exact.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100 ampeg_release=0.001
            loop_mode=loop_continuous loop_start=0 loop_end=49 end=199 loop_count=2
        )");
        synth.noteOn(0, 60, 127);
        auto out = synth.render();
        for (int i = 0; i < 50; ++i)
            REQUIRE(out[i] == Approx(ref[i]).margin(1e-5f));

        for (int i = 0; i < 50; ++i)
            REQUIRE(out[50 + i] == Approx(ref[i]).margin(1e-5f));

        for (int i = 0; i < 199; ++i)
            REQUIRE(out[100 + i] == Approx(ref[i]).margin(1e-5f));

        // After reaching end=199 and completing fast off decay, voice finishes
        synth.render(10);

        REQUIRE(synth.numVoices() == 0);

        // With crossfade active (loop_start=100, loop_end=149, xfSize=44), loop_count=1, end=249
        // Pass 0 crossfades 106..149; after restart 1 at sample 150, plays 100..249 without crossfade
        synth.loadAs("loop_count_xfade_exit.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100 ampeg_release=0.001
            loop_mode=loop_continuous loop_start=100 loop_end=149 end=249 loop_count=1 loop_crossfade=0.001
        )");
        synth.noteOn(0, 60, 127);
        auto outXf = synth.render();
        for (int i = 0; i < 106; ++i)
            REQUIRE(outXf[i] == Approx(ref[i]).margin(1e-5f));

        // Pass 0 crossfades 106..149 with S-curve against 56..99
        for (int k = 0; k < 44; ++k) {
            const float t = static_cast<float>(k) / 44.0f;
            const float wIn = 0.5f * (1.0f - std::cos(pi * t));
            const float wOut = 1.0f - wIn;
            const float expected = wOut * ref[106 + k] + wIn * ref[56 + k];
            REQUIRE(outXf[106 + k] == Approx(expected).margin(1e-3f));
        }

        // After loop_count=1 exit, plays 100..248 cleanly without crossfade
        for (int i = 0; i < 149; ++i)
            REQUIRE(outXf[150 + i] == Approx(ref[100 + i]).margin(1e-5f));

        synth.render(10);

        REQUIRE(synth.numVoices() == 0);

        // Multi-wrap loop_count exit at 8x speed (transpose=36)
        synth.loadAs("loop_count_fast_exit.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 transpose=36 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100 ampeg_release=0.001
            loop_mode=loop_continuous loop_start=10 loop_end=19 end=200 loop_count=2
        )");
        synth.noteOn(0, 60, 127);
        synth.render(10);

        REQUIRE(synth.numVoices() == 0);
    }

    SECTION("loop_sustain loops while held and plays tail after noteOff")
    {
        constexpr int blockSize = 64;
        api::Synth synth;
        synth.addTestFile("ramp_wave.wav");
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);
        synth.loadAs("loop_sustain_behavior.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100 ampeg_release=1.0
            loop_mode=loop_sustain loop_start=0 loop_end=49 end=199
        )");
        synth.noteOn(0, 60, 127);
        for (int b = 0; b < 3; ++b) {
            auto heldBlock = synth.render();
            for (int i = 0; i < blockSize; ++i) {
                const int sampleIdx = b * blockSize + i;
                REQUIRE(heldBlock[i] == Approx(ref[sampleIdx % 50]).margin(1e-5f));
            }
        }
        const int expectedPos = (3 * blockSize - 1) % 50; // 41
        REQUIRE(synth.numVoices() == 1);
        REQUIRE(synth.readVoice<int32_t>("source_position") == expectedPos);

        // Release note: playhead exits loop and advances past loop_end=49 toward end=199
        synth.noteOff(0, 60, 0);
        synth.render();
        REQUIRE(synth.numVoices() == 1);
        REQUIRE(synth.readVoice<int32_t>("source_position") == expectedPos + blockSize);
        REQUIRE(synth.readVoice<int32_t>("source_position") > 49);

        // Advances to end=199 and finishes voice after fast off decay
        synth.render(2);

        REQUIRE(synth.readVoice<int32_t>("source_position") == 199);
        synth.render(80);

        REQUIRE(synth.numVoices() == 0);
    }

    SECTION("sample count restarts the exact expected number of times then turns off")
    {
        constexpr int blockSize = 256;
        api::Synth synth;
        synth.addTestFile("ramp_wave.wav");
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);
        // offset=10, end=50 -> sampleSize = 50 - 10 - 1 = 39, count=3
        // Pass 1: 10..49 (40 samples), Pass 2: 11..49 (39 samples), Pass 3: 11..49 (39 samples) -> off at sample 118
        synth.loadAs("sample_count_exact.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100 ampeg_release=0.001
            offset=10 end=50 count=3
        )");
        synth.noteOn(0, 60, 127);
        auto out = synth.render();
        for (int i = 0; i < 40; ++i)
            REQUIRE(out[i] == Approx(ref[10 + i]).margin(1e-5f));

        for (int i = 0; i < 39; ++i)
            REQUIRE(out[40 + i] == Approx(ref[11 + i]).margin(1e-5f));

        for (int i = 0; i < 39; ++i)
            REQUIRE(out[79 + i] == Approx(ref[11 + i]).margin(1e-5f));

        synth.render(20);

        REQUIRE(synth.numVoices() == 0);
    }

    SECTION("dynamic loop_start_oncc and loop_end_oncc update loop bounds cleanly")
    {
        constexpr int blockSize = 64;
        api::Synth synth;
        synth.addTestFile("ramp_wave.wav");
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);
        synth.loadAs("loop_dynamic_cc.sfz", R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
            loop_mode=loop_continuous loop_start=0 loop_end=49
            loop_start_oncc1=20 loop_end_oncc2=30
        )");
        synth.noteOn(0, 60, 127);
        synth.render();
        synth.render();
        int posBefore = synth.readVoice<int32_t>("source_position");
        REQUIRE(posBefore >= 0);
        REQUIRE(posBefore <= 49);

        // Shift loop range to [20, 79]
        synth.cc(0, 1, 127);
        synth.cc(0, 2, 127);
        for (int b = 0; b < 5; ++b) {
            synth.render();
            int pos = synth.readVoice<int32_t>("source_position");
            REQUIRE(pos >= 20);
            REQUIRE(pos <= 79);
        }
    }
}

TEST_CASE("[Sample] Looped sample with offset at or past mid-file end stays silent across blocks", "[sample][loop]") // #1358
{
    api::Synth synth;
    synth.addTestFile("looped_flute.wav");
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(64);

    const auto checkSilent = [&]() {
        REQUIRE(api::peak(synth.renderStereo(20)) == 0.0f);
        REQUIRE(synth.numVoices() == 0);
    };

    SECTION("offset == sampleEnd on loop_continuous with long release")
    {
        synth.loadAs("offset_eq_end_loop.sfz", R"(
            <region> sample=looped_flute.wav end=500 offset=500 ampeg_release=0.5 loop_mode=loop_continuous loop_start=100 loop_end=200
        )");
        synth.noteOn(0, 60, 100);
        checkSilent();
    }

    SECTION("offset > sampleEnd on loop_continuous with long release does not wrap on block 2")
    {
        synth.loadAs("offset_gt_end_loop.sfz", R"(
            <region> sample=looped_flute.wav end=500 offset=1000 ampeg_release=0.5 loop_mode=loop_continuous loop_start=100 loop_end=200
        )");
        synth.noteOn(0, 60, 100);
        checkSilent();
    }
}

TEST_CASE("[Sample] A held loop goes on when a block ends on its last frame", "[sample][loop]")
{
    api::Synth synth;
    // With an odd number of frames, the transpositions by octaves also end some
    // blocks on the last frame
    synth.addSample("constant.wav", std::vector<float>(241, 0.5f));
    synth.setSamplesPerBlock(64);

    const char* loop = GENERATE(
        "loop_mode=loop_continuous", // Loops over the whole file
        "loop_mode=loop_sustain",
        "loop_mode=loop_continuous loop_start=40 loop_end=240",
        "loop_mode=loop_continuous end=100 loop_end=100");
    const int key = GENERATE(60, 48, 55, 67, 72);
    CAPTURE( loop, key );

    synth.load(std::string("<region> sample=constant.wav pitch_keycenter=60 ") + loop);
    synth.noteOn(0, key, 127);
    synth.render();
    const float level = api::peak(synth.render());
    REQUIRE( level > 0.01f );

    // Each case ends a block on the last frame of its loop within 400 blocks
    const auto output = synth.render(500);
    REQUIRE( synth.numVoices() == 1 );
    REQUIRE( *std::min_element(output.begin(), output.end()) > 0.99f * level );
}

namespace {

int sourcePosition(const std::string& opcodes, const std::vector<std::pair<int, int>>& ccValues = {})
{
    api::Synth synth;
    synth.addConstantSample("sample.wav", 1.0f);
    synth.load("<region> sample=sample.wav key=60 pitch_keycenter=60 " + opcodes);
    for (const auto& cc : ccValues)
        synth.cc(0, cc.first, cc.second);

    synth.noteOn(0, 60, 89);
    return synth.readVoice<int32_t>("source_position");
}

const std::vector<float>& offsetCurveFrames()
{
    static const std::vector<float> frames = [] {
        constexpr double pi = 3.14159265358979323846;
        std::vector<float> frames(api::Synth::sampleRate);
        for (int i = 0; i < api::Synth::sampleRate; ++i)
            frames[i] = static_cast<float>(0.2 * std::sin(2.0 * pi * 440.0 * i / api::Synth::sampleRate));

        return frames;
    }();
    return frames;
}

std::vector<float> renderOffset(int cc, const std::string& opcodes, bool withCurve)
{
    api::Synth synth;
    synth.addSample("offset-curve.wav", offsetCurveFrames());
    std::string sfz = "<control> set_cc110=" + std::to_string(cc) + "\n";
    if (withCurve)
        sfz += "<global> offset_curvecc110=11\n";

    sfz += "<region> sample=offset-curve.wav key=60 pitch_keycenter=60 pan=-100 amp_veltrack=0\n";
    sfz += "<region> sample=offset-curve.wav key=60 pitch_keycenter=60 pan=-100 amp_veltrack=0 " + opcodes + "\n";
    if (withCurve)
        sfz += "<curve> curve_index=11 v000=0 v067=0 v127=1\n";

    synth.load(sfz);
    synth.noteOn(0, 60, 89);
    return synth.render(2);
}

}

TEST_CASE("[Sample] Static offsets remain exact", "[sample][offset]")
{
    const int offset = GENERATE(1, 2, 3, 4, 5, 7, 8, 15, 16, 17, 114, 230, 476);
    CAPTURE(offset);
    CHECK(sourcePosition("offset=" + std::to_string(offset)) == offset);
}

TEST_CASE("[Sample] Offset bounds are applied before integer conversion", "[sample][offset]")
{
    const std::string opcodes = GENERATE(
        std::string("offset=1500000000 offset_cc1=1500000000"),
        std::string("offset=2147483647 offset_random=10"),
        std::string("offset=2147483647 offset_cc1=2147483647 offset_curvecc1=7 <curve> curve_index=7 v000=1e16 v127=1e16"));
    CAPTURE(opcodes);

    CHECK(sourcePosition(opcodes, { { 1, 127 } }) == std::numeric_limits<int32_t>::max());
}

TEST_CASE("[Sample] CC-modulated offsets round to the nearest sample", "[sample][offset]")
{
    const std::pair<int, int> test = GENERATE(
        std::make_pair(2, 1),
        std::make_pair(4, 2),
        std::make_pair(8, 4),
        std::make_pair(16, 8),
        std::make_pair(100, 50),
        std::make_pair(233, 116),
        std::make_pair(240, 119));
    CAPTURE(test.first, test.second);

    CHECK(sourcePosition("offset_cc110=" + std::to_string(test.first), { { 110, 63 } }) == test.second);
}

TEST_CASE("[Sample] Offset rounding follows the normalized CC value", "[sample][offset]")
{
    const std::pair<int, int> test = GENERATE(
        std::make_pair(1, 1),
        std::make_pair(62, 49),
        std::make_pair(63, 50),
        std::make_pair(64, 50),
        std::make_pair(126, 99),
        std::make_pair(127, 100));
    CAPTURE(test.first, test.second);

    CHECK(sourcePosition("offset_cc110=100", { { 110, test.first } }) == test.second);
}

TEST_CASE("[Sample] Offset contributions are summed before rounding", "[sample][offset]")
{
    CHECK(sourcePosition("offset=5 offset_cc1=1 offset_cc2=1", { { 1, 76 }, { 2, 76 } }) == 6);
}

TEST_CASE("[Sample] Exact half-sample offset ties round upward", "[sample][offset]")
{
    const std::pair<int, int> test = GENERATE(
        std::make_pair(1, 1),
        std::make_pair(3, 2),
        std::make_pair(7, 4));
    CAPTURE(test.first, test.second);

    api::Synth synth;
    synth.addConstantSample("sample.wav", 1.0f);
    synth.load("<region> sample=sample.wav key=60 offset_cc1=" + std::to_string(test.first));
    synth.hdcc(0, 1, 0.5f);
    synth.noteOn(0, 60, 89);

    CHECK(synth.readVoice<int32_t>("source_position") == test.second);
}

TEST_CASE("[Sample] Offset curves replace normalized CC as the modulation multiplier", "[sample][offset][curve]")
{
    const std::pair<int, std::string> test = GENERATE(
        std::make_pair(0, std::string("offset=0")),
        std::make_pair(63, std::string("offset=0")),
        std::make_pair(67, std::string("offset=0")),
        std::make_pair(97, std::string("offset=500")),
        std::make_pair(127, std::string("offset=1000")));
    CAPTURE(test.first);

    const std::vector<float> curved = renderOffset(test.first, "offset_cc110=1000", true);
    const std::vector<float> expected = renderOffset(test.first, test.second, false);
    CHECK(api::maxDifference(curved, expected) == Approx(0.0f).margin(1e-6f));
}

TEST_CASE("[Sample] Offset modulation remains linear without an explicit curve", "[sample][offset][curve]")
{
    const std::vector<float> modulated = renderOffset(63, "offset_cc110=1000", false);
    const std::vector<float> expected = renderOffset(63, "offset=496", false);
    CHECK(api::maxDifference(modulated, expected) == Approx(0.0f).margin(1e-6f));
}

TEST_CASE("[Sample] Curve zero is evaluated only when explicitly selected", "[sample][offset][curve]")
{
    const std::pair<std::string, int> test = GENERATE(
        std::make_pair(std::string("offset_cc1=1000 offset_curvecc1=0"), 0),
        std::make_pair(std::string("offset_cc1=1000"), 1000));
    CAPTURE(test.first);

    CHECK(sourcePosition(test.first + " <curve> curve_index=0 v000=0 v127=0", { { 1, 127 } }) == test.second);
}
