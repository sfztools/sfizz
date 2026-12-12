// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "PianoWidget.h"
#include "imgui.h"
#include <algorithm>
#include <cstdio>

namespace {
// Key colors.
const ImU32 kWhiteValid = IM_COL32(235, 235, 235, 255);
// Fixed geometry: the piano does not stretch with the window.
constexpr float kKeyWidth = PianoWidget::keyWidth;
const ImU32 kWhiteInvalid = IM_COL32(110, 110, 118, 255); // shaded
const ImU32 kBlackValid = IM_COL32(25, 25, 30, 255);
const ImU32 kBlackInvalid = IM_COL32(48, 48, 56, 255); // shaded
const ImU32 kKeyswitch = IM_COL32(255, 150, 150, 255); // light red
const ImU32 kPressed = IM_COL32(90, 160, 250, 255); // accent
const ImU32 kBorder = IM_COL32(60, 60, 60, 255);
const ImU32 kLabel = IM_COL32(120, 120, 120, 255);
} // namespace

bool PianoWidget::isBlackKey(int note) noexcept
{
    switch (note % 12) {
    case 1: case 3: case 6: case 8: case 10:
        return true;
    default:
        return false;
    }
}

const char* PianoWidget::noteName(int note, char* buf, size_t len)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    std::snprintf(buf, len, "%s%d", names[note % 12], note / 12 - 1);
    return buf;
}

void PianoWidget::noteOn(EventQueue& out, int note, int velocity)
{
    note = std::clamp(note, 0, 127);
    MidiEvent event { 0x90, static_cast<uint8_t>(note), static_cast<uint8_t>(std::clamp(velocity, 1, 127)) };
    out.push(event);
}

void PianoWidget::noteOff(EventQueue& out, int note)
{
    note = std::clamp(note, 0, 127);
    MidiEvent event { 0x80, static_cast<uint8_t>(note), 0 };
    out.push(event);
}

float PianoWidget::totalWidth() const noexcept
{
    const int lastNote = std::min(baseNote_ + 12 * octaves_ - 1, 127);
    int whiteCount = 0;
    for (int n = baseNote_; n <= lastNote; ++n) {
        if (!isBlackKey(n))
            ++whiteCount;
    }
    return static_cast<float>(whiteCount) * keyWidth;
}

void PianoWidget::draw(EventQueue& out, const SfzFileInfo& info, const bool* keyswitchNotes)
{
    // --- control row -------------------------------------------------------
    char buf[16];
    ImGui::Text("Base: %s", noteName(baseNote_, buf, sizeof(buf)));
    ImGui::SameLine();
    if (ImGui::Button("Octave -") && baseNote_ >= 12) {
        baseNote_ -= 12;
    }
    ImGui::SameLine();
    if (ImGui::Button("Octave +") && baseNote_ + 12 * octaves_ <= 127) {
        baseNote_ += 12;
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(90.0f);
    ImGui::SliderInt("Velocity", &velocity_, 1, 127);
    ImGui::SameLine();
    if (ImGui::Checkbox("Sustain", &sustainPedal_)) {
        MidiEvent event { 0xB0, 64, static_cast<uint8_t>(sustainPedal_ ? 127 : 0) };
        out.push(event);
    }

    const int firstNote = baseNote_;
    const int lastNote = std::min(baseNote_ + 12 * octaves_ - 1, 127);

    int whiteCount = 0;
    for (int n = firstNote; n <= lastNote; ++n) {
        if (!isBlackKey(n))
            ++whiteCount;
    }
    if (whiteCount == 0)
        whiteCount = 1;

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float whiteWidth = kKeyWidth; // fixed key width: the piano keeps a constant size
    const float height = std::max(avail.y - 4.0f, 40.0f);

    // --- input: qwerty keyboard ---------------------------------------------
    static const struct { ImGuiKey key; int semitone; } keyMap[] = {
        { ImGuiKey_A, 0 }, { ImGuiKey_W, 1 }, { ImGuiKey_S, 2 }, { ImGuiKey_E, 3 },
        { ImGuiKey_D, 4 }, { ImGuiKey_F, 5 }, { ImGuiKey_T, 6 }, { ImGuiKey_G, 7 },
        { ImGuiKey_Y, 8 }, { ImGuiKey_H, 9 }, { ImGuiKey_U, 10 }, { ImGuiKey_J, 11 },
        { ImGuiKey_K, 12 }, { ImGuiKey_O, 13 }, { ImGuiKey_L, 14 }, { ImGuiKey_P, 15 },
        { ImGuiKey_Semicolon, 16 },
    };
    for (const auto& mapped : keyMap) {
        const int note = baseNote_ + mapped.semitone;
        if (note > 127)
            continue;

        if (ImGui::IsKeyPressed(mapped.key, false) && !keyboardNotes_[note]) {
            keyboardNotes_[note] = true;
            noteOn(out, note, velocity_);
        }
        if (ImGui::IsKeyReleased(mapped.key) && keyboardNotes_[note]) {
            keyboardNotes_[note] = false;
            noteOff(out, note);
        }
    }

    if (ImGui::IsKeyPressed(ImGuiKey_Z, false) && baseNote_ >= 12)
        baseNote_ -= 12;
    if (ImGui::IsKeyPressed(ImGuiKey_X, false) && baseNote_ + 12 * octaves_ <= 127)
        baseNote_ += 12;

    const bool spaceHeld = ImGui::IsKeyDown(ImGuiKey_Space);
    if (spaceHeld != sustainKeyHeld_) {
        sustainKeyHeld_ = spaceHeld;
        MidiEvent event { 0xB0, 64, static_cast<uint8_t>(spaceHeld ? 127 : 0) };
        out.push(event);
    }

    // --- widget ------------------------------------------------------------
    const float pianoWidth = whiteCount * whiteWidth;
    ImGui::InvisibleButton("##pianokb", ImVec2(pianoWidth, height));
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 origin = ImGui::GetItemRectMin();
    const ImVec2 mouse = ImGui::GetIO().MousePos;

    ImDrawList* drawList = ImGui::GetWindowDrawList();

    auto keyColor = [&](int note, bool white) -> ImU32 {
        const bool pressed = keyboardNotes_[note] || mouseNotes_[note];
        if (pressed) {
            return kPressed;
        }
        if (keyswitchNotes != nullptr && keyswitchNotes[note]) {
            return kKeyswitch;
        }
        const bool valid = info.isValid(note);
        if (white) {
            return valid ? kWhiteValid : kWhiteInvalid;
        }
        return valid ? kBlackValid : kBlackInvalid;
    };

    // White keys first, then black keys on top.
    int whiteIndex = 0;
    for (int n = firstNote; n <= lastNote; ++n) {
        if (isBlackKey(n))
            continue;
        const float x0 = origin.x + whiteIndex * whiteWidth;
        const ImU32 fill = keyColor(n, true);
        drawList->AddRectFilled(ImVec2(x0, origin.y), ImVec2(x0 + whiteWidth, origin.y + height), fill);
        drawList->AddRect(ImVec2(x0, origin.y), ImVec2(x0 + whiteWidth, origin.y + height), kBorder);
        if (n % 12 == 0) {
            char label[8];
            noteName(n, label, sizeof(label));
            drawList->AddText(ImVec2(x0 + 3.0f, origin.y + height - ImGui::GetTextLineHeight() - 2.0f), kLabel, label);
        }
        ++whiteIndex;
    }

    const float blackWidth = whiteWidth * 0.62f;
    const float blackHeight = height * 0.62f;
    whiteIndex = 0;
    for (int n = firstNote; n <= lastNote; ++n) {
        if (isBlackKey(n)) {
            const float x0 = origin.x + whiteIndex * whiteWidth - blackWidth * 0.5f;
            const ImU32 fill = keyColor(n, false);
            drawList->AddRectFilled(ImVec2(x0, origin.y), ImVec2(x0 + blackWidth, origin.y + blackHeight), fill);
            drawList->AddRect(ImVec2(x0, origin.y), ImVec2(x0 + blackWidth, origin.y + blackHeight), kBorder);
        } else {
            ++whiteIndex;
        }
    }

    // --- input: mouse ------------------------------------------------------
    if (hovered) {
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            // Black keys sit on top of the white key boundaries: test them first.
            int hit = -1;
            whiteIndex = 0;
            for (int n = firstNote; n <= lastNote && hit < 0; ++n) {
                if (isBlackKey(n)) {
                    const float x0 = origin.x + whiteIndex * whiteWidth - blackWidth * 0.5f;
                    if (mouse.x >= x0 && mouse.x <= x0 + blackWidth && mouse.y <= origin.y + blackHeight)
                        hit = n;
                } else {
                    ++whiteIndex;
                }
            }
            if (hit < 0) {
                const int wi = static_cast<int>((mouse.x - origin.x) / whiteWidth);
                if (wi >= 0 && wi < whiteCount) {
                    whiteIndex = 0;
                    for (int n = firstNote; n <= lastNote; ++n) {
                        if (!isBlackKey(n)) {
                            if (whiteIndex == wi)
                                hit = n;

                            ++whiteIndex;
                        }
                    }
                }
            }
            if (hit >= 0 && !mouseNotes_[hit]) {
                mouseNotes_[hit] = true;
                noteOn(out, hit, velocity_);
            }
        }
        if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
            for (auto& [note, pressed] : mouseNotes_) {
                if (pressed) {
                    pressed = false;
                    noteOff(out, note);
                }
            }
        }
    }
}
