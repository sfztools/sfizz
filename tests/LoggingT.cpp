// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/Logger.h"
#include "sfizz/LoggerMixin.h"
#include "sfizz/Messaging.h"
#include "sfizz/Synth.h"
#include "sfizz/AudioBuffer.h"
#include "sfizz.h"
#include "sfizz.hpp"
#include "TestHelpers.h"
#include "Catch.h"
#include <catch2/generators/catch_generators.hpp>
#include <algorithm>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

namespace {

struct ReceivedMessage {
    int delay { 0 };
    std::string path;
    std::string sig;
    std::vector<sfizz_arg_t> args;
    std::deque<std::string> stringArgs; // backing storage for 's' args, which are only valid during the callback

    ReceivedMessage() = default;
    ReceivedMessage(const ReceivedMessage&) = delete;
    ReceivedMessage& operator=(const ReceivedMessage&) = delete;
    ReceivedMessage(ReceivedMessage&&) = delete;
    ReceivedMessage& operator=(ReceivedMessage&&) = delete;
};

struct Receiver {
    std::deque<ReceivedMessage> messages;
    sfz::Client client { this };

    Receiver()
    {
        client.setReceiveCallback(&Receiver::trampoline);
    }

    static void trampoline(void* data, int delay, const char* path, const char* sig, const sfizz_arg_t* args)
    {
        auto& self = *static_cast<Receiver*>(data);
        auto& msg = self.messages.emplace_back();
        msg.delay = delay;
        msg.path = path;
        msg.sig = sig != nullptr ? sig : "";
        const size_t count = msg.sig.size();
        if (args != nullptr) {
            msg.args.assign(args, args + count);
            for (size_t i = 0; i < count; ++i) {
                if ((msg.sig[i] == 's' || msg.sig[i] == 'S') && msg.args[i].s != nullptr) {
                    msg.stringArgs.emplace_back(msg.args[i].s);
                    msg.args[i].s = msg.stringArgs.back().c_str();
                }
            }
        }
    }
};

struct LogSink {
    std::vector<std::string> texts;
    std::vector<int> delays;
    std::vector<sfizz_log_level_t> levels;
    std::vector<const char*> sources; // static storage, null when untagged

    static void trampoline(void* data, const sfizz_log_record_t* record)
    {
        auto& self = *static_cast<LogSink*>(data);
        self.texts.emplace_back(record->text, record->length);
        self.delays.push_back(record->delay);
        self.levels.push_back(record->level);
        self.sources.push_back(record->source);
    }
};

const ReceivedMessage* findMessage(const Receiver& receiver, const char* path)
{
    for (const auto& msg : receiver.messages) {
        if (msg.path == path)
            return &msg;
    }
    return nullptr;
}

} // namespace

TEST_CASE("[Logging] Typed events are delivered with deduced sig")
{
    sfz::Logger logger;
    Receiver receiver;

    logger.send(0, sfz::LogMessage::VoiceStarted, 3, 60, 0.5f); // no subscriber: must be a no-op
    REQUIRE(receiver.messages.empty());

    logger.subscribe(SFIZZ_PATH_TRACE_VOICE_STARTED, receiver.client);
    REQUIRE(logger.subscribed(SFIZZ_PATH_TRACE_VOICE_STARTED));

    logger.send(12, sfz::LogMessage::VoiceStarted, 3, 60, 0.5f);
    REQUIRE(receiver.messages.size() == 1);
    const auto& msg = receiver.messages[0];
    REQUIRE(msg.delay == 12);
    REQUIRE(msg.path == SFIZZ_PATH_TRACE_VOICE_STARTED);
    REQUIRE(msg.sig == "iif");
    REQUIRE(msg.args.size() == 3);
    REQUIRE(msg.args[0].i == 3);
    REQUIRE(msg.args[1].i == 60);
    REQUIRE(msg.args[2].f == 0.5f);

    logger.unsubscribe(SFIZZ_PATH_TRACE_VOICE_STARTED);
    REQUIRE(!logger.subscribed(SFIZZ_PATH_TRACE_VOICE_STARTED));
    logger.send(0, sfz::LogMessage::VoiceStarted, 4, 61, 1.0f);
    REQUIRE(receiver.messages.size() == 1);
}

TEST_CASE("[Logging] OSC wildcard subscriptions match single-level /* and recursive //*")
{
    sfz::Logger logger;
    Receiver receiver;
    LogSink sink;

    // Single-level "/*" does not cross segment boundaries, and MQTT "/#" is ignored
    logger.subscribe("/trace/*", receiver.client);
    logger.subscribe("/trace/voice/#", receiver.client);
    logger.send(1, sfz::LogMessage::VoiceStarted, 3, 60, 0.5f);
    REQUIRE(receiver.messages.empty());

    // Unrelated wildcard must not cause text logs to be buffered when buffering is disabled
    logger.log(sfz::LogMessage::Info, "not buffered");
    REQUIRE(logger.pump(&LogSink::trampoline, &sink) == 0);

    logger.unsubscribe("/trace/*");

    // Single-level "/trace/voice/*" matches all voice trace events
    logger.subscribe("/trace/voice/*", receiver.client);
    logger.send(1, sfz::LogMessage::VoiceStarted, 3, 60, 0.5f);
    logger.send(2, sfz::LogMessage::VoiceEnded, 3);
    logger.send(3, sfz::LogMessage::VoiceParams, 3, 60, 0.5f, -6.0f, 1.0f, 261.6f);
    logger.log(sfz::LogMessage::Info, "ignored by /trace/voice/*");

    REQUIRE(receiver.messages.size() == 3);
    REQUIRE(receiver.messages[0].path == SFIZZ_PATH_TRACE_VOICE_STARTED);
    REQUIRE(receiver.messages[1].path == SFIZZ_PATH_TRACE_VOICE_ENDED);
    REQUIRE(receiver.messages[1].sig == "i");
    REQUIRE(receiver.messages[2].path == SFIZZ_PATH_TRACE_VOICE_PARAMS);
    REQUIRE(receiver.messages[2].sig == "iiffff");
    REQUIRE(receiver.messages[2].args[3].f == -6.0f);
    REQUIRE(receiver.messages[2].args[5].f == 261.6f);

    // Recursive "/trace//*" matches nested paths; unsubscribing "/trace/voice/*" leaves "/trace//*" active
    logger.subscribe("/trace//*", receiver.client);
    logger.unsubscribe("/trace/voice/*");
    logger.send(4, sfz::LogMessage::VoiceStarted, 5, 62, 1.0f);
    REQUIRE(receiver.messages.size() == 4);
    REQUIRE(receiver.messages[3].path == SFIZZ_PATH_TRACE_VOICE_STARTED);

    logger.unsubscribe("/trace//*");
    logger.send(5, sfz::LogMessage::VoiceStarted, 6, 63, 1.0f);
    REQUIRE(receiver.messages.size() == 4);

    // "/log/*" matches only text logs, "//*" matches everything
    logger.subscribe("/log/*", receiver.client);
    logger.log(sfz::LogMessage::Warning, "text only");
    logger.send(6, sfz::LogMessage::VoiceEnded, 6);
    REQUIRE(receiver.messages.size() == 5);
    REQUIRE(receiver.messages[4].path == SFIZZ_PATH_LOG_WARNING);
    REQUIRE(receiver.messages[4].sig == "ss");

    logger.unsubscribe("/log/*");
    logger.subscribe("//*", receiver.client);
    logger.log(sfz::LogMessage::Debug, "all text");
    logger.send(7, sfz::LogMessage::VoiceStolen, 7);
    REQUIRE(receiver.messages.size() == 7);
    REQUIRE(receiver.messages[5].path == SFIZZ_PATH_LOG_DEBUG);
    REQUIRE(receiver.messages[6].path == SFIZZ_PATH_TRACE_VOICE_STOLEN);
}

TEST_CASE("[Logging] Text messages are buffered and pumped")
{
    sfz::Logger logger;
    LogSink sink;

    logger.log(0, sfz::LogMessage::Info, "not buffered %d", 1); // buffering off: no-op
    REQUIRE(logger.pump(&LogSink::trampoline, &sink) == 0);

    logger.setBufferingEnabled(true);
    logger.log(5, sfz::LogMessage::Info, "hello %d", 42);
    logger.log(6, sfz::LogMessage::Warning, "careful");

    REQUIRE(logger.pump(&LogSink::trampoline, &sink) == 2);
    REQUIRE(sink.texts.size() == 2);
    REQUIRE(sink.texts[0] == "hello 42");
    REQUIRE(sink.texts[1] == "careful");
    REQUIRE(sink.delays[0] == 5);
    REQUIRE(sink.delays[1] == 6);
    REQUIRE(sink.levels[0] == SFIZZ_LOG_INFO);
    REQUIRE(sink.levels[1] == SFIZZ_LOG_WARNING);

    REQUIRE(logger.pump(&LogSink::trampoline, &sink) == 0); // drained
}

TEST_CASE("[Logging] Text messages carry their optional source")
{
    sfz::Logger logger;
    logger.setBufferingEnabled(true);
    logger.log(0, sfz::LogMessage::Info, "untagged");
    logger.log(1, sfz::LogMessage::Info, sfz::LogSource { "filepool" }, "tagged");
    logger.log(2, sfz::LogMessage::Debug, sfz::LogSource { "filepool" }, "tagged %d", 3);
    logger.log(3, sfz::LogMessage::Warning, "formatted %s", "untagged");

    LogSink sink;
    REQUIRE(logger.pump(&LogSink::trampoline, &sink) == 4);
    REQUIRE(sink.sources[0] == nullptr);
    REQUIRE(sink.sources[1] != nullptr);
    REQUIRE(std::string(sink.sources[1]) == "filepool");
    REQUIRE(sink.texts[2] == "tagged 3");
    REQUIRE(std::string(sink.sources[2]) == "filepool");
    REQUIRE(sink.texts[3] == "formatted untagged");
    REQUIRE(sink.sources[3] == nullptr);

    // Live: always "ss", the source being empty when untagged
    Receiver receiver;
    logger.subscribe("/log/*", receiver.client);
    logger.log(0, sfz::LogMessage::Info, "untagged");
    logger.log(0, sfz::LogMessage::Error, sfz::LogSource { "filepool" }, "tagged %s", "live");
    REQUIRE(receiver.messages.size() == 2);
    const char* text = nullptr;
    const char* source = nullptr;
    REQUIRE(sfz::unpackMessageArgs(receiver.messages[0].sig.c_str(), receiver.messages[0].args.data(), text, source));
    REQUIRE(std::string(text) == "untagged");
    REQUIRE(std::string(source).empty());
    REQUIRE(sfz::unpackMessageArgs(receiver.messages[1].sig.c_str(), receiver.messages[1].args.data(), text, source));
    REQUIRE(std::string(text) == "tagged live");
    REQUIRE(std::string(source) == "filepool");
}

TEST_CASE("[Logging] File pool messages are tagged with their source")
{
    sfz::Synth synth;
    synth.setLogBufferingEnabled(true);
    synth.loadSfzString(testFile("Logging/filepool_source.sfz"), R"(
        <region> sample=does_not_exist.wav
        <region> sample=*sine bogus_opcode=1
    )");

    LogSink sink;
    synth.pumpLog(&LogSink::trampoline, &sink);
    bool foundFilePool = false;
    bool foundUntagged = false;
    for (size_t i = 0; i < sink.texts.size(); ++i) {
        if (sink.texts[i].find("does_not_exist.wav") != std::string::npos && sink.sources[i] != nullptr
            && std::string(sink.sources[i]) == "filepool")
            foundFilePool = true;

        if (sink.sources[i] == nullptr)
            foundUntagged = true;
    }
    REQUIRE(foundFilePool);
    REQUIRE(foundUntagged); // engine messages outside the file pool stay untagged
}

TEST_CASE("[Logging] Text messages go live when subscribed, not to the buffer")
{
    sfz::Logger logger;
    Receiver receiver;
    LogSink sink;

    logger.subscribe(SFIZZ_PATH_LOG_INFO, receiver.client);
    logger.setBufferingEnabled(true);
    logger.log(7, sfz::LogMessage::Info, "live %s", "message");

    REQUIRE(receiver.messages.size() == 1);
    REQUIRE(receiver.messages[0].path == SFIZZ_PATH_LOG_INFO);
    REQUIRE(receiver.messages[0].sig == "ss");
    REQUIRE(std::string(receiver.messages[0].args[0].s) == "live message");
    REQUIRE(std::string(receiver.messages[0].args[1].s).empty()); // untagged
    REQUIRE(receiver.messages[0].delay == 7);

    REQUIRE(logger.pump(&LogSink::trampoline, &sink) == 0); // delivered live, not buffered
}

TEST_CASE("[Logging] Dropped records are counted when the buffer is full")
{
    sfz::Logger logger;
    LogSink sink;
    logger.setBufferingEnabled(true);

    const int total = sfz::config::loggerQueueSize + 10;
    for (int i = 0; i < total; ++i)
        logger.log(0, sfz::LogMessage::Debug, "message %d", i);

    REQUIRE(logger.pump(&LogSink::trampoline, &sink) == sfz::config::loggerQueueSize);
    REQUIRE(logger.droppedCount() == 10);
}

TEST_CASE("[Logging] unpackMessageArgs unpacks typed arguments")
{
    sfizz_arg_t args[3];
    args[0].i = 7;
    args[1].i = 60;
    args[2].f = 0.5f;

    int32_t voiceId = 0, note = 0;
    float velocity = 0.0f;
    REQUIRE(sfz::unpackMessageArgs("iif", args, voiceId, note, velocity));
    REQUIRE(voiceId == 7);
    REQUIRE(note == 60);
    REQUIRE(velocity == 0.5f);

    REQUIRE_FALSE(sfz::unpackMessageArgs("iif", args, voiceId, note)); // sig not fully consumed
    REQUIRE_FALSE(sfz::unpackMessageArgs("fif", args, voiceId, note, velocity)); // tag mismatch
    REQUIRE_FALSE(sfz::unpackMessageArgs(nullptr, args, voiceId));
}

TEST_CASE("[Logging] Voice events are emitted by the synth")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.loadSfzString(testFile("Logging/base.sfz"), R"(
        <region> lokey=0 hikey=127 sample=*sine ampeg_release=0.01
    )");

    Receiver receiver;
    Receiver secondReceiver;
    synth.subscribe(SFIZZ_PATH_TRACE_VOICE_STARTED, receiver.client);
    synth.subscribe(SFIZZ_PATH_TRACE_VOICE_PARAMS, receiver.client);
    synth.subscribe("/trace/voice/*", receiver.client);
    synth.subscribe("/trace/voice/*", secondReceiver.client);

    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);

    const auto* started = findMessage(receiver, SFIZZ_PATH_TRACE_VOICE_STARTED);
    REQUIRE(started != nullptr);
    REQUIRE(started->sig == "iiifi");
    REQUIRE(started->args[4].i == 0); // note-on
    REQUIRE(started->args[1].i == 0);
    REQUIRE(started->args[2].i == 60);
    REQUIRE(started->args[3].f == Approx(100.0f / 127.0f));

    const auto* params = findMessage(receiver, SFIZZ_PATH_TRACE_VOICE_PARAMS);
    REQUIRE(params != nullptr);
    REQUIRE(params->sig == "ifff");
    REQUIRE(params->args[0].i == started->args[0].i);
    REQUIRE(params->args[3].f == Approx(261.6256f).epsilon(1e-4)); // base frequency of note 60

    // Overlapping exact + wildcard subscriptions for the same client deliver once;
    // a second client subscribed to the wildcard also receives the event.
    auto countPath = [](const Receiver& r, const char* path) {
        int n = 0;
        for (const auto& msg : r.messages) {
            if (msg.path == path)
                ++n;
        }
        return n;
    };
    REQUIRE(countPath(receiver, SFIZZ_PATH_TRACE_VOICE_STARTED) == 1);
    REQUIRE(countPath(secondReceiver, SFIZZ_PATH_TRACE_VOICE_STARTED) == 1);

    const int startedVoiceId = started->args[0].i; // copy out: the vector may reallocate below

    synth.noteOff(0, 60, 0);
    for (int i = 0; i < 200; ++i)
        synth.renderBlock(buffer);

    const auto* ended = findMessage(receiver, SFIZZ_PATH_TRACE_VOICE_ENDED);
    REQUIRE(ended != nullptr);
    REQUIRE(ended->sig == "i");
    REQUIRE(ended->args[0].i == startedVoiceId);
    // VoiceEnded must be emitted exactly once (not on both cleanMeUp and idle).
    REQUIRE(countPath(receiver, SFIZZ_PATH_TRACE_VOICE_ENDED) == 1);
    REQUIRE(countPath(secondReceiver, SFIZZ_PATH_TRACE_VOICE_ENDED) == 1);
}

TEST_CASE("[Logging] Voice releases are emitted once, and when cancelled by the pedal")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    Receiver receiver;
    synth.subscribe(SFIZZ_PATH_TRACE_VOICE_RELEASED, receiver.client);
    synth.subscribe(SFIZZ_PATH_TRACE_VOICE_RELEASE_CANCELLED, receiver.client);
    auto& messages = receiver.messages;

    SECTION("Note-off, then off by another group")
    {
        // The flex EG only notes its release when rendering
        const std::string envelope = GENERATE("ampeg_release=10", "eg1_ampeg=1 eg1_sustain=1 eg1_level1=1 eg1_time2=10");
        synth.loadSfzString(testFile("Logging/release.sfz"),
            "<region> key=60 sample=*sine group=1 off_by=2 " + envelope + "\n<region> key=62 sample=*sine group=2");
        synth.noteOn(0, 60, 100);
        synth.renderBlock(buffer);
        REQUIRE(messages.empty());

        synth.noteOff(5, 60, 0);
        REQUIRE(messages.size() == 1);
        REQUIRE(messages[0].path == SFIZZ_PATH_TRACE_VOICE_RELEASED);
        REQUIRE(messages[0].sig == "i");
        REQUIRE(messages[0].delay == 5);

        synth.noteOn(6, 62, 100);
        synth.renderBlock(buffer);
        REQUIRE(messages.size() == 1);
    }

    SECTION("Sustain pedal")
    {
        synth.loadSfzString(testFile("Logging/release.sfz"),
            "<control> hint_sustain_cancels_release=1 <region> key=60 sample=*sine ampeg_release=10");
        synth.noteOn(0, 60, 100);
        synth.cc(0, 64, 127);
        synth.noteOff(0, 60, 0);
        synth.renderBlock(buffer);
        REQUIRE(messages.empty()); // held by the pedal

        synth.cc(0, 64, 0);
        synth.renderBlock(buffer);
        synth.cc(0, 64, 127);
        synth.renderBlock(buffer);
        synth.cc(0, 64, 0);
        REQUIRE(messages.size() == 3);
        REQUIRE(messages[0].path == SFIZZ_PATH_TRACE_VOICE_RELEASED);
        REQUIRE(messages[1].path == SFIZZ_PATH_TRACE_VOICE_RELEASE_CANCELLED);
        REQUIRE(messages[2].path == SFIZZ_PATH_TRACE_VOICE_RELEASED);
    }
}

TEST_CASE("[Logging] VoiceStarted reports what triggered the voice")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("Logging/triggers.sfz"), R"(
        <region> key=60 sample=*sine
        <region> key=60 sample=*saw trigger=release
        <region> key=60 sample=*saw trigger=release_key
        <region> sample=*sine hikey=-1 on_locc20=64 on_hicc20=127
    )");
    Receiver receiver;
    synth.subscribe(SFIZZ_PATH_TRACE_VOICE_STARTED, receiver.client);

    const auto& messages = receiver.messages;
    synth.noteOn(0, 60, 100);
    REQUIRE(messages.size() == 1);
    REQUIRE(messages[0].args[4].i == 0);
    synth.cc(0, 64, 127);
    synth.renderBlock(buffer);
    synth.noteOff(0, 60, 0);
    REQUIRE(messages.size() == 2);
    REQUIRE(messages[1].args[1].i == 2);
    REQUIRE(messages[1].args[4].i == 1);
    synth.cc(0, 64, 0); // the release region was waiting for the pedal
    REQUIRE(messages.size() == 3);
    REQUIRE(messages[2].args[1].i == 1);
    REQUIRE(messages[2].args[2].i == 60);
    REQUIRE(messages[2].args[4].i == 1);
    synth.cc(0, 20, 100);
    REQUIRE(messages.size() == 4);
    REQUIRE(messages[3].args[4].i == 2);
}

TEST_CASE("[Logging] VoiceStarted region index matches OSC /region<N> after invalid regions are dropped")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    // Region 0 has a missing sample and will be dropped during finalizeSfzLoad();
    // the remaining two regions must report indices 0 and 1 matching /region0 and /region1.
    synth.loadSfzString(testFile("Logging/compacted.sfz"), R"(
        <region> key=58 sample=does_not_exist.wav
        <region> key=60 sample=*sine
        <region> key=62 sample=*saw
    )");
    REQUIRE(synth.getNumRegions() == 2);

    Receiver receiver;
    synth.subscribe(SFIZZ_PATH_TRACE_VOICE_STARTED, receiver.client);

    synth.noteOn(0, 62, 100);
    synth.renderBlock(buffer);

    const auto* started = findMessage(receiver, SFIZZ_PATH_TRACE_VOICE_STARTED);
    REQUIRE(started != nullptr);
    int32_t voiceId = -1, regionIndex = -1, note = -1, trigger = -1;
    float velocity = 0.0f;
    REQUIRE(sfz::unpackMessageArgs(started->sig.c_str(), started->args.data(), voiceId, regionIndex, note, velocity, trigger));
    REQUIRE(regionIndex == 1);
    REQUIRE(note == 62);

    // Query /region<regionIndex>/sample via OSC and verify it resolves to *saw
    Receiver oscReply;
    const std::string samplePath = "/region" + std::to_string(regionIndex) + "/sample";
    synth.dispatchMessage(oscReply.client, 0, samplePath.c_str(), "", nullptr);
    REQUIRE(oscReply.messages.size() == 1);
    REQUIRE(oscReply.messages[0].sig == "s");
    REQUIRE(std::string(oscReply.messages[0].args[0].s) == "*saw");
}

TEST_CASE("[Logging] Text log from SFZ parsing is buffered")
{
    sfz::Synth synth;
    synth.setLogBufferingEnabled(true);

    synth.loadSfzString(testFile("Logging/base.sfz"), R"(
        <control> default_path=Some Dir/
        <region> lokey=0 hikey=127 sample=*sine
    )");

    LogSink sink;
    const int count = synth.pumpLog(&LogSink::trampoline, &sink);
    REQUIRE(count >= 1);
    bool found = false;
    for (const auto& text : sink.texts) {
        if (text.find("Some Dir/") != std::string::npos)
            found = true;
    }
    REQUIRE(found);
    REQUIRE(synth.droppedLogCount() == 0);
}

TEST_CASE("[Logging] Delay-less overloads and literal zero-arg log messages")
{
    sfz::Logger logger;
    Receiver receiver;
    LogSink sink;

    logger.subscribe(SFIZZ_PATH_TRACE_VOICE_ENDED, receiver.client);
    logger.setBufferingEnabled(true);

    logger.send(sfz::LogMessage::VoiceEnded, 9);
    REQUIRE(receiver.messages.size() == 1);
    REQUIRE(receiver.messages[0].delay == 0);
    REQUIRE(receiver.messages[0].args[0].i == 9);

    // Zero-arg log routes through "%s" so literal '%' characters are preserved
    logger.log(sfz::LogMessage::Warning, "100% literal %s");
    REQUIRE(logger.pump(&LogSink::trampoline, &sink) == 1);
    REQUIRE(sink.delays[0] == 0);
    REQUIRE(sink.levels[0] == SFIZZ_LOG_WARNING);
    REQUIRE(sink.texts[0] == "100% literal %s");
}

TEST_CASE("[Logging] LoggerMixin forwards when attached and is a no-op when unset")
{
    struct Dummy : sfz::LoggerMixin {
        void emit() const
        {
            send(sfz::LogMessage::VoiceEnded, 4);
            send(3, sfz::LogMessage::VoiceStolen, 5);
            log(sfz::LogMessage::Info, "hello %d", 1);
            log(2, sfz::LogMessage::Error, "oops");
        }
    };

    Dummy dummy;
    dummy.emit(); // no logger attached: must be a no-op

    sfz::Logger logger;
    Receiver receiver;
    LogSink sink;
    logger.subscribe("/trace/voice/*", receiver.client);
    logger.setBufferingEnabled(true);

    dummy.setLogger(&logger);
    dummy.emit();

    REQUIRE(receiver.messages.size() == 2);
    REQUIRE(receiver.messages[0].path == SFIZZ_PATH_TRACE_VOICE_ENDED);
    REQUIRE(receiver.messages[0].delay == 0);
    REQUIRE(receiver.messages[1].path == SFIZZ_PATH_TRACE_VOICE_STOLEN);
    REQUIRE(receiver.messages[1].delay == 3);

    REQUIRE(logger.pump(&LogSink::trampoline, &sink) == 2);
    REQUIRE(sink.texts[0] == "hello 1");
    REQUIRE(sink.delays[0] == 0);
    REQUIRE(sink.levels[0] == SFIZZ_LOG_INFO);
    REQUIRE(sink.texts[1] == "oops");
    REQUIRE(sink.delays[1] == 2);
    REQUIRE(sink.levels[1] == SFIZZ_LOG_ERROR);
}

TEST_CASE("[Logging] Unknown enum opcode values and engine diagnostics are logged")
{
    sfz::Synth synth;
    synth.setLogBufferingEnabled(true);

    synth.loadSfzString(testFile("Logging/diagnostics.sfz"), R"(
        orphan=1
        <bogus>
        <control> hint_ram_based=maybe hint_self_choke=maybe
        <effect> type=not_a_real_effect
        <group> loop_mode=bogus_loop
        <region> sample=*sine trigger=bogus_trigger fil_type=not_a_filter
        <region> sample=*saw
    )");

    LogSink sink;
    synth.pumpLog(&LogSink::trampoline, &sink);

    auto countMessages = [&](sfizz_log_level_t level, const char* needle) {
        int count = 0;
        for (size_t i = 0; i < sink.texts.size(); ++i) {
            if (sink.levels[i] == level && sink.texts[i].find(needle) != std::string::npos)
                ++count;
        }
        return count;
    };

    REQUIRE(countMessages(SFIZZ_LOG_WARNING, "Parse warning") == 1);
    REQUIRE(countMessages(SFIZZ_LOG_WARNING, "Unknown header: bogus") == 1);
    REQUIRE(countMessages(SFIZZ_LOG_WARNING, "Unknown value 'maybe' for opcode 'hint_ram_based'") == 1);
    REQUIRE(countMessages(SFIZZ_LOG_WARNING, "Unsupported value for hint_self_choke: maybe") == 1);
    REQUIRE(countMessages(SFIZZ_LOG_WARNING, "Unsupported effect type: not_a_real_effect") == 1);
    REQUIRE(countMessages(SFIZZ_LOG_WARNING, "Unknown value 'bogus_loop' for opcode 'loop_mode'") == 1);
    REQUIRE(countMessages(SFIZZ_LOG_WARNING, "Unknown value 'bogus_trigger' for opcode 'trigger'") == 1);
    REQUIRE(countMessages(SFIZZ_LOG_WARNING, "Unknown value 'not_a_filter' for opcode 'fil_type'") == 1);
}

TEST_CASE("[Logging] Valid numeric sentinels like hikey=-1 and key=-1 do not warn")
{
    sfz::Synth synth;
    synth.setLogBufferingEnabled(true);

    synth.loadSfzString(testFile("Logging/sentinels.sfz"), R"(
        <region> sample=*sine hikey=-1 on_locc64=64 on_hicc64=127
        <region> sample=*saw key=-1 on_locc64=64 on_hicc64=127
    )");

    LogSink sink;
    synth.pumpLog(&LogSink::trampoline, &sink);

    for (size_t i = 0; i < sink.texts.size(); ++i) {
        CAPTURE(sink.texts[i]);
        REQUIRE(sink.levels[i] != SFIZZ_LOG_WARNING);
        REQUIRE(sink.levels[i] != SFIZZ_LOG_ERROR);
    }
}

TEST_CASE("[Logging] Unparseable note names warn")
{
    sfz::Synth synth;
    synth.setLogBufferingEnabled(true);

    synth.loadSfzString(testFile("Logging/note_names.sfz"), R"(
        <region> sample=*sine lokey=bogus hikey=also_bogus pitch_keycenter=nope
        <region> sample=*saw lokey=-1 hikey=-1 key=-1
    )");

    LogSink sink;
    synth.pumpLog(&LogSink::trampoline, &sink);

    auto countMessages = [&](sfizz_log_level_t level, const char* needle) {
        int count = 0;
        for (size_t i = 0; i < sink.texts.size(); ++i) {
            if (sink.levels[i] == level && sink.texts[i].find(needle) != std::string::npos)
                ++count;
        }
        return count;
    };

    REQUIRE(countMessages(SFIZZ_LOG_WARNING, "Unknown value 'bogus' for opcode 'lokey'") == 1);
    REQUIRE(countMessages(SFIZZ_LOG_WARNING, "Unknown value 'also_bogus' for opcode 'hikey'") == 1);
    REQUIRE(countMessages(SFIZZ_LOG_WARNING, "Unknown value 'nope' for opcode 'pitch_keycenter'") == 1);
    REQUIRE(countMessages(SFIZZ_LOG_WARNING, "") == 3);
}

TEST_CASE("[Logging] Disabled region does not emit VoiceEnded without VoiceStarted")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.loadSfzString(testFile("Logging/disabled.sfz"), R"(
        <region> sample=*sine end=0
    )");

    Receiver receiver;
    synth.subscribe("/trace/voice/*", receiver.client);

    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    REQUIRE(receiver.messages.empty());
}

TEST_CASE("[Logging] Duplicate wildcard subscriptions deduplicate and subscribed() reflects wildcards")
{
    sfz::Logger logger;
    Receiver receiver;

    logger.subscribe("/trace/voice/*", receiver.client);
    logger.subscribe("/trace/voice/*", receiver.client);
    REQUIRE(logger.subscribed("/trace/voice/*"));
    REQUIRE(logger.subscribed(SFIZZ_PATH_TRACE_VOICE_STARTED));

    logger.send(sfz::LogMessage::VoiceStarted, 1, 60, 0.5f);
    REQUIRE(receiver.messages.size() == 1);

    logger.unsubscribe("/trace/voice/*");
    REQUIRE_FALSE(logger.subscribed("/trace/voice/*"));
    REQUIRE_FALSE(logger.subscribed(SFIZZ_PATH_TRACE_VOICE_STARTED));
}

TEST_CASE("[Logging] C API guards against null pointers")
{
    sfizz_synth_t* synth = sfizz_create_synth();
    sfizz_client_t* client = sfizz_create_client(nullptr);

    sfizz_subscribe(nullptr, SFIZZ_PATH_LOG_INFO, client);
    sfizz_subscribe(synth, nullptr, client);
    sfizz_subscribe(synth, SFIZZ_PATH_LOG_INFO, nullptr);
    sfizz_unsubscribe(nullptr, SFIZZ_PATH_LOG_INFO);
    sfizz_unsubscribe(synth, nullptr);
    sfizz_set_log_buffering_enabled(nullptr, true);
    REQUIRE(sfizz_pump_log(nullptr, nullptr, nullptr) == 0);
    REQUIRE(sfizz_get_dropped_log_count(nullptr) == 0);

    sfizz_delete_client(client);
    sfizz_free(synth);
}

TEST_CASE("[Logging] Literal text messages preserve percent characters verbatim")
{
    sfz::Logger logger;
    logger.setBufferingEnabled(true);

    logger.log(sfz::LogMessage::Info, "100% literal %s %d");
    logger.log(sfz::LogMessage::Warning, "formatted %d%%", 50);

    LogSink sink;
    REQUIRE(logger.pump(&LogSink::trampoline, &sink) == 2);
    REQUIRE(sink.texts.size() == 2);
    REQUIRE(sink.texts[0] == "100% literal %s %d");
    REQUIRE(sink.texts[1] == "formatted 50%");
}

TEST_CASE("[Logging] Region::parseOpcode reports Ok, UnknownOpcode, and UnknownValue")
{
    sfz::Region region { 0 };
    REQUIRE(region.parseOpcode({ "loop_mode", "loop_continuous" }) == sfz::Region::ParseResult::Ok);
    REQUIRE(region.parseOpcode({ "loop_mode", "bogus_loop" }) == sfz::Region::ParseResult::UnknownValue);
    REQUIRE(region.parseOpcode({ "fil_type", "not_a_filter" }) == sfz::Region::ParseResult::UnknownValue);
    REQUIRE(region.parseOpcode({ "pan_law", "bogus_pan" }) == sfz::Region::ParseResult::UnknownValue);
    REQUIRE(region.parseOpcode({ "width_law", "bogus_width" }) == sfz::Region::ParseResult::UnknownValue);
    REQUIRE(region.parseOpcode({ "not_a_real_opcode", "123" }) == sfz::Region::ParseResult::UnknownOpcode);
}

TEST_CASE("[Logging] Tuning file and mapping errors are logged via Synth")
{
    sfz::Synth synth;
    synth.setLogBufferingEnabled(true);

    REQUIRE_FALSE(synth.loadScalaFile(testFile("Tuning/does_not_exist.scl")));
    REQUIRE_FALSE(synth.loadKbmFile(testFile("Tuning/does_not_exist.kbm")));
    REQUIRE_FALSE(synth.loadKbmString("not a valid kbm"));

    LogSink sink;
    synth.pumpLog(&LogSink::trampoline, &sink);
    REQUIRE(sink.texts.size() >= 3);

    auto hasErrorContaining = [&](const char* needle) {
        for (size_t i = 0; i < sink.texts.size(); ++i) {
            if (sink.levels[i] == SFIZZ_LOG_ERROR && sink.texts[i].find(needle) != std::string::npos)
                return true;
        }
        return false;
    };
    REQUIRE(hasErrorContaining("Cannot open scale file"));
    REQUIRE(hasErrorContaining("Cannot open KBM file"));
    REQUIRE(hasErrorContaining("Tuning:"));
}

TEST_CASE("[Logging] Unmapped KBM keys emit no voice trace events")
{
    Receiver receiver;
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("Logging/kbm_trace.sfz"), R"(
        <region> sample=*sine lokey=0 hikey=127
    )");

    const std::string kbmText =
        "! D4 (62) is unmapped\n"
        "12\n0\n127\n60\n69\n440.0\n12\n"
        "0\n1\nx\n3\n4\n5\n6\n7\n8\n9\n10\n11\n";
    REQUIRE(synth.loadKbmString(kbmText));

    synth.subscribe("/trace/voice/*", receiver.client);

    synth.noteOn(0, 62, 100);
    synth.noteOff(10, 62, 0);
    synth.renderBlock(buffer);
    REQUIRE(receiver.messages.empty());

    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    REQUIRE(findMessage(receiver, SFIZZ_PATH_TRACE_VOICE_STARTED) != nullptr);
    REQUIRE(findMessage(receiver, SFIZZ_PATH_TRACE_VOICE_PARAMS) != nullptr);
}

TEST_CASE("[Logging] Offset at or past sampleEnd emits balanced VoiceStarted and VoiceEnded")
{
    Receiver receiver;
    sfz::Synth synth;
    synth.setSamplesPerBlock(256);
    synth.enableFreeWheeling();
    synth.loadSfzString(testFile("offset_trace.sfz"), R"(
        <region> sample=looped_flute.wav end=500 offset=500 ampeg_release=0.5 loop_mode=loop_continuous loop_start=100 loop_end=200
    )");

    synth.subscribe("/trace/voice/*", receiver.client);

    sfz::AudioBuffer<float> buffer { 2, 256 };
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);

    const auto* started = findMessage(receiver, SFIZZ_PATH_TRACE_VOICE_STARTED);
    const auto* ended = findMessage(receiver, SFIZZ_PATH_TRACE_VOICE_ENDED);
    REQUIRE(started != nullptr);
    REQUIRE(ended != nullptr);
    REQUIRE(started->args[0].i == ended->args[0].i);
}

TEST_CASE("[Logging] Synth destruction does not invoke subscriber callbacks")
{
    Receiver receiver;
    {
        sfz::Synth synth;
        synth.loadSfzString(testFile("Logging/teardown.sfz"), R"(
            <region> sample=*sine key=60
        )");
        synth.subscribe("/trace/voice/*", receiver.client);
        synth.noteOn(0, 60, 100);
        REQUIRE(findMessage(receiver, SFIZZ_PATH_TRACE_VOICE_STARTED) != nullptr);
        receiver.messages.clear();
    }
    // Destroying synth while voice is active must not fire VoiceEnded on teardown.
    REQUIRE(receiver.messages.empty());
}

TEST_CASE("[Logging] Loaded events are sent to subscribers after a successful load")
{
    sfz::Synth synth;
    Receiver receiver;
    synth.subscribe("/event/*", receiver.client);

    REQUIRE(synth.loadSfzString(testFile("Logging/loaded.sfz"), R"(
        <region> key=60 sample=*sine
        <region> key=62 sample=*saw
    )"));

    REQUIRE(receiver.messages.size() == 1);
    const auto* loaded = findMessage(receiver, SFIZZ_PATH_EVENT_LOADED);
    REQUIRE(loaded != nullptr);
    REQUIRE(loaded->sig == "si");
    REQUIRE(std::string(loaded->args[0].s).find("loaded.sfz") != std::string::npos);
    REQUIRE(loaded->args[1].i == 2);

    // A failed load sends nothing
    receiver.messages.clear();
    REQUIRE_FALSE(synth.loadSfzString(testFile("Logging/empty.sfz"), ""));
    REQUIRE(receiver.messages.empty());

    // Unsubscribed clients receive nothing
    synth.unsubscribe("/event/*");
    REQUIRE(synth.loadSfzString(testFile("Logging/loaded.sfz"), R"(
        <region> key=60 sample=*sine
    )"));
    REQUIRE(receiver.messages.empty());
}

TEST_CASE("[Logging] Keyswitch events are sent when the current keyswitch changes")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.loadSfzString(testFile("Logging/keyswitch.sfz"), R"(
        <global> sw_lokey=36 sw_hikey=37 sw_default=36
        <region> sw_last=36 key=60 sample=*sine
        <region> sw_last=37 key=60 sample=*saw
    )");

    Receiver receiver;
    synth.subscribe(SFIZZ_PATH_EVENT_KEYSWITCH, receiver.client);

    auto keyswitchEvents = [&receiver]() {
        std::vector<int> notes;
        for (const auto& msg : receiver.messages) {
            if (msg.path == SFIZZ_PATH_EVENT_KEYSWITCH && msg.sig == "i")
                notes.push_back(msg.args[0].i);
        }
        return notes;
    };

    // The default switch is set at load time and is not an event
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    REQUIRE(keyswitchEvents().empty());

    synth.noteOn(10, 37, 100);
    synth.renderBlock(buffer);
    REQUIRE(keyswitchEvents() == std::vector<int> { 37 });
    REQUIRE(receiver.messages.back().delay == 10);

    // Pressing the current keyswitch again does not change it
    synth.noteOn(0, 37, 100);
    synth.renderBlock(buffer);
    REQUIRE(keyswitchEvents() == std::vector<int> { 37 });

    // Notes outside the keyswitch range are not events
    synth.noteOn(0, 61, 100);
    synth.renderBlock(buffer);
    REQUIRE(keyswitchEvents() == std::vector<int> { 37 });

    synth.noteOn(0, 36, 100);
    synth.renderBlock(buffer);
    REQUIRE(keyswitchEvents() == std::vector<int> { 37, 36 });
}

TEST_CASE("[Logging] Region removed events carry the region index")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("Logging/removed.sfz"), R"(
        <region> key=60 sample=*sine
        <region> key=60 sample=*saw
    )");

    Receiver receiver;
    synth.subscribe(SFIZZ_PATH_EVENT_REGION_REMOVED, receiver.client);

    REQUIRE(synth.removeRegion(1));
    REQUIRE(!synth.removeRegion(1));

    sfizz_arg_t args[1];
    sfz::Client sink { nullptr };
    synth.dispatchMessage(sink, 32, "/region0/removed", "T", args);

    REQUIRE(receiver.messages.size() == 2);
    REQUIRE(receiver.messages[0].path == SFIZZ_PATH_EVENT_REGION_REMOVED);
    REQUIRE(receiver.messages[0].sig == "i");
    REQUIRE(receiver.messages[0].args[0].i == 1);
    REQUIRE(receiver.messages[1].args[0].i == 0);
    REQUIRE(receiver.messages[1].delay == 32);
}

TEST_CASE("[Logging] Engine events reach C API clients subscribed to //*")
{
    sfizz_synth_t* synth = sfizz_create_synth();
    std::vector<std::string> paths;
    sfizz_client_t* client = sfizz_create_client(&paths);
    sfizz_set_receive_callback(client, [](void* data, int, const char* path, const char*, const sfizz_arg_t*) {
        static_cast<std::vector<std::string>*>(data)->emplace_back(path);
    });
    sfizz_subscribe(synth, "//*", client);

    REQUIRE(sfizz_load_string(synth, "virtual.sfz", "<region> sample=*sine"));
    REQUIRE(std::find(paths.begin(), paths.end(), SFIZZ_PATH_EVENT_LOADED) != paths.end());

    sfizz_free(synth);
    sfizz_delete_client(client);
}
