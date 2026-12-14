// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "LogView.h"
#include "imgui.h"
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>

void LogView::add(LogLevel level, const std::string& text, const char* source)
{
    LogEntry entry;
    entry.level = level;
    entry.source = (source != nullptr && source[0] != '\0') ? source : nullptr;
    std::strncpy(entry.text, text.c_str(), sizeof(entry.text) - 1);
    entry.text[sizeof(entry.text) - 1] = '\0';
    entries_.push_back(entry);
    if (entries_.size() > maxEntries)
        entries_.pop_front();
}

void LogView::pushFromRt(LogLevel level, const char* text, size_t length, int region) noexcept
{
    LogEntry entry;
    entry.level = level;
    entry.region = region;
    const size_t count = std::min(length, sizeof(entry.text) - 1);
    std::memcpy(entry.text, text, count);
    entry.text[count] = '\0';
    rtQueue_.push(entry); // dropped if full, never blocks
}

void LogView::drainRt(const std::vector<std::string>& regionSamples)
{
    LogEntry pending[128];
    size_t count = rtQueue_.pop(pending, 128);
    while (count > 0) {
        for (size_t i = 0; i < count; ++i) {
            LogEntry& entry = pending[i];
            const auto region = static_cast<size_t>(entry.region);
            if (entry.region >= 0 && region < regionSamples.size() && !regionSamples[region].empty()) {
                const size_t length = std::strlen(entry.text);
                std::snprintf(entry.text + length, sizeof(entry.text) - length, ": %s", regionSamples[region].c_str());
            }
            entries_.push_back(entry);
            if (entries_.size() > maxEntries)
                entries_.pop_front();
        }
        count = rtQueue_.pop(pending, 128);
    }
}

namespace {
LogLevel levelFromPath(const char* path) noexcept
{
    if (path == nullptr)
        return LogLevel::Debug;

    if (std::strcmp(path, SFIZZ_PATH_LOG_INFO) == 0)
        return LogLevel::Info;

    if (std::strcmp(path, SFIZZ_PATH_LOG_WARNING) == 0)
        return LogLevel::Warning;

    if (std::strcmp(path, SFIZZ_PATH_LOG_ERROR) == 0)
        return LogLevel::Error;

    return LogLevel::Debug;
}
} // namespace

void LogView::logReceiveTrampoline(void* data, int /*delay*/, const char* path, const char* sig, const sfizz_arg_t* args)
{
    auto* self = static_cast<LogView*>(data);
    if (self == nullptr || path == nullptr)
        return;

    // Real-time thread: format into a fixed stack buffer (bounded snprintf,
    // as the engine's own RT logger does), then hand over a pre-truncated copy.
    char text[sizeof(LogEntry::text)];
    LogLevel level = LogLevel::Debug;
    int length = -1;
    int region = -1;

    if (sig != nullptr && args != nullptr) {
        if (std::strcmp(path, SFIZZ_PATH_TRACE_VOICE_STARTED) == 0 && std::strcmp(sig, "iiif") == 0) {
            region = args[1].i;
            length = std::snprintf(text, sizeof(text), "voice %d started (region %d, note %d, velocity %.3f)", args[0].i, args[1].i, args[2].i, args[3].f);
        }
        else if (std::strcmp(path, SFIZZ_PATH_TRACE_VOICE_ENDED) == 0 && std::strcmp(sig, "i") == 0)
            length = std::snprintf(text, sizeof(text), "voice %d ended", args[0].i);
        else if (std::strcmp(path, SFIZZ_PATH_TRACE_VOICE_STOLEN) == 0 && std::strcmp(sig, "i") == 0) {
            level = LogLevel::Warning;
            length = std::snprintf(text, sizeof(text), "voice %d stolen", args[0].i);
        } else if (std::strcmp(path, SFIZZ_PATH_TRACE_VOICE_PARAMS) == 0 && std::strcmp(sig, "ifff") == 0) {
            length = std::snprintf(text, sizeof(text), "voice %d params (gain %.1f dB, ratio %.4f, base %.1f Hz)",
                args[0].i, args[1].f, args[2].f, args[3].f);
        } else if (std::strcmp(sig, "ss") == 0 && args[0].s != nullptr) { // text log: text, source
            level = levelFromPath(path);
            length = std::snprintf(text, sizeof(text), "%s", args[0].s);
        }
    }

    if (length < 0) {
        // Unknown message: just concatenate path and sig.
        size_t count = 0;
        for (const char* p = path; *p != '\0' && count < sizeof(text) - 2; ++p)
            text[count++] = *p;

        if (sig != nullptr && count < sizeof(text) - 2) {
            text[count++] = ' ';
            for (const char* s = sig; *s != '\0' && count < sizeof(text) - 1; ++s)
                text[count++] = *s;
        }
        length = static_cast<int>(count);
    }

    if (length <= 0)
        return;

    if (static_cast<size_t>(length) >= sizeof(text))
        length = static_cast<int>(sizeof(text)) - 1;
    self->pushFromRt(level, text, static_cast<size_t>(length), region);
}

void LogView::logSinkTrampoline(void* data, const sfizz_log_record_t* record)
{
    auto* self = static_cast<LogView*>(data);
    if (self == nullptr || record == nullptr || record->text == nullptr)
        return;

    LogLevel level;
    switch (record->level) {
    case SFIZZ_LOG_DEBUG: level = LogLevel::Debug; break;
    case SFIZZ_LOG_INFO: level = LogLevel::Info; break;
    case SFIZZ_LOG_WARNING: level = LogLevel::Warning; break;
    case SFIZZ_LOG_ERROR:
    default: level = LogLevel::Error; break;
    }
    self->add(level, std::string(record->text, record->length), record->source);
}

void LogView::drawContents()
{
    if (ImGui::Button("Clear"))
        entries_.clear();
    ImGui::SameLine();
    ImGui::Checkbox("Auto-scroll", &autoscroll_);
    ImGui::SameLine();
    ImGui::Checkbox("Voice events", &voiceEvents_);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Log voice start/end/steal/params events (unsubscribed when off: no cost in the engine)");

    ImGui::SameLine();
    ImGui::Checkbox("File pool", &filePoolMessages_);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Show the [filepool] messages (sample loading); hidden, not discarded");

    ImGui::SameLine();
    ImGui::SetNextItemWidth(200.0f);
    ImGui::InputTextWithHint("##filter", "filter...", filter_, sizeof(filter_));
    ImGui::SameLine();
    ImGui::TextDisabled("(%zu entries)", entries_.size());

    ImGui::Separator();

    const bool filtering = filter_[0] != '\0';
    ImGui::BeginChild("logscroll", ImVec2(0, 0), false, ImGuiWindowFlags_HorizontalScrollbar);

    // Draw the most recent entries that pass the filter, wrapped so long lines
    // (e.g. file paths) are fully visible; newest at the bottom.
    constexpr int maxDrawn = 300;
    const LogEntry* visible[maxDrawn];
    int count = 0;
    for (auto it = entries_.rbegin(); it != entries_.rend() && count < maxDrawn; ++it) {
        if (filtering && std::strstr(it->text, filter_) == nullptr)
            continue;

        if (!filePoolMessages_ && it->source != nullptr && std::strcmp(it->source, "filepool") == 0)
            continue;

        visible[count++] = &*it;
    }
    for (int i = count - 1; i >= 0; --i) {
        const LogEntry& entry = *visible[i];
        ImVec4 color;
        switch (entry.level) {
        case LogLevel::Warning: color = ImVec4(0.9f, 0.75f, 0.2f, 1.0f); break;
        case LogLevel::Error: color = ImVec4(0.95f, 0.35f, 0.35f, 1.0f); break;
        case LogLevel::Debug: color = ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled); break;
        case LogLevel::Info:
        default: color = ImGui::GetStyleColorVec4(ImGuiCol_Text); break;
        }
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        if (entry.source != nullptr)
            ImGui::TextWrapped("[%s] %s", entry.source, entry.text);
        else
            ImGui::TextWrapped("%s", entry.text);
        ImGui::PopStyleColor();
    }

    if (autoscroll_)
        ImGui::SetScrollHereY(1.0f);

    ImGui::EndChild();
}
