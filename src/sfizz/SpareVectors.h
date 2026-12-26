// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include <cstddef>
#include <utility>
#include <vector>

namespace sfz {

/**
 * @brief Empty vectors with some capacity, made on the control thread, so that
 * the audio thread can add elements to its own vectors without allocating.
 */
template <class T>
class SpareVectors {
public:
    /**
     * @brief Replace the spares by `count` vectors with room for `capacity`
     * elements each. This allocates.
     */
    void reset(size_t count, size_t capacity)
    {
        vectors_.clear();
        vectors_.resize(count);
        for (std::vector<T>& vector : vectors_)
            vector.reserve(capacity);

        numLeft_ = count;
    }

    /**
     * @brief Make room for one more element in a vector, on the audio thread.
     * If the vector is full, its elements move to a spare one, and its previous
     * memory stays here until this object is destroyed.
     *
     * If no spare is left, or if it is too small, this does nothing: adding the
     * element then allocates.
     */
    void makeRoom(std::vector<T>& vector) { makeRoomFor(vector, vector.size() + 1); }

    /**
     * @brief Make room for some number of elements in total, like makeRoom()
     */
    void makeRoomFor(std::vector<T>& vector, size_t size)
    {
        if (size <= vector.capacity() || numLeft_ == 0)
            return;

        std::vector<T>& spare = vectors_[numLeft_ - 1];
        if (spare.capacity() < size)
            return;

        --numLeft_;
        for (T& element : vector)
            spare.push_back(std::move(element));

        vector.swap(spare);
        spare.clear();
    }

private:
    std::vector<std::vector<T>> vectors_;
    size_t numLeft_ { 0 };
};

} // namespace sfz
