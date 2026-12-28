// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "sfizz_message.h"
#include <absl/strings/string_view.h>
#include <absl/types/optional.h>
#include <array>
#include <atomic>
#include <cstddef>
#include <initializer_list>

namespace sfz {

/**
 * @brief The engine options that the host sets by path, with
 * sfizz_set_option() or a message.
 *
 * To add one, add it here, give it a path and a range in hostOptionSpec(), and
 * let Synth::applyHostOption() give its value to the engine. This runs on the
 * audio thread, so it must not allocate, load or wait.
 */
enum class HostOption : unsigned {
    SustainCancelsRelease,
    LegacyLevels,
    MinimumNoteDuration,
    SampleQuality,
    FreewheelingSampleQuality,
    OscillatorQuality,
    FreewheelingOscillatorQuality,
    Volume,
    TuningFrequency,
    ScalaRootKey,
    StretchTuning,
    RetiringInstruments,
    RetiringSilenceLevel,
    RetiringSilenceTime,
    RetiringMaxTail,
    RandomSeed,
    Count
};

constexpr size_t numHostOptions = static_cast<size_t>(HostOption::Count);

struct HostOptionSpec {
    enum class Type { Bool, Int, Float };
    const char* path;
    Type type;
    float defaultValue;
    float lower;
    float upper;

    //! The closest value that the option can have.
    float adjust(float value) const noexcept;

    //! Convert between an option's stored float and a typed sfizz_value_t.
    sfizz_value_t toValue(float value) const noexcept;
    absl::optional<float> fromValue(sfizz_value_t value) const noexcept;
};

const HostOptionSpec& hostOptionSpec(HostOption option) noexcept;
absl::optional<HostOption> findHostOption(absl::string_view path) noexcept;

/**
 * @brief The values that the host gave to the options. Any thread can read and
 * set them; the audio thread takes the ones that changed at its next call.
 */
class HostOptions {
public:
    HostOptions() noexcept;

    float get(HostOption option) const noexcept
    {
        return values_[static_cast<size_t>(option)].load(std::memory_order_relaxed);
    }

    /**
     * @brief Set the value, moved into the range of the option.
     *
     * @return @false if it is not a number, in which case nothing changes
     */
    bool set(HostOption option, float value) noexcept;

    /**
     * @brief Check if one of these options has a change that the audio thread
     * did not see yet.
     */
    bool hasChanges(std::initializer_list<HostOption> options) const noexcept
    {
        return (changed_.load(std::memory_order_acquire) & bits(options)) != 0;
    }

    /**
     * @brief Call a function with each option that changed, on the audio thread.
     */
    template <class F>
    void takeChanged(F&& apply) noexcept
    {
        if (changed_.load(std::memory_order_relaxed) == 0)
            return;

        const unsigned changed = changed_.exchange(0, std::memory_order_acquire);
        for (size_t i = 0; i < numHostOptions; ++i) {
            const auto option = static_cast<HostOption>(i);
            if (changed & bit(option))
                apply(option);
        }
    }

    /**
     * @brief Take back the changes of these options that the audio thread did
     * not see yet.
     *
     * @return what to give to restoreChanges() to cancel this
     */
    unsigned withdrawChanges(std::initializer_list<HostOption> options) noexcept;
    void restoreChanges(unsigned changes) noexcept { changed_.fetch_or(changes, std::memory_order_release); }

private:
    static constexpr unsigned bit(HostOption option) noexcept { return 1u << static_cast<unsigned>(option); }
    static unsigned bits(std::initializer_list<HostOption> options) noexcept;
    static_assert(numHostOptions <= 32, "One bit for each option");

    std::array<std::atomic<float>, numHostOptions> values_;
    std::atomic<unsigned> changed_ { 0 };
};

} // namespace sfz
