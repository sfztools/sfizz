// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <catch2/generators/catch_generators.hpp>
#include <algorithm>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace api::literals;
using api::OSC;
using Catch::Approx;
using Keys = std::vector<int32_t>;
using Samples = std::vector<std::string>;

/// The path of a message to a region
static std::string region(int number, const char* opcode)
{
    return "/region" + std::to_string(number) + "/" + opcode;
}

/// The samples of the regions, in their order
static Samples samples(api::Synth& synth)
{
    Samples samples;
    for (int i = 0; i < synth.numRegions(); ++i)
        samples.push_back(synth.read<std::string>(region(i, "sample")));

    return samples;
}

static void addSamples(api::Synth& synth, const Samples& paths)
{
    for (const std::string& path : paths)
        synth.addConstantSample(path, 0.1f);
}

static void requireRange(const std::vector<float>& range, float low, float high)
{
    REQUIRE( range.size() == 2 );
    REQUIRE( range[0] == Approx(low).margin(1e-4) );
    REQUIRE( range[1] == Approx(high).margin(1e-4) );
}

/// What a region does while its key is held for longer than its sample
enum class Sound { Sample, MonoOscillator, StereoOscillator };

static std::ostream& operator<<(std::ostream& os, Sound sound)
{
    return os << (sound == Sound::Sample ? "sample" : sound == Sound::MonoOscillator ? "mono oscillator" : "stereo oscillator");
}

/// Plays some keys, from 0
static std::vector<Sound> sounds(api::Synth& synth, int numKeys)
{
    std::vector<Sound> sounds;
    for (int key = 0; key < numKeys; ++key) {
        synth.noteOn(0, key, 127);
        synth.renderSeconds(1.5f);
        const auto output = synth.renderStereo();
        if (api::peak(output.left) < 1e-3f)
            sounds.push_back(Sound::Sample);
        else if (api::maxDifference(output.left, output.right) < 1e-3f)
            sounds.push_back(Sound::MonoOscillator);
        else
            sounds.push_back(Sound::StereoOscillator);

        synth.allSoundOff();
        synth.render();
    }

    return sounds;
}

TEST_CASE("[Files] The samples of the regions", "[file]") // 6bb58ba4
{
    api::Synth synth;
    addSamples(synth, { "dummy.wav", "dummy.1.wav", "dummy.2.wav" });
    synth.load("<region> sample=dummy.wav");
    REQUIRE( samples(synth) == Samples { "dummy.wav" } );

    synth.load(R"(
        <region> sample=dummy.wav
        <region> sample=dummy.1.wav
        <region> sample=dummy.2.wav
    )");
    REQUIRE( samples(synth) == Samples { "dummy.wav", "dummy.1.wav", "dummy.2.wav" } );
}

TEST_CASE("[Files] Regions without their sample keep their number and never play", "[file]") // 7fbcf054
{
    api::Synth synth;
    addSamples(synth, { "dummy.wav" });
    synth.load(R"(
        <region> sample=dummy.wav
        <region> sample=nonexistent.wav
        <region> sample=nonexistent.wav
        <region> sample=dummy.wav
    )", 1);
    REQUIRE( samples(synth) == Samples { "dummy.wav", "nonexistent.wav", "nonexistent.wav", "dummy.wav" } );
    synth.noteOn(0, 60, 63);
    synth.render();
    REQUIRE( synth.playingSamples() == Samples { "dummy.wav", "dummy.wav" } );
}

TEST_CASE("[Files] Includes", "[file]") // 6bb58ba4
{
    api::Synth synth;
    addSamples(synth, { "dummy.wav", "dummy2.wav", "dummy_subdir.wav" });
    synth.addFile("included.sfz", "<region> sample=dummy.wav");
    synth.addFile("included_2.sfz", "<region> sample=dummy2.wav");
    synth.addFile("subdir/included_subdir.sfz", "<region> sample=dummy_subdir.wav");

    SECTION("One file")
    {
        synth.load("#include \"included.sfz\"");
        REQUIRE( samples(synth) == Samples { "dummy.wav" } );
    }

    SECTION("Two files")
    {
        synth.load("#include \"included.sfz\"\n#include \"included_2.sfz\"");
        REQUIRE( samples(synth) == Samples { "dummy.wav", "dummy2.wav" } );
    }

    SECTION("Two files between comments")
    {
        synth.load("//DUMMY comment\n\n#include \"included.sfz\"\n#include \"included_2.sfz\"\n\n//EOF");
        REQUIRE( samples(synth) == Samples { "dummy.wav", "dummy2.wav" } );
    }

    SECTION("The samples start from the main file, not from the included one")
    {
        synth.load("#include \"subdir/included_subdir.sfz\"");
        REQUIRE( samples(synth) == Samples { "dummy_subdir.wav" } );
    }

    SECTION("Backslashes")
    {
        synth.load("#include \"subdir\\included_subdir.sfz\"");
        REQUIRE( samples(synth) == Samples { "dummy_subdir.wav" } );
    }
}

TEST_CASE("[Files] Define test", "[file]") // 6bb58ba4
{
    api::Synth synth { R"(
        <control>
        #define $KICKKEY 36
        #define $SNAREKEY 38
        #define $HATKEY 42
        #define $vol_db -12

        <region>key=$KICKKEY sample=*sine
        <region>key=$SNAREKEY sample=*sine
        <region>key=$HATKEY sample=*sine
        <region>volume=$vol_db sample=*sine
    )" };
    REQUIRE( synth.numRegions() == 4 );
    REQUIRE( synth.readAll<int32_t>("/region0/key_range") == Keys { 36, 36 } );
    REQUIRE( synth.readAll<int32_t>("/region1/key_range") == Keys { 38, 38 } );
    REQUIRE( synth.readAll<int32_t>("/region2/key_range") == Keys { 42, 42 } );
    REQUIRE( synth.read<float>("/region3/volume") == -12.0f );
}

TEST_CASE("[Files] Group from AVL", "[file]") // 6bb58ba4
{
    api::Synth synth { R"(
        <group> volume=6 key=36
        <region> lovel=1 hivel=26 sample=*sine
        <region> lovel=27 hivel=52 sample=*sine
        <region> lovel=53 hivel=77 sample=*sine
        <region> lovel=78 hivel=102 sample=*sine
        <region> lovel=103 hivel=127 sample=*sine
    )" };
    REQUIRE( synth.numRegions() == 5 );
    const std::vector<std::pair<float, float>> velocities {
        // The ranges have no gap between them
        { 1_norm, 27_norm }, { 27_norm, 53_norm }, { 53_norm, 78_norm }, { 78_norm, 103_norm }, { 103_norm, 127_norm }
    };
    for (int i = 0; i < 5; ++i) {
        REQUIRE( synth.read<float>(region(i, "volume")) == 6.0f );
        REQUIRE( synth.readAll<int32_t>(region(i, "key_range")) == Keys { 36, 36 } );
        requireRange(synth.readAll<float>(region(i, "vel_range")), velocities[i].first, velocities[i].second);
    }
}

TEST_CASE("[Files] Full hierarchy", "[file]") // 6bb58ba4
{
    const bool backslashes = GENERATE(false, true);
    api::Synth synth;
    addSamples(synth, { "Regions/dummy.wav", "Regions/dummy.1.wav" });
    std::string sfz { R"(
        <global> width=40

        <master> pan=30

        <group>
        delay=67
        <region> key=60 sample=Regions/dummy.wav
        <region> key=61 sample=Regions/dummy.1.wav

        <group>
        delay=56
        <region> key=50 sample=Regions/dummy.wav
        <region> key=51 sample=Regions/dummy.1.wav

        <master> pan=-10

        <group>
        delay=47
        <region> key=40 sample=Regions/dummy.wav
        <region> key=41 sample=Regions/dummy.1.wav

        <group>
        delay=36
        <region> key=30 sample=Regions/dummy.wav
        <region> key=31 sample=Regions/dummy.1.wav
    )" };
    if (backslashes)
        std::replace(sfz.begin(), sfz.end(), '/', '\\');

    struct Expected {
        float pan, delay;
        int key;
    };
    const std::vector<Expected> regions {
        { 30.0f, 67.0f, 60 }, { 30.0f, 67.0f, 61 }, { 30.0f, 56.0f, 50 }, { 30.0f, 56.0f, 51 },
        { -10.0f, 47.0f, 40 }, { -10.0f, 47.0f, 41 }, { -10.0f, 36.0f, 30 }, { -10.0f, 36.0f, 31 },
    };

    // The second time, it reloads the same path
    for (int load = 0; load < 2; ++load) {
        synth.load(sfz);
        REQUIRE( synth.numRegions() == 8 );
        for (int i = 0; i < 8; ++i) {
            CAPTURE( i );
            REQUIRE( synth.read<float>(region(i, "width")) == Approx(40.0f) );
            REQUIRE( synth.read<float>(region(i, "pan")) == Approx(regions[i].pan) );
            REQUIRE( synth.read<float>(region(i, "delay")) == regions[i].delay );
            REQUIRE( synth.readAll<int32_t>(region(i, "key_range")) == Keys { regions[i].key, regions[i].key } );
            REQUIRE( synth.read<std::string>(region(i, "sample")) == (i % 2 == 0 ? "Regions/dummy.wav" : "Regions/dummy.1.wav") );
        }
    }
}

TEST_CASE("[Files] Pizz basic", "[file]") // 6bb58ba4
{
    api::Synth synth;
    const Samples paths { "../Samples/pizz/a0_vl4_rr1.wav", "../Samples/pizz/a0_vl4_rr2.wav",
        "../Samples/pizz/a0_vl4_rr3.wav", "../Samples/pizz/a0_vl4_rr4.wav" };
    for (const std::string& path : paths)
        synth.addConstantSample(path.substr(3), 0.1f);

    synth.loadAs("Programs/pizz.sfz", R"(
        <group> lokey=12 hikey=22 lovel=97 pitch_keycenter=21 hicc107=13
        <region> sample=..\Samples\pizz\a0_vl4_rr1.wav hirand=0.250
        <region> sample=..\Samples\pizz\a0_vl4_rr2.wav lorand=0.250 hirand=0.500
        <region> sample=..\Samples\pizz\a0_vl4_rr3.wav lorand=0.500 hirand=0.750
        <region> sample=..\Samples\pizz\a0_vl4_rr4.wav lorand=0.750
    )");
    REQUIRE( samples(synth) == paths );
    for (int i = 0; i < 4; ++i) {
        REQUIRE( synth.readAll<int32_t>(region(i, "key_range")) == Keys { 12, 22 } );
        requireRange(synth.readAll<float>(region(i, "vel_range")), 97_norm, 127_norm);
        REQUIRE( synth.read<int32_t>(region(i, "pitch_keycenter")) == 21 );
        // Up to just below the next value
        requireRange(synth.readAll<float>(region(i, "cc_range107")), 0.0f, 14_norm);
        requireRange(synth.readAll<float>(region(i, "rand_range")), 0.25f * i, 0.25f * (i + 1));
    }
}

TEST_CASE("[Files] Channels", "[file]") // 49d869cd
{
    api::Synth synth;
    synth.addTestFile("mono_sample.wav");
    synth.addTestFile("stereo_sample.wav");
    synth.load(R"(
        <region> key=60 sample=mono_sample.wav
        <region> key=61 sample=stereo_sample.wav
    )");
    const auto difference = [&synth](int key) {
        synth.noteOn(0, key, 127);
        const auto output = synth.renderStereo(20);
        synth.allSoundOff();
        REQUIRE( api::peak(output.left) > 0.01f );
        return api::maxDifference(output.left, output.right);
    };
    REQUIRE( difference(60) == 0.0f );
    REQUIRE( difference(61) > 1e-3f );
}

TEST_CASE("[Files] Generators and wavetables", "[file]") // #1041
{
    api::Synth synth;
    for (const char* path : { "ramp_wave.wav", "wavetables/surge.wav", "short_non_wavetable.wav", "snare.wav" })
        synth.addTestFile(path);

    synth.load(R"(
        <global> pitch_keytrack=0
        <region> key=0 sample=*sine
        <region> key=1 sample=*sine oscillator_multi=3 oscillator_detune=50
        <region> key=2 sample=ramp_wave.wav oscillator=on
        <region> key=3 sample=ramp_wave.wav oscillator=on oscillator_multi=3 oscillator_detune=50
        <region> key=4 sample=ramp_wave.wav oscillator=off
        <region> key=5 sample=ramp_wave.wav oscillator=off oscillator_multi=3 oscillator_detune=50
        <region> key=6 sample=wavetables/surge.wav
        <region> key=7 oscillator=auto sample=wavetables/surge.wav
        <region> key=8 sample=short_non_wavetable.wav
        <region> key=9 sample=snare.wav
        <region> key=10 sample=*sine oscillator_multi=1
        <region> key=11 sample=*sine oscillator_multi=2 oscillator_mod_depth=100
    )");
    REQUIRE( sounds(synth, 12) == std::vector<Sound> {
        Sound::MonoOscillator, Sound::StereoOscillator, Sound::MonoOscillator, Sound::StereoOscillator,
        Sound::Sample, Sound::Sample,
        Sound::MonoOscillator, Sound::MonoOscillator, // A short file with the tags of a wavetable
        Sound::Sample, // A short file without them
        Sound::Sample, // A long file
        Sound::MonoOscillator, Sound::MonoOscillator, // 2 oscillators modulate each other
    } );
}

TEST_CASE("[Files] Embedded wavetables", "[file]") // #1041
{
    // Keep the data of the samples, for other regions
    std::istringstream file { api::readTestFile("wavetables_embedded.sfz") };
    std::string samples;
    for (std::string line; std::getline(file, line);) {
        if (line.rfind("<region>", 0) != 0)
            samples += line + "\n";
    }

    api::Synth synth { R"(
        <global> pitch_keytrack=0
        <region> key=0 sample=ramp_wave.wav oscillator=on
        <region> key=1 sample=ramp_wave.wav oscillator=on oscillator_multi=3 oscillator_detune=50
        <region> key=2 sample=ramp_wave.wav oscillator=off
        <region> key=3 sample=ramp_wave.wav oscillator=off oscillator_multi=3 oscillator_detune=50
        <region> key=4 sample=wavetables/surge.wav
        <region> key=5 oscillator=auto sample=wavetables/surge.wav
        <region> key=6 sample=short_non_wavetable.wav
    )" + samples };
    REQUIRE( synth.numRegions() == 7 );
    REQUIRE( sounds(synth, 7) == std::vector<Sound> {
        Sound::MonoOscillator, Sound::StereoOscillator, Sound::Sample, Sound::Sample,
        Sound::MonoOscillator, Sound::MonoOscillator, Sound::Sample
    } );
}

TEST_CASE("[Files] wrong (overlapping) replacement for defines", "[file]") // 19759d04
{
    // Sforzando 1.961 replaces the shorter matching name too, and accepts
    // without warning the text that is left, e.g. `key=57Edge`
    api::Synth synth { R"(
        #define $KeyCrash2Edge     52 // Crash Cymbal 2 (Edge)
        #define $KeyCrash2     57 // Crash Cymbal 2 (Bow)
        #define $Param     10 // Opcode parameter replacement

        <region> key=$KeyCrash2Edge sample=*sine
        <region> key=$KeyCrash2 sample=*sine
        <region> amplitude_oncc$Param=34 sample=*sine
    )" };
    REQUIRE( synth.numRegions() == 3 );
    REQUIRE( synth.readAll<int32_t>("/region0/key_range") == Keys { 57, 57 } );
    REQUIRE( synth.readAll<int32_t>("/region1/key_range") == Keys { 57, 57 } );
    REQUIRE( synth.read<float>("/region2/amplitude_cc10") == Approx(34.0f) );
}

TEST_CASE("[Files] Default path", "[file]") // 55f1fa2c
{
    api::Synth synth;
    addSamples(synth, { "DefaultPath/SubPath1/sample1.wav", "DefaultPath/SubPath2/sample2.wav" });

    SECTION("Backslashes")
    {
        addSamples(synth, { "Xylo/Subfolder/closedhat.wav" });
        synth.load(R"(
            <control>
            default_path=Xylo\Subfolder\

            <region> sample=closedhat.wav
        )");
        REQUIRE( samples(synth) == Samples { "Xylo/Subfolder/closedhat.wav" } );
    }

    SECTION("A new header resets it, and so does a new load")
    {
        const Samples expected { "DefaultPath/SubPath1/sample1.wav", "DefaultPath/SubPath2/sample2.wav",
            "DefaultPath/SubPath1/sample1.wav", "DefaultPath/SubPath2/sample2.wav" };
        synth.load(R"(
            <region> sample=DefaultPath/SubPath1/sample1.wav

            <control> default_path=DefaultPath\SubPath2\
            <region> sample=sample2.wav

            <control> default_path=DefaultPath/SubPath1/sample
            <region> sample=1.wav

            <control> // New control headers reset the default path
            <region> sample=DefaultPath/SubPath2/sample2.wav
        )");
        REQUIRE( samples(synth) == expected );

        synth.load(R"(
            <control> default_path=DefaultPath/SubPath1/
            <region> sample=sample1.wav
        )");
        synth.load("<region> sample=DefaultPath/SubPath2/sample2.wav");
        REQUIRE( samples(synth) == Samples { "DefaultPath/SubPath2/sample2.wav" } );
    }

    SECTION("Generators ignore it")
    {
        synth.load(R"(
            <control> default_path=DefaultPath/SubPath1
            <region> sample=*sine
        )");
        REQUIRE( samples(synth) == Samples { "*sine" } );
    }

    SECTION("It changes for each included mapping")
    {
        synth.addFile("Includes/default_path_map1.sfz", "<group>\n<region> sample=sample1.wav key=36\n");
        synth.addFile("Includes/default_path_map2.sfz", "<group>\n<region> sample=sample2.wav key=37\n");
        synth.load(R"(
            <control>
            #define $SAMPLES DefaultPath

            <control>
            default_path=$SAMPLES/SubPath1/
            #include "Includes/default_path_map1.sfz"

            <control>
            default_path=$SAMPLES/SubPath2/
            #include "Includes/default_path_map2.sfz"
        )");
        REQUIRE( samples(synth) == Samples { "DefaultPath/SubPath1/sample1.wav", "DefaultPath/SubPath2/sample2.wav" } );
    }
}

TEST_CASE("[Files] Default path overridden for each included mapping with absolute paths", "[file]") // #1351
{
    api::Synth synth;
    addSamples(synth, { "/kit/SubPath1/sample1.wav", "/kit/SubPath2/sample2.wav" });
    synth.addFile("/kit/Includes/default_path_map1.sfz", "<group>\n<region> sample=sample1.wav key=36\n");
    synth.addFile("/kit/Includes/default_path_map2.sfz", "<group>\n<region> sample=sample2.wav key=37\n");
    synth.loadAs("/other/main.sfz", R"(
        <control>
        #define $USERPATH /kit
        <control>
        default_path=$USERPATH/SubPath1/
        #include "$USERPATH/Includes/default_path_map1.sfz"
        <control>
        default_path=$USERPATH/SubPath2/
        #include "$USERPATH/Includes/default_path_map2.sfz"
    )");
    REQUIRE( samples(synth) == Samples { "/kit/SubPath1/sample1.wav", "/kit/SubPath2/sample2.wav" } );
}

TEST_CASE("[Files] The initial values of the controllers", "[file][cc]") // 8e39ffc1
{
    api::Synth synth;
    const auto requireValues = [&synth](const std::string& path, const std::string& sfz, float cc61, float cc142) {
        synth.loadAs(path, sfz);
        synth.render();
        REQUIRE( synth.read<float>("/cc61/value") == Approx(cc61) );
        REQUIRE( synth.read<float>("/cc142/value") == Approx(cc142) );
    };
    requireValues("cc.sfz", "<control> set_cc61=122 <control> set_cc142=63 <region> sample=*sine", 122_norm, 63_norm);
    requireValues("hdcc.sfz", "<control> set_hdcc61=0.1234 <control> set_hdcc142=0.5678 <region> sample=*sine", 0.1234f, 0.5678f);
    requireValues("realcc.sfz", "<control> set_realcc61=0.4321 <control> set_realcc142=0.8765 <region> sample=*sine", 0.4321f, 0.8765f);
}

TEST_CASE("[Files] Note and octave offsets", "[file]") // ed7d5369
{
    api::Synth synth { R"(
        <control> note_offset=1
        <region> key=63 sample=*sine
        <region> lokey=50 hikey=55 pitch_keycenter=50 sample=*sine
        <region> lokey=40 hikey=44 pitch_keycenter=40 xfin_lokey=36 xfin_hikey=40 xfout_lokey=44 xfout_hikey=48 sample=*sine
        <control> note_offset=-1
        <region> key=63 sw_lokey=24 sw_hikey=28 sw_last=25 sw_up=25 sw_down=25 sw_previous=62 sample=*sine
        <control> note_offset=1 octave_offset=1
        <region> key=63 sample=*sine
        <control> note_offset=-1 octave_offset=-1
        <region> key=63 sample=*sine
        <control> // Check that this does not reset either note or octave offset
        <region> key=63 sample=*sine
    )" };
    REQUIRE( synth.numRegions() == 7 );
    const auto keys = [&synth](int number) { return synth.readAll<int32_t>(region(number, "key_range")); };
    const auto keycenter = [&synth](int number) { return synth.read<int32_t>(region(number, "pitch_keycenter")); };

    REQUIRE( keys(0) == Keys { 64, 64 } );
    REQUIRE( keycenter(0) == 64 );
    REQUIRE( synth.readAll<int32_t>("/region0/xfin_key_range") == Keys { 0, 0 } );
    REQUIRE( synth.readAll<int32_t>("/region0/xfout_key_range") == Keys { 127, 127 } );

    REQUIRE( keys(1) == Keys { 51, 56 } );
    REQUIRE( keycenter(1) == 51 );

    REQUIRE( keys(2) == Keys { 41, 45 } );
    REQUIRE( keycenter(2) == 41 );
    REQUIRE( synth.readAll<int32_t>("/region2/xfin_key_range") == Keys { 37, 41 } );
    REQUIRE( synth.readAll<int32_t>("/region2/xfout_key_range") == Keys { 45, 49 } );

    // The switches don't move
    REQUIRE( keys(3) == Keys { 62, 62 } );
    REQUIRE( synth.read<int32_t>("/region3/sw_last") == 25 );
    REQUIRE( synth.read<int32_t>("/region3/sw_up") == 25 );
    REQUIRE( synth.read<int32_t>("/region3/sw_down") == 25 );
    REQUIRE( synth.read<int32_t>("/region3/sw_previous") == 62 );

    REQUIRE( keys(4) == Keys { 76, 76 } );
    REQUIRE( keycenter(4) == 76 );
    REQUIRE( keys(5) == Keys { 50, 50 } );
    REQUIRE( keycenter(5) == 50 );
    REQUIRE( keys(6) == Keys { 50, 50 } );
    REQUIRE( keycenter(6) == 50 );
}

TEST_CASE("[Files] Off modes", "[file]") // 92aaa2a1
{
    api::Synth synth;
    synth.setSamplesPerBlock(256);
    synth.addConstantSample("constant.wav", 1.0f);
    synth.load(R"(
        <region> group=1 off_by=2 key=64 off_mode=fast ampeg_release=0.1 sample=constant.wav
        <region> group=1 off_by=2 key=64 off_mode=normal ampeg_release=0.1 sample=constant.wav
        <region> group=2 key=63 off_mode=normal ampeg_release=0.1 sample=constant.wav
    )");
    const auto soundingRegions = [&synth] {
        std::vector<int> regions;
        for (int slot : synth.voiceSlots())
            regions.push_back(synth.read<int32_t>("/voice" + std::to_string(slot) + "/region"));

        std::sort(regions.begin(), regions.end());
        return regions;
    };
    synth.noteOn(0, 64, 63);
    synth.render();
    REQUIRE( soundingRegions() == std::vector<int> { 0, 1 } );
    synth.noteOn(100, 63, 63);
    synth.render();
    REQUIRE( soundingRegions() == std::vector<int> { 0, 1, 2 } );
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.render(12); // Not enough for the release of the "normal" one
    REQUIRE( soundingRegions() == std::vector<int> { 1, 2 } );
    synth.renderSeconds(0.2f);
    REQUIRE( soundingRegions() == std::vector<int> { 2 } );
}

TEST_CASE("[Files] Looped regions taken from files and possibly overriden", "[file][loop]") // 3608b314
{
    api::Synth synth;
    synth.addTestFile("looped_flute.wav");
    synth.load(R"(
        <region> sample=looped_flute.wav
        <region> loop_mode=no_loop sample=looped_flute.wav
        <region> loop_start=4 loop_end=124 sample=looped_flute.wav
    )");
    REQUIRE( synth.read<std::string>("/region0/loop_mode") == "loop_continuous" );
    REQUIRE( synth.read<std::string>("/region1/loop_mode") == "no_loop" );
    REQUIRE( synth.read<std::string>("/region2/loop_mode") == "loop_continuous" );
    using Frames = std::vector<int64_t>;
    REQUIRE( synth.readAll<int64_t>("/region0/loop_range") == Frames { 77554, 186581 } );
    REQUIRE( synth.readAll<int64_t>("/region1/loop_range") == Frames { 77554, 186581 } );
    REQUIRE( synth.readAll<int64_t>("/region2/loop_range") == Frames { 4, 124 } );
}

TEST_CASE("[Files] Looped regions can start at 0", "[file][loop]") // #378
{
    api::Synth synth;
    synth.addTestFile("wavetable_with_loop_at_endings.wav");
    synth.load("<region> sample=wavetable_with_loop_at_endings.wav");
    REQUIRE( synth.read<std::string>("/region0/loop_mode") == "loop_continuous" );
    REQUIRE( synth.readAll<int64_t>("/region0/loop_range") == std::vector<int64_t> { 0, synth.read<int64_t>("/region0/end") } );
}

TEST_CASE("[Files] Release triggers automatically sets the loop mode", "[file][release][loop]") // #379
{
    api::Synth synth;
    synth.addConstantSample("kick.wav", 0.1f);
    synth.addTestFile("looped_flute.wav");
    synth.load(R"(
        <region> sample=kick.wav pitch_keycenter=69 loop_mode=loop_sustain trigger=release
        <region> sample=kick.wav pitch_keycenter=69 loop_mode=loop_sustain trigger=release_key
        <region> sample=kick.wav pitch_keycenter=69 trigger=release loop_mode=loop_sustain
        <region> sample=kick.wav pitch_keycenter=69 trigger=release_key loop_mode=loop_sustain
        <region> sample=looped_flute.wav pitch_keycenter=69 trigger=release_key
        <region> sample=kick.wav pitch_keycenter=69 trigger=release_key // These are normal and set to one_shot
        <region> sample=kick.wav pitch_keycenter=69 trigger=release
    )");
    Samples modes;
    for (int i = 0; i < synth.numRegions(); ++i)
        modes.push_back(synth.read<std::string>(region(i, "loop_mode")));

    REQUIRE( modes == Samples { "loop_sustain", "loop_sustain", "loop_sustain", "loop_sustain",
        "loop_continuous", "one_shot", "one_shot" } );
}

TEST_CASE("[Files] Labels", "[file]") // #174
{
    api::Synth synth;
    synth.load(R"(
        <control>
        label_cc54=Gain
        label_cc2=Other
        label_key12=Cymbals
        label_key65=Crash
        label_key128=Ignored
        <region> sample=*sine
    )");
    REQUIRE( synth.read<std::string>("/key12/label") == "Cymbals" );
    REQUIRE( synth.read<std::string>("/key65/label") == "Crash" );
    REQUIRE_FALSE( synth.replied("/key128/label") );
    REQUIRE( synth.read<std::string>("/cc54/label") == "Gain" );
    REQUIRE( synth.read<std::string>("/cc2/label") == "Other" );

    // The last one wins
    synth.load(R"(
        <control> label_key60=Baz label_key60=Quux
        <control> label_cc20=Foo label_cc20=Bar
        <region> sample=*sine
    )");
    REQUIRE( synth.read<std::string>("/key60/label") == "Quux" );
    REQUIRE( synth.read<std::string>("/cc20/label") == "Bar" );
    REQUIRE( synth.read<OSC>("/key12/label") == OSC::None );
}

TEST_CASE("[Files] Key center from audio file", "[file]") // #362
{
    api::Synth synth;

    SECTION("Files")
    {
        for (const char* path : { "root_key_38.wav", "root_key_62.wav", "root_key_38.flac", "root_key_62.flac" })
            synth.addTestFile(path);

        synth.load(R"(
            <group> pitch_keycenter=sample oscillator=off
            <region> sample=root_key_38.wav
            <region> sample=root_key_62.wav
            <region> sample=root_key_38.flac
            <region> sample=root_key_62.flac
            <region> pitch_keycenter=10 sample=root_key_62.flac
            <region> key=10 sample=root_key_62.flac
        )");
    }

    SECTION("Embedded data, with the same regions")
    {
        synth.addTestFile("sample_keycenter_embedded.sfz");
        synth.loadFile("sample_keycenter_embedded.sfz");
    }

    std::vector<int> keycenters;
    for (int i = 0; i < synth.numRegions(); ++i)
        keycenters.push_back(synth.read<int32_t>(region(i, "pitch_keycenter")));

    REQUIRE( keycenters == std::vector<int> { 38, 62, 38, 62, 10, 62 } );
}

TEST_CASE("[Files] Unused samples are cleared on reloading", "[file]") // #1007
{
    api::Synth synth;
    synth.addConstantSample("kick.wav", 0.1f);
    synth.load(R"(
        <region> sample=*sine
        <region> sample=kick.wav
    )");
    REQUIRE( synth.numPreloadedSamples() == 1 );
    synth.load("<region> sample=*sine");
    REQUIRE( synth.numPreloadedSamples() == 0 );
}

TEST_CASE("[Files] Lists the files that a load did not find", "[file]") // #1472
{
    api::Synth synth;

    SECTION("Samples, once each, with the opcodes that they inherit")
    {
        synth.addConstantSample("present.wav", 0.1f);
        synth.load(R"(
            <control> default_path=Kit\
            <global> sample=global.wav
            <region> key=60
            <region> key=61
            <group> sample=group.wav
            <region> key=62
            <region> key=63 sample=*sine
            <control> default_path=
            <region> key=64 sample=present.wav
            <region> key=65 sample=embedded.wav
            <sample> name=embedded.wav base64data=UklGRiYAAABXQVZFZm10IBAAAAABAAEARKwAAIhYAQACABAAZGF0YQIAAAAAQA==
        )", 2);
        REQUIRE( synth.missingFiles() == Samples { "Kit/global.wav", "Kit/group.wav" } );
        REQUIRE( synth.numRegions() == 6 );
    }

    SECTION("Included files, even if the load fails")
    {
        REQUIRE_FALSE( synth.tryLoad("main.sfz", R"(
            #include "regions.sfzh"
            #include "regions.sfzh"
        )") );
        REQUIRE( synth.missingFiles() == Samples { "regions.sfzh" } );
    }

    SECTION("Nothing once the files are there")
    {
        synth.load("<region> sample=late.wav", 1);
        REQUIRE( synth.missingFiles() == Samples { "late.wav" } );
        synth.addConstantSample("late.wav", 0.1f);
        synth.load("<region> sample=late.wav");
        REQUIRE( synth.numRegions() == 1 );
    }
}

TEST_CASE("[Files] NewDrums: disappearing CCs (#1077)", "[file][cc]") // #1181
{
    api::Synth synth;
    synth.addTestFile("newdrums_flat.sfz");
    synth.addConstantSample("kick.wav", 0.1f);
    synth.loadFile("newdrums_flat.sfz");
    REQUIRE( synth.numRegions() > 0 );
    REQUIRE( synth.slots("/cc/slots") == std::vector<int> {
        4, 7, 10, 130,
        201, 221, 242, 262, 283,
        304, 325, 346, 367,
        451, 452, 453, 454, 455, 456, 457,
        471, 472, 473, 474, 475, 476, 477, 478, 479,
        496, 497, 498, 499, 500,
    } );
}

TEST_CASE("[Files] Regions of sample files without frames never play", "[file]") // #1487
{
    api::Synth synth;

    SECTION("File")
    {
        synth.addSample("empty.wav", {});
        synth.load(R"(
            <region> key=60 sample=*sine
            <region> key=60 sample=empty.wav
            <region> key=60 sample=empty.wav loop_mode=loop_continuous
        )");
    }

    SECTION("Embedded sample data")
    {
        synth.load(R"(
            <region> key=60 sample=*sine
            <region> key=60 sample=empty_embedded.wav
            <region> key=60 sample=garbage_embedded.wav
            <sample> name=empty_embedded.wav base64data=UklGRiQAAABXQVZFZm10IBAAAAABAAEARKwAAIhYAQACABAAZGF0YQAAAAA=
            <sample> name=garbage_embedded.wav base64data=AAAAAAAAAAAA
        )", 2);
    }

    REQUIRE( synth.numRegions() == 3 );
    synth.noteOn(0, 60, 100);
    synth.render(4);
    REQUIRE( synth.playingSamples() == Samples { "*sine" } );
}

TEST_CASE("[Files] A new load reads the sample files' headers again", "[file]") // #1393
{
    api::Synth synth;
    const std::string sfz { R"(
        <region> key=60 sample=a.wav
        <region> key=61 sample=a.wav
    )" };
    synth.addSample("a.wav", std::vector<float>(1000, 0.5f));
    synth.loadAs("first.sfz", sfz);
    REQUIRE( synth.read<int64_t>("/region0/end") == 999 );
    REQUIRE( synth.read<int64_t>("/region1/end") == 999 );

    synth.addSample("a.wav", std::vector<float>(2000, 0.5f));
    synth.loadAs("second.sfz", sfz);
    REQUIRE( synth.read<int64_t>("/region0/end") == 1999 );
    REQUIRE( synth.read<int64_t>("/region1/end") == 1999 );
}

TEST_CASE("[Files] Embedded samples with the same name in two instruments", "[file]") // #1434
{
    // 12 frames of 8 bits
    const std::string constant { "UklGRjAAAABXQVZFZm10IBAAAAABAAEAQB8AAEAfAAABAAgAZGF0YQwAAADAwMDAwMDAwMDAwMA=" };
    const std::string silence { "UklGRjAAAABXQVZFZm10IBAAAAABAAEAQB8AAEAfAAABAAgAZGF0YQwAAACAgICAgICAgICAgIA=" };
    // Both are loaded at once, as they share the files that they decoded
    const std::string sfz { "<region> key=60 sample=shared_name.wav\n<sample> name=shared_name.wav base64data=" };
    api::Synth loud { sfz + constant };
    api::Synth quiet { sfz + silence };
    for (api::Synth* synth : { &loud, &quiet })
        synth->noteOn(0, 60, 127);

    REQUIRE( api::peak(loud.render()) > 0.1f );
    REQUIRE( api::peak(quiet.render()) < 0.01f );
}
