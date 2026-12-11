// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

/**
 * @file
 * @brief Single-producer/single-consumer ring buffer.
 */

#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <type_traits>

/**
 * @brief Lock-free SPSC ring for trivially copyable items.
 *
 * Safe to use between the real-time audio thread (producer) and the UI
 * thread (consumer), or the other way around. No allocation, no locking.
 * When full, pushes are dropped.
 */
template <typename T, size_t Capacity>
class SpscRing {
public:
    static_assert(std::is_trivially_copyable_v<T>, "SpscRing requires trivially copyable items");

    bool push(const T& value) noexcept
    {
        const size_t head = head_.load(std::memory_order_relaxed);
        const size_t tail = tail_.load(std::memory_order_acquire);
        if (head - tail >= Capacity)
            return false;

        buffer_[head % Capacity] = value;
        head_.store(head + 1, std::memory_order_release);
        return true;
    }

    //! Pop up to `maxItems` items into `out`; returns the number of items popped.
    size_t pop(T* out, size_t maxItems) noexcept
    {
        const size_t tail = tail_.load(std::memory_order_relaxed);
        const size_t head = head_.load(std::memory_order_acquire);
        const size_t count = std::min(maxItems, head - tail);
        for (size_t i = 0; i < count; ++i)
            out[i] = buffer_[(tail + i) % Capacity];

        tail_.store(tail + count, std::memory_order_release);
        return count;
    }

    size_t available() const noexcept
    {
        return head_.load(std::memory_order_acquire) - tail_.load(std::memory_order_acquire);
    }

private:
    std::atomic<size_t> head_ { 0 };
    std::atomic<size_t> tail_ { 0 };
    T buffer_[Capacity];
};
