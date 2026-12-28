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
#include "TriggerEvent.h"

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
     * @brief Set the pitch of a note, before its note on event
     *
     * @param noteNumber
     * @param pitch the pitch in fractional MIDI keys, or none if it is the one
     *      of the note number
     */
    void startNote(int noteNumber, absl::optional<float> pitch) noexcept;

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
     * @brief Get the key that a note plays, from its pitch when it started
     */
    int getNoteKey(int noteNumber) const noexcept;

    /**
     * @brief Get the current pitch of a note in fractional MIDI keys, or none
     * if the note has no pitch of its own
     */
    absl::optional<float> getNotePitch(int noteNumber) const noexcept;

    /**
     * @brief Count the starts of a note, to tell its voices from the ones of a
     * later note with the same number
     */
    unsigned getNoteOnCount(int noteNumber) const noexcept;

    /**
     * @brief Get the event which releases a note
     */
    TriggerEvent getNoteOffEvent(int noteNumber) const noexcept;

    /**
     * @brief Change the pitch of a note
     *
     * @param delay
     * @param noteNumber
     * @param pitch the new pitch in fractional MIDI keys
     * @param previousPitch the pitch until then, if the note had none of its own
     */
    void notePitchEvent(int delay, int noteNumber, float pitch, float previousPitch) noexcept;

    /**
     * @brief Register a pitch bend event for a single note, which adds to the
     * common one
     */
    void perNotePitchBendEvent(int delay, int noteNumber, float pitchBendValue) noexcept;

    /**
     * @brief Register a CC event for a single note, which adds to the common CC.
     *
     * The first event of a CC sets its value from the start of the block.
     */
    void perNoteCCEvent(int delay, int noteNumber, int ccNumber, float ccValue) noexcept;

    /**
     * @brief Forget the per-note CCs and pitch bend of a note
     */
    void resetPerNoteControllers(int noteNumber) noexcept;
    void resetPerNoteControllers() noexcept;

    /**
     * @brief Check if any note has a CC of its own
     */
    bool hasPerNoteCCs() const noexcept { return totalPerNoteCCs != 0; }

    /**
     * @brief Get the CC value of a single note, 0 if it has none. The note
     * number can be -1, for no note.
     */
    float getPerNoteCCValue(int noteNumber, int ccNumber) const noexcept;
    float getPerNoteCCValueAt(int noteNumber, int ccNumber, int delay) const noexcept;
    float getPerNotePitchBend(int noteNumber) const noexcept;

    /**
     * @brief Get the CC events of a single note, or null if it has none
     */
    const EventVector* getPerNoteCCEvents(int noteNumber, int ccNumber) const noexcept;
    const EventVector& getNotePitchEvents(int noteNumber) const noexcept;

    /**
     * @brief Get the common events with the ones of a note added. The result is
     * valid until the next call of either function.
     */
    const EventVector& getCCEvents(int ccNumber, int noteNumber) const noexcept;
    const EventVector& getPitchEvents(int noteNumber) const noexcept;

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

    void flushPerNoteEvents(int numSamples) noexcept;

    /**
     * @brief Add two event vectors into mergedEvents
     */
    const EventVector& mergeEvents(const EventVector& lhs, const EventVector& rhs) const noexcept;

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
     * @brief Last note played, and its key
     */
    int lastNotePlayed { -1 };
    int lastKeyPlayed { -1 };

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
     * @brief What the events for a single note set
     */
    struct PerNoteState {
        int key { 0 };
        bool hasPitch { false };
        unsigned noteOnCount { 0 };
        EventVector pitchEvents;
        EventVector pitchBendEvents;
        int numCCs { 0 };
        std::array<uint16_t, config::maxPerNoteCCs> ccNumbers;
        std::array<EventVector, config::maxPerNoteCCs> ccEvents;
    };
    std::array<PerNoteState, 128> perNoteStates;
    std::bitset<128> perNoteToFlush;
    int totalPerNoteCCs { 0 };
    mutable EventVector mergedEvents;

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

/**
 * @brief The CC values that a voice reads: the common ones, plus the ones of
 * its note
 */
class VoiceCCs
{
public:
    VoiceCCs(const MidiState& state, int noteNumber = -1) noexcept
        : state_(state), noteNumber_(noteNumber) {}

    float getCCValue(int ccNumber) const noexcept
    {
        return state_.getCCValue(ccNumber) + state_.getPerNoteCCValue(noteNumber_, ccNumber);
    }

    float getCCValueAt(int ccNumber, int delay) const noexcept
    {
        return state_.getCCValueAt(ccNumber, delay) + state_.getPerNoteCCValueAt(noteNumber_, ccNumber, delay);
    }

private:
    const MidiState& state_;
    int noteNumber_;
};
}
