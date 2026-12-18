// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

/**
 * @brief This file holds some of the specific MidiState tests. Some tests on the
 * effects of the midi state are also available in e.g. RegionValueComputationT.cpp
 * and SynthT.cpp.
 */

#include "sfizz/MidiState.h"
#include "sfizz/ModifierHelpers.h"
#include "sfizz/Synth.h"
#include "sfizz/SfzHelpers.h"
#include "Catch.h"
#include "absl/strings/string_view.h"
#include "TestHelpers.h"
using namespace Catch::literals;
using namespace sfz::literals;

TEST_CASE("[MidiState] Initial values")
{
    sfz::MidiState state;
    for (unsigned cc = 0; cc < sfz::config::numCCs; cc++)
        REQUIRE(state.getCCValue(cc) == 0_norm);
    REQUIRE( state.getPitchBend() == 0 );
}

TEST_CASE("[MidiState] Set and get CCs")
{
    sfz::MidiState state;
    state.ccEvent(0, 24, 23_norm);
    state.ccEvent(0, 123, 124_norm);
    REQUIRE(state.getCCValue(24) == 23_norm);
    REQUIRE(state.getCCValue(123) == 124_norm);
}

TEST_CASE("[MidiState] Set and get pitch bends")
{
    sfz::MidiState state;
    state.pitchBendEvent(0, 0.5f);
    REQUIRE(state.getPitchBend() == 0.5f);
    state.pitchBendEvent(0, 0.0f);
    REQUIRE(state.getPitchBend() == 0.0f);
}

TEST_CASE("[MidiState] Resetting things")
{
    sfz::MidiState state;
    state.pitchBendEvent(0, 0.7f);
    state.noteOnEvent(0, 64, 24_norm);
    state.ccEvent(0, 123, 124_norm);
    state.channelAftertouchEvent(0, 56_norm);
    state.polyAftertouchEvent(0, 64, 43_norm);
    state.advanceTime(1024);

    // Only reset note stuff
    state.resetNoteStates();
    REQUIRE(state.getNoteVelocity(64) == 0_norm);
    REQUIRE(state.getNoteDuration(64) == 0_norm);
    REQUIRE(state.getActiveNotes() == 0);

    // Extended CCs too
    REQUIRE(state.getCCValue(131) == 0.0f);
    REQUIRE(state.getCCValue(132) == 0.0f);
    REQUIRE(state.getCCValue(133) == 0.0f);
    REQUIRE(state.getCCValue(134) == 0.0f);
    REQUIRE(state.getCCValue(135) == 0.0f);
    REQUIRE(state.getCCValue(136) == 0.0f);
    REQUIRE(state.getCCValue(137) == 0.0f);

    // State isn't reset
    REQUIRE(state.getPitchBend() != 0.0f);
    REQUIRE(state.getCCValue(123) != 0_norm);
    REQUIRE(state.getChannelAftertouch() != 0_norm);
    REQUIRE(state.getPolyAftertouch(64) != 0_norm);

    state.resetEventStates(); // But now it is
    REQUIRE(state.getPitchBend() == 0.0f);
    REQUIRE(state.getCCValue(123) == 0_norm);
    REQUIRE(state.getChannelAftertouch() == 0_norm);
    REQUIRE(state.getPolyAftertouch(64) == 0_norm);
}

TEST_CASE("[MidiState] Flushing state")
{
    sfz::MidiState state;
    state.pitchBendEvent(40, 0.7f);
    state.ccEvent(100, 123, 124_norm);
    state.channelAftertouchEvent(20, 56_norm);
    state.polyAftertouchEvent(80, 64, 43_norm);

    REQUIRE(state.getCCEvents(123).size() > 1);
    REQUIRE(state.getChannelAftertouchEvents().size() > 1);
    REQUIRE(state.getPolyAftertouchEvents(64).size() > 1);
    REQUIRE(state.getPitchEvents().size() > 1);

    state.flushEvents();
    REQUIRE(state.getCCEvents(123).size() == 1);
    REQUIRE(state.getChannelAftertouchEvents().size() == 1);
    REQUIRE(state.getPolyAftertouchEvents(64).size() == 1);
    REQUIRE(state.getPitchEvents().size() == 1);

    REQUIRE(state.getCCValue(123) == 124_norm);
    REQUIRE(state.getChannelAftertouch() == 56_norm);
    REQUIRE(state.getPolyAftertouch(64) == 43_norm);
    REQUIRE(state.getPitchBend() == 0.7f);
}

TEST_CASE("[MidiState] Flushing state after resetNoteStates")
{
    // resetNoteStates() resets some extended CC vectors to a single event,
    // but they may still be on the dirty list. flushEvents() must handle
    // both those stale entries and the vectors that still hold multiple events.
    sfz::MidiState state;

    // These extended CCs are reset by resetNoteStates()
    state.ccEvent(10, sfz::ExtendedCCs::noteOnVelocity, 0.5f, false);
    state.ccEvent(20, sfz::ExtendedCCs::noteOnVelocity, 0.8f, false);
    state.ccEvent(10, sfz::ExtendedCCs::alternate, 0.3f, false);
    state.ccEvent(20, sfz::ExtendedCCs::alternate, 0.7f, false);

    // These are not reset by resetNoteStates()
    state.ccEvent(10, 10, 0.2f, false);
    state.ccEvent(20, 10, 0.9f, false);
    state.pitchBendEvent(15, 0.6f);
    state.channelAftertouchEvent(25, 0.4f);

    REQUIRE(state.getCCEvents(sfz::ExtendedCCs::noteOnVelocity).size() > 1);
    REQUIRE(state.getCCEvents(sfz::ExtendedCCs::alternate).size() > 1);
    REQUIRE(state.getCCEvents(10).size() > 1);
    REQUIRE(state.getPitchEvents().size() > 1);
    REQUIRE(state.getChannelAftertouchEvents().size() > 1);

    state.resetNoteStates();

    // The extended CCs are back to a single event, but still on the dirty list
    REQUIRE(state.getCCEvents(sfz::ExtendedCCs::noteOnVelocity).size() == 1);
    REQUIRE(state.getCCEvents(sfz::ExtendedCCs::alternate).size() == 1);
    // The others still hold multiple events
    REQUIRE(state.getCCEvents(10).size() > 1);
    REQUIRE(state.getPitchEvents().size() > 1);
    REQUIRE(state.getChannelAftertouchEvents().size() > 1);

    state.flushEvents();

    // Everything is flushed to a single event
    REQUIRE(state.getCCEvents(sfz::ExtendedCCs::noteOnVelocity).size() == 1);
    REQUIRE(state.getCCEvents(sfz::ExtendedCCs::alternate).size() == 1);
    REQUIRE(state.getCCEvents(10).size() == 1);
    REQUIRE(state.getPitchEvents().size() == 1);
    REQUIRE(state.getChannelAftertouchEvents().size() == 1);

    // The dirty list is empty: a new event followed by flushEvents() works
    state.ccEvent(5, 10, 0.1f, false);
    state.ccEvent(15, 10, 0.3f, false);
    REQUIRE(state.getCCEvents(10).size() > 1);
    state.flushEvents();
    REQUIRE(state.getCCEvents(10).size() == 1);
    REQUIRE(state.getCCValue(10) == 0.3f);
}

TEST_CASE("[MidiState] CCs hold until the event, then ramp")
{
    sfz::MidiState state;
    state.setSampleRate(48000.0f);
    const int ramp = static_cast<int>(sfz::config::ccRampTime * 48000.0f + 0.5f);
    std::vector<float> env(256);
    auto render = [&]() {
        sfz::linearEnvelope(state.getCCEvents(10), absl::MakeSpan(env), [](float x) { return x; });
    };

    state.ccEvent(50, 10, 1.0f);
    REQUIRE(state.getCCValue(10) == 1.0f);
    render();
    REQUIRE(env[0] == 0.0f);
    REQUIRE(env[50] == 0.0f);
    REQUIRE(env[50 + ramp / 2] == Approx(0.5f));
    REQUIRE(env[50 + ramp] == 1.0f);
    REQUIRE(env[255] == 1.0f);
    REQUIRE(state.getCCValueAt(10, 49) == 0.0f);
    REQUIRE(state.getCCValueAt(10, 50) == 1.0f);

    // A ramp started late in the block goes on in the next one
    state.advanceTime(256);
    state.ccEvent(200, 10, 0.0f);
    render();
    REQUIRE(env[200] == 1.0f);
    const float carried = 1.0f - static_cast<float>(256 - 200) / ramp;
    state.advanceTime(256);
    REQUIRE(state.getCCEvents(10).size() == 2);
    render();
    REQUIRE(env[0] == Approx(carried));
    REQUIRE(env[200 + ramp - 256] == 0.0f);
    REQUIRE(env[255] == 0.0f);

    // A new event in the middle of a ramp restarts from the current value
    state.advanceTime(256);
    state.ccEvent(0, 10, 1.0f);
    state.ccEvent(ramp / 2, 10, 0.0f);
    render();
    REQUIRE(env[ramp / 2] == Approx(0.5f));
    REQUIRE(env[ramp / 2 + ramp] == 0.0f);

    // Defaults and extended CCs jump at the event
    state.ccEvent(10, 20, 1.0f, false);
    state.ccEvent(10, sfz::ExtendedCCs::noteOnVelocity, 1.0f);
    REQUIRE(state.getCCEvents(20).back().delay == 10);
    REQUIRE(state.getCCEvents(sfz::ExtendedCCs::noteOnVelocity).back().delay == 10);
}

TEST_CASE("[MidiState] Flushing every event vector")
{
    // flushEvents() only flushes the vectors which got events; check that it
    // still reaches all of them, carries ramps over, and survives resets
    sfz::MidiState state;
    state.setSampleRate(48000.0f);
    state.setSamplesPerBlock(64);
    const int ramp = static_cast<int>(sfz::config::ccRampTime * 48000.0f + 0.5f);
    REQUIRE(ramp > 64);

    auto requireFlushed = [&](const sfz::EventVector& events, float value) {
        REQUIRE(events.size() == 1);
        REQUIRE(events.front().delay == 0);
        REQUIRE(events.front().value == value);
    };

    for (float offset : { 0.25f, 0.5f }) {
        CAPTURE(offset);

        // Events, then a reset of their vectors before the end of the block
        state.ccEvent(5, 3, 0.1f);
        state.pitchBendEvent(5, 0.1f);
        state.resetEventStates();
        state.noteOnEvent(5, 60, 0.5f);
        state.resetNoteStates();
        state.noteOnEvent(7, 62, 0.5f);

        for (int cc = 0; cc < sfz::config::numCCs; ++cc) {
            state.ccEvent(1 + cc % 7, cc, 0.9f, false);
            state.ccEvent(10 + cc % 7, cc, offset + cc / 1024.0f, false);
        }
        for (int note = 0; note < 128; ++note)
            state.polyAftertouchEvent(3, note, offset + note / 256.0f);
        state.pitchBendEvent(4, offset);
        state.channelAftertouchEvent(6, offset);

        // A ramp which goes on in the next blocks
        state.ccEvent(40, 3, 1.0f);

        state.advanceTime(64);
        for (int cc = 0; cc < sfz::config::numCCs; ++cc) {
            CAPTURE(cc);
            if (cc != 3)
                requireFlushed(state.getCCEvents(cc), offset + cc / 1024.0f);
        }
        for (int note = 0; note < 128; ++note) {
            CAPTURE(note);
            requireFlushed(state.getPolyAftertouchEvents(note), offset + note / 256.0f);
        }
        requireFlushed(state.getPitchEvents(), offset);
        requireFlushed(state.getChannelAftertouchEvents(), offset);

        const sfz::EventVector& rampEvents = state.getCCEvents(3);
        REQUIRE(rampEvents.size() == 2);
        REQUIRE(rampEvents.front().delay == 0);
        REQUIRE(rampEvents.back().delay == 40 + ramp - 64);
        REQUIRE(rampEvents.back().value == 1.0f);

        state.advanceTime(64);
        if (40 + ramp > 128)
            REQUIRE(rampEvents.size() == 2);

        while (rampEvents.size() > 1)
            state.advanceTime(64);

        requireFlushed(rampEvents, 1.0f);

        // A block without events leaves everything as it is
        state.advanceTime(64);
        requireFlushed(rampEvents, 1.0f);
        requireFlushed(state.getPitchEvents(), offset);
    }
}

TEST_CASE("[MidiState] Set and get note velocities")
{
    sfz::MidiState state;
    state.noteOnEvent(0, 64, 24_norm);
    REQUIRE(+state.getNoteVelocity(64) == 24_norm);
    state.noteOnEvent(0, 64, 123_norm);
    REQUIRE(+state.getNoteVelocity(64) == 123_norm);
}

TEST_CASE("[MidiState] Extended CCs")
{
    sfz::MidiState state;
    state.ccEvent(0, 142, 64_norm); // should not trap
}

TEST_CASE("[MidiState] Last note velocity")
{
    sfz::MidiState state;
    state.noteOnEvent(0, 62, 64_norm);
    state.noteOnEvent(0, 60, 10_norm);
    REQUIRE(state.getVelocityOverride() == 64_norm);
}


TEST_CASE("[CC] Extended CCs on offset and delay")
{
    sfz::Synth synth;
    std::vector<std::string> messageList;
    sfz::Client client(&messageList);
    client.setReceiveCallback(&simpleMessageReceiver);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.setSampleRate(48000);

    SECTION("CC131 - Note on velocity")
    {
        synth.loadSfzString(testFile("extended_ccs.sfz"), R"(
            <region> key=60 delay_cc131=1 sample=kick.wav
            <region> key=61 offset_cc131=100 sample=snare.wav
        )");
        synth.hdNoteOn(0, 60, 0.0f);
        synth.hdNoteOn(0, 60, 0.5f);
        synth.hdNoteOn(0, 61, 0.0f);
        synth.hdNoteOn(0, 61, 0.5f);
        synth.dispatchMessage(client, 0, "/voice0/remaining_delay", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice1/remaining_delay", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice2/source_position", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice3/source_position", "", nullptr);
        std::vector<std::string> expected {
            "/voice0/remaining_delay,i : { 0 }",
            "/voice1/remaining_delay,i : { 24000 }",
            "/voice2/source_position,i : { 0 }",
            "/voice3/source_position,i : { 50 }",
        };
        REQUIRE(messageList == expected);
    }

    SECTION("CC132 - Note off velocity")
    {
        synth.loadSfzString(testFile("extended_ccs.sfz"), R"(
            <region> key=60 sample=*silence
            <region> key=60 delay_cc132=1 sample=kick.wav trigger=release
            <region> key=61 sample=snare.wav
            <region> key=61 offset_cc132=100 sample=snare.wav trigger=release
        )");
        synth.hdNoteOn(0, 60, 1.0f);
        synth.hdNoteOff(1, 60, 0.0f);
        synth.hdNoteOn(2, 60, 1.0f);
        synth.hdNoteOff(3, 60, 0.5f);
        synth.hdNoteOn(4, 61, 1.0f);
        synth.hdNoteOff(5, 61, 0.0f);
        synth.hdNoteOn(6, 61, 1.0f);
        synth.hdNoteOff(7, 61, 0.5f);
        synth.dispatchMessage(client, 10, "/voice1/remaining_delay", "", nullptr);
        synth.dispatchMessage(client, 10, "/voice3/remaining_delay", "", nullptr);
        synth.dispatchMessage(client, 10, "/voice5/source_position", "", nullptr);
        synth.dispatchMessage(client, 10, "/voice7/source_position", "", nullptr);
        std::vector<std::string> expected {
            "/voice1/remaining_delay,i : { 1 }", // 1 is the note off event delay
            "/voice3/remaining_delay,i : { 24003 }", // 3 is the note off event delay
            "/voice5/source_position,i : { 0 }",
            "/voice7/source_position,i : { 50 }",
        };
        REQUIRE(messageList == expected);
    }

    SECTION("CC133 - Note number")
    {
        synth.loadSfzString(testFile("extended_ccs.sfz"), R"(
            <region> delay_cc133=1 offset_cc133=100 sample=kick.wav
        )");
        synth.hdNoteOn(0, 0, 1.0f);
        synth.hdNoteOn(0, 127, 1.0f);
        synth.dispatchMessage(client, 0, "/voice0/remaining_delay", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice1/remaining_delay", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice0/source_position", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice1/source_position", "", nullptr);
        std::vector<std::string> expected {
            "/voice0/remaining_delay,i : { 0 }",
            "/voice1/remaining_delay,i : { 48000 }",
            "/voice0/source_position,i : { 0 }",
            "/voice1/source_position,i : { 100 }",
        };
        REQUIRE(messageList == expected);
    }

    SECTION("CC134 - Note gate")
    {
        synth.loadSfzString(testFile("extended_ccs.sfz"), R"(
            <region> delay_cc134=1 offset_cc134=100 sample=kick.wav
        )");
        synth.hdNoteOn(0, 60, 1.0f);
        synth.hdNoteOn(0, 127, 1.0f);
        synth.hdNoteOff(1, 60, 1.0f);
        synth.hdNoteOff(1, 127, 1.0f);
        synth.hdNoteOn(2, 60, 1.0f);
        synth.hdNoteOn(2, 127, 1.0f);
        synth.dispatchMessage(client, 0, "/voice0/remaining_delay", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice1/remaining_delay", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice2/remaining_delay", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice3/remaining_delay", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice0/source_position", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice1/source_position", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice2/source_position", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice3/source_position", "", nullptr);
        std::vector<std::string> expected {
            "/voice0/remaining_delay,i : { 48000 }",
            "/voice1/remaining_delay,i : { 48000 }",
            "/voice2/remaining_delay,i : { 48002 }", // 2 is the event delay
            "/voice3/remaining_delay,i : { 48002 }", // 2 is the event delay
            "/voice0/source_position,i : { 100 }",
            "/voice1/source_position,i : { 100 }",
            "/voice2/source_position,i : { 100 }",
            "/voice3/source_position,i : { 100 }",
        };
        REQUIRE(messageList == expected);
    }

    SECTION("CC137 - Alternate")
    {
        synth.loadSfzString(testFile("extended_ccs.sfz"), R"(
            <region> delay_cc137=1 offset_cc137=100 sample=kick.wav
        )");
        synth.hdNoteOn(0, 60, 1.0f);
        synth.hdNoteOn(0, 127, 1.0f);
        synth.hdNoteOn(0, 54, 1.0f);
        synth.hdNoteOn(0, 12, 1.0f);
        synth.dispatchMessage(client, 0, "/voice0/remaining_delay", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice1/remaining_delay", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice2/remaining_delay", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice3/remaining_delay", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice0/source_position", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice1/source_position", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice2/source_position", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice3/source_position", "", nullptr);
        std::vector<std::string> expected {
            "/voice0/remaining_delay,i : { 48000 }",
            "/voice1/remaining_delay,i : { 0 }",
            "/voice2/remaining_delay,i : { 48000 }",
            "/voice3/remaining_delay,i : { 0 }",
            "/voice0/source_position,i : { 100 }",
            "/voice1/source_position,i : { 0 }",
            "/voice2/source_position,i : { 100 }",
            "/voice3/source_position,i : { 0 }",
        };
        REQUIRE(messageList == expected);
    }

    SECTION("CC140 - Keydelta")
    {
        synth.loadSfzString(testFile("extended_ccs.sfz"), R"(
            <region> delay=2 offset=200 delay_cc140=1 offset_cc140=100 sample=kick.wav
        )");
        synth.hdNoteOn(0, 60, 1.0f);
        synth.hdNoteOn(0, 61, 1.0f);
        synth.hdNoteOn(0, 59, 1.0f);
        synth.dispatchMessage(client, 0, "/voice0/remaining_delay", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice1/remaining_delay", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice2/remaining_delay", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice0/source_position", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice1/source_position", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice2/source_position", "", nullptr);
        std::vector<std::string> expected {
            "/voice0/remaining_delay,i : { 96000 }",
            "/voice1/remaining_delay,i : { 144000 }",
            "/voice2/remaining_delay,i : { 0 }",
            "/voice0/source_position,i : { 200 }",
            "/voice1/source_position,i : { 300 }",
            "/voice2/source_position,i : { 0 }",
        };
        REQUIRE(messageList == expected);
    }

    SECTION("CC141 - Absolute Keydelta")
    {
        synth.loadSfzString(testFile("extended_ccs.sfz"), R"(
            <region> delay=2 offset=200 delay_cc141=1 offset_cc141=100 sample=kick.wav
        )");
        synth.hdNoteOn(0, 60, 1.0f);
        synth.hdNoteOn(0, 61, 1.0f);
        synth.hdNoteOn(0, 59, 1.0f);
        synth.dispatchMessage(client, 0, "/voice0/remaining_delay", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice1/remaining_delay", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice2/remaining_delay", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice0/source_position", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice1/source_position", "", nullptr);
        synth.dispatchMessage(client, 0, "/voice2/source_position", "", nullptr);
        std::vector<std::string> expected {
            "/voice0/remaining_delay,i : { 96000 }",
            "/voice1/remaining_delay,i : { 144000 }",
            "/voice2/remaining_delay,i : { 192000 }",
            "/voice0/source_position,i : { 200 }",
            "/voice1/source_position,i : { 300 }",
            "/voice2/source_position,i : { 400 }",
        };
        REQUIRE(messageList == expected);
    }
}

TEST_CASE("[MidiState] Event vectors do not grow past their reserved capacity")
{
    // The event vectors are reserved for one block, so that inserting events
    // never allocates on the audio thread. Fill a block with one event per
    // frame, in every way events are inserted.
    constexpr int blockSize = 256;
    sfz::MidiState state;
    state.setSampleRate(48000.0f);
    state.setSamplesPerBlock(blockSize);

    const size_t ramped = state.getCCEvents(1).capacity();
    const size_t plain = state.getCCEvents(200).capacity();
    const size_t pitch = state.getPitchEvents().capacity();
    REQUIRE(ramped >= blockSize);

    // A delay past the block, which a host may send by mistake
    for (int delay = 0; delay <= blockSize; ++delay) {
        const float value = static_cast<float>(delay % 2);
        state.ccEvent(delay, 1, value, true);
        state.ccEvent(delay, 200, value, false);
        state.pitchBendEvent(delay, value);
    }

    CHECK(state.getCCEvents(1).capacity() == ramped);
    CHECK(state.getCCEvents(200).capacity() == plain);
    CHECK(state.getPitchEvents().capacity() == pitch);
}
