// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <array>
#include <bitset>
#include <limits>
#include "CCMap.h"
#include "Range.h"

namespace sfz
{
class RandomGenerators;

/**
 * @brief Holds the current "MIDI state", meaning the known state of all CCs
 * currently, as well as the note velocities that triggered the currently
 * pressed notes.
 *
 */
class MidiState
{
public:
    /**
     * @param random the generators of the synth, which have to outlive this
     */
    explicit MidiState(RandomGenerators& random);

    /**
     * @brief Update the state after a note on event
     *
     * @param delay
     * @param noteNumber
     * @param velocity
     */
    void noteOnEvent(int delay, int noteNumber, float velocity) noexcept;

    /**
     * @brief Update the state after a note off event
     *
     * @param delay
     * @param noteNumber
     * @param velocity
     * @param oldestOnly if the key was struck again before its note-off, whether
     *      this releases only the oldest note, rather than all the notes of the key
     */
    void noteOffEvent(int delay, int noteNumber, float velocity, bool oldestOnly = false) noexcept;

    /**
     * @brief Set all notes off
     *
     * @param delay
     */
    void allNotesOff(int delay) noexcept;

    /**
     * @brief Get the number of active notes. A key struck again before its
     * note-off counts several times.
     */
    int getActiveNotes() const noexcept { return activeNotes; }

    /**
     * @brief Get the note duration since note on
     *
     * @param noteNumber
     * @param delay
     * @return float
     */
    float getNoteDuration(int noteNumber, int delay = 0) const;

    /**
     * @brief Set the maximum size of the blocks for the callback. The actual
     * size can be lower in each callback but should not be larger
     * than this value.
     *
     * @param samplesPerBlock
     */
    void setSamplesPerBlock(int samplesPerBlock) noexcept;
    /**
     * @brief Set the sample rate. If you do not call it it is initialized
     * to sfz::config::defaultSampleRate.
     *
     * @param sampleRate
     */
    void setSampleRate(float sampleRate) noexcept;
    /**
     * @brief Get the note on velocity for a given note
     *
     * @param noteNumber
     * @return float
     */
    float getNoteVelocity(int noteNumber) const noexcept;

    /**
     * @brief Get the velocity of the last note off for a given note
     *
     * @param noteNumber
     * @return float
     */
    float getNoteOffVelocity(int noteNumber) const noexcept;

    /**
     * @brief Get the velocity override value (sw_vel in SFZ)
     *
     * @return float
     */
    float getVelocityOverride() const noexcept;

    /**
     * @brief Register a pitch bend event
     *
     * @param pitchBendValue
     */
    void pitchBendEvent(int delay, float pitchBendValue) noexcept;

    /**
     * @brief Get the pitch bend status

     * @return int
     */
    float getPitchBend() const noexcept;

    /**
     * @brief Register a channel aftertouch event
     *
     * @param aftertouch
     */
    void channelAftertouchEvent(int delay, float aftertouch) noexcept;

    /**
     * @brief Register a channel aftertouch event
     *
     * @param aftertouch
     */
    void polyAftertouchEvent(int delay, int noteNumber, float aftertouch) noexcept;

    /**
     * @brief Get the channel aftertouch status

     * @return int
     */
    float getChannelAftertouch() const noexcept;

    /**
     * @brief Get the polyphonic aftertouch status

     * @return int
     */
    float getPolyAftertouch(int noteNumber) const noexcept;

    /**
     * @brief Get the current midi program
     *
     * @return int
     */
    int getProgram() const noexcept;
    /**
     * @brief Register a program change event
     *
     * @param delay
     * @param program
     */
    void programChangeEvent(int delay, int program) noexcept;

    /**
     * @brief Register a CC event
     *
     * A MIDI CC (0 to 127) holds its value until the event, then ramps
     * linearly to the new value over config::ccRampTime, which may carry
     * over into the next blocks. Other controllers jump at the event.
     *
     * @param delay
     * @param ccNumber
     * @param ccValue
     * @param ramp set to false to jump to the new value, e.g. for defaults
     */
    void ccEvent(int delay, int ccNumber, float ccValue, bool ramp = true) noexcept;

    /**
     * @brief Same as above, for events outside of the state, made by makeEventVector()
     */
    void ccEvent(EventVector& events, int delay, int ccNumber, float ccValue, bool ramp = true) const noexcept;

    /**
     * @brief Set a CC at once, dropping its events and any ramp in progress
     */
    void resetCC(int ccNumber, float ccValue) noexcept;

    /**
     * @brief Advances the internal clock of a given amount of samples.
     * You should call this at each callback. This will flush the events
     * in the midistate memory by calling flushEvents().
     *
     * @param numSamples the number of samples of clock advance
     */
    void advanceTime(int numSamples) noexcept;

    /**
     * @brief Returns current internal sample clock
     *
     */
    unsigned getInternalClock() const noexcept { return internalClock; }

    /**
     * @brief Flush events in all states, keeping only the last one as the "base" state
     *
     */
    void flushEvents() noexcept;

    /**
     * @brief Flush the events of a block of numSamples frames, carrying the
     * CC ramps still in progress over to the next block
     */
    void flushEvents(int numSamples) noexcept;

    /**
     * @brief Same as above, for a single event vector outside of the state
     *
     * @return true if a ramp goes on past the block
     */
    static bool flushEvents(EventVector& events, int numSamples) noexcept;

    /**
     * @brief Make an empty event vector with the room that the state needs to
     * add events without allocating, for blocks of the given size
     */
    static EventVector makeEventVector(int samplesPerBlock);

    /**
     * @brief Exchange the events of a CC with others, made by makeEventVector().
     * Does not allocate.
     */
    void swapCCEvents(int ccNumber, EventVector& events) noexcept;

    /**
     * @brief Check if a note is currently depressed
     *
     * @param noteNumber
     * @return true
     * @return false
     */
    bool isNotePressed(int noteNumber) const noexcept { return heldNotes[noteNumber] > 0; }

    /**
     * @brief Get the last CC value for CC number
     *
     * @param ccNumber
     * @return float
     */
    float getCCValue(int ccNumber) const noexcept;

    /**
     * @brief Get the CC value for CC number
     *
     * @param ccNumber
     * @param delay
     * @return float
     */
    float getCCValueAt(int ccNumber, int delay) const noexcept;

    /**
     * @brief Reset the midi note states
     *
     */
    void resetNoteStates() noexcept;

    const EventVector& getCCEvents(int ccIdx) const noexcept;
    const EventVector& getPolyAftertouchEvents(int noteNumber) const noexcept;
    const EventVector& getPitchEvents() const noexcept;
    const EventVector& getChannelAftertouchEvents() const noexcept;
    /**
     * @brief Reset the midi event states (CC, AT, and pitch bend)
     *
     */
    void resetEventStates() noexcept;

private:

    /**
     * @brief Insert events in a sorted event vector.
     *
     * @param events
     * @param delay
     * @param value
     */
    void insertEventInVector(EventVector& events, int delay, float value) const;

    /**
     * @brief Index of each event vector in the list of vectors to flush.
     */
    static constexpr size_t polyAftertouchFlushIndex = config::numCCs;
    static constexpr size_t pitchFlushIndex = polyAftertouchFlushIndex + 128;
    static constexpr size_t channelAftertouchFlushIndex = pitchFlushIndex + 1;
    static constexpr size_t numFlushIndices = channelAftertouchFlushIndex + 1;
    static_assert(numFlushIndices <= std::numeric_limits<uint16_t>::max(),
        "Flush indices must fit in the uint16_t entries of toFlush");

    EventVector& eventVectorAt(size_t flushIndex) noexcept;

    /**
     * @brief Note that an event vector must be flushed at the end of the
     * block, if it holds more than its current value.
     */
    void markForFlush(size_t flushIndex, const EventVector& events) noexcept;

    /**
     * @brief Clamp an event's delay to the current block.
     */
    int clampDelay(int delay) const noexcept;

    int activeNotes { 0 };

    /**
     * @brief Stores the note on times.
     *
     */
    MidiNoteArray<unsigned> noteOnTimes { {} };

    /**
     * @brief Stores the note off times.
     *
     */

    MidiNoteArray<unsigned> noteOffTimes { {} };

    /**
     * @brief Stores how many notes each key holds: several if it was struck
     * again before its note-off.
     */
    MidiNoteArray<int> heldNotes { {} };

    /**
     * @brief Stores the velocity of the note ons for currently
     * depressed notes.
     *
     */
    MidiNoteArray<float> lastNoteVelocities;

    /**
     * @brief Stores the velocity of the last note off for each note.
     */
    MidiNoteArray<float> lastNoteOffVelocities {};

    /**
     * @brief Velocity override value (sw_vel in SFZ)
     */
    float velocityOverride;

    /**
     * @brief Last note played
     */
    int lastNotePlayed { -1 };

    /**
     * @brief Current known values for the CCs.
     *
     */
    std::array<EventVector, config::numCCs> ccEvents;

    /**
     * @brief Null event
     *
     */
    const EventVector nullEvent { { 0, 0.0f } };

    /**
     * @brief Pitch bend status
     */
    EventVector pitchEvents;

    /**
     * @brief Aftertouch status
     */
    EventVector channelAftertouchEvents;

    /**
     * @brief Polyphonic aftertouch status.
     */
    std::array<EventVector, 128> polyAftertouchEvents;

    /**
     * @brief The event vectors which hold more than their current value, the
     * only ones which flushEvents() has to change. The others hold one event,
     * at delay 0.
     */
    std::array<uint16_t, numFlushIndices> toFlush;
    size_t numToFlush { 0 };
    std::bitset<numFlushIndices> markedForFlush;

    /**
     * @brief Current midi program
     */
    int currentProgram { 0 };

    float sampleRate { config::defaultSampleRate };
    int ccRampFrames { static_cast<int>(config::ccRampTime * config::defaultSampleRate + 0.5f) };
    int samplesPerBlock { config::defaultSamplesPerBlock };
    float alternate { 1.0f };
    unsigned internalClock { 0 };
    RandomGenerators& random;
};
}
