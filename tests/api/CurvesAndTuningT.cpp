// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// The curves, the offsets of the notes and the keyboard mappings

#include "ApiHelpers.h"
#include <string>

using namespace api::literals;

TEST_CASE("[Tuning] Loading resets note and octave offsets", "[tuning]") // #994
{
    api::Synth synth;
    synth.load(R"(
        <control> note_offset=1 octave_offset=-1
        <region> sample=*sine
    )");
    REQUIRE( synth.read<int32_t>("/note_offset") == 1 );
    REQUIRE( synth.read<int32_t>("/octave_offset") == -1 );
    synth.load(R"(
        <region> sample=*sine
    )");
    REQUIRE( synth.read<int32_t>("/note_offset") == 0 );
    REQUIRE( synth.read<int32_t>("/octave_offset") == 0 );
}

TEST_CASE("[Curves] Basic curves", "[curve]") // #166
{
    // Level of the sample when CC1 follows a curve
    const auto level = [](int curve, int value) {
        api::Synth synth;
        synth.addConstantSample("constant.wav", 1.0f);
        const std::string number = std::to_string(curve);
        synth.load(R"(
            <region> sample=constant.wav amp_veltrack=0 amplitude_oncc1=100 amplitude_curvecc1=)" + number + R"(
            <curve>curve_index=18 v000=0 v095=0.5 v127=1
            <curve>curve_index=17 v000=0 v095=0.5 v100=1
        )");
        synth.cc(0, 1, value);
        synth.render();
        synth.noteOn(0, 60, 127);
        return synth.render().back();
    };
    const float full = level(18, 127);
    REQUIRE( full > 0.1f );
    CHECK( level(18, 95) == Approx(0.5f * full) );
    CHECK( level(17, 100) == Approx(full) );
    CHECK( level(17, 95) == Approx(0.5f * full) );
    // Default linear
    CHECK( level(16, 63) == Approx(63_norm * full) );
}

TEST_CASE("[Tuning] Unmapped KBM keys do not trigger voices", "[tuning]") // #1358
{
    api::Synth synth;
    synth.loadAs("kbm_unmapped.sfz", R"(
        <region> sample=*sine lokey=0 hikey=127
    )");

    REQUIRE(sfizz_load_kbm_string(synth.get(),
        "! D4 (62) is unmapped\n"
        "12\n0\n127\n60\n69\n440.0\n12\n"
        "0\n1\nx\n3\n4\n5\n6\n7\n8\n9\n10\n11\n"));

    // Unmapped key 62 must not start a voice
    synth.noteOn(0, 62, 100);
    REQUIRE(synth.numVoices() == 0);

    // Mapped key 60 starts a voice normally
    synth.noteOn(0, 60, 100);
    REQUIRE(synth.numVoices() == 1);
}
