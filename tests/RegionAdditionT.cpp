// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "TestHelpers.h"
#include "sfizz/Synth.h"
#include "sfizz/Layer.h"
#include "sfizz/Region.h"
#include "sfizz/Voice.h"
#include "sfizz/Resources.h"
#include "sfizz/Wavetables.h"
#include "sfizz/PolyphonyGroup.h"
#include "sfizz/modulations/ModMatrix.h"
#include "sfizz.h"
#include "Catch.h"
#include <absl/strings/str_cat.h>
#include <algorithm>
#include <atomic>
#include <thread>
using namespace sfz;

namespace {
struct AddedEvents {
    std::vector<std::pair<int, int>> ranges;
    Client client { this };

    AddedEvents()
    {
        client.setReceiveCallback([](void* data, int, const char* path, const char* sig, const sfizz_arg_t* args) {
            auto& self = *static_cast<AddedEvents*>(data);
            if (std::string(path) == SFIZZ_PATH_EVENT_REGIONS_ADDED && std::string(sig) == "ii")
                self.ranges.emplace_back(args[0].i, args[1].i);
        });
    }
};
} // namespace

TEST_CASE("[Region addition] Added regions play from the next block, after the others")
{
    Synth synth;
    AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    AddedEvents events;
    synth.subscribe(SFIZZ_PATH_EVENT_REGIONS_ADDED, events.client);
    synth.loadSfzString(testFile("addition.sfz"), R"(
        <region> key=60 sample=*sine
        <region> key=60 sample=*saw
    )");

    REQUIRE(synth.addSfzString(R"(
        <region> key=60 sample=*triangle
        <region> key=62 sample=*square
    )"));

    // Not applied before the audio thread runs
    REQUIRE(synth.getNumRegions() == 2);
    REQUIRE(events.ranges.empty());

    synth.renderBlock(buffer);
    REQUIRE(synth.getNumRegions() == 4);
    REQUIRE(events.ranges == std::vector<std::pair<int, int>> { { 2, 2 } });
    REQUIRE(synth.getLayerView(2)->getIndex() == 2);
    REQUIRE(synth.getLayerView(3)->getIndex() == 3);
    // Region ids are not reused
    REQUIRE(synth.getRegionView(2)->getId().number() == 2);
    REQUIRE(synth.getRegionView(3)->getId().number() == 3);

    synth.noteOn(0, 60, 100);
    synth.noteOn(0, 62, 100);
    synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "*sine", "*saw", "*triangle", "*square" });
}

TEST_CASE("[Region addition] Voices that play go on through an addition")
{
    Synth synth;
    AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("addition.sfz"), R"(
        <region> key=60 sample=*sine
    )");
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);

    REQUIRE(synth.addSfzString("<region> key=62 sample=*saw"));
    synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "*sine" });

    synth.noteOn(0, 62, 100);
    synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "*sine", "*saw" });
}

TEST_CASE("[Region addition] Added regions can use new and existing sample files")
{
    Synth synth;
    AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzFile(testFile("addition.sfz"));
    synth.loadSfzString(testFile("addition.sfz"), R"(
        <region> key=60 sample=kick.wav
    )");
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);

    REQUIRE(synth.addSfzString(R"(
        <region> key=61 sample=kick.wav offset=1000
        <region> key=62 sample=snare.wav
        <region> key=63 sample=does_not_exist.wav
    )"));
    synth.renderBlock(buffer);
    // The region without a sample is dropped
    REQUIRE(synth.getNumRegions() == 3);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "kick.wav" });

    synth.noteOn(0, 61, 100);
    synth.noteOn(0, 62, 100);
    synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "kick.wav", "kick.wav", "snare.wav" });
    synth.allSoundOff();
}

TEST_CASE("[Region addition] Added oscillator regions can use new wavetables")
{
    Synth synth;
    AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("addition.sfz"), R"(
        <region> key=60 sample=*sine
    )");
    REQUIRE(synth.addSfzString(R"(
        <region> key=61 sample=kick.wav oscillator=on
    )"));
    REQUIRE(synth.addSfzString(R"(
        <region> key=62 sample=kick.wav oscillator=on
        <region> key=63 sample=snare.wav oscillator=on
    )"));
    WavetablePool& wavePool = synth.getResources().getWavePool();
    REQUIRE(wavePool.getFileWave("kick.wav") == nullptr);

    synth.renderBlock(buffer);
    REQUIRE(synth.getNumRegions() == 4);
    REQUIRE(wavePool.getFileWave("kick.wav") != nullptr);
    REQUIRE(wavePool.getFileWave("snare.wav") != nullptr);

    synth.noteOn(0, 61, 100);
    synth.noteOn(0, 63, 100);
    synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "kick.wav", "snare.wav" });
}

TEST_CASE("[Region addition] Added regions get their modulations")
{
    Synth synth;
    AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("addition.sfz"), R"(
        <region> key=60 sample=*sine amplitude_oncc20=100
    )");
    const std::string before = synth.getResources().getModMatrix().toDotGraph();

    REQUIRE(synth.addSfzString(R"(
        <region> key=62 sample=*sine pan_oncc21=100 pan_smoothcc21=10
    )"));
    // Not visible before the audio thread runs
    REQUIRE(synth.getResources().getModMatrix().toDotGraph() == before);
    synth.renderBlock(buffer);

    const std::string after = synth.getResources().getModMatrix().toDotGraph();
    REQUIRE(after.find("\"Controller 20 {curve=0, smooth=0, step=0}\" -> \"Amplitude {0}\"") != std::string::npos);
    REQUIRE(after.find("\"Controller 21 {curve=0, smooth=10, step=0}\" -> \"Pan {1}\"") != std::string::npos);

    synth.cc(0, 21, 127);
    synth.noteOn(0, 62, 100);
    for (int i = 0; i < 10; ++i)
        synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "*sine" });
}

TEST_CASE("[Region addition] Added regions follow the default CC connections of the load")
{
    Synth synth;
    AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    // CC7 is used for something else: no default volume on CC7
    synth.loadSfzString(testFile("addition.sfz"), R"(
        <region> key=60 sample=*sine cutoff=100 fil_type=lpf_2p cutoff_oncc7=1200
    )");
    REQUIRE(synth.addSfzString(R"(
        <region> key=62 sample=*sine
    )"));
    synth.renderBlock(buffer);

    const std::string graph = synth.getResources().getModMatrix().toDotGraph();
    REQUIRE(graph.find("-> \"Amplitude {0}\"") == std::string::npos);
    REQUIRE(graph.find("-> \"Amplitude {1}\"") == std::string::npos);
    // CC10 is free: the default pan goes to both regions
    REQUIRE(graph.find("\"Controller 10 {curve=1, smooth=10, step=0}\" -> \"Pan {0}\"") != std::string::npos);
    REQUIRE(graph.find("\"Controller 10 {curve=1, smooth=10, step=0}\" -> \"Pan {1}\"") != std::string::npos);
}

TEST_CASE("[Region addition] Added regions can use new polyphony groups")
{
    Synth synth;
    AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("addition.sfz"), R"(
        <region> key=60 sample=*sine
    )");
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);

    REQUIRE(synth.addSfzString(R"(
        <group> group=5 polyphony=1
        <region> key=62 sample=*saw
    )"));
    synth.renderBlock(buffer);
    REQUIRE(synth.getNumPolyphonyGroups() == 2);
    REQUIRE(synth.getPolyphonyGroupView(5)->getPolyphonyLimit() == 1);

    synth.noteOn(0, 62, 100);
    synth.renderBlock(buffer);
    synth.noteOn(0, 62, 100);
    synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "*sine", "*saw" });
}

TEST_CASE("[Region addition] Added keyswitched regions follow the current keyswitch")
{
    Synth synth;
    AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("addition.sfz"), R"(
        <global> sw_lokey=36 sw_hikey=38 sw_default=36
        <region> sw_last=36 key=60 sample=*sine
        <region> sw_last=37 key=60 sample=*saw
    )");
    synth.noteOn(0, 37, 100);
    synth.renderBlock(buffer);

    REQUIRE(synth.addSfzString(R"(
        <region> sw_last=37 key=61 sample=*triangle
        <region> sw_last=38 key=61 sample=*square
    )"));
    synth.renderBlock(buffer);

    synth.noteOn(0, 61, 100);
    synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "*triangle" });

    synth.noteOn(0, 38, 100);
    synth.noteOn(0, 61, 100);
    synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "*triangle", "*square" });
}

TEST_CASE("[Region addition] Added regions bring their keyswitch labels and sw_default")
{
    Synth synth;
    AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    std::vector<std::string> messageList;
    Client client(&messageList);
    client.setReceiveCallback(&simpleMessageReceiver);

    synth.loadSfzString(testFile("addition.sfz"), R"(
        <global> sw_lokey=36 sw_hikey=38
        <region> sw_last=36 sw_label=First key=60 sample=*sine
    )");

    SECTION("Without a current keyswitch")
    {
        REQUIRE(synth.addSfzString(R"(
            <group> sw_default=37
            <region> sw_last=37 sw_label=Second key=60 sample=*saw
        )"));
        REQUIRE(synth.addSfzString(R"(
            <region> sw_last=38 sw_label=Third key=60 sample=*triangle
        )"));
        // Nothing changes before the audio thread runs
        synth.dispatchMessage(client, 0, "/sw/last/37/label", "", nullptr);
        synth.dispatchMessage(client, 0, "/sw/last/current", "", nullptr);
        synth.renderBlock(buffer);
        synth.dispatchMessage(client, 0, "/sw/last/36/label", "", nullptr);
        synth.dispatchMessage(client, 0, "/sw/last/37/label", "", nullptr);
        synth.dispatchMessage(client, 0, "/sw/last/38/label", "", nullptr);
        synth.dispatchMessage(client, 0, "/sw/last/current", "", nullptr);
        REQUIRE(messageList == std::vector<std::string> {
            "/sw/last/37/label,N : {  }",
            "/sw/last/current,N : {  }",
            "/sw/last/36/label,s : { First }",
            "/sw/last/37/label,s : { Second }",
            "/sw/last/38/label,s : { Third }",
            "/sw/last/current,i : { 37 }",
        });

        synth.noteOn(0, 60, 100);
        synth.renderBlock(buffer);
        REQUIRE(playingSamples(synth) == std::vector<std::string> { "*saw" });
    }

    SECTION("With a current keyswitch")
    {
        synth.noteOn(0, 36, 100);
        synth.renderBlock(buffer);
        REQUIRE(synth.addSfzString(R"(
            <group> sw_default=37
            <region> sw_last=37 sw_label=Second key=60 sample=*saw
        )"));
        synth.renderBlock(buffer);
        synth.dispatchMessage(client, 0, "/sw/last/current", "", nullptr);
        REQUIRE(messageList == std::vector<std::string> { "/sw/last/current,i : { 36 }" });

        synth.noteOn(0, 60, 100);
        synth.renderBlock(buffer);
        REQUIRE(playingSamples(synth) == std::vector<std::string> { "*sine" });
    }
}

TEST_CASE("[Region addition] Added regions can be removed")
{
    Synth synth;
    AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("addition.sfz"), R"(
        <region> key=60 sample=*sine
    )");
    REQUIRE(synth.addSfzString("<region> key=60 sample=*saw"));
    synth.renderBlock(buffer);
    REQUIRE(synth.removeRegion(1));
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "*sine" });
}

TEST_CASE("[Region addition] What an addition can't do")
{
    Synth synth;
    AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    SECTION("Nothing loaded")
    {
        REQUIRE(!synth.addSfzString("<region> sample=*sine"));
    }

    synth.loadSfzString(testFile("addition.sfz"), R"(
        <region> key=60 sample=*sine fil_type=lpf_2p cutoff=1000
    )");

    SECTION("Headers other than global, master, group and region")
    {
        REQUIRE(!synth.addSfzString("<control> default_path=Foo/ <region> sample=*saw"));
        REQUIRE(!synth.addSfzString("<curve> curve_index=7 v000=0 v127=1 <region> sample=*saw"));
        REQUIRE(!synth.addSfzString("<effect> type=lofi <region> sample=*saw"));
    }

    SECTION("More per-voice processing than the instrument")
    {
        REQUIRE(!synth.addSfzString("<region> sample=*saw fil_type=lpf_2p cutoff=1000 fil2_type=hpf_2p cutoff2=100"));
        REQUIRE(!synth.addSfzString("<region> sample=*saw lfo1_freq=1 lfo1_pitch=100"));
        REQUIRE(!synth.addSfzString("<region> sample=*saw pitcheg_attack=1 pitcheg_depth=100"));
    }

    SECTION("New outputs")
    {
        REQUIRE(!synth.addSfzString("<region> sample=*saw output=1"));
    }

    SECTION("No region")
    {
        REQUIRE(!synth.addSfzString("<group> volume=-6"));
    }

    SECTION("Too many additions waiting for the audio thread")
    {
        int numAdded = 0;
        while (synth.addSfzString("<region> key=61 sample=*saw"))
            ++numAdded;
        REQUIRE(numAdded > 1);
        synth.renderBlock(buffer);
        REQUIRE(synth.getNumRegions() == 1 + numAdded);
    }

    // What fits still goes in
    REQUIRE(synth.addSfzString("<region> key=63 sample=*saw fil_type=hpf_2p cutoff=100"));
    synth.renderBlock(buffer);
    synth.noteOn(0, 63, 100);
    synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "*saw" });
}

TEST_CASE("[Region addition] Additions stack up and apply in order")
{
    Synth synth;
    AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    AddedEvents events;
    synth.subscribe(SFIZZ_PATH_EVENT_REGIONS_ADDED, events.client);
    synth.loadSfzString(testFile("addition.sfz"), R"(
        <region> key=60 sample=kick.wav
    )");

    // Each addition builds on the ones before it, which are not applied yet
    REQUIRE(synth.addSfzString(R"(
        <group> group=5 polyphony=1
        <region> key=61 sample=snare.wav amplitude_oncc20=100
    )"));
    REQUIRE(synth.addSfzString(R"(
        <group> group=5 polyphony=3
        <region> key=62 sample=snare.wav offset=100 amplitude_oncc20=100
        <region> key=63 sample=*saw pan_oncc21=100
    )"));
    REQUIRE(synth.addSfzString(R"(
        <region> key=64 sample=*sine pan_oncc21=100
    )"));
    REQUIRE(synth.getNumRegions() == 1);

    synth.renderBlock(buffer);
    REQUIRE(synth.getNumRegions() == 5);
    REQUIRE(events.ranges == std::vector<std::pair<int, int>> { { 1, 1 }, { 2, 2 }, { 4, 1 } });
    for (int i = 0; i < 5; ++i) {
        REQUIRE(synth.getLayerView(i)->getIndex() == i);
        REQUIRE(synth.getRegionView(i)->getId().number() == i);
    }
    REQUIRE(synth.getNumPolyphonyGroups() == 2);
    REQUIRE(synth.getPolyphonyGroupView(5)->getPolyphonyLimit() == 3);

    const std::string graph = synth.getResources().getModMatrix().toDotGraph();
    REQUIRE(graph.find("\"Controller 20 {curve=0, smooth=0, step=0}\" -> \"Amplitude {1}\"") != std::string::npos);
    REQUIRE(graph.find("\"Controller 20 {curve=0, smooth=0, step=0}\" -> \"Amplitude {2}\"") != std::string::npos);
    REQUIRE(graph.find("\"Controller 21 {curve=0, smooth=0, step=0}\" -> \"Pan {3}\"") != std::string::npos);
    REQUIRE(graph.find("\"Controller 21 {curve=0, smooth=0, step=0}\" -> \"Pan {4}\"") != std::string::npos);

    for (int key = 60; key <= 64; ++key)
        synth.noteOn(0, key, 100);
    synth.renderBlock(buffer);
    std::vector<std::string> playing = playingSamples(synth);
    std::sort(playing.begin(), playing.end());
    REQUIRE(playing == std::vector<std::string> { "*saw", "*sine", "kick.wav", "snare.wav", "snare.wav" });
    synth.allSoundOff();
}

TEST_CASE("[Region addition] A load drops an addition that was not applied")
{
    Synth synth;
    AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("addition.sfz"), R"(
        <region> key=60 sample=*sine
    )");
    REQUIRE(synth.addSfzString("<region> key=61 sample=*saw"));
    REQUIRE(synth.addSfzString("<region> key=62 sample=*saw"));
    synth.loadSfzString(testFile("addition.sfz"), R"(
        <region> key=60 sample=*triangle
    )");
    synth.renderBlock(buffer);
    REQUIRE(synth.getNumRegions() == 1);
    REQUIRE(synth.addSfzString("<region> key=61 sample=*saw"));
    synth.renderBlock(buffer);
    REQUIRE(synth.getNumRegions() == 2);
    REQUIRE(synth.getRegionView(1)->getId().number() == 1);
}

TEST_CASE("[Region addition] Adding while the audio thread renders")
{
    Synth synth;
    synth.setSamplesPerBlock(64);
    AudioBuffer<float> buffer { 2, 64 };
    synth.loadSfzString(testFile("addition.sfz"), R"(
        <region> key=60 sample=kick.wav amplitude_oncc20=100
    )");

    // Counted on the audio thread
    struct Counter {
        std::atomic<int> added { 0 };
        Client client { this };
    } counter;
    counter.client.setReceiveCallback([](void* data, int, const char*, const char*, const sfizz_arg_t* args) {
        static_cast<Counter*>(data)->added += args[1].i;
    });
    synth.subscribe(SFIZZ_PATH_EVENT_REGIONS_ADDED, counter.client);

    std::atomic<bool> done { false };
    std::thread audio([&]() {
        int note = 0;
        while (!done) {
            synth.noteOn(0, 60 + (note % 8), 100);
            synth.cc(1, 20, note % 128);
            synth.noteOff(32, 60 + (note % 8), 0);
            synth.renderBlock(buffer);
            ++note;
        }
    });

    // Removal can be called from any thread while the regions are added
    std::atomic<int> removed { 0 };
    std::thread remover([&]() {
        while (!done) {
            const int numRegions = synth.getNumRegions();
            if (numRegions > 1 && synth.removeRegion(numRegions - 1))
                ++removed;
            std::this_thread::yield();
        }
    });

    constexpr int numAdditions = 50;
    int added = 0;
    for (int i = 0; i < numAdditions; ++i) {
        const int key = 61 + (i % 7);
        const std::string text = absl::StrCat(
            "<group> group=", 1 + i % 3, " polyphony=4",
            "<region> key=", key, " sample=", (i % 2) ? "snare.wav" : "kick.wav",
            " offset=", 10 * i, " pan_oncc", 21 + i % 5, "=50");
        while (!synth.addSfzString(text))
            std::this_thread::yield();
        ++added;
    }

    // Wait for the last one to be applied
    while (counter.added < added)
        std::this_thread::yield();

    done = true;
    audio.join();
    remover.join();
    REQUIRE(synth.getNumRegions() == 1 + numAdditions);
    int numRemoved = 0;
    for (int i = 0; i < synth.getNumRegions(); ++i)
        numRemoved += synth.isRegionRemoved(i) ? 1 : 0;
    REQUIRE(numRemoved == removed);
    REQUIRE_FALSE(synth.isRegionRemoved(0));
    synth.allSoundOff();
}
