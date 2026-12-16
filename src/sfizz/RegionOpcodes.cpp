// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "RegionOpcodes.h"
#include "OpcodeWriter.h"
#include "utility/StringViewHelpers.h"
#include <absl/container/flat_hash_map.h>
#include <absl/strings/match.h>
#include <absl/strings/str_cat.h>
#include <vector>

namespace sfz {

namespace {

using ParseResult = Region::ParseResult;

// Like readInto() in Region.cpp: an unreadable value is reported, and keeps
// the default of the spec, or unsets an optional field
template <class T>
ParseResult readInto(T& field, const Opcode& opcode, OpcodeSpec<T> spec)
{
    const absl::optional<T> value = opcode.readOptional(spec);
    field = value.value_or(spec);
    return (!value && !opcode.value.empty()) ? ParseResult::UnknownValue : ParseResult::Ok;
}

template <class T>
ParseResult readInto(absl::optional<T>& field, const Opcode& opcode, OpcodeSpec<T> spec)
{
    field = opcode.readOptional(spec);
    return (!field && !opcode.value.empty()) ? ParseResult::UnknownValue : ParseResult::Ok;
}

/**
 * @brief A field read with Opcode::read(), which falls back to the default
 * of the spec for unreadable values
 */
template <class T, class F>
RegionOpcode value(absl::string_view name, F Region::*member, const OpcodeSpec<T>& spec)
{
    return {
        { std::string(name) },
        [member, spec](Region& region, const Opcode& opcode) {
            region.*member = opcode.read(spec);
            return ParseResult::Ok;
        },
        [name, member, spec](const Region& region, OpcodeWriter& writer) {
            writer.field(name, spec, region.*member);
        },
    };
}

/**
 * @brief An optional field read with Opcode::readOptional(), which unsets it
 * for unreadable values
 */
template <class T, class F>
RegionOpcode optionalValue(absl::string_view name, F Region::*member, const OpcodeSpec<T>& spec)
{
    return {
        { std::string(name) },
        [member, spec](Region& region, const Opcode& opcode) {
            region.*member = opcode.readOptional(spec);
            return ParseResult::Ok;
        },
        [name, member, spec](const Region& region, OpcodeWriter& writer) {
            writer.field(name, spec, region.*member);
        },
    };
}

/**
 * @brief An enumeration field, which reports unknown values and keeps the
 * default of the spec for them
 */
template <class T, class F>
RegionOpcode enumeration(absl::string_view name, F Region::*member, const OpcodeSpec<T>& spec)
{
    return {
        { std::string(name) },
        [member, spec](Region& region, const Opcode& opcode) {
            return readInto(region.*member, opcode, spec);
        },
        [name, member, spec](const Region& region, OpcodeWriter& writer) {
            writer.field(name, spec, region.*member);
        },
    };
}

/**
 * @brief Per-CC values of a field, such as delay_oncc&
 */
template <class T, class U>
RegionOpcode ccValues(absl::string_view name, CCMap<U> Region::*member, const OpcodeSpec<T>& spec)
{
    absl::string_view prefix = name;
    prefix.remove_suffix(1); // the & of the CC number
    return {
        { std::string(name) },
        [member, spec](Region& region, const Opcode& opcode) {
            const auto cc = opcode.parameters.back();
            if (cc >= config::numCCs)
                return ParseResult::UnknownOpcode;

            (region.*member)[cc] = opcode.read(spec);
            return ParseResult::Ok;
        },
        [prefix, member, spec](const Region& region, OpcodeWriter& writer) {
            writer.ccMap(prefix, "", spec, region.*member, static_cast<U>(static_cast<T>(spec)));
        },
    };
}

/**
 * @brief Per-CC modifiers of a field with a curve, such as
 * amp_veltrack_oncc& and amp_veltrack_curvecc&
 */
template <class T>
RegionOpcode ccModifiers(absl::string_view stem, CCMap<ModifierCurvePair<T>> Region::*member, const OpcodeSpec<T>& spec)
{
    const std::string modifierPrefix = absl::StrCat(stem, "_oncc");
    const std::string curvePrefix = absl::StrCat(stem, "_curvecc");
    return {
        { absl::StrCat(modifierPrefix, "&"), absl::StrCat(curvePrefix, "&") },
        [member, spec](Region& region, const Opcode& opcode) {
            const auto cc = opcode.parameters.back();
            if (cc >= config::numCCs)
                return ParseResult::UnknownOpcode;

            if (absl::EndsWith(opcode.name, absl::StrCat("_curvecc", cc)))
                (region.*member)[cc].curve = opcode.read(Default::curveCC);
            else
                (region.*member)[cc].modifier = opcode.read(spec);

            return ParseResult::Ok;
        },
        [modifierPrefix, curvePrefix, member, spec](const Region& region, OpcodeWriter& writer) {
            writer.modifierCurveMap(modifierPrefix, curvePrefix, spec, region.*member,
                ModifierCurvePair<T> { spec, Default::curveCC });
        },
    };
}

const std::vector<RegionTarget>& targets()
{
    static const std::vector<RegionTarget> list {
        { "oscillator_detune", ModId::OscillatorDetune, Default::oscillatorDetuneMod },
        { "oscillator_mod_depth", ModId::OscillatorModDepth, Default::oscillatorModDepthMod },
        { "volume", ModId::Volume, Default::volumeMod }, // also gain
        { "amplitude", ModId::Amplitude, Default::amplitudeMod },
        { "pan", ModId::Pan, Default::panMod },
        { "position", ModId::Position, Default::positionMod },
        { "width", ModId::Width, Default::widthMod },
        { "pitch", ModId::Pitch, Default::pitchMod }, // also tune
    };
    return list;
}

/**
 * @brief The opcodes that set a modulation target from a CC. The connections
 * are written with all the others, by Region::generateOpcodes().
 */
RegionOpcode ccTarget(const RegionTarget& target)
{
    const ModId id = target.id;
    const OpcodeSpec<float> spec = target.spec;
    return {
        {
            absl::StrCat(target.stem, "_oncc&"),
            absl::StrCat(target.stem, "_curvecc&"),
            absl::StrCat(target.stem, "_stepcc&"),
            absl::StrCat(target.stem, "_smoothcc&"),
        },
        [id, spec](Region& region, const Opcode& opcode) {
            region.processGenericCc(opcode, spec, ModKey::createNXYZ(id, region.id));
            return ParseResult::Ok;
        },
        [](const Region&, OpcodeWriter&) {},
    };
}

const std::vector<RegionOpcode>& table()
{
    // A function-local static, as the specs are globals of another file
    static std::vector<RegionOpcode> opcodes {
        value("sample_quality", &Region::sampleQuality, Default::sampleQuality),
        value("delay", &Region::delay, Default::delay),
        value("delay_random", &Region::delayRandom, Default::delayRandom),
        value("offset", &Region::offset, Default::offset),
        value("offset_random", &Region::offsetRandom, Default::offsetRandom),
        optionalValue("loop_count", &Region::loopCount, Default::loopCount),
        value("loop_crossfade", &Region::loopCrossfade, Default::loopCrossfade),
        value("oscillator_mode", &Region::oscillatorMode, Default::oscillatorMode),
        value("oscillator_multi", &Region::oscillatorMulti, Default::oscillatorMulti),
        value("oscillator_detune", &Region::oscillatorDetune, Default::oscillatorDetune),
        value("oscillator_mod_depth", &Region::oscillatorModDepth, Default::oscillatorModDepth),
        optionalValue("oscillator_quality", &Region::oscillatorQuality, Default::oscillatorQuality),
        value("group", &Region::group, Default::group),  // also also polyphony_group
        value("output", &Region::output, Default::output),
        optionalValue("off_by", &Region::offBy, Default::group),  // also also offby
        value("polyphony", &Region::polyphony, Default::polyphony),
        value("note_polyphony", &Region::notePolyphony, Default::notePolyphony),
        optionalValue("sw_up", &Region::upKeyswitch, Default::key),
        value("sustain_cc", &Region::sustainCC, Default::sustainCC),
        value("sostenuto_cc", &Region::sostenutoCC, Default::sostenutoCC),
        value("sustain_lo", &Region::sustainThreshold, Default::sustainThreshold),
        value("sostenuto_lo", &Region::sostenutoThreshold, Default::sostenutoThreshold),
        value("seq_length", &Region::sequenceLength, Default::sequence),
        value("volume", &Region::volume, Default::volume),  // also also gain
        value("amplitude", &Region::amplitude, Default::amplitude),
        value("pan", &Region::pan, Default::pan),
        value("position", &Region::position, Default::position),
        value("width", &Region::width, Default::width),
        value("amp_keycenter", &Region::ampKeycenter, Default::key),
        value("amp_keytrack", &Region::ampKeytrack, Default::ampKeytrack),
        value("amp_veltrack", &Region::ampVeltrack, Default::ampVeltrack),
        value("amp_random", &Region::ampRandom, Default::ampRandom),
        value("rt_decay", &Region::rtDecay, Default::rtDecay),
        value("global_amplitude", &Region::globalAmplitude, Default::amplitude),
        value("master_amplitude", &Region::masterAmplitude, Default::amplitude),
        value("group_amplitude", &Region::groupAmplitude, Default::amplitude),
        value("global_volume", &Region::globalVolume, Default::volume),
        value("master_volume", &Region::masterVolume, Default::volume),
        value("group_volume", &Region::groupVolume, Default::volume),
        value("pitch_keytrack", &Region::pitchKeytrack, Default::pitchKeytrack),
        value("pitch_veltrack", &Region::pitchVeltrack, Default::pitchVeltrack),
        value("pitch_random", &Region::pitchRandom, Default::pitchRandom),
        value("transpose", &Region::transpose, Default::transpose),
        value("pitch", &Region::pitch, Default::pitch),  // also also tune
        value("bend_up", &Region::bendUp, Default::bendUp),  // also also bendup
        value("bend_down", &Region::bendDown, Default::bendDown),  // also also benddown
        value("bend_step", &Region::bendStep, Default::bendStep),
        value("bend_smooth", &Region::bendSmooth, Default::smoothCC),
        value("sw_default", &Region::defaultSwitch, Default::key),
        enumeration("oscillator", &Region::oscillatorEnabled, Default::oscillator),
        enumeration("note_selfmask", &Region::selfMask, Default::selfMask),
        enumeration("rt_dead", &Region::rtDead, Default::rtDead),
        enumeration("sw_vel", &Region::velocityOverride, Default::velocityOverride),
        enumeration("sustain_sw", &Region::checkSustain, Default::checkSustain),
        enumeration("sostenuto_sw", &Region::checkSostenuto, Default::checkSostenuto),
        enumeration("trigger", &Region::trigger, Default::trigger),
        enumeration("pan_law", &Region::panLaw, Default::panLaw),
        enumeration("width_law", &Region::widthLaw, Default::widthLaw),
        enumeration("xf_keycurve", &Region::crossfadeKeyCurve, Default::crossfadeCurve),
        enumeration("xf_velcurve", &Region::crossfadeVelCurve, Default::crossfadeCurve),
        enumeration("xf_cccurve", &Region::crossfadeCCCurve, Default::crossfadeCurve),
        ccValues("delay_oncc&", &Region::delayCC, Default::delayMod), // also delay_cc&
        ccValues("offset_oncc&", &Region::offsetCC, Default::offsetMod), // also offset_cc&
        ccValues("end_oncc&", &Region::endCC, Default::sampleEndMod), // also end_cc&
        ccValues("loop_start_oncc&", &Region::loopStartCC, Default::loopMod), // also loop_start_cc&, loop_startcc&
        ccValues("loop_end_oncc&", &Region::loopEndCC, Default::loopMod), // also loop_end_cc&, loop_lengthcc&, loop_length_oncc&, loop_length_cc&
        ccModifiers("amp_veltrack", &Region::ampVeltrackCC, Default::ampVeltrackMod),
        ccModifiers("pitch_veltrack", &Region::pitchVeltrackCC, Default::pitchVeltrackMod),
    };

    static const bool withTargets = [] {
        for (const RegionTarget& target : targets())
            opcodes.push_back(ccTarget(target));

        return true;
    }();
    (void)withTargets;
    return opcodes;
}

} // namespace

const RegionTarget* findRegionTarget(ModId id)
{
    for (const RegionTarget& target : targets()) {
        if (target.id == id)
            return &target;
    }

    return nullptr;
}

absl::Span<const RegionOpcode> regionOpcodes()
{
    return table();
}

const RegionOpcode* findRegionOpcode(uint64_t lettersOnlyHash)
{
    static const absl::flat_hash_map<uint64_t, const RegionOpcode*> index = [] {
        absl::flat_hash_map<uint64_t, const RegionOpcode*> result;
        for (const RegionOpcode& opcode : table()) {
            for (const std::string& name : opcode.names)
                result.emplace(hash(name), &opcode);
        }

        return result;
    }();

    const auto it = index.find(lettersOnlyHash);
    return it == index.end() ? nullptr : it->second;
}

} // namespace sfz
