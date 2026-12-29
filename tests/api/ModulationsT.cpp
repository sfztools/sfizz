// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <catch2/generators/catch_generators.hpp>
#include <algorithm>
#include <memory>
#include <ostream>
#include <string>
#include <vector>

// These tests listen to the modulations: a source which stays at a depth has to
// sound the same as an opcode which sets the target to this value

using Catch::Approx;

namespace {

struct Pair {
    std::string modulated;
    std::string fixed;
};

using Prepare = void (*)(api::Synth& synth);

api::Synth::Stereo renderNote(const std::string& opcodes, Prepare prepare)
{
    INFO( opcodes );
    api::Synth synth;
    synth.addTestFile("stereo_sample.wav");
    synth.load("<control> set_hdcc1=1 set_hdcc2=0 set_hdcc3=0.6 set_hdcc425=1 <region> key=60 " + opcodes);
    prepare(synth);
    synth.render();
    synth.noteOn(0, 60, 127);
    const api::Synth::Stereo output = synth.renderStereo(8);
    REQUIRE( api::allFinite(output) );
    REQUIRE( api::peak(output) > 0.01f );
    return output;
}

/// The sound of a note while CC3 goes from 0 to 1 at once
api::Synth::Stereo renderStep(const std::string& opcodes)
{
    INFO( opcodes );
    api::Synth synth { "<region> key=60 " + opcodes };
    synth.noteOn(0, 60, 127);
    synth.render();
    synth.hdcc(0, 3, 1.0f);
    const api::Synth::Stereo output = synth.renderStereo(4);
    REQUIRE( api::allFinite(output) );
    REQUIRE( api::peak(output) > 0.01f );
    return output;
}

api::Synth::Stereo renderLfoDepthNote(const std::string& opcodes, int cc117, int cc118)
{
    INFO( opcodes );
    constexpr int framesPerBlock = 480;
    api::Synth synth;
    synth.setSamplesPerBlock(framesPerBlock);
    synth.load("<region> sample=*sine key=60 " + opcodes);
    synth.cc(0, 117, cc117);
    synth.cc(0, 118, cc118);
    synth.render(api::Synth::sampleRate / (2 * framesPerBlock));
    synth.noteOn(0, 60, 100);
    const api::Synth::Stereo output = synth.renderStereo(2 * api::Synth::sampleRate / framesPerBlock);
    REQUIRE( api::allFinite(output) );
    REQUIRE( api::peak(output) > 0.01f );
    return output;
}

/// The modulations sound the same as the fixed opcodes, and otherwise than the
/// region with neither of them
void requireSameSounds(const std::string& region, const std::vector<Pair>& pairs, Prepare prepare = [](api::Synth&) {})
{
    const api::Synth::Stereo plain = renderNote(region, prepare);
    const float level = api::peak(plain);
    for (const Pair& pair : pairs) {
        CAPTURE( pair.modulated, pair.fixed );
        const api::Synth::Stereo modulated = renderNote(region + " " + pair.modulated, prepare);
        CHECK( api::maxDifference(modulated, plain) > 0.01f * level );
        CHECK( api::maxDifference(modulated, renderNote(region + " " + pair.fixed, prepare)) < 0.002f * level );
    }
}

const std::string filters { "sample=*saw fil_type=pkf_2p cutoff=500 resonance=6 fil_gain=6 "
    "fil2_type=lpf_2p cutoff2=2000 resonance2=6 cutoff3=4000 resonance3=1" };
const std::string equalizers { "sample=*saw eq1_gain=12 eq1_freq=300 eq1_bw=1 "
    "eq2_gain=12 eq2_freq=1000 eq2_bw=1 eq3_gain=12 eq3_freq=4000 eq3_bw=1" };

} // namespace

TEST_CASE("[Modulations] Controllers", "[modulation][cc]") // #335
{
    requireSameSounds("sample=stereo_sample.wav", {
        { "amplitude_oncc1=59", "amplitude=59" },
        { "volume_oncc1=-6", "volume=-6" },
        { "pitch_oncc1=71", "tune=71" },
        { "pan_oncc1=12.5", "pan=12.5" },
        { "width_oncc1=-50", "width=50" },
        { "position_oncc1=40", "position=40" },
        // The value is 0.6, which is in the step at a half
        { "pan_oncc3=100 pan_stepcc3=50", "pan=50" },
        // The curve 2 goes from 1 to 0
        { "pan_oncc2=50 pan_curvecc2=2", "pan=50" },
        // A value which does not change is not smoothed
        { "pan_oncc1=50 pan_smoothcc1=100", "pan=50" },
        { "width_oncc425=-50", "width=50" }, // Above the CCs of MIDI
    });
}

TEST_CASE("[Modulations] smoothcc/stepcc/curvecc without oncc create no modulation", "[modulation]") // #1342
{
    // As in ARIA/Sforzando and LinuxSampler
    const Prepare nothing = [](api::Synth&) {};
    const std::string region { "sample=*saw pitch_oncc3=1200 amplitude_oncc1=35" };
    const api::Synth::Stereo plain = renderNote(region, nothing);
    for (const char* opcode : { "amplitude_smoothcc4=100", "amplitude_stepcc4=10", "amplitude_curvecc4=1", "pan_curvecc4=1" }) {
        CAPTURE( opcode );
        REQUIRE( api::maxDifference(renderNote(region + " " + opcode, nothing), plain) == 0.0f );
        api::Synth synth { "<region> " + region + " " + opcode };
        REQUIRE( !synth.usesCC(4) );
    }
}

TEST_CASE("[Modulations] smoothcc, before or after oncc", "[modulation]") // #1342
{
    const struct {
        const char* region;
        const char* oncc;
        const char* smoothcc;
    } modulations[] {
        { "sample=*saw", "pan_oncc3=50", "pan_smoothcc3=32" },
        { "sample=*saw cutoff=1000", "resonance_oncc3=20", "resonance_smoothcc3=32" },
        { "sample=*saw eq3_gain=12 eq3_freq=1000 eq3_bw=0.5", "eq3_bw_oncc3=3", "eq3_bw_smoothcc3=32" },
        { "sample=*saw lfo1_volume=6 lfo1_freq=20", "lfo1_freq_oncc3=100", "lfo1_freq_smoothcc3=32" },
    };
    for (const auto& [region, oncc, smoothcc] : modulations) {
        const std::string start = std::string(region) + " ";
        const api::Synth::Stereo smoothed = renderStep(start + oncc + " " + smoothcc);
        CAPTURE( oncc );
        CHECK( api::maxDifference(smoothed, renderStep(start + oncc)) > 0.01f );
        CHECK( api::maxDifference(smoothed, renderStep(start + smoothcc + " " + oncc)) == 0.0f );
    }
}

TEST_CASE("[Modulations] A CC which moves by one step", "[modulation][cc][crash]")
{
    // For some steps, such as 4.9999995 which an export writes for 5, the change
    // over the step rounds to a bit less than 1. It was a division by zero.
    const char* step = GENERATE("4.9999995", "3.3", "7.1", "9.7", "12.3", "14.7", "19.3", "33.3");
    api::Synth synth { std::string("<region> sample=*sine pan_oncc36=100 pan_stepcc36=") + step };
    synth.noteOn(0, 60, 100);
    for (int value = 0; value < 127; ++value) {
        CAPTURE( step, value );
        synth.cc(0, 36, value);
        synth.render();
        synth.cc(100, 36, value + 1);
        const auto output = synth.renderStereo();
        REQUIRE( api::allFinite(output) );
        REQUIRE( api::peak(output) > 0.01f );
    }
}

TEST_CASE("[Modulations] Controllers of the filters", "[modulation][cc]") // #424
{
    requireSameSounds(filters, {
        { "cutoff_oncc1=1200", "cutoff=1000" },
        { "cutoff2_cc2=-1200 cutoff2_curvecc2=2", "cutoff2=1000" },
        { "resonance2_oncc1=6 resonance2_smoothcc1=10", "resonance2=12" },
        { "resonance3_oncc1=10", "resonance3=11" },
        { "fil1_gain_oncc3=12 fil1_gain_stepcc3=6", "fil_gain=12" },
    });
}

TEST_CASE("[Modulations] Controllers of the equalizers", "[modulation][cc]") // #424
{
    requireSameSounds(equalizers, {
        { "eq1_gain_oncc3=12 eq1_gain_stepcc3=6", "eq1_gain=18" },
        { "eq2_freq_oncc2=300 eq2_freq_curvecc2=2", "eq2_freq=1300" },
        { "eq3_bw_oncc1=2 eq3_bw_smoothcc1=10", "eq3_bw=3" },
    });
}

/// Makes the LFO or the envelope of a number stay at 1
static std::vector<Pair> withSource(const char* source, std::vector<Pair> pairs)
{
    for (Pair& pair : pairs) {
        const std::string prefix = source + pair.modulated.substr(0, 1);
        pair.modulated = prefix + pair.modulated.substr(1)
            + (std::string(source) == "lfo"
                    ? " " + prefix + "_freq=0.01 " + prefix + "_wave=3"
                    : " " + prefix + "_time1=0 " + prefix + "_level1=1 " + prefix + "_sustain=1");
    }

    return pairs;
}

TEST_CASE("[Modulations] LFOs and flexible envelopes", "[modulation][lfo]") // #424
{
    const char* source = GENERATE("lfo", "eg");
    CAPTURE( source );

    SECTION("Voice")
    {
        requireSameSounds("sample=stereo_sample.wav width=0", withSource(source, {
            { "1_amplitude=59", "amplitude=59" },
            { "1_pan=50", "pan=50" },
            { "1_width=100", "width=100" },
            { "1_pitch=100", "tune=100" },
            { "1_volume=-6", "volume=-6" },
        }));
        requireSameSounds("sample=stereo_sample.wav", withSource(source, {
            { "1_position=40", "position=40" },
        }));
    }

    SECTION("Filters")
    {
        requireSameSounds(filters, withSource(source, {
            { "1_cutoff1=1200", "cutoff=1000" },
            { "2_cutoff=1200", "cutoff=1000" },
            { "3_resonance=6", "resonance=12" },
            { "4_resonance1=6", "resonance=12" },
            { "5_resonance2=6", "resonance2=12" },
            { "6_fil1gain=6", "fil_gain=12" },
        }));
    }

    SECTION("Equalizers")
    {
        requireSameSounds(equalizers, withSource(source, {
            { "1_eq1bw=2", "eq1_bw=3" },
            { "2_eq2freq=300", "eq2_freq=1300" },
            { "3_eq3gain=-6", "eq3_gain=6" },
            { "4_eq3bw=2", "eq3_bw=3" },
            { "5_eq2gain=-6", "eq2_gain=6" },
            { "6_eq1freq=300", "eq1_freq=600" },
        }));
    }
}

TEST_CASE("[Modulations] Flexible envelopes of the amplitude", "[modulation]") // #445
{
    const std::string envelopes { "sample=*saw "
        "eg1_time1=0 eg1_level1=0.25 eg1_sustain=1 "
        "eg2_time1=0 eg2_level1=0.5 eg2_sustain=1 " };
    requireSameSounds(envelopes, {
        { "eg1_ampeg=1", "amplitude=25" },
        { "eg2_ampeg=1", "amplitude=50" },
        { "eg1_ampeg=1 eg2_ampeg=1", "amplitude=25" }, // The first one replaces the amplitude envelope
    });
}

TEST_CASE("[Modulations] Aftertouch", "[modulation]") // #630
{
    requireSameSounds(filters, {
        { "cutoff_chanaft=1200", "cutoff=1000" },
        { "cutoff2_chanaft=1200", "cutoff2=4000" },
    }, [](api::Synth& synth) { synth.channelAftertouch(0, 127); });
}

TEST_CASE("[Modulations] The older LFOs", "[modulation][lfo]") // #693
{
    const std::string region { "sample=*saw cutoff=1000 " };
    // Fast enough for the voice to hear several cycles
    const std::string amplitude { region + "amplfo_freq=20 " };
    const std::string pitch { region + "pitchlfo_freq=20 " };
    const std::string filter { region + "fillfo_freq=20 " };
    const Prepare aftertouch = [](api::Synth& synth) {
        synth.channelAftertouch(0, 127);
        synth.polyAftertouch(0, 60, 127);
    };

    for (const std::string source : { "_oncc1", "chanaft", "polyaft" }) {
        requireSameSounds(amplitude, { { "amplfo_depth" + source + "=10", "amplfo_depth=10" } }, aftertouch);
        requireSameSounds(pitch, { { "pitchlfo_depth" + source + "=1200", "pitchlfo_depth=1200" } }, aftertouch);
        requireSameSounds(filter, { { "fillfo_depth" + source + "=-3600", "fillfo_depth=-3600" } }, aftertouch);
        requireSameSounds(amplitude + "amplfo_depth=10", { { "amplfo_freq" + source + "=10", "amplfo_freq=30" } }, aftertouch);
        requireSameSounds(pitch + "pitchlfo_depth=1200", { { "pitchlfo_freq" + source + "=10", "pitchlfo_freq=30" } }, aftertouch);
        requireSameSounds(filter + "fillfo_depth=1200", { { "fillfo_freq" + source + "=10", "fillfo_freq=30" } }, aftertouch);
    }

    // The other spellings
    requireSameSounds(pitch + "pitchlfo_depth=1200", { { "pitchlfo_freq_cc1=10", "pitchlfo_freq=30" } });
    requireSameSounds(filter + "fillfo_depth=1200", { { "fillfo_freqcc1=10", "fillfo_freq=30" } });
}

TEST_CASE("[Modulations] The depth of the older envelopes", "[modulation]") // #730
{
    requireSameSounds("sample=*saw cutoff=1000 pitcheg_attack=0.1 pitcheg_sustain=50 fileg_attack=0.1 fileg_sustain=50", {
        { "pitcheg_depth_oncc1=1200", "pitcheg_depth=1200" },
        { "pitcheg_depthcc1=1200", "pitcheg_depth=1200" },
        { "fileg_depth_oncc1=-3600", "fileg_depth=-3600" },
        { "fileg_depthcc1=-3600", "fileg_depth=-3600" },
    });
}

TEST_CASE("[Modulations] Controllers of the LFOs", "[modulation][lfo][cc]") // #747
{
    requireSameSounds("sample=*saw lfo1_volume=6 lfo1_freq=20", {
        { "lfo1_freq_cc1=10", "lfo1_freq=30" },
        { "lfo1_freq_cc2=10 lfo1_freq_curvecc2=2 lfo1_freq_smoothcc2=10", "lfo1_freq=30" },
        { "lfo1_freq_cc3=20 lfo1_freq_stepcc3=10", "lfo1_freq=30" },
        { "lfo1_phase_cc1=0.25", "lfo1_phase=0.25" },
        { "lfo1_phase_cc3=0.5 lfo1_phase_stepcc3=0.25 lfo1_phase_smoothcc3=10", "lfo1_phase=0.25" },
    });
}

TEST_CASE("[Modulations] CC-modulated LFO depths stay with their connections", "[modulation][lfo][cc]")
{
    const std::string sharedCC {
        "lfo03_freq=3 lfo03_volume_oncc117=6 "
        "lfo04_freq=5 lfo04_volume_oncc117=12"
    };

    SECTION("A shared CC matches the static depths")
    {
        const struct {
            int cc;
            const char* opcodes;
        } controls[] {
            { 64, "lfo03_freq=3 lfo03_volume=3.023622047 lfo04_freq=5 lfo04_volume=6.047244094" },
            { 127, "lfo03_freq=3 lfo03_volume=6 lfo04_freq=5 lfo04_volume=12" },
        };
        for (const auto& control : controls) {
            CAPTURE( control.cc );
            const api::Synth::Stereo modulated = renderLfoDepthNote(sharedCC, control.cc, 0);
            const api::Synth::Stereo fixed = renderLfoDepthNote(control.opcodes, control.cc, 0);
            CHECK( api::maxDifference(modulated, fixed) < 1e-5f );
        }
    }

    SECTION("Independent CCs match the solo LFO controls")
    {
        const std::string both {
            "lfo03_freq=3 lfo03_volume_oncc117=6 "
            "lfo04_freq=5 lfo04_volume_oncc118=12"
        };
        const std::string lfo3 { "lfo03_freq=3 lfo03_volume_oncc117=6" };
        const std::string lfo4 { "lfo04_freq=5 lfo04_volume_oncc118=12" };
        CHECK( api::maxDifference(
            renderLfoDepthNote(both, 127, 0), renderLfoDepthNote(lfo3, 127, 0)) == 0.0f );
        CHECK( api::maxDifference(
            renderLfoDepthNote(both, 0, 127), renderLfoDepthNote(lfo4, 0, 127)) == 0.0f );
    }
}

TEST_CASE("[Modulations] The controllers which follow the notes and the wheels", "[modulation][cc]") // #753
{
    requireSameSounds("sample=*sine", {
        { "pitch_oncc128=1200", "tune=1200" }, // The pitch bend, whose own range is 0 here
        { "pitch_oncc129=1200", "tune=1200" }, // The channel aftertouch
        { "pitch_oncc131=1200", "tune=1200" }, // The velocity of the note
        { "pitch_oncc133=1270", "tune=600" }, // The key
    }, [](api::Synth& synth) {
        synth.channelAftertouch(0, 127);
        synth.pitchWheel(0, 8191);
    });

    // The velocity of the note off, for the regions that it starts
    const auto renderRelease = [](const std::string& opcodes) {
        api::Synth synth { "<global> key=60 <region> sample=*silence <region> trigger=release sample=*sine " + opcodes };
        synth.noteOn(0, 60, 127);
        synth.noteOff(1, 60, 127);
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
        return synth.renderStereo(4);
    };
    const api::Synth::Stereo release = renderRelease("pitch_oncc132=1200");
    CHECK( api::maxDifference(release, renderRelease("")) > 0.01f );
    CHECK( api::maxDifference(release, renderRelease("tune=1200")) < 1e-3f );

    // These are random or alternate from a note to the next: at least one of
    // the notes sounds otherwise
    for (int number : { 134, 135, 136, 137 }) {
        CAPTURE( number );
        api::Synth synth { "<region> sample=*sine pitch_oncc" + std::to_string(number) + "=1200" };
        api::Synth plain { "<region> sample=*sine" };
        float largest { 0.0f };
        for (int key = 40; key < 60; ++key) {
            for (api::Synth* s : { &synth, &plain }) {
                s->allSoundOff();
                s->noteOn(0, key, 100);
            }
            largest = std::max(largest, api::maxDifference(synth.render(4), plain.render(4)));
        }
        CHECK( largest > 0.01f );
    }
}

TEST_CASE("[Modulations] CC132 is the velocity of the note off", "[modulation][cc][release]")
{
    // A pedal can start the release voices later, and together
    const int pedal = GENERATE(0, 64, 66);
    CAPTURE( pedal );
    const auto render = [pedal](const std::string& key60, const std::string& key62) {
        api::Synth synth { "<global> sample=*sine trigger=release rt_dead=on"
            " <region> key=60 " + key60 + " <region> key=62 " + key62 };
        synth.hdNoteOn(0, 60, 0.75f);
        synth.hdNoteOn(0, 62, 0.75f);
        if (pedal != 0)
            synth.cc(1, pedal, 127);

        synth.hdNoteOff(2, 60, 0.25f);
        synth.hdNoteOff(3, 62, 0.5f);
        if (pedal != 0)
            synth.cc(4, pedal, 0);

        REQUIRE( synth.numVoices() == 2 );
        return synth.renderStereo(4);
    };

    const auto output = render("pitch_oncc132=1200", "pitch_oncc132=1200");
    REQUIRE( api::peak(output) > 0.01f );
    CHECK( api::maxDifference(output, render("tune=300", "tune=600")) < 1e-3f );
}

namespace {

/// Whether CC7 and CC11 change the volume, and CC10 the pan
struct Implicit {
    bool volume;
    bool expression;
    bool pan;
    bool operator==(const Implicit& other) const
    {
        return volume == other.volume && expression == other.expression && pan == other.pan;
    }
};

std::ostream& operator<<(std::ostream& os, const Implicit& implicit)
{
    return os << (implicit.volume ? "volume " : "") << (implicit.expression ? "expression " : "") << (implicit.pan ? "pan" : "");
}

Implicit implicitControllers(const std::string& sfz, bool legacyLevels = false)
{
    INFO( sfz );
    api::Synth synth;
    synth.setOption("/legacy_levels", legacyLevels);
    REQUIRE( synth.tryLoad("test.sfz", sfz) );
    // Not at the limits, for the regions that they switch on
    const auto render = [&](int cc7, int cc10, int cc11) {
        synth.allSoundOff();
        synth.cc(0, 7, cc7);
        synth.cc(0, 10, 1);
        synth.cc(1, 10, cc10);
        synth.cc(0, 11, cc11);
        synth.noteOn(2, 60, 127);
        synth.render(20); // The smoothing
        return synth.renderStereo(4);
    };
    const auto full = render(126, 64, 126);
    REQUIRE( api::rms(full.left) > 0.01 );
    REQUIRE( api::rms(full.left) == Approx(api::rms(full.right)).epsilon(0.05) );
    const auto panned = render(126, 3, 126);
    return {
        api::rms(render(2, 64, 126).left) < 0.1 * api::rms(full.left),
        api::rms(render(126, 64, 2).left) < 0.1 * api::rms(full.left),
        api::rms(panned.right) < 0.5 * api::rms(panned.left),
    };
}

std::string withNumber(std::string mention, int number)
{
    const size_t position = mention.find("ccN");
    REQUIRE( position != std::string::npos );
    mention.replace(position, 3, "cc" + std::to_string(number));
    const size_t next = mention.find("ccN");
    return next == std::string::npos ? mention : withNumber(mention, number);
}

} // namespace

TEST_CASE("[Modulations] CC11 is the expression only with the legacy levels", "[modulation][cc]") // #1357
{
    const std::string sfz { "<region> sample=*sine" };
    REQUIRE( implicitControllers(sfz, true) == Implicit { true, true, true } );
    REQUIRE( implicitControllers(sfz) == Implicit { true, false, true } );

    // The option stays for the next loads
    api::Synth synth;
    synth.setOption("/legacy_levels", true);
    for (int load = 0; load < 2; ++load) {
        synth.loadAs(std::to_string(load), sfz);
        synth.cc(0, 11, 0);
        synth.noteOn(0, 60, 127);
        synth.render(20);
        REQUIRE( api::peak(synth.render()) < 1e-3f );
    }

    // Until it changes
    synth.setOption("/legacy_levels", false);
    synth.loadAs("without.sfz", sfz);
    synth.allSoundOff();
    synth.cc(0, 11, 0);
    synth.noteOn(0, 60, 127);
    synth.render(20);
    REQUIRE( api::peak(synth.render()) > 0.01f );
}

TEST_CASE("[Modulations] CC7 and CC10 have an implicit target unless the file mentions them", "[modulation][cc]") // #1438
{
    for (const std::string sfz : {
             "<region> sample=*sine",
             "<control> set_cc8=64 label_cc70=Foo <region> sample=*sine",
             "<region> sample=*sine sustain_cc=7 sostenuto_cc=10",
             "<curve> curve_index=17 v007=0.5 <region> sample=*sine",
             "// cutoff_oncc7=1 cutoff_oncc10=1\n<region> sample=*sine",
         })
        REQUIRE( implicitControllers(sfz) == Implicit { true, false, true } );

    // None of these connects the CC to anything
    for (const std::string mention : {
             "<control> set_ccN=100 <region> sample=*sine",
             "<control> set_hdccN=0.5 <region> sample=*sine",
             "<control> label_ccN=Foo <region> sample=*sine",
             "<control> unknown_ccN=1 <region> sample=*sine",
             "<region> sample=*sine loccN=0 hiccN=127",
             "<region> sample=*sine amplitude_smoothccN=100",
             "<region> sample=*sine unknown_onccN=1",
             "<region> sample=*sine <group> tune_onccN=1",
             "<region> sample=*sine <region> sample=missing.wav tune_onccN=1",
             "<region> sample=*sine <effect> type=eq bus=main eq1_gain_onccN=1",
             "<unknown> tune_onccN=1 <region> sample=*sine",
             "<region> sample=*sine tune_onccN=1",
         }) {
        REQUIRE( implicitControllers(withNumber(mention, 7)) == Implicit { false, false, true } );
        REQUIRE( implicitControllers(withNumber(mention, 10)) == Implicit { true, false, false } );
    }

    REQUIRE( implicitControllers("<region> sample=*sine on_locc10=1 on_hicc10=1") == Implicit { true, false, false } );

    // Only the regions matter with legacy levels
    REQUIRE( implicitControllers("<control> set_cc7=100 label_cc10=Foo <region> sample=*sine", true) == Implicit { true, true, true } );
    REQUIRE( implicitControllers("<region> sample=*sine locc7=1 on_locc10=1 on_hicc10=1", true) == Implicit { false, true, false } );
}

TEST_CASE("[Modulations] Synths sum the sources of a target in the same order", "[modulation]") // #1386
{
    // (1200 - 1200) + 0.0001 and (1200 + 0.0001) - 1200 differ in float, so the
    // order the sources are summed in shows in the output. Synths alive at the
    // same time hold their connection tables at different addresses.
    std::vector<std::unique_ptr<api::Synth>> synths;
    for (int i = 0; i < 64; ++i)
        synths.push_back(std::make_unique<api::Synth>(R"(
            <control> set_cc20=127 set_cc21=127 set_cc22=127
            <region> sample=*sine pitch_oncc20=1200 pitch_oncc21=-1200 pitch_oncc22=0.0001
        )"));

    std::vector<std::vector<float>> outputs;
    for (const auto& synth : synths) {
        synth->noteOn(0, 60, 100);
        outputs.push_back(synth->render());
    }

    REQUIRE( api::peak(outputs[0]) > 0.0f );
    for (const auto& output : outputs)
        REQUIRE( api::maxDifference(output, outputs[0]) == 0.0f );
}

TEST_CASE("[Modulations] Regions with different modulations do not mix them up", "[modulation]") // #1474
{
    // The regions share the buffers of the modulations: together, they have to
    // sound like the sum of each one by itself
    const auto render = [](const std::vector<int>& keys) {
        api::Synth synth { R"(
            <region> key=60 sample=*sine lfo1_freq=5 lfo1_pitch=50 amplitude_oncc20=50
            <region> key=62 sample=*saw pitcheg_decay=0.1 pitcheg_depth=600
                cutoff=800 cutoff_oncc21=1200 lfo1_freq=3 lfo1_cutoff=600 lfo1_freq_oncc22=2
                eg1_time1=0.05 eg1_level1=1 eg1_sustain=1 eg1_volume=-6 pan_oncc23=40
            <region> key=64 sample=*sine
        )" };
        for (int number : { 20, 21, 22, 23 })
            synth.cc(0, number, 90);

        for (int key : keys)
            synth.noteOn(0, key, 100);

        return synth.renderStereo(10);
    };

    api::Synth::Stereo sum = render({ 60 });
    for (int key : { 62, 64 }) {
        const api::Synth::Stereo single = render({ key });
        for (size_t i = 0; i < sum.left.size(); ++i) {
            sum.left[i] += single.left[i];
            sum.right[i] += single.right[i];
        }
    }

    REQUIRE( api::peak(sum.left) > 0.1f );
    REQUIRE( api::maxDifference(render({ 60, 62, 64 }), sum) < 1e-5f );
}
