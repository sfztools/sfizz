// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// The log, the trace of the voices and the events that the synth sends

#include "ApiHelpers.h"
#include <catch2/generators/catch_generators.hpp>
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {

bool contains(const api::LogLine& line, sfizz_log_level_t level, const std::string& text)
{
    return line.level == level && line.text.find(text) != std::string::npos;
}

int count(const std::vector<api::LogLine>& log, sfizz_log_level_t level, const std::string& text)
{
    return static_cast<int>(std::count_if(log.begin(), log.end(),
        [&](const api::LogLine& line) { return contains(line, level, text); }));
}

// Loads a text, and returns the log
std::vector<api::LogLine> logOf(const std::string& sfz, unsigned numMissingFiles = 0)
{
    api::Synth synth;
    synth.log();
    synth.load(sfz, numMissingFiles);
    const auto log = synth.log();
    REQUIRE(sfizz_get_dropped_log_count(synth.get()) == 0);
    return log;
}

// The last argument of SFIZZ_PATH_TRACE_VOICE_STARTED
enum Trigger { NoteOn, NoteOff, CC };

struct Started {
    int voice, region, number;
    float value;
    Trigger trigger;
};

std::vector<Started> startedVoices(const api::Listener& listener)
{
    std::vector<Started> started;
    for (const api::Message& message : listener.at(SFIZZ_PATH_TRACE_VOICE_STARTED)) {
        REQUIRE(message.arguments.size() == 5);
        started.push_back({ message.get<int32_t>(0), message.get<int32_t>(1), message.get<int32_t>(2),
            message.get<float>(3), static_cast<Trigger>(message.get<int32_t>(4)) });
    }

    return started;
}

} // namespace

TEST_CASE("[Logging] File pool messages are tagged with their source", "[log]") // #1347
{
    const auto log = logOf(R"(
        <region> sample=does_not_exist.wav
        <region> sample=*sine bogus_opcode=1
    )", 1);

    CHECK(std::any_of(log.begin(), log.end(), [](const api::LogLine& line) {
        return line.text.find("does_not_exist.wav") != std::string::npos && line.source == "filepool";
    }));
    // The messages outside the file pool stay untagged
    CHECK(std::any_of(log.begin(), log.end(), [](const api::LogLine& line) { return line.source.empty(); }));
}

TEST_CASE("[Logging] Voice events are emitted by the synth", "[log]") // #1348
{
    api::Synth synth { "<region> lokey=0 hikey=127 sample=*sine ampeg_release=0.01" };

    // Overlapping exact + wildcard subscriptions for the same client deliver once;
    // a second client subscribed to the wildcard also receives the event.
    api::Listener listener { synth, "/trace/voice/*" };
    listener.subscribe(synth, SFIZZ_PATH_TRACE_VOICE_STARTED);
    listener.subscribe(synth, SFIZZ_PATH_TRACE_VOICE_PARAMS);
    api::Listener other { synth, "/trace/voice/*" };

    synth.noteOn(0, 60, 100);
    synth.render();

    const auto started = startedVoices(listener);
    REQUIRE(started.size() == 1);
    CHECK(startedVoices(other).size() == 1);
    CHECK(started[0].region == 0);
    CHECK(started[0].number == 60);
    CHECK(started[0].value == Approx(100.0f / 127.0f));
    CHECK(started[0].trigger == NoteOn);

    const auto params = listener.at(SFIZZ_PATH_TRACE_VOICE_PARAMS);
    REQUIRE(!params.empty());
    REQUIRE(params[0].arguments.size() == 4);
    CHECK(params[0].get<int32_t>(0) == started[0].voice);
    CHECK(std::isfinite(params[0].get<float>(1))); // gain
    CHECK(std::isfinite(params[0].get<float>(2))); // pan
    CHECK(params[0].get<float>(3) == Approx(261.6256f).epsilon(1e-4)); // base frequency of note 60

    // The end is emitted exactly once
    synth.noteOff(0, 60, 0);
    synth.settle();
    const auto ended = listener.at(SFIZZ_PATH_TRACE_VOICE_ENDED);
    REQUIRE(ended.size() == 1);
    CHECK(other.at(SFIZZ_PATH_TRACE_VOICE_ENDED).size() == 1);
    REQUIRE(ended[0].arguments.size() == 1);
    CHECK(ended[0].get<int32_t>(0) == started[0].voice);
}

TEST_CASE("[Logging] Voice releases are emitted once, and when cancelled by the pedal", "[log]") // #1347
{
    api::Synth synth;
    api::Listener listener { synth, SFIZZ_PATH_TRACE_VOICE_RELEASED };
    listener.subscribe(synth, SFIZZ_PATH_TRACE_VOICE_RELEASE_CANCELLED);
    const auto& messages = listener.messages;

    SECTION("Note-off, then off by another group")
    {
        // The flex EG only notes its release when rendering
        const std::string envelope = GENERATE("ampeg_release=10", "eg1_ampeg=1 eg1_sustain=1 eg1_level1=1 eg1_time2=10");
        synth.load("<region> key=60 sample=*sine group=1 off_by=2 " + envelope + "\n<region> key=62 sample=*sine group=2");
        synth.noteOn(0, 60, 100);
        synth.render();
        REQUIRE(messages.empty());

        synth.noteOff(5, 60, 0);
        REQUIRE(messages.size() == 1);
        REQUIRE(messages[0].path == SFIZZ_PATH_TRACE_VOICE_RELEASED);
        REQUIRE(messages[0].arguments.size() == 1);
        REQUIRE(messages[0].get<int32_t>(0) == synth.voiceSlots().front());
        REQUIRE(messages[0].delay == 5);

        synth.noteOn(6, 62, 100);
        synth.render();
        REQUIRE(messages.size() == 1);
    }

    SECTION("Sustain pedal")
    {
        synth.load("<control> hint_sustain_cancels_release=1 <region> key=60 sample=*sine ampeg_release=10");
        synth.noteOn(0, 60, 100);
        synth.cc(0, 64, 127);
        synth.noteOff(0, 60, 0);
        synth.render();
        REQUIRE(messages.empty()); // held by the pedal

        synth.cc(0, 64, 0);
        synth.render();
        synth.cc(0, 64, 127);
        synth.render();
        synth.cc(0, 64, 0);
        REQUIRE(messages.size() == 3);
        REQUIRE(messages[0].path == SFIZZ_PATH_TRACE_VOICE_RELEASED);
        REQUIRE(messages[1].path == SFIZZ_PATH_TRACE_VOICE_RELEASE_CANCELLED);
        REQUIRE(messages[2].path == SFIZZ_PATH_TRACE_VOICE_RELEASED);
    }
}

TEST_CASE("[Logging] VoiceStarted reports what triggered the voice", "[log]") // #1347
{
    api::Synth synth { R"(
        <region> key=60 sample=*sine
        <region> key=60 sample=*saw trigger=release
        <region> key=60 sample=*saw trigger=release_key
        <region> sample=*sine hikey=-1 on_locc20=64 on_hicc20=127
    )" };
    api::Listener listener { synth, SFIZZ_PATH_TRACE_VOICE_STARTED };

    synth.noteOn(0, 60, 100);
    synth.cc(0, 64, 127);
    synth.render();
    REQUIRE(startedVoices(listener).size() == 1);
    CHECK(startedVoices(listener)[0].trigger == NoteOn);

    synth.noteOff(0, 60, 0);
    REQUIRE(startedVoices(listener).size() == 2);
    CHECK(startedVoices(listener)[1].region == 2);
    CHECK(startedVoices(listener)[1].trigger == NoteOff);

    synth.cc(0, 64, 0); // the release region was waiting for the pedal
    REQUIRE(startedVoices(listener).size() == 3);
    CHECK(startedVoices(listener)[2].region == 1);
    CHECK(startedVoices(listener)[2].number == 60);
    CHECK(startedVoices(listener)[2].trigger == NoteOff);

    synth.cc(0, 20, 100);
    REQUIRE(startedVoices(listener).size() == 4);
    CHECK(startedVoices(listener)[3].trigger == CC);
}

TEST_CASE("[Logging] VoiceStarted region index matches OSC /region<N> after a region without its sample", "[log]") // #1487
{
    api::Synth synth { R"(
        <region> key=58 sample=does_not_exist.wav
        <region> key=60 sample=*sine
        <region> key=62 sample=*saw
    )", 1 };
    REQUIRE(synth.numRegions() == 3);

    api::Listener listener { synth, SFIZZ_PATH_TRACE_VOICE_STARTED };
    synth.noteOn(0, 62, 100);
    REQUIRE(startedVoices(listener).size() == 1);
    CHECK(startedVoices(listener)[0].region == 2);
    CHECK(startedVoices(listener)[0].number == 62);
    CHECK(synth.read<std::string>("/region2/sample") == "*saw");
}

TEST_CASE("[Logging] Text log from SFZ parsing is buffered", "[log]") // #1348
{
    const auto log = logOf(R"(
        <control> default_path=Some Dir/
        <region> lokey=0 hikey=127 sample=*sine
    )");
    CHECK(std::any_of(log.begin(), log.end(), [](const api::LogLine& line) { return line.text.find("Some Dir/") != std::string::npos; }));
}

TEST_CASE("[Logging] Unknown enum opcode values and engine diagnostics are logged", "[log]") // #1350
{
    const auto log = logOf(R"(
        orphan=1
        <bogus>
        <control> hint_ram_based=maybe hint_self_choke=maybe
        <effect> type=not_a_real_effect
        <group> loop_mode=bogus_loop
        <region> sample=*sine trigger=bogus_trigger fil_type=not_a_filter
        <region> sample=*saw
    )");

    CHECK(count(log, SFIZZ_LOG_WARNING, "Parse warning") == 1);
    CHECK(count(log, SFIZZ_LOG_WARNING, "Unknown header: bogus") == 1);
    CHECK(count(log, SFIZZ_LOG_WARNING, "Unknown value 'maybe' for opcode 'hint_ram_based'") == 1);
    CHECK(count(log, SFIZZ_LOG_WARNING, "Unsupported value for hint_self_choke: maybe") == 1);
    CHECK(count(log, SFIZZ_LOG_WARNING, "Unsupported effect type: not_a_real_effect") == 1);
    CHECK(count(log, SFIZZ_LOG_WARNING, "Unknown value 'bogus_loop' for opcode 'loop_mode'") == 1);
    CHECK(count(log, SFIZZ_LOG_WARNING, "Unknown value 'bogus_trigger' for opcode 'trigger'") == 1);
    CHECK(count(log, SFIZZ_LOG_WARNING, "Unknown value 'not_a_filter' for opcode 'fil_type'") == 1);
}

TEST_CASE("[Logging] Valid numeric sentinels like hikey=-1 and key=-1 do not warn", "[log]") // #1350
{
    const auto log = logOf(R"(
        <region> sample=*sine hikey=-1 on_locc64=64 on_hicc64=127
        <region> sample=*saw key=-1 on_locc64=64 on_hicc64=127
    )");
    CHECK(count(log, SFIZZ_LOG_WARNING, "") == 0);
    CHECK(count(log, SFIZZ_LOG_ERROR, "") == 0);
}

TEST_CASE("[Logging] Unparseable note names warn", "[log]") // #1437
{
    const auto log = logOf(R"(
        <region> sample=*sine lokey=bogus hikey=also_bogus pitch_keycenter=nope
        <region> sample=*saw lokey=-1 hikey=-1 key=-1
    )");
    CHECK(count(log, SFIZZ_LOG_WARNING, "Unknown value 'bogus' for opcode 'lokey'") == 1);
    CHECK(count(log, SFIZZ_LOG_WARNING, "Unknown value 'also_bogus' for opcode 'hikey'") == 1);
    CHECK(count(log, SFIZZ_LOG_WARNING, "Unknown value 'nope' for opcode 'pitch_keycenter'") == 1);
    CHECK(count(log, SFIZZ_LOG_WARNING, "") == 3);
}

TEST_CASE("[Logging] Disabled region does not emit VoiceEnded without VoiceStarted", "[log]") // #1350
{
    api::Synth synth { "<region> sample=*sine end=0" };
    api::Listener listener { synth, "/trace/voice/*" };
    synth.noteOn(0, 60, 100);
    synth.render();
    REQUIRE(listener.messages.empty());
}

TEST_CASE("[Logging] C API guards against null pointers", "[log]") // #1350
{
    api::Synth synth;
    sfizz_client_t* client = sfizz_create_client(nullptr);

    sfizz_subscribe(nullptr, SFIZZ_PATH_LOG_INFO, client);
    sfizz_subscribe(synth.get(), nullptr, client);
    sfizz_subscribe(synth.get(), SFIZZ_PATH_LOG_INFO, nullptr);
    sfizz_unsubscribe(nullptr, SFIZZ_PATH_LOG_INFO);
    sfizz_unsubscribe(synth.get(), nullptr);
    sfizz_set_log_buffering_enabled(nullptr, true);
    REQUIRE(sfizz_pump_log(nullptr, nullptr, nullptr) == 0);
    REQUIRE(sfizz_get_dropped_log_count(nullptr) == 0);

    sfizz_delete_client(client);
}

TEST_CASE("[Logging] Tuning file and mapping errors are logged via Synth", "[log]") // #1358
{
    api::Synth synth;
    synth.log();
    REQUIRE_FALSE(sfizz_load_scala_file(synth.get(), "does_not_exist.scl"));
    REQUIRE_FALSE(sfizz_load_kbm_file(synth.get(), "does_not_exist.kbm"));
    REQUIRE_FALSE(sfizz_load_kbm_string(synth.get(), "not a valid kbm"));

    const auto log = synth.log();
    CHECK(count(log, SFIZZ_LOG_ERROR, "Cannot open scale file") == 1);
    CHECK(count(log, SFIZZ_LOG_ERROR, "Cannot open KBM file") == 1);
    CHECK(count(log, SFIZZ_LOG_ERROR, "Tuning:") == 1);
}

TEST_CASE("[Logging] Unmapped KBM keys emit no voice trace events", "[log]") // #1358
{
    api::Synth synth { "<region> sample=*sine lokey=0 hikey=127" };
    REQUIRE(sfizz_load_kbm_string(synth.get(),
        "! D4 (62) is unmapped\n"
        "12\n0\n127\n60\n69\n440.0\n12\n"
        "0\n1\nx\n3\n4\n5\n6\n7\n8\n9\n10\n11\n"));
    api::Listener listener { synth, "/trace/voice/*" };

    synth.noteOn(0, 62, 100);
    synth.noteOff(10, 62, 0);
    synth.render();
    REQUIRE(listener.messages.empty());

    synth.noteOn(0, 60, 100);
    synth.render();
    CHECK(startedVoices(listener).size() == 1);
    CHECK(!listener.at(SFIZZ_PATH_TRACE_VOICE_PARAMS).empty());
}

TEST_CASE("[Logging] Offset at or past sampleEnd emits balanced VoiceStarted and VoiceEnded", "[log]") // #1358
{
    api::Synth synth;
    synth.addTestFile("looped_flute.wav");
    synth.load(R"(
        <region> sample=looped_flute.wav end=500 offset=500 ampeg_release=0.5 loop_mode=loop_continuous loop_start=100 loop_end=200
    )");
    api::Listener listener { synth, "/trace/voice/*" };
    synth.noteOn(0, 60, 100);
    synth.render();

    const auto started = startedVoices(listener);
    const auto ended = listener.at(SFIZZ_PATH_TRACE_VOICE_ENDED);
    REQUIRE(started.size() == 1);
    REQUIRE(ended.size() == 1);
    CHECK(started[0].voice == ended[0].get<int32_t>(0));
}

TEST_CASE("[Logging] Synth destruction does not invoke subscriber callbacks", "[log]") // #1358
{
    api::Listener listener;
    {
        api::Synth synth { "<region> sample=*sine key=60" };
        listener.subscribe(synth, "/trace/voice/*");
        synth.noteOn(0, 60, 100);
        REQUIRE(startedVoices(listener).size() == 1);
        listener.messages.clear();
    }
    // The voice still played
    REQUIRE(listener.messages.empty());
}

TEST_CASE("[Logging] Loaded events are sent to subscribers after a successful load", "[log]") // #1360
{
    api::Synth synth;
    api::Listener listener { synth, "/event/*" };
    synth.loadAs("loaded.sfz", R"(
        <region> key=60 sample=*sine
        <region> key=62 sample=*saw
    )");
    REQUIRE(listener.messages.size() == 1);
    REQUIRE(listener.messages[0].path == SFIZZ_PATH_EVENT_LOADED);
    REQUIRE(listener.messages[0].arguments.size() == 2);
    CHECK(listener.messages[0].get<std::string>(0).find("loaded.sfz") != std::string::npos);
    CHECK(listener.messages[0].get<int32_t>(1) == 2);

    // A failed load sends nothing
    listener.messages.clear();
    REQUIRE_FALSE(synth.tryLoad("empty.sfz", ""));
    CHECK(listener.messages.empty());

    // Unsubscribed clients receive nothing
    sfizz_unsubscribe(synth.get(), "/event/*");
    synth.loadAs("loaded.sfz", "<region> key=60 sample=*sine");
    CHECK(listener.messages.empty());
}

TEST_CASE("[Logging] Keyswitch events are sent when the current keyswitch changes", "[log][keyswitch]") // #1360
{
    api::Synth synth { R"(
        <global> sw_lokey=36 sw_hikey=37 sw_default=36
        <region> sw_last=36 key=60 sample=*sine
        <region> sw_last=37 key=60 sample=*saw
    )" };
    api::Listener listener { synth, SFIZZ_PATH_EVENT_KEYSWITCH };
    const auto keyswitches = [&listener]() {
        std::vector<int> notes;
        for (const api::Message& message : listener.messages) {
            REQUIRE(message.arguments.size() == 1);
            notes.push_back(message.get<int32_t>(0));
        }
        return notes;
    };

    // The default switch is set at load time and is not an event
    synth.noteOn(0, 60, 100);
    synth.render();
    REQUIRE(keyswitches().empty());

    synth.noteOn(10, 37, 100);
    synth.render();
    REQUIRE(keyswitches() == std::vector<int> { 37 });
    REQUIRE(listener.messages.back().delay == 10);

    // Pressing the current keyswitch again does not change it
    synth.noteOn(0, 37, 100);
    synth.render();
    REQUIRE(keyswitches() == std::vector<int> { 37 });

    // Notes outside the keyswitch range are not events
    synth.noteOn(0, 61, 100);
    synth.render();
    REQUIRE(keyswitches() == std::vector<int> { 37 });

    synth.noteOn(0, 36, 100);
    synth.render();
    REQUIRE(keyswitches() == std::vector<int> { 37, 36 });
}

TEST_CASE("[Logging] Engine events reach C API clients subscribed to //*", "[log]") // #1360
{
    api::Synth synth;
    api::Listener listener { synth, "//*" };
    synth.load("<region> sample=*sine");
    REQUIRE(listener.at(SFIZZ_PATH_EVENT_LOADED).size() == 1);
}
