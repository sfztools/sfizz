// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <string>
#include <vector>

static std::string exportString(const std::string& sfz, sfizz_export_mode_t mode)
{
    api::Synth synth { sfz };
    return synth.exportSfz(mode);
}

TEST_CASE("[SfzExport] Layout of each mode") // #1383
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

TEST_CASE("[SfzExport] Regions without their sample are written back") // #1487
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

TEST_CASE("[SfzExport] Control hints") // #1383
{
    const std::string sfz = R"(
        <control> hint_min_samplerate=96000 hint_stealing=first hint_sustain_cancels_release=on
        hint_release_voices_yield=off hint_self_choke=cakewalk
        <region> sample=*sine
    )";

    for (sfizz_export_mode_t mode : { SFIZZ_EXPORT_FLAT, SFIZZ_EXPORT_GROUPS_ONLY, SFIZZ_EXPORT_ORIGINAL_STRUCTURE }) {
        REQUIRE(exportString(sfz, mode) ==
            "<control> hint_stealing=first hint_release_voices_yield=off hint_sustain_cancels_release=on hint_self_choke=cakewalk hint_min_samplerate=96000\n"
            "<region> sample=*sine\n");
    }
}

TEST_CASE("[SfzExport] Sample paths are relative to the saved file") // #1383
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
