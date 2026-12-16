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

/**
 * @brief The filters or the EQs of a region, which opcodes such as
 * fil&_gain or eq&_freq create as needed
 */
template <class E>
struct Family {
    std::vector<E> Region::*list;
    unsigned capacity;

    // The element of the opcode index, created if needed
    E* element(Region& region, const Opcode& opcode) const
    {
        const auto index = opcode.parameters.empty() ? 0 : opcode.parameters.front() - 1;
        if (!extendIfNecessary(region.*list, index + 1, capacity))
            return nullptr;

        return &(region.*list)[index];
    }
};

const Family<FilterDescription> filters { &Region::filters, Default::numFilters };
const Family<EQDescription> equalizers { &Region::equalizers, Default::numEQs };

// The name of an opcode of an element, such as fil2_gain for fil&_gain
std::string elementName(absl::string_view pattern, size_t index)
{
    const size_t position = pattern.find('&');
    return absl::StrCat(pattern.substr(0, position), index + 1, pattern.substr(position + 1));
}

/**
 * @brief A field of each filter or EQ, such as fil&_gain
 */
template <class E, class T, class F>
RegionOpcode elementValue(const Family<E>& family, absl::string_view pattern, F E::*member, const OpcodeSpec<T>& spec)
{
    return {
        { std::string(pattern) },
        [family, member, spec](Region& region, const Opcode& opcode) {
            E* element = family.element(region, opcode);
            if (!element)
                return ParseResult::UnknownOpcode;

            element->*member = opcode.read(spec);
            return ParseResult::Ok;
        },
        [family, pattern, member, spec](const Region& region, OpcodeWriter& writer) {
            const std::vector<E>& list = region.*(family.list);
            for (size_t i = 0; i < list.size(); ++i)
                writer.field(elementName(pattern, i), spec, list[i].*member);
        },
    };
}

/**
 * @brief The type of each filter or EQ, always written as it creates them
 */
template <class E, class T>
RegionOpcode elementType(const Family<E>& family, absl::string_view pattern, T E::*member, const OpcodeSpec<T>& spec)
{
    return {
        { std::string(pattern) },
        [family, member, spec](Region& region, const Opcode& opcode) {
            E* element = family.element(region, opcode);
            if (!element)
                return ParseResult::UnknownOpcode;

            return readInto(element->*member, opcode, spec);
        },
        [family, pattern, member, spec](const Region& region, OpcodeWriter& writer) {
            const std::vector<E>& list = region.*(family.list);
            for (size_t i = 0; i < list.size(); ++i)
                writer.value(elementName(pattern, i), spec, list[i].*member);
        },
    };
}

/**
 * @brief Per-CC modifiers of a field of each filter or EQ, with a curve,
 * such as fil&_veltrack_oncc& and fil&_veltrack_curvecc&
 */
template <class E, class T>
RegionOpcode elementModifiers(const Family<E>& family, absl::string_view stem,
    CCMap<ModifierCurvePair<T>> E::*member, const OpcodeSpec<T>& spec)
{
    return {
        { absl::StrCat(stem, "_oncc&"), absl::StrCat(stem, "_curvecc&") },
        [family, member, spec](Region& region, const Opcode& opcode) {
            E* element = family.element(region, opcode);
            const auto cc = opcode.parameters.back();
            if (!element || cc >= config::numCCs)
                return ParseResult::UnknownOpcode;

            if (absl::EndsWith(opcode.name, absl::StrCat("_curvecc", cc)))
                (element->*member)[cc].curve = opcode.read(Default::curveCC);
            else
                (element->*member)[cc].modifier = opcode.read(spec);

            return ParseResult::Ok;
        },
        [family, stem, member, spec](const Region& region, OpcodeWriter& writer) {
            const std::vector<E>& list = region.*(family.list);
            for (size_t i = 0; i < list.size(); ++i) {
                const std::string name = elementName(stem, i);
                writer.modifierCurveMap(absl::StrCat(name, "_oncc"), absl::StrCat(name, "_curvecc"),
                    spec, list[i].*member, ModifierCurvePair<T> { spec, Default::curveCC });
            }
        },
    };
}

/**
 * @brief One of the envelopes of a region, such as the pitch envelope set by
 * the pitcheg_ opcodes
 */
struct Envelope {
    absl::string_view prefix;
    //! The envelope, created with its connection if needed
    EGDescription& (*get)(Region&);
    //! The envelope if the region has it
    const EGDescription* (*view)(const Region&);
    //! The envelope of a new region, to which the values are compared
    EGDescription reference;
};

const std::vector<Envelope>& envelopes()
{
    static const std::vector<Envelope> list {
        {
            "ampeg_",
            [](Region& region) -> EGDescription& { return region.amplitudeEG; },
            [](const Region& region) -> const EGDescription* { return &region.amplitudeEG; },
            [] {
                EGDescription reference;
                reference.release = Default::egRelease;
                return reference;
            }(),
        },
        {
            "pitcheg_",
            [](Region& region) -> EGDescription& {
                region.getOrCreateConnection(
                    ModKey::createNXYZ(ModId::PitchEG, region.id),
                    ModKey::createNXYZ(ModId::Pitch, region.id));
                if (!region.pitchEG)
                    region.pitchEG = EGDescription();

                return *region.pitchEG;
            },
            [](const Region& region) { return region.pitchEG ? &*region.pitchEG : nullptr; },
            EGDescription(),
        },
        {
            "fileg_",
            [](Region& region) -> EGDescription& {
                region.getOrCreateConnection(
                    ModKey::createNXYZ(ModId::FilEG, region.id),
                    ModKey::createNXYZ(ModId::FilCutoff, region.id, 0));
                if (!region.filterEG)
                    region.filterEG = EGDescription();

                return *region.filterEG;
            },
            [](const Region& region) { return region.filterEG ? &*region.filterEG : nullptr; },
            EGDescription(),
        },
    };
    return list;
}

/**
 * @brief A field of an envelope, such as pitcheg_attack, written when it
 * differs from the envelope of a new region
 */
template <class T>
RegionOpcode envelopeValue(const Envelope& envelope, absl::string_view param, T EGDescription::*member, const OpcodeSpec<T>& spec)
{
    const std::string name = absl::StrCat(envelope.prefix, param);
    return {
        { name },
        [&envelope, member, spec](Region& region, const Opcode& opcode) {
            envelope.get(region).*member = opcode.read(spec);
            return ParseResult::Ok;
        },
        [&envelope, name, member, spec](const Region& region, OpcodeWriter& writer) {
            if (const EGDescription* eg = envelope.view(region))
                writer.changed(name, spec, eg->*member, envelope.reference.*member);
        },
    };
}

/**
 * @brief Per-CC modifiers of a field of an envelope, with a curve, such as
 * pitcheg_attack_oncc& and pitcheg_attack_curvecc&
 */
RegionOpcode envelopeModifiers(const Envelope& envelope, absl::string_view param,
    CCMap<ModifierCurvePair<float>> EGDescription::*member, const OpcodeSpec<float>& spec)
{
    const std::string modifierPrefix = absl::StrCat(envelope.prefix, param, "_oncc");
    const std::string curvePrefix = absl::StrCat(envelope.prefix, param, "_curvecc");
    return {
        { absl::StrCat(modifierPrefix, "&"), absl::StrCat(curvePrefix, "&") },
        [&envelope, member, spec](Region& region, const Opcode& opcode) {
            const auto cc = opcode.parameters.back();
            if (cc >= config::numCCs)
                return ParseResult::UnknownOpcode;

            ModifierCurvePair<float>& pair = (envelope.get(region).*member)[cc];
            if (absl::EndsWith(opcode.name, absl::StrCat("_curvecc", cc)))
                pair.curve = opcode.read(Default::curveCC);
            else
                pair.modifier = opcode.read(spec);

            return ParseResult::Ok;
        },
        [&envelope, modifierPrefix, curvePrefix, member, spec](const Region& region, OpcodeWriter& writer) {
            if (const EGDescription* eg = envelope.view(region))
                writer.modifierCurveMap(modifierPrefix, curvePrefix, spec, eg->*member,
                    ModifierCurvePair<float> { spec, Default::curveCC });
        },
    };
}

void addEnvelopeOpcodes(std::vector<RegionOpcode>& opcodes, const Envelope& envelope)
{
    const std::vector<RegionOpcode> list {
        envelopeValue(envelope, "delay", &EGDescription::delay, Default::egTime),
        envelopeValue(envelope, "start", &EGDescription::start, Default::egPercent),
        envelopeValue(envelope, "attack", &EGDescription::attack, Default::egTime),
        envelopeValue(envelope, "hold", &EGDescription::hold, Default::egTime),
        envelopeValue(envelope, "decay", &EGDescription::decay, Default::egTime),
        envelopeValue(envelope, "sustain", &EGDescription::sustain, Default::egPercent),
        envelopeValue(envelope, "release", &EGDescription::release, Default::egRelease),
        envelopeValue(envelope, "veltodelay", &EGDescription::vel2delay, Default::egTimeMod), // also vel2delay
        envelopeValue(envelope, "veltoattack", &EGDescription::vel2attack, Default::egTimeMod), // also vel2attack
        envelopeValue(envelope, "veltohold", &EGDescription::vel2hold, Default::egTimeMod), // also vel2hold
        envelopeValue(envelope, "veltodecay", &EGDescription::vel2decay, Default::egTimeMod), // also vel2decay
        envelopeValue(envelope, "veltosustain", &EGDescription::vel2sustain, Default::egPercentMod), // also vel2sustain
        envelopeValue(envelope, "veltorelease", &EGDescription::vel2release, Default::egTimeMod), // also vel2release
        envelopeModifiers(envelope, "delay", &EGDescription::ccDelay, Default::egTimeMod), // also delaycc&
        envelopeModifiers(envelope, "start", &EGDescription::ccStart, Default::egPercentMod), // also startcc&
        envelopeModifiers(envelope, "attack", &EGDescription::ccAttack, Default::egTimeMod), // also attackcc&
        envelopeModifiers(envelope, "hold", &EGDescription::ccHold, Default::egTimeMod), // also holdcc&
        envelopeModifiers(envelope, "decay", &EGDescription::ccDecay, Default::egTimeMod), // also decaycc&
        envelopeModifiers(envelope, "sustain", &EGDescription::ccSustain, Default::egPercentMod), // also sustaincc&
        envelopeModifiers(envelope, "release", &EGDescription::ccRelease, Default::egTimeMod), // also releasecc&
        {
            { absl::StrCat(envelope.prefix, "dynamic") },
            [&envelope](Region& region, const Opcode& opcode) {
                return readInto(envelope.get(region).dynamic, opcode, Default::egDynamic);
            },
            [&envelope](const Region& region, OpcodeWriter& writer) {
                if (const EGDescription* eg = envelope.view(region))
                    writer.changed(absl::StrCat(envelope.prefix, "dynamic"), Default::egDynamic, eg->dynamic);
            },
        },
    };
    opcodes.insert(opcodes.end(), list.begin(), list.end());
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
        { "cutoff&", ModId::FilCutoff, Default::filterCutoffMod, RegionTarget::Filters }, // also cutoff_oncc&, cutoff_cc&, cutoff&_cc&
        { "resonance&", ModId::FilResonance, Default::filterResonanceMod, RegionTarget::Filters }, // also resonance_oncc&, resonance_cc&, resonance&_cc&
        { "fil&_gain", ModId::FilGain, Default::filterGainMod, RegionTarget::Filters }, // also fil_gain_oncc&
        { "eq&_bw", ModId::EqBandwidth, Default::eqBandwidthMod, RegionTarget::Equalizers }, // also eq&_bwcc&
        { "eq&_freq", ModId::EqFrequency, Default::eqFrequencyMod, RegionTarget::Equalizers }, // also eq&_freqcc&
        { "eq&_gain", ModId::EqGain, Default::eqGainMod, RegionTarget::Equalizers }, // also eq&_gaincc&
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
        [id, spec, elements = target.elements](Region& region, const Opcode& opcode) {
            if (elements == RegionTarget::None) {
                region.processGenericCc(opcode, spec, ModKey::createNXYZ(id, region.id));
                return ParseResult::Ok;
            }

            const auto index = opcode.parameters.front() - 1;
            const bool created = (elements == RegionTarget::Filters)
                ? filters.element(region, opcode) != nullptr
                : equalizers.element(region, opcode) != nullptr;
            if (!created)
                return ParseResult::UnknownOpcode;

            region.processGenericCc(opcode, spec, ModKey::createNXYZ(id, region.id, index));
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
        elementType(filters, "fil&_type", &FilterDescription::type, Default::filter), // also fil_type, filtype
        elementValue(filters, "cutoff&", &FilterDescription::cutoff, Default::filterCutoff), // also cutoff
        elementValue(filters, "resonance&", &FilterDescription::resonance, Default::filterResonance), // also resonance
        elementValue(filters, "fil&_gain", &FilterDescription::gain, Default::filterGain), // also fil_gain
        elementValue(filters, "fil&_keytrack", &FilterDescription::keytrack, Default::filterKeytrack), // also fil_keytrack
        elementValue(filters, "fil&_keycenter", &FilterDescription::keycenter, Default::key), // also fil_keycenter
        elementValue(filters, "fil&_veltrack", &FilterDescription::veltrack, Default::filterVeltrack), // also fil_veltrack
        elementModifiers(filters, "fil&_veltrack", &FilterDescription::veltrackCC, Default::filterVeltrackMod),
        elementValue(filters, "fil&_random", &FilterDescription::random, Default::filterRandom), // also fil_random, cutoff_random, cutoff&_random
        elementType(equalizers, "eq&_type", &EQDescription::type, Default::eq),
        elementValue(equalizers, "eq&_bw", &EQDescription::bandwidth, Default::eqBandwidth),
        elementValue(equalizers, "eq&_freq", &EQDescription::frequency, Default::eqFrequency),
        elementValue(equalizers, "eq&_gain", &EQDescription::gain, Default::eqGain),
        elementValue(equalizers, "eq&_veltofreq", &EQDescription::vel2frequency, Default::eqVel2Frequency), // also eq&_vel2freq
        elementValue(equalizers, "eq&_veltogain", &EQDescription::vel2gain, Default::eqVel2Gain), // also eq&_vel2gain
    };

    static const bool withFamilies = [] {
        for (const Envelope& envelope : envelopes())
            addEnvelopeOpcodes(opcodes, envelope);

        for (const RegionTarget& target : targets())
            opcodes.push_back(ccTarget(target));

        return true;
    }();
    (void)withFamilies;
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
