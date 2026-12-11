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

void LogView::add(LogLevel level, const std::string& text)
{
    LogEntry entry;
    entry.level = level;
    std::strncpy(entry.text, text.c_str(), sizeof(entry.text) - 1);
    entry.text[sizeof(entry.text) - 1] = '\0';
    entries_.push_back(entry);
    if (entries_.size() > maxEntries)
        entries_.pop_front();
}

void LogView::pushFromRt(LogLevel level, const char* text, size_t length) noexcept
{
    LogEntry entry;
    entry.level = level;
    const size_t count = std::min(length, sizeof(entry.text) - 1);
    std::memcpy(entry.text, text, count);
    entry.text[count] = '\0';
    rtQueue_.push(entry); // dropped if full, never blocks
}

void LogView::drainRt()
{
    LogEntry pending[128];
    size_t count = rtQueue_.pop(pending, 128);
    while (count > 0) {
        for (size_t i = 0; i < count; ++i) {
            entries_.push_back(pending[i]);
            if (entries_.size() > maxEntries)
                entries_.pop_front();
        }
        count = rtQueue_.pop(pending, 128);
    }
}

void LogView::broadcastTrampoline(void* data, int /*delay*/, const char* path, const char* sig, const sfizz_arg_t* /*args*/)
{
    auto* self = static_cast<LogView*>(data);
    if (self == nullptr || path == nullptr)
        return;

    // No formatting on the real-time thread; just concatenate path and sig.
    char text[192];
    size_t length = 0;
    for (const char* p = path; *p != '\0' && length < sizeof(text) - 2; ++p)
        text[length++] = *p;
    if (sig != nullptr && length < sizeof(text) - 2) {
        text[length++] = ' ';
        for (const char* s = sig; *s != '\0' && length < sizeof(text) - 1; ++s)
            text[length++] = *s;
    }
    self->pushFromRt(LogLevel::Debug, text, length);
}

void LogView::drawContents()
{
    if (ImGui::Button("Clear"))
        entries_.clear();
    ImGui::SameLine();
    ImGui::Checkbox("Auto-scroll", &autoscroll_);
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
        ImGui::TextWrapped("%s", entry.text);
        ImGui::PopStyleColor();
    }

    if (autoscroll_)
        ImGui::SetScrollHereY(1.0f);

    ImGui::EndChild();
}
