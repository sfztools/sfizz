// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <ostream>
#include <string>
#include <vector>

// The extended controllers, whose values are the ones of each note, on the
// opcodes that a voice reads at its start

namespace {

struct Start {
    int delay;
    int offset;
    bool operator==(const Start& other) const { return delay == other.delay && offset == other.offset; }
};

std::ostream& operator<<(std::ostream& os, const Start& start)
{
    return os << "delay " << start.delay << " offset " << start.offset;
}

/// How the voices start, in their order
std::vector<Start> starts(api::Synth& synth)
{
    std::vector<Start> starts;
    for (int slot : synth.voiceSlots()) {
        const std::string voice = "/voice" + std::to_string(slot);
        starts.push_back({ synth.read<int32_t>(voice + "/remaining_delay"), synth.read<int32_t>(voice + "/source_position") });
    }

    return starts;
}

using Starts = std::vector<Start>;

} // namespace

TEST_CASE("[CC] Extended CCs on offset and delay", "[cc][extended]") // #854
{
    api::Synth synth;
    synth.addConstantSample("sample.wav", 1.0f);

    SECTION("CC131 - Note on velocity")
    {
        synth.load(R"(
            <region> key=60 delay_cc131=1 sample=sample.wav
            <region> key=61 offset_cc131=100 sample=sample.wav
        )");
        synth.hdNoteOn(0, 60, 0.0f);
        synth.hdNoteOn(0, 60, 0.5f);
        synth.hdNoteOn(0, 61, 0.0f);
        synth.hdNoteOn(0, 61, 0.5f);
        REQUIRE( starts(synth) == Starts { { 0, 0 }, { 24000, 0 }, { 0, 0 }, { 0, 50 } } );
    }

    SECTION("CC132 - Note off velocity")
    {
        synth.load(R"(
            <region> key=60 delay_cc132=1 sample=sample.wav trigger=release
            <region> key=61 offset_cc132=100 sample=sample.wav trigger=release
            <region> sample=*silence
        )");
        std::vector<Start> releases;
        int delay = 0;
        for (int key : { 60, 61 }) {
            for (float velocity : { 0.0f, 0.5f }) {
                synth.allSoundOff();
                synth.hdNoteOn(delay, key, 1.0f);
                synth.hdNoteOff(delay + 1, key, velocity);
                releases.push_back(starts(synth).at(1));
                delay += 2;
            }
        }
        // The delays start from the note offs, at 1, 3, 5 and 7
        REQUIRE( releases == Starts { { 1, 0 }, { 24003, 0 }, { 5, 0 }, { 7, 50 } } );
    }

    SECTION("CC133 - Note number")
    {
        synth.load("<region> delay_cc133=1 offset_cc133=100 sample=sample.wav");
        synth.hdNoteOn(0, 0, 1.0f);
        synth.hdNoteOn(0, 127, 1.0f);
        REQUIRE( starts(synth) == Starts { { 0, 0 }, { 48000, 100 } } );
    }

    SECTION("CC134 - Note gate")
    {
        synth.load("<region> delay_cc134=1 offset_cc134=100 sample=sample.wav");
        synth.hdNoteOn(0, 60, 1.0f);
        synth.hdNoteOn(0, 127, 1.0f);
        REQUIRE( starts(synth) == Starts { { 0, 0 }, { 48000, 100 } } );

        // The second note is released before its start, so it never plays
        synth.hdNoteOff(1, 60, 1.0f);
        synth.hdNoteOff(1, 127, 1.0f);
        synth.hdNoteOn(2, 60, 1.0f);
        synth.hdNoteOn(2, 127, 1.0f);
        REQUIRE( starts(synth) == Starts { { 0, 0 }, { 2, 0 }, { 48002, 100 } } );
    }

    SECTION("CC137 - Alternate")
    {
        synth.load("<region> delay_cc137=1 offset_cc137=100 sample=sample.wav");
        for (int key : { 60, 127, 54, 12 })
            synth.hdNoteOn(0, key, 1.0f);

        REQUIRE( starts(synth) == Starts { { 48000, 100 }, { 0, 0 }, { 48000, 100 }, { 0, 0 } } );
    }

    SECTION("CC140 - Keydelta")
    {
        synth.load("<region> delay=2 offset=200 delay_cc140=1 offset_cc140=100 sample=sample.wav");
        for (int key : { 60, 61, 59 })
            synth.hdNoteOn(0, key, 1.0f);

        REQUIRE( starts(synth) == Starts { { 96000, 200 }, { 144000, 300 }, { 0, 0 } } );
    }

    SECTION("CC141 - Absolute Keydelta")
    {
        synth.load("<region> delay=2 offset=200 delay_cc141=1 offset_cc141=100 sample=sample.wav");
        for (int key : { 60, 61, 59 })
            synth.hdNoteOn(0, key, 1.0f);

        REQUIRE( starts(synth) == Starts { { 96000, 200 }, { 144000, 300 }, { 192000, 400 } } );
    }
}
