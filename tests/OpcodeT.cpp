// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Defaults.h"
#include "sfizz/Region.h"
#include "sfizz/MathHelpers.h"
#include "Catch.h"
using namespace Catch::literals;
using namespace sfz;

TEST_CASE("[Opcode] Construction")
{
    SECTION("Normal construction")
    {
        Opcode opcode { "sample", "dummy" };
        REQUIRE(opcode.name == "sample");
        REQUIRE(opcode.lettersOnlyHash == hash("sample"));
        REQUIRE(opcode.parameters.empty());
        REQUIRE(opcode.value == "dummy");
    }

    SECTION("Normal construction with underscore")
    {
        Opcode opcode { "sample_underscore", "dummy" };
        REQUIRE(opcode.name == "sample_underscore");
        REQUIRE(opcode.lettersOnlyHash == hash("sample_underscore"));
        REQUIRE(opcode.parameters.empty());
        REQUIRE(opcode.value == "dummy");
    }

    SECTION("Normal construction with ampersand")
    {
        Opcode opcode { "sample&_ampersand", "dummy" };
        REQUIRE(opcode.name == "sample&_ampersand");
        REQUIRE(opcode.lettersOnlyHash == hash("sample_ampersand"));
        REQUIRE(opcode.parameters.empty());
        REQUIRE(opcode.value == "dummy");
    }

    SECTION("Normal construction with multiple ampersands")
    {
        Opcode opcode { "&sample&_ampersand&", "dummy" };
        REQUIRE(opcode.name == "&sample&_ampersand&");
        REQUIRE(opcode.lettersOnlyHash == hash("sample_ampersand"));
        REQUIRE(opcode.parameters.empty());
        REQUIRE(opcode.value == "dummy");
    }

    SECTION("Parameterized opcode")
    {
        Opcode opcode { "sample123", "dummy" };
        REQUIRE(opcode.name == "sample123");
        REQUIRE(opcode.lettersOnlyHash == hash("sample&"));
        REQUIRE(opcode.value == "dummy");
        REQUIRE(opcode.parameters.size() == 1);
        REQUIRE(opcode.parameters == std::vector<uint16_t>({ 123 }));
    }

    SECTION("Parameterized opcode with ampersand")
    {
        Opcode opcode { "sample&123", "dummy" };
        REQUIRE(opcode.name == "sample&123");
        REQUIRE(opcode.lettersOnlyHash == hash("sample&"));
        REQUIRE(opcode.value == "dummy");
        REQUIRE(opcode.parameters.size() == 1);
        REQUIRE(opcode.parameters == std::vector<uint16_t>({ 123 }));
    }

    SECTION("Parameterized opcode with underscore")
    {
        Opcode opcode { "sample_underscore123", "dummy" };
        REQUIRE(opcode.name == "sample_underscore123");
        REQUIRE(opcode.lettersOnlyHash == hash("sample_underscore&"));
        REQUIRE(opcode.value == "dummy");
        REQUIRE(opcode.parameters == std::vector<uint16_t>({ 123 }));
    }

    SECTION("Parameterized opcode within the opcode")
    {
        Opcode opcode { "sample1_underscore", "dummy" };
        REQUIRE(opcode.name == "sample1_underscore");
        REQUIRE(opcode.lettersOnlyHash == hash("sample&_underscore"));
        REQUIRE(opcode.value == "dummy");
        REQUIRE(opcode.parameters == std::vector<uint16_t>({ 1 }));
    }

    SECTION("Parameterized opcode within the opcode")
    {
        Opcode opcode { "sample123_underscore", "dummy" };
        REQUIRE(opcode.name == "sample123_underscore");
        REQUIRE(opcode.lettersOnlyHash == hash("sample&_underscore"));
        REQUIRE(opcode.value == "dummy");
        REQUIRE(opcode.parameters.size() == 1);
        REQUIRE(opcode.parameters[0] == 123);
    }

    SECTION("Parameterized opcode within the opcode twice")
    {
        Opcode opcode { "sample123_double44_underscore", "dummy" };
        REQUIRE(opcode.name == "sample123_double44_underscore");
        REQUIRE(opcode.lettersOnlyHash == hash("sample&_double&_underscore"));
        REQUIRE(opcode.value == "dummy");
        REQUIRE(opcode.parameters.size() == 2);
        REQUIRE(opcode.parameters[0] == 123);
        REQUIRE(opcode.parameters[1] == 44);
        REQUIRE(opcode.parameters == std::vector<uint16_t>({ 123, 44 }));
    }

    SECTION("Parameterized opcode within the opcode twice, with a back parameter")
    {
        Opcode opcode { "sample123_double44_underscore23", "dummy" };
        REQUIRE(opcode.name == "sample123_double44_underscore23");
        REQUIRE(opcode.lettersOnlyHash == hash("sample&_double&_underscore&"));
        REQUIRE(opcode.value == "dummy");
        REQUIRE(opcode.parameters.size() == 3);
        REQUIRE(opcode.parameters == std::vector<uint16_t>({ 123, 44, 23 }));
    }
}

TEST_CASE("[Opcode] Note values")
{
    REQUIRE(!readNoteValue(""));
    auto noteValue = readNoteValue("c-1");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 0);
    noteValue = readNoteValue("C-1");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 0);
    noteValue = readNoteValue("g9");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 127);
    noteValue = readNoteValue("G9");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 127);
    noteValue = readNoteValue("c#4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 61);
    noteValue = readNoteValue(u8"c♯4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 61);
    noteValue = readNoteValue("C#4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 61);
    noteValue = readNoteValue(u8"C♯4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 61);
    noteValue = readNoteValue("e#4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 65);
    noteValue = readNoteValue(u8"e♯4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 65);
    noteValue = readNoteValue("E#4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 65);
    noteValue = readNoteValue(u8"E♯4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 65);
    noteValue = readNoteValue("b#4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 72);
    noteValue = readNoteValue(u8"b♯4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 72);
    noteValue = readNoteValue("B#4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 72);
    noteValue = readNoteValue(u8"B♯4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 72);
    noteValue = readNoteValue("db4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 61);
    noteValue = readNoteValue(u8"d♭4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 61);
    noteValue = readNoteValue("Db4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 61);
    noteValue = readNoteValue(u8"D♭4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 61);
    noteValue = readNoteValue("fb4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 64);
    noteValue = readNoteValue(u8"f♭4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 64);
    noteValue = readNoteValue("Fb4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 64);
    noteValue = readNoteValue(u8"F♭4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 64);
    noteValue = readNoteValue("cb4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 59);
    noteValue = readNoteValue(u8"c♭4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 59);
    noteValue = readNoteValue("Cb4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 59);
    noteValue = readNoteValue(u8"C♭4");
    REQUIRE(noteValue);
    REQUIRE(*noteValue == 59);
    noteValue = readNoteValue("cb-1");
    REQUIRE(!noteValue);
    noteValue = readNoteValue("b#9");
    REQUIRE(!noteValue);
}

TEST_CASE("[Opcode] Categories")
{
    REQUIRE(Opcode("sample", "").category == kOpcodeNormal);
    REQUIRE(Opcode("amplitude_oncc11", "").category == kOpcodeOnCcN);
    REQUIRE(Opcode("cutoff_cc22", "").category == kOpcodeOnCcN);
    REQUIRE(Opcode("lfo01_pitch_curvecc33", "").category == kOpcodeCurveCcN);
    REQUIRE(Opcode("pan_stepcc44", "").category == kOpcodeStepCcN);
    REQUIRE(Opcode("noise_level_smoothcc55", "").category == kOpcodeSmoothCcN);
}

TEST_CASE("[Opcode] Derived names")
{
    REQUIRE(Opcode("sample", "").getDerivedName(kOpcodeNormal) == "sample");
    REQUIRE(Opcode("cutoff_cc22", "").getDerivedName(kOpcodeNormal) == "cutoff");
    REQUIRE(Opcode("lfo01_pitch_curvecc33", "").getDerivedName(kOpcodeOnCcN) == "lfo01_pitch_oncc33");
    REQUIRE(Opcode("pan_stepcc44", "").getDerivedName(kOpcodeCurveCcN) == "pan_curvecc44");
    REQUIRE(Opcode("noise_level_smoothcc55", "").getDerivedName(kOpcodeStepCcN) == "noise_level_stepcc55");
    REQUIRE(Opcode("sample", "").getDerivedName(kOpcodeSmoothCcN, 66) == "sample_smoothcc66");
}

TEST_CASE("[Opcode] Trailing CC number")
{
    for (absl::string_view name : { "set_cc7", "set_hdcc7", "label_cc7", "locc7", "on_hihdcc7", "cutoff_oncc7",
             "eg1_level2_oncc7", "volume_smoothcc7", "ampeg_attackcc7", "unknown_cc7", "locc07" })
        REQUIRE(Opcode(name, "").getTrailingCC() == uint16_t(7));

    for (absl::string_view name : { "sustain_cc", "volume", "v007", "label_key7", "cc7_volume", "locc512", "locc99999999999", "7", "" })
        REQUIRE(!Opcode(name, "7").getTrailingCC());
}

TEST_CASE("[Opcode] Normalization")
{
    // *_ccN

    REQUIRE(Opcode("foo_cc7", "").cleanUp(kOpcodeScopeRegion).name == "foo_oncc7");
    REQUIRE(Opcode("foo_cc7", "").cleanUp(kOpcodeScopeControl).name == "foo_cc7");

    // <region>

    static const std::pair<absl::string_view, absl::string_view> regionSpecific[] = {
        // LFO SFZv1
        {"amplfo_depthcc1", "amplfo_depth_oncc1"},
        {"fillfo_freqcc2", "fillfo_freq_oncc2"},
        {"pitchlfo_fadecc3", "pitchlfo_fade_oncc3"},
        // EG SFZv1
        {"ampeg_delaycc4", "ampeg_delay_oncc4"},
        {"fileg_startcc5", "fileg_start_oncc5"},
        {"pitcheg_attackcc6", "pitcheg_attack_oncc6"},
        {"ampeg_holdcc7", "ampeg_hold_oncc7"},
        {"fileg_decaycc8", "fileg_decay_oncc8"},
        {"pitcheg_sustaincc9", "pitcheg_sustain_oncc9"},
        {"ampeg_releasecc10", "ampeg_release_oncc10"},
        {"fileg_depthcc28", "fileg_depth_oncc28"},
        {"pitcheg_depthcc29", "pitcheg_depth_oncc29"},
        // EQ SFZv1
        {"eq11_bwcc12", "eq11_bw_oncc12"},
        {"eq13_freqcc14", "eq13_freq_oncc14"},
        {"eq15_gaincc16", "eq15_gain_oncc16"},
        // LFO SFZv2
        {"lfo17_wave", "lfo17_wave1"},
        {"lfo18_offset", "lfo18_offset1"},
        {"lfo19_ratio", "lfo19_ratio1"},
        {"lfo20_scale", "lfo20_scale1"},
        // LinuxSampler aliases
        {"loopmode", "loop_mode"},
        {"loopstart", "loop_start"},
        {"loopend", "loop_end"},
        {"offby", "off_by"},
        {"offmode", "off_mode"},
        {"bendup", "bend_up"},
        {"benddown", "bend_down"},
        {"bendstep", "bend_step"},
        {"filtype", "fil1_type"},
        {"fil21type", "fil21_type"},
        // ARIA aliases
        {"polyphony_group", "group"},
        {"gain", "volume"},
        {"gain_foobar", "volume_foobar"},
        {"tune", "pitch"},
        {"tune_foobar", "pitch_foobar"},
        {"lorealcc24", "lohdcc24"},
        {"hirealcc25", "hihdcc25"},
        {"on_lohdcc26", "start_lohdcc26"},
        {"on_hihdcc27", "start_hihdcc27"},
        // SFZv2 aliases
        {"on_hicc22", "start_hicc22"},
        {"on_locc23", "start_locc23"},
        // Filter SFZv1
        {"fil_foobar", "fil1_foobar"},
        {"cutoff", "cutoff1"},
        {"cutoff_foobar", "cutoff1_foobar"},
        {"resonance", "resonance1"},
        {"resonance_foobar", "resonance1_foobar"},
        // Cakewalk aliases
        {"cutoff_random", "fil1_random"},
        {"cutoff1_random", "fil1_random"},
        {"cutoff2_random", "fil2_random"},
        {"gain_random", "amp_random"},
        // Internal transformations
        {"ampeg_vel2delay", "ampeg_veltodelay"},
        {"fileg_vel2attack", "fileg_veltoattack"},
        {"pitcheg_vel2decay", "pitcheg_veltodecay"},
        {"ampeg_vel2hold", "ampeg_veltohold"},
        {"fileg_vel2sustain", "fileg_veltosustain"},
        {"pitcheg_vel2release", "pitcheg_veltorelease"},
        {"fileg_vel2depth", "fileg_veltodepth"},
        {"eq21_vel2freq", "eq21_veltofreq"},
        {"eq22_vel2gain", "eq22_veltogain"},
    };

    for (auto pair : regionSpecific) {
        absl::string_view input = pair.first;
        absl::string_view expected = pair.second;
        REQUIRE(Opcode(input, "").cleanUp(kOpcodeScopeRegion).name == expected);
        REQUIRE(Opcode(input, "").cleanUp(kOpcodeScopeGeneric).name == input);
    }

    // <control>

    static const std::pair<absl::string_view, absl::string_view> controlSpecific[] = {
        // ARIA aliases
        {"set_realcc1", "set_hdcc1"},
    };

    for (auto pair : controlSpecific) {
        absl::string_view input = pair.first;
        absl::string_view expected = pair.second;
        REQUIRE(Opcode(input, "").cleanUp(kOpcodeScopeControl).name == expected);
        REQUIRE(Opcode(input, "").cleanUp(kOpcodeScopeGeneric).name == input);
    }

    // case

    REQUIRE(Opcode("SaMpLe", "").cleanUp(kOpcodeScopeRegion).name == "sample");
}

TEST_CASE("[Opcode] opcode read (uint8_t)")
{
    SECTION("Basic")
    {
        Opcode opcode { "", "16" };
        OpcodeSpec<uint8_t> spec { 0, Range<uint8_t>(0, 100), 0 };
        REQUIRE( opcode.read(spec) == 16);
    }

    SECTION("Sign")
    {
        Opcode opcode { "", "+16" };
        OpcodeSpec<uint8_t> spec { 0, Range<uint8_t>(0, 100), 0 };
        REQUIRE( opcode.read(spec) == 16);
    }

    SECTION("Ignore")
    {
        Opcode opcode { "", "110" };
        OpcodeSpec<uint8_t> spec { 0, Range<uint8_t>(0, 100), 0 };
        REQUIRE( opcode.read(spec) == spec.defaultInputValue );
    }

    SECTION("Clamp upper")
    {
        Opcode opcode { "", "110" };
        OpcodeSpec<uint8_t> spec { 0, Range<uint8_t>(0, 100), kEnforceUpperBound };
        REQUIRE( opcode.read(spec) == 100 );
    }

    SECTION("Clamp lower")
    {
        Opcode opcode { "", "10" };
        OpcodeSpec<uint8_t> spec { 0, Range<uint8_t>(20, 100), kEnforceLowerBound };
        REQUIRE( opcode.read(spec) == 20 );
    }

    SECTION("Clamp upper (real)")
    {
        Opcode opcode { "", "101" };
        OpcodeSpec<float> spec { 0.0f, Range<float>(0.0f, 100.5f), kEnforceUpperBound };
        REQUIRE( opcode.read(spec) == 100.5f );
    }

    SECTION("Clamp lower (real)")
    {
        Opcode opcode { "", "19" };
        OpcodeSpec<float> spec { 0.0f, Range<float>(19.5f, 100.0f), kEnforceLowerBound };
        REQUIRE( opcode.read(spec) == 19.5f );
    }

    SECTION("Floating point")
    {
        Opcode opcode { "", "10.5" };
        OpcodeSpec<uint8_t> spec { 0, Range<uint8_t>(0, 100), 0 };
        REQUIRE( opcode.read(spec) == 10 );
    }

    SECTION("Text after")
    {
        Opcode opcode { "", "10garbage" };
        OpcodeSpec<uint8_t> spec { 0, Range<uint8_t>(0, 100), 0 };
        REQUIRE( opcode.read(spec) == 10 );
    }

    SECTION("Text before")
    {
        Opcode opcode { "", "garbage10" };
        OpcodeSpec<uint8_t> spec { 0, Range<uint8_t>(0, 100), 0 };
        REQUIRE( !opcode.readOptional(spec) );
        REQUIRE( opcode.read(spec) == 0 );
    }

    SECTION("Can be note")
    {
        Opcode opcode { "", "c4" };
        OpcodeSpec<uint8_t> spec { 0, Range<uint8_t>(0, 100), kCanBeNote };
        REQUIRE( opcode.read(spec) == 60 );
    }
}

TEST_CASE("[Opcode] opcode read (int)")
{
    SECTION("Basic")
    {
        Opcode opcode { "", "16" };
        OpcodeSpec<int> spec { 0, Range<int>(-100, 100), 0 };
        REQUIRE( opcode.read(spec) == 16);
    }

    SECTION("Sign")
    {
        Opcode opcode { "", "+16" };
        OpcodeSpec<int> spec { 0, Range<int>(-100, 100), 0 };
        REQUIRE( opcode.read(spec) == 16);
    }

    SECTION("Sign")
    {
        Opcode opcode { "", "-16" };
        OpcodeSpec<int> spec { 0, Range<int>(-100, 100), 0 };
        REQUIRE( opcode.read(spec) == -16);
    }

    SECTION("Clamp upper")
    {
        Opcode opcode { "", "110" };
        OpcodeSpec<int> spec { 0, Range<int>(-100, 100), kEnforceUpperBound };
        REQUIRE( opcode.read(spec) == 100 );
    }

    SECTION("Clamp lower")
    {
        Opcode opcode { "", "-110" };
        OpcodeSpec<int> spec { 0, Range<int>(-100, 100), kEnforceLowerBound };
        REQUIRE( opcode.read(spec) == -100 );
    }

    SECTION("Floating point")
    {
        Opcode opcode { "", "10.5" };
        OpcodeSpec<int> spec { 0, Range<int>(-100, 100), 0 };
        REQUIRE( opcode.read(spec) == 10 );
    }

    SECTION("Text after")
    {
        Opcode opcode { "", "10garbage" };
        OpcodeSpec<int> spec { 0, Range<int>(0, 100), 0 };
        REQUIRE( opcode.read(spec) == 10 );
    }

    SECTION("Text before")
    {
        Opcode opcode { "", "garbage10" };
        OpcodeSpec<int> spec { 0, Range<int>(20, 100), 0 };
        REQUIRE( !opcode.readOptional(spec) );
        REQUIRE( opcode.read(spec) == 0 );
    }

    SECTION("Can be note")
    {
        Opcode opcode { "", "c4" };
        OpcodeSpec<int> spec { 0, Range<int>(20, 100), kCanBeNote };
        REQUIRE( opcode.read(spec) == 60 );
    }
}


TEST_CASE("[Opcode] opcode read (float)")
{
    SECTION("Basic")
    {
        Opcode opcode { "", "16.4" };
        OpcodeSpec<float> spec { 0.0f, Range<float>(-100.0f, 100.0f), 0 };
        REQUIRE( opcode.read(spec) == 16.4_a);
    }

    SECTION("Plus sign")
    {
        Opcode opcode { "", "+16.4" };
        OpcodeSpec<float> spec { 0.0f, Range<float>(-100.0f, 100.0f), 0 };
        REQUIRE( opcode.read(spec) == 16.4_a);
    }

    SECTION("Minus sign")
    {
        Opcode opcode { "", "-16.4" };
        OpcodeSpec<float> spec { 0.0f, Range<float>(-100.0f, 100.0f), 0 };
        REQUIRE( opcode.read(spec) == -16.4_a);
    }

    SECTION("Ignore")
    {
        Opcode opcode { "", "110" };
        OpcodeSpec<float> spec { 0.0f, Range<float>(-100.0f, 100.0f), 0 };
        REQUIRE( opcode.read(spec) == spec.defaultInputValue );
    }

    SECTION("Clamp upper")
    {
        Opcode opcode { "", "110" };
        OpcodeSpec<float> spec { 0.0f, Range<float>(-100.0f, 100.0f), kEnforceUpperBound };
        REQUIRE( opcode.read(spec) == 100.0f );
    }

    SECTION("Clamp lower")
    {
        Opcode opcode { "", "-110" };
        OpcodeSpec<float> spec { 0.0f, Range<float>(-100.0f, 100.0f), kEnforceLowerBound };
        REQUIRE( opcode.read(spec) == -100.0f );
    }

    SECTION("Text after")
    {
        Opcode opcode { "", "10.5garbage" };
        OpcodeSpec<float> spec { 0.0f, Range<float>(0.0f, 100.0f), kEnforceLowerBound };
        REQUIRE( opcode.read(spec) == 10.5f );
    }

    SECTION("Exponential notation")
    {
        Opcode opcode { "", "1.05e+001" };
        OpcodeSpec<float> spec { 0.0f, Range<float>(0.0f, 100.0f), kEnforceLowerBound };
        REQUIRE( opcode.read(spec) == 10.5f );
    }

    SECTION("Exponential notation")
    {
        Opcode opcode { "", "1.05e+1" };
        OpcodeSpec<float> spec { 0.0f, Range<float>(0.0f, 100.0f), kEnforceLowerBound };
        REQUIRE( opcode.read(spec) == 10.5f );
    }

    SECTION("Exponential notation")
    {
        Opcode opcode { "", "1.05e1" };
        OpcodeSpec<float> spec { 0.0f, Range<float>(0.0f, 100.0f), kEnforceLowerBound };
        REQUIRE( opcode.read(spec) == 10.5f );
    }

    SECTION("Exponential notation")
    {
        Opcode opcode { "", "1e1" };
        OpcodeSpec<float> spec { 0.0f, Range<float>(0.0f, 100.0f), kEnforceLowerBound };
        REQUIRE( opcode.read(spec) == 10.0f );
    }

    SECTION("Exponential notation")
    {
        Opcode opcode { "", "1.5e-001" };
        OpcodeSpec<float> spec { 0.0f, Range<float>(0.0f, 100.0f), kEnforceLowerBound };
        REQUIRE( opcode.read(spec) == 0.15f );
    }

    SECTION("Exponential notation")
    {
        Opcode opcode { "", "1.5e-1" };
        OpcodeSpec<float> spec { 0.0f, Range<float>(0.0f, 100.0f), kEnforceLowerBound };
        REQUIRE( opcode.read(spec) == 0.15f );
    }

    SECTION("Exponential notation")
    {
        Opcode opcode { "", "1e-1" };
        OpcodeSpec<float> spec { 0.0f, Range<float>(0.0f, 100.0f), kEnforceLowerBound };
        REQUIRE( opcode.read(spec) == 0.1f );
    }

    SECTION("Exponential notation")
    {
        Opcode opcode { "", "6.02385e-009" };
        OpcodeSpec<float> spec { 0.0f, Range<float>(0.0f, 100.0f), kEnforceLowerBound };
        REQUIRE( opcode.read(spec) == 6.02385e-9f );
    }

    SECTION("Text before")
    {
        Opcode opcode { "", "garbage10" };
        OpcodeSpec<float> spec { 0.0f, Range<float>(0.0f, 100.0f), 0 };
        REQUIRE( !opcode.readOptional(spec) );
        REQUIRE( opcode.read(spec) == 0.0f );
    }
}

TEST_CASE("[Opcode] readBooleanFromOpcode")
{
    REQUIRE(readBoolean({"1"}) == true);
    REQUIRE(readBoolean({"0"}) == false);
    REQUIRE(readBoolean({"777"}) == true);
    REQUIRE(readBoolean({"on"}) == true);
    REQUIRE(readBoolean({"off"}) == false);
    REQUIRE(readBoolean({"On"}) == true);
    REQUIRE(readBoolean({"oFf"}) == false);
}

TEST_CASE("[Opcode] denormalize")
{
    REQUIRE(Default::egTimeMod.denormalizeInput(0.0f) == 0.0f);
    REQUIRE(Default::egTimeMod.denormalizeInput(1.0f) == 1.0f);
    REQUIRE(Default::egPercentMod.denormalizeInput(0.0f) == 0.0f);
    REQUIRE(Default::egPercentMod.denormalizeInput(0.01f) == 1.0f);
}

namespace {
template <class T>
void checkStringValueRoundTrip(const OpcodeSpec<T>& spec, absl::string_view input)
{
    INFO("Input: " << input);
    const absl::optional<T> value = Opcode::readOptional(spec, input);
    REQUIRE(value);
    const std::string text = Opcode::stringValue(spec, *value);
    INFO("Written: " << text);
    const absl::optional<T> readBack = Opcode::readOptional(spec, text);
    REQUIRE(readBack);
    REQUIRE(*readBack == *value);
}
} // namespace

TEST_CASE("[Opcode] Write values back as text")
{
    SECTION("Plain floats use the shortest exact form")
    {
        REQUIRE(Opcode::stringValue(Default::volume, 0.0f) == "0");
        REQUIRE(Opcode::stringValue(Default::volume, -6.0f) == "-6");
        REQUIRE(Opcode::stringValue(Default::volume, 0.1f) == "0.1");
        REQUIRE(Opcode::stringValue(Default::volume, 1.0f / 3.0f) == "0.33333334");
        REQUIRE(Opcode::stringValue(Default::filterCutoff, 1234.5f) == "1234.5");
    }

    SECTION("Normalized floats are denormalized")
    {
        REQUIRE(Opcode::stringValue(Default::amplitude, 0.5f) == "50");
        REQUIRE(Opcode::stringValue(Default::pan, -1.0f) == "-100");
        REQUIRE(Opcode::stringValue(Default::loCC, 64.0f / 127.0f) == "64");
        REQUIRE(Opcode::stringValue(Default::loBend, -1.0f) == "-8191");
        REQUIRE(Opcode::stringValue(Default::hiCC, Default::hiCC.normalizeInput(100.0f)) == "100");
        REQUIRE(Opcode::stringValue(Default::hiCC, 1.0f) == "127");
        REQUIRE(Opcode::stringValue(Default::compGain, db2mag(6.0f)) == "6");
    }

    SECTION("Floats read back to the same value")
    {
        for (absl::string_view input : { "0", "-6", "0.1", "12.345678", "-143.99", "48" })
            checkStringValueRoundTrip(Default::volume, input);

        for (absl::string_view input : { "0", "33.3", "100", "9999.9", "0.001" })
            checkStringValueRoundTrip(Default::amplitude, input);

        for (absl::string_view input : { "-100", "-33.3", "0", "12.5", "100" })
            checkStringValueRoundTrip(Default::pan, input);

        for (absl::string_view input : { "0", "1", "63", "64", "100.5", "126", "127" }) {
            checkStringValueRoundTrip(Default::loCC, input);
            checkStringValueRoundTrip(Default::hiCC, input);
            checkStringValueRoundTrip(Default::loVel, input);
            checkStringValueRoundTrip(Default::hiVel, input);
        }

        // A high bound below every MIDI value, which disables the region
        checkStringValueRoundTrip(Default::hiVel, "-1");
        checkStringValueRoundTrip(Default::hiCC, "-1");

        for (absl::string_view input : { "-8192", "-8191", "-1", "0", "100", "8191" }) {
            checkStringValueRoundTrip(Default::loBend, input);
            checkStringValueRoundTrip(Default::hiBend, input);
        }

        for (absl::string_view input : { "-12", "0", "0.5", "6" })
            checkStringValueRoundTrip(Default::compGain, input);
    }

    SECTION("Integers")
    {
        REQUIRE(Opcode::stringValue(Default::offset, int64_t(1234567)) == "1234567");
        REQUIRE(Opcode::stringValue(Default::sampleCount, uint32_t(3)) == "3");
        for (absl::string_view input : { "0", "12", "c4", "127" })
            checkStringValueRoundTrip(Default::key, input);
    }

    SECTION("Booleans")
    {
        REQUIRE(Opcode::stringValue(Default::checkSustain, true) == "on");
        REQUIRE(Opcode::stringValue(Default::checkSustain, false) == "off");
        checkStringValueRoundTrip(Default::checkSustain, "on");
        checkStringValueRoundTrip(Default::checkSustain, "0");
    }

    SECTION("Enumerations")
    {
        for (absl::string_view input : { "attack", "release", "release_key", "first", "legato" })
            checkStringValueRoundTrip(Default::trigger, input);
        for (absl::string_view input : { "no_loop", "one_shot", "loop_continuous", "loop_sustain" })
            checkStringValueRoundTrip(Default::loopMode, input);
        for (absl::string_view input : { "fast", "normal", "time" })
            checkStringValueRoundTrip(Default::offMode, input);
        for (absl::string_view input : { "linear", "power" })
            checkStringValueRoundTrip(Default::widthLaw, input);
        for (absl::string_view input : { "mma", "balance" })
            checkStringValueRoundTrip(Default::panLaw, input);
        for (absl::string_view input : { "current", "previous" })
            checkStringValueRoundTrip(Default::velocityOverride, input);
        for (absl::string_view input : { "gain", "power" })
            checkStringValueRoundTrip(Default::crossfadeCurve, input);
        for (absl::string_view input : { "on", "off" })
            checkStringValueRoundTrip(Default::selfMask, input);
        for (absl::string_view input : { "auto", "on", "off" })
            checkStringValueRoundTrip(Default::oscillator, input);
        for (absl::string_view input : { "peak", "lshelf", "hshelf" })
            checkStringValueRoundTrip(Default::eq, input);
        for (absl::string_view input : { "0", "3", "7" })
            checkStringValueRoundTrip(Default::lfoWave, input);
        for (absl::string_view input : { "lpf_1p", "hpf_1p", "lpf_2p", "hpf_2p", "bpf_2p", "brf_2p",
                 "bpf_1p", "lpf_2p_sv", "hpf_2p_sv", "bpf_2p_sv", "brf_2p_sv", "lpf_4p", "hpf_4p",
                 "lpf_6p", "hpf_6p", "pink", "lsh", "hsh", "peq" })
            checkStringValueRoundTrip(Default::filter, input);
    }

    SECTION("Opcode text")
    {
        REQUIRE(Opcode("sample", "a b.wav").toString() == "sample=a b.wav");
        REQUIRE(Opcode("cutoff_oncc11", "1200").toString() == "cutoff_oncc11=1200");
    }
}
