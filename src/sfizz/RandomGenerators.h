// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "MathHelpers.h"
#include <cstdint>
#include <random>

namespace sfz {

/**
 * @brief Get a seed for one of several independent sequences.
 *
 * All the sequences of fast_rand follow the same cycle, so close seeds, or
 * seeds that come from another fast_rand, need this to give unrelated values.
 */
inline uint32_t mixSeed(uint32_t seed, uint32_t sequence = 0) noexcept
{
    seed += (sequence + 1) * 0x9e3779b9u;
    // Finalizer of MurmurHash3
    seed ^= seed >> 16;
    seed *= 0x85ebca6bu;
    seed ^= seed >> 13;
    seed *= 0xc2b2ae35u;
    seed ^= seed >> 16;
    return seed;
}

/**
 * @brief The random generators of a synth, for its audio thread.
 */
class RandomGenerators {
public:
    //! Restart all the sequences from a seed
    void seed(uint32_t seed) noexcept
    {
        event_.seed(mixSeed(seed, 0));
        noise_.seed(mixSeed(seed, 1));
        lfo_.seed(mixSeed(seed, 2));
        cc_.seed(mixSeed(seed, 3));
    }

    /**
     * @brief Get a value that an event or a new voice takes once, between min
     * and max.
     */
    float eventValue(float min, float max) noexcept
    {
        return fast_real_distribution<float> { min, max }(event_);
    }

    //! The same with whole numbers, up to max included
    int64_t eventInteger(int64_t min, int64_t max) noexcept
    {
        return std::uniform_int_distribution<int64_t> { min, max }(event_);
    }

    //! Get a value for the random extended CCs (CC135 and CC136)
    float ccValue(float min, float max) noexcept
    {
        return fast_real_distribution<float> { min, max }(cc_);
    }

    /**
     * @brief Get the seed of the noise that a voice plays.
     *
     * Each voice has its own noise, so its length does not change the other
     * random values.
     */
    uint32_t nextNoiseSeed() noexcept { return mixSeed(noise_()); }

    /**
     * @brief Get the seed of the values that a sample-and-hold LFO takes, which
     * has its own sequence for the same reason.
     */
    uint32_t nextLFOSeed() noexcept { return mixSeed(lfo_()); }

private:
    fast_rand event_;
    fast_rand cc_;
    fast_rand noise_;
    fast_rand lfo_;
};

} // namespace sfz
