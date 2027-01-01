// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "MidiState.h"
#include "utility/Macros.h"
#include "utility/Debug.h"
#include "MathHelpers.h"
#include "RandomGenerators.h"
#include <algorithm>
#include <iterator>

sfz::MidiState::MidiState(RandomGenerators& random)
    : random(random)
{
    for (PerNoteState& note : perNoteStates) {
        // Room for the current value and the end of a ramp too
        constexpr size_t capacity = config::maxPerNoteEvents + 2;
        note.pitchEvents.reserve(capacity);
        note.pitchBendEvents.reserve(capacity);
        for (EventVector& events : note.ccEvents)
            events.reserve(capacity);
    }

    setSamplesPerBlock(samplesPerBlock);
    resetEventStates();
    resetNoteStates();
}

void sfz::MidiState::startNote(int noteNumber, absl::optional<float> pitch) noexcept
{
    ASSERT(noteNumber >= 0 && noteNumber <= 127);
    if (noteNumber < 0 || noteNumber > 127)
        return;

    PerNoteState& note = perNoteStates[noteNumber];
    note.noteOnCount++;
    note.hasPitch = pitch.has_value();
    note.key = pitch ? static_cast<int>(std::lround(clamp(*pitch, 0.0f, 127.0f))) : noteNumber;
    note.pitchEvents.assign(1, { 0, pitch.value_or(static_cast<float>(noteNumber)) });
}

void sfz::MidiState::noteOnEvent(int delay, int noteNumber, float velocity) noexcept
{
    ASSERT(noteNumber >= 0 && noteNumber <= 127);
    ASSERT(velocity >= 0 && velocity <= 1.0);

    if (noteNumber >= 0 && noteNumber < 128) {
        const int key = getNoteKey(noteNumber);
        float keydelta { 0 };

        if (lastNotePlayed >= 0) {
            keydelta = static_cast<float>(key - lastKeyPlayed);
            velocityOverride = lastNoteVelocities[lastNotePlayed];
        }

        lastNoteVelocities[noteNumber] = velocity;
        noteOnTimes[noteNumber] = internalClock + static_cast<unsigned>(delay);
        lastNotePlayed = noteNumber;
        lastKeyPlayed = key;
        heldNotes[noteNumber]++;
        ccEvent(delay, ExtendedCCs::noteOnVelocity, velocity);
        ccEvent(delay, ExtendedCCs::keyboardNoteNumber, normalize7Bits(key));
        ccEvent(delay, ExtendedCCs::unipolarRandom, random.ccValue(0.0f, 1.0f));
        ccEvent(delay, ExtendedCCs::bipolarRandom, random.ccValue(-1.0f, 1.0f));
        ccEvent(delay, ExtendedCCs::keyboardNoteGate, activeNotes > 0 ? 1.0f : 0.0f);
        ccEvent(delay, AriaExtendedCCs::keydelta, keydelta);
        ccEvent(delay, AriaExtendedCCs::absoluteKeydelta, std::abs(keydelta));
        activeNotes++;

        ccEvent(delay, ExtendedCCs::alternate, alternate);
        alternate = alternate == 0.0f ? 1.0f : 0.0f;
    }

}

void sfz::MidiState::noteOffEvent(int delay, int noteNumber, float velocity, bool oldestOnly) noexcept
{
    ASSERT(delay >= 0);
    ASSERT(noteNumber >= 0 && noteNumber <= 127);
    ASSERT(velocity >= 0.0 && velocity <= 1.0);
    if (noteNumber >= 0 && noteNumber < 128) {
        lastNoteOffVelocities[noteNumber] = velocity;
        noteOffTimes[noteNumber] = internalClock + static_cast<unsigned>(delay);
        ccEvent(delay, ExtendedCCs::noteOffVelocity, velocity);
        ccEvent(delay, ExtendedCCs::keyboardNoteNumber, normalize7Bits(getNoteKey(noteNumber)));
        ccEvent(delay, ExtendedCCs::unipolarRandom, random.ccValue(0.0f, 1.0f));
        ccEvent(delay, ExtendedCCs::bipolarRandom, random.ccValue(-1.0f, 1.0f));
        const int released = oldestOnly ? std::min(heldNotes[noteNumber], 1) : heldNotes[noteNumber];
        heldNotes[noteNumber] -= released;
        activeNotes -= released;
    }

}

void sfz::MidiState::allNotesOff(int delay) noexcept
{
    for (int note = 0; note < 128; note++)
        noteOffEvent(delay, note, 0.0f);
}

void sfz::MidiState::setSampleRate(float sampleRate) noexcept
{
    this->sampleRate = sampleRate;
    ccRampFrames = static_cast<int>(config::ccRampTime * sampleRate + 0.5f);
    internalClock = 0;
    absl::c_fill(noteOnTimes, 0);
    absl::c_fill(noteOffTimes, 0);
}

namespace {
/**
 * @brief Value of a piecewise linear event vector at a given frame
 */
float valueAt(const sfz::EventVector& events, int delay) noexcept
{
    const auto next = absl::c_upper_bound(events, delay,
        [](int d, const sfz::MidiEvent& e) { return d < e.delay; });
    if (next == events.begin())
        return next->value;
    if (next == events.end())
        return events.back().value;
    const auto prev = next - 1;
    const auto t = static_cast<float>(delay - prev->delay) / (next->delay - prev->delay);
    return prev->value + t * (next->value - prev->value);
}

/**
 * @brief Value of a CC at a given frame: for a ramp, the value it is heading
 * to once its event has happened
 */
float eventValueAt(const sfz::EventVector& events, int ccNumber, int delay) noexcept
{
    const auto next = ccNumber < 128
        ? absl::c_upper_bound(events, delay,
              [](int d, const sfz::MidiEvent& e) { return d < e.delay; })
        : absl::c_lower_bound(events, delay, sfz::MidiEventDelayComparator {});
    return next != events.end() ? next->value : events.back().value;
}
}

void sfz::MidiState::advanceTime(int numSamples) noexcept
{
    internalClock += numSamples;
    flushEvents(numSamples);
}

namespace {
void flushEventVector(sfz::EventVector& events) noexcept
{
    ASSERT(!events.empty()); // event vectors are never empty
    events.front().value = events.back().value;
    events.front().delay = 0;
    events.resize(1);
}

/**
 * @brief Room for one event per frame, and the end point of a CC ramp past
 * the block
 */
size_t eventCapacity(int samplesPerBlock) noexcept
{
    return static_cast<size_t>(samplesPerBlock) + 2;
}
}

bool sfz::MidiState::flushEvents(EventVector& events, int numSamples) noexcept
{
    if (events.back().delay <= numSamples) {
        flushEventVector(events);
        return false;
    }

    // A ramp goes on past this block: restart it from its current value
    const float current = valueAt(events, numSamples);
    const auto next = absl::c_upper_bound(events, numSamples,
        [](int d, const MidiEvent& e) { return d < e.delay; });
    auto out = events.begin();
    *out++ = { 0, current };
    for (auto it = next; it != events.end(); ++it)
        *out++ = { it->delay - numSamples, it->value };
    events.erase(out, events.end());
    return true;
}

void sfz::MidiState::flushEvents(int numSamples) noexcept
{
    // A ramp still in progress marks its vector again, at an earlier position
    // in the list than the one being read
    const size_t count = numToFlush;
    numToFlush = 0;
    for (size_t i = 0; i < count; ++i) {
        const size_t index = toFlush[i];
        markedForFlush.reset(index);
        EventVector& events = eventVectorAt(index);
        if (index >= polyAftertouchFlushIndex)
            flushEventVector(events);
        else if (flushEvents(events, numSamples))
            markForFlush(index, events);
    }

    flushPerNoteEvents(numSamples);
}

void sfz::MidiState::flushEvents() noexcept
{
    for (size_t i = 0; i < numToFlush; ++i)
        flushEventVector(eventVectorAt(toFlush[i]));

    numToFlush = 0;
    markedForFlush.reset();
    flushPerNoteEvents(std::numeric_limits<int>::max());
}

void sfz::MidiState::flushPerNoteEvents(int numSamples) noexcept
{
    if (perNoteToFlush.none())
        return;

    for (size_t i = 0; i < perNoteStates.size(); ++i) {
        if (!perNoteToFlush.test(i))
            continue;

        PerNoteState& note = perNoteStates[i];
        flushEventVector(note.pitchEvents);
        flushEventVector(note.pitchBendEvents);
        bool inProgress = false;
        for (int j = 0; j < note.numCCs; ++j)
            inProgress |= flushEvents(note.ccEvents[j], numSamples);

        perNoteToFlush.set(i, inProgress);
    }
}

sfz::EventVector& sfz::MidiState::eventVectorAt(size_t flushIndex) noexcept
{
    ASSERT(flushIndex < numFlushIndices);
    if (flushIndex < polyAftertouchFlushIndex)
        return ccEvents[flushIndex];

    if (flushIndex < pitchFlushIndex)
        return polyAftertouchEvents[flushIndex - polyAftertouchFlushIndex];

    if (flushIndex == pitchFlushIndex)
        return pitchEvents;

    ASSERT(flushIndex == channelAftertouchFlushIndex);
    return channelAftertouchEvents;
}

void sfz::MidiState::markForFlush(size_t flushIndex, const EventVector& events) noexcept
{
    if (events.size() < 2 || markedForFlush.test(flushIndex))
        return;

    markedForFlush.set(flushIndex);
    toFlush[numToFlush++] = static_cast<uint16_t>(flushIndex);
}

void sfz::MidiState::setSamplesPerBlock(int samplesPerBlock) noexcept
{
    auto updateEventBufferSize = [=] (EventVector& events) {
        events.shrink_to_fit();
        events.reserve(eventCapacity(samplesPerBlock));
    };
    this->samplesPerBlock = samplesPerBlock;
    for (auto& events: ccEvents)
        updateEventBufferSize(events);

    for (auto& events: polyAftertouchEvents)
        updateEventBufferSize(events);

    updateEventBufferSize(pitchEvents);
    updateEventBufferSize(channelAftertouchEvents);
    mergedEvents.reserve(eventCapacity(samplesPerBlock) + config::maxPerNoteEvents + 2);
}

float sfz::MidiState::getNoteDuration(int noteNumber, int delay) const
{
    ASSERT(noteNumber >= 0 && noteNumber < 128);
    if (noteNumber < 0 || noteNumber >= 128)
        return 0.0f;

#if 0
    if (!noteStates[noteNumber])
        return 0.0f;
#endif

    const unsigned timeInSamples = internalClock + static_cast<unsigned>(delay) - noteOnTimes[noteNumber];
    return static_cast<float>(timeInSamples) / sampleRate;
}

float sfz::MidiState::getNoteVelocity(int noteNumber) const noexcept
{
    ASSERT(noteNumber >= 0 && noteNumber <= 127);

    return lastNoteVelocities[noteNumber];
}

float sfz::MidiState::getNoteOffVelocity(int noteNumber) const noexcept
{
    ASSERT(noteNumber >= 0 && noteNumber <= 127);

    return lastNoteOffVelocities[noteNumber];
}

float sfz::MidiState::getVelocityOverride() const noexcept
{
    return velocityOverride;
}

int sfz::MidiState::clampDelay(int delay) const noexcept
{
    // Events are kept for the current block: a delay past it, which a host
    // should not send, takes effect on the block's last frame
    return clamp(delay, 0, max(samplesPerBlock - 1, 0));
}

void sfz::MidiState::insertEventInVector(EventVector& events, int delay, float value) const
{
    delay = clampDelay(delay);
    const auto insertionPoint = absl::c_lower_bound(events, delay, MidiEventDelayComparator {});
    if (insertionPoint != events.end() && insertionPoint->delay == delay) {
        insertionPoint->value = value;
        return;
    }

    if (events.size() < events.capacity()) {
        events.insert(insertionPoint, { delay, value });
        return;
    }

    // Full: inserting would allocate on the audio thread. Change the event in
    // effect at this delay instead, losing its timing but not the value.
    if (insertionPoint != events.begin())
        std::prev(insertionPoint)->value = value;
    else
        insertionPoint->value = value;
}

void sfz::MidiState::pitchBendEvent(int delay, float pitchBendValue) noexcept
{
    ASSERT(pitchBendValue >= -1.0f && pitchBendValue <= 1.0f);
    insertEventInVector(pitchEvents, delay, pitchBendValue);
    markForFlush(pitchFlushIndex, pitchEvents);
}

float sfz::MidiState::getPitchBend() const noexcept
{
    ASSERT(pitchEvents.size() > 0);
    return pitchEvents.back().value;
}

void sfz::MidiState::channelAftertouchEvent(int delay, float aftertouch) noexcept
{
    ASSERT(aftertouch >= -1.0f && aftertouch <= 1.0f);
    insertEventInVector(channelAftertouchEvents, delay, aftertouch);
    markForFlush(channelAftertouchFlushIndex, channelAftertouchEvents);
}

void sfz::MidiState::polyAftertouchEvent(int delay, int noteNumber, float aftertouch) noexcept
{
    ASSERT(aftertouch >= 0.0f && aftertouch <= 1.0f);
    if (noteNumber < 0 || noteNumber >= static_cast<int>(polyAftertouchEvents.size()))
        return;

    insertEventInVector(polyAftertouchEvents[noteNumber], delay, aftertouch);
    markForFlush(polyAftertouchFlushIndex + static_cast<size_t>(noteNumber), polyAftertouchEvents[noteNumber]);
}

float sfz::MidiState::getChannelAftertouch() const noexcept
{
    ASSERT(channelAftertouchEvents.size() > 0);
    return channelAftertouchEvents.back().value;
}

float sfz::MidiState::getPolyAftertouch(int noteNumber) const noexcept
{
    if (noteNumber < 0 || noteNumber > 127)
        return 0.0f;

    ASSERT(polyAftertouchEvents[noteNumber].size() > 0);
    return polyAftertouchEvents[noteNumber].back().value;
}

void sfz::MidiState::ccEvent(int delay, int ccNumber, float ccValue, bool ramp) noexcept
{
    auto& events = ccEvents[ccNumber];
    ccEvent(events, delay, ccNumber, ccValue, ramp);
    markForFlush(static_cast<size_t>(ccNumber), events);
}

void sfz::MidiState::ccEvent(EventVector& events, int delay, int ccNumber, float ccValue, bool ramp) const noexcept
{
    if (!ramp || ccNumber >= 128 || ccRampFrames <= 0) {
        insertEventInVector(events, delay, ccValue);
        return;
    }

    // Hold the current value until the event, then ramp to the new value.
    // A ramp in progress is cut where the new one starts.
    delay = clampDelay(delay);
    const float current = valueAt(events, delay);
    events.erase(absl::c_lower_bound(events, delay, MidiEventDelayComparator {}), events.end());
    if (events.size() + 2 > events.capacity()) {
        // As in insertEventInVector(). Only the per-note events can get there.
        events.back().value = ccValue;
        return;
    }
    events.push_back({ delay, current });
    events.push_back({ delay + ccRampFrames, ccValue });
}

void sfz::MidiState::resetCC(int ccNumber, float ccValue) noexcept
{
    ASSERT(ccNumber >= 0 && ccNumber < config::numCCs);
    ccEvents[ccNumber].assign(1, { 0, ccValue });
}

sfz::EventVector sfz::MidiState::makeEventVector(int samplesPerBlock)
{
    EventVector events;
    events.reserve(eventCapacity(samplesPerBlock));
    return events;
}

void sfz::MidiState::swapCCEvents(int ccNumber, EventVector& events) noexcept
{
    ASSERT(ccNumber >= 0 && ccNumber < config::numCCs);
    ASSERT(!events.empty());
    ccEvents[ccNumber].swap(events);
}

float sfz::MidiState::getCCValue(int ccNumber) const noexcept
{
    ASSERT(ccNumber >= 0 && ccNumber < config::numCCs);
    return ccEvents[ccNumber].back().value;
}

float sfz::MidiState::getCCValueAt(int ccNumber, int delay) const noexcept
{
    ASSERT(ccNumber >= 0 && ccNumber < config::numCCs);
    return eventValueAt(ccEvents[ccNumber], ccNumber, delay);
}

void sfz::MidiState::resetNoteStates() noexcept
{
    for (auto& velocity: lastNoteVelocities)
        velocity = 0.0f;

    absl::c_fill(lastNoteOffVelocities, 0.0f);
    velocityOverride = 0.0f;
    activeNotes = 0;
    internalClock = 0;
    lastNotePlayed = -1;
    lastKeyPlayed = -1;
    alternate = 1.0f;

    auto setEvents = [] (EventVector& events, float value) {
        events.clear();
        events.push_back({ 0, value });
    };

    setEvents(ccEvents[ExtendedCCs::noteOnVelocity], 0.0f);
    setEvents(ccEvents[ExtendedCCs::keyboardNoteNumber], 0.0f);
    setEvents(ccEvents[ExtendedCCs::unipolarRandom], 0.0f);
    setEvents(ccEvents[ExtendedCCs::bipolarRandom], 0.0f);
    setEvents(ccEvents[ExtendedCCs::keyboardNoteGate], 0.0f);
    setEvents(ccEvents[ExtendedCCs::alternate], 0.0f);

    absl::c_fill(heldNotes, 0);
    absl::c_fill(noteOnTimes, 0);
    absl::c_fill(noteOffTimes, 0);

    for (int note = 0; note < 128; ++note)
        startNote(note, absl::nullopt);
}

void sfz::MidiState::resetEventStates() noexcept
{
    auto clearEvents = [] (EventVector& events) {
        events.clear();
        events.push_back({ 0, 0.0f });
    };

    for (auto& events : ccEvents)
        clearEvents(events);

   for (auto& events : polyAftertouchEvents)
        clearEvents(events);

    clearEvents(pitchEvents);
    clearEvents(channelAftertouchEvents);
    resetPerNoteControllers();
    numToFlush = 0;
    markedForFlush.reset();
}

const sfz::EventVector& sfz::MidiState::getCCEvents(int ccIdx) const noexcept
{
    if (ccIdx < 0 || ccIdx >= config::numCCs)
        return nullEvent;

    return ccEvents[ccIdx];
}

const sfz::EventVector& sfz::MidiState::getPitchEvents() const noexcept
{
    return pitchEvents;
}

const sfz::EventVector& sfz::MidiState::getChannelAftertouchEvents() const noexcept
{
    return channelAftertouchEvents;
}

const sfz::EventVector& sfz::MidiState::getPolyAftertouchEvents(int noteNumber) const noexcept
{
    if (noteNumber < 0 || noteNumber > 127)
        return nullEvent;

    return polyAftertouchEvents[noteNumber];
}

int sfz::MidiState::getProgram() const noexcept
{
    return currentProgram;
}

void sfz::MidiState::programChangeEvent(int delay, int program) noexcept
{
    UNUSED(delay);
    ASSERT(program >= 0 && program <= 127);
    currentProgram = program;
}

int sfz::MidiState::getNoteKey(int noteNumber) const noexcept
{
    if (noteNumber < 0 || noteNumber > 127)
        return noteNumber;

    return perNoteStates[noteNumber].key;
}

absl::optional<float> sfz::MidiState::getNotePitch(int noteNumber) const noexcept
{
    if (noteNumber < 0 || noteNumber > 127 || !perNoteStates[noteNumber].hasPitch)
        return absl::nullopt;

    return perNoteStates[noteNumber].pitchEvents.back().value;
}

unsigned sfz::MidiState::getNoteOnCount(int noteNumber) const noexcept
{
    return noteNumber < 0 || noteNumber > 127 ? 0 : perNoteStates[noteNumber].noteOnCount;
}

sfz::TriggerEvent sfz::MidiState::getNoteOffEvent(int noteNumber) const noexcept
{
    return { TriggerEventType::NoteOff, noteNumber, getNoteVelocity(noteNumber),
        getNoteKey(noteNumber), getNotePitch(noteNumber) };
}

void sfz::MidiState::notePitchEvent(int delay, int noteNumber, float pitch, float previousPitch) noexcept
{
    if (noteNumber < 0 || noteNumber > 127)
        return;

    PerNoteState& note = perNoteStates[noteNumber];
    if (!note.hasPitch) {
        note.hasPitch = true;
        note.pitchEvents.assign(1, { 0, previousPitch });
    }

    insertEventInVector(note.pitchEvents, delay, pitch);
    perNoteToFlush.set(noteNumber);
}

void sfz::MidiState::perNotePitchBendEvent(int delay, int noteNumber, float pitchBendValue) noexcept
{
    ASSERT(pitchBendValue >= -1.0f && pitchBendValue <= 1.0f);
    if (noteNumber < 0 || noteNumber > 127)
        return;

    insertEventInVector(perNoteStates[noteNumber].pitchBendEvents, delay, pitchBendValue);
    perNoteToFlush.set(noteNumber);
}

void sfz::MidiState::perNoteCCEvent(int delay, int noteNumber, int ccNumber, float ccValue) noexcept
{
    ASSERT(ccNumber >= 0 && ccNumber < config::numCCs);
    if (noteNumber < 0 || noteNumber > 127 || ccNumber < 0 || ccNumber >= config::numCCs)
        return;

    PerNoteState& note = perNoteStates[noteNumber];
    int index = 0;
    while (index < note.numCCs && note.ccNumbers[index] != ccNumber)
        ++index;

    if (index < note.numCCs) {
        ccEvent(note.ccEvents[index], delay, ccNumber, ccValue);
        perNoteToFlush.set(noteNumber);
    } else if (index < config::maxPerNoteCCs) {
        // There is no value to start a ramp from: 0 would silence a note on
        // the first event of its volume
        note.ccNumbers[index] = static_cast<uint16_t>(ccNumber);
        note.ccEvents[index].assign(1, { 0, ccValue });
        note.numCCs++;
        totalPerNoteCCs++;
    }
}

void sfz::MidiState::resetPerNoteControllers(int noteNumber) noexcept
{
    if (noteNumber < 0 || noteNumber > 127)
        return;

    totalPerNoteCCs -= perNoteStates[noteNumber].numCCs;
    perNoteStates[noteNumber].numCCs = 0;
    perNoteStates[noteNumber].pitchBendEvents.assign(1, { 0, 0.0f });
}

void sfz::MidiState::resetPerNoteControllers() noexcept
{
    for (int note = 0; note < 128; ++note)
        resetPerNoteControllers(note);
}

float sfz::MidiState::getPerNoteCCValue(int noteNumber, int ccNumber) const noexcept
{
    const EventVector* events = getPerNoteCCEvents(noteNumber, ccNumber);
    return events ? events->back().value : 0.0f;
}

float sfz::MidiState::getPerNoteCCValueAt(int noteNumber, int ccNumber, int delay) const noexcept
{
    const EventVector* events = getPerNoteCCEvents(noteNumber, ccNumber);
    return events ? eventValueAt(*events, ccNumber, delay) : 0.0f;
}

float sfz::MidiState::getPerNotePitchBend(int noteNumber) const noexcept
{
    if (noteNumber < 0 || noteNumber > 127)
        return 0.0f;

    return perNoteStates[noteNumber].pitchBendEvents.back().value;
}

const sfz::EventVector* sfz::MidiState::getPerNoteCCEvents(int noteNumber, int ccNumber) const noexcept
{
    if (noteNumber < 0 || noteNumber > 127)
        return nullptr;

    const PerNoteState& note = perNoteStates[noteNumber];
    for (int i = 0; i < note.numCCs; ++i) {
        if (note.ccNumbers[i] == ccNumber)
            return &note.ccEvents[i];
    }

    return nullptr;
}

const sfz::EventVector& sfz::MidiState::getNotePitchEvents(int noteNumber) const noexcept
{
    if (noteNumber < 0 || noteNumber > 127)
        return nullEvent;

    return perNoteStates[noteNumber].pitchEvents;
}

const sfz::EventVector& sfz::MidiState::getCCEvents(int ccNumber, int noteNumber) const noexcept
{
    const EventVector& events = getCCEvents(ccNumber);
    const EventVector* noteEvents = getPerNoteCCEvents(noteNumber, ccNumber);
    return noteEvents ? mergeEvents(events, *noteEvents) : events;
}

const sfz::EventVector& sfz::MidiState::getPitchEvents(int noteNumber) const noexcept
{
    if (noteNumber < 0 || noteNumber > 127)
        return pitchEvents;

    const EventVector& noteEvents = perNoteStates[noteNumber].pitchBendEvents;
    if (noteEvents.size() == 1 && noteEvents.front().value == 0.0f)
        return pitchEvents;

    return mergeEvents(pitchEvents, noteEvents);
}

const sfz::EventVector& sfz::MidiState::mergeEvents(const EventVector& lhs, const EventVector& rhs) const noexcept
{
    mergedEvents.clear();
    auto left = lhs.begin();
    auto right = rhs.begin();
    while (left != lhs.end() || right != rhs.end()) {
        const int delay = right == rhs.end() ? left->delay
            : left == lhs.end()              ? right->delay
                                             : min(left->delay, right->delay);
        mergedEvents.push_back({ delay, valueAt(lhs, delay) + valueAt(rhs, delay) });
        if (left != lhs.end() && left->delay == delay)
            ++left;

        if (right != rhs.end() && right->delay == delay)
            ++right;
    }

    return mergedEvents;
}
