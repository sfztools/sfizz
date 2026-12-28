// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#pragma once
#include "Defaults.h"
#include "MathHelpers.h"
#include "Range.h"
#include "Tuning.h"
#include "sfizz_message.h"
#include <absl/strings/string_view.h>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace sfz {

class HostOptions;

/**
 * @brief The part of an option that does not depend on its type, for the
 * functions of the host, which find the options by path.
 */
class AnyHostOption {
public:
    AnyHostOption(const AnyHostOption&) = delete;
    AnyHostOption& operator=(const AnyHostOption&) = delete;

    absl::string_view path() const noexcept { return path_; }

    /**
     * @brief The bit of the option in the changes of HostOptions.
     */
    unsigned bit() const noexcept { return bit_; }

    virtual sfizz_value_t getValue() const noexcept = 0;

    /**
     * @brief Set the value, moved into the range of the option.
     *
     * @return @false if it does not have the type of the option, or if it is a
     * float but not a number, in which cases nothing changes
     */
    virtual bool setValue(sfizz_value_t value) noexcept = 0;

protected:
    AnyHostOption(HostOptions& options, absl::string_view path) noexcept;
    ~AnyHostOption() = default;

    void markChanged() noexcept { changed_.fetch_or(bit_, std::memory_order_release); }

private:
    const absl::string_view path_;
    std::atomic<unsigned>& changed_;
    const unsigned bit_;
};

/**
 * @brief An option of type bool, int32_t or float. Any thread can read and set
 * it.
 */
template <class T>
class HostOption final : public AnyHostOption {
    static_assert(std::is_same<T, bool>::value || std::is_same<T, int32_t>::value || std::is_same<T, float>::value,
        "A type that sfizz_set_option() takes");
    static_assert(std::atomic<T>::is_always_lock_free, "The audio thread must not wait");

public:
    HostOption(HostOptions& options, absl::string_view path, T defaultValue, Range<T> range) noexcept
        : AnyHostOption(options, path), range_(range), value_(defaultValue)
    {
    }

    HostOption(HostOptions& options, absl::string_view path, const OpcodeSpec<T>& spec) noexcept
        : HostOption(options, path, spec, spec.bounds)
    {
    }

    T get() const noexcept { return value_.load(std::memory_order_relaxed); }

    /**
     * @brief Set the value, moved into the range of the option.
     *
     * @return @false if it is not a number, in which case nothing changes
     */
    bool set(T value) noexcept
    {
        if constexpr (std::is_same<T, float>::value) {
            if (fp_isnan(value))
                return false;
        }

        value_.store(range_.clamp(value), std::memory_order_relaxed);
        markChanged();
        return true;
    }

    sfizz_value_t getValue() const noexcept override
    {
        if constexpr (std::is_same<T, bool>::value)
            return sfizz_value_bool(get());
        else if constexpr (std::is_same<T, int32_t>::value)
            return sfizz_value_int(get());
        else
            return sfizz_value_float(get());
    }

    bool setValue(sfizz_value_t value) noexcept override
    {
        if constexpr (std::is_same<T, bool>::value)
            return (value.type == 'T' || value.type == 'F') && set(value.type == 'T');
        else if constexpr (std::is_same<T, int32_t>::value)
            return value.type == 'i' && set(value.i);
        else
            return value.type == 'f' && set(value.f);
    }

private:
    const Range<T> range_;
    std::atomic<T> value_;
};

/**
 * @brief The engine options that the host sets by path, with
 * sfizz_set_option() or a message. Any thread can read and set them; the audio
 * thread takes the ones that changed at its next call.
 *
 * To add one, add it here, and let Synth::applyHostOptions() give its value to
 * the engine. This runs on the audio thread, so it must not allocate, load or
 * wait.
 */
class HostOptions {
    // Before the options, which register themselves here
    friend class AnyHostOption;
    // One bit of changed_ for each option, which the constructor of
    // AnyHostOption asserts. To have more, give each option an atomic flag of its
    // own instead of a bit, and link the options in a list for find() instead of
    // all_. The audio thread then reads every flag at each call, and
    // Synth::loadMapping() withdraws its two changes in two steps, between which
    // the audio thread can run.
    static constexpr size_t maxOptions = 32;
    std::array<AnyHostOption*, maxOptions> all_ {};
    size_t count_ { 0 };
    std::atomic<unsigned> changed_ { 0 };

public:
    HostOptions() = default;
    HostOptions(const HostOptions&) = delete;
    HostOptions& operator=(const HostOptions&) = delete;

    HostOption<bool> sustainCancelsRelease { *this, "/sustain_cancels_release", Default::sustainCancelsRelease };
    HostOption<bool> noteOffReleasesOldest { *this, "/note_off_releases_oldest", Default::noteOffReleasesOldest };
    HostOption<bool> legacyLevels { *this, "/legacy_levels", Default::legacyLevels };
    HostOption<float> minimumNoteDuration { *this, "/minimum_note_duration", Default::minimumNoteDuration };
    HostOption<int32_t> sampleQuality { *this, "/sample_quality", Default::sampleQuality };
    HostOption<int32_t> freewheelingSampleQuality { *this, "/freewheeling_sample_quality", Default::freewheelingSampleQuality };
    HostOption<int32_t> oscillatorQuality { *this, "/oscillator_quality", Default::oscillatorQuality };
    HostOption<int32_t> freewheelingOscillatorQuality { *this, "/freewheeling_oscillator_quality", Default::freewheelingOscillatorQuality };
    HostOption<float> volume { *this, "/volume", Default::globalVolume, Default::volume.bounds };
    HostOption<float> tuningFrequency { *this, "/tuning_frequency", Tuning::defaultTuningFrequency, { 1.0f, 20000.0f } };
    HostOption<int32_t> scalaRootKey { *this, "/scala_root_key", Tuning::defaultRootKey, { 0, 127 } };
    HostOption<float> stretchTuning { *this, "/stretch_tuning", 0.0f, { 0.0f, 1.0f } };
    HostOption<int32_t> retiringInstruments { *this, "/retiring/instruments", Default::retiringInstruments };
    HostOption<float> retiringSilenceLevel { *this, "/retiring/silence_level", Default::retiringSilenceLevel };
    HostOption<float> retiringSilenceTime { *this, "/retiring/silence_time", Default::retiringSilenceTime };
    HostOption<float> retiringMaxTail { *this, "/retiring/max_tail", Default::retiringMaxTail };
    HostOption<int32_t> randomSeed { *this, "/random_seed", Default::randomSeed };

    /**
     * @brief Find an option by path.
     *
     * @return null if there is no such option
     */
    AnyHostOption* find(absl::string_view path) const noexcept;

    /**
     * @brief Check if one of these options, given by their bits, has a change
     * that the audio thread did not see yet.
     */
    bool hasChanges(unsigned bits) const noexcept { return (changed_.load(std::memory_order_acquire) & bits) != 0; }

    /**
     * @brief Get the bits of the options that changed since the last call, on
     * the audio thread.
     */
    unsigned takeChanges() noexcept
    {
        if (changed_.load(std::memory_order_relaxed) == 0)
            return 0;

        return changed_.exchange(0, std::memory_order_acquire);
    }

    /**
     * @brief Take back the changes of these options that the audio thread did
     * not see yet.
     *
     * @return what to give to restoreChanges() to cancel this
     */
    unsigned withdrawChanges(unsigned bits) noexcept { return changed_.fetch_and(~bits, std::memory_order_acq_rel) & bits; }
    void restoreChanges(unsigned changes) noexcept { changed_.fetch_or(changes, std::memory_order_release); }
};

} // namespace sfz
