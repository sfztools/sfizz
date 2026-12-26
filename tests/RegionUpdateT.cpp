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

namespace {

const char* const flexEGRegion = R"(
    <region> sample=*saw key=60 cutoff=500 resonance=6 eq1_gain=6 eq1_freq=900
        eg1_time1=0.02 eg1_level1=1 eg1_time2=0.05 eg1_level2=0.3 eg1_sustain=2 eg1_cutoff=2400
        lfo1_freq=8 lfo1_pitch=100
)";

// The left channel of the next blocks
std::vector<float> renderLeft(sfz::Synth& synth, int numBlocks)
{
    std::vector<float> output;
    sfz::AudioBuffer<float> buffer { 2, 256 };
    for (int i = 0; i < numBlocks; ++i) {
        synth.renderBlock(buffer);
        const auto left = buffer.getConstSpan(0);
        output.insert(output.end(), left.begin(), left.end());
    }

    return output;
}

} // namespace

TEST_CASE("[Region update] Adding filters, EQs and EGs by messages leaves the playing notes as they are")
{
    sfz::Synth reference;
    sfz::Synth synth;
    for (sfz::Synth* s : { &reference, &synth }) {
        s->loadSfzString("/region_update.sfz", flexEGRegion);
        render(*s);
        s->noteOn(0, 60, 100);
    }

    REQUIRE(renderLeft(synth, 4) == renderLeft(reference, 4));

    // More than the room made in advance
    int count = 1;
    SECTION("One of each") { count = 1; }
    SECTION("Many") { count = 40; }

    for (int i = 0; i < count; ++i) {
        send(synth, "/region0/add_filter", "", {});
        send(synth, "/region0/add_eq", "", {});
        send(synth, "/region0/add_eg", "", {});
        send(synth, "/region0/eg0/add_point", "", {});
    }

    REQUIRE(synth.getRegionView(0)->filters.size() == static_cast<size_t>(count) + 1);
    REQUIRE(synth.getRegionView(0)->equalizers.size() == static_cast<size_t>(count) + 1);
    REQUIRE(synth.getRegionView(0)->flexEGs.size() == static_cast<size_t>(count) + 1);
    CHECK(renderLeft(synth, 60) == renderLeft(reference, 60));
}

TEST_CASE("[Region update] A filter and an EQ added by messages apply to the next notes")
{
    // Adding them in the file sounds the same
    sfz::Synth reference;
    reference.loadSfzString("/region_update.sfz",
        "<region> sample=*saw key=60 cutoff=300 fil_type=lpf_2p resonance=0 eq1_freq=500 eq1_gain=6 eq1_bw=1");
    sfz::Synth synth;
    synth.loadSfzString("/region_update.sfz", "<region> sample=*saw key=60");
    render(reference);
    render(synth);

    send(synth, "/region0/add_filter", "", {});
    send(synth, "/region0/filter0/cutoff", "f", { floatArg(300.0f) });
    send(synth, "/region0/filter0/resonance", "f", { floatArg(0.0f) });
    send(synth, "/region0/add_eq", "", {});
    send(synth, "/region0/eq0/frequency", "f", { floatArg(500.0f) });
    send(synth, "/region0/eq0/gain", "f", { floatArg(6.0f) });
    send(synth, "/region0/eq0/bandwidth", "f", { floatArg(1.0f) });

    reference.noteOn(0, 60, 100);
    synth.noteOn(0, 60, 100);
    CHECK(renderLeft(synth, 20) == renderLeft(reference, 20));
}

TEST_CASE("[Region update] Voices made after adding filters and EQs by messages play them")
{
    sfz::Synth synth;
    synth.setNumVoices(2);
    synth.loadSfzString("/region_update.sfz", "<region> sample=*saw");
    render(synth);
    for (int i = 0; i < 10; ++i) {
        send(synth, "/region0/add_filter", "", {});
        send(synth, "/region0/add_eq", "", {});
    }

    synth.setNumVoices(60);
    render(synth);
    for (int key = 30; key < 90; ++key)
        synth.noteOn(0, key, 100);

    render(synth);
    CHECK(synth.getNumActiveVoices() == 60);
}

TEST_CASE("[Region update] A shape set by a message applies to the next envelope stages")
{
    const auto sfz = [](const char* shape) {
        return std::string("<region> sample=*saw key=60 cutoff=500 eg1_sustain=2 eg1_cutoff=2400"
            " eg1_time1=0.2 eg1_level1=1 eg1_time2=0.1 eg1_level2=0.2 eg1_shape1=") + shape;
    };

    sfz::Synth before;
    sfz::Synth after;
    sfz::Synth synth;
    before.loadSfzString("/region_update.sfz", sfz("3.3"));
    after.loadSfzString("/region_update.sfz", sfz("-2"));
    synth.loadSfzString("/region_update.sfz", sfz("3.3"));
    for (sfz::Synth* s : { &before, &after, &synth }) {
        render(*s);
        s->noteOn(0, 60, 100);
    }

    REQUIRE(renderLeft(synth, 4) == renderLeft(before, 4));
    renderLeft(after, 4);

    // The note goes on, even if the shape changes several times
    send(synth, "/region0/eg0/point0/shape", "f", { floatArg(5.0f) });
    send(synth, "/region0/eg0/point0/shape", "f", { floatArg(-2.0f) });
    CHECK(synth.getRegionView(0)->flexEGs[0].points[1].shape() == -2.0f);
    CHECK(renderLeft(synth, 60) == renderLeft(before, 60));

    for (sfz::Synth* s : { &before, &after, &synth }) {
        s->allSoundOff();
        s->noteOn(0, 60, 100);
    }

    const std::vector<float> output = renderLeft(synth, 60);
    CHECK(output == renderLeft(after, 60));
    CHECK(output != renderLeft(before, 60));
}
