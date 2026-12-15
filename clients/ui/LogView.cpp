// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "LogView.h"
#include "imgui.h"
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
