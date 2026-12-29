// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// The values of the CCs, and the regions that they switch or trigger

#include "ApiHelpers.h"
#include <cmath>
#include <optional>
#include <string>
#include <vector>

using namespace api::literals;

namespace {

constexpr int cc11BlocksPerSecond = 100;

api::Synth::Stereo renderCC11(const std::string& sfz, std::optional<int> cc11 = std::nullopt, bool legacyLevels = false)
{
    api::Synth synth;
    synth.setSamplesPerBlock(api::Synth::sampleRate / cc11BlocksPerSecond);
    synth.setOption("/legacy_levels", legacyLevels);
    synth.load(sfz);
    if (cc11)
        synth.cc(0, 11, *cc11);

    synth.render(cc11BlocksPerSecond / 2);
    synth.noteOn(0, 60, 100);
    return synth.renderStereo(2 * cc11BlocksPerSecond);
}

double stereoRms(const api::Synth::Stereo& output)
{
    const double left = api::rms(output.left);
    const double right = api::rms(output.right);
    return std::sqrt((left * left + right * right) / 2.0);
}

} // namespace

TEST_CASE("[CC] Used CCs", "[cc]") // #351
{
    api::Synth synth;
    REQUIRE( synth.slots("/cc/slots").empty() );
    synth.load(R"(
        <global> amplitude_cc1=100
        <group> volume_oncc2=5
        <region> locc4=64 hicc67=32 pan_cc5=200 sample=*sine
        <region> width_cc98=200 sample=*sine
        <region> position_cc42=200 pitch_oncc56=200 sample=*sine
        <region> start_locc44=120 hikey=-1 sample=*sine
    )");
    REQUIRE( synth.slots("/cc/slots") == std::vector<int> { 1, 2, 4, 5, 7, 10, 42, 44, 56, 67, 98 } );
}

TEST_CASE("[CC] Used CCs EGs", "[cc]") // #351
{
    api::Synth synth;
    REQUIRE( synth.slots("/cc/slots").empty() );
    synth.load(R"(
        <region>
            ampeg_attack_oncc1=1
            ampeg_sustain_oncc2=2
            ampeg_start_oncc3=3
            ampeg_hold_oncc4=4
            ampeg_decay_oncc5=5
            ampeg_delay_oncc6=6
            ampeg_release_oncc7=7
            sample=*sine
        <region>
            pitcheg_attack_oncc11=11
            pitcheg_sustain_oncc12=12
            pitcheg_start_oncc13=13
            pitcheg_hold_oncc14=14
            pitcheg_decay_oncc15=15
            pitcheg_delay_oncc16=16
            pitcheg_release_oncc17=17
            sample=*sine
        <region>
            fileg_attack_oncc21=21
            fileg_sustain_oncc22=22
            fileg_start_oncc23=23
            fileg_hold_oncc24=24
            fileg_decay_oncc25=25
            fileg_delay_oncc26=26
            fileg_release_oncc27=27
            sample=*sine
    )");
    REQUIRE( synth.usesCC(1) );
    REQUIRE( synth.usesCC(2) );
    REQUIRE( synth.usesCC(3) );
    REQUIRE( synth.usesCC(4) );
    REQUIRE( synth.usesCC(5) );
    REQUIRE( synth.usesCC(6) );
    REQUIRE( synth.usesCC(7) );
    // FIXME: enable when supported
    // REQUIRE( !synth.usesCC(8) );
    // REQUIRE( synth.usesCC(11) );
    // REQUIRE( synth.usesCC(12) );
    // REQUIRE( synth.usesCC(13) );
    // REQUIRE( synth.usesCC(14) );
    // REQUIRE( synth.usesCC(15) );
    // REQUIRE( synth.usesCC(16) );
    // REQUIRE( synth.usesCC(17) );
    // REQUIRE( !synth.usesCC(18) );
    // REQUIRE( synth.usesCC(21) );
    // REQUIRE( synth.usesCC(22) );
    // REQUIRE( synth.usesCC(23) );
    // REQUIRE( synth.usesCC(24) );
    // REQUIRE( synth.usesCC(25) );
    // REQUIRE( synth.usesCC(26) );
    // REQUIRE( synth.usesCC(27) );
    // REQUIRE( !synth.usesCC(28) );
}

TEST_CASE("[CC] Activate also on the sustain CC", "[cc][sustain]") // #377
{
    api::Synth synth;
    synth.load(R"(
        <region> locc64=64 key=53 sample=*sine
    )");
    synth.noteOn(0, 53, 127);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.cc(1, 64, 127);
    synth.noteOn(2, 53, 127);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[CC] Trigger also on the sustain CC", "[cc][sustain]") // #377
{
    api::Synth synth;
    synth.load(R"(
        <region> on_locc64=64 sample=*sine
    )");
    synth.cc(0, 64, 127);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[CC] locc/hicc on the key extended CC 133", "[cc][extended]") // #1337
{
    api::Synth synth;
    synth.load(R"(
        <region> locc133=60 hicc133=127 sample=*sine
    )");
    synth.noteOn(0, 30, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOff(0, 30, 0);
    synth.render();
    synth.noteOn(0, 90, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[CC] locc/hicc on the velocity extended CC 131", "[cc][extended][velocity]") // #1337
{
    api::Synth synth;
    synth.load(R"(
        <region> locc131=64 hicc131=127 sample=*sine
    )");
    synth.noteOn(0, 60, 32);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOff(0, 60, 0);
    synth.render();
    synth.noteOn(0, 60, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[CC] locc/hicc on both key and velocity extended CCs", "[cc][extended][velocity]") // #1337
{
    api::Synth synth;
    synth.load(R"(
        <region> locc133=0 hicc133=59 locc131=64 hicc131=127 sample=*sine
        <region> locc133=60 hicc133=127 locc131=0 hicc131=63 sample=*sine
    )");
    synth.noteOn(0, 30, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    synth.noteOff(0, 30, 0);
    synth.render(10);
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOn(0, 90, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOff(0, 90, 0);
    synth.render(10);
    synth.noteOn(0, 90, 32);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[CC] locc/hicc on the note gate extended CC 134", "[cc][extended]") // #1337
{
    api::Synth synth;
    synth.load(R"(
        <region> locc134=127 hicc134=127 sample=*sine
    )");
    synth.noteOn(0, 60, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOn(0, 62, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    synth.noteOff(0, 60, 0);
    synth.noteOff(0, 62, 0);
    synth.render(10);
    synth.noteOn(0, 64, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
}

TEST_CASE("[CC] locc/hicc on the alternate extended CC 137", "[cc][extended]") // #1337
{
    api::Synth synth;
    synth.load(R"(
        <region> locc137=127 hicc137=127 sample=*sine
    )");
    // Alternate starts at 1, so the first note-on matches
    synth.noteOn(0, 60, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    synth.noteOff(0, 60, 0);
    synth.render(10);
    // Second note-on toggles alternate to 0, region does not match
    synth.noteOn(0, 60, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOff(0, 60, 0);
    synth.render(10);
    // Third note-on toggles alternate back to 1, region matches again
    synth.noteOn(0, 60, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[CC] locc/hicc on the unipolar random extended CC 135 accepts any note", "[cc][extended]") // #1337
{
    api::Synth synth;
    synth.load(R"(
        <region> locc135=0 hicc135=127 sample=*sine
    )");
    synth.noteOn(0, 60, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[CC] extended CC conditions combine with regular CC conditions", "[cc][extended]") // #1337
{
    api::Synth synth;
    synth.load(R"(
        <region> locc4=64 hicc4=127 locc133=60 hicc133=127 sample=*sine
    )");
    synth.noteOn(0, 90, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.cc(0, 4, 127);
    synth.noteOn(0, 90, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    synth.noteOff(0, 90, 0);
    synth.render(10);
    synth.cc(0, 4, 0);
    synth.noteOn(0, 90, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
}

TEST_CASE("[CC] Initial values of CC", "[cc]") // #421, #1007
{
    api::Synth synth;

    synth.loadAs("init_cc.sfz", R"(
        <region> sample=*sine
    )");

    REQUIRE(synth.read<float>("/cc111/value") == 0.0f);
    REQUIRE(synth.read<float>("/cc111/default") == 0.0f);
    REQUIRE(synth.read<float>("/cc7/value") == Approx(100.0f / 127)); // default volume
    REQUIRE(synth.read<float>("/cc7/default") == Approx(100.0f / 127));
    REQUIRE(synth.read<float>("/cc10/value") == 0.5f); // default pan
    REQUIRE(synth.read<float>("/cc10/default") == 0.5f);
    REQUIRE(synth.read<float>("/cc11/value") == 0.0f);
    REQUIRE(synth.read<float>("/cc11/default") == 0.0f);

    synth.hdcc(0, 10, 0.7f);
    synth.render();
    REQUIRE(synth.read<float>("/cc10/value") == 0.7f);
    REQUIRE(synth.read<float>("/cc10/default") == 0.5f);

    synth.loadAs("init_cc_new_file.sfz", R"(
        <control> set_hdcc111=0.1234 set_cc112=77
        <region> sample=*sine
    )");
    synth.render();

    REQUIRE(synth.read<float>("/cc111/value") == Approx(0.1234f));
    REQUIRE(synth.read<float>("/cc111/default") == Approx(0.1234f));
    REQUIRE(synth.read<float>("/cc112/value") == Approx(77.0f / 127));
    REQUIRE(synth.read<float>("/cc112/default") == Approx(77.0f / 127));
}

TEST_CASE("[CC] CC11 starts at zero unless the file or host sets it", "[cc]")
{
    const std::string mapped = "<region> sample=*sine key=60 gain_cc11=12";

    SECTION("No file or host value")
    {
        api::Synth synth;
        synth.load(mapped);
        synth.render();
        REQUIRE(synth.read<float>("/cc11/value") == 0.0f);
        REQUIRE(synth.read<float>("/cc11/default") == 0.0f);
    }

    SECTION("File values")
    {
        for (int value : { 0, 64, 127 }) {
            CAPTURE(value);
            api::Synth synth;
            synth.load("<control> set_cc11=" + std::to_string(value) + " " + mapped);
            synth.render();
            REQUIRE(synth.read<float>("/cc11/value") == Approx(value / 127.0f));
            REQUIRE(synth.read<float>("/cc11/default") == Approx(value / 127.0f));
        }
    }

    SECTION("Host values")
    {
        api::Synth synth;
        synth.loadAs("host.sfz", mapped);
        synth.cc(0, 11, 64);
        synth.render();
        REQUIRE(synth.read<float>("/cc11/value") == Approx(64_norm));
        REQUIRE(synth.read<float>("/cc11/default") == 0.0f);

        synth.loadAs("host.sfz", mapped);
        synth.render();
        REQUIRE(synth.read<float>("/cc11/value") == Approx(64_norm));
        synth.loadAs("other.sfz", mapped);
        synth.render();
        REQUIRE(synth.read<float>("/cc11/value") == 0.0f);
        REQUIRE(synth.read<float>("/cc11/default") == 0.0f);
    }

    SECTION("CC conditions")
    {
        api::Synth synth;
        synth.load("<region> sample=*sine locc11=1 hicc11=127 <region> sample=*saw locc11=0 hicc11=0");
        synth.noteOn(0, 60, 100);
        REQUIRE(synth.playingSamples() == std::vector<std::string> { "*saw" });
    }

    SECTION("Legacy levels")
    {
        api::Synth synth;
        synth.loadAs("levels.sfz", mapped);
        synth.render();
        REQUIRE(synth.read<float>("/cc11/value") == 0.0f);
        REQUIRE(synth.read<float>("/cc11/default") == 0.0f);

        synth.setOption("/legacy_levels", true);
        synth.loadAs("levels.sfz", mapped);
        synth.render();
        REQUIRE(synth.read<float>("/cc11/value") == 1.0f);
        REQUIRE(synth.read<float>("/cc11/default") == 1.0f);

        synth.setOption("/legacy_levels", false);
        synth.loadAs("levels.sfz", mapped);
        synth.render();
        REQUIRE(synth.read<float>("/cc11/value") == 0.0f);
        REQUIRE(synth.read<float>("/cc11/default") == 0.0f);
    }
}

TEST_CASE("[CC] CC11 modulation uses zero when no initial value is supplied", "[cc]")
{
    const std::string plain = "<region> sample=*sine key=60";
    const auto plainOutput = renderCC11(plain);
    const double plainRms = stereoRms(plainOutput);
    REQUIRE(plainRms > 0.0);

    SECTION("Gain")
    {
        const std::string sfz = plain + " gain_cc11=12";
        const auto noEvent = renderCC11(sfz);
        const auto zero = renderCC11(sfz, 0);
        const auto sixtyFour = renderCC11(sfz, 64);
        const auto full = renderCC11(sfz, 127);

        CHECK(api::maxDifference(noEvent, zero) == 0.0f);
        CHECK(20.0 * std::log10(stereoRms(noEvent) / plainRms) == Approx(0.0).margin(0.05));
        CHECK(20.0 * std::log10(stereoRms(sixtyFour) / plainRms) == Approx(12.0 * 64_norm).margin(0.05));
        CHECK(20.0 * std::log10(stereoRms(full) / plainRms) == Approx(12.0).margin(0.05));
        CHECK(api::maxDifference(renderCC11("<control> set_cc11=0 " + sfz), zero) == 0.0f);
        CHECK(api::maxDifference(renderCC11("<control> set_cc11=64 " + sfz), sixtyFour) == 0.0f);
        CHECK(api::maxDifference(renderCC11("<control> set_cc11=127 " + sfz), full) == 0.0f);
    }

    SECTION("Amplitude")
    {
        const std::string sfz = plain + " amplitude_oncc11=100";
        const auto noEvent = renderCC11(sfz);
        const auto zero = renderCC11(sfz, 0);
        const auto sixtyFour = renderCC11(sfz, 64);
        const auto full = renderCC11(sfz, 127);

        CHECK(api::maxDifference(noEvent, zero) == 0.0f);
        CHECK(stereoRms(noEvent) < 1e-12);
        REQUIRE(stereoRms(full) > 0.0);
        CHECK(20.0 * std::log10(stereoRms(sixtyFour) / stereoRms(full))
            == Approx(20.0 * std::log10(64_norm)).margin(0.05));
        CHECK(stereoRms(full) == Approx(plainRms).epsilon(0.01));
        CHECK(api::maxDifference(renderCC11("<control> set_cc11=0 " + sfz), zero) == 0.0f);
        CHECK(api::maxDifference(renderCC11("<control> set_cc11=64 " + sfz), sixtyFour) == 0.0f);
        CHECK(api::maxDifference(renderCC11("<control> set_cc11=127 " + sfz), full) == 0.0f);
    }
}

TEST_CASE("[CC] Legacy levels keep the implicit CC11 expression default", "[cc]")
{
    const std::string sfz = "<region> sample=*sine key=60";
    const bool legacyLevels = true;
    const auto noEvent = renderCC11(sfz, std::nullopt, legacyLevels);
    const auto zero = renderCC11(sfz, 0, legacyLevels);
    const auto full = renderCC11(sfz, 127, legacyLevels);

    REQUIRE(stereoRms(noEvent) > 0.0);
    CHECK(api::maxDifference(noEvent, full) == 0.0f);
    CHECK(stereoRms(zero) < 1e-12);

    api::Synth synth;
    synth.setOption("/legacy_levels", legacyLevels);
    synth.loadAs("legacy.sfz", sfz);
    synth.render();
    REQUIRE(synth.read<float>("/cc11/value") == 1.0f);
    REQUIRE(synth.read<float>("/cc11/default") == 1.0f);

    synth.loadAs("legacy-set.sfz", "<control> set_cc11=64 " + sfz);
    synth.render();
    REQUIRE(synth.read<float>("/cc11/value") == Approx(64_norm));
    REQUIRE(synth.read<float>("/cc11/default") == Approx(64_norm));
    synth.cc(0, 11, 127);
    synth.render();
    REQUIRE(synth.read<float>("/cc11/value") == 1.0f);
    REQUIRE(synth.read<float>("/cc11/default") == Approx(64_norm));
}

TEST_CASE("[CC] Send CC vs. Automate CC", "[cc]") // #547
{
    {
        api::Synth synth;

        synth.loadAs("send_cc.sfz", R"(
            <region> sample=*sine
        )");

        synth.noteOn(0, 60, 100);
        synth.hdcc(1, 120, 0.0f);

        synth.render();
        REQUIRE(synth.numVoices() == 0);
   }

    {
        api::Synth synth;

        synth.loadAs("automate_cc.sfz", R"(
            <region> sample=*sine
        )");

        synth.noteOn(0, 60, 100);
        synth.automateHdcc(1, 120, 0.0f);

        synth.render();
        REQUIRE(synth.numVoices() == 1);
   }
}

TEST_CASE("[CC] Resets all controllers to default values", "[cc]") // #905, 6aed0b67
{
    api::Synth synth;
    synth.load(R"(
        <control> set_cc56=64
        <region> sample=*sine
    )");
    synth.render();
    REQUIRE( synth.read<float>("/cc56/value") == 64_norm );
    REQUIRE( synth.read<float>("/cc78/value") == 0.0f );
    synth.cc(0, 56, 10);
    synth.cc(0, 78, 100);
    synth.render();
    REQUIRE( synth.read<float>("/cc56/value") == 10_norm );
    REQUIRE( synth.read<float>("/cc78/value") == 100_norm );
    synth.cc(0, 121, 127);
    synth.cc(0, 121, 0);
    synth.render();
    REQUIRE( synth.read<float>("/cc56/value") == 64_norm );
    REQUIRE( synth.read<float>("/cc78/value") == 0.0f );
}

TEST_CASE("[CC] Sequences also work on cc triggers", "[cc]") // #935
{
    api::Synth synth;
    synth.load(R"(
        <global> seq_length=3
        <region> sample=*sine hikey=-1 start_locc61=0 start_hicc61=64 seq_position=1
        <region> sample=*saw hikey=-1 start_locc61=0 start_hicc61=64 seq_position=2
    )");
    synth.cc(0, 61, 10);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
    synth.cc(0, 61, 20);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw", "*sine" } );
    synth.cc(0, 61, 21);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw", "*sine" } );
    synth.cc(0, 61, 22);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw", "*sine", "*sine" } );
}

TEST_CASE("[CC] Loading a new file resets the CCs, but not the pitch wheel and aftertouch", "[cc][pitch]") // #1442
{
    api::Synth synth;
    synth.loadAs("sine.sfz", R"(
        <region> sample=*sine
    )");

    synth.hdcc(10, 63, 0.4f);
    synth.hdcc(10, 7, 0.41f);
    synth.hdcc(10, 10, 0.42f);
    synth.hdcc(10, 11, 0.43f);
    synth.hdChannelAftertouch(20, 0.1f);
    synth.hdPolyAftertouch(30, 64, 0.2f);
    synth.hdPitchWheel(40, 0.3f);
    synth.render();
    REQUIRE( synth.read<float>("/cc63/value") == 0.4f );
    REQUIRE( synth.read<float>("/cc7/value") == 0.41f );
    REQUIRE( synth.read<float>("/cc10/value") == 0.42f );
    REQUIRE( synth.read<float>("/cc11/value") == 0.43f );
    REQUIRE( synth.read<float>("/aftertouch") == 0.1f );
    REQUIRE( synth.read<float>("/poly_aftertouch/64") == 0.2f );
    REQUIRE( synth.read<float>("/pitch_bend") == 0.3f );

    synth.loadAs("saw.sfz", R"(
        <region> sample=*saw
    )");
    synth.render();
    REQUIRE( synth.read<float>("/cc63/value") == 0.0f );
    REQUIRE( synth.read<float>("/cc7/value") == Approx(0.787402f) );
    REQUIRE( synth.read<float>("/cc10/value") == 0.5f );
    REQUIRE( synth.read<float>("/cc11/value") == 0.0f );
    REQUIRE( synth.read<float>("/aftertouch") == 0.1f );
    REQUIRE( synth.read<float>("/poly_aftertouch/64") == 0.2f );
    REQUIRE( synth.read<float>("/pitch_bend") == 0.3f );

}

TEST_CASE("[CC] A reload keeps the CCs the host set, and another file applies its `set_ccN`", "[cc]") // #1442
{
    api::Synth synth;
    synth.loadAs("sine.sfz", R"(
        <control> set_cc1=0
        <region> sample=*sine
    )");

    synth.hdcc(10, 1, 0.4f);
    synth.render();
    REQUIRE( synth.read<float>("/cc1/value") == 0.4f );

    // Same file
    synth.loadAs("sine.sfz", R"(
        <control> set_cc1=0
        <region> sample=*sine
    )");
    synth.render();
    REQUIRE( synth.read<float>("/cc1/value") == 0.4f );

    // Different file
    synth.loadAs("saw.sfz", R"(
        <control> set_cc1=0
        <region> sample=*saw
    )");
    synth.render();
    REQUIRE( synth.read<float>("/cc1/value") == 0.0f );

}

TEST_CASE("[CC] Extended CC conditions with ARIA native units (CC 136, 140, 141)", "[cc][extended]") // #1358
{
    SECTION("CC 140 signed keydelta ascending and descending")
    {
        api::Synth synth;
        synth.loadAs("cc140_keydelta.sfz", R"(
            <region> lohdcc140=5 hihdcc140=12 sample=*sine
            <region> lohdcc140=-12 hihdcc140=-5 sample=*saw
        )");

        // First note has keydelta 0 -> neither region matches
        synth.noteOn(0, 60, 100);
        REQUIRE(synth.playingSamples().empty());

        // Ascending +7 semitones -> matches first region (*sine)
        synth.noteOn(0, 67, 100);
        REQUIRE(synth.playingSamples() == std::vector<std::string> { "*sine" });

        // Descending -7 semitones -> matches second region (*saw)
        synth.noteOn(0, 60, 100);
        REQUIRE(synth.playingSamples() == std::vector<std::string> { "*saw", "*sine" });
    }

    SECTION("CC 141 absolute keydelta")
    {
        api::Synth synth;
        synth.loadAs("cc141_abs_keydelta.sfz", R"(
            <region> lohdcc141=5 hihdcc141=12 sample=*sine
        )");

        synth.noteOn(0, 60, 100);
        REQUIRE(synth.numPlayingVoices() == 0);

        // +3 semitones -> below range
        synth.noteOn(0, 63, 100);
        REQUIRE(synth.numPlayingVoices() == 0);

        // -7 semitones -> |delta| == 7, in [5, 12]
        synth.noteOn(0, 56, 100);
        REQUIRE(synth.numPlayingVoices() == 1);
    }

    SECTION("CC 136 bipolar random full range [-1, 1] always matches")
    {
        api::Synth synth;
        synth.loadAs("cc136_bipolar.sfz", R"(
            <region> lohdcc136=-1 hihdcc136=1 sample=*sine
        )");

        for (int i = 0; i < 20; ++i)
            synth.noteOn(0, 60, 100);

        REQUIRE(synth.numPlayingVoices() == 20);
    }
}

TEST_CASE("[CC] CC7 and CC10 start at 0 once the file mentions them", "[cc]") // #1438
{
    api::Synth synth;
    const auto load = [&synth](const std::string& name, const std::string& sfz) {
        INFO(sfz);
        synth.loadAs(name, sfz);
        synth.render();
    };
    const auto requireCCs = [&synth](float cc7, float cc10) {
        REQUIRE(synth.read<float>("/cc7/default") == Approx(cc7));
        REQUIRE(synth.read<float>("/cc7/value") == Approx(cc7));
        REQUIRE(synth.read<float>("/cc10/default") == Approx(cc10));
        REQUIRE(synth.read<float>("/cc10/value") == Approx(cc10));
    };
    const std::string plain = "<region> sample=*sine";
    const std::string mapped = "<region> sample=*sine amplitude_oncc7=100 pan_oncc10=100";

    SECTION("Default values")
    {
        load("plain.sfz", plain);
        requireCCs(100_norm, 0.5f);
        load("mapped.sfz", mapped);
        requireCCs(0.0f, 0.0f);
        load("set.sfz", "<control> set_cc7=32 set_hdcc10=0.25 " + mapped);
        requireCCs(32_norm, 0.25f);
        // The last file must not mute this one
        load("plain.sfz", plain);
        requireCCs(100_norm, 0.5f);
    }

    SECTION("CC conditions")
    {
        load("condition.sfz", "<region> sample=*sine locc7=1 hicc7=127 <region> sample=*saw locc7=0 hicc7=0");
        synth.noteOn(0, 60, 100);
        REQUIRE(synth.playingSamples() == std::vector<std::string> { "*saw" });
    }

    SECTION("The values from the host only stay for the same file")
    {
        load("mapped.sfz", mapped);
        synth.hdcc(0, 7, 0.0f);
        synth.automateHdcc(0, 10, 0.125f);
        load("mapped.sfz", mapped);
        REQUIRE(synth.read<float>("/cc7/value") == 0.0f);
        REQUIRE(synth.read<float>("/cc10/value") == 0.125f);
        // The CC7 of the other file must not mute this one
        load("plain.sfz", plain);
        requireCCs(100_norm, 0.5f);
        synth.hdcc(0, 7, 0.75f);
        load("mapped.sfz", mapped);
        requireCCs(0.0f, 0.0f);
    }

    SECTION("Legacy levels")
    {
        // The host may only set them after the load, and then load the file again
        load("label.sfz", "<control> label_cc7=Volume label_cc10=Pan <region> sample=*sine");
        requireCCs(0.0f, 0.0f);
        synth.setOption("/legacy_levels", true);
        load("label.sfz", "<control> label_cc7=Volume label_cc10=Pan <region> sample=*sine");
        requireCCs(100_norm, 0.5f);
        load("mapped.sfz", mapped);
        requireCCs(100_norm, 0.5f);
    }
}

TEST_CASE("[CC] Levels with CC7", "[cc]") // #1438
{
    const auto peak = [](const std::string& sfz, int cc7 = -1) {
        INFO(sfz);
        api::Synth synth;
        synth.load(sfz);
        if (cc7 >= 0)
            synth.cc(0, 7, cc7);
        synth.renderSeconds(0.5f); // CC7 is smoothed
        synth.noteOn(0, 69, 127);
        return api::peak(synth.render(24));
    };
    const auto curve = [](int cc7) { return (cc7 / 127.0f) * (cc7 / 127.0f); };

    const std::string region = "<region> sample=*sine key=69 ";
    const float full = peak(region, 127);
    REQUIRE(full > 0.1f);

    // Volume
    REQUIRE(peak(region) == Approx(full * curve(100)).epsilon(0.01));
    REQUIRE(peak(region, 32) == Approx(full * curve(32)).epsilon(0.01));
    REQUIRE(peak(region, 0) == Approx(0.0f).margin(1e-6));

    // Mentioned without any mapping
    for (int cc7 : { -1, 0, 32, 127 }) {
        REQUIRE(peak("<control> set_cc7=0 " + region, cc7) == Approx(full).epsilon(0.01));
        REQUIRE(peak("<control> set_cc7=100 " + region, cc7) == Approx(full).epsilon(0.01));
        REQUIRE(peak("<control> label_cc7=Foo " + region, cc7) == Approx(full).epsilon(0.01));
    }

    // Mapped
    REQUIRE(peak(region + "amplitude_oncc7=100") == Approx(0.0f).margin(1e-6));
    REQUIRE(peak(region + "amplitude_oncc7=100", 32) == Approx(full * 32 / 127.0f).epsilon(0.01));
    REQUIRE(peak("<control> set_cc7=100 " + region + "amplitude_oncc7=100") == Approx(full * 100 / 127.0f).epsilon(0.01));
    REQUIRE(peak(region + "volume_oncc7=-12") == Approx(full).epsilon(0.01));
}

TEST_CASE("[CC] Reloading preserves default CC labels and updates defaultCCValues", "[cc]") // #1428
{
    api::Synth synth { R"(
        <control> set_hdcc20=0.25
        <region> sample=*sine
    )" };
    REQUIRE(synth.read<float>("/cc20/default") == 0.25f);
    REQUIRE(synth.read<float>("/cc20/value") == 0.25f);
    synth.hdcc(0, 20, 0.75f);
    REQUIRE(synth.read<float>("/cc20/value") == 0.75f);

    synth.load(R"(
        <control> set_hdcc20=0.5
        <region> sample=*sine
    )");
    REQUIRE(synth.read<float>("/cc20/default") == 0.5f);
    REQUIRE(synth.read<float>("/cc20/value") == 0.75f);
    REQUIRE(synth.read<std::string>("/cc7/label") == "Volume");
    REQUIRE(synth.read<std::string>("/cc10/label") == "Pan");
    REQUIRE(synth.read<std::string>("/cc11/label") == "Expression");
}
