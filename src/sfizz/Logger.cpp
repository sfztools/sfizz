// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Logger.h"
#include "Config.h"
#include <atomic_queue/atomic_queue.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace sfz {

struct Logger::LogRecord {
    int delay;
    sfizz_log_level_t level;
    const char* source; // static storage, or null when untagged
    uint32_t length;
    char text[config::maxLogTextSize];
};

struct Logger::Queue {
    atomic_queue::AtomicQueue2<LogRecord, static_cast<unsigned>(config::loggerQueueSize)> ring;
};

namespace {

struct Subscription {
    std::string pattern;
    std::string prefix;
    bool isWildcard { false };
    bool recursive { false };
    Client* client { nullptr };
};

bool messageFromPath(std::string_view path, LogMessage& out) noexcept
{
    constexpr unsigned count = static_cast<unsigned>(LogMessage::Sentinel);
    for (unsigned i = 0; i < count; ++i) {
        const LogMessage msg = static_cast<LogMessage>(i);
        if (path == Logger::pathOf(msg)) {
            out = msg;
            return true;
        }
    }
    return false;
}

bool parseWildcard(std::string_view path, std::string_view& prefix, bool& recursive) noexcept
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

bool subscriptionMatchesPath(const Subscription& sub, std::string_view path) noexcept
{
    if (!sub.isWildcard)
        return path == sub.pattern;

    if (path.size() <= sub.prefix.size() + 1 || path[sub.prefix.size()] != '/')
        return false;

    if (path.substr(0, sub.prefix.size()) != sub.prefix)
        return false;

    if (sub.recursive)
        return true;

    return path.find('/', sub.prefix.size() + 1) == std::string_view::npos;
}

} // namespace

struct Logger::Impl {
    std::vector<Subscription> subscriptions;
    std::unique_ptr<Queue> ownedQueue;
};

Logger::Logger()
    : impl_(std::make_unique<Impl>())
{
    for (auto& slot : slots_) {
        for (auto& entry : slot)
            entry.store(nullptr, std::memory_order_relaxed);
    }
}

Logger::~Logger() = default;

void Logger::log(int delay, LogMessage level, LogSource source, const char* text) noexcept
{
    const unsigned index = indexOf(level);
    if (index > static_cast<unsigned>(SFIZZ_LOG_ERROR) || text == nullptr)
        return;

    const bool hasLive = hasSubscribers(level);
    const bool buffering = bufferingEnabled_.load(std::memory_order_acquire);
    if (!hasLive && !buffering)
        return;

    LogRecord record;
    size_t length = std::strlen(text);
    if (length >= sizeof(record.text))
        length = sizeof(record.text) - 1;

    std::memcpy(record.text, text, length);
    record.text[length] = '\0';
    deliverText(delay, level, source, record, static_cast<uint32_t>(length), hasLive, buffering);
}

void Logger::logFormatted(int delay, LogMessage level, LogSource source, const char* fmt, ...) noexcept
{
    const unsigned index = indexOf(level);
    if (index > static_cast<unsigned>(SFIZZ_LOG_ERROR) || fmt == nullptr)
        return;

    const bool hasLive = hasSubscribers(level);
    const bool buffering = bufferingEnabled_.load(std::memory_order_acquire);
    if (!hasLive && !buffering)
        return;

    LogRecord record;
    std::va_list args;
    va_start(args, fmt);
    int length = std::vsnprintf(record.text, sizeof(record.text), fmt, args);
    va_end(args);
    if (length <= 0)
        return;

    if (static_cast<size_t>(length) >= sizeof(record.text))
        length = static_cast<int>(sizeof(record.text)) - 1;

    deliverText(delay, level, source, record, static_cast<uint32_t>(length), hasLive, buffering);
}

void Logger::deliverText(int delay, LogMessage level, LogSource source, LogRecord& record, uint32_t length, bool hasLive, bool buffering) noexcept
{
    if (length == 0)
        return;

    const unsigned index = indexOf(level);
    bool delivered = false;
    if (hasLive) {
        const char* path = pathOf(level);
        for (const auto& entry : slots_[index]) {
            if (Client* client = entry.load(std::memory_order_acquire)) {
                // Fixed "ss" signature: an untagged message has an empty source.
                client->receive<'s', 's'>(delay, path, record.text, source.name != nullptr ? source.name : "");
                delivered = true;
            }
        }
    }
    if (delivered || !buffering)
        return;

    Queue* q = queue_.load(std::memory_order_acquire);
    if (q == nullptr)
        return;

    record.delay = delay;
    record.level = static_cast<sfizz_log_level_t>(index);
    record.source = source.name;
    record.length = length;
    if (!q->ring.try_push(record))
        dropped_.fetch_add(1, std::memory_order_relaxed);
}

bool Logger::subscribed(std::string_view path) const noexcept
{
    LogMessage msg;
    if (messageFromPath(path, msg))
        return hasSubscribers(msg);

    std::string_view prefix;
    bool recursive = false;
    if (!parseWildcard(path, prefix, recursive))
        return false;

    for (const auto& sub : impl_->subscriptions) {
        if (sub.pattern == path)
            return true;
    }
    return false;
}

void Logger::subscribe(std::string_view path, Client& client)
{
    LogMessage msg;
    if (messageFromPath(path, msg)) {
        for (auto& sub : impl_->subscriptions) {
            if (!sub.isWildcard && sub.pattern == path) {
                sub.client = &client;
                syncSlots();
                return;
            }
        }
        impl_->subscriptions.push_back(Subscription { std::string(path), {}, false, false, &client });
        syncSlots();
        return;
    }

    std::string_view prefix;
    bool recursive = false;
    if (!parseWildcard(path, prefix, recursive))
        return;

    for (const auto& sub : impl_->subscriptions) {
        if (sub.isWildcard && sub.pattern == path && sub.client == &client)
            return;
    }
    impl_->subscriptions.push_back(Subscription { std::string(path), std::string(prefix), true, recursive, &client });
    syncSlots();
}

void Logger::unsubscribe(std::string_view path)
{
    auto& subs = impl_->subscriptions;
    const auto newEnd = std::remove_if(subs.begin(), subs.end(),
        [path](const Subscription& sub) { return sub.pattern == path; });
    if (newEnd == subs.end())
        return;

    subs.erase(newEnd, subs.end());
    syncSlots();
}

void Logger::unsubscribeAll() noexcept
{
    impl_->subscriptions.clear();
    syncSlots();
}

void Logger::syncSlots() noexcept
{
    uint32_t newMask = 0;

    for (unsigned i = 0; i < numMessages; ++i) {
        const std::string_view path = pathOf(static_cast<LogMessage>(i));
        std::array<Client*, maxSubscribersPerMessage> desired {};
        size_t desiredCount = 0;

        for (const auto& sub : impl_->subscriptions) {
            if (sub.client == nullptr || !subscriptionMatchesPath(sub, path))
                continue;

            const bool alreadyAdded = std::find(desired.begin(), desired.begin() + desiredCount, sub.client)
                != desired.begin() + desiredCount;
            if (!alreadyAdded && desiredCount < maxSubscribersPerMessage)
                desired[desiredCount++] = sub.client;
        }

        auto& slot = slots_[i];

        // Clear removed subscribers in place without shifting surviving entries.
        for (auto& entry : slot) {
            Client* existing = entry.load(std::memory_order_relaxed);
            if (existing != nullptr
                && std::find(desired.begin(), desired.begin() + desiredCount, existing) == desired.begin() + desiredCount) {
                entry.store(nullptr, std::memory_order_release);
            }
        }

        // Insert newly added subscribers into free slots.
        for (size_t d = 0; d < desiredCount; ++d) {
            Client* target = desired[d];
            bool present = false;
            for (const auto& entry : slot) {
                if (entry.load(std::memory_order_relaxed) == target) {
                    present = true;
                    break;
                }
            }
            if (present)
                continue;

            for (auto& entry : slot) {
                if (entry.load(std::memory_order_relaxed) == nullptr) {
                    entry.store(target, std::memory_order_release);
                    break;
                }
            }
        }

        if (desiredCount > 0)
            newMask |= (1u << i);
    }

    activeMask_.store(newMask, std::memory_order_release);
}

void Logger::setBufferingEnabled(bool enabled)
{
    if (enabled && impl_->ownedQueue == nullptr) {
        impl_->ownedQueue = std::make_unique<Queue>();
        queue_.store(impl_->ownedQueue.get(), std::memory_order_release);
    }
    bufferingEnabled_.store(enabled, std::memory_order_release);
}

int Logger::pump(sfizz_log_sink_t* sink, void* data) noexcept
{
    Queue* q = queue_.load(std::memory_order_acquire);
    if (sink == nullptr || q == nullptr)
        return 0;

    int count = 0;
    LogRecord record;
    while (q->ring.try_pop(record)) {
        sfizz_log_record_t out { record.delay, record.level, record.length, record.text, record.source };
        sink(data, &out);
        ++count;
    }
    return count;
}

} // namespace sfz
