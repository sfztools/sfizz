// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// The pitch, the bend and the CCs of a single note

#include "ApiHelpers.h"
#include <algorithm>
#include <functional>
#include <string>
#include <vector>

using namespace api::literals;

namespace {

using Events = std::function<void(api::Synth&)>;

constexpr int resetFlag { 0x2 };

void noteOnWithPitch(api::Synth& synth, int delay, int note, float pitch)
{
    sfizz_send_hd_note_on_with_pitch(synth.get(), delay, note, pitch, 1.0f);
}

void notePitch(api::Synth& synth, int delay, int note, float pitch)
{
    sfizz_send_hd_note_base_pitch(synth.get(), delay, note, pitch);
}

void noteBend(api::Synth& synth, int delay, int note, float bend)
{
    sfizz_send_hd_per_note_pitch_wheel(synth.get(), delay, note, bend);
}

void noteCC(api::Synth& synth, int delay, int note, int cc, float value)
{
    sfizz_send_hd_per_note_hdcc(synth.get(), delay, note, cc, value);
}

/// Plays the events on a new synth, and returns what follows the first second
std::vector<float> play(const std::string& sfz, const Events& events)
{
    api::Synth synth { sfz };
    events(synth);
    synth.renderSeconds(1.0f);
    return synth.render(8);
}

/// The frequency of a sine, from its zero crossings over about a second
float frequency(api::Synth& synth)
{
    const std::vector<float> output = synth.render(48);
    std::vector<float> crossings;
    for (size_t i = 1; i < output.size(); ++i) {
        if (output[i - 1] < 0.0f && output[i] >= 0.0f)
            crossings.push_back(static_cast<float>(i) - output[i] / (output[i] - output[i - 1]));
    }
    REQUIRE( crossings.size() > 2 );
    return static_cast<float>(api::Synth::sampleRate * (crossings.size() - 1)) / (crossings.back() - crossings.front());
}

} // namespace

TEST_CASE("[PerNote] A note with its own pitch plays the regions of its key", "[pernote]")
{
    const std::string sfz = R"(
        <region> sample=*sine hikey=62
        <region> sample=*saw lokey=63 amp_keytrack=1 fil_keytrack=100 cutoff=500
    )";
    api::Synth synth { sfz };
    noteOnWithPitch(synth, 0, 5, 63.6f);
    REQUIRE( synth.keys() == std::vector<int> { 5 } );
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" } );
    synth.noteOff(0, 64);
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOff(0, 5);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 0 );

    const auto expected = play(sfz, [](api::Synth& s) { s.hdNoteOn(0, 70, 1.0f); });
    REQUIRE( api::peak(expected) > 0.01f );
    CHECK( api::maxDifference(expected, play(sfz, [](api::Synth& s) { noteOnWithPitch(s, 0, 5, 70.0f); })) < 1e-3f );
}

TEST_CASE("[PerNote] Pitch of a note", "[pernote][pitch]")
{
    api::Synth synth { "<region> sample=*sine ampeg_release=5" };

    SECTION("Fractional key")
    {
        noteOnWithPitch(synth, 0, 5, 69.5f);
        CHECK( frequency(synth) == Approx(452.893f).epsilon(1e-4) );
        notePitch(synth, 100, 5, 71.0f);
        synth.render();
        CHECK( frequency(synth) == Approx(493.883f).epsilon(1e-4) );
    }

    SECTION("Note from its number")
    {
        synth.noteOn(0, 69, 127);
        CHECK( frequency(synth) == Approx(440.0f).epsilon(1e-4) );
        notePitch(synth, 100, 69, 71.0f);
        synth.render();
        CHECK( frequency(synth) == Approx(493.883f).epsilon(1e-4) );
    }

    SECTION("The next note with the same number does not change the previous one")
    {
        noteOnWithPitch(synth, 0, 5, 69.0f);
        notePitch(synth, 100, 5, 71.0f);
        synth.render();
        synth.noteOff(0, 5);
        synth.render();
        // A silent note
        sfizz_send_hd_note_on_with_pitch(synth.get(), 0, 5, 50.0f, 0.0001f);
        notePitch(synth, 100, 5, 55.0f);
        synth.render();
        CHECK( frequency(synth) == Approx(493.883f).epsilon(1e-3) );
    }

    SECTION("The tuning does not apply")
    {
        synth.setOption("/tuning_frequency", 432.0f);
        synth.render();
        noteOnWithPitch(synth, 0, 5, 69.0f);
        CHECK( frequency(synth) == Approx(440.0f).epsilon(1e-4) );
    }
}

TEST_CASE("[PerNote] Pitch bend of a note", "[pernote][pitch]")
{
    const std::string sfz = "<region> sample=*sine bend_up=300 bend_down=-100";
    const auto bent = play(sfz, [](api::Synth& s) {
        s.hdPitchWheel(0, 0.75f);
        s.noteOn(0, 60, 127);
    });
    const auto straight = play(sfz, [](api::Synth& s) { s.noteOn(0, 60, 127); });

    CHECK( api::maxDifference(bent, play(sfz, [](api::Synth& s) {
        noteBend(s, 0, 60, 0.75f);
        s.noteOn(0, 60, 127);
    })) < 1e-3f );
    // It adds to the common bend
    CHECK( api::maxDifference(bent, play(sfz, [](api::Synth& s) {
        s.hdPitchWheel(0, 0.25f);
        noteBend(s, 0, 60, 0.5f);
        s.noteOn(0, 60, 127);
    })) < 1e-3f );
    CHECK( api::same(straight, play(sfz, [](api::Synth& s) {
        noteBend(s, 0, 61, 0.75f);
        s.noteOn(0, 60, 127);
    })) );
    CHECK( api::same(straight, play(sfz, [](api::Synth& s) {
        noteBend(s, 0, 60, 0.75f);
        sfizz_manage_per_note_state(s.get(), 60, resetFlag);
        s.noteOn(0, 60, 127);
    })) );
    // Reset All Controllers
    CHECK( api::same(straight, play(sfz, [](api::Synth& s) {
        noteBend(s, 0, 60, 0.75f);
        s.cc(0, 121, 0);
        s.noteOn(0, 60, 127);
    })) );
}

TEST_CASE("[PerNote] CCs of a note", "[pernote][cc]")
{
    // Where a CC can apply, with a modulation or not
    const std::vector<std::string> modulations {
        "pitch_oncc74=700",
        "volume_oncc74=-12",
        "pan_oncc74=100",
        "cutoff=300 cutoff_cc74=3600",
        "xfin_locc74=0 xfin_hicc74=127",
        "ampeg_sustain=20 ampeg_sustain_oncc74=60",
        "ampeg_attack=0 ampeg_attack_oncc74=4",
        "delay_oncc74=1.01",
        "lfo01_freq=3 lfo01_pitch=100 lfo01_delay_oncc74=2",
        "eg01_level1=0 eg01_level1_oncc74=1 eg01_time1=0 eg01_sustain=1 eg01_pitch=500",
    };

    // The values add up exactly, as a rounding of the pitch would build up into
    // a difference of phase
    for (const std::string& opcodes : modulations) {
        INFO( opcodes );
        const std::string sfz = "<region> sample=*saw " + opcodes;

        const auto common = play(sfz, [](api::Synth& s) {
            s.hdcc(0, 74, 0.75f);
            s.render();
            s.noteOn(0, 60, 127);
        });
        const auto none = play(sfz, [](api::Synth& s) {
            s.render();
            s.noteOn(0, 60, 127);
        });
        REQUIRE( api::maxDifference(common, none) > 0.01f );

        CHECK( api::maxDifference(common, play(sfz, [](api::Synth& s) {
            noteCC(s, 0, 60, 74, 0.75f);
            s.render();
            s.noteOn(0, 60, 127);
        })) < 1e-3f );
        CHECK( api::maxDifference(common, play(sfz, [](api::Synth& s) {
            s.hdcc(0, 74, 0.25f);
            noteCC(s, 0, 60, 74, 0.5f);
            s.render();
            s.noteOn(0, 60, 127);
        })) < 1e-3f );
        CHECK( api::same(none, play(sfz, [](api::Synth& s) {
            noteCC(s, 0, 61, 74, 0.75f);
            s.render();
            s.noteOn(0, 60, 127);
        })) );
        CHECK( api::same(none, play(sfz, [](api::Synth& s) {
            noteCC(s, 0, 60, 74, 0.75f);
            sfizz_manage_per_note_state(s.get(), 60, resetFlag);
            s.render();
            s.noteOn(0, 60, 127);
        })) );
    }
}

TEST_CASE("[PerNote] The volume and the pan of a note", "[pernote][cc]")
{
    api::Synth synth;
    synth.addConstantSample("constant.wav", 2.0f);
    synth.load("<region> sample=constant.wav amp_veltrack=0");
    synth.noteOn(0, 60, 127);
    synth.render();
    const float level = synth.render().back();
    REQUIRE( level > 0.01f );

    // The first volume of a note which plays does not silence it on the way
    noteCC(synth, 512, 60, 7, 1.0f);
    for (float sample : synth.render())
        REQUIRE( sample == Approx(level).epsilon(1e-3) );

    // The next ones take the ramp of the CCs
    noteCC(synth, 512, 60, 7, 0.5f);
    const auto ramp = synth.render();
    CHECK( ramp[500] == Approx(level).epsilon(1e-3) );
    CHECK( ramp[576] < 0.95f * level );
    CHECK( ramp[576] > 0.3f * level );
    CHECK( ramp.back() == Approx(0.25f * level).epsilon(1e-2) );

    sfizz_manage_per_note_state(synth.get(), 60, resetFlag);
    noteCC(synth, 0, 60, 10, 0.0f);
    synth.render();
    const auto panned = synth.renderStereo();
    CHECK( panned.left.back() > level );
    CHECK( std::abs(panned.right.back()) < 1e-3f );
}

TEST_CASE("[PerNote] Release regions of a note with its own pitch", "[pernote][release]")
{
    api::Synth synth { R"(
        <group> hikey=62 <region> sample=*sine <region> sample=*triangle trigger=release
        <group> lokey=63 <region> sample=*saw <region> sample=*square trigger=release
    )" };

    SECTION("Without a pedal, and after a glide")
    {
        noteOnWithPitch(synth, 0, 100, 60.0f);
        synth.render();
        notePitch(synth, 0, 100, 70.0f);
        synth.render();
        synth.noteOff(0, 100);
        synth.render();
        CHECK( synth.playingSamples() == std::vector<std::string> { "*triangle" } );
    }

    SECTION("One for each note, even on the same key")
    {
        noteOnWithPitch(synth, 0, 100, 60.0f);
        noteOnWithPitch(synth, 0, 101, 60.25f);
        synth.render();
        synth.noteOff(0, 100);
        synth.render();
        auto samples = synth.playingSamples();
        std::sort(samples.begin(), samples.end());
        CHECK( samples == std::vector<std::string> { "*sine", "*triangle" } );
        synth.cc(0, 64, 127);
        synth.noteOff(0, 101);
        synth.cc(0, 64, 0);
        synth.render();
        CHECK( synth.playingSamples() == std::vector<std::string> { "*triangle", "*triangle" } );
    }

    for (int pedal : { 64, 66 }) {
        DYNAMIC_SECTION("With the pedal " << pedal)
        {
            noteOnWithPitch(synth, 0, 100, 60.0f);
            synth.render();
            synth.cc(0, pedal, 127);
            synth.render();
            synth.noteOff(0, 100);
            synth.render();
            CHECK( synth.playingSamples() == std::vector<std::string> { "*sine" } );
            synth.cc(0, pedal, 0);
            synth.render();
            CHECK( synth.playingSamples() == std::vector<std::string> { "*triangle" } );
        }
    }
}

TEST_CASE("[PerNote] Keyswitches follow the pitch", "[pernote][keyswitch]")
{
    api::Synth synth { R"(
        <global> sw_lokey=24 sw_hikey=25 sw_default=24 lokey=40
        <region> sample=*sine sw_last=24
        <region> sample=*saw sw_last=25
    )" };
    noteOnWithPitch(synth, 0, 60, 25.0f);
    synth.noteOff(0, 60);
    synth.noteOn(0, 60, 127);
    CHECK( synth.playingSamples() == std::vector<std::string> { "*saw" } );
}

TEST_CASE("[PerNote] Numbers and counts out of range", "[pernote]")
{
    api::Synth synth { "<region> sample=*sine" };
    synth.noteOn(0, 60, 127);
    for (int note : { -1, 128 }) {
        notePitch(synth, 0, note, 60.0f);
        noteBend(synth, 0, note, 0.5f);
        noteCC(synth, 0, note, 74, 0.5f);
        sfizz_manage_per_note_state(synth.get(), note, resetFlag);
    }
    for (int cc = 0; cc < 40; ++cc) {
        for (int delay = 0; delay < 1000; delay += 5)
            noteCC(synth, delay, 60, cc, 0.5f);
    }
    const auto output = synth.render(2);
    CHECK( api::allFinite(output) );
    CHECK( synth.numVoices() == 1 );
}
