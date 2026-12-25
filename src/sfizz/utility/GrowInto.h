// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <algorithm>
#include <vector>

namespace sfz {

/**
 * @brief Replace a vector with a larger one, keeping the elements it has. The
 * audio thread can do it, as the control thread allocated and frees the memory.
 *
 * @param current the vector to replace. It stays if it is large enough.
 * @param larger the new vector. It gets what was replaced: the previous vector,
 *               and its own elements that the current ones take the place of.
 */
template <class T>
void growInto(std::vector<T>& current, std::vector<T>& larger) noexcept
{
    if (larger.size() <= current.size())
        return;

    std::swap_ranges(current.begin(), current.end(), larger.begin());
    current.swap(larger);
}

} // namespace sfz
