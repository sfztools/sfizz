// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/Synth.h"
#include "sfizz/AudioBuffer.h"
#include "sfizz/FilePool.h"
#include "sfizz/Resources.h"
#include "sfizz/Messaging.h"
#include "sfizz/Region.h"
#include "sfizz/Voice.h"
#include "TestHelpers.h"
#include "Catch.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <initializer_list>
#include <string>
#include <thread>
#include <vector>

namespace {

void send(sfz::Synth& synth, const char* path, const char* sig, std::initializer_list<sfizz_arg_t> args)
{
    sfz::Client client(nullptr);
    synth.dispatchMessage(client, 0, path, sig, args.begin());
}

sfizz_arg_t intArg(int value)
{
    sfizz_arg_t arg;
    arg.i = value;
    return arg;
}

sfizz_arg_t floatArg(float value)
{
    sfizz_arg_t arg;
    arg.f = value;
    return arg;
}

sfizz_arg_t stringArg(const char* value)
{
    sfizz_arg_t arg;
    arg.s = value;
    return arg;
}

// Render a block, which also applies the pending changes
void render(sfz::Synth& synth)
{
    sfz::AudioBuffer<float> buffer { 2, 256 };
    synth.renderBlock(buffer);
}

// The number of voices that a note starts; ends all the voices after
int voicesOn(sfz::Synth& synth, int key, int velocity = 100)
{
    synth.allSoundOff();
    synth.noteOn(0, key, velocity);
    const int voices = synth.getNumActiveVoices();
    synth.noteOff(0, key, 0);
    synth.allSoundOff();
    return voices;
}

} // namespace

TEST_CASE("[Region update] A key range changed by a message plays the new keys")
{
    sfz::Synth synth;
    synth.loadSfzString("/region_update.sfz", "<region> sample=*sine key=60");
    render(synth);
    CHECK(voicesOn(synth, 60) == 1);
    CHECK(voicesOn(synth, 64) == 0);

    send(synth, "/region0/key_range", "ii", { intArg(62), intArg(66) });
    CHECK(voicesOn(synth, 60) == 0);
    CHECK(voicesOn(synth, 64) == 1);
}

TEST_CASE("[Region update] CC triggers and conditions changed by a message apply")
{
    sfz::Synth synth;
    synth.loadSfzString("/region_update.sfz", R"(
        <region> sample=*sine key=60
        <region> sample=*saw key=-1 on_locc20=64 on_hicc20=127
    )");
    render(synth);

    SECTION("Condition")
    {
        send(synth, "/region0/cc_range30", "ff", { floatArg(0.5f), floatArg(1.0f) });
        CHECK(voicesOn(synth, 60) == 0);
        synth.hdcc(0, 30, 0.8f);
        CHECK(voicesOn(synth, 60) == 1);
        synth.hdcc(0, 30, 0.2f);
        CHECK(voicesOn(synth, 60) == 0);
    }

    SECTION("Trigger")
    {
        send(synth, "/region1/start_cc_range21", "ff", { floatArg(0.5f), floatArg(1.0f) });
        synth.hdcc(0, 21, 0.8f);
        CHECK(synth.getNumActiveVoices() == 1);
    }
}

TEST_CASE("[Region update] Keyswitches changed by a message apply")
{
    sfz::Synth synth;
    synth.loadSfzString("/region_update.sfz", R"(
        <region> sample=*sine key=60 sw_last=24 sw_default=24
        <region> sample=*saw key=62
    )");
    render(synth);
    CHECK(voicesOn(synth, 60) == 1);

    // The current keyswitch is still 24
    send(synth, "/region0/sw_last", "i", { intArg(26) });
    CHECK(voicesOn(synth, 60) == 0);
    synth.noteOn(0, 26, 100);
    synth.noteOff(0, 26, 0);
    CHECK(voicesOn(synth, 60) == 1);

    // A region without a keyswitch gets one
    send(synth, "/region1/sw_last", "ii", { intArg(28), intArg(30) });
    CHECK(voicesOn(synth, 62) == 0);
    synth.noteOn(0, 29, 100);
    synth.noteOff(0, 29, 0);
    CHECK(voicesOn(synth, 62) == 1);
    CHECK(voicesOn(synth, 60) == 0);
}

TEST_CASE("[Region update] A trigger changed by a message to a release listens to the pedal")
{
    sfz::Synth synth;
    synth.loadSfzString("/region_update.sfz", "<region> sample=*sine key=60 rt_dead=on");
    render(synth);
    send(synth, "/region0/trigger", "s", { stringArg("release") });
    synth.cc(0, 64, 127);
    synth.noteOn(0, 60, 100);
    synth.noteOff(0, 60, 0);
    CHECK(synth.getNumActiveVoices() == 0);
    synth.cc(0, 64, 0);
    CHECK(synth.getNumActiveVoices() == 1);
}

TEST_CASE("[Region update] Changing the group of a region while it plays")
{
    sfz::Synth synth;
    synth.loadSfzString("/region_update.sfz", R"(
        <region> sample=*sine key=60 off_by=5
        <region> sample=*saw key=62 group=7
    )");
    render(synth);
    synth.noteOn(0, 60, 100);
    render(synth);
    sfizz_arg_t group;
    group.h = 9;
    send(synth, "/region0/group", "h", { group });
    render(synth);
    synth.allSoundOff();
    CHECK(synth.getNumActiveVoices() == 0);
    // The groups hold no voice that ended
    synth.noteOn(0, 60, 100);
    CHECK(synth.getNumActiveVoices() == 1);
    group.h = 5;
    send(synth, "/region1/group", "h", { group });
    synth.noteOn(0, 62, 100);
    CHECK(numPlayingVoices(synth) == 1);
}

TEST_CASE("[Region update] The other regions keep their order and their keys")
{
    sfz::Synth synth;
    synth.loadSfzString("/region_update.sfz", R"(
        <region> sample=*sine key=60
        <region> sample=*saw key=60
        <region> sample=*triangle lokey=60 hikey=62
    )");
    render(synth);
    send(synth, "/region1/key_range", "ii", { intArg(62), intArg(70) });
    send(synth, "/region1/key_range", "ii", { intArg(60), intArg(60) });
    synth.noteOn(0, 60, 100);
    CHECK(playingSamples(synth) == std::vector<std::string> { "*sine", "*saw", "*triangle" });
    CHECK(voicesOn(synth, 62) == 1);
    CHECK(voicesOn(synth, 70) == 0);
}

namespace {

constexpr int blockSize = 256;

// Render some blocks, and return the left channel
std::vector<float> renderBlocks(sfz::Synth& synth, int numBlocks)
{
    std::vector<float> output;
    sfz::AudioBuffer<float> buffer { 2, blockSize };
    for (int block = 0; block < numBlocks; ++block) {
        synth.renderBlock(buffer);
        const auto left = buffer.getConstSpan(0);
        output.insert(output.end(), left.begin(), left.end());
    }

    return output;
}

} // namespace

TEST_CASE("[Region update] Adding, replacing and removing regions leaves the other notes as they are")
{
    const char* text = R"(
        <region> key=60 sample=*saw cutoff=800 fileg_depth=1200 fileg_attack=0.1 cutoff_oncc20=1200
            cutoff_smoothcc20=100 lfo01_freq=5 lfo01_pitch=30 amplitude_oncc21=50
        <region> key=62 sample=*sine
    )";
    const auto play = [text](bool edit) {
        sfz::Synth synth;
        synth.setSamplesPerBlock(blockSize);
        synth.loadSfzString("/region_update.sfz", text);
        synth.noteOn(0, 60, 100);
        std::vector<float> output = renderBlocks(synth, 10);
        synth.hdcc(10, 20, 0.7f);
        const auto next = [&](int numBlocks) {
            const std::vector<float> blocks = renderBlocks(synth, numBlocks);
            output.insert(output.end(), blocks.begin(), blocks.end());
        };

        // More of everything than the voices have
        if (edit) {
            REQUIRE(synth.addRegions(R"(
                <group> group=3 polyphony=2
                <region> key=64 sample=*sine cutoff=500 cutoff2=2000 eq1_gain=3 eq2_gain=4 eq3_gain=5 eq4_gain=3
                    amplfo_depth=3 amplfo_freq=3 pitchlfo_depth=20 pitchlfo_freq=2 fillfo_depth=100 fillfo_freq=2
                    lfo01_freq=1 lfo02_freq=2 lfo03_freq=3 lfo03_pitch=100 eg01_level1=1 eg01_time1=0.1 eg01_volume=3
                    pitcheg_depth=100 output=2
            )"));
        }

        next(3);
        if (edit)
            REQUIRE(synth.replaceRegion(1, "<region> key=62 sample=*triangle amplitude_oncc20=100"));

        next(3);
        if (edit)
            REQUIRE(synth.removeRegion(2));

        next(3);
        synth.hdcc(10, 21, 0.4f);
        synth.noteOff(20, 60, 0);
        next(10);
        return output;
    };

    CHECK(play(true) == play(false));
}

TEST_CASE("[Region update] Added regions play as if the file had them")
{
    const std::string file = R"(
        <control> note_offset=1
        <global> ampeg_release=0.2
        <region> key=60 sample=*sine
    )";
    // All that regions can use, after a header of their own
    const std::string added = R"(
        <global>
        <region> key=60 sample=*saw pitcheg_depth=100 pitcheg_decay=0.2 fileg_depth=300 fileg_attack=0.1
            amplfo_depth=3 amplfo_freq=3 pitchlfo_depth=20 pitchlfo_freq=2 fillfo_depth=100 fillfo_freq=2
            cutoff=500 cutoff2=2000 cutoff_oncc20=1200 cutoff_smoothcc20=50 fil2_type=hpf_2p
            eq1_gain=3 eq2_gain=4 eq3_gain=5 eq4_gain=3 eq4_freq=300 eq4_bw=1 eq4_gain_oncc20=3
            lfo01_freq=1 lfo02_freq=2 lfo03_freq=3 lfo03_pitch=100 eg01_level1=1 eg01_time1=0.1 eg01_volume=3 output=1
        <region> key=60 sample=*triangle pan_oncc22=100 pan_smoothcc22=30 bend_up=300
    )";

    const auto play = [&](bool edit) {
        sfz::Synth synth;
        synth.setSamplesPerBlock(blockSize);
        REQUIRE(synth.loadSfzString("/region_update.sfz", edit ? file : file + added));
        synth.hdcc(0, 20, 0.3f);
        synth.hdcc(0, 22, 0.9f);
        synth.hdPitchWheel(0, 0.5f);
        renderBlocks(synth, 20);
        if (edit)
            REQUIRE(synth.addRegions(added));

        CHECK(synth.getNumRegions() == 3);
        CHECK(synth.getNumMasters() == 0);
        renderBlocks(synth, 2);
        synth.noteOn(5, 61, 100);
        std::vector<float> output = renderBlocks(synth, 5);
        CHECK(synth.getNumActiveVoices() == 3);
        synth.hdcc(10, 20, 0.7f);
        synth.hdcc(10, 22, 0.1f);
        for (int note = 0; note < 3; ++note) {
            const std::vector<float> blocks = renderBlocks(synth, 5);
            output.insert(output.end(), blocks.begin(), blocks.end());
            synth.noteOff(20, 61, 0);
            synth.noteOn(30, 61, 80);
        }

        return output;
    };

    const std::vector<float> expected = play(false);
    const std::vector<float> output = play(true);
    REQUIRE(output.size() == expected.size());
    float difference = 0.0f;
    float level = 0.0f;
    for (size_t i = 0; i < output.size(); ++i) {
        difference = std::max(difference, std::abs(output[i] - expected[i]));
        level = std::max(level, std::abs(expected[i]));
    }

    CHECK(level > 0.1f);
    CHECK(difference < 1e-4f);
}

TEST_CASE("[Region update] Changes apply at the next call of the audio thread, together")
{
    sfz::Synth synth;
    synth.loadSfzString("/region_update.sfz", "<region> key=60 sample=*sine <region> key=62 sample=*sine");

    SECTION("Before the file plays") { }
    SECTION("While it plays") { render(synth); }

    REQUIRE(synth.addRegions("<region> key=64 sample=*sine"));
    REQUIRE(synth.replaceRegion(2, "<region> key=65 sample=*sine"));
    REQUIRE(synth.removeRegion(0));
    REQUIRE(synth.replaceRegion(1, "<region> key=63 sample=*sine"));
    REQUIRE(synth.replaceRegion(1, "<region> key=66 sample=*sine"));
    REQUIRE(synth.addRegions("<region> key=67 sample=*sine"));
    REQUIRE(synth.removeRegion(3));
    synth.setNumVoices(100);

    REQUIRE(synth.getNumRegions() == 4);
    CHECK(synth.getRegionView(0) == nullptr);
    CHECK(synth.getRegionView(1)->keyRange.getStart() == 66);
    CHECK(synth.getRegionView(2)->keyRange.getStart() == 65);
    CHECK(synth.getRegionView(3) == nullptr);

    for (int key = 60; key < 68; ++key)
        CHECK(voicesOn(synth, key) == (key == 65 || key == 66 ? 1 : 0));
}

TEST_CASE("[Region update] The indices of the removed regions stay empty")
{
    sfz::Synth synth;
    synth.loadSfzString("/region_update.sfz", R"(
        <region> key=60 sample=*sine <region> key=62 sample=*sine <region> key=64 sample=*sine)");
    render(synth);
    REQUIRE(synth.removeRegion(1));
    CHECK(synth.getNumRegions() == 3);
    CHECK_FALSE(synth.removeRegion(1));
    CHECK_FALSE(synth.removeRegion(3));
    CHECK_FALSE(synth.removeRegion(-1));
    CHECK_FALSE(synth.replaceRegion(3, "<region> sample=*sine"));

    render(synth);
    std::vector<std::string> messages;
    sfz::Client client(&messages);
    client.setReceiveCallback(&simpleMessageReceiver);
    synth.dispatchMessage(client, 0, "/region1/key_range", "", nullptr);
    synth.dispatchMessage(client, 0, "/region2/key_range", "", nullptr);
    CHECK(messages == std::vector<std::string> { "/region2/key_range,ii : { 64, 64 }" });

    // The events that go through all the regions
    synth.pitchWheel(0, 100);
    synth.channelAftertouch(0, 10);
    synth.programChange(0, 2);
    synth.cc(0, 121, 0);

    const std::string saved = synth.exportSfzString("/region_update.sfz");
    CHECK(saved.find("key=60") != std::string::npos);
    CHECK(saved.find("key=62") == std::string::npos);
    CHECK(saved.find("key=64") != std::string::npos);

    REQUIRE(synth.replaceRegion(1, "<region> key=65 sample=*sine"));
    CHECK(voicesOn(synth, 65) == 1);
    CHECK(voicesOn(synth, 62) == 0);
}

TEST_CASE("[Region update] A held note finishes with the region it started with")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    synth.loadSfzString("/region_update.sfz", R"(
        <region> key=60 sample=*sine ampeg_release=0.02
        <region> key=60 sample=*saw trigger=release loop_mode=one_shot ampeg_release=0.02)");
    synth.noteOn(0, 60, 100);
    render(synth);

    SECTION("Removed")
    {
        REQUIRE(synth.removeRegion(0));
        render(synth);
        CHECK(synth.getNumActiveVoices() == 1);
        // The release region still finds the note
        synth.noteOff(0, 60, 0);
        CHECK(synth.getNumActiveVoices() == 2);
    }

    SECTION("Replaced")
    {
        REQUIRE(synth.replaceRegion(0, "<region> key=60 sample=*triangle"));
        render(synth);
        CHECK(synth.getNumActiveVoices() == 1);
        synth.noteOff(0, 60, 0);
        CHECK(synth.getNumActiveVoices() == 2);
        synth.allSoundOff();
        synth.noteOn(0, 60, 100);
        CHECK(playingSamples(synth) == std::vector<std::string> { "*triangle" });
    }

    SECTION("With the release under a pedal")
    {
        synth.cc(0, 64, 127);
        synth.noteOff(0, 60, 0);
        CHECK(synth.getNumActiveVoices() == 1);
        REQUIRE(synth.replaceRegion(1, "<region> key=60 sample=*triangle trigger=release loop_mode=one_shot"));
        render(synth);
        synth.cc(0, 64, 0);
        CHECK(synth.getNumActiveVoices() == 2);
    }

    // The removed layers are freed when their voices end
    synth.allSoundOff();
    synth.setNumVoices(80);
    render(synth);
}

TEST_CASE("[Region update] Groups work across changes")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    synth.loadSfzString("/region_update.sfz", "<group> group=1 <region> key=60 sample=*sine");
    synth.noteOn(0, 60, 100);
    render(synth);

    SECTION("An added region chokes a note")
    {
        REQUIRE(synth.addRegions("<region> key=62 sample=*sine group=2 off_by=9 <region> key=64 sample=*sine group=9"));
        REQUIRE(synth.replaceRegion(0, "<region> key=60 sample=*sine group=1 off_by=2"));
        synth.noteOn(0, 60, 100);
        synth.noteOn(0, 62, 100);
        CHECK(numPlayingVoices(synth) == 2); // the first one has no off_by
        synth.noteOn(0, 64, 100);
        CHECK(numPlayingVoices(synth) == 2);
    }

    SECTION("An added header limits an existing group")
    {
        REQUIRE(synth.addRegions("<group> group=1 polyphony=1 <region> key=62 sample=*sine"));
        synth.noteOn(0, 62, 100);
        CHECK(numPlayingVoices(synth) == 1);
    }
}

TEST_CASE("[Region update] A replacement stays under the headers of the region, unless it has its own")
{
    sfz::Synth synth;
    synth.loadSfzString("/region_update.sfz", R"(
        <group> polyphony=1 <region> key=60 sample=*sine <region> key=62 sample=*sine)");
    render(synth);

    const auto playBoth = [&synth] {
        synth.allSoundOff();
        synth.noteOn(0, 60, 100);
        synth.noteOn(0, 62, 100);
        return numPlayingVoices(synth);
    };

    CHECK(playBoth() == 1);
    REQUIRE(synth.replaceRegion(0, "<region> key=60 sample=*saw"));
    CHECK(playBoth() == 1);
    REQUIRE(synth.replaceRegion(0, "<group> <region> key=60 sample=*saw"));
    CHECK(playBoth() == 2);
}

TEST_CASE("[Region update] A replacement keeps the state of the region")
{
    sfz::Synth synth;

    SECTION("Sequence")
    {
        synth.loadSfzString("/region_update.sfz", R"(
            <region> key=60 sample=*sine seq_length=2 seq_position=1
            <region> key=60 sample=*saw seq_length=2 seq_position=2)");
        CHECK(playingSamples(synth).empty());
        synth.noteOn(0, 60, 100);
        CHECK(playingSamples(synth) == std::vector<std::string> { "*sine" });
        synth.allSoundOff();
        REQUIRE(synth.replaceRegion(1, "<region> key=60 sample=*triangle seq_length=2 seq_position=2"));
        synth.noteOn(0, 60, 100);
        CHECK(playingSamples(synth) == std::vector<std::string> { "*triangle" });
    }

    SECTION("Keyswitches")
    {
        synth.loadSfzString("/region_update.sfz", R"(
            <global> sw_lokey=20 sw_hikey=30 sw_default=20
            <region> key=60 sample=*sine sw_last=20
            <region> key=60 sample=*saw sw_last=21)");
        synth.noteOn(0, 21, 100);
        synth.noteOff(0, 21, 0);
        REQUIRE(synth.addRegions("<region> key=60 sample=*noise sw_lokey=20 sw_hikey=30 sw_last=21 sw_default=20 sw_label=New"));
        REQUIRE(synth.replaceRegion(1, "<region> key=60 sample=*triangle sw_lokey=20 sw_hikey=30 sw_last=21"));
        synth.noteOn(0, 60, 100);
        CHECK(playingSamples(synth) == std::vector<std::string> { "*triangle", "*noise" });
        synth.allSoundOff();
        synth.noteOn(0, 20, 100);
        synth.noteOn(0, 60, 100);
        CHECK(playingSamples(synth) == std::vector<std::string> { "*sine" });
    }

    SECTION("sw_default of an addition, when there was none")
    {
        synth.loadSfzString("/region_update.sfz", "<region> key=60 sample=*sine sw_lokey=20 sw_hikey=30 sw_last=20");
        CHECK(voicesOn(synth, 60) == 0);
        REQUIRE(synth.addRegions("<region> key=60 sample=*saw sw_lokey=20 sw_hikey=30 sw_last=20 sw_default=20"));
        CHECK(voicesOn(synth, 60) == 2);
    }

    SECTION("CC conditions")
    {
        synth.loadSfzString("/region_update.sfz", "<region> key=60 sample=*sine");
        synth.cc(0, 30, 100);
        REQUIRE(synth.replaceRegion(0, "<region> key=60 sample=*sine locc30=64"));
        CHECK(voicesOn(synth, 60) == 1);
        synth.cc(0, 30, 10);
        CHECK(voicesOn(synth, 60) == 0);
    }
}

TEST_CASE("[Region update] Changes made by messages stay when other regions change")
{
    sfz::Synth synth;
    synth.loadSfzString("/region_update.sfz", "<region> key=60 sample=*sine <region> key=62 sample=*sine");
    send(synth, "/region0/key_range", "ii", { intArg(65), intArg(65) });
    REQUIRE(synth.addRegions("<region> key=64 sample=*sine"));
    REQUIRE(synth.removeRegion(1));
    CHECK(voicesOn(synth, 65) == 1);
    CHECK(voicesOn(synth, 60) == 0);

    // A region whose keys changed leaves its new lists too
    REQUIRE(synth.removeRegion(0));
    CHECK(voicesOn(synth, 65) == 0);
    send(synth, "/region2/key_range", "ii", { intArg(66), intArg(66) });
    CHECK(voicesOn(synth, 66) == 1);
}

TEST_CASE("[Region update] A text that can't be used changes nothing")
{
    sfz::Synth synth;
    REQUIRE(synth.loadSfzString(testFile("region_update.sfz"), "<region> key=60 sample=*sine"));
    render(synth);
    const sfz::Region* region = synth.getRegionView(0);

    CHECK_FALSE(synth.addRegions(""));
    CHECK_FALSE(synth.addRegions("<group> key=60"));
    CHECK_FALSE(synth.addRegions("<control> note_offset=1 <region> key=62 sample=*sine"));
    CHECK_FALSE(synth.addRegions("<region> key=62 sample=*sine <effect> type=reverb"));
    CHECK_FALSE(synth.addRegions("<region> key=62 sample=*sine <region> key=62 sample=missing.wav"));
    CHECK_FALSE(synth.replaceRegion(0, "<region> sample=*sine <region> sample=*sine"));
    CHECK_FALSE(synth.replaceRegion(0, "<region> sample=missing.wav"));
    CHECK(synth.getNumRegions() == 1);
    CHECK(synth.getRegionView(0) == region);
    CHECK(voicesOn(synth, 60) == 1);
    CHECK(voicesOn(synth, 62) == 0);
}

TEST_CASE("[Region update] Regions can start an empty instrument")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);

    SECTION("Without a file")
    {
        REQUIRE(synth.addRegions("<region> key=60 sample=*sine cutoff=500"));
        CHECK(voicesOn(synth, 60) == 1);
    }

    SECTION("In the directory of an empty file")
    {
        synth.loadSfzString(testFile("region_update.sfz"), "");
        REQUIRE(synth.addRegions("<region> key=60 sample=kick.wav"));
        CHECK(voicesOn(synth, 60) == 1);
        CHECK(synth.getNumPreloadedSamples() == 1);
    }
}

TEST_CASE("[Region update] Samples of added and replaced regions")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    synth.setPreloadSize(512);
    REQUIRE(synth.loadSfzString(testFile("region_update.sfz"), R"(
        <control> default_path=./
        <region> key=60 sample=looped_flute.wav
        <region> key=61 sample=kick.wav)"));
    render(synth);
    CHECK(synth.getNumPreloadedSamples() == 2);

    REQUIRE(synth.addRegions("<region> key=62 sample=looped_flute.wav offset=300"));
    CHECK(synth.getNumPreloadedSamples() == 2);
    CHECK(synth.getRegionView(2)->sampleData->preloadedData.getNumFrames() >= 812);
    REQUIRE(synth.removeRegion(1));
    CHECK(synth.getNumPreloadedSamples() == 1);

    // The preload size reaches the regions there are now
    synth.noteOn(0, 60, 100);
    synth.setPreloadSize(1024);
    render(synth);
    CHECK(synth.getRegionView(0)->sampleData->preloadedData.getNumFrames() == 1324);
    CHECK(synth.getRegionView(0)->sampleData == synth.getRegionView(2)->sampleData);
    REQUIRE(synth.replaceRegion(0, "<region> key=60 sample=kick.wav"));
    synth.setPreloadSize(256);
    render(synth);
    CHECK(synth.getRegionView(2)->sampleData->preloadedData.getNumFrames() == 556);
    synth.getResources().getFilePool().waitForBackgroundLoading();
}

TEST_CASE("[Region update] Regions change while another thread renders")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    const std::string file = R"(
        <global> volume=-20
        <region> sample=looped_flute.wav ampeg_release=0.05 cutoff=500
        <region> sample=kick.wav trigger=release)";
    REQUIRE(synth.loadSfzString(testFile("region_threaded_0.sfz"), file));

    std::atomic<bool> running { true };
    std::atomic<int> numBlocks { 0 };
    std::thread audio([&]() {
        sfz::AudioBuffer<float> buffer { 2, blockSize };
        for (int block = 0; running.load(); ++block) {
            synth.noteOn(10, 40 + block % 40, 100);
            synth.hdcc(20, 20 + block % 3, 0.01f * static_cast<float>(block % 100));
            synth.noteOff(blockSize / 2, 40 + (block + 20) % 40, 0);
            synth.renderBlock(buffer);
            numBlocks.store(block + 1);
        }

        synth.allSoundOff();
        synth.renderBlock(buffer);
    });

    const std::string texts[] = {
        "<global> volume=-20 <region> sample=*saw cutoff_cc20=1200 cutoff=300 cutoff2=600 ampeg_release=0.05",
        "<global> volume=-20 <group> group=1 polyphony=3 <region> lokey=50 sample=looped_flute.wav offset=100 off_by=2 lfo01_freq=3 lfo01_pitch=20",
        "<global> volume=-20 <region> sample=kick.wav group=2 amplitude_oncc21=100 amplitude_smoothcc21=20 output=1",
        "<global> volume=-20 <region> sample=*sine trigger=release ampeg_release=0.1 eq1_gain_oncc22=5 eg01_level1=1 eg01_time1=0.01 eg01_pan=20",
    };
    sfz::FilePool& filePool = synth.getResources().getFilePool();
    for (int i = 0; i < 300; ++i) {
        const std::string& text = texts[i % 4];
        const int numRegions = synth.getNumRegions();
        if (i % 7 < 3)
            CHECK(synth.addRegions(text));
        else if (i % 7 < 6)
            CHECK(synth.replaceRegion((i * 13) % numRegions, text));
        else
            synth.removeRegion((i * 17) % numRegions);

        if (i % 11 == 0)
            synth.setNumVoices(1 + (i * 37) % 200);

        if (i % 13 == 0)
            synth.setPreloadSize(static_cast<uint32_t>(128 << (i % 5)));

        if (i % 60 == 59)
            synth.loadSfzString(testFile(i % 120 == 59 ? "region_threaded_1.sfz" : "region_threaded_0.sfz"), file);

        filePool.collectGarbage();

        const int target = numBlocks.load() + (i % 3);
        while (numBlocks.load() < target)
            std::this_thread::yield();
    }

    running.store(false);
    audio.join();
    CHECK(synth.getNumActiveVoices() == 0);
}

TEST_CASE("[Region update] The sample rate and the block size change while another thread changes the regions")
{
    constexpr float sampleRate = 44100.0f;
    const std::string text = "<region> sample=*sine key=62 <region> sample=*saw key=64 cutoff=500";
    const auto edit = [](sfz::Synth& synth) {
        bool ok = true;
        for (int i = 0; i < 20; ++i) {
            ok = synth.addRegions("<region> sample=*sine key=61 lfo01_freq=3 lfo01_pitch=20") && ok;
            ok = synth.removeRegion(2 + i) && ok;
        }

        ok = synth.replaceRegion(0, "<region> sample=*saw key=60 cutoff=800 eq1_freq=500 eq1_gain=6 output=1") && ok;
        ok = synth.addRegions("<region> sample=*saw key=60 cutoff_oncc20=1200 cutoff=300 cutoff2=900 lfo01_freq=5 lfo01_pitch=30 pitcheg_depth=100 pitcheg_attack=0.1") && ok;
        return ok;
    };
    const auto play = [](sfz::Synth& synth) {
        synth.noteOn(0, 60, 100);
        return renderBlocks(synth, 20);
    };

    sfz::Synth reference;
    reference.setSampleRate(sampleRate);
    reference.setSamplesPerBlock(blockSize);
    REQUIRE(reference.loadSfzString("/region_update.sfz", text));
    REQUIRE(edit(reference));
    const std::vector<float> expected = play(reference);

    for (int i = 0; i < 30; ++i) {
        sfz::Synth synth;
        REQUIRE(synth.loadSfzString("/region_update.sfz", text));
        std::atomic<bool> edited { false };
        bool ok = false;
        std::thread editor([&]() {
            ok = edit(synth);
            edited.store(true);
        });

        for (int change = 0; change < i && !edited.load(); ++change) {
            synth.setSampleRate(change % 2 ? 22050.0f : 96000.0f);
            synth.setSamplesPerBlock(change % 2 ? 64 : 1024);
            sfz::AudioBuffer<float> buffer { 2, 64 };
            synth.renderBlock(buffer);
        }

        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);
        editor.join();
        REQUIRE(ok);
        // Not in the macro, which would print all of it
        const bool same = play(synth) == expected;
        REQUIRE(same);
    }
}

TEST_CASE("[Region update] A keyswitch range set by a message stays within the keys")
{
    sfz::Synth synth;
    synth.loadSfzString("/region_update.sfz", "<region> sample=*sine key=60");
    render(synth);

    // As for the other keys, a value which is not a key gives the default
    send(synth, "/region0/sw_last", "ii", { intArg(20), intArg(200) });
    std::vector<std::string> messages;
    sfz::Client client(&messages);
    client.setReceiveCallback(&simpleMessageReceiver);
    synth.dispatchMessage(client, 0, "/region0/sw_last", "", nullptr);
    CHECK(messages == std::vector<std::string> { "/region0/sw_last,ii : { 20, 60 }" });

    synth.dispatchMessage(client, 0, "/sw/last/slots", "", nullptr);
    synth.noteOn(0, 20, 100);
    CHECK(voicesOn(synth, 60) == 1);
}
