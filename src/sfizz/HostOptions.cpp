// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "HostOptions.h"
#include "Defaults.h"
#include "MathHelpers.h"
#include "Tuning.h"
#include <algorithm>
#include <cmath>
#include <type_traits>

namespace sfz {

template <class T>
static HostOptionSpec makeSpec(const char* path, const OpcodeSpec<T>& spec) noexcept
{
    using Type = HostOptionSpec::Type;
    const Type type = std::is_same<T, bool>::value ? Type::Bool
        : std::is_integral<T>::value ? Type::Int : Type::Float;
    return { path, type, static_cast<float>(T(spec)),
        static_cast<float>(spec.bounds.getStart()), static_cast<float>(spec.bounds.getEnd()) };
}

const HostOptionSpec& hostOptionSpec(HostOption option) noexcept
{
    using Type = HostOptionSpec::Type;
    // In the order of HostOption
    static const std::array<HostOptionSpec, numHostOptions> specs { {
        makeSpec("/sustain_cancels_release", Default::sustainCancelsRelease),
        makeSpec("/legacy_levels", Default::legacyLevels),
        makeSpec("/minimum_note_duration", Default::minimumNoteDuration),
        makeSpec("/sample_quality", Default::sampleQuality),
        makeSpec("/freewheeling_sample_quality", Default::freewheelingSampleQuality),
        makeSpec("/oscillator_quality", Default::oscillatorQuality),
        makeSpec("/freewheeling_oscillator_quality", Default::freewheelingOscillatorQuality),
        { "/volume", Type::Float, Default::globalVolume, Default::volume.bounds.getStart(), Default::volume.bounds.getEnd() },
        { "/tuning_frequency", Type::Float, Tuning::defaultTuningFrequency, 1.0f, 20000.0f },
        { "/scala_root_key", Type::Int, Tuning::defaultRootKey, 0.0f, 127.0f },
        { "/stretch_tuning", Type::Float, 0.0f, 0.0f, 1.0f },
        makeSpec("/retiring/instruments", Default::retiringInstruments),
        makeSpec("/retiring/silence_level", Default::retiringSilenceLevel),
        makeSpec("/retiring/silence_time", Default::retiringSilenceTime),
        makeSpec("/retiring/max_tail", Default::retiringMaxTail),
        makeSpec("/random_seed", Default::randomSeed),
    } };
    return specs[static_cast<size_t>(option)];
}

absl::optional<HostOption> findHostOption(absl::string_view path) noexcept
{
    for (size_t i = 0; i < numHostOptions; ++i) {
        const auto option = static_cast<HostOption>(i);
        if (path == hostOptionSpec(option).path)
            return option;
    }

    return absl::nullopt;
}

float HostOptionSpec::adjust(float value) const noexcept
{
    if (type == Type::Bool)
        return value != 0.0f ? 1.0f : 0.0f;

    value = std::max(lower, std::min(upper, value));
    return type == Type::Int ? std::round(value) : value;
}

sfizz_value_t HostOptionSpec::toValue(float value) const noexcept
{
    switch (type) {
    case Type::Bool:
        return sfizz_value_bool(value != 0.0f);
    case Type::Int:
        return sfizz_value_int(static_cast<int32_t>(value));
    case Type::Float:
        return sfizz_value_float(value);
    }

    return sfizz_value_float(value);
}

absl::optional<float> HostOptionSpec::fromValue(sfizz_value_t value) const noexcept
{
    if (type == Type::Float && value.type == 'f')
        return value.f;

    if (type == Type::Int && value.type == 'i')
        return static_cast<float>(value.i);

    if (type == Type::Bool && (value.type == 'T' || value.type == 'F'))
        return value.type == 'T' ? 1.0f : 0.0f;

    return absl::nullopt;
}

HostOptions::HostOptions() noexcept
{
    for (size_t i = 0; i < numHostOptions; ++i)
        values_[i].store(hostOptionSpec(static_cast<HostOption>(i)).defaultValue, std::memory_order_relaxed);
}

bool HostOptions::set(HostOption option, float value) noexcept
{
    if (fp_isnan(value))
        return false;

    values_[static_cast<size_t>(option)].store(hostOptionSpec(option).adjust(value), std::memory_order_relaxed);
    changed_.fetch_or(bit(option), std::memory_order_release);
    return true;
}

unsigned HostOptions::bits(std::initializer_list<HostOption> options) noexcept
{
    unsigned bits = 0;
    for (HostOption option : options)
        bits |= bit(option);

    return bits;
}

unsigned HostOptions::withdrawChanges(std::initializer_list<HostOption> options) noexcept
{
    const unsigned withdrawn = bits(options);
    return changed_.fetch_and(~withdrawn, std::memory_order_acq_rel) & withdrawn;
}

} // namespace sfz
