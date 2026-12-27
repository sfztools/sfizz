// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// The settings of the host which change while notes play

#include "ApiHelpers.h"
#include <string>
#include <vector>

namespace {

const std::string sineFile = R"(
    <region> sample=*sine ampeg_release=0.01 ampeg_sustain=100
)";

void setPreloadSize(api::Synth& synth, unsigned size)
{
    sfizz_set_preload_size(synth.get(), size);
}

// Render a note, call `change` in the middle of it, and return the whole output
template <class F>
std::vector<float> renderAcrossChange(const std::string& file, F&& change)
{
    api::Synth synth;
    synth.addTestFile("looped_flute.wav");
    sfizz_enable_freewheeling(synth.get()); // Waits for the samples, so that the output is the same each time
    setPreloadSize(synth, 1024);
    synth.load(file);
    return api::renderBlocks(synth, [&](api::Synth& s, int block) {
        if (block == 0)
            s.noteOn(0, 60, 100);

        if (block == 10)
            change(s);

        if (block == 20)
            s.noteOff(30, 60, 0);
    });
}

const std::vector<std::string> liveChangeFiles = {
    "<region> sample=*saw ampeg_release=0.05 cutoff=500 lfo1_freq=5 lfo1_cutoff=1200",
    "<region> sample=looped_flute.wav ampeg_release=0.05 eg1_time1=0.1 eg1_level1=1 eg1_pitch=100",
    // The release trigger and the effect carry on in the same instrument
    "<region> sample=looped_flute.wav ampeg_release=0.05 <region> sample=*sine trigger=release ampeg_decay=0.05 ampeg_sustain=0"
    " <effect> type=fverb reverb_wet=100 reverb_input=100",
};

} // namespace

TEST_CASE("[Live settings] Changing the number of voices or the preload size does not change the playing notes", "[host][polyphony]") // #1452
{
    for (const std::string& file : liveChangeFiles) {
        INFO(file);
        const auto expected = renderAcrossChange(file, [](api::Synth&) {});
        REQUIRE(api::peak(expected) > 0.01f);
        CHECK(api::same(renderAcrossChange(file, [](api::Synth& s) { s.setNumVoices(100); }), expected));
        CHECK(api::same(renderAcrossChange(file, [](api::Synth& s) { s.setNumVoices(8); }), expected));
        CHECK(api::same(renderAcrossChange(file, [](api::Synth& s) { setPreloadSize(s, 4096); }), expected));
        CHECK(api::same(renderAcrossChange(file, [](api::Synth& s) { setPreloadSize(s, 256); }), expected));
        CHECK(api::same(renderAcrossChange(file, [](api::Synth& s) {
            for (int i = 1; i < 100; ++i) {
                s.setNumVoices(i);
                setPreloadSize(s, static_cast<unsigned>(100 * i));
            }
        }), expected));
    }
}

TEST_CASE("[Live settings] New notes follow the new number of voices", "[host][polyphony]") // #1452
{
    api::Synth synth;
    synth.setNumVoices(4);
    synth.loadAs("switch_sine.sfz", sineFile);
    const auto playNotes = [&synth](int first, int last) {
        for (int key = first; key < last; ++key)
            synth.noteOn(0, key, 100);
    };

    playNotes(20, 30);
    REQUIRE(synth.numPlayingVoices() == 4);
    synth.renderSeconds(0.1f);

    // Several changes before the audio thread sees one
    synth.setNumVoices(8);
    synth.setNumVoices(2);
    synth.setNumVoices(20);
    playNotes(30, 60);
    REQUIRE(synth.numPlayingVoices() == 20);
    synth.renderSeconds(0.1f);
    REQUIRE(synth.numPlayingVoices() == 20);

    // With less, the notes stay, and each new one takes the place of another
    synth.setNumVoices(2);
    synth.renderSeconds(0.1f);
    REQUIRE(synth.numPlayingVoices() == 20);
    playNotes(60, 70);
    REQUIRE(synth.numPlayingVoices() == 20);
    synth.renderSeconds(0.1f);

    // Once they have ended, the limit is the new one
    for (int key = 0; key < 128; ++key)
        synth.noteOff(0, key, 0);

    synth.renderSeconds(0.1f);
    REQUIRE(synth.numVoices() == 0);
    playNotes(60, 70);
    REQUIRE(synth.numPlayingVoices() == 2);
    // The choked voices take no more than the overflow voices
    REQUIRE(synth.voiceSlots().size() <= 6);
}

TEST_CASE("[Live settings] A load before the audio thread runs has the new number of voices", "[host][polyphony][threads]") // #1452
{
    api::Synth synth { sineFile };
    synth.render();
    constexpr int numVoices = 90;

    SECTION("The change comes before the load")
    {
        synth.setNumVoices(numVoices);
        synth.loadAs("next.sfz", sineFile);
    }

    SECTION("The change comes after the load")
    {
        synth.loadAs("next.sfz", sineFile);
        synth.setNumVoices(numVoices);
    }

    SECTION("The changes come before and after the load")
    {
        synth.setNumVoices(80);
        synth.loadAs("next.sfz", sineFile);
        synth.setNumVoices(numVoices);
    }

    SECTION("The sample rate changes before the audio thread runs")
    {
        synth.setNumVoices(numVoices);
        synth.setSampleRate(96000);
    }

    synth.render();
    CHECK(synth.read<int32_t>("/num_voices") == numVoices);
    for (int key = 0; key < numVoices + 10; ++key)
        synth.noteOn(0, key, 100);

    CHECK(synth.numPlayingVoices() == numVoices);
}

TEST_CASE("[Live settings] The keyswitch and the changes made to the regions stay", "[host][keyswitch]") // #1452
{
    api::Synth synth;
    synth.addTestFile("looped_flute.wav");
    synth.loadAs("live_keyswitch.sfz", R"(
        <global> sw_lokey=36 sw_hikey=37 sw_default=36 key=60
        <region> sw_last=36 sample=*sine
        <region> sw_last=37 sample=looped_flute.wav
    )");
    synth.noteOn(0, 37, 100);
    synth.noteOff(0, 37, 0);
    synth.send("/region1/pan", 50.0f);
    synth.render();
    REQUIRE(synth.read<float>("/region1/pan") == 50.0f);

    synth.setNumVoices(100);
    setPreloadSize(synth, 1024);
    synth.noteOn(0, 60, 100);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "looped_flute.wav" });
    REQUIRE(synth.read<float>("/region1/pan") == 50.0f);
}
