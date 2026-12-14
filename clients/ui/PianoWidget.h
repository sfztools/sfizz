// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

/**
 * @file
 * @brief Onscreen piano keyboard playable with the mouse or the qwerty keyboard.
 *
 * Key colors: valid (mapped by the loaded SFZ) keys are bright, unmapped keys
 * are shaded, keyswitches are light red, pressed keys are highlighted.
 */

#pragma once

#include "MidiEvent.h"
#include "SpscRing.h"
#include "imgui.h"

class PianoWidget {
public:
    using EventQueue = SpscRing<MidiEvent, 2048>;

    //! ImGui rendering + input handling. Queues note events into `out`.
    //! `playableNotes` tells which keys are mapped by a region (null: all of
    //! them), `keyswitchNotes` which keys act as keyswitches (may be null).
    void draw(EventQueue& out, const bool* playableNotes, const bool* keyswitchNotes);

    int baseNote() const noexcept { return baseNote_; }

    //! Total widget width in pixels (fixed key width, fixed range).
    float totalWidth() const noexcept;

    static constexpr float keyWidth = 16.0f;

private:
    void noteOn(EventQueue& out, int note, int velocity);
    void noteOff(EventQueue& out, int note);
    static bool isBlackKey(int note) noexcept;
    static const char* noteName(int note, char* buf, size_t len);

    //! First displayed note: the shortcut range sits about in the middle.
    int firstDisplayedNote() const noexcept;
    //! Note under `pos` on the keyboard drawn at `origin`, or -1.
    int noteAt(ImVec2 pos, ImVec2 origin, float height) const noexcept;

    static constexpr int numShortcuts = 17; // A..; covers C to E of the next octave
    static constexpr int octaves = 6; // fixed displayed range, fixed size
    static constexpr int shortcutsOffset = 24; // displayed notes left of the shortcut range
    static constexpr int maxBaseNote = 96; // C7: keeps the whole shortcut range displayed

    int baseNote_ = 60; // C4: first note played by the qwerty shortcuts
    int velocity_ = 100;
    bool sustainPedal_ = false;
    bool sustainKeyHeld_ = false;
    int mouseNote_ = -1; // note held by the mouse (glissando moves it)
    int keyboardNotes_[numShortcuts] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
};
