// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

/**
 * @file
 * @brief MIDI event transport between the UI thread and the real-time thread.
 */

#pragma once

#include "MidiHelpers.h"
#include "sfizz.hpp"
#include <cstdint>

// A raw MIDI channel message queued by the UI thread and dispatched to the
// synth on the real-time thread at the start of the next audio block.
struct MidiEvent {
    uint8_t status { 0 }; // status byte including channel (0x80..0xEF)
    uint8_t data1 { 0 };
    uint8_t data2 { 0 };
};

// Dispatch a MIDI channel message to the synth. Must be called on the
// real-time thread, with `delay` lower than the block size of the next
// renderBlock() call.
inline void dispatchMidiEvent(sfz::Sfizz& synth, uint8_t status, uint8_t data1, uint8_t data2, int delay)
{
    switch (midi::status(status)) {
    case midi::noteOff:
        synth.noteOff(delay, data1, data2);
        break;
    case midi::noteOn:
        if (data2 == 0)
            synth.noteOff(delay, data1, data2);
        else
            synth.noteOn(delay, data1, data2);
        break;
    case midi::polyphonicPressure:
        synth.polyAftertouch(delay, data1, data2);
        break;
    case midi::controlChange:
        synth.cc(delay, data1, data2);
        break;
    case midi::programChange:
        synth.programChange(delay, data1);
        break;
    case midi::channelPressure:
        synth.channelAftertouch(delay, data1);
        break;
    case midi::pitchBend:
        synth.pitchWheel(delay, midi::buildAndCenterPitch(data1, data2));
        break;
    default:
        break;
    }
}
