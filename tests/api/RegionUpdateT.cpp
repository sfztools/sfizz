// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// The values of the regions which messages change while the synth plays

#include "ApiHelpers.h"
#include <string>
#include <vector>

using api::OSC;

namespace {

// The number of voices that a note starts; ends all the voices after
int voicesOn(api::Synth& synth, int key)
{
    synth.allSoundOff();
    synth.noteOn(0, key, 100);
    const int voices = synth.numVoices();
    synth.noteOff(0, key);
    synth.allSoundOff();
    return voices;
}

} // namespace

TEST_CASE("[Region update] CC triggers and conditions changed by a message apply", "[message][cc]") // #1453
{
    api::Synth synth { R"(
        <region> sample=*sine key=60 locc30=0 hicc30=64
        <region> sample=*saw key=-1 on_locc20=64 on_hicc20=127
    )" };

    SECTION("Condition")
    {
        CHECK(voicesOn(synth, 60) == 1);
        synth.sendAll("/region0/cc_range30", { 0.5f, 1.0f });
        CHECK(voicesOn(synth, 60) == 0);
        synth.hdcc(0, 30, 0.8f);
        CHECK(voicesOn(synth, 60) == 1);
        synth.hdcc(0, 30, 0.2f);
        CHECK(voicesOn(synth, 60) == 0);
    }

    SECTION("Trigger")
    {
        synth.sendAll("/region1/start_cc_range20", { 0.2f, 0.4f });
        synth.hdcc(0, 20, 0.8f);
        CHECK(synth.numVoices() == 0);
        synth.hdcc(0, 20, 0.3f);
        CHECK(synth.numVoices() == 1);
    }
}

TEST_CASE("[Region update] Conditions changed by a message follow the current state", "[message]") // #1482
{
    api::Synth synth { "<region> sample=*sine key=60" };

    SECTION("Pitch bend")
    {
        synth.sendAll("/region0/bend_range", { 0.5f, 1.0f });
        CHECK(voicesOn(synth, 60) == 0);
        synth.hdPitchWheel(0, 0.8f);
        CHECK(voicesOn(synth, 60) == 1);
    }

    SECTION("Channel aftertouch")
    {
        synth.sendAll("/region0/chanaft_range", { 0.5f, 1.0f });
        CHECK(voicesOn(synth, 60) == 0);
        synth.hdChannelAftertouch(0, 0.8f);
        CHECK(voicesOn(synth, 60) == 1);
    }

    SECTION("Tempo") // #1490
    {
        // The tempo is 120 until the host gives another one
        synth.sendAll("/region0/bpm_range", { 100.0f, 140.0f });
        CHECK(voicesOn(synth, 60) == 1);
        synth.sendAll("/region0/bpm_range", { 20.0f, 50.0f });
        CHECK(voicesOn(synth, 60) == 0);
        sfizz_send_bpm_tempo(synth.get(), 0, 50.0f);
        CHECK(voicesOn(synth, 60) == 1);
        sfizz_send_bpm_tempo(synth.get(), 0, 51.0f);
        CHECK(voicesOn(synth, 60) == 0);
    }
}

TEST_CASE("[Region update] A message ignores what the region doesn't have, with a warning", "[message]") // #1482
{
    api::Synth synth { "<region> sample=*sine key=60 ampeg_attack_oncc20=1" };
    synth.log();
    const std::string before = synth.exportSfz();
    const auto isIgnored = [&](const std::string& path, const std::vector<api::Argument>& arguments) {
        synth.sendAll(path, arguments);
        const auto log = synth.log();
        return log.size() == 1
            && log[0].level == SFIZZ_LOG_WARNING
            && log[0].text.find(path) != std::string::npos
            && synth.exportSfz() == before;
    };

    CHECK(isIgnored("/region0/ampeg_attack_cc21", { 1.0f }));
    CHECK(isIgnored("/region0/ampeg_attack_curvecc21", { 2 }));
    CHECK(isIgnored("/region0/cc_range30", { 0.5f, 1.0f }));
    CHECK(isIgnored("/region0/start_cc_range30", { 0.5f, 1.0f }));
    CHECK(isIgnored("/region0/fileg_attack", { 1.0f }));
    CHECK(isIgnored("/region0/pitcheg_attack", { 1.0f }));
    CHECK(isIgnored("/region0/pitcheg_dynamic", { OSC::True }));
    CHECK(isIgnored("/region0/pitcheg_dynamic", { OSC::False }));
    CHECK(isIgnored("/region0/output", { 1 }));

    synth.send("/region0/ampeg_attack_cc20", 2.0f);
    CHECK(synth.log().empty());
    CHECK(synth.exportSfz() != before);
}

TEST_CASE("[Region update] Messages don't change the structure of a region", "[message]") // #1482
{
    api::Synth synth { R"(
        <region> sample=*sine key=60 sw_last=24 sw_label=low cutoff=500 eg1_time1=1 eg1_level1=1
    )" };

    const std::string before = synth.exportSfz();
    synth.sendAll("/region0/key_range", { 62, 66 });
    synth.send("/region0/group", int64_t { 2 });
    synth.send("/region0/trigger", "release");
    synth.send("/region0/sw_last", 26);
    synth.sendAll("/region0/sw_last", { 26, 28 });
    synth.send("/region0/sw_label", "high");
    for (const char* path : { "/region0/sw_up", "/region0/sw_down", "/region0/sw_previous" }) {
        synth.send(path, 26);
        synth.send(path, "c4");
    }
    synth.send("/region0/sustain_cc", 20);
    synth.send("/region0/sostenuto_cc", 20);
    synth.sendAll("/region0/add_filter", {});
    synth.sendAll("/region0/add_eq", {});
    synth.sendAll("/region0/add_eg", {});
    synth.sendAll("/region0/eg0/add_point", {});
    synth.send("/region0/eg0/point0/shape", 2.0f);
    CHECK(synth.exportSfz() == before);
}
