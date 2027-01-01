// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "Region.h"
#include "Config.h"
#include "TriggerEvent.h"
#include "utility/NumericId.h"
#include "utility/LeakDetector.h"
#include <absl/strings/string_view.h>
#include <utility>
#include <string>
#include <vector>
#include <bitset>
#include <memory>

namespace sfz {
struct Region;
class MidiState;

struct Layer {
public:
    /**
     * @brief Initialize a layer based on a new default region.
     */
    Layer(int regionNumber, absl::string_view defaultPath, const MidiState& midiState);

    /**
     * @brief Initialize a layer based on a copy of the contents of a region.
     */
    Layer(const Region& region, const MidiState& midiState);

    ~Layer();

    /**
     * @brief Get the region that this layer operates on.
     */
    const Region& getRegion() const noexcept { return region_; }
    /**
     * @brief Get the region that this layer operates on.
     */
    Region& getRegion() noexcept { return region_; }

    /**
     * @brief Get the 0-based index of this layer/region in Synth (matches OSC /region<N>).
     */
    int getIndex() const noexcept { return index_; }

    /**
     * @brief Reset the activations to their initial states.
     */
    void initializeActivations();

    /**
     * @brief Make room for the delayed releases of the region, so that the
     * notes do not allocate.
     */
    void reserveDelayedReleases();

    /**
     * @brief Given the current midi state, is the region switched on?
     *
     * @return true
     * @return false
     */
    bool isSwitchedOn() const noexcept;
    /**
     * @brief Set the round robin position of the layer
     *
     * @param numNotes the number of notes that the layer saw in its key range
     */
    void setSequenceCounter(int numNotes) noexcept;
    /**
     * @brief Register a new note on event. The region may be switched on or off using keys so
     * this function updates the keyswitches state.
     *
     * @param event the note, which triggers the regions of its key
     * @param randValue a random value between 0 and 1 used to randomize a bit the region activations
     *                  and vary the samples
     * @return true if the region should trigger on this event.
     * @return false
     */
    bool registerNoteOn(const TriggerEvent& event, float randValue) noexcept;
    bool registerNoteOn(int noteNumber, float velocity, float randValue) noexcept
    {
        return registerNoteOn({ TriggerEventType::NoteOn, noteNumber, velocity }, randValue);
    }
    /**
     * @brief Register a new note off event. The region may be switched on or off using keys so
     * this function updates the keyswitches state.
     *
     * @param event the note, which triggers the regions of its key
     * @param randValue a random value between 0 and 1 used to randomize a bit the region activations
     *                  and vary the samples
     * @return true if the region should trigger on this event.
     * @return false
     */
    bool registerNoteOff(const TriggerEvent& event, float randValue) noexcept;
    bool registerNoteOff(int noteNumber, float velocity, float randValue) noexcept
    {
        return registerNoteOff({ TriggerEventType::NoteOff, noteNumber, velocity }, randValue);
    }
    /**
     * @brief Update the internal state of the layer with respect to CC events (sustain, CC
     *  switch, etc).
     *
     * @param ccNumber
     * @param ccValue
     * @return false
     */
    void updateCCState(int ccNumber, float ccValue) noexcept;
    /**
     * @brief Bring the switches of the layer in line with the current MIDI
     * state, when the instrument starts playing. Real-time safe.
     *
     * @param beatsPerMinute the current tempo
     */
    void syncWithMidiState(float beatsPerMinute) noexcept;
    /**
     * @brief Register a new CC event,. This method updates the internal CC state with respect
     * to CC events (sustain, CC switch, etc) and checks if the region should trigger on this
     * event.
     *
     * @param ccNumber
     * @param ccValue
     * @param randValue
     * @param extendedArg is used for special extendedCCs (eg. polyaftertouch to represent note num, etc)
     * @return true if the region should trigger on this event
     * @return false otherwise
     */
    bool registerCC(int ccNumber, float ccValue, float randValue, int extendedArg=-1) noexcept;
    /**
     * @brief Register a new pitch wheel event.
     *
     * @param pitch
     */
    void registerPitchWheel(float pitch) noexcept;
    /**
     * @brief Register a new aftertouch event.
     *
     * @param aftertouch
     */
    void registerAftertouch(float aftertouch) noexcept;
    /**
     * @brief Register tempo
     *
     * @param beatsPerMinute
     */
    void registerTempo(float beatsPerMinute) noexcept;
    /**
     * @brief Register program change
     *
     * @param secondsPerQuarter
     */
    void registerProgramChange(int program) noexcept;

    // Started notes
    bool sustainPressed_ { false };
    bool sostenutoPressed_ { false };
    std::vector<TriggerEvent> delayedSustainReleases_;
    std::vector<TriggerEvent> delayedSostenutoReleases_;
    void delaySustainRelease(const TriggerEvent& noteOff) noexcept;
    void delaySostenutoRelease(const TriggerEvent& noteOff) noexcept;
    void storeSostenutoNotes() noexcept;
    void removeFromSostenutoReleases(int noteNumber) noexcept;
    bool isNoteSustained(int noteNumber) const noexcept;
    bool isNoteSostenutoed(int noteNumber) const noexcept;

    const MidiState& midiState_;
    bool lastKeySwitched_ {};
    bool downKeySwitched_ {};
    bool upKeySwitched_ {};
    bool previousKeySwitched_ {};
    bool sequenceSwitched_ {};
    bool pitchSwitched_ {};
    bool programSwitched_ {};
    bool bpmSwitched_ {};
    bool aftertouchSwitched_ {};
    std::bitset<config::numCCs> ccSwitched_;

    int sequenceCounter_ { 0 };
    int index_ { 0 };

    Region region_;

    LEAK_DETECTOR(Layer);
};

} // namespace sfz
