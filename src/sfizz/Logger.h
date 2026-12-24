// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "Messaging.h"
#include <array>
#include <atomic>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>
#include <type_traits>
#include <utility>

#if defined(__GNUC__) || defined(__clang__)
#define SFIZZ_PRINTF_FORMAT(fmtIdx, argIdx) __attribute__((format(printf, fmtIdx, argIdx)))
#else
#define SFIZZ_PRINTF_FORMAT(fmtIdx, argIdx)
#endif

namespace sfz {

/**
 * @brief The well-known log/trace/event messages emitted by the synth engine.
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
    VoiceReleased,
    VoiceReleaseCancelled,
    VoiceStolen,
    VoiceParams,
    Loaded,
    Keyswitch,
    RegionRemoved,
    Sentinel,
};

/**
 * @brief Component a text log message comes from, e.g. "filepool".
 *
 * A distinct type rather than a plain string so that a source can never be
 * mistaken for a format string in the log() overloads. The name must have
 * static storage duration (a string literal): only the pointer is kept.
 * A null name means the message is untagged.
 */
struct LogSource {
    const char* name { nullptr };
};

/**
 * @brief Opt-in, real-time safe logger.
 *
 * Two channels:
 * - typed events (send): delivered synchronously to the subscribed clients on
 *   the calling (real-time) thread, with POD arguments only. Checked via a
 *   single atomic bitmask load when nobody is subscribed.
 * - text messages (log): formatted into a fixed stack buffer, then either
 *   delivered live to subscribed clients or pushed into a lock-free ring
 *   buffer (dropped, and counted, when full) which the host drains from the
 *   control thread with pump().
 *
 * The log/send calls never allocate, lock, or perform I/O; they are wait-free
 * and safe to call from the real-time thread. subscribe()/unsubscribe()/pump()
 * and setBufferingEnabled() must be called from the control thread.
 */
class Logger {
public:
    Logger();
    ~Logger();

    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;

    /// @brief Fast lock-free check whether any client is subscribed to @p msg.
    bool hasSubscribers(LogMessage msg) const noexcept
    {
        return (activeMask_.load(std::memory_order_acquire) & (1u << indexOf(msg))) != 0;
    }

    /**
     * @brief Send a typed event to the subscribed clients.
     *
     * The OSC type tag string is deduced from the argument types (see OscTagOf).
     */
    template <class... Args>
    void send(int delay, LogMessage msg, Args&&... values) noexcept
    {
        const unsigned idx = indexOf(msg);
        if ((activeMask_.load(std::memory_order_acquire) & (1u << idx)) == 0)
            return;

        const char* path = pathOf(msg);
        for (const auto& entry : slots_[idx]) {
            if (Client* client = entry.load(std::memory_order_acquire))
                client->receive<OscTagOf<std::decay_t<Args>>::value...>(delay, path, values...);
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
     * @brief Log a literal text message (level must be one of Debug..Error).
     */
    void log(int delay, LogMessage level, const char* text) noexcept
    {
        log(delay, level, LogSource {}, text);
    }

    /**
     * @brief Log a literal text message, with no delay.
     */
    void log(LogMessage level, const char* text) noexcept
    {
        log(0, level, LogSource {}, text);
    }

    /**
     * @brief Log a literal text message tagged with its source component.
     */
    void log(int delay, LogMessage level, LogSource source, const char* text) noexcept;

    /**
     * @brief Log a literal text message tagged with its source component, with no delay.
     */
    void log(LogMessage level, LogSource source, const char* text) noexcept
    {
        log(0, level, source, text);
    }

    /**
     * @brief Log a formatted text message (level must be one of Debug..Error).
     *
     * The format string and arguments are consumed with a bounded vsnprintf into
     * a stack buffer; no allocation happens. The message is delivered live to
     * subscribed clients if any, otherwise buffered in the ring if buffering is
     * enabled.
     */
    template <class Arg, class... Args>
    void log(int delay, LogMessage level, const char* fmt, Arg arg, Args... args) noexcept
    {
        logFormatted(delay, level, LogSource {}, fmt, arg, args...);
    }

    /**
     * @brief Log a formatted text message, with no delay.
     */
    template <class Arg, class... Args>
    void log(LogMessage level, const char* fmt, Arg arg, Args... args) noexcept
    {
        logFormatted(0, level, LogSource {}, fmt, arg, args...);
    }

    /**
     * @brief Log a formatted text message tagged with its source component.
     */
    template <class Arg, class... Args>
    void log(int delay, LogMessage level, LogSource source, const char* fmt, Arg arg, Args... args) noexcept
    {
        logFormatted(delay, level, source, fmt, arg, args...);
    }

    /**
     * @brief Log a formatted text message tagged with its source component, with no delay.
     */
    template <class Arg, class... Args>
    void log(LogMessage level, LogSource source, const char* fmt, Arg arg, Args... args) noexcept
    {
        logFormatted(0, level, source, fmt, arg, args...);
    }

    /**
     * @brief Log a printf-formatted text message directly (untagged if
     * @p source has no name).
     */
    void logFormatted(int delay, LogMessage level, LogSource source, const char* fmt, ...) noexcept SFIZZ_PRINTF_FORMAT(5, 6);

    /// @brief Whether a client is subscribed to @p path (exact path or wildcard). Control thread only.
    bool subscribed(std::string_view path) const noexcept;

    /// @brief Subscribe a client to an exact path, or to an OSC wildcard ("/*" or "//*"). Control thread only.
    void subscribe(std::string_view path, Client& client);

    /// @brief Unsubscribe from an exact path or an OSC wildcard ("/*" or "//*"). Control thread only.
    void unsubscribe(std::string_view path);

    /// @brief Remove all active subscriptions. Control thread only.
    void unsubscribeAll() noexcept;

    /// @brief Enable/disable buffering of text log messages. Control thread only.
    void setBufferingEnabled(bool enabled);

    /// @brief Pump the buffered text log records to a sink. Control thread only.
    int pump(sfizz_log_sink_t* sink, void* data) noexcept;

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
        case LogMessage::VoiceReleased: return SFIZZ_PATH_TRACE_VOICE_RELEASED;
        case LogMessage::VoiceReleaseCancelled: return SFIZZ_PATH_TRACE_VOICE_RELEASE_CANCELLED;
        case LogMessage::VoiceStolen: return SFIZZ_PATH_TRACE_VOICE_STOLEN;
        case LogMessage::VoiceParams: return SFIZZ_PATH_TRACE_VOICE_PARAMS;
        case LogMessage::Loaded: return SFIZZ_PATH_EVENT_LOADED;
        case LogMessage::Keyswitch: return SFIZZ_PATH_EVENT_KEYSWITCH;
        case LogMessage::RegionRemoved: return SFIZZ_PATH_EVENT_REGION_REMOVED;
        case LogMessage::Sentinel: break;
        }
        return "";
    }

private:
    static constexpr unsigned numMessages = static_cast<unsigned>(LogMessage::Sentinel);
    static constexpr size_t maxSubscribersPerMessage = 8;
    static_assert(numMessages <= 32, "The active subscriber mask holds at most 32 messages");

    static constexpr unsigned indexOf(LogMessage msg) noexcept
    {
        return static_cast<unsigned>(msg);
    }

    struct LogRecord;
    struct Queue;
    struct Impl;

    void deliverText(int delay, LogMessage level, LogSource source, LogRecord& record, uint32_t length, bool hasLive, bool buffering) noexcept;
    void syncSlots() noexcept;

    using Slot = std::array<std::atomic<Client*>, maxSubscribersPerMessage>;
    std::array<Slot, numMessages> slots_ {};
    std::atomic<uint32_t> activeMask_ { 0 };
    std::atomic<Queue*> queue_ { nullptr };
    std::atomic<uint64_t> dropped_ { 0 };
    std::atomic<bool> bufferingEnabled_ { false };
    std::unique_ptr<Impl> impl_;
};

} // namespace sfz
