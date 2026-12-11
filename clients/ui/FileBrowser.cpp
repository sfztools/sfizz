// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "FileBrowser.h"
#include "imgui.h"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace fs = std::filesystem;

void FileBrowser::setCurrentDir(const std::string& dir)
{
    std::error_code ec;
    if (!fs::is_directory(dir, ec))
        return;
    currentDir_ = fs::absolute(dir, ec).lexically_normal().string();
    dirty_ = true;
    selected_.clear();
}

bool FileBrowser::hasExtension(const std::string& name, const std::string& extension)
{
    if (name.size() < extension.size())
        return false;
    std::string tail = name.substr(name.size() - extension.size());
    std::string ext = extension;
    std::transform(tail.begin(), tail.end(), tail.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::transform(ext.begin(), ext.end(), ext.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return tail == ext;
}

void FileBrowser::refresh(const std::string& extension)
{
    entries_.clear();
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(currentDir_, ec)) {
        const std::string name = entry.path().filename().string();
        const bool isDir = entry.is_directory(ec);
        if (!isDir && !showAllFiles_ && !hasExtension(name, extension))
            continue;
        entries_.emplace_back(name, isDir);
    }
    std::sort(entries_.begin(), entries_.end(), [](const auto& a, const auto& b) {
        if (a.second != b.second)
            return a.second > b.second; // directories first

        return a.first < b.first;
    });
    dirty_ = false;
}

bool FileBrowser::draw(const char* id, const std::string& extension, std::string& pickedPath)
{
    if (currentDir_.empty()) {
        std::error_code ec;
        currentDir_ = fs::current_path(ec).string();
        dirty_ = true;
    }

    bool picked = false;

    ImGui::PushID(id);

    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::InputText("##path", pathBuffer_, sizeof(pathBuffer_), ImGuiInputTextFlags_EnterReturnsTrue)) {
        std::string entered = pathBuffer_;
        std::error_code ec;
        if (fs::is_regular_file(entered, ec)) {
            pickedPath = fs::absolute(entered, ec).lexically_normal().string();
            picked = true;
            setCurrentDir(fs::path(pickedPath).parent_path().string());
        } else {
            setCurrentDir(entered);
        }
    }
    if (ImGui::Button("Up")) {
        fs::path parent = fs::path(currentDir_).parent_path();
        if (!parent.empty())
            setCurrentDir(parent.string());
    }
    ImGui::SameLine();
    if (ImGui::Button("Refresh"))
        dirty_ = true;
    ImGui::SameLine();
    if (ImGui::Checkbox("All files", &showAllFiles_))
        dirty_ = true;

    ImGui::TextWrapped("%s", currentDir_.c_str());

    if (dirty_)
        refresh(extension);

    // Cap the list height so the expanded File section stays compact.
    const float listHeight = std::min(ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing(), 240.0f);
    ImGui::BeginChild("##entries", ImVec2(0, std::max(listHeight, 60.0f)), true);
    for (const auto& [name, isDir] : entries_) {
        const std::string label = (isDir ? "[dir] " : "") + name;
        const bool selected = (name == selected_);
        if (ImGui::Selectable(label.c_str(), selected)) {
            selected_ = name;
            if (isDir)
                setCurrentDir((fs::path(currentDir_) / name).string());
        }
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            if (isDir)
                setCurrentDir((fs::path(currentDir_) / name).string());
            else {
                pickedPath = (fs::path(currentDir_) / name).lexically_normal().string();
                picked = true;
            }
        }
    }
    ImGui::EndChild();

    if (!selected_.empty() && ImGui::Button("Load selected")) {
        fs::path full = fs::path(currentDir_) / selected_;
        std::error_code ec;
        if (fs::is_regular_file(full, ec)) {
            pickedPath = full.lexically_normal().string();
            picked = true;
        }
    }

    ImGui::PopID();
    return picked;
}
