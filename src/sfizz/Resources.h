// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "absl/types/optional.h"
#include <cstdint>
#include <memory>

namespace sfz {

struct SynthConfig;
class BufferPool;
class MidiState;
class FilePool;
class Tuning;
class StretchTuning;
class BeatClock;
class Metronome;
class Logger;
class RandomGenerators;

class Resources
{
public:
    Resources();
    explicit Resources(std::shared_ptr<FilePool> filePool);
    ~Resources();

    void setSampleRate(float samplerate);
    /**
     * @brief Set the block size, and size the buffer pool for it and the
     * largest oversampling factor.
     *
     * @param samplesPerBlock
     */
    void setSamplesPerBlock(int samplesPerBlock);
    bool setFreeWheeling(bool enabled) noexcept;
    /**
     * @brief Restart all the random sequences of the synth from a seed.
     */
    void setRandomSeed(uint32_t seed) noexcept;
    /**
     * @brief Clear resources that are related to a currently loaded SFZ file
     *
     */
    void clearNonState();
    /**
     * @brief Clear resources that are unrelated to the currently loaded SFZ file,
     *        i.e. midi state and beat clock.
     *
     */
    void clearState();

    #define ACCESSOR_RW(Accessor, RetTy) \
        RetTy const& Accessor() const noexcept; \
        RetTy& Accessor() noexcept { return const_cast<RetTy&>(const_cast<const Resources*>(this)->Accessor()); }

    ACCESSOR_RW(getSynthConfig, SynthConfig);
    ACCESSOR_RW(getBufferPool, BufferPool);
    ACCESSOR_RW(getMidiState, MidiState);
    ACCESSOR_RW(getFilePool, FilePool);
    ACCESSOR_RW(getTuning, Tuning);
    ACCESSOR_RW(getStretch, absl::optional<StretchTuning>);
    ACCESSOR_RW(getBeatClock, BeatClock);
    ACCESSOR_RW(getMetronome, Metronome);
    ACCESSOR_RW(getLogger, Logger);
    ACCESSOR_RW(getRandom, RandomGenerators);

    const std::shared_ptr<FilePool>& getFilePoolPtr() const noexcept;
    const std::shared_ptr<Logger>& getLoggerPtr() const noexcept;

    #undef ACCESSOR_RW

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace sfz
