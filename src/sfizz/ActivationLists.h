// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once

#include "Config.h"
#include <array>
#include <vector>

namespace sfz {

struct Layer;

/**
 * @brief The layers to look at for each kind of event, in the order of their
 * indices.
 *
 * The region of a layer decides which lists the layer is in, so take the layer
 * out before changing its region, and add it back after.
 */
struct ActivationLists {
    using LayerViewVector = std::vector<Layer*>;

    std::array<LayerViewVector, 128> lastKeyswitch;
    std::array<LayerViewVector, 128> downKeyswitch;
    std::array<LayerViewVector, 128> upKeyswitch;
    LayerViewVector previousKeyswitch;
    std::array<LayerViewVector, 128> note;
    std::array<LayerViewVector, config::numCCs> cc;

    void add(Layer& layer);
    void remove(Layer& layer) noexcept;

    /**
     * @brief Reserve room for `size` layers in the lists that a layer belongs to
     */
    void reserveFor(const Layer& layer, size_t size);
    /**
     * @brief Take the room of other lists, which are empty, where they have
     * more. Real-time safe.
     */
    void takeRoom(ActivationLists& other) noexcept;

private:
    /**
     * @brief Call f once on each list that the layer belongs to
     */
    template <class F>
    void forEachListOf(const Layer& layer, F&& f);
};

} // namespace sfz
