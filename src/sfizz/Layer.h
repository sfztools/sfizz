// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "BitArray.h"
#include "Region.h"
#include "Config.h"
#include "utility/NumericId.h"
#include "utility/LeakDetector.h"
#include <absl/strings/string_view.h>
#include <atomic>
#include <utility>
#include <string>
#include <vector>
#include <bitset>
#include <memory>

namespace sfz {
struct Region;
class MidiState;
struct ModulationSet;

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
     * @brief Set the 0-based index of this layer/region in Synth after compaction.
     */
    void setIndex(int index) noexcept { index_ = index; }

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
     * @brief Set the last keyswitch played, for a region which has sw_last.
     */
    void registerLastKeyswitch(int noteNumber) noexcept;

    /**
     * @brief Set the switches for the keyswitches of the region, from the last
     * keyswitch played and the keys which are down.
     */
    void resetKeyswitches(absl::optional<uint8_t> currentSwitch) noexcept;

    /**
     * @brief Given the current midi state, is the region switched on?
     *
     * @return true
     * @return false
     */
    bool isSwitchedOn() const noexcept;
    /**
     * @brief Register a new note on event. The region may be switched on or off using keys so
     * this function updates the keyswitches state.
     *
     * @param noteNumber
     * @param velocity
     * @param randValue a random value between 0 and 1 used to randomize a bit the region activations
     *                  and vary the samples
     * @return true if the region should trigger on this event.
     * @return false
     */
    bool registerNoteOn(int noteNumber, float velocity, float randValue) noexcept;
    /**
     * @brief Register a new note off event. The region may be switched on or off using keys so
     * this function updates the keyswitches state.
     *
     * @param noteNumber
     * @param velocity
     * @param randValue a random value between 0 and 1 used to randomize a bit the region activations
     *                  and vary the samples
     * @return true if the region should trigger on this event.
     * @return false
     */
    bool registerNoteOff(int noteNumber, float velocity, float randValue) noexcept;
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
     * @param tempo the value given to registerTempo()
     */
    void syncWithMidiState(float tempo) noexcept;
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
     * @param secondsPerQuarter
     */
    void registerTempo(float secondsPerQuarter) noexcept;
    /**
     * @brief Register program change
     *
     * @param secondsPerQuarter
     */
    void registerProgramChange(int program) noexcept;

    // Started notes
    bool sustainPressed_ { false };
    bool sostenutoPressed_ { false };
    std::vector<std::pair<int, float>> delayedSustainReleases_;
    std::vector<std::pair<int, float>> delayedSostenutoReleases_;
    void delaySustainRelease(int noteNumber, float velocity) noexcept;
    void delaySostenutoRelease(int noteNumber, float velocity) noexcept;
    void storeSostenutoNotes() noexcept;
    void removeFromSostenutoReleases(int noteNumber) noexcept;
    bool isNoteSustained(int noteNumber) const noexcept;
    bool isNoteSostenutoed(int noteNumber) const noexcept;

    const MidiState& midiState_;
    bool keySwitched_ {};
    bool previousKeySwitched_ {};
    bool sequenceSwitched_ {};
    bool pitchSwitched_ {};
    bool programSwitched_ {};
    bool bpmSwitched_ {};
    bool aftertouchSwitched_ {};
    std::bitset<config::numCCs> ccSwitched_;

    // The voices which play the region. They go on after the layer is removed.
    void addVoice() const noexcept { numVoices_.fetch_add(1, std::memory_order_relaxed); }
    // The last thing that a voice does with the layer, which can then be freed
    void removeVoice() const noexcept { numVoices_.fetch_sub(1, std::memory_order_release); }
    bool hasVoices() const noexcept { return numVoices_.load(std::memory_order_acquire) > 0; }
    mutable std::atomic<int> numVoices_ { 0 };

    /**
     * @brief Take over from the layer that this one replaces: its position in
     * the sequence, its keyswitches, and the releases that a pedal delays.
     * Real-time safe.
     */
    void takeOver(const Layer& previous) noexcept;

    // The modulations of the region, which can be shared with others
    std::shared_ptr<ModulationSet> modulations;

    // The CCs that the region uses, as loaded: the control thread can't read
    // them from the region, which messages can change
    BitArray<config::numCCs> usedCCs;
    BitArray<128> pedalCCs;

    int sequenceCounter_ { 0 };
    int index_ { 0 };

    Region region_;

    LEAK_DETECTOR(Layer);
};

} // namespace sfz
