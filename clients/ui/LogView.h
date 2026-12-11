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

enum class LogLevel : uint8_t {
    Debug,
    Info,
    Warning,
    Error,
};

struct LogEntry {
    LogLevel level;
    char text[192];
};

/**
 * @brief Log storage + ImGui rendering.
 *
 * The UI thread appends formatted entries directly. The real-time thread
 * (e.g. the synth broadcast callback) pushes pre-truncated entries through a
 * lock-free queue that the UI thread drains once per frame.
 */
class LogView {
public:
    static constexpr size_t maxEntries = 5000;

    //! UI thread only. Formats and appends an entry.
    void add(LogLevel level, const std::string& text);

    //! Real-time thread only. Copies at most sizeof(text)-1 bytes, no formatting.
    void pushFromRt(LogLevel level, const char* text, size_t length) noexcept;

    //! UI thread only: move pending RT entries into the visible log.
    void drainRt();

    //! ImGui rendering of the log contents (no window of its own; the caller
    //! provides the surrounding child window). Call once per frame.
    void drawContents();

    //! sfizz_receive_t-compatible trampoline for Sfizz::setBroadcastCallback.
    static void broadcastTrampoline(void* data, int delay, const char* path, const char* sig, const sfizz_arg_t* args);

private:
    SpscRing<LogEntry, 1024> rtQueue_;
    std::deque<LogEntry> entries_;
    char filter_[128] = {};
    bool autoscroll_ = true;
};
