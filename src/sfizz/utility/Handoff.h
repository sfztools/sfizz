// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "Debug.h"
#include <atomic_queue/atomic_queue.h>
#include <atomic>
#include <memory>

namespace sfz {

/**
 * @brief Hands objects over from the control thread to the audio thread, and
 * back to the control thread for deletion.
 *
 * The control thread makes an object and publishes it, and the audio thread
 * takes it at its next call. An object that is published again before that
 * replaces the previous one. The audio thread owns what it takes, and gives it
 * back when it no longer uses it. It never allocates, frees or waits.
 *
 * The control thread has to call collect() before each object it publishes, so
 * that the objects given back do not pile up.
 *
 * @tparam T the type of the objects
 * @tparam Capacity how many objects can wait for deletion. The audio thread
 *                  can take two objects between two calls to collect(), and
 *                  give them back along with all the ones it kept before.
 */
template <class T, unsigned Capacity = 8>
class Handoff {
public:
    Handoff() = default;
    Handoff(const Handoff&) = delete;
    Handoff& operator=(const Handoff&) = delete;

    /**
     * @brief Delete the objects that the audio thread did not take, and the
     * ones it gave back. The audio thread must not run anymore.
     */
    ~Handoff()
    {
        takeBack();
        collect();
    }

    /**
     * @brief Publish an object, on the control thread. This deletes the
     * previous one if the audio thread did not take it.
     */
    void publish(std::unique_ptr<T> next)
    {
        std::unique_ptr<T> unused { pending_.exchange(next.release(), std::memory_order_acq_rel) };
    }

    /**
     * @brief Take back the published object, on the control thread.
     *
     * @return the object, or null if there is none or the audio thread took it
     */
    std::unique_ptr<T> takeBack() noexcept
    {
        return std::unique_ptr<T> { pending_.exchange(nullptr, std::memory_order_acq_rel) };
    }

    /**
     * @brief Delete the objects that the audio thread gave back, on the
     * control thread.
     */
    void collect()
    {
        T* object = nullptr;
        while (used_.try_pop(object))
            delete object;
    }

    /**
     * @brief Take the published object, on the audio thread, which then owns it.
     *
     * @return the object, or null if there is nothing new
     */
    T* take() noexcept
    {
        // Every event and block calls this and there is nearly never anything
        // new, so look before the exchange, which costs more
        if (pending_.load(std::memory_order_relaxed) == nullptr)
            return nullptr;

        return pending_.exchange(nullptr, std::memory_order_acq_rel);
    }

    /**
     * @brief Give an object back to the control thread, on the audio thread.
     */
    void giveBack(T* object) noexcept
    {
        // Deleting the object here instead would free memory on the audio thread
        const bool pushed = used_.try_push(object);
        ASSERT(pushed);
        (void)pushed;
    }

private:
    std::atomic<T*> pending_ { nullptr };
    atomic_queue::AtomicQueue2<T*, Capacity> used_;
};

} // namespace sfz
