// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "Config.h"
#include "Messaging.h"
#include "sfizz.h"
#include <atomic_queue/atomic_queue.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace sfz {

/**
 * @brief The well-known log/trace messages emitted by the synth engine.
 *
 * The text levels (Debug..Error) match the values of sfizz_log_level_t.
 */
enum class LogMessage {
    Debug = 0,
    Info,
    Warning,
    Error,
    VoiceStarted,
    VoiceEnded,
    VoiceStolen,
    VoiceParams,
    Sentinel,
};

/**
 * @brief Opt-in, real-time safe logger.
 *
 * Two channels:
 * - typed events (send, voiceStarted, ...): delivered synchronously to the
 *   subscribed clients on the calling (real-time) thread, with POD arguments
 *   only. Zero-cost when nobody is subscribed.
 * - text messages (log): formatted into a fixed stack buffer, then either
 *   delivered live to subscribed clients or pushed into a lock-free ring
 *   buffer (dropped, and counted, when full) which the host drains from the
 *   control thread with pump().
 *
 * The log calls never allocate, lock, or perform I/O; they are safe to call
 * from the real-time thread. subscribe()/unsubscribe()/pump() must be called
 * from the control thread.
 */
class Logger {
public:
    Logger() noexcept
    {
        for (auto& slot : subscribers_)
            slot.store(nullptr, std::memory_order_relaxed);
    }

    /**
     * @brief Send a typed event to the subscribed clients.
     *
     * The OSC type tag string is deduced from the argument types (see OscTagOf).
     */
    template <class... Args>
    void send(int delay, LogMessage msg, Args&&... values) noexcept
    {
        const char* path = pathOf(msg);
        if (Client* client = subscribers_[indexOf(msg)].load(std::memory_order_relaxed))
            client->receive<OscTagOf<std::decay_t<Args>>::value...>(delay, path, values...);

        if (auto wildcards = std::atomic_load(&wildcards_)) {
            for (const Wildcard& w : *wildcards) {
                if (w.client != nullptr && wildcardMatch(w, path))
                    w.client->receive<OscTagOf<std::decay_t<Args>>::value...>(delay, path, values...);
            }
        }
    }

    /**
     * @brief Send a typed event to the subscribed clients, with no delay.
     */
    template <class... Args>
    void send(LogMessage msg, Args&&... values) noexcept
    {
        send(0, msg, std::forward<Args>(values)...);
    }

    /**
     * @brief Log a formatted text message (level must be one of Debug..Error).
     *
     * The format string and arguments are consumed with a bounded snprintf into
     * a stack buffer; no allocation happens. The message is delivered live to
     * the subscribed clients if any, otherwise buffered in the ring if
     * buffering is enabled.
     */
    template <class... Args>
    void log(int delay, LogMessage level, const char* fmt, Args... args) noexcept
    {
        const unsigned index = indexOf(level);
        const char* path = pathOf(level);
        Client* live = subscribers_[index].load(std::memory_order_relaxed);
        auto wildcards = std::atomic_load(&wildcards_);
        if (live == nullptr && wildcards == nullptr && !bufferingEnabled_.load(std::memory_order_relaxed))
            return;

        char text[config::maxLogTextSize];
        int length;
        if constexpr (sizeof...(Args) == 0)
            length = std::snprintf(text, sizeof(text), "%s", fmt);
        else
            length = std::snprintf(text, sizeof(text), fmt, args...);
        if (length <= 0)
            return;

        if (static_cast<size_t>(length) >= sizeof(text))
            length = static_cast<int>(sizeof(text)) - 1;

        bool delivered = false;
        if (live != nullptr) {
            live->receive<'s'>(delay, path, text);
            delivered = true;
        }
        if (wildcards != nullptr) {
            for (const Wildcard& w : *wildcards) {
                if (w.client != nullptr && wildcardMatch(w, path)) {
                    w.client->receive<'s'>(delay, path, text);
                    delivered = true;
                }
            }
        }
        if (delivered || !bufferingEnabled_.load(std::memory_order_relaxed))
            return;

        LogRecord record;
        record.delay = delay;
        record.level = static_cast<sfizz_log_level_t>(index);
        record.length = static_cast<uint32_t>(length);
        std::memcpy(record.text, text, static_cast<size_t>(length) + 1);
        if (!queue_.try_push(std::move(record)))
            dropped_.fetch_add(1, std::memory_order_relaxed);
    }

    /**
     * @brief Log a formatted text message, with no delay.
     */
    template <class... Args>
    void log(LogMessage level, const char* fmt, Args... args) noexcept
    {
        log(0, level, fmt, args...);
    }

    /// @brief Whether a client is subscribed to the exact path. Control thread only.
    bool subscribed(std::string_view path) const noexcept
    {
        LogMessage msg;
        return messageFromPath(path, msg)
            && subscribers_[indexOf(msg)].load(std::memory_order_relaxed) != nullptr;
    }

    /// @brief Subscribe a client to an exact path, or to an OSC wildcard ("/*" or "//*"). Control thread only.
    void subscribe(std::string_view path, Client& client) noexcept
    {
        LogMessage msg;
        if (messageFromPath(path, msg)) {
            subscribers_[indexOf(msg)].store(&client, std::memory_order_release);
            return;
        }

        std::string_view prefix;
        bool recursive = false;
        if (parseWildcard(path, prefix, recursive)) {
            auto oldList = std::atomic_load(&wildcards_);
            auto newList = std::make_shared<WildcardList>(oldList ? *oldList : WildcardList {});
            newList->push_back(Wildcard { std::string(path), std::string(prefix), recursive, &client });
            std::atomic_store(&wildcards_, std::move(newList));
        }
    }

    /// @brief Unsubscribe from an exact path or an OSC wildcard ("/*" or "//*"). Control thread only.
    void unsubscribe(std::string_view path) noexcept
    {
        LogMessage msg;
        if (messageFromPath(path, msg)) {
            subscribers_[indexOf(msg)].store(nullptr, std::memory_order_release);
            return;
        }

        std::string_view prefix;
        bool recursive = false;
        if (parseWildcard(path, prefix, recursive)) {
            auto oldList = std::atomic_load(&wildcards_);
            if (oldList == nullptr)
                return;

            auto newList = std::make_shared<WildcardList>();
            for (const Wildcard& w : *oldList) {
                if (w.pattern != path)
                    newList->push_back(w);
            }
            if (newList->empty())
                std::atomic_store(&wildcards_, std::shared_ptr<WildcardList> {});
            else
                std::atomic_store(&wildcards_, std::move(newList));
        }
    }

    /// @brief Enable/disable buffering of text log messages. Control thread only.
    void setBufferingEnabled(bool enabled) noexcept
    {
        bufferingEnabled_.store(enabled, std::memory_order_relaxed);
    }

    /// @brief Pump the buffered text log records to a sink. Control thread only.
    int pump(sfizz_log_sink_t* sink, void* data) noexcept
    {
        int count = 0;
        LogRecord record;
        while (sink != nullptr && queue_.try_pop(record)) {
            sfizz_log_record_t out { record.delay, record.level, record.length, record.text };
            sink(data, &out);
            ++count;
        }
        return count;
    }

    /// @brief Number of log records dropped because the buffer was full.
    uint64_t droppedCount() const noexcept
    {
        return dropped_.load(std::memory_order_relaxed);
    }

    static constexpr const char* pathOf(LogMessage msg) noexcept
    {
        switch (msg) {
        case LogMessage::Debug: return SFIZZ_PATH_LOG_DEBUG;
        case LogMessage::Info: return SFIZZ_PATH_LOG_INFO;
        case LogMessage::Warning: return SFIZZ_PATH_LOG_WARNING;
        case LogMessage::Error: return SFIZZ_PATH_LOG_ERROR;
        case LogMessage::VoiceStarted: return SFIZZ_PATH_TRACE_VOICE_STARTED;
        case LogMessage::VoiceEnded: return SFIZZ_PATH_TRACE_VOICE_ENDED;
        case LogMessage::VoiceStolen: return SFIZZ_PATH_TRACE_VOICE_STOLEN;
        case LogMessage::VoiceParams: return SFIZZ_PATH_TRACE_VOICE_PARAMS;
        case LogMessage::Sentinel: break;
        }
        return "";
    }

private:
    struct LogRecord {
        int delay;
        sfizz_log_level_t level;
        uint32_t length;
        char text[config::maxLogTextSize];
    };

    struct Wildcard {
        std::string pattern;
        std::string prefix;
        bool recursive;
        Client* client;
    };

    using LogQueue = atomic_queue::AtomicQueue2<LogRecord, static_cast<unsigned>(config::loggerQueueSize)>;
    using WildcardList = std::vector<Wildcard>;

    static constexpr unsigned indexOf(LogMessage msg) noexcept
    {
        return static_cast<unsigned>(msg);
    }

    static bool messageFromPath(std::string_view path, LogMessage& out) noexcept
    {
        for (unsigned i = 0; i < indexOf(LogMessage::Sentinel); ++i) {
            LogMessage msg = static_cast<LogMessage>(i);
            if (path == pathOf(msg)) {
                out = msg;
                return true;
            }
        }
        return false;
    }

    static bool parseWildcard(std::string_view path, std::string_view& prefix, bool& recursive) noexcept
    {
        if (path.size() >= 3 && path.compare(path.size() - 3, 3, "//*") == 0) {
            prefix = path.substr(0, path.size() - 3);
            recursive = true;
            return true;
        }

        if (path.size() >= 2 && path.compare(path.size() - 2, 2, "/*") == 0) {
            prefix = path.substr(0, path.size() - 2);
            recursive = false;
            return true;
        }

        return false;
    }

    static bool wildcardMatch(const Wildcard& w, std::string_view path) noexcept
    {
        if (path.size() <= w.prefix.size() + 1 || path[w.prefix.size()] != '/')
            return false;

        if (path.substr(0, w.prefix.size()) != w.prefix)
            return false;

        if (w.recursive)
            return true;

        return path.find('/', w.prefix.size() + 1) == std::string_view::npos;
    }

    std::array<std::atomic<Client*>, static_cast<unsigned>(LogMessage::Sentinel)> subscribers_;
    // Copy-on-write list, only accessed through std::atomic_load/std::atomic_store.
    std::shared_ptr<WildcardList> wildcards_;
    LogQueue queue_;
    std::atomic<uint64_t> dropped_ { 0 };
    std::atomic<bool> bufferingEnabled_ { false };
};

} // namespace sfz
