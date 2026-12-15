// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "PianoWidget.h"
#include "imgui.h"
#include <algorithm>
#include <cmath>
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
const ImU32 kShortcutLabel = IM_COL32(40, 40, 48, 255);
const ImU32 kShortcutLabelOnBlack = IM_COL32(210, 210, 215, 255);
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

namespace {
// qwerty shortcuts, by semitone from the base note.
struct Shortcut {
    ImGuiKey key;
    const char* label;
};
const Shortcut kShortcuts[] = {
    { ImGuiKey_A, "A" }, { ImGuiKey_W, "W" }, { ImGuiKey_S, "S" }, { ImGuiKey_E, "E" },
    { ImGuiKey_D, "D" }, { ImGuiKey_F, "F" }, { ImGuiKey_T, "T" }, { ImGuiKey_G, "G" },
    { ImGuiKey_Y, "Y" }, { ImGuiKey_H, "H" }, { ImGuiKey_U, "U" }, { ImGuiKey_J, "J" },
    { ImGuiKey_K, "K" }, { ImGuiKey_O, "O" }, { ImGuiKey_L, "L" }, { ImGuiKey_P, "P" },
    { ImGuiKey_Semicolon, ";" },
};
constexpr float kBlackWidthRatio = 0.62f;
constexpr float kBlackHeightRatio = 0.62f;
} // namespace

int PianoWidget::firstDisplayedNote() const noexcept
{
    // Always start on a C, and keep the fixed range within MIDI notes.
    const int lastStart = (127 - 12 * octaves + 1) / 12 * 12;
    return std::clamp((baseNote_ - shortcutsOffset) / 12 * 12, 0, lastStart);
}

float PianoWidget::totalWidth() const noexcept
{
    return static_cast<float>(7 * octaves) * keyWidth; // 7 white keys per octave
}

int PianoWidget::noteAt(ImVec2 pos, ImVec2 origin, float height) const noexcept
{
    const float x = pos.x - origin.x;
    const float y = pos.y - origin.y;
    if (x < 0.0f || x >= totalWidth() || y < 0.0f || y >= height)
        return -1;

    const int firstNote = firstDisplayedNote();
    const int lastNote = firstNote + 12 * octaves - 1;
    // Black keys sit on top of the white key boundaries: test them first.
    const float blackWidth = keyWidth * kBlackWidthRatio;
    if (y < height * kBlackHeightRatio) {
        int whiteIndex = 0;
        for (int n = firstNote; n <= lastNote; ++n) {
            if (!isBlackKey(n)) {
                ++whiteIndex;
                continue;
            }
            const float x0 = whiteIndex * keyWidth - blackWidth * 0.5f;
            if (x >= x0 && x < x0 + blackWidth)
                return n;
        }
    }

    const int wi = static_cast<int>(x / keyWidth);
    int whiteIndex = 0;
    for (int n = firstNote; n <= lastNote; ++n) {
        if (isBlackKey(n))
            continue;

        if (whiteIndex++ == wi)
            return n;
    }
    return -1;
}

void PianoWidget::draw(EventQueue& out, const bool* playableNotes, const bool* keyswitchNotes)
{
    // --- control row -------------------------------------------------------
    char buf[16];
    ImGui::Text("Keys from: %s", noteName(baseNote_, buf, sizeof(buf)));
    ImGui::SameLine();
    const bool octaveDown = ImGui::Button("Octave -") || ImGui::IsKeyPressed(ImGuiKey_Z, false);
    ImGui::SameLine();
    const bool octaveUp = ImGui::Button("Octave +") || ImGui::IsKeyPressed(ImGuiKey_X, false);
    if (octaveDown && baseNote_ >= 12)
        baseNote_ -= 12;

    if (octaveUp && baseNote_ + 12 <= maxBaseNote)
        baseNote_ += 12;

    ImGui::SameLine();
    ImGui::SetNextItemWidth(90.0f);
    ImGui::SliderInt("Velocity", &velocity_, 1, 127);
    ImGui::SameLine();
    if (ImGui::Checkbox("Sustain", &sustainPedal_)) {
        MidiEvent event { 0xB0, 64, static_cast<uint8_t>(sustainPedal_ ? 127 : 0) };
        out.push(event);
    }

    // --- input: qwerty keyboard ---------------------------------------------
    // Each key remembers the note it started, so changing octave while a key
    // is held still releases the right note.
    for (int i = 0; i < numShortcuts; ++i) {
        if (ImGui::IsKeyPressed(kShortcuts[i].key, false) && keyboardNotes_[i] < 0) {
            keyboardNotes_[i] = baseNote_ + i;
            noteOn(out, keyboardNotes_[i], velocity_);
        }
        if (ImGui::IsKeyReleased(kShortcuts[i].key) && keyboardNotes_[i] >= 0) {
            noteOff(out, keyboardNotes_[i]);
            keyboardNotes_[i] = -1;
        }
    }

    const bool spaceHeld = ImGui::IsKeyDown(ImGuiKey_Space);
    if (spaceHeld != sustainKeyHeld_) {
        sustainKeyHeld_ = spaceHeld;
        MidiEvent event { 0xB0, 64, static_cast<uint8_t>(spaceHeld ? 127 : 0) };
        out.push(event);
    }

    // --- widget ------------------------------------------------------------
    const int firstNote = firstDisplayedNote();
    const int lastNote = firstNote + 12 * octaves - 1;
    const float height = std::max(ImGui::GetContentRegionAvail().y - 4.0f, 40.0f);
    ImGui::InvisibleButton("##pianokb", ImVec2(totalWidth(), height));
    const ImVec2 origin = ImGui::GetItemRectMin();

    // --- input: mouse (glissando: the held note follows the pointer) --------
    // The invisible button stays active while the left button is held, even
    // once the pointer leaves the keyboard.
    const int target = ImGui::IsItemActive() ? noteAt(ImGui::GetIO().MousePos, origin, height) : -1;
    if (target != mouseNote_) {
        if (mouseNote_ >= 0)
            noteOff(out, mouseNote_);

        if (target >= 0)
            noteOn(out, target, velocity_);

        mouseNote_ = target;
    }

    auto isPressed = [&](int note) {
        if (note == mouseNote_)
            return true;

        for (int held : keyboardNotes_) {
            if (held == note)
                return true;
        }
        return false;
    };
    auto keyColor = [&](int note, bool white) -> ImU32 {
        if (isPressed(note))
            return kPressed;

        if (keyswitchNotes != nullptr && keyswitchNotes[note])
            return kKeyswitch;

        const bool valid = playableNotes == nullptr || playableNotes[note];
        if (white)
            return valid ? kWhiteValid : kWhiteInvalid;

        return valid ? kBlackValid : kBlackInvalid;
    };
    // Shortcut letter of `note`, or null.
    auto shortcutLabel = [&](int note) -> const char* {
        const int index = note - baseNote_;
        return (index >= 0 && index < numShortcuts) ? kShortcuts[index].label : nullptr;
    };
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const float lineHeight = ImGui::GetTextLineHeight();
    // Center the visible part of the glyph rather than its advance, which
    // includes side spacing. ImGui truncates text positions to whole pixels:
    // round here to avoid a bias to the left.
    ImFontBaked* font = ImGui::GetFontBaked();
    auto centeredChar = [&](float x0, float width, float y, ImU32 color, char c) {
        const ImFontGlyph* glyph = font->FindGlyph(static_cast<ImWchar>(c));
        const float x = x0 + (width - glyph->X0 - glyph->X1) * 0.5f;
        drawList->AddText(ImVec2(std::floor(x + 0.5f), y), color, &c, &c + 1);
    };

    // White keys first, then black keys on top. Labels: the octave number at
    // the top of C keys, the qwerty shortcut at the bottom of each key.
    const float blackWidth = keyWidth * kBlackWidthRatio;
    const float blackHeight = height * kBlackHeightRatio;
    int whiteIndex = 0;
    for (int n = firstNote; n <= lastNote; ++n) {
        if (isBlackKey(n))
            continue;

        const float x0 = origin.x + whiteIndex * keyWidth;
        drawList->AddRectFilled(ImVec2(x0, origin.y), ImVec2(x0 + keyWidth, origin.y + height), keyColor(n, true));
        drawList->AddRect(ImVec2(x0, origin.y), ImVec2(x0 + keyWidth, origin.y + height), kBorder);
        // The C# key covers the right of the C key there: center the number in
        // what remains visible. The displayed range starts at C0 or above.
        if (n % 12 == 0) {
            const int octave = n / 12 - 1;
            if (octave >= 0)
                centeredChar(x0, keyWidth - blackWidth * 0.5f, origin.y + 2.0f, kLabel, static_cast<char>('0' + octave));
        }
        if (const char* shortcut = shortcutLabel(n))
            centeredChar(x0, keyWidth, origin.y + height - lineHeight - 2.0f, kShortcutLabel, shortcut[0]);

        ++whiteIndex;
    }

    whiteIndex = 0;
    for (int n = firstNote; n <= lastNote; ++n) {
        if (!isBlackKey(n)) {
            ++whiteIndex;
            continue;
        }
        const float x0 = origin.x + whiteIndex * keyWidth - blackWidth * 0.5f;
        drawList->AddRectFilled(ImVec2(x0, origin.y), ImVec2(x0 + blackWidth, origin.y + blackHeight), keyColor(n, false));
        drawList->AddRect(ImVec2(x0, origin.y), ImVec2(x0 + blackWidth, origin.y + blackHeight), kBorder);
        if (const char* shortcut = shortcutLabel(n))
            centeredChar(x0, blackWidth, origin.y + blackHeight - lineHeight - 2.0f, kShortcutLabelOnBlack, shortcut[0]);
    }
}
