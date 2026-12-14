// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

/**
 * @file
 * @brief Thread-safe log feeding an ImGui log view.
 */

#pragma once

#include "SpscRing.h"
#include "sfizz_message.h"
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

enum class LogLevel : uint8_t {
    Debug,
    Info,
    Warning,
    Error,
};

struct LogEntry {
    LogLevel level;
    char text[256];
    int region = -1; //!< voice started events: region index, to append its sample on the UI thread
    const char* source = nullptr; //!< emitting engine component (static storage), null if untagged
};

/**
 * @brief Log storage + ImGui rendering.
 *
 * The UI thread appends formatted entries directly. The real-time thread
 * (a client subscribed to the synth log/trace paths) pushes pre-truncated
 * entries through a lock-free queue that the UI thread drains once per frame;
 * buffered text log records are pumped from the UI thread via pumpLog().
 */
class LogView {
public:
    static constexpr size_t maxEntries = 5000;

    //! UI thread only. Formats and appends an entry; `source` must have static
    //! storage (an engine log source name).
    void add(LogLevel level, const std::string& text, const char* source = nullptr);

    //! Real-time thread only. Copies at most sizeof(text)-1 bytes, no formatting.
    void pushFromRt(LogLevel level, const char* text, size_t length, int region = -1) noexcept;

    //! UI thread only: move pending RT entries into the visible log, appending
    //! the sample name of the region of voice started events when known.
    void drainRt(const std::vector<std::string>& regionSamples);

    //! Whether the voice events checkbox is ticked: the owner (un)subscribes accordingly.
    bool voiceEvents() const noexcept { return voiceEvents_; }

    //! ImGui rendering of the log contents (no window of its own; the caller
    //! provides the surrounding child window). Call once per frame.
    void drawContents();

    //! sfizz_receive_t-compatible trampoline for a client subscribed to log/trace
    //! paths via Sfizz::subscribe. Real-time thread only: formats the known
    //! events into a stack buffer, then pushes through the lock-free queue.
    static void logReceiveTrampoline(void* data, int delay, const char* path, const char* sig, const sfizz_arg_t* args);

    //! sfizz_log_sink_t-compatible trampoline for Sfizz::pumpLog.
    //! UI/control thread only.
    static void logSinkTrampoline(void* data, const sfizz_log_record_t* record);

private:
    SpscRing<LogEntry, 1024> rtQueue_;
    std::deque<LogEntry> entries_;
    char filter_[128] = {};
    bool autoscroll_ = true;
    bool voiceEvents_ = true;
    bool filePoolMessages_ = true;
};
