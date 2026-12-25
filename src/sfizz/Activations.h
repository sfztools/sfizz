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

struct Layer;
struct Region;

/**
 * @brief The events that a layer has to look at
 */
struct LayerEvents {
    LayerEvents() = default;
    explicit LayerEvents(const Region& region) noexcept;

    BitArray<128> notes;
    BitArray<128> lastKeyswitches;
    absl::optional<uint8_t> upKeyswitch;
    absl::optional<uint8_t> downKeyswitch;
    absl::optional<uint8_t> previousKeyswitch;
    BitArray<config::numCCs> ccs;
};

/**
 * @brief The layers to look at for each kind of event, in the order of their
 * indices.
 *
 * Each layer keeps the events it is listed for, so its region can change before
 * the lists do.
 */
struct Activations {
    using LayerViewVector = std::vector<Layer*>;

    std::array<LayerViewVector, 128> lastKeyswitch;
    std::array<LayerViewVector, 128> downKeyswitch;
    std::array<LayerViewVector, 128> upKeyswitch;
    LayerViewVector previousKeyswitch;

    absl::Span<Layer* const> forNote(int number) const noexcept { return note[number]; }
    absl::Span<Layer* const> forCC(int number) const noexcept { return cc[number]; }

    /**
     * @brief List a layer for the events of its region, after any change to the
     * region or for a new layer. This only touches the lists which differ. It can
     * allocate.
     */
    void update(Layer& layer);

private:
    std::array<LayerViewVector, 128> note;
    std::array<LayerViewVector, config::numCCs> cc;
};

} // namespace sfz
