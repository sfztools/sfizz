// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// The groups which turn each other off, with off_by

#include "ApiHelpers.h"
#include <algorithm>
#include <string>
#include <vector>

TEST_CASE("[Choke] end=-1 voices are immediately killed after triggering but they kill other voices", "[choke][polyphony]") // #380
{
    api::Synth synth;

    synth.load(R"(
        <region> key=60 end=-1 sample=*sine
        <region> key=61 end=-1 sample=*silence
        <region> key=62 sample=*sine off_by=2
        <region> key=63 end=-1 sample=*saw group=2
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOn(0, 61, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOn(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(1, 63, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 0 );
}

TEST_CASE("[Choke] end=0 voices are immediately killed after triggering but they kill other voices", "[choke][polyphony]") // #380
{
    api::Synth synth;

    synth.load(R"(
        <region> key=60 end=0 sample=*sine
        <region> key=61 end=0 sample=*silence
        <region> key=62 sample=*sine off_by=2
        <region> key=63 end=0 sample=*saw group=2
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOn(0, 61, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOn(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(1, 63, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 0 );
}

TEST_CASE("[Choke] Off by alone and repeated", "[choke][polyphony]") // #393
{
    api::Synth synth;

    synth.load(R"(
        <region> group=1 off_by=1 sample=*sine key=60
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
}

TEST_CASE("[Choke] Off by alone and repeated with hint_self_choke=cakewalk", "[choke][polyphony]") // #1421
{
    api::Synth synth;

    synth.load(R"(
        <control> hint_self_choke=cakewalk
        <region> group=1 off_by=1 sample=*sine key=60
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 2 );
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 3 );
}

TEST_CASE("[Choke] Off by same note and group", "[choke][polyphony]") // #393
{
    api::Synth synth;

    synth.load(R"(
        <region> group=1 off_by=1 sample=*saw transpose=12 key=60
        <region> group=1 off_by=1 sample=*triangle key=60
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*triangle" } );
}

TEST_CASE("[Choke] Off by same note and group with hint_self_choke=cakewalk", "[choke][polyphony]") // #1421
{
    api::Synth synth;

    synth.load(R"(
        <control> hint_self_choke=cakewalk
        <region> group=1 off_by=1 sample=*saw transpose=12 key=60
        <region> group=1 off_by=1 sample=*triangle key=60
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 2 );
}

TEST_CASE("[Choke] Off by with CC switches", "[choke][polyphony][cc]") // #413
{
    api::Synth synth;

    synth.load(R"(
        <group> ampeg_decay=5 ampeg_sustain=0 ampeg_release=5 key=60
        <region> sample=*saw transpose=12   group=1   off_by=2 hicc4=63
        <region> sample=*triangle           group=2   off_by=1 locc4=64
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" });
    synth.cc(0, 4, 127);
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*triangle" });
    synth.cc(0, 4, 0);
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" });
}

TEST_CASE("[Choke] Off by a CC event", "[choke][polyphony][cc]") // #778
{
    api::Synth synth;

    synth.load(R"(
        <region> group=1 off_by=2 sample=*saw
        <region> group=2 hikey=-1 on_locc67=127 on_hicc67=127 sample=*sine
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" });
    synth.cc(10, 67, 127);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" });
}

TEST_CASE("[Choke] CC triggered off by a CC event", "[choke][polyphony][cc]") // #917
{
    api::Synth synth;

    synth.load(R"(
        <region> group=1 off_by=2 sample=*saw hikey=-1 on_locc64=126 on_hicc64=127
        <region> group=2 sample=*triangle hikey=-1 on_locc64=0 on_hicc64=1
    )");
    synth.cc(0, 64, 127);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" });
    synth.cc(0, 64, 0);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*triangle" });
}

TEST_CASE("[Choke] Off by a note-off event", "[choke][polyphony]") // #778
{
    api::Synth synth;

    synth.load(R"(
        <region> key=60 group=1 off_by=2 sample=*saw
        <region> key=62 sample=*sine
        <region> key=62 trigger=release group=2 sample=*silence
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" });
    synth.noteOn(0, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw", "*sine" });
    synth.noteOff(10, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*silence" });
}

TEST_CASE("[Choke] Off by standard", "[choke][polyphony]") // #380
{
    api::Synth synth;

    synth.load(R"(
        <region> group=1 off_by=2 sample=*saw transpose=12 key=60
        <region> group=2 off_by=1 sample=*triangle key=62
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(10, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*triangle" } );
    synth.noteOn(10, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" } );
}

TEST_CASE("[Choke] Off by negative groups", "[choke][polyphony]") // #934
{
    api::Synth synth;

    synth.load(R"(
        <region> group=-1 off_by=-2 sample=*saw transpose=12 key=60
        <region> group=-2 off_by=-1 sample=*triangle key=62
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(10, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*triangle" } );
    synth.noteOn(10, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" } );
}

TEST_CASE("[Choke] Off by same group", "[choke][polyphony]") // #380
{
    api::Synth synth;

    synth.load(R"(
        <region> group=1 off_by=1 sample=*saw transpose=12 key=60
        <region> group=1 off_by=1 sample=*triangle key=62
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOn(10, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*triangle" } );
    synth.noteOn(10, 60, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" } );
}

TEST_CASE("[Choke] Off by with staccato notes", "[choke][polyphony]") // #972
{
    api::Synth synth;

    synth.load(R"(
        <region> group=1 off_by=1 sample=*sine ampeg_release=2
    )");
    synth.noteOn(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
    synth.noteOff(0, 60, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 0 );
    REQUIRE( synth.numVoices() == 1 );
    synth.noteOn(0, 62, 85);
    synth.settle();
    REQUIRE( synth.keys() == std::vector<int> { 62 } );
}

TEST_CASE("[Choke] Reuse offed voices in the last case scenario for new notes", "[choke][polyphony]") // #1088
{
    api::Synth synth;
    synth.setNumVoices(2);
    synth.load("<region> sample=*sine ampeg_release=10");
    synth.noteOn(0, 60, 63);
    synth.render();
    REQUIRE( synth.keys() == std::vector<int> { 60 } );
    for (int i = 61; i < 80; ++i) {
        synth.noteOn(0, i, 63);
        synth.render();
        std::vector<int> playing;
        for (int slot : synth.voiceSlots()) {
            const std::string prefix = "/voice" + std::to_string(slot);
            if (synth.read<std::string>(prefix + "/state") == "playing")
                playing.push_back(synth.read<int32_t>(prefix + "/trigger_number"));
        }
        std::sort(playing.begin(), playing.end());
        REQUIRE( playing == std::vector<int> { i - 1, i } );
    }
}

TEST_CASE("[Choke] A note-off does not postpone the end of a choked note", "[choke]") // #1503
{
    const auto play = [](bool noteOff) {
        api::Synth synth { R"(
            <region> key=60 sample=*sine oscillator_phase=0 group=1 off_by=2
            <region> key=61 sample=*silence group=2
        )" };
        synth.noteOn(0, 60, 100);
        synth.render();
        synth.noteOn(0, 61, 100);
        if (noteOff)
            synth.noteOff(900, 60);

        return synth.render(2);
    };
    const std::vector<float> output = play(false);
    REQUIRE( api::peak(output) > 0.01f );
    REQUIRE( api::same(output, play(true)) );
}
