// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/Synth.h"
#include "sfizz/AudioBuffer.h"
#include "sfizz/Messaging.h"
#include "sfizz/Region.h"
#include "sfizz/Voice.h"
#include "TestHelpers.h"
#include "Catch.h"
#include <initializer_list>
#include <string>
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
