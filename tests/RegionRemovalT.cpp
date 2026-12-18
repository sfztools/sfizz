// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "TestHelpers.h"
#include "sfizz/Synth.h"
#include "sfizz/Layer.h"
#include "sfizz/Voice.h"
#include "sfizz.h"
#include "Catch.h"
using namespace sfz;

TEST_CASE("[Region removal] A removed region does not trigger, the others keep their index")
{
    Synth synth;
    AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("removal.sfz"), R"(
        <region> key=60 sample=*sine
        <region> key=60 sample=*saw
        <region> key=60 sample=*triangle
    )");
    REQUIRE(synth.getNumRegions() == 3);

    REQUIRE(synth.removeRegion(1));
    REQUIRE(synth.isRegionRemoved(1));
    REQUIRE(!synth.isRegionRemoved(0));
    REQUIRE(!synth.isRegionRemoved(2));
    REQUIRE(synth.getNumRegions() == 3);
    REQUIRE(synth.getLayerView(2)->getIndex() == 2);

    // Removing twice, or out of range, does nothing
    REQUIRE(!synth.removeRegion(1));
    REQUIRE(!synth.removeRegion(3));
    REQUIRE(!synth.removeRegion(-1));

    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "*sine", "*triangle" });
}

TEST_CASE("[Region removal] Voices already playing go on and release normally")
{
    Synth synth;
    AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("removal.sfz"), R"(
        <region> key=60 sample=*sine ampeg_release=1
        <region> key=60 sample=*saw ampeg_release=1
    )");
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "*sine", "*saw" });

    synth.removeRegion(0);
    synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "*sine", "*saw" });

    synth.noteOff(0, 60, 0);
    synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth).empty());
    REQUIRE(activeSamples(synth) == std::vector<std::string> { "*sine", "*saw" });

    // A new note only plays the remaining region
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "*saw" });
}

TEST_CASE("[Region removal] A removed release region does not trigger on note-off")
{
    Synth synth;
    AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("removal.sfz"), R"(
        <region> key=60 sample=*sine
        <region> key=60 trigger=release sample=*saw
    )");

    SECTION("Removed before the note-on")
    {
        synth.removeRegion(1);
        synth.noteOn(0, 60, 100);
        synth.noteOff(10, 60, 0);
        synth.renderBlock(buffer);
        REQUIRE(activeSamples(synth) == std::vector<std::string> { "*sine" });
    }

    SECTION("Removed between the note-on and the note-off")
    {
        synth.noteOn(0, 60, 100);
        synth.renderBlock(buffer);
        synth.removeRegion(1);
        synth.noteOff(0, 60, 0);
        synth.renderBlock(buffer);
        REQUIRE(activeSamples(synth) == std::vector<std::string> { "*sine" });
    }

    SECTION("Removed while the release is held by the sustain pedal")
    {
        synth.cc(0, 64, 127);
        synth.noteOn(0, 60, 100);
        synth.noteOff(10, 60, 0);
        synth.renderBlock(buffer);
        synth.removeRegion(1);
        synth.cc(0, 64, 0);
        synth.renderBlock(buffer);
        REQUIRE(activeSamples(synth) == std::vector<std::string> { "*sine" });
    }
}

TEST_CASE("[Region removal] A removed CC-triggered region does not trigger")
{
    Synth synth;
    AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("removal.sfz"), R"(
        <region> sample=*sine hikey=-1 on_locc20=64 on_hicc20=127
        <region> sample=*saw hikey=-1 on_locc20=64 on_hicc20=127
    )");
    synth.removeRegion(0);
    synth.cc(0, 20, 100);
    synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "*saw" });
}

TEST_CASE("[Region removal] A removed region does not choke other groups")
{
    Synth synth;
    AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("removal.sfz"), R"(
        <region> key=60 group=1 off_by=2 sample=*sine
        <region> key=62 group=2 sample=*saw
    )");
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    synth.removeRegion(1);
    synth.noteOn(0, 62, 100);
    synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "*sine" });
}

namespace {
// Collects the bits of the blob replies, and the integer replies
struct SlotReceiver {
    std::vector<std::vector<int>> slots;
    std::vector<int> ints;
    Client client { this };

    SlotReceiver()
    {
        client.setReceiveCallback([](void* data, int, const char*, const char* sig, const sfizz_arg_t* args) {
            auto& self = *static_cast<SlotReceiver*>(data);
            if (sig[0] == 'b') {
                std::vector<int> bits;
                for (uint32_t i = 0; i < args[0].b->size * 8; ++i) {
                    if (args[0].b->data[i / 8] & (1u << (i % 8)))
                        bits.push_back(static_cast<int>(i));
                }
                self.slots.push_back(std::move(bits));
            }
            else if (sig[0] == 'i')
                self.ints.push_back(args[0].i);
        });
    }
};
} // namespace

TEST_CASE("[Region removal] Key and keyswitch slots follow the removed regions")
{
    Synth synth;
    AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    SlotReceiver receiver;
    synth.loadSfzString(testFile("removal.sfz"), R"(
        <global> sw_lokey=36 sw_hikey=37 sw_default=36
        <region> sw_last=36 key=60 sample=*sine
        <region> sw_last=37 key=61 sample=*saw
    )");

    synth.dispatchMessage(receiver.client, 0, "/key/slots", "", nullptr);
    synth.dispatchMessage(receiver.client, 0, "/sw/last/slots", "", nullptr);
    REQUIRE(receiver.slots == std::vector<std::vector<int>> { { 60, 61 }, { 36, 37 } });

    REQUIRE(synth.removeRegion(1));

    // OSC slots are computed on-demand, skipping removed layers
    receiver.slots.clear();
    synth.dispatchMessage(receiver.client, 0, "/key/slots", "", nullptr);
    synth.dispatchMessage(receiver.client, 0, "/sw/last/slots", "", nullptr);
    REQUIRE(receiver.slots == std::vector<std::vector<int>> { { 60 }, { 36 } });

    // Note 37 is not a keyswitch anymore, so it does not change the current one
    synth.noteOn(0, 37, 100);
    synth.renderBlock(buffer);
    synth.dispatchMessage(receiver.client, 0, "/sw/last/current", "", nullptr);
    REQUIRE(receiver.ints == std::vector<int> { 36 });

    // The remaining region still plays
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "*sine" });
}

TEST_CASE("[Region removal] Remove through OSC")
{
    Synth synth;
    AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    std::vector<std::string> messageList;
    Client client(&messageList);
    client.setReceiveCallback(&simpleMessageReceiver);
    synth.loadSfzString(testFile("removal.sfz"), R"(
        <region> key=60 sample=*sine
        <region> key=60 sample=*saw
    )");

    synth.dispatchMessage(client, 0, "/region0/removed", "", nullptr);
    sfizz_arg_t args[1];
    synth.dispatchMessage(client, 0, "/region0/removed", "T", args);
    synth.dispatchMessage(client, 0, "/region0/removed", "", nullptr);
    synth.dispatchMessage(client, 0, "/region1/removed", "", nullptr);
    synth.dispatchMessage(client, 0, "/region2/removed", "", nullptr);
    std::vector<std::string> expected {
        "/region0/removed,F : {  }",
        "/region0/removed,T : {  }",
        "/region1/removed,F : {  }",
    };
    REQUIRE(messageList == expected);
    REQUIRE(synth.getNumRegions() == 2);

    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "*saw" });
}

TEST_CASE("[Region removal] A new load brings removed regions back")
{
    Synth synth;
    AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    const std::string text = R"(
        <region> key=60 sample=*sine
        <region> key=60 sample=*saw
    )";
    synth.loadSfzString(testFile("removal.sfz"), text);
    synth.removeRegion(0);
    synth.loadSfzString(testFile("removal.sfz"), text);
    REQUIRE(!synth.isRegionRemoved(0));
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "*sine", "*saw" });
}
