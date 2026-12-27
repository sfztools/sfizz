// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/Logger.h"
#include "sfizz/LoggerMixin.h"
#include "sfizz/Messaging.h"
#include "sfizz/Config.h"
#include "sfizz/Region.h"
#include "Catch.h"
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
    REQUIRE(receiver.messages[0].sig == "ss");
    REQUIRE(std::string(receiver.messages[0].args[0].s) == "untagged");
    REQUIRE(std::string(receiver.messages[0].args[1].s).empty());
    REQUIRE(receiver.messages[1].sig == "ss");
    REQUIRE(std::string(receiver.messages[1].args[0].s) == "tagged live");
    REQUIRE(std::string(receiver.messages[1].args[1].s) == "filepool");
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
