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
#include "SfzFileInfo.h"
#include "SpscRing.h"
#include <unordered_map>

class PianoWidget {
public:
    using EventQueue = SpscRing<MidiEvent, 2048>;

    //! ImGui rendering + input handling. Queues note events into `out`.
    //! `info` describes which keys are playable, `keyswitchNotes` which keys
    //! act as keyswitches (both may be null).
    void draw(EventQueue& out, const SfzFileInfo& info, const bool* keyswitchNotes);

    int baseNote() const noexcept { return baseNote_; }

    //! Total widget width in pixels (fixed key width, fixed range).
    float totalWidth() const noexcept;

    static constexpr float keyWidth = 16.0f;

private:
    void noteOn(EventQueue& out, int note, int velocity);
    void noteOff(EventQueue& out, int note);
    static bool isBlackKey(int note) noexcept;
    static const char* noteName(int note, char* buf, size_t len);

    int baseNote_ = 36; // C2
    int octaves_ = 6; // fixed range, fixed size
    int velocity_ = 100;
    bool sustainPedal_ = false;
    bool sustainKeyHeld_ = false;
    std::unordered_map<int, bool> mouseNotes_;
    std::unordered_map<int, bool> keyboardNotes_;
};
