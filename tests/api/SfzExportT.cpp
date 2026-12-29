// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <catch2/generators/catch_generators.hpp>
#include <algorithm>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

static std::string exportString(const std::string& sfz, sfizz_export_mode_t mode)
{
    api::Synth synth { sfz };
    return synth.exportSfz(mode);
}

TEST_CASE("[SfzExport] Layout of each mode", "[export]") // #1383
{
    const std::string sfz = R"(
        <control> label_cc20=Brightness set_cc20=64
        <global> volume=-3
        <master> pan=10
        <group> lokey=60 hikey=62 cutoff=500
        <region> sample=*sine pitch_keycenter=61
        <region> sample=*sine pitch_keycenter=62
        <group> lokey=63 hikey=65 cutoff=500
        <region> sample=*saw
    )";

    SECTION("Flat")
    {
        REQUIRE(exportString(sfz, SFIZZ_EXPORT_FLAT) ==
            "<control> set_hdcc20=0.503937 label_cc20=Brightness\n"
            "<region> sample=*sine lokey=60 hikey=62 volume=-3 pan=10 fil1_type=lpf_2p cutoff1=500 pitch_keycenter=61\n"
            "<region> sample=*sine lokey=60 hikey=62 volume=-3 pan=10 fil1_type=lpf_2p cutoff1=500 pitch_keycenter=62\n"
            "<region> sample=*saw lokey=63 hikey=65 volume=-3 pan=10 fil1_type=lpf_2p cutoff1=500\n");
    }

    SECTION("Groups only")
    {
        REQUIRE(exportString(sfz, SFIZZ_EXPORT_GROUPS_ONLY) ==
            "<control> set_hdcc20=0.503937 label_cc20=Brightness\n"
            "<group> sample=*sine lokey=60 hikey=62 volume=-3 pan=10 fil1_type=lpf_2p cutoff1=500\n"
            "<region> pitch_keycenter=61\n"
            "<region> pitch_keycenter=62\n"
            "<group>\n"
            "<region> sample=*saw lokey=63 hikey=65 volume=-3 pan=10 fil1_type=lpf_2p cutoff1=500\n");
    }

    SECTION("Original structure")
    {
        REQUIRE(exportString(sfz, SFIZZ_EXPORT_ORIGINAL_STRUCTURE) ==
            "<control> set_hdcc20=0.503937 label_cc20=Brightness\n"
            "<global>\n"
            "<master> volume=-3 pan=10 fil1_type=lpf_2p cutoff1=500\n"
            "<group> sample=*sine lokey=60 hikey=62\n"
            "<region> pitch_keycenter=61\n"
            "<region> pitch_keycenter=62\n"
            "<group>\n"
            "<region> sample=*saw lokey=63 hikey=65\n");
    }
}

TEST_CASE("[SfzExport] Regions without their sample are written back", "[export]") // #1487
{
    api::Synth original;
    original.load(R"(
        <region> sample=*sine key=60
        <region> sample=missing.wav key=61 loop_mode=loop_continuous loop_start=10 loop_end=20
        <region> sample=missing.wav key=62 eq1_gain=3
        <region> sample=*saw key=63
    )", 1);
    api::Synth synth;
    synth.load(original.exportSfz(SFIZZ_EXPORT_FLAT), 1);
    REQUIRE( synth.numRegions() == 4 );
    REQUIRE( synth.read<std::string>("/region1/sample") == "missing.wav" );
    REQUIRE( synth.readAll<int64_t>("/region1/loop_range") == std::vector<int64_t> { 10, 20 } );
    REQUIRE( synth.read<std::string>("/region2/sample") == "missing.wav" );
    REQUIRE( synth.read<float>("/region2/eq0/gain") == 3.0f );
    REQUIRE( synth.read<std::string>("/region3/sample") == "*saw" );
}

TEST_CASE("[SfzExport] Control hints", "[export]") // #1383
{
    const std::string sfz = R"(
        <control> hint_min_samplerate=96000 hint_stealing=first hint_sustain_cancels_release=on
        hint_note_off_releases_oldest=on hint_release_voices_yield=off hint_self_choke=cakewalk
        <region> sample=*sine
    )";

    for (sfizz_export_mode_t mode : { SFIZZ_EXPORT_FLAT, SFIZZ_EXPORT_GROUPS_ONLY, SFIZZ_EXPORT_ORIGINAL_STRUCTURE }) {
        REQUIRE(exportString(sfz, mode) ==
            "<control> hint_stealing=first hint_release_voices_yield=off hint_sustain_cancels_release=on hint_note_off_releases_oldest=on hint_self_choke=cakewalk hint_min_samplerate=96000\n"
            "<region> sample=*sine\n");
    }
}

TEST_CASE("[SfzExport] CC11 defaults round-trip in both levels modes", "[export]")
{
    for (bool legacyLevels : { false, true }) {
        CAPTURE(legacyLevels);
        api::Synth synth;
        synth.setOption("/legacy_levels", legacyLevels);
        synth.load("<region> sample=*sine");
        REQUIRE(synth.exportSfz(SFIZZ_EXPORT_FLAT) == "<region> sample=*sine\n");

        for (int value : { 0, 64, 127 }) {
            CAPTURE(value);
            api::Synth original;
            original.setOption("/legacy_levels", legacyLevels);
            original.load("<control> set_cc11=" + std::to_string(value) + " <region> sample=*sine");
            api::Synth reloaded;
            reloaded.setOption("/legacy_levels", legacyLevels);
            reloaded.load(original.exportSfz(SFIZZ_EXPORT_FLAT));
            reloaded.render();
            REQUIRE(reloaded.read<float>("/cc11/value") == Approx(value / 127.0f));
            REQUIRE(reloaded.read<float>("/cc11/default") == Approx(value / 127.0f));
        }
    }
}

TEST_CASE("[SfzExport] CC11 export uses the load-time levels mode", "[export]")
{
    SECTION("Toggle after load")
    {
        const std::string sfz = "<region> sample=*sine";
        for (bool loadedLegacy : { false, true }) {
            CAPTURE(loadedLegacy);
            api::Synth synth;
            synth.setOption("/legacy_levels", loadedLegacy);
            synth.load(sfz);
            synth.setOption("/legacy_levels", !loadedLegacy);
            REQUIRE(synth.exportSfz(SFIZZ_EXPORT_FLAT) == sfz + "\n");
        }
    }

    SECTION("Empty instrument")
    {
        api::Synth synth;
        synth.setOption("/legacy_levels", true);
        REQUIRE(synth.exportSfz(SFIZZ_EXPORT_FLAT).empty());
    }

    SECTION("Failed load")
    {
        api::Synth synth;
        synth.setOption("/legacy_levels", true);
        REQUIRE_FALSE(synth.tryLoad("empty.sfz", "<control> label_cc1=Foo"));
        REQUIRE(synth.exportSfz(SFIZZ_EXPORT_FLAT).empty());
    }
}

TEST_CASE("[SfzExport] Sample paths are relative to the saved file", "[export]") // #1383
{
    api::Synth synth;
    synth.addConstantSample("Kit/kick.wav", 0.1f);
    synth.loadAs("Kit/kit.sfz", R"(
        <control> default_path=../Kit/
        <region> sample=kick.wav
        <region> sample=*sine
    )");
    REQUIRE( synth.exportSfz(SFIZZ_EXPORT_FLAT, "Kit/saved.sfz") == "<region> sample=kick.wav\n<region> sample=*sine\n" );
    REQUIRE( synth.exportSfz(SFIZZ_EXPORT_FLAT, "saved.sfz") == "<region> sample=Kit/kick.wav\n<region> sample=*sine\n" );
}

TEST_CASE("[SfzExport] The saved modulations and curves sound the same", "[export]")
{
    // The internal test on the snippets also reads these instruments, and
    // requires that the first export has all the modulations
    const std::string sfz = GENERATE(as<std::string> {},
        R"(
            <region> key=60 sample=*saw oscillator_multi=3 oscillator_detune=10 cutoff=1000
            amplitude_oncc20=59 amplitude_curvecc20=3 pitch_oncc42=71 pitch_smoothcc42=32
            pan_oncc36=12.5 pan_stepcc36=1.9 width_oncc425=29 position_oncc21=20 volume_oncc22=-3
            pitch_oncc131=100 pitch_oncc133=-50 pitch_oncc134=20
        )",
        R"(
            <region> key=60 sample=*saw cutoff=100 fil1_gain_oncc3=5 fil1_gain_stepcc3=0.75 fil1_type=pkf_2p
            cutoff2=300 cutoff2_cc2=100 cutoff2_curvecc2=2 cutoff2_chanaft=100
            cutoff3=2000 resonance3=-1 resonance3_oncc1=2 resonance3_smoothcc1=10
            eq1_gain_oncc2=5 eq1_gain_stepcc2=0.75 eq2_freq_oncc3=300 eq2_freq_curvecc3=3 eq2_gain=6
            eq3_bw_oncc1=2 eq3_bw_smoothcc1=10 eq3_gain=6
        )",
        R"(
            <region> key=60 sample=*saw oscillator_multi=3 oscillator_detune=10
            fil1_type=pkf_2p cutoff=500 cutoff2=2000 eq1_gain=3 eq2_gain=3 eq3_gain=3
            lfo1_freq=1 lfo1_cutoff1=100 lfo1_resonance2=5 lfo1_fil1gain=-1 lfo1_eq1bw=1
            lfo1_eq2freq=200 lfo1_eq3gain=3 lfo1_pan=10 lfo1_width=10 lfo1_position=10
            eg1_time1=0.1 eg1_level1=1 eg1_sustain=1 eg1_cutoff1=100 eg1_resonance=3 eg1_fil1gain=-1 eg1_eq1bw=1
            eg1_eq2freq=200 eg1_eq3gain=3 eg1_pan=10 eg1_width=10 eg1_position=10
        )",
        R"(
            <global> key=60 sample=*saw cutoff=500
            <region> amplfo_freq=10 amplfo_depth=3 amplfo_depth_oncc1=2 amplfo_freq_oncc1=5
            amplfo_depthchanaft=1 amplfo_freqchanaft=2 amplfo_depthpolyaft=1 amplfo_freqpolyaft=2
            <region> pitchlfo_freq=5 pitchlfo_depth=100 pitchlfo_depth_oncc2=100 pitchlfo_freq_oncc2=2
            pitchlfo_depthchanaft=10 pitchlfo_freqchanaft=2 pitchlfo_depthpolyaft=10 pitchlfo_freqpolyaft=2
            <region> fillfo_freq=5 fillfo_depth=100 fillfo_depth_oncc3=-360 fillfo_freq_oncc3=2
            fillfo_depthchanaft=100 fillfo_freqchanaft=2 fillfo_depthpolyaft=100 fillfo_freqpolyaft=2
            <region> pitcheg_attack=0.1 pitcheg_depth_oncc2=1200
            <region> fileg_attack=0.1 fileg_depth_oncc3=-3600
        )",
        R"(
            <curve> curve_index=7 v000=0 v063=0.2 v127=1
            <region> key=60 sample=*saw amp_velcurve_6=0.4 amp_velcurve_064=0.9 amp_velcurve_127=0.5
            amplitude_oncc20=50 amplitude_curvecc20=7
            eg1_time1=1 eg1_level1=1 eg1_curve1=7 eg1_sustain=1 eg1_pitch=100
        )");

    // The words of each line, sorted, as the order of the opcodes changes with
    // the one of the modulations
    const auto sortedLines = [](const std::string& text) {
        std::istringstream stream { text };
        std::vector<std::vector<std::string>> lines;
        for (std::string line; std::getline(stream, line);) {
            std::istringstream words { line };
            lines.emplace_back(std::istream_iterator<std::string> { words }, std::istream_iterator<std::string> {});
            std::sort(lines.back().begin(), lines.back().end());
        }
        return lines;
    };

    const auto play = [](api::Synth& synth) {
        const auto sendControllers = [&synth](int value) {
            for (int number : { 1, 2, 3, 20, 21, 22, 36, 42 })
                synth.cc(0, number, value);
        };

        synth.hdcc(0, 425, 0.7f);
        synth.channelAftertouch(0, 80);
        synth.polyAftertouch(0, 60, 70);
        std::vector<api::Synth::Stereo> outputs;
        for (int velocity : { 3, 80 }) {
            synth.allSoundOff();
            sendControllers(90);
            synth.noteOn(0, 60, velocity);
            outputs.push_back(synth.renderStereo(10));
            // The smoothing shows when they move
            sendControllers(30);
            outputs.push_back(synth.renderStereo(10));
        }
        return outputs;
    };

    api::Synth original { sfz };
    const std::string flat = original.exportSfz(SFIZZ_EXPORT_FLAT);
    CAPTURE( flat );
    const auto expected = play(original);
    REQUIRE( api::peak(expected.back()) > 0.01f );
    for (sfizz_export_mode_t mode : { SFIZZ_EXPORT_FLAT, SFIZZ_EXPORT_GROUPS_ONLY, SFIZZ_EXPORT_ORIGINAL_STRUCTURE }) {
        api::Synth reloaded { original.exportSfz(mode) };
        REQUIRE( sortedLines(reloaded.exportSfz(SFIZZ_EXPORT_FLAT)) == sortedLines(flat) );
        const auto actual = play(reloaded);
        for (size_t i = 0; i < expected.size(); ++i)
            REQUIRE( api::maxDifference(actual[i], expected[i]) < 1e-3f );
    }
}
