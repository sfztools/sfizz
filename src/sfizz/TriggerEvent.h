// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <absl/types/optional.h>

#include <cstdint>

namespace sfz
{
// The values are sent in SFIZZ_PATH_TRACE_VOICE_STARTED: do not change them
enum class TriggerEventType { NoteOn = 0, NoteOff = 1, CC = 2 };

/**
 * @brief Encapsulate a midi event with normalized values
 *
 */
struct TriggerEvent
{
    TriggerEventType type;
    // The note, which identifies it for the other events, or the CC
    int number;
    float value;
    // The key that selects the regions. It only differs from the number for a
    // note started with its own pitch.
    int key { number };
    // The pitch in fractional MIDI keys, for the notes which have their own
    absl::optional<float> pitch {};

    // For a note-on: its serial number, so that a note-off can release the oldest note of the key
    uint64_t noteOnId { 0 };

    // The note whose per-note controllers apply, or -1
    int perNoteNumber() const noexcept { return type == TriggerEventType::CC ? -1 : number; }
};

}
