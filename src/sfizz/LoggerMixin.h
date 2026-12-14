// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "Logger.h"
#include <utility>

namespace sfz {

/**
 * @brief Mixin for classes that are fed a Logger (not owned).
 *
 * Provides setLogger() plus null-checked forwarding helpers for the logger's
 * typed events (send) and text messages (log), so call sites in the derived
 * class never have to guard the pointer themselves.
 */
class LoggerMixin {
public:
    /**
     * @brief Set the logger (not owned).
     *
     * @param logger
     */
    void setLogger(Logger* logger) noexcept { logger_ = logger; }

protected:
    LoggerMixin() = default;

    /**
     * @brief Tag the text messages of the derived class with a source name.
     *
     * @param source A string literal naming the component, e.g. "filepool".
     */
    explicit LoggerMixin(const char* source) noexcept
        : source_ { source }
    {
    }

    ~LoggerMixin() = default;

    /**
     * @brief Forward a typed event to the logger, if one is set.
     */
    template <class... Args>
    void send(int delay, LogMessage msg, Args&&... args) const noexcept
    {
        if (logger_ != nullptr)
            logger_->send(delay, msg, std::forward<Args>(args)...);
    }

    /**
     * @brief Forward a typed event to the logger with no delay, if one is set.
     */
    template <class... Args>
    void send(LogMessage msg, Args&&... args) const noexcept
    {
        if (logger_ != nullptr)
            logger_->send(msg, std::forward<Args>(args)...);
    }

    /**
     * @brief Forward a literal text message to the logger, if one is set.
     */
    void log(int delay, LogMessage level, const char* text) const noexcept
    {
        if (logger_ != nullptr)
            logger_->log(delay, level, source_, text);
    }

    /**
     * @brief Forward a literal text message to the logger with no delay, if one is set.
     */
    void log(LogMessage level, const char* text) const noexcept
    {
        if (logger_ != nullptr)
            logger_->log(0, level, source_, text);
    }

    /**
     * @brief Forward a formatted text message to the logger, if one is set.
     */
    template <class Arg, class... Args>
    void log(int delay, LogMessage level, const char* fmt, Arg arg, Args... args) const noexcept
    {
        if (logger_ != nullptr)
            logger_->logFormatted(delay, level, source_, fmt, arg, args...);
    }

    /**
     * @brief Forward a formatted text message to the logger with no delay, if one is set.
     */
    template <class Arg, class... Args>
    void log(LogMessage level, const char* fmt, Arg arg, Args... args) const noexcept
    {
        if (logger_ != nullptr)
            logger_->logFormatted(0, level, source_, fmt, arg, args...);
    }

    Logger* logger_ { nullptr };
    LogSource source_ {};
};

} // namespace sfz
