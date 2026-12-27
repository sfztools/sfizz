// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

/**
 * @file
 * @brief Log feeding an ImGui log view.
 */

#pragma once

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
    const char* source = nullptr; //!< emitting engine component (static storage), null if untagged
};

/**
 * @brief Log storage + ImGui rendering.
 *
 * UI thread only: entries are appended directly, or pumped from the text log
 * records buffered by the engine.
 */
class LogView {
public:
    static constexpr size_t maxEntries = 5000;

    //! UI thread only. Formats and appends an entry; `source` must have static
    //! storage (an engine log source name).
    void add(LogLevel level, const std::string& text, const char* source = nullptr);

    //! ImGui rendering of the log contents (no window of its own; the caller
    //! provides the surrounding child window). Call once per frame.
    void drawContents();

    //! sfizz_log_sink_t-compatible trampoline for sfizz_pump_log().
    //! UI/control thread only.
    static void logSinkTrampoline(void* data, const sfizz_log_record_t* record);

private:
    std::deque<LogEntry> entries_;
    char filter_[128] = {};
    bool autoscroll_ = true;
    bool filePoolMessages_ = true;
};
