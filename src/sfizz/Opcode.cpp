// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Opcode.h"
#include "LFODescription.h"
#include "absl/strings/string_view.h"
#include "utility/StringViewHelpers.h"
#include "utility/Debug.h"
#include <absl/strings/ascii.h>
#include <absl/strings/match.h>
#include <absl/strings/str_cat.h>
#include <absl/strings/str_format.h>
#include <array>
#include <cmath>
#include <limits>
#include <iostream>
#include <cctype>
#include <cassert>

namespace sfz {

Opcode::Opcode(absl::string_view inputOpcode, absl::string_view inputValue)
    : name(trim(inputOpcode))
    , value(trim(inputValue))
    , category(identifyCategory(inputOpcode))
{
    size_t nextCharIndex { 0 };
    int parameterPosition { 0 };
    auto nextNumIndex = name.find_first_of("1234567890");
    while (nextNumIndex != name.npos) {
        const auto numLetters = nextNumIndex - nextCharIndex;
        parameterPosition += numLetters;
        lettersOnlyHash = hashNoAmpersand(name.substr(nextCharIndex, numLetters), lettersOnlyHash);
        nextCharIndex = name.find_first_not_of("1234567890", nextNumIndex);

        uint32_t returnedValue;
        const auto numDigits = (nextCharIndex == name.npos) ? name.npos : nextCharIndex - nextNumIndex;
        if (absl::SimpleAtoi(name.substr(nextNumIndex, numDigits), &returnedValue)) {
            lettersOnlyHash = hash("&", lettersOnlyHash);
            parameters.push_back(returnedValue);
        }

        nextNumIndex = name.find_first_of("1234567890", nextCharIndex);
    }

    if (nextCharIndex != name.npos)
        lettersOnlyHash = hashNoAmpersand(name.substr(nextCharIndex), lettersOnlyHash);
}

static absl::string_view extractBackInteger(absl::string_view opcodeName)
{
    size_t n = opcodeName.size();
    size_t i = n;
    while (i > 0 && absl::ascii_isdigit(opcodeName[i - 1])) --i;
    return opcodeName.substr(i);
}

std::string Opcode::getLetterOnlyName() const
{
    absl::string_view name { this->name };

    std::string letterOnlyName;
    letterOnlyName.reserve(name.size());

    bool charWasDigit = false;
    for (unsigned char c : name) {
        bool charIsDigit = absl::ascii_isdigit(c);

        if (!charIsDigit)
            letterOnlyName.push_back(c);
        else if (!charWasDigit)
            letterOnlyName.push_back('&');

        charWasDigit = charIsDigit;
    }

    return letterOnlyName;
}

std::string Opcode::getDerivedName(OpcodeCategory newCategory, unsigned number) const
{
    std::string derivedName(name);

    switch (category) {
    case kOpcodeNormal:
        break;
    case kOpcodeOnCcN:
    case kOpcodeCurveCcN:
    case kOpcodeStepCcN:
    case kOpcodeSmoothCcN:
        {
            // when the input is cc, first delete the suffix `_*cc`
            size_t pos = name.rfind('_');
            ASSERT(pos != name.npos);
            derivedName.resize(pos);
        }
        break;
    }

    // helper to extract the cc number optionally if the next part needs it
    auto ccNumberSuffix = [this, number]() -> std::string {
        return (number != ~0u) ? std::to_string(number) :
            std::string(extractBackInteger(name));
    };

    switch (newCategory) {
    case kOpcodeNormal:
        break;
    case kOpcodeOnCcN:
        absl::StrAppend(&derivedName, "_oncc", ccNumberSuffix());
        break;
    case kOpcodeCurveCcN:
        absl::StrAppend(&derivedName, "_curvecc", ccNumberSuffix());
        break;
    case kOpcodeStepCcN:
        absl::StrAppend(&derivedName, "_stepcc", ccNumberSuffix());
        break;
    case kOpcodeSmoothCcN:
        absl::StrAppend(&derivedName, "_smoothcc", ccNumberSuffix());
        break;
    }

    return derivedName;
}

std::string Opcode::toString(bool quote) const
{
    if (quote)
        return absl::StrCat(name, "=\"", value, "\"");
    else
        return absl::StrCat(name, "=", value);
}

OpcodeCategory Opcode::identifyCategory(absl::string_view name)
{
    OpcodeCategory category = kOpcodeNormal;

    if (!name.empty() && absl::ascii_isdigit(name.back())) {
        absl::string_view part = name;
        part.remove_suffix(extractBackInteger(name).size());
        if (absl::EndsWith(part, "_oncc") || absl::EndsWith(part, "_cc"))
            category = kOpcodeOnCcN;
        else if (absl::EndsWith(part, "_curvecc"))
            category = kOpcodeCurveCcN;
        else if (absl::EndsWith(part, "_stepcc"))
            category = kOpcodeStepCcN;
        else if (absl::EndsWith(part, "_smoothcc"))
            category = kOpcodeSmoothCcN;
    }

    return category;
}

template <typename T>
absl::optional<T> transformInt_(OpcodeSpec<T> spec, int64_t v)
{
    using Limits = std::numeric_limits<T>;

    if (v > static_cast<int64_t>(spec.bounds.getEnd())) {
        if (spec.flags & kEnforceUpperBound)
            return spec.bounds.getEnd();
        else if (!(spec.flags & kPermissiveUpperBound))
            return absl::nullopt;
    } else if (v < static_cast<int64_t>(spec.bounds.getStart())) {
        if (spec.flags & kEnforceLowerBound)
            return spec.bounds.getStart();
        else if (!(spec.flags & kPermissiveLowerBound))
            return absl::nullopt;
    }

    v = std::max<int64_t>(v, Limits::min());
    v = std::min<int64_t>(v, Limits::max());

    return static_cast<T>(v);
}

template <typename T>
absl::optional<T> readInt_(OpcodeSpec<T> spec, absl::string_view v)
{
    int64_t returnedValue;
    bool readValueSuccess = false;

    if (readLeadingInt(v, &returnedValue))
        readValueSuccess = true;

    if (!readValueSuccess && (spec.flags & kCanBeNote)) {
        if (absl::optional<uint8_t> noteValue = readNoteValue(v)) {
            returnedValue = *noteValue;
            readValueSuccess = true;
        }
    }

    if (!readValueSuccess)
        return absl::nullopt;

    return transformInt_(spec, returnedValue);
}

#define INSTANTIATE_FOR_INTEGRAL(T)                             \
    template <>                                                 \
    absl::optional<T> Opcode::readOptional(OpcodeSpec<T> spec, absl::string_view value)    \
    {                                                           \
        return readInt_<T>(spec, value);                               \
    }                                                                  \
    template <>                                                         \
    absl::optional<T> Opcode::transformOptional(OpcodeSpec<T> spec, int64_t value) \
    {                                                                   \
        return transformInt_<T>(spec, value);                           \
    }                                                                   \
    template <>                                                         \
    std::string Opcode::stringValue(OpcodeSpec<T> spec, T value)              \
    {                                                                   \
        return absl::StrCat(spec.denormalizeInput(value));              \
    }

INSTANTIATE_FOR_INTEGRAL(uint8_t)
INSTANTIATE_FOR_INTEGRAL(uint16_t)
INSTANTIATE_FOR_INTEGRAL(uint32_t)
INSTANTIATE_FOR_INTEGRAL(int8_t)
INSTANTIATE_FOR_INTEGRAL(int16_t)
INSTANTIATE_FOR_INTEGRAL(int32_t)
INSTANTIATE_FOR_INTEGRAL(int64_t)


template <typename T>
absl::optional<T> transformFloat_(OpcodeSpec<T> spec, T v)
{
    if (spec.flags & kWrapPhase)
        v = wrapPhase(v);

    if (v > spec.bounds.getEnd()) {
        if (spec.flags & kEnforceUpperBound)
            return spec.bounds.getEnd();
        else if (!(spec.flags & kPermissiveUpperBound))
            return absl::nullopt;
    } else if (v < spec.bounds.getStart()) {
        if (spec.flags & kEnforceLowerBound)
            return spec.bounds.getStart();
        else if (!(spec.flags & kPermissiveLowerBound))
            return absl::nullopt;
    }

    return spec.normalizeInput(v);
}

template <typename T>
absl::optional<T> readFloat_(OpcodeSpec<T> spec, absl::string_view v)
{
    T returnedValue;
    if (!readLeadingFloat(v, &returnedValue))
        return absl::nullopt;

    return transformFloat_(spec, returnedValue);
}

template <typename T>
std::string writeFloat_(OpcodeSpec<T> spec, T value)
{
    // Candidates for the text value, in order of preference
    std::array<T, 4> candidates {};
    candidates[0] = spec.denormalizeInput(value);
    size_t numCandidates = 1;

    if (spec.flags & kNormalizeMidi) {
        // Try the closest MIDI value first, then the exact denormalized one,
        // with and without undoing the gap filled when reading.
        const T midi = value * T(127);
        const bool gapFilled = (spec.flags & kFillGap) && value < T(1);
        candidates = { std::round(midi), midi, std::round(midi) - T(1), midi - T(1) };
        if (gapFilled)
            candidates = { std::round(midi) - T(1), midi - T(1), std::round(midi), midi };
        numCandidates = 4;
    }

    // Use the shortest representation which reads back to the same value
    constexpr int maxDigits = std::numeric_limits<T>::max_digits10;
    for (size_t i = 0; i < numCandidates; ++i) {
        for (int digits = 6; digits <= maxDigits; ++digits) {
            std::string text = absl::StrFormat("%.*g", digits, static_cast<double>(candidates[i]));
            const absl::optional<T> readBack = readFloat_(spec, text);
            if (readBack && *readBack == value)
                return text;
        }
    }

    return absl::StrFormat("%.*g", maxDigits, static_cast<double>(candidates[0]));
}

#define INSTANTIATE_FOR_FLOATING_POINT(T)                       \
    template <>                                                 \
    absl::optional<T> Opcode::readOptional(OpcodeSpec<T> spec, absl::string_view value)    \
    {                                                           \
        return readFloat_<T>(spec, value);                             \
    }                                                                   \
    template <>                                                         \
    absl::optional<T> Opcode::transformOptional(OpcodeSpec<T> spec, T value) \
    {                                                                   \
        return transformFloat_<T>(spec, value);                         \
    }                                                                   \
    template <>                                                         \
    std::string Opcode::stringValue(OpcodeSpec<T> spec, T value)              \
    {                                                                   \
        return writeFloat_<T>(spec, value);                             \
    }

INSTANTIATE_FOR_FLOATING_POINT(float)
INSTANTIATE_FOR_FLOATING_POINT(double)

absl::optional<uint8_t> readNoteValue(absl::string_view value)
{
    if (value.empty())
        return absl::nullopt;

    char noteLetter = absl::ascii_tolower(value.front());
    value.remove_prefix(1);
    if (noteLetter < 'a' || noteLetter > 'g')
        return absl::nullopt;

    constexpr int offsetsABCDEFG[] = { 9, 11, 0, 2, 4, 5, 7 };
    int noteNumber = offsetsABCDEFG[noteLetter - 'a'];

    ///
    absl::string_view validSharpLetters = "cdfga";
    absl::string_view validFlatLetters = "degab";

    ///
    std::pair<absl::string_view, int> flatSharpPrefixes[] = {
        {   "#", +1 },
        { (const char*)u8"♯", +1 },
        {   "b", -1 },
        { (const char*)u8"♭", -1 },
    };
    for (const auto& prefix : flatSharpPrefixes) {
        if (absl::StartsWith(value, prefix.first)) {
            if (prefix.second == +1) {
                if (validSharpLetters.find(noteLetter) == absl::string_view::npos)
                    return absl::nullopt;
            }
            else if (prefix.second == -1) {
                if (validFlatLetters.find(noteLetter) == absl::string_view::npos)
                    return absl::nullopt;
            }
            noteNumber += prefix.second;
            value.remove_prefix(prefix.first.size());
            break;
        }
    }

    int octaveNumber;
    if (!absl::SimpleAtoi(value, &octaveNumber))
        return absl::nullopt;

    noteNumber += (octaveNumber + 1) * 12;

    if (noteNumber < 0 || noteNumber >= 128)
        return absl::nullopt;

    return static_cast<uint8_t>(noteNumber);
}

#if defined(__cpp_lib_char8_t)
absl::optional<uint8_t> readNoteValue(std::u8string_view value)
{
    return readNoteValue(absl::string_view { reinterpret_cast<const char*>(value.data()), value.size() });
}
#endif

absl::optional<bool> readBoolean(absl::string_view value)
{
    // Cakewalk-style booleans, case-insensitive
    if (absl::EqualsIgnoreCase(value, "off"))
        return false;

    if (absl::EqualsIgnoreCase(value, "on"))
        return true;

    // ARIA-style booleans? (seen in egN_dynamic=1 for example)
    // TODO check this
    const OpcodeSpec<int64_t> fullInt64 { 0, Range<int64_t>::wholeRange(), 0 };
    const auto v = Opcode::readOptional(fullInt64, value);

    if (v)
        return v != 0;

    return absl::nullopt;
}

template <>
absl::optional<OscillatorEnabled> Opcode::readOptional(OpcodeSpec<OscillatorEnabled>, absl::string_view value)
{
    if (value == "auto")
        return OscillatorEnabled::Auto;

    auto v = readBoolean(value);
    if (!v)
        return absl::nullopt;

    return *v ? OscillatorEnabled::On : OscillatorEnabled::Off;
}

template <>
std::string Opcode::stringValue(OpcodeSpec<OscillatorEnabled>, OscillatorEnabled value)
{
    return std::string(opcodeValueText(value));
}

template <class E>
absl::optional<E> transformEnum_(OpcodeSpec<E> spec, int64_t value)
{
    OpcodeSpec<int64_t> intermediateSpec;
    intermediateSpec.defaultInputValue = static_cast<int64_t>(spec.defaultInputValue);
    intermediateSpec.bounds = spec.bounds.template to<int64_t>();
    intermediateSpec.flags = static_cast<int64_t>(spec.flags);
    absl::optional<int64_t> intermediateValue = transformInt_(intermediateSpec, value);
    if (!intermediateValue)
        return absl::nullopt;
    return static_cast<E>(*intermediateValue);
}

#define INSTANTIATE_FOR_ENUM(T)                                         \
    template <>                                                         \
    absl::optional<T> Opcode::transformOptional(OpcodeSpec<T> spec, int64_t value) \
    {                                                                   \
        return transformEnum_<T>(spec, static_cast<int64_t>(value));    \
    }

#define INSTANTIATE_WRITE_FOR_ENUM(T)                                   \
    INSTANTIATE_FOR_ENUM(T)                                             \
    template <>                                                         \
    std::string Opcode::stringValue(OpcodeSpec<T>, T value)                   \
    {                                                                   \
        return std::string(opcodeValueText(value));                     \
    }

template <>
absl::optional<Trigger> Opcode::readOptional(OpcodeSpec<Trigger>, absl::string_view value)
{
    switch (hash(value)) {
    case hash("attack"): return Trigger::attack;
    case hash("first"): return Trigger::first;
    case hash("legato"): return Trigger::legato;
    case hash("release"): return Trigger::release;
    case hash("release_key"): return Trigger::release_key;
    }

    return absl::nullopt;
}

INSTANTIATE_WRITE_FOR_ENUM(Trigger)

template <>
absl::optional<CrossfadeCurve> Opcode::readOptional(OpcodeSpec<CrossfadeCurve>, absl::string_view value)
{
    switch (hash(value)) {
    case hash("power"): return CrossfadeCurve::power;
    case hash("gain"): return CrossfadeCurve::gain;
    }

    return absl::nullopt;
}

INSTANTIATE_WRITE_FOR_ENUM(CrossfadeCurve)

template <>
absl::optional<OffMode> Opcode::readOptional(OpcodeSpec<OffMode>, absl::string_view value)
{
    switch (hash(value)) {
    case hash("fast"): return OffMode::fast;
    case hash("normal"): return OffMode::normal;
    case hash("time"): return OffMode::time;
    }

    return absl::nullopt;
}

INSTANTIATE_WRITE_FOR_ENUM(OffMode)

template <>
absl::optional<WidthLaw> Opcode::readOptional(OpcodeSpec<WidthLaw>, absl::string_view value)
{
    switch (hash(value)) {
    case hash("linear"): return WidthLaw::linear;
    case hash("power"): return WidthLaw::power;
    }

    return absl::nullopt;
}

INSTANTIATE_WRITE_FOR_ENUM(WidthLaw)

template <>
absl::optional<PanLaw> Opcode::readOptional(OpcodeSpec<PanLaw>, absl::string_view value)
{
    switch (hash(value)) {
    case hash("mma"): return PanLaw::mma;
    case hash("balance"): return PanLaw::balance;
    case hash("no_law"): return PanLaw::balance; // deprecated in ARIA, read as balance
    }

    return absl::nullopt;
}

INSTANTIATE_WRITE_FOR_ENUM(PanLaw)

template <>
absl::optional<FilterType> Opcode::readOptional(OpcodeSpec<FilterType>, absl::string_view value)
{
    switch (hash(value)) {
    case hash("lpf_1p"): return kFilterLpf1p;
    case hash("hpf_1p"): return kFilterHpf1p;
    case hash("lpf_2p"): return kFilterLpf2p;
    case hash("hpf_2p"): return kFilterHpf2p;
    case hash("bpf_2p"): return kFilterBpf2p;
    case hash("brf_2p"): return kFilterBrf2p;
    case hash("bpf_1p"): return kFilterBpf1p;
    case hash("brf_1p"): return kFilterBrf2p; // Sforzando does this
    // case hash("apf_1p"): return kFilterApf1p; // TODO: replace with the delay-less version later
    case hash("lpf_2p_sv"): return kFilterLpf2pSv;
    case hash("hpf_2p_sv"): return kFilterHpf2pSv;
    case hash("bpf_2p_sv"): return kFilterBpf2pSv;
    case hash("brf_2p_sv"): return kFilterBrf2pSv;
    case hash("lpf_4p"): return kFilterLpf4p;
    case hash("hpf_4p"): return kFilterHpf4p;
    case hash("lpf_6p"): return kFilterLpf6p;
    case hash("hpf_6p"): return kFilterHpf6p;
    case hash("pink"): return kFilterPink;
    case hash("lsh"): return kFilterLsh;
    case hash("hsh"): return kFilterHsh;
    case hash("bpk_2p"): //fallthrough
    case hash("pkf_2p"): //fallthrough
    case hash("peq"): return kFilterPeq;
    }

    return absl::nullopt;
}

INSTANTIATE_WRITE_FOR_ENUM(FilterType)

template <>
absl::optional<EqType> Opcode::readOptional(OpcodeSpec<EqType>, absl::string_view value)
{
    switch (hash(value)) {
    case hash("peak"): return kEqPeak;
    case hash("lshelf"): return kEqLshelf;
    case hash("hshelf"): return kEqHshelf;
    }

    return absl::nullopt;
}

INSTANTIATE_WRITE_FOR_ENUM(EqType)

template <>
absl::optional<VelocityOverride> Opcode::readOptional(OpcodeSpec<VelocityOverride>, absl::string_view value)
{
    switch (hash(value)) {
    case hash("current"): return VelocityOverride::current;
    case hash("previous"): return VelocityOverride::previous;
    }

    return absl::nullopt;
}

INSTANTIATE_WRITE_FOR_ENUM(VelocityOverride)

template <>
absl::optional<SelfMask> Opcode::readOptional(OpcodeSpec<SelfMask>, absl::string_view value)
{
    switch (hash(value)) {
    case hash("on"):
    case hash("mask"): return SelfMask::mask;
    case hash("off"): return SelfMask::dontMask;
    }

    return absl::nullopt;
}

INSTANTIATE_WRITE_FOR_ENUM(SelfMask)

template <>
absl::optional<LoopMode> Opcode::readOptional(OpcodeSpec<LoopMode>, absl::string_view value)
{
    switch (hash(value)) {
    case hash("no_loop"): return LoopMode::no_loop;
    case hash("one_shot"): return LoopMode::one_shot;
    case hash("loop_continuous"): return LoopMode::loop_continuous;
    case hash("loop_sustain"): return LoopMode::loop_sustain;
    }

    return absl::nullopt;
}

INSTANTIATE_WRITE_FOR_ENUM(LoopMode)

template <>
absl::optional<bool> Opcode::readOptional(OpcodeSpec<bool>, absl::string_view value)
{
    return readBoolean(value);
}

template <>
std::string Opcode::stringValue(OpcodeSpec<bool>, bool value)
{
    return value ? "on" : "off";
}

template <>
absl::optional<LFOWave> Opcode::readOptional(OpcodeSpec<LFOWave> spec, absl::string_view value)
{
    const OpcodeSpec<int> intSpec {
        static_cast<int>(spec.defaultInputValue),
        Range<int>(static_cast<int>(spec.bounds.getStart()), static_cast<int>(spec.bounds.getEnd())),
        0
    };

    if (auto intValue = readOptional(intSpec, value))
        return static_cast<LFOWave>(*intValue);

    return absl::nullopt;
}

INSTANTIATE_FOR_ENUM(LFOWave)

template <>
std::string Opcode::stringValue(OpcodeSpec<LFOWave>, LFOWave value)
{
    return absl::StrCat(static_cast<int>(value));
}

absl::string_view opcodeValueText(Trigger value)
{
    switch (value) {
    case Trigger::attack: return "attack";
    case Trigger::first: return "first";
    case Trigger::legato: return "legato";
    case Trigger::release: return "release";
    case Trigger::release_key: return "release_key";
    }

    return {};
}

absl::string_view opcodeValueText(LoopMode value)
{
    switch (value) {
    case LoopMode::no_loop: return "no_loop";
    case LoopMode::one_shot: return "one_shot";
    case LoopMode::loop_continuous: return "loop_continuous";
    case LoopMode::loop_sustain: return "loop_sustain";
    }

    return {};
}

absl::string_view opcodeValueText(OffMode value)
{
    switch (value) {
    case OffMode::fast: return "fast";
    case OffMode::normal: return "normal";
    case OffMode::time: return "time";
    }

    return {};
}

absl::string_view opcodeValueText(WidthLaw value)
{
    switch (value) {
    case WidthLaw::linear: return "linear";
    case WidthLaw::power: return "power";
    }

    return {};
}

absl::string_view opcodeValueText(PanLaw value)
{
    switch (value) {
    case PanLaw::mma: return "mma";
    case PanLaw::balance: return "balance";
    }

    return {};
}

absl::string_view opcodeValueText(VelocityOverride value)
{
    switch (value) {
    case VelocityOverride::current: return "current";
    case VelocityOverride::previous: return "previous";
    }

    return {};
}

absl::string_view opcodeValueText(CrossfadeCurve value)
{
    switch (value) {
    case CrossfadeCurve::gain: return "gain";
    case CrossfadeCurve::power: return "power";
    }

    return {};
}

absl::string_view opcodeValueText(SelfMask value)
{
    switch (value) {
    case SelfMask::mask: return "on";
    case SelfMask::dontMask: return "off";
    }

    return {};
}

absl::string_view opcodeValueText(OscillatorEnabled value)
{
    switch (value) {
    case OscillatorEnabled::Auto: return "auto";
    case OscillatorEnabled::On: return "on";
    case OscillatorEnabled::Off: return "off";
    }

    return {};
}

absl::string_view opcodeValueText(FilterType value)
{
    switch (value) {
    case kFilterLpf1p: return "lpf_1p";
    case kFilterHpf1p: return "hpf_1p";
    case kFilterLpf2p: return "lpf_2p";
    case kFilterHpf2p: return "hpf_2p";
    case kFilterBpf2p: return "bpf_2p";
    case kFilterBrf2p: return "brf_2p";
    case kFilterBpf1p: return "bpf_1p";
    case kFilterBrf1p: return "brf_1p";
    case kFilterApf1p: return "apf_1p";
    case kFilterLpf2pSv: return "lpf_2p_sv";
    case kFilterHpf2pSv: return "hpf_2p_sv";
    case kFilterBpf2pSv: return "bpf_2p_sv";
    case kFilterBrf2pSv: return "brf_2p_sv";
    case kFilterLpf4p: return "lpf_4p";
    case kFilterHpf4p: return "hpf_4p";
    case kFilterLpf6p: return "lpf_6p";
    case kFilterHpf6p: return "hpf_6p";
    case kFilterPink: return "pink";
    case kFilterLsh: return "lsh";
    case kFilterHsh: return "hsh";
    case kFilterPeq: return "peq";
    case kFilterBpf4p: return "bpf_4p";
    case kFilterBpf6p: return "bpf_6p";
    case kFilterNone: return "none";
    }

    return {};
}

absl::string_view opcodeValueText(EqType value)
{
    switch (value) {
    case kEqNone: return "none";
    case kEqPeak: return "peak";
    case kEqLshelf: return "lshelf";
    case kEqHshelf: return "hshelf";
    }

    return {};
}

} // namespace sfz

std::ostream &operator<<(std::ostream &os, const sfz::Opcode &opcode)
{
    return os << opcode.name << '=' << '"' << opcode.value << '"';
}
