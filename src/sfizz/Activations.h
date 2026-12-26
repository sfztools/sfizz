// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once

#include "BitArray.h"
#include "Config.h"
#include <absl/types/optional.h>
#include <absl/types/span.h>
#include <array>
#include <cstdint>
#include <vector>

namespace sfz {

class MidiState;
struct Layer;
struct Region;

/**
 * @brief The events that a layer has to look at
 */
struct LayerEvents {
    LayerEvents() = default;
    // None for a region without its sample, which never plays
    explicit LayerEvents(const Region& region) noexcept;

    BitArray<128> notes;
    BitArray<128> lastKeyswitches;
    // Even if the range of the keyswitches is empty
    bool usesLastKeyswitch { false };
    absl::optional<uint8_t> upKeyswitch;
    absl::optional<uint8_t> downKeyswitch;
    absl::optional<uint8_t> previousKeyswitch;
    BitArray<config::numCCs> ccs;
};

/**
 * @brief The layers to look at for each kind of event, in the order of their
 * indices, and the keyswitches of the layers.
 *
 * Each layer keeps the events it is listed for, so its region can change before
 * the lists do.
 */
class Activations {
public:
    using LayerViewVector = std::vector<Layer*>;

    absl::Span<Layer* const> forNote(int note) const noexcept { return notes_[note]; }
    absl::Span<Layer* const> forCC(int cc) const noexcept { return ccs_[cc]; }

    /**
     * @brief Switch the layers for a note on, before looking at which ones play
     *
     * @return whether the note is a new sw_last keyswitch
     */
    bool noteOn(int note) noexcept;
    /**
     * @brief Switch the layers for the next note, once the ones that this note
     * plays started
     */
    void setPreviousNote(int note) noexcept;
    /**
     * @brief Switch the layers for a note off, before looking at which ones play
     */
    void noteOff(int note) noexcept;

    /**
     * @brief Whether a note is an sw_last keyswitch for some layer
     */
    bool isLastKeyswitch(int note) const noexcept { return !lastKeyswitch_[note].empty(); }
    /**
     * @brief The active sw_last keyswitch, from sw_default or the notes
     */
    absl::optional<uint8_t> getCurrentSwitch() const noexcept { return currentSwitch_; }
    /**
     * @brief Set the active sw_last keyswitch, before listing the layers
     */
    void setCurrentSwitch(uint8_t note) noexcept { currentSwitch_ = note; }

    /**
     * @brief List a layer for the events of its region, after any change to the
     * region or for a new layer. This only touches the lists which differ. It can
     * allocate.
     *
     * If the keyswitches changed, the layer starts from the current ones.
     *
     * @param pressedKeys where to find the keys which are down, for sw_down and
     *                    sw_up, on the audio thread; null when loading a file
     */
    void update(Layer& layer, const MidiState* pressedKeys = nullptr);

    /**
     * @brief Take over the keyswitches that the player used in the previous
     * version of the same file. The sw_last keyswitch replaces sw_default if a
     * layer still uses it. The layers follow with resetKeyswitches().
     * Real-time safe.
     */
    void keepKeyswitches(const Activations& previous) noexcept;

    /**
     * @brief Switch a listed layer according to the current keyswitches.
     * Real-time safe.
     *
     * @param pressedKeys where to find the keys which are down, for sw_down and
     *                    sw_up, on the audio thread; null when loading a file
     */
    void resetKeyswitches(Layer& layer, const MidiState* pressedKeys) noexcept;

private:
    std::array<LayerViewVector, 128> notes_;
    std::array<LayerViewVector, 128> lastKeyswitch_;
    std::array<LayerViewVector, 128> upKeyswitch_;
    std::array<LayerViewVector, 128> downKeyswitch_;
    LayerViewVector previousKeyswitch_;
    std::array<LayerViewVector, config::numCCs> ccs_;
    absl::optional<uint8_t> currentSwitch_;
    // The last sw_last keyswitch that the player pressed. It differs from the
    // current one if the file was reloaded without this keyswitch: it comes
    // back if a later version has it again.
    absl::optional<uint8_t> playedSwitch_;
    absl::optional<uint8_t> previousNote_;
};

} // namespace sfz
