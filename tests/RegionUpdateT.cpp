// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/Synth.h"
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

TEST_CASE("[Region update] CC triggers and conditions changed by a message apply")
{
    sfz::Synth synth;
    synth.loadSfzString("/region_update.sfz", R"(
        <region> sample=*sine key=60 locc30=0 hicc30=64
        <region> sample=*saw key=-1 on_locc20=64 on_hicc20=127
    )");
    renderOneBlock(synth);

    SECTION("Condition")
    {
        CHECK(voicesOn(synth, 60) == 1);
        send(synth, "/region0/cc_range30", "ff", { floatArg(0.5f), floatArg(1.0f) });
        CHECK(voicesOn(synth, 60) == 0);
        synth.hdcc(0, 30, 0.8f);
        CHECK(voicesOn(synth, 60) == 1);
        synth.hdcc(0, 30, 0.2f);
        CHECK(voicesOn(synth, 60) == 0);
    }

    SECTION("Trigger")
    {
        send(synth, "/region1/start_cc_range20", "ff", { floatArg(0.2f), floatArg(0.4f) });
        synth.hdcc(0, 20, 0.8f);
        CHECK(synth.getNumActiveVoices() == 0);
        synth.hdcc(0, 20, 0.3f);
        CHECK(synth.getNumActiveVoices() == 1);
    }
}

TEST_CASE("[Region update] Conditions changed by a message follow the current state")
{
    sfz::Synth synth;
    synth.loadSfzString("/region_update.sfz", "<region> sample=*sine key=60");
    renderOneBlock(synth);

    SECTION("Pitch bend")
    {
        send(synth, "/region0/bend_range", "ff", { floatArg(0.5f), floatArg(1.0f) });
        CHECK(voicesOn(synth, 60) == 0);
        synth.hdPitchWheel(0, 0.8f);
        CHECK(voicesOn(synth, 60) == 1);
    }

    SECTION("Channel aftertouch")
    {
        send(synth, "/region0/chanaft_range", "ff", { floatArg(0.5f), floatArg(1.0f) });
        CHECK(voicesOn(synth, 60) == 0);
        synth.hdChannelAftertouch(0, 0.8f);
        CHECK(voicesOn(synth, 60) == 1);
    }

    SECTION("Tempo")
    {
        // The tempo is 120 until the host gives another one
        send(synth, "/region0/bpm_range", "ff", { floatArg(100.0f), floatArg(140.0f) });
        CHECK(voicesOn(synth, 60) == 1);
        send(synth, "/region0/bpm_range", "ff", { floatArg(20.0f), floatArg(50.0f) });
        CHECK(voicesOn(synth, 60) == 0);
        synth.bpmTempo(0, 50.0f);
        CHECK(voicesOn(synth, 60) == 1);
        synth.bpmTempo(0, 51.0f);
        CHECK(voicesOn(synth, 60) == 0);
    }
}

TEST_CASE("[Region update] A message ignores what the region doesn't have, with a warning")
{
    sfz::Synth synth;
    synth.loadSfzString("/region_update.sfz", "<region> sample=*sine key=60 ampeg_attack_oncc20=1");
    renderOneBlock(synth);

    std::vector<std::string> warnings;
    sfz::Client client(&warnings);
    client.setReceiveCallback(&simpleMessageReceiver);
    synth.getResources().getLogger().subscribe(SFIZZ_PATH_LOG_WARNING, client);

    const std::string before = synth.exportSfzString("/region_update.sfz");
    const auto isIgnored = [&](const char* path, const char* sig, std::initializer_list<sfizz_arg_t> args) {
        warnings.clear();
        send(synth, path, sig, args);
        return warnings.size() == 1
            && warnings[0].find(path) != std::string::npos
            && synth.exportSfzString("/region_update.sfz") == before;
    };

    CHECK(isIgnored("/region0/ampeg_attack_cc21", "f", { floatArg(1.0f) }));
    CHECK(isIgnored("/region0/ampeg_attack_curvecc21", "i", { intArg(2) }));
    CHECK(isIgnored("/region0/cc_range30", "ff", { floatArg(0.5f), floatArg(1.0f) }));
    CHECK(isIgnored("/region0/start_cc_range30", "ff", { floatArg(0.5f), floatArg(1.0f) }));
    CHECK(isIgnored("/region0/fileg_attack", "f", { floatArg(1.0f) }));
    CHECK(isIgnored("/region0/pitcheg_attack", "f", { floatArg(1.0f) }));
    CHECK(isIgnored("/region0/pitcheg_dynamic", "T", {}));
    CHECK(isIgnored("/region0/pitcheg_dynamic", "F", {}));
    CHECK(isIgnored("/region0/output", "i", { intArg(1) }));

    warnings.clear();
    send(synth, "/region0/ampeg_attack_cc20", "f", { floatArg(2.0f) });
    CHECK(warnings.empty());
    CHECK(synth.exportSfzString("/region_update.sfz") != before);
    synth.getResources().getLogger().unsubscribeAll();
}

TEST_CASE("[Region update] Messages don't change the structure of a region")
{
    sfz::Synth synth;
    synth.loadSfzString("/region_update.sfz", R"(
        <region> sample=*sine key=60 sw_last=24 sw_label=low cutoff=500 eg1_time1=1 eg1_level1=1
    )");
    renderOneBlock(synth);

    const std::string before = synth.exportSfzString("/region_update.sfz");
    sfizz_arg_t group;
    group.h = 2;
    send(synth, "/region0/key_range", "ii", { intArg(62), intArg(66) });
    send(synth, "/region0/group", "h", { group });
    send(synth, "/region0/trigger", "s", { stringArg("release") });
    send(synth, "/region0/sw_last", "i", { intArg(26) });
    send(synth, "/region0/sw_last", "ii", { intArg(26), intArg(28) });
    send(synth, "/region0/sw_label", "s", { stringArg("high") });
    for (const char* path : { "/region0/sw_up", "/region0/sw_down", "/region0/sw_previous" }) {
        send(synth, path, "i", { intArg(26) });
        send(synth, path, "s", { stringArg("c4") });
    }
    send(synth, "/region0/sustain_cc", "i", { intArg(20) });
    send(synth, "/region0/sostenuto_cc", "i", { intArg(20) });
    send(synth, "/region0/add_filter", "", {});
    send(synth, "/region0/add_eq", "", {});
    send(synth, "/region0/add_eg", "", {});
    send(synth, "/region0/eg0/add_point", "", {});
    send(synth, "/region0/eg0/point0/shape", "f", { floatArg(2.0f) });
    CHECK(synth.exportSfzString("/region_update.sfz") == before);
}
