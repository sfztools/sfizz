// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Region.h"
#include "Defaults.h"
#include "Opcode.h"
#include "MathHelpers.h"
#include "RandomGenerators.h"
#include "utility/SwapAndPop.h"
#include "utility/StringViewHelpers.h"
#include "utility/Macros.h"
#include "utility/Debug.h"
#include "modulations/ModId.h"
#include "absl/strings/str_replace.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/match.h"
#include "absl/algorithm/container.h"
#include <cassert>

#include <utility>

namespace {

template <class T>
std::pair<absl::optional<T>, sfz::Region::ParseResult>
readOptionalChecked(const sfz::Opcode& opcode, sfz::OpcodeSpec<T> spec)
{
    auto value = opcode.readOptional(spec);
    auto status = (!value && !opcode.value.empty())
        ? sfz::Region::ParseResult::UnknownValue
        : sfz::Region::ParseResult::Ok;
    return { value, status };
}

template <class T>
std::pair<T, sfz::Region::ParseResult>
readChecked(const sfz::Opcode& opcode, sfz::OpcodeSpec<T> spec)
{
    auto [value, status] = readOptionalChecked(opcode, spec);
    return { value.value_or(spec), status };
}

template <class T>
sfz::Region::ParseResult
readInto(absl::optional<T>& dst, const sfz::Opcode& opcode, sfz::OpcodeSpec<T> spec)
{
    auto [value, status] = readOptionalChecked(opcode, spec);
    dst = value;
    return status;
}

template <class T>
sfz::Region::ParseResult
readInto(T& dst, const sfz::Opcode& opcode, sfz::OpcodeSpec<T> spec)
{
    auto [value, status] = readChecked(opcode, spec);
    dst = value;
    return status;
}

template <class T>
std::pair<absl::optional<T>, sfz::Region::ParseResult>
readNoteOptionalChecked(const sfz::Opcode& opcode, sfz::OpcodeSpec<T> spec)
{
    auto value = opcode.readOptional(spec);
    auto status = sfz::Region::ParseResult::Ok;
    if (!value && !opcode.value.empty()) {
        int64_t intValue;
        if (!readLeadingInt(opcode.value, &intValue) && !sfz::readNoteValue(opcode.value))
            status = sfz::Region::ParseResult::UnknownValue;
    }
    return { value, status };
}

template <class T>
sfz::Region::ParseResult
readNoteInto(T& dst, const sfz::Opcode& opcode, sfz::OpcodeSpec<T> spec)
{
    auto [value, status] = readNoteOptionalChecked(opcode, spec);
    dst = value.value_or(spec);
    return status;
}

} // namespace

template<class T>
bool extendIfNecessary(std::vector<T>& vec, unsigned size, unsigned defaultCapacity)
{
    if (size == 0)
        return false;

    if (vec.capacity() == 0)
        vec.reserve(defaultCapacity);

    if (vec.size() < size)
        vec.resize(size);

    return true;
}

sfz::Region::Region(int regionNumber, absl::string_view defaultPath)
: id{regionNumber}, defaultPath(defaultPath)
{
    gainToEffect.reserve(5); // sufficient room for main and fx1-4
    gainToEffect.push_back(1.0); // contribute 100% into the main bus

    // Default amplitude release
    amplitudeEG.release = Default::egRelease;
}

uint32_t sfz::Region::getMaxOffset() const noexcept
{
    uint64_t sumOffsetCC = offset + offsetRandom;
    for (const auto& offsets : offsetCC)
        sumOffsetCC += offsets.data.modifier;

    return static_cast<uint32_t>(Default::offsetMod.bounds.clamp(sumOffsetCC));
}

// Helper for ccN processing
#define case_any_ccN(x)        \
    case hash(x "_oncc&"):     \
    case hash(x "_curvecc&"):  \
    case hash(x "_stepcc&"):   \
    case hash(x "_smoothcc&")

sfz::Region::ParseResult sfz::Region::parseOpcode(const Opcode& rawOpcode, bool cleanOpcode)
{
    const Opcode opcode = cleanOpcode ? rawOpcode.cleanUp(kOpcodeScopeRegion) : rawOpcode;

    switch (opcode.lettersOnlyHash) {

    // Sound source: sample playback
    case hash("sample"):
        {
            const auto trimmedSample = trim(opcode.value);
            if (trimmedSample.empty())
                break;

            std::string filename;
            if (trimmedSample[0] == '*')
                filename = std::string(trimmedSample);
            else
                filename = absl::StrCat(defaultPath, absl::StrReplaceAll(trimmedSample, { { "\\", "/" } }));

            sampleId = FileId(std::move(filename), sampleId.isReverse());
        }
        break;
    case hash("sample_quality"):
        sampleQuality = opcode.read(Default::sampleQuality);
        break;
    case hash("direction"):
        sampleId = sampleId.reversed(opcode.value == "reverse");
        break;
    case hash("delay"):
        delay = opcode.read(Default::delay);
        break;
    case hash("delay_oncc&"): // also delay_cc&
        if (opcode.parameters.back() >= config::numCCs)
            return ParseResult::UnknownOpcode;

        delayCC[opcode.parameters.back()].modifier = opcode.read(Default::delayMod);
        break;
    case hash("delay_curvecc&"):
        if (opcode.parameters.back() >= config::numCCs)
            return ParseResult::UnknownOpcode;

        delayCC[opcode.parameters.back()].curve = opcode.read(Default::curveCC);
        delayCC[opcode.parameters.back()].curveExplicit = true;
        break;
    case hash("delay_random"):
        delayRandom = opcode.read(Default::delayRandom);
        break;
    case hash("offset"):
        offset = opcode.read(Default::offset);
        break;
    case hash("offset_random"):
        offsetRandom = opcode.read(Default::offsetRandom);
        break;
    case hash("offset_oncc&"): // also offset_cc&
        if (opcode.parameters.back() >= config::numCCs)
            return ParseResult::UnknownOpcode;

        offsetCC[opcode.parameters.back()].modifier = opcode.read(Default::offsetMod);
        break;
    case hash("offset_curvecc&"):
        if (opcode.parameters.back() >= config::numCCs)
            return ParseResult::UnknownOpcode;

        offsetCC[opcode.parameters.back()].curve = opcode.read(Default::curveCC);
        offsetCC[opcode.parameters.back()].curveExplicit = true;
        break;
    case hash("sync_beats"):
        syncBeats = opcode.read(Default::syncBeats);
        break;
    case hash("sync_offset"):
        syncOffset = opcode.read(Default::syncOffset);
        break;
    case hash("end"):
        sampleEnd = opcode.read(Default::sampleEnd);
        break;
    case hash("end_oncc&"): // also end_cc&
        if (opcode.parameters.back() > config::numCCs)
            return ParseResult::UnknownOpcode;

        endCC[opcode.parameters.back()] = opcode.read(Default::sampleEndMod);
        break;
    case hash("count"):
        sampleCount = opcode.readOptional(Default::sampleCount);
        loopMode = LoopMode::one_shot;
        break;
    case hash("loop_mode"): // also loopmode
        return readInto(loopMode, opcode, Default::loopMode);
    case hash("loop_end"): // also loopend
        loopRange.setEnd(opcode.read(Default::loopEnd));
        break;
    case hash("loop_count"):
        loopCount = opcode.readOptional(Default::loopCount);
        break;
    case hash("loop_start"): // also loopstart
        loopRange.setStart(opcode.read(Default::loopStart));
        break;
    case hash("loop_start_oncc&"): // also loop_start_cc&, loop_startcc&
        if (opcode.parameters.back() > config::numCCs)
            return ParseResult::UnknownOpcode;

        loopStartCC[opcode.parameters.back()] = opcode.read(Default::loopMod);
        break;
    case hash("loop_end_oncc&"): // also loop_end_cc&, loop_lengthcc&, loop_length_oncc&, loop_length_cc&
        if (opcode.parameters.back() > config::numCCs)
            return ParseResult::UnknownOpcode;

        loopEndCC[opcode.parameters.back()] = opcode.read(Default::loopMod);
        break;
    case hash("loop_crossfade"):
        loopCrossfade = opcode.read(Default::loopCrossfade);
        break;

    // Wavetable oscillator
    case hash("oscillator_phase"):
        {
            auto phase = opcode.read(Default::oscillatorPhase);
            oscillatorPhase = (phase >= 0) ? wrapPhase(phase) : -1.0f;
        }
        break;
    case hash("oscillator"):
        return readInto(oscillatorEnabled, opcode, Default::oscillator);
    case hash("oscillator_mode"):
        oscillatorMode = opcode.read(Default::oscillatorMode);
        break;
    case hash("oscillator_multi"):
        oscillatorMulti = opcode.read(Default::oscillatorMulti);
        break;
    case hash("oscillator_detune"):
        oscillatorDetune = opcode.read(Default::oscillatorDetune);
        break;
    case_any_ccN("oscillator_detune"):
        processGenericCc(opcode, Default::oscillatorDetuneMod,
            ModKey::createNXYZ(ModId::OscillatorDetune, id));
        break;
    case hash("oscillator_mod_depth"):
        oscillatorModDepth = opcode.read(Default::oscillatorModDepth);
        break;
    case_any_ccN("oscillator_mod_depth"):
        processGenericCc(opcode, Default::oscillatorModDepthMod,
            ModKey::createNXYZ(ModId::OscillatorModDepth, id));
        break;
    case hash("oscillator_quality"):
        oscillatorQuality = opcode.readOptional(Default::oscillatorQuality);
        break;

    // Instrument settings: voice lifecycle
    case hash("group"): // also polyphony_group
        group = opcode.read(Default::group);
        break;
    case hash("output"):
        output = opcode.read(Default::output);
        break;
    case hash("off_by"): // also offby
        offBy = opcode.readOptional(Default::group);
        break;
    case hash("off_mode"): // also offmode
        return readInto(offMode, opcode, Default::offMode);
    case hash("off_time"):
        offMode = OffMode::time;
        offTime = opcode.read(Default::offTime);
        break;
    case hash("off_shape"):
        offShape = opcode.readOptional(Default::egShape);
        break;
    case hash("polyphony"):
        polyphony = opcode.read(Default::polyphony);
        break;
    case hash("note_polyphony"):
        notePolyphony = opcode.read(Default::notePolyphony);
        break;
    case hash("note_selfmask"):
        return readInto(selfMask, opcode, Default::selfMask);
    case hash("rt_dead"):
        return readInto(rtDead, opcode, Default::rtDead);
    // Region logic: key mapping
    case hash("lokey"):
        {
            uint8_t value;
            const auto status = readNoteInto(value, opcode, Default::loKey);
            keyRange.setStart(value);
            return status;
        }
    case hash("hikey"):
        {
            auto [optValue, status] = readNoteOptionalChecked(opcode, Default::hiKey);
            triggerOnNote = optValue != absl::nullopt;
            uint8_t value = optValue.value_or(Default::hiKey);
            keyRange.setEnd(value);
            return status;
        }
    case hash("key"):
        {
            auto [optValue, status] = readNoteOptionalChecked(opcode, Default::key);
            triggerOnNote = optValue != absl::nullopt;
            uint8_t value = optValue.value_or(Default::key);
            keyRange.setStart(value);
            keyRange.setEnd(value);
            pitchKeycenter = value;
            return status;
        }
    case hash("lovel"):
        velocityRange.setStart(opcode.read(Default::loVel));
        break;
    case hash("hivel"):
        velocityRange.setEnd(opcode.read(Default::hiVel));
        break;

    // Region logic: MIDI conditions
    case hash("lobend"):
        bendRange.setStart(opcode.read(Default::loBend));
        break;
    case hash("hibend"):
        bendRange.setEnd(opcode.read(Default::hiBend));
        break;
    case hash("loprog"):
        programRange.setStart(opcode.read(Default::loProgram));
        break;
    case hash("hiprog"):
        programRange.setEnd(opcode.read(Default::hiProgram));
        break;
    case hash("locc&"):
        if (opcode.parameters.back() >= config::numCCs)
            return ParseResult::UnknownOpcode;
        ccConditions[opcode.parameters.back()].setStart(
            opcode.read(Default::loCC)
        );
        break;
    case hash("hicc&"):
        if (opcode.parameters.back() >= config::numCCs)
            return ParseResult::UnknownOpcode;
        ccConditions[opcode.parameters.back()].setEnd(
            opcode.read(Default::hiCC)
        );
        break;
    case hash("lohdcc&"): // also lorealcc&
    case hash("hihdcc&"): // also hirealcc&
    {
        const int cc = opcode.parameters.back();
        if (cc >= config::numCCs)
            return ParseResult::UnknownOpcode;

        const bool isHigh = (opcode.lettersOnlyHash == hash("hihdcc&"));
        if (!ccConditions.contains(cc)) {
            if (cc == ExtendedCCs::pitchBend || cc == ExtendedCCs::bipolarRandom)
                ccConditions[cc] = { -1.0f, 1.0f };
            else if (cc == AriaExtendedCCs::keydelta)
                ccConditions[cc] = { -127.0f, 127.0f };
            else if (cc == AriaExtendedCCs::absoluteKeydelta)
                ccConditions[cc] = { 0.0f, 127.0f };
        }

        float value;
        if (cc == ExtendedCCs::pitchBend || cc == ExtendedCCs::bipolarRandom) {
            value = opcode.read(isHigh ? Default::hiBipolar : Default::loBipolar);
        } else if (cc == AriaExtendedCCs::keydelta) {
            static constexpr OpcodeSpec<float> loKeydelta { -127.0f, { -127.0f, 127.0f }, kPermissiveBounds };
            static constexpr OpcodeSpec<float> hiKeydelta { 127.0f, { -127.0f, 127.0f }, kPermissiveBounds };
            value = opcode.read(isHigh ? hiKeydelta : loKeydelta);
        } else if (cc == AriaExtendedCCs::absoluteKeydelta) {
            static constexpr OpcodeSpec<float> loAbsKeydelta { 0.0f, { 0.0f, 127.0f }, kPermissiveBounds };
            static constexpr OpcodeSpec<float> hiAbsKeydelta { 127.0f, { 0.0f, 127.0f }, kPermissiveBounds };
            value = opcode.read(isHigh ? hiAbsKeydelta : loAbsKeydelta);
        } else {
            value = opcode.read(isHigh ? Default::hiNormalized : Default::loNormalized);
        }

        if (isHigh)
            ccConditions[cc].setEnd(value);
        else
            ccConditions[cc].setStart(value);

        break;
    }
    case hash("sw_lokey"): // fallthrough
    case hash("sw_hikey"):
        break;
    case hash("sw_last"):
        if (!lastKeyswitchRange) {
            auto [value, status] = readNoteOptionalChecked(opcode, Default::key);
            lastKeyswitch = value;
            return status;
        }
        break;
    case hash("sw_lolast"):
        {
            uint8_t value;
            const auto status = readNoteInto(value, opcode, Default::key);
            if (!lastKeyswitchRange)
                lastKeyswitchRange.emplace(value, value);
            else
                lastKeyswitchRange->setStart(value);

            lastKeyswitch = absl::nullopt;
            return status;
        }
    case hash("sw_hilast"):
        {
            uint8_t value;
            const auto status = readNoteInto(value, opcode, Default::key);
            if (!lastKeyswitchRange)
                lastKeyswitchRange.emplace(value, value);
            else
                lastKeyswitchRange->setEnd(value);

            lastKeyswitch = absl::nullopt;
            return status;
        }
    case hash("sw_label"):
        keyswitchLabel = opcode.value;
        break;
    case hash("sw_down"):
        {
            auto [value, status] = readNoteOptionalChecked(opcode, Default::key);
            downKeyswitch = value;
            return status;
        }
    case hash("sw_up"):
        {
            auto [value, status] = readNoteOptionalChecked(opcode, Default::key);
            upKeyswitch = value;
            return status;
        }
    case hash("sw_previous"):
        {
            auto [value, status] = readNoteOptionalChecked(opcode, Default::key);
            previousKeyswitch = value;
            return status;
        }
    case hash("sw_vel"):
        return readInto(velocityOverride, opcode, Default::velocityOverride);

    case hash("sustain_cc"):
        sustainCC = opcode.read(Default::sustainCC);
        break;
    case hash("sostenuto_cc"):
        sostenutoCC = opcode.read(Default::sostenutoCC);
        break;
    case hash("sustain_lo"):
        sustainThreshold = opcode.read(Default::sustainThreshold);
        break;
    case hash("sostenuto_lo"):
        sostenutoThreshold = opcode.read(Default::sostenutoThreshold);
        break;
    case hash("sustain_sw"):
        return readInto(checkSustain, opcode, Default::checkSustain);
    case hash("sostenuto_sw"):
        return readInto(checkSostenuto, opcode, Default::checkSostenuto);
    // Region logic: internal conditions
    case hash("lochanaft"):
        aftertouchRange.setStart(opcode.read(Default::loChannelAftertouch));
        break;
    case hash("hichanaft"):
        aftertouchRange.setEnd(opcode.read(Default::hiChannelAftertouch));
        break;
    case hash("lopolyaft"):
        polyAftertouchRange.setStart(opcode.read(Default::loPolyAftertouch));
        break;
    case hash("hipolyaft"):
        polyAftertouchRange.setEnd(opcode.read(Default::hiPolyAftertouch));
        break;
    case hash("lobpm"):
        bpmRange.setStart(opcode.read(Default::loBPM));
        break;
    case hash("hibpm"):
        bpmRange.setEnd(opcode.read(Default::hiBPM));
        break;
    case hash("lorand"):
        randRange.setStart(opcode.read(Default::loNormalized));
        break;
    case hash("hirand"):
        randRange.setEnd(opcode.read(Default::hiNormalized));
        break;
    case hash("seq_length"):
        sequenceLength = opcode.read(Default::sequence);
        break;
    case hash("seq_position"):
        sequencePosition = opcode.read(Default::sequence);
        usesSequenceSwitches = true;
        break;
    // Region logic: triggers
    case hash("trigger"):
        return readInto(trigger, opcode, Default::trigger);
    case hash("start_locc&"): // also on_locc&
        if (opcode.parameters.back() >= config::numCCs)
            return ParseResult::UnknownOpcode;
        triggerOnCC = true;
        ccTriggers[opcode.parameters.back()].setStart(
            opcode.read(Default::loCC)
        );
        break;
    case hash("start_hicc&"): // also on_hicc&
        if (opcode.parameters.back() >= config::numCCs)
            return ParseResult::UnknownOpcode;
        triggerOnCC = true;
        ccTriggers[opcode.parameters.back()].setEnd(
            opcode.read(Default::hiCC)
        );
        break;
    case hash("start_lohdcc&"): // also on_lohdcc&
        if (opcode.parameters.back() >= config::numCCs)
            return ParseResult::UnknownOpcode;
        triggerOnCC = true;
        ccTriggers[opcode.parameters.back()].setStart(
            opcode.read(Default::loNormalized)
        );
        break;
    case hash("start_hihdcc&"): // also on_hihdcc&
        if (opcode.parameters.back() >= config::numCCs)
            return ParseResult::UnknownOpcode;
        ccTriggers[opcode.parameters.back()].setEnd(
            opcode.read(Default::hiNormalized)
        );
        break;

    // Performance parameters: amplifier
    case hash("volume"): // also gain
        volume = opcode.read(Default::volume);
        break;
    case_any_ccN("volume"): // also gain
        processGenericCc(opcode, Default::volumeMod, ModKey::createNXYZ(ModId::Volume, id));
        break;
    case hash("amplitude"):
        amplitude = opcode.read(Default::amplitude);
        break;
    case_any_ccN("amplitude"):
        processGenericCc(opcode, Default::amplitudeMod, ModKey::createNXYZ(ModId::Amplitude, id));
        break;
    case hash("pan"):
        pan = opcode.read(Default::pan);
        break;
    case_any_ccN("pan"):
        processGenericCc(opcode, Default::panMod, ModKey::createNXYZ(ModId::Pan, id));
        break;
    case hash("position"):
        position = opcode.read(Default::position);
        break;
    case_any_ccN("position"):
        processGenericCc(opcode, Default::positionMod, ModKey::createNXYZ(ModId::Position, id));
        break;
    case hash("width"):
        width = opcode.read(Default::width);
        break;
    case hash("pan_law"):
        return readInto(panLaw, opcode, Default::panLaw);
    case hash("width_law"):
        return readInto(widthLaw, opcode, Default::widthLaw);
    case_any_ccN("width"):
        processGenericCc(opcode, Default::widthMod, ModKey::createNXYZ(ModId::Width, id));
        break;
    case hash("amp_keycenter"):
        return readNoteInto(ampKeycenter, opcode, Default::key);
    case hash("amp_keytrack"):
        ampKeytrack = opcode.read(Default::ampKeytrack);
        break;
    case hash("amp_veltrack"):
        ampVeltrack = opcode.read(Default::ampVeltrack);
        break;
    case hash("amp_veltrack_oncc&"):
        if (opcode.parameters.back() >= config::numCCs)
            return ParseResult::UnknownOpcode;

        ampVeltrackCC[opcode.parameters.back()].modifier = opcode.read(Default::ampVeltrackMod);
        break;
    case hash("amp_veltrack_curvecc&"):
        if (opcode.parameters.back() >= config::numCCs)
            return ParseResult::UnknownOpcode;

        ampVeltrackCC[opcode.parameters.back()].curve = opcode.read(Default::curveCC);
        break;
    case hash("amp_random"):
        ampRandom = opcode.read(Default::ampRandom);
        break;
    case hash("amp_velcurve_&"):
        {
            if (opcode.parameters.back() > 127)
                return ParseResult::UnknownOpcode;

            const auto inputVelocity = static_cast<uint8_t>(opcode.parameters.back());
            velocityPoints.emplace_back(inputVelocity, opcode.read(Default::ampVelcurve));
        }
        break;
    case hash("xfin_lokey"):
        {
            uint8_t value;
            const auto status = readNoteInto(value, opcode, Default::loKey);
            crossfadeKeyInRange.setStart(value);
            return status;
        }
    case hash("xfin_hikey"):
        {
            uint8_t value;
            const auto status = readNoteInto(value, opcode, Default::loKey); // loKey for the proper default
            crossfadeKeyInRange.setEnd(value);
            return status;
        }
    case hash("xfout_lokey"):
        {
            uint8_t value;
            const auto status = readNoteInto(value, opcode, Default::hiKey); // hiKey for the proper default
            crossfadeKeyOutRange.setStart(value);
            return status;
        }
    case hash("xfout_hikey"):
        {
            uint8_t value;
            const auto status = readNoteInto(value, opcode, Default::hiKey);
            crossfadeKeyOutRange.setEnd(value);
            return status;
        }
    case hash("xfin_lovel"):
        crossfadeVelInRange.setStart(opcode.read(Default::xfinLo));
        break;
    case hash("xfin_hivel"):
        crossfadeVelInRange.setEnd(opcode.read(Default::xfinHi));
        break;
    case hash("xfout_lovel"):
        crossfadeVelOutRange.setStart(opcode.read(Default::xfoutLo));
        break;
    case hash("xfout_hivel"):
        crossfadeVelOutRange.setEnd(opcode.read(Default::xfoutHi));
        break;
    case hash("xf_keycurve"):
        return readInto(crossfadeKeyCurve, opcode, Default::crossfadeCurve);
    case hash("xf_velcurve"):
        return readInto(crossfadeVelCurve, opcode, Default::crossfadeCurve);
    case hash("xfin_locc&"):
        if (opcode.parameters.back() >= config::numCCs)
            return ParseResult::UnknownOpcode;
        crossfadeCCInRange[opcode.parameters.back()].setStart(
            opcode.read(Default::xfinLo)
        );
        break;
    case hash("xfin_hicc&"):
        if (opcode.parameters.back() >= config::numCCs)
            return ParseResult::UnknownOpcode;
        crossfadeCCInRange[opcode.parameters.back()].setEnd(
            opcode.read(Default::xfinHi)
        );
        break;
    case hash("xfout_locc&"):
        if (opcode.parameters.back() >= config::numCCs)
            return ParseResult::UnknownOpcode;
        crossfadeCCOutRange[opcode.parameters.back()].setStart(
            opcode.read(Default::xfoutLo)
        );
        break;
    case hash("xfout_hicc&"):
        if (opcode.parameters.back() >= config::numCCs)
            return ParseResult::UnknownOpcode;
        crossfadeCCOutRange[opcode.parameters.back()].setEnd(
            opcode.read(Default::xfoutHi)
        );
        break;
    case hash("xf_cccurve"):
        return readInto(crossfadeCCCurve, opcode, Default::crossfadeCurve);
    case hash("rt_decay"):
        rtDecay = opcode.read(Default::rtDecay);
        break;
    case hash("global_amplitude"):
        globalAmplitude = opcode.read(Default::amplitude);
        break;
    case hash("master_amplitude"):
        masterAmplitude = opcode.read(Default::amplitude);
        break;
    case hash("group_amplitude"):
        groupAmplitude = opcode.read(Default::amplitude);
        break;
    case hash("global_volume"):
        globalVolume = opcode.read(Default::volume);
        break;
    case hash("master_volume"):
        masterVolume = opcode.read(Default::volume);
        break;
    case hash("group_volume"):
        groupVolume = opcode.read(Default::volume);
        break;

    case hash("lotimer"):
        timerRange.setStart(opcode.read(Default::loTimer));
        useTimerRange = useTimerRange || timerRange.getStart() != Default::loTimer;
        break;
    case hash("hitimer"):
        timerRange.setEnd(opcode.read(Default::hiTimer));
        useTimerRange = useTimerRange || timerRange.getEnd() != Default::hiTimer;
        break;

    // Performance parameters: filters
    case hash("cutoff&"): // also cutoff
        {
            const auto filterIndex = opcode.parameters.empty() ? 0 : (opcode.parameters.back() - 1);
            if (!extendIfNecessary(filters, filterIndex + 1, Default::numFilters))
                return ParseResult::UnknownOpcode;
            filters[filterIndex].cutoff = opcode.read(Default::filterCutoff);
        }
        break;
    case hash("resonance&"): // also resonance
        {
            const auto filterIndex = opcode.parameters.empty() ? 0 : (opcode.parameters.back() - 1);
            if (!extendIfNecessary(filters, filterIndex + 1, Default::numFilters))
                return ParseResult::UnknownOpcode;
            filters[filterIndex].resonance = opcode.read(Default::filterResonance);
        }
        break;
    case_any_ccN("cutoff&"): // also cutoff_oncc&, cutoff_cc&, cutoff&_cc&
        {
            const auto filterIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(filters, filterIndex + 1, Default::numFilters))
                return ParseResult::UnknownOpcode;

            processGenericCc(opcode, Default::filterCutoffMod, ModKey::createNXYZ(ModId::FilCutoff, id, filterIndex));
        }
        break;
    case_any_ccN("resonance&"): // also resonance_oncc&, resonance_cc&, resonance&_cc&
        {
            const auto filterIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(filters, filterIndex + 1, Default::numFilters))
                return ParseResult::UnknownOpcode;

            processGenericCc(opcode, Default::filterResonanceMod, ModKey::createNXYZ(ModId::FilResonance, id, filterIndex));
        }
        break;
    case hash("cutoff&_chanaft"):
        {
            const auto filterIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(filters, filterIndex + 1, Default::numFilters))
                return ParseResult::UnknownOpcode;

            const ModKey source = ModKey::createNXYZ(ModId::ChannelAftertouch);
            const ModKey target = ModKey::createNXYZ(ModId::FilCutoff, id, filterIndex);
            getOrCreateConnection(source, target).sourceDepth = opcode.read(Default::filterCutoffMod);
        }
        break;
    case hash("cutoff&_polyaft"):
        {
            const auto filterIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(filters, filterIndex + 1, Default::numFilters))
                return ParseResult::UnknownOpcode;

            const ModKey source = ModKey::createNXYZ(ModId::PolyAftertouch, id);
            const ModKey target = ModKey::createNXYZ(ModId::FilCutoff, id, filterIndex);
            getOrCreateConnection(source, target).sourceDepth = opcode.read(Default::filterCutoffMod);
        }
        break;
    case hash("fil&_keytrack"): // also fil_keytrack
        {
            const auto filterIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(filters, filterIndex + 1, Default::numFilters))
                return ParseResult::UnknownOpcode;
            filters[filterIndex].keytrack = opcode.read(Default::filterKeytrack);
        }
        break;
    case hash("fil&_keycenter"): // also fil_keycenter
        {
            const auto filterIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(filters, filterIndex + 1, Default::numFilters))
                return ParseResult::UnknownOpcode;

            return readNoteInto(filters[filterIndex].keycenter, opcode, Default::key);
        }
    case hash("fil&_veltrack"): // also fil_veltrack
        {
            const auto filterIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(filters, filterIndex + 1, Default::numFilters))
                return ParseResult::UnknownOpcode;
            filters[filterIndex].veltrack = opcode.read(Default::filterVeltrack);
        }
        break;
    case hash("fil&_veltrack_oncc&"):
        {
            const auto filterIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(filters, filterIndex + 1, Default::numFilters))
                return ParseResult::UnknownOpcode;

            const auto cc = opcode.parameters.back();
            if (cc >= config::numCCs)
                return ParseResult::UnknownOpcode;

            filters[filterIndex].veltrackCC[cc].modifier = opcode.read(Default::filterVeltrackMod);
        }
        break;
    case hash("fil&_veltrack_curvecc&"):
        {
            const auto filterIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(filters, filterIndex + 1, Default::numFilters))
                return ParseResult::UnknownOpcode;

            const auto cc = opcode.parameters.back();
            if (cc >= config::numCCs)
                return ParseResult::UnknownOpcode;

            filters[filterIndex].veltrackCC[cc].curve = opcode.read(Default::curveCC);
        }
        break;
    case hash("fil&_random"): // also fil_random, cutoff_random, cutoff&_random
        {
            const auto filterIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(filters, filterIndex + 1, Default::numFilters))
                return ParseResult::UnknownOpcode;
            filters[filterIndex].random = opcode.read(Default::filterRandom);
        }
        break;
    case hash("fil&_gain"): // also fil_gain
        {
            const auto filterIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(filters, filterIndex + 1, Default::numFilters))
                return ParseResult::UnknownOpcode;
            filters[filterIndex].gain = opcode.read(Default::filterGain);
        }
        break;
    case_any_ccN("fil&_gain"): // also fil_gain_oncc&
        {
            const auto filterIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(filters, filterIndex + 1, Default::numFilters))
                return ParseResult::UnknownOpcode;

            processGenericCc(opcode, Default::filterGainMod, ModKey::createNXYZ(ModId::FilGain, id, filterIndex));
        }
        break;
    case hash("fil&_type"): // also fil_type, filtype
        {
            const auto filterIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(filters, filterIndex + 1, Default::numFilters))
                return ParseResult::UnknownOpcode;

            return readInto(filters[filterIndex].type, opcode, Default::filter);
        }

    // Performance parameters: EQ
    case hash("eq&_bw"):
        {
            const auto eqIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(equalizers, eqIndex + 1, Default::numEQs))
                return ParseResult::UnknownOpcode;
            equalizers[eqIndex].bandwidth = opcode.read(Default::eqBandwidth);
        }
        break;
    case_any_ccN("eq&_bw"): // also eq&_bwcc&
        {
            const auto eqIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(equalizers, eqIndex + 1, Default::numEQs))
                return ParseResult::UnknownOpcode;

            processGenericCc(opcode, Default::eqBandwidthMod, ModKey::createNXYZ(ModId::EqBandwidth, id, eqIndex));
        }
        break;
    case hash("eq&_freq"):
        {
            const auto eqIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(equalizers, eqIndex + 1, Default::numEQs))
                return ParseResult::UnknownOpcode;
            equalizers[eqIndex].frequency = opcode.read(Default::eqFrequency);
        }
        break;
    case_any_ccN("eq&_freq"): // also eq&_freqcc&
        {
            const auto eqIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(equalizers, eqIndex + 1, Default::numEQs))
                return ParseResult::UnknownOpcode;

            processGenericCc(opcode, Default::eqFrequencyMod, ModKey::createNXYZ(ModId::EqFrequency, id, eqIndex));
        }
        break;
    case hash("eq&_keytrack"):
        {
            const auto eqIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(equalizers, eqIndex + 1, Default::numEQs))
                return ParseResult::UnknownOpcode;
            equalizers[eqIndex].keytrack = opcode.read(Default::eqKeytrack);
        }
        break;
    case hash("eq&_keycenter"):
        {
            const auto eqIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(equalizers, eqIndex + 1, Default::numEQs))
                return ParseResult::UnknownOpcode;

            return readNoteInto(equalizers[eqIndex].keycenter, opcode, Default::key);
        }
    case hash("eq&_veltofreq"): // also eq&_vel2freq
        {
            const auto eqIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(equalizers, eqIndex + 1, Default::numEQs))
                return ParseResult::UnknownOpcode;
            equalizers[eqIndex].vel2frequency = opcode.read(Default::eqVel2Frequency);
        }
        break;
    case hash("eq&_gain"):
        {
            const auto eqIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(equalizers, eqIndex + 1, Default::numEQs))
                return ParseResult::UnknownOpcode;
            equalizers[eqIndex].gain = opcode.read(Default::eqGain);
        }
        break;
    case_any_ccN("eq&_gain"): // also eq&_gaincc&
        {
            const auto eqIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(equalizers, eqIndex + 1, Default::numEQs))
                return ParseResult::UnknownOpcode;

            processGenericCc(opcode, Default::eqGainMod, ModKey::createNXYZ(ModId::EqGain, id, eqIndex));
        }
        break;
    case hash("eq&_veltogain"): // also eq&_vel2gain
        {
            const auto eqIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(equalizers, eqIndex + 1, Default::numEQs))
                return ParseResult::UnknownOpcode;
            equalizers[eqIndex].vel2gain = opcode.read(Default::eqVel2Gain);
        }
        break;
    case hash("eq&_type"):
        {
            const auto eqIndex = opcode.parameters.front() - 1;
            if (!extendIfNecessary(equalizers, eqIndex + 1, Default::numEQs))
                return ParseResult::UnknownOpcode;

            return readInto(equalizers[eqIndex].type, opcode, Default::eq);
        }

    // Performance parameters: pitch
    case hash("pitch_keycenter"):
        if (opcode.value == "sample")
            pitchKeycenterFromSample = true;
        else {
            pitchKeycenterFromSample = false;
            return readNoteInto(pitchKeycenter, opcode, Default::key);
        }
        break;
    case hash("pitch_keytrack"):
        pitchKeytrack = opcode.read(Default::pitchKeytrack);
        break;
    case hash("pitch_veltrack"):
        pitchVeltrack = opcode.read(Default::pitchVeltrack);
        break;
    case hash("pitch_veltrack_oncc&"):
        if (opcode.parameters.back() >= config::numCCs)
            return ParseResult::UnknownOpcode;

        pitchVeltrackCC[opcode.parameters.back()].modifier = opcode.read(Default::pitchVeltrackMod);
        break;
    case hash("pitch_veltrack_curvecc&"):
        if (opcode.parameters.back() >= config::numCCs)
            return ParseResult::UnknownOpcode;

        pitchVeltrackCC[opcode.parameters.back()].curve = opcode.read(Default::curveCC);
        break;
    case hash("pitch_random"):
        pitchRandom = opcode.read(Default::pitchRandom);
        break;
    case hash("transpose"):
        transpose = opcode.read(Default::transpose);
        break;
    case hash("pitch"): // also tune
        pitch = opcode.read(Default::pitch);
        break;
    case_any_ccN("pitch"): // also tune
        processGenericCc(opcode, Default::pitchMod, ModKey::createNXYZ(ModId::Pitch, id));
        break;
    case hash("bend_up"): // also bendup
        bendUp = opcode.read(Default::bendUp);
        break;
    case hash("bend_down"): // also benddown
        bendDown = opcode.read(Default::bendDown);
        break;
    case hash("bend_step"):
        bendStep = opcode.read(Default::bendStep);
        break;
    case hash("bend_smooth"):
        bendSmooth = opcode.read(Default::smoothCC);
        break;

    case hash("effect&"):
    {
        const auto effectNumber = opcode.parameters.back();
        if (!effectNumber || effectNumber < 1 || effectNumber > config::maxEffectBuses)
            break;
        if (static_cast<size_t>(effectNumber + 1) > gainToEffect.size())
            gainToEffect.resize(effectNumber + 1);
        gainToEffect[effectNumber] = opcode.read(Default::effect);
        break;
    }
    case hash("sw_default"):
        {
            auto [value, status] = readNoteOptionalChecked(opcode, Default::key);
            defaultSwitch = value.value_or(Default::key);
            return status;
        }

    // Ignored opcodes
    case hash("hichan"):
    case hash("lochan"):
    case hash("ampeg_depth"):
    case hash("ampeg_veltodepth"): // also ampeg_vel2depth
        break;

    default: {
        // Amplitude Envelope
        if (absl::StartsWith(opcode.name, "ampeg_")) {
            if (auto res = parseEGOpcode(opcode, amplitudeEG); res != ParseResult::UnknownOpcode)
                return res;
        }
        // Pitch Envelope
        if (absl::StartsWith(opcode.name, "pitcheg_")) {
            if (auto res = parseEGOpcode(opcode, pitchEG); res != ParseResult::UnknownOpcode) {
                getOrCreateConnection(
                    ModKey::createNXYZ(ModId::PitchEG, id),
                    ModKey::createNXYZ(ModId::Pitch, id));
                return res;
            }
        }
        // Filter Envelope
        if (absl::StartsWith(opcode.name, "fileg_")) {
            if (auto res = parseEGOpcode(opcode, filterEG); res != ParseResult::UnknownOpcode) {
                getOrCreateConnection(
                    ModKey::createNXYZ(ModId::FilEG, id),
                    ModKey::createNXYZ(ModId::FilCutoff, id, 0));
                return res;
            }
        }

        // Amplitude LFO
        if (absl::StartsWith(opcode.name, "amplfo_")) {
            if (auto res = parseLFOOpcode(opcode, amplitudeLFO); res != ParseResult::UnknownOpcode) {
                getOrCreateConnection(
                    ModKey::createNXYZ(ModId::AmpLFO, id),
                    ModKey::createNXYZ(ModId::Volume, id));
                return res;
            }
        }
        // Pitch LFO
        if (absl::StartsWith(opcode.name, "pitchlfo_")) {
            if (auto res = parseLFOOpcode(opcode, pitchLFO); res != ParseResult::UnknownOpcode) {
                getOrCreateConnection(
                    ModKey::createNXYZ(ModId::PitchLFO, id),
                    ModKey::createNXYZ(ModId::Pitch, id));
                return res;
            }
        }
        // Filter LFO
        if (absl::StartsWith(opcode.name, "fillfo_")) {
            if (auto res = parseLFOOpcode(opcode, filterLFO); res != ParseResult::UnknownOpcode) {
                getOrCreateConnection(
                    ModKey::createNXYZ(ModId::FilLFO, id),
                    ModKey::createNXYZ(ModId::FilCutoff, id, 0));
                return res;
            }
        }

        //
        const std::string letterOnlyName = opcode.getLetterOnlyName();

        // Modulation: LFO
        if (absl::StartsWith(letterOnlyName, "lfo&_")) {
            if (auto res = parseLFOOpcodeV2(opcode); res != ParseResult::UnknownOpcode)
                return res;
        }
        // Modulation: Flex EG
        if (absl::StartsWith(letterOnlyName, "eg&_")) {
            if (auto res = parseEGOpcodeV2(opcode); res != ParseResult::UnknownOpcode)
                return res;
        }

        return ParseResult::UnknownOpcode;
    }

    }

    return ParseResult::Ok;
}

sfz::Region::ParseResult sfz::Region::parseLFOOpcode(const Opcode& opcode, LFODescription& lfo)
{
    #define case_any_lfo(param)                     \
        case hash("amplfo_" param):                 \
        case hash("pitchlfo_" param):               \
        case hash("fillfo_" param)                  \

    #define case_any_lfo_any_ccN(param)             \
        case_any_ccN("amplfo_" param):              \
        case_any_ccN("pitchlfo_" param):            \
        case_any_ccN("fillfo_" param)               \

    //
    ModKey sourceKey;
    ModKey sourceDepthKey;
    ModKey targetKey;
    OpcodeSpec<float> depthSpec;
    OpcodeSpec<float> depthModSpec;

    if (absl::StartsWith(opcode.name, "amplfo_")) {
        sourceKey = ModKey::createNXYZ(ModId::AmpLFO, id);
        sourceDepthKey = ModKey::createNXYZ(ModId::AmpLFODepth, id);
        targetKey = ModKey::createNXYZ(ModId::Volume, id);
        lfo.freqKey = ModKey::createNXYZ(ModId::AmpLFOFrequency, id);
        depthSpec = Default::ampLFODepth;
        depthModSpec = Default::volumeMod;
    }
    else if (absl::StartsWith(opcode.name, "pitchlfo_")) {
        sourceKey = ModKey::createNXYZ(ModId::PitchLFO, id);
        sourceDepthKey = ModKey::createNXYZ(ModId::PitchLFODepth, id);
        targetKey = ModKey::createNXYZ(ModId::Pitch, id);
        lfo.freqKey = ModKey::createNXYZ(ModId::PitchLFOFrequency, id);
        depthSpec = Default::pitchLFODepth;
        depthModSpec = Default::pitchMod;
    }
    else if (absl::StartsWith(opcode.name, "fillfo_")) {
        sourceKey = ModKey::createNXYZ(ModId::FilLFO, id);
        sourceDepthKey = ModKey::createNXYZ(ModId::FilLFODepth, id);
        targetKey = ModKey::createNXYZ(ModId::FilCutoff, id, 0);
        lfo.freqKey = ModKey::createNXYZ(ModId::FilLFOFrequency, id);
        depthSpec = Default::filLFODepth;
        depthModSpec = Default::filterCutoffMod;
    }
    else {
        ASSERTFALSE;
        return ParseResult::UnknownOpcode;
    }

    //
    switch (opcode.lettersOnlyHash) {

    case_any_lfo("delay"):
        lfo.delay = opcode.read(Default::lfoDelay);
        break;
    case_any_lfo("depth"):
        getOrCreateConnection(sourceKey, targetKey).sourceDepth = opcode.read(depthSpec);
        break;
    case_any_lfo_any_ccN("depth"): // also depthcc&
        getOrCreateConnection(sourceKey, targetKey).sourceDepthMod = sourceDepthKey;
        processGenericCc(opcode, depthModSpec, sourceDepthKey);
        break;
    case_any_lfo("depthchanaft"):
        getOrCreateConnection(sourceKey, targetKey).sourceDepthMod = sourceDepthKey;
        getOrCreateConnection(ModKey::createNXYZ(ModId::ChannelAftertouch), sourceDepthKey).sourceDepth
            = opcode.read(depthModSpec);
        break;
    case_any_lfo("depthpolyaft"):
        getOrCreateConnection(sourceKey, targetKey).sourceDepthMod = sourceDepthKey;
        getOrCreateConnection(ModKey::createNXYZ(ModId::PolyAftertouch, id), sourceDepthKey).sourceDepth
            = opcode.read(depthModSpec);
        break;
    case_any_lfo("fade"):
        lfo.fade = opcode.read(Default::lfoFade);
        break;
    case_any_lfo("freq"):
        lfo.freq = opcode.read(Default::lfoFreq);
        break;
    case_any_lfo_any_ccN("freq"): // also freqcc&
        processGenericCc(opcode, Default::lfoFreqMod, lfo.freqKey);
        break;
    case_any_lfo("freqchanaft"):
        getOrCreateConnection(ModKey::createNXYZ(ModId::ChannelAftertouch), lfo.freqKey).sourceDepth
            = opcode.read(Default::lfoFreqMod);
        break;
    case_any_lfo("freqpolyaft"):
        getOrCreateConnection(ModKey::createNXYZ(ModId::PolyAftertouch, id), lfo.freqKey).sourceDepth
            = opcode.read(Default::lfoFreqMod);
        break;

    // sfizz extension
    case_any_lfo("wave"):
        return readInto(lfo.sub[0].wave, opcode, Default::lfoWave);

    default:
        return ParseResult::UnknownOpcode;
    }

    #undef case_any_lfo

    return ParseResult::Ok;
}

sfz::Region::ParseResult sfz::Region::parseLFOOpcode(const Opcode& opcode, absl::optional<LFODescription>& lfo)
{
    bool create = lfo == absl::nullopt;
    if (create) {
        lfo = LFODescription();
        lfo->sub[0].wave = LFOWave::Sine; // the LFO v1 default
    }

    const ParseResult result = parseLFOOpcode(opcode, *lfo);
    if (result == ParseResult::UnknownOpcode && create)
        lfo = absl::nullopt;

    return result;
}

template<class Member, class T, class U>
bool parseEGModifierCurveHelper(const sfz::Opcode& opcode, sfz::CCMap<sfz::ModifierCurvePair<T>>& ccMap, sfz::OpcodeSpec<U> spec, Member member)
{
    if (opcode.parameters.back() >= sfz::config::numCCs)
        return false;

    ccMap[opcode.parameters.back()].*member = opcode.read(spec);
    return true;
}

sfz::Region::ParseResult sfz::Region::parseEGOpcode(const Opcode& opcode, EGDescription& eg)
{
    #define case_any_eg(param)                      \
        case hash("ampeg_" param):                  \
        case hash("pitcheg_" param):                \
        case hash("fileg_" param)                   \

    auto setModifier = [&opcode] (auto& ccMap, auto& spec) -> bool {
        return parseEGModifierCurveHelper(opcode, ccMap, spec, &ModifierCurvePair<float>::modifier);
    };

    auto setCurve = [&opcode] (auto& ccMap) -> bool {
        return parseEGModifierCurveHelper(opcode, ccMap, Default::curveCC, &ModifierCurvePair<float>::curve);
    };

    switch (opcode.lettersOnlyHash) {
    case_any_eg("attack"):
        eg.attack = opcode.read(Default::egTime);
        break;
    case_any_eg("decay"):
        eg.decay = opcode.read(Default::egTime);
        break;
    case_any_eg("delay"):
        eg.delay = opcode.read(Default::egTime);
        break;
    case_any_eg("hold"):
        eg.hold = opcode.read(Default::egTime);
        break;
    case_any_eg("release"):
        eg.release = opcode.read(Default::egRelease);
        break;
    case_any_eg("start"):
        eg.start = opcode.read(Default::egPercent);
        break;
    case_any_eg("sustain"):
        eg.sustain = opcode.read(Default::egPercent);
        break;
    case_any_eg("attack_shape"):
        eg.attackShape = opcode.read(Default::egShape);
        break;
    case_any_eg("decay_shape"):
        eg.decayShape = opcode.read(Default::egShape);
        break;
    case_any_eg("hold_shape"):
        eg.holdShape = opcode.read(Default::egShape);
        break;
    case_any_eg("release_shape"):
        eg.releaseShape = opcode.read(Default::egShape);
        break;
    case_any_eg("sustain_shape"):
        eg.sustainShape = opcode.read(Default::egShape);
        break;
    case_any_eg("veltoattack"): // also vel2attack
        eg.vel2attack = opcode.read(Default::egTimeMod);
        break;
    case_any_eg("veltodecay"): // also vel2decay
        eg.vel2decay = opcode.read(Default::egTimeMod);
        break;
    case_any_eg("veltodelay"): // also vel2delay
        eg.vel2delay = opcode.read(Default::egTimeMod);
        break;
    case_any_eg("veltohold"): // also vel2hold
        eg.vel2hold = opcode.read(Default::egTimeMod);
        break;
    case_any_eg("veltorelease"): // also vel2release
        eg.vel2release = opcode.read(Default::egTimeMod);
        break;
    case_any_eg("veltosustain"): // also vel2sustain
        eg.vel2sustain = opcode.read(Default::egPercentMod);
        break;
    case_any_eg("attack_oncc&"): // also attackcc&
        if (!setModifier(eg.ccAttack, Default::egTimeMod))
            return ParseResult::UnknownOpcode;
        break;
    case_any_eg("attack_curvecc&"):
        if (!setCurve(eg.ccAttack))
            return ParseResult::UnknownOpcode;
        break;
    case_any_eg("decay_oncc&"): // also decaycc&
        if (!setModifier(eg.ccDecay, Default::egTimeMod))
            return ParseResult::UnknownOpcode;
        break;
    case_any_eg("decay_curvecc&"):
        if (!setCurve(eg.ccDecay))
            return ParseResult::UnknownOpcode;
        break;
    case_any_eg("delay_oncc&"): // also delaycc&
        if (!setModifier(eg.ccDelay, Default::egTimeMod))
            return ParseResult::UnknownOpcode;
        break;
    case_any_eg("delay_curvecc&"):
        if (!setCurve(eg.ccDelay))
            return ParseResult::UnknownOpcode;
        break;
    case_any_eg("hold_oncc&"): // also holdcc&
        if (!setModifier(eg.ccHold, Default::egTimeMod))
            return ParseResult::UnknownOpcode;
        break;
    case_any_eg("hold_curvecc&"): // also attackcc&
        if (!setCurve(eg.ccHold))
            return ParseResult::UnknownOpcode;
        break;
    case_any_eg("release_oncc&"): // also releasecc&
        if (!setModifier(eg.ccRelease, Default::egTimeMod))
            return ParseResult::UnknownOpcode;
        break;
    case_any_eg("release_curvecc&"): // also attackcc&
        if (!setCurve(eg.ccRelease))
            return ParseResult::UnknownOpcode;
        break;
    case_any_eg("start_oncc&"): // also startcc&
        if (!setModifier(eg.ccStart, Default::egPercentMod))
            return ParseResult::UnknownOpcode;
        break;
    case_any_eg("start_curvecc&"): // also startcc&
        if (!setCurve(eg.ccStart))
            return ParseResult::UnknownOpcode;
        break;
    case_any_eg("sustain_oncc&"): // also sustaincc&
        if (!setModifier(eg.ccSustain, Default::egPercentMod))
            return ParseResult::UnknownOpcode;
        break;
    case_any_eg("sustain_curvecc&"): // also attackcc&
        if (!setCurve(eg.ccSustain))
            return ParseResult::UnknownOpcode;
        break;

    case_any_eg("dynamic"):
        return readInto(eg.dynamic, opcode, Default::egDynamic);

    case hash("pitcheg_depth"):
        getOrCreateConnection(
            ModKey::createNXYZ(ModId::PitchEG, id),
            ModKey::createNXYZ(ModId::Pitch, id)).sourceDepth = opcode.read(Default::egDepth);
        break;
    case hash("fileg_depth"):
        getOrCreateConnection(
            ModKey::createNXYZ(ModId::FilEG, id),
            ModKey::createNXYZ(ModId::FilCutoff, id, 0)).sourceDepth = opcode.read(Default::egDepth);
        break;

    case hash("pitcheg_veltodepth"): // also pitcheg_vel2depth
        getOrCreateConnection(
            ModKey::createNXYZ(ModId::PitchEG, id),
            ModKey::createNXYZ(ModId::Pitch, id)).velToDepth = opcode.read(Default::egVel2Depth);
        break;
    case hash("fileg_veltodepth"): // also fileg_vel2depth
        getOrCreateConnection(
            ModKey::createNXYZ(ModId::FilEG, id),
            ModKey::createNXYZ(ModId::FilCutoff, id, 0)).velToDepth = opcode.read(Default::egVel2Depth);
        break;

    case_any_ccN("pitcheg_depth"):
        getOrCreateConnection(
            ModKey::createNXYZ(ModId::PitchEG, id),
            ModKey::createNXYZ(ModId::Pitch, id)).sourceDepthMod = ModKey::createNXYZ(ModId::PitchEGDepth, id);
        processGenericCc(opcode, Default::pitchMod, ModKey::createNXYZ(ModId::PitchEGDepth, id));
        break;
    case_any_ccN("fileg_depth"):
        getOrCreateConnection(
            ModKey::createNXYZ(ModId::FilEG, id),
            ModKey::createNXYZ(ModId::FilCutoff, id, 0)).sourceDepthMod = ModKey::createNXYZ(ModId::FilEGDepth, id);
        processGenericCc(opcode, Default::filterCutoffMod, ModKey::createNXYZ(ModId::FilEGDepth, id));
        break;

    default:
        return ParseResult::UnknownOpcode;
    }

    return ParseResult::Ok;

    #undef case_any_eg
}

sfz::Region::ParseResult sfz::Region::parseEGOpcode(const Opcode& opcode, absl::optional<EGDescription>& eg)
{
    bool create = eg == absl::nullopt;
    if (create)
        eg = EGDescription();

    const ParseResult result = parseEGOpcode(opcode, *eg);
    if (result == ParseResult::UnknownOpcode && create)
        eg = absl::nullopt;

    return result;
}

sfz::Region::ParseResult sfz::Region::parseLFOOpcodeV2(const Opcode& opcode)
{
    const unsigned lfoNumber1Based = opcode.parameters.front();

    if (lfoNumber1Based <= 0)
        return ParseResult::UnknownOpcode;
    if (!extendIfNecessary(lfos, lfoNumber1Based, Default::numLFOs))
        return ParseResult::UnknownOpcode;

    const unsigned lfoNumber = lfoNumber1Based - 1;
    LFODescription& lfo = lfos[lfoNumber];

    //
    lfo.beatsKey = ModKey::createNXYZ(ModId::LFOBeats, id, lfoNumber);
    lfo.freqKey = ModKey::createNXYZ(ModId::LFOFrequency, id, lfoNumber);
    lfo.phaseKey = ModKey::createNXYZ(ModId::LFOPhase, id, lfoNumber);

    //
    auto getOrCreateLFOStep = [&opcode, &lfo]() -> float* {
        const unsigned stepNumber1Based = opcode.parameters[1];
        if (stepNumber1Based <= 0 || stepNumber1Based > config::maxLFOSteps)
            return nullptr;
        if (!lfo.seq)
            lfo.seq = LFODescription::StepSequence();
        if (!extendIfNecessary(lfo.seq->steps, stepNumber1Based, Default::numLFOSteps))
            return nullptr;
        return &lfo.seq->steps[stepNumber1Based - 1];
    };
    auto getOrCreateLFOSub = [&opcode, &lfo]() -> LFODescription::Sub* {
        const unsigned subNumber1Based = opcode.parameters[1];
        if (subNumber1Based <= 0 || subNumber1Based > config::maxLFOSubs)
            return nullptr;
        if (!extendIfNecessary(lfo.sub, subNumber1Based, Default::numLFOSubs))
            return nullptr;
        return &lfo.sub[subNumber1Based - 1];
    };
    auto LFO_target = [this, &opcode, lfoNumber](const ModKey& target, const OpcodeSpec<float>& spec) -> bool {
        const ModKey source = ModKey::createNXYZ(ModId::LFO, id, lfoNumber);
        getOrCreateConnection(source, target).sourceDepth = opcode.read(spec);
        return true;
    };
    auto LFO_target_cc = [this, &opcode, lfoNumber](const ModKey& target, const OpcodeSpec<float>& spec) -> bool {
        const ModKey source = ModKey::createNXYZ(ModId::LFO, id, lfoNumber);
        const ModKey depth = ModKey::getSourceDepthKey(source, target);
        ASSERT(depth);
        Connection& conn = getOrCreateConnection(source, target);
        conn.sourceDepthMod = depth;
        processGenericCc(opcode, spec, depth);
        return true;
    };
    auto ensureFilter = [this, &opcode]() {
        ASSERT(opcode.parameters.size() >= 2);
        const unsigned index = opcode.parameters[1] - 1;
        return extendIfNecessary(filters, index + 1, Default::numFilters);
    };
    auto ensureEQ = [this, &opcode]() {
        ASSERT(opcode.parameters.size() >= 2);
        const unsigned index = opcode.parameters[1] - 1;
        return extendIfNecessary(equalizers, index + 1, Default::numEQs);
    };

    //
    switch (opcode.lettersOnlyHash) {

    // Modulation: LFO
    case hash("lfo&_freq"):
        lfo.freq = opcode.read(Default::lfoFreq);
        break;
    case_any_ccN("lfo&_freq"):
        processGenericCc(opcode, Default::lfoFreqMod, ModKey::createNXYZ(ModId::LFOFrequency, id, lfoNumber));
        break;
    case hash("lfo&_beats"):
        lfo.beats = opcode.read(Default::lfoBeats);
        break;
    case_any_ccN("lfo&_beats"):
        processGenericCc(opcode, Default::lfoBeatsMod, ModKey::createNXYZ(ModId::LFOBeats, id, lfoNumber));
        break;
    case hash("lfo&_phase"):
        lfo.phase0 = opcode.read(Default::lfoPhase);
        break;
    case_any_ccN("lfo&_phase"):
        processGenericCc(opcode, Default::lfoPhaseMod, ModKey::createNXYZ(ModId::LFOPhase, id, lfoNumber));
        break;
    case hash("lfo&_delay"):
        lfo.delay = opcode.read(Default::lfoDelay);
        break;
    case hash("lfo&_delay_oncc&"):
        if (opcode.parameters.back() > config::numCCs)
            return ParseResult::UnknownOpcode;

        lfo.delayCC[opcode.parameters.back()] = opcode.read(Default::lfoDelayMod);
        break;
    case hash("lfo&_fade"):
        lfo.fade = opcode.read(Default::lfoFade);
        break;
    case hash("lfo&_fade_oncc&"):
        if (opcode.parameters.back() > config::numCCs)
            return ParseResult::UnknownOpcode;

        lfo.fadeCC[opcode.parameters.back()] = opcode.read(Default::lfoFadeMod);
        break;
    case hash("lfo&_count"):
        lfo.count = opcode.read(Default::lfoCount);
        break;
    case hash("lfo&_steps"):
        if (!lfo.seq)
            lfo.seq = LFODescription::StepSequence();
        lfo.seq->steps.resize(opcode.read(Default::lfoSteps));
        break;
    case hash("lfo&_step&"):
        if (float* step = getOrCreateLFOStep())
            *step = opcode.read(Default::lfoStepX);
        else
            return ParseResult::UnknownOpcode;
        break;
    case hash("lfo&_wave&"): // also lfo&_wave
        if (LFODescription::Sub* sub = getOrCreateLFOSub())
            return readInto(sub->wave, opcode, Default::lfoWave);
        else
            return ParseResult::UnknownOpcode;
    case hash("lfo&_offset&"): // also lfo&_offset
        if (LFODescription::Sub* sub = getOrCreateLFOSub())
            sub->offset = opcode.read(Default::lfoOffset);
        else
            return ParseResult::UnknownOpcode;
        break;
    case hash("lfo&_ratio&"): // also lfo&_ratio
        if (LFODescription::Sub* sub = getOrCreateLFOSub())
            sub->ratio = opcode.read(Default::lfoRatio);
        else
            return ParseResult::UnknownOpcode;
        break;
    case hash("lfo&_scale&"): // also lfo&_scale
        if (LFODescription::Sub* sub = getOrCreateLFOSub())
            sub->scale = opcode.read(Default::lfoScale);
        else
            return ParseResult::UnknownOpcode;
        break;

    // Modulation: LFO (targets)
    case hash("lfo&_amplitude"):
        LFO_target(ModKey::createNXYZ(ModId::Amplitude, id), Default::amplitudeMod);
        break;
    case_any_ccN("lfo&_amplitude"):
        LFO_target_cc(ModKey::createNXYZ(ModId::Amplitude, id), Default::amplitudeMod);
        break;
    case hash("lfo&_pan"):
        LFO_target(ModKey::createNXYZ(ModId::Pan, id), Default::panMod);
        break;
    case_any_ccN("lfo&_pan"):
        LFO_target_cc(ModKey::createNXYZ(ModId::Pan, id), Default::panMod);
        break;
    case hash("lfo&_width"):
        LFO_target(ModKey::createNXYZ(ModId::Width, id), Default::widthMod);
        break;
    case_any_ccN("lfo&_width"):
        LFO_target_cc(ModKey::createNXYZ(ModId::Width, id), Default::widthMod);
        break;
    case hash("lfo&_position"): // sfizz extension
        LFO_target(ModKey::createNXYZ(ModId::Position, id), Default::positionMod);
        break;
    case_any_ccN("lfo&_position"): // sfizz extension
        LFO_target_cc(ModKey::createNXYZ(ModId::Position, id), Default::positionMod);
        break;
    case hash("lfo&_pitch"):
        LFO_target(ModKey::createNXYZ(ModId::Pitch, id), Default::pitchMod);
        break;
    case_any_ccN("lfo&_pitch"):
        LFO_target_cc(ModKey::createNXYZ(ModId::Pitch, id), Default::pitchMod);
        break;
    case hash("lfo&_volume"):
        LFO_target(ModKey::createNXYZ(ModId::Volume, id), Default::volumeMod);
        break;
    case_any_ccN("lfo&_volume"):
        LFO_target_cc(ModKey::createNXYZ(ModId::Volume, id), Default::volumeMod);
        break;
    case hash("lfo&_cutoff&"):
        if (!ensureFilter())
            return ParseResult::UnknownOpcode;
        LFO_target(ModKey::createNXYZ(ModId::FilCutoff, id, opcode.parameters[1] - 1), Default::filterCutoffMod);
        break;
    case_any_ccN("lfo&_cutoff&"):
        if (!ensureFilter())
            return ParseResult::UnknownOpcode;
        LFO_target_cc(ModKey::createNXYZ(ModId::FilCutoff, id, opcode.parameters[1] - 1), Default::filterCutoffMod);
        break;
    case hash("lfo&_resonance&"):
        if (!ensureFilter())
            return ParseResult::UnknownOpcode;
        LFO_target(ModKey::createNXYZ(ModId::FilResonance, id, opcode.parameters[1] - 1), Default::filterResonanceMod);
        break;
    case_any_ccN("lfo&_resonance&"):
        if (!ensureFilter())
            return ParseResult::UnknownOpcode;
        LFO_target_cc(ModKey::createNXYZ(ModId::FilResonance, id, opcode.parameters[1] - 1), Default::filterResonanceMod);
        break;
    case hash("lfo&_fil&gain"):
        if (!ensureFilter())
            return ParseResult::UnknownOpcode;
        LFO_target(ModKey::createNXYZ(ModId::FilGain, id, opcode.parameters[1] - 1), Default::filterGainMod);
        break;
    case_any_ccN("lfo&_fil&gain"):
        if (!ensureFilter())
            return ParseResult::UnknownOpcode;
        LFO_target_cc(ModKey::createNXYZ(ModId::FilGain, id, opcode.parameters[1] - 1), Default::filterGainMod);
        break;
    case hash("lfo&_eq&gain"):
        if (!ensureEQ())
            return ParseResult::UnknownOpcode;
        LFO_target(ModKey::createNXYZ(ModId::EqGain, id, opcode.parameters[1] - 1), Default::eqGainMod);
        break;
    case_any_ccN("lfo&_eq&gain"):
        if (!ensureEQ())
            return ParseResult::UnknownOpcode;
        LFO_target_cc(ModKey::createNXYZ(ModId::EqGain, id, opcode.parameters[1] - 1), Default::eqGainMod);
        break;
    case hash("lfo&_eq&freq"):
        if (!ensureEQ())
            return ParseResult::UnknownOpcode;
        LFO_target(ModKey::createNXYZ(ModId::EqFrequency, id, opcode.parameters[1] - 1), Default::eqFrequencyMod);
        break;
    case_any_ccN("lfo&_eq&freq"):
        if (!ensureEQ())
            return ParseResult::UnknownOpcode;
        LFO_target_cc(ModKey::createNXYZ(ModId::EqFrequency, id, opcode.parameters[1] - 1), Default::eqFrequencyMod);
        break;
    case hash("lfo&_eq&bw"):
        if (!ensureEQ())
            return ParseResult::UnknownOpcode;
        LFO_target(ModKey::createNXYZ(ModId::EqBandwidth, id, opcode.parameters[1] - 1), Default::eqBandwidthMod);
        break;
    case_any_ccN("lfo&_eq&bw"):
        if (!ensureEQ())
            return ParseResult::UnknownOpcode;
        LFO_target_cc(ModKey::createNXYZ(ModId::EqBandwidth, id, opcode.parameters[1] - 1), Default::eqBandwidthMod);
        break;

    default:
        return ParseResult::UnknownOpcode;
    }

    return ParseResult::Ok;
}

sfz::Region::ParseResult sfz::Region::parseEGOpcodeV2(const Opcode& opcode)
{
    const unsigned egNumber1Based = opcode.parameters.front();
    if (egNumber1Based <= 0)
        return ParseResult::UnknownOpcode;
    if (!extendIfNecessary(flexEGs, egNumber1Based, Default::numFlexEGs))
        return ParseResult::UnknownOpcode;

    const unsigned egNumber = egNumber1Based - 1;
    FlexEGDescription& eg = flexEGs[egNumber];

    //
    auto getOrCreateEGPoint = [&opcode, &eg]() -> FlexEGPoint* {
        const auto pointNumber = opcode.parameters[1];
        if (!extendIfNecessary(eg.points, pointNumber + 1, Default::numFlexEGPoints))
            return nullptr;
        return &eg.points[pointNumber];
    };
    auto EG_target = [this, &opcode, egNumber](const ModKey& target, const OpcodeSpec<float>& spec) -> bool {
        const ModKey source = ModKey::createNXYZ(ModId::Envelope, id, egNumber);
        getOrCreateConnection(source, target).sourceDepth = opcode.read(spec);
        return true;
    };
    auto EG_target_cc = [this, &opcode, egNumber](const ModKey& target, const OpcodeSpec<float>& spec) -> bool {
        const ModKey source = ModKey::createNXYZ(ModId::Envelope, id, egNumber);
        const ModKey depth = ModKey::getSourceDepthKey(source, target);
        ASSERT(depth);
        Connection& conn = getOrCreateConnection(source, target);
        conn.sourceDepthMod = depth;
        processGenericCc(opcode, spec, depth);
        return true;
    };
    auto ensureFilter = [this, &opcode]() {
        ASSERT(opcode.parameters.size() >= 2);
        const unsigned index = opcode.parameters[1] - 1;
        return extendIfNecessary(filters, index + 1, Default::numFilters);
    };
    auto ensureEQ = [this, &opcode]() {
        ASSERT(opcode.parameters.size() >= 2);
        const unsigned index = opcode.parameters[1] - 1;
        return extendIfNecessary(equalizers, index + 1, Default::numEQs);
    };

    //
    switch (opcode.lettersOnlyHash) {

    // Flex envelopes
    case hash("eg&_dynamic"):
        return readInto(eg.dynamic, opcode, Default::flexEGDynamic);
    case hash("eg&_sustain"):
        eg.sustain = opcode.read(Default::flexEGSustain);
        break;
    case hash("eg&_time&"):
        if (FlexEGPoint* point = getOrCreateEGPoint())
            point->time = opcode.read(Default::flexEGPointTime);
        else
            return ParseResult::UnknownOpcode;
        break;
    case hash("eg&_time&_oncc&"):
        if (FlexEGPoint* point = getOrCreateEGPoint()) {
            auto ccNumber = opcode.parameters.back();
            if (ccNumber >= config::numCCs)
                return ParseResult::UnknownOpcode;
            point->ccTime[ccNumber] = opcode.read(Default::flexEGPointTimeMod);
        }
        else
            return ParseResult::UnknownOpcode;
        break;
    case hash("eg&_level&"):
        if (FlexEGPoint* point = getOrCreateEGPoint())
            point->level = opcode.read(Default::flexEGPointLevel);
        else
            return ParseResult::UnknownOpcode;
        break;
    case hash("eg&_level&_oncc&"):
        if (FlexEGPoint* point = getOrCreateEGPoint()) {
            auto ccNumber = opcode.parameters.back();
            if (ccNumber >= config::numCCs)
                return ParseResult::UnknownOpcode;
            point->ccLevel[ccNumber] = opcode.read(Default::flexEGPointLevelMod);
        }
        else
            return ParseResult::UnknownOpcode;
        break;
    case hash("eg&_shape&"):
        if (FlexEGPoint* point = getOrCreateEGPoint())
            point->setShape(opcode.read(Default::flexEGPointShape));
        else
            return ParseResult::UnknownOpcode;
        break;

    case hash("eg&_curve&"):
        if (FlexEGPoint* point = getOrCreateEGPoint())
            point->curveIndex = opcode.read(Default::curveCC);
        else
            return ParseResult::UnknownOpcode;
        break;

    // Modulation: Flex EG (targets)
    case hash("eg&_amplitude"):
        EG_target(ModKey::createNXYZ(ModId::Amplitude, id), Default::amplitudeMod);
        break;
    case_any_ccN("eg&_amplitude"):
        EG_target_cc(ModKey::createNXYZ(ModId::Amplitude, id), Default::amplitudeMod);
        break;
    case hash("eg&_pan"):
        EG_target(ModKey::createNXYZ(ModId::Pan, id), Default::panMod);
        break;
    case_any_ccN("eg&_pan"):
        EG_target_cc(ModKey::createNXYZ(ModId::Pan, id), Default::panMod);
        break;
    case hash("eg&_width"):
        EG_target(ModKey::createNXYZ(ModId::Width, id), Default::widthMod);
        break;
    case_any_ccN("eg&_width"):
        EG_target_cc(ModKey::createNXYZ(ModId::Width, id), Default::widthMod);
        break;
    case hash("eg&_position"): // sfizz extension
        EG_target(ModKey::createNXYZ(ModId::Position, id), Default::positionMod);
        break;
    case_any_ccN("eg&_position"): // sfizz extension
        EG_target_cc(ModKey::createNXYZ(ModId::Position, id), Default::positionMod);
        break;
    case hash("eg&_pitch"):
        EG_target(ModKey::createNXYZ(ModId::Pitch, id), Default::pitchMod);
        break;
    case_any_ccN("eg&_pitch"):
        EG_target_cc(ModKey::createNXYZ(ModId::Pitch, id), Default::pitchMod);
        break;
    case hash("eg&_volume"):
        EG_target(ModKey::createNXYZ(ModId::Volume, id), Default::volumeMod);
        break;
    case_any_ccN("eg&_volume"):
        EG_target_cc(ModKey::createNXYZ(ModId::Volume, id), Default::volumeMod);
        break;
    case hash("eg&_cutoff&"):
        if (!ensureFilter())
            return ParseResult::UnknownOpcode;
        EG_target(ModKey::createNXYZ(ModId::FilCutoff, id, opcode.parameters[1] - 1), Default::filterCutoffMod);
        break;
    case_any_ccN("eg&_cutoff&"):
        if (!ensureFilter())
            return ParseResult::UnknownOpcode;
        EG_target_cc(ModKey::createNXYZ(ModId::FilCutoff, id, opcode.parameters[1] - 1), Default::filterCutoffMod);
        break;
    case hash("eg&_resonance&"):
        if (!ensureFilter())
            return ParseResult::UnknownOpcode;
        EG_target(ModKey::createNXYZ(ModId::FilResonance, id, opcode.parameters[1] - 1), Default::filterResonanceMod);
        break;
    case_any_ccN("eg&_resonance&"):
        if (!ensureFilter())
            return ParseResult::UnknownOpcode;
        EG_target_cc(ModKey::createNXYZ(ModId::FilResonance, id, opcode.parameters[1] - 1), Default::filterResonanceMod);
        break;
    case hash("eg&_fil&gain"):
        if (!ensureFilter())
            return ParseResult::UnknownOpcode;
        EG_target(ModKey::createNXYZ(ModId::FilGain, id, opcode.parameters[1] - 1), Default::filterGainMod);
        break;
    case_any_ccN("eg&_fil&gain"):
        if (!ensureFilter())
            return ParseResult::UnknownOpcode;
        EG_target_cc(ModKey::createNXYZ(ModId::FilGain, id, opcode.parameters[1] - 1), Default::filterGainMod);
        break;
    case hash("eg&_eq&gain"):
        if (!ensureEQ())
            return ParseResult::UnknownOpcode;
        EG_target(ModKey::createNXYZ(ModId::EqGain, id, opcode.parameters[1] - 1), Default::eqGainMod);
        break;
    case_any_ccN("eg&_eq&gain"):
        if (!ensureEQ())
            return ParseResult::UnknownOpcode;
        EG_target_cc(ModKey::createNXYZ(ModId::EqGain, id, opcode.parameters[1] - 1), Default::eqGainMod);
        break;
    case hash("eg&_eq&freq"):
        if (!ensureEQ())
            return ParseResult::UnknownOpcode;
        EG_target(ModKey::createNXYZ(ModId::EqFrequency, id, opcode.parameters[1] - 1), Default::eqFrequencyMod);
        break;
    case_any_ccN("eg&_eq&freq"):
        if (!ensureEQ())
            return ParseResult::UnknownOpcode;
        EG_target_cc(ModKey::createNXYZ(ModId::EqFrequency, id, opcode.parameters[1] - 1), Default::eqFrequencyMod);
        break;
    case hash("eg&_eq&bw"):
        if (!ensureEQ())
            return ParseResult::UnknownOpcode;
        EG_target(ModKey::createNXYZ(ModId::EqBandwidth, id, opcode.parameters[1] - 1), Default::eqBandwidthMod);
        break;
    case_any_ccN("eg&_eq&bw"):
        if (!ensureEQ())
            return ParseResult::UnknownOpcode;
        EG_target_cc(ModKey::createNXYZ(ModId::EqBandwidth, id, opcode.parameters[1] - 1), Default::eqBandwidthMod);
        break;

    case hash("eg&_ampeg"):
    {
        auto [ampeg, status] = readChecked(opcode, Default::flexEGAmpeg);
        if (eg.ampeg != ampeg) {
            eg.ampeg = ampeg;
            flexAmpEG = absl::nullopt;
            for (size_t i = 0, n = flexEGs.size(); i < n && !flexAmpEG; ++i) {
                if (flexEGs[i].ampeg)
                    flexAmpEG = static_cast<uint8_t>(i);
            }
        }
        return status;
    }

    case hash("eg&_freq_lfo&"):
        if (opcode.parameters[1] == 0 || lfos.size() < static_cast<size_t>(opcode.parameters[1] - 1))
            return ParseResult::UnknownOpcode;

        EG_target(ModKey::createNXYZ(ModId::LFOFrequency, id, opcode.parameters[1] - 1), Default::lfoFreqMod);
        break;

    case_any_ccN("eg&_freq_lfo&"):
        if (opcode.parameters[1] == 0 || lfos.size() < static_cast<size_t>(opcode.parameters[1] - 1))
            return ParseResult::UnknownOpcode;

        EG_target_cc(ModKey::createNXYZ(ModId::LFOFrequency, id, opcode.parameters[1] - 1), Default::lfoFreqMod);
        break;


    default:
        return ParseResult::UnknownOpcode;
    }

    return ParseResult::Ok;
}

bool sfz::Region::processGenericCc(const Opcode& opcode, OpcodeSpec<float> spec, const ModKey& target)
{
    if (!opcode.isAnyCcN())
        return false;

    const auto ccNumber = opcode.parameters.back();
    if (ccNumber >= config::numCCs)
        return false;

    if (target) {
        // search an existing connection of same CC number and target
        // if it exists, modify, otherwise create
        auto it = std::find_if(connections.begin(), connections.end(),
            [ccNumber, &target, this](const Connection& x) -> bool
            {
                if (ccModulationIsPerVoice(ccNumber))
                    return x.source.id() == ModId::PerVoiceController &&
                        x.source.region() == id &&
                        x.source.parameters().cc == ccNumber &&
                        x.target == target;
                return x.source.id() == ModId::Controller &&
                    x.source.parameters().cc == ccNumber &&
                    x.target == target;
            });

        Connection *conn;
        if (it != connections.end())
            conn = &*it;
        else {
            connections.emplace_back();
            conn = &connections.back();
            conn->source = ModKey::createCC(ccNumber, 0, 0, 0);
            conn->target = target;
            conn->sourceDepthSet = false;
        }

        //
        ModKey::Parameters p = conn->source.parameters();
        switch (opcode.category) {
        case kOpcodeOnCcN:
            conn->sourceDepth = opcode.read(spec);
            conn->sourceDepthSet = true;
            break;
        case kOpcodeCurveCcN:
                p.curve = opcode.read(Default::curveCC);
            break;
        case kOpcodeStepCcN:
                p.step = spec.normalizeInput(opcode.read(Default::stepCC));
            break;
        case kOpcodeSmoothCcN:
            p.smooth = opcode.read(Default::smoothCC);
            break;
        default:
            assert(false);
            break;
        }

       if (ccModulationIsPerVoice(p.cc)) {
            conn->source = ModKey(ModId::PerVoiceController, id, p);
       } else {
            conn->source = ModKey(ModId::Controller, {}, p);
       }
    }

    return true;
}

float sfz::Region::getBaseGain() const noexcept
{
    float baseGain = amplitude;

    baseGain *= globalAmplitude;
    baseGain *= masterAmplitude;
    baseGain *= groupAmplitude;

    return baseGain;
}

float sfz::Region::getPhase(RandomGenerators& random) const noexcept
{
    float phase;
    if (oscillatorPhase >= 0)
        phase = oscillatorPhase;
    else
        phase = random.eventValue(0.0001f, 0.9999f);

    return phase;
}

void sfz::Region::offsetAllKeys(int offset, bool transposeKeyswitches) noexcept
{
    // Offset key range
    if (keyRange != Default::key.bounds) {
        const auto start = keyRange.getStart();
        const auto end = keyRange.getEnd();
        keyRange.setStart(offsetAndClampKey(start, offset));
        keyRange.setEnd(offsetAndClampKey(end, offset));
    }
    pitchKeycenter = offsetAndClampKey(pitchKeycenter, offset);

    // Offset key switches if requested (legacy sfizz behavior)
    if (transposeKeyswitches) {
        if (upKeyswitch)
            upKeyswitch = offsetAndClampKey(*upKeyswitch, offset);
        if (lastKeyswitch)
            lastKeyswitch = offsetAndClampKey(*lastKeyswitch, offset);
        if (downKeyswitch)
            downKeyswitch = offsetAndClampKey(*downKeyswitch, offset);
        if (previousKeyswitch)
            previousKeyswitch = offsetAndClampKey(*previousKeyswitch, offset);
    }

    // Offset crossfade ranges
    if (crossfadeKeyInRange != Default::crossfadeKeyInRange) {
        const auto start = crossfadeKeyInRange.getStart();
        const auto end = crossfadeKeyInRange.getEnd();
        crossfadeKeyInRange.setStart(offsetAndClampKey(start, offset));
        crossfadeKeyInRange.setEnd(offsetAndClampKey(end, offset));
    }

    if (crossfadeKeyOutRange != Default::crossfadeKeyOutRange) {
        const auto start = crossfadeKeyOutRange.getStart();
        const auto end = crossfadeKeyOutRange.getEnd();
        crossfadeKeyOutRange.setStart(offsetAndClampKey(start, offset));
        crossfadeKeyOutRange.setEnd(offsetAndClampKey(end, offset));
    }
}

float sfz::Region::getGainToEffectBus(unsigned number) const noexcept
{
    if (number >= gainToEffect.size())
        return 0.0;

    return gainToEffect[number];
}

float sfz::Region::getBendInCents(float bend) const noexcept
{
    return bend > 0.0f ? bend * static_cast<float>(bendUp) : -bend * static_cast<float>(bendDown);
}

sfz::Region::Connection* sfz::Region::getConnection(const ModKey& source, const ModKey& target)
{
    auto pred = [&source, &target](const Connection& c)
    {
        return c.source == source && c.target == target;
    };

    auto it = std::find_if(connections.begin(), connections.end(), pred);
    return (it == connections.end()) ? nullptr : &*it;
}

sfz::Region::Connection& sfz::Region::getOrCreateConnection(const ModKey& source, const ModKey& target)
{
    if (Connection* c = getConnection(source, target))
        return *c;

    sfz::Region::Connection c;
    c.source = source;
    c.target = target;

    connections.push_back(c);
    return connections.back();
}

sfz::Region::Connection* sfz::Region::getConnectionFromCC(int sourceCC, const ModKey& target)
{
    if (ccModulationIsPerVoice(sourceCC)) {
        for (sfz::Region::Connection& conn : connections) {
            if (conn.source.id() == sfz::ModId::PerVoiceController && conn.target == target && conn.source.region() == id) {
                const auto& p = conn.source.parameters();
                if (p.cc == sourceCC)
                    return &conn;
            }
        }
    } else {
        for (sfz::Region::Connection& conn : connections) {
            if (conn.source.id() == sfz::ModId::Controller && conn.target == target) {
                const auto& p = conn.source.parameters();
                if (p.cc == sourceCC)
                    return &conn;
            }
        }
    }
    return nullptr;
}

bool sfz::Region::disabled() const noexcept
{
    return sampleMissing || sampleEnd == 0;
}

absl::optional<float> sfz::Region::ccModDepth(int cc, ModId id, uint8_t N, uint8_t X, uint8_t Y, uint8_t Z) const noexcept
{
    const ModKey target = ModKey::createNXYZ(id, getId(), N, X, Y, Z);
    const Connection *conn = const_cast<Region*>(this)->getConnectionFromCC(cc, target);
    if (!conn)
        return {};
    return conn->sourceDepth;
}

absl::optional<sfz::ModKey::Parameters> sfz::Region::ccModParameters(int cc, ModId id, uint8_t N, uint8_t X, uint8_t Y, uint8_t Z) const noexcept
{
    const ModKey target = ModKey::createNXYZ(id, getId(), N, X, Y, Z);
    const Connection *conn = const_cast<Region*>(this)->getConnectionFromCC(cc, target);
    if (!conn)
        return {};
    return conn->source.parameters();
}


namespace {

using sfz::Opcode;
using sfz::OpcodeSpec;
using sfz::ModKey;
using sfz::ModId;
namespace Default = sfz::Default;

/**
 * @brief Collects opcodes, skipping those that keep their default value
 */
class OpcodeWriter {
public:
    explicit OpcodeWriter(std::vector<Opcode>& opcodes)
        : opcodes_(opcodes)
    {
    }

    void text(absl::string_view name, absl::string_view value)
    {
        opcodes_.emplace_back(name, value);
    }

    template <class T>
    void value(absl::string_view name, const OpcodeSpec<T>& spec, T value)
    {
        opcodes_.emplace_back(name, spec.toString(value));
    }

    // Skips the value when it is the default of the spec
    template <class T>
    void changed(absl::string_view name, const OpcodeSpec<T>& spec, T value)
    {
        changed(name, spec, value, static_cast<T>(spec));
    }

    // Skips the value when it is the given default, for specs shared by
    // opcodes with different defaults
    template <class T>
    void changed(absl::string_view name, const OpcodeSpec<T>& spec, T value, T reference)
    {
        if (value != reference)
            this->value(name, spec, value);
    }

    template <class T>
    void optional(absl::string_view name, const OpcodeSpec<T>& spec, const absl::optional<T>& value)
    {
        if (value)
            this->value(name, spec, *value);
    }

    template <class T, class U>
    void ccMap(absl::string_view prefix, absl::string_view suffix,
        const OpcodeSpec<T>& spec, const sfz::CCMap<U>& map, U reference)
    {
        for (const auto& item : map) {
            if (item.data != reference)
                value(absl::StrCat(prefix, item.cc, suffix), spec, static_cast<T>(item.data));
        }
    }

    template <class T>
    void modifierCurveMap(absl::string_view modifierPrefix, absl::string_view curvePrefix,
        const OpcodeSpec<T>& spec, const sfz::CCMap<sfz::ModifierCurvePair<T>>& map,
        const sfz::ModifierCurvePair<T>& reference)
    {
        for (const auto& item : map) {
            if (item.data.modifier != reference.modifier)
                value(absl::StrCat(modifierPrefix, item.cc), spec, item.data.modifier);
            if (item.data.curve != reference.curve || item.data.curveExplicit)
                value(absl::StrCat(curvePrefix, item.cc), Default::curveCC, item.data.curve);
        }
    }

private:
    std::vector<Opcode>& opcodes_;
};

const sfz::Region& defaultRegion()
{
    static const sfz::Region region { 0 };
    return region;
}

// 1-based index as used in opcode names
std::string index1(unsigned index)
{
    return absl::StrCat(index + 1);
}

/**
 * @brief Opcode stem and value spec of a modulation target, as in
 * `<stem>_onccN` for a CC source or `lfoN_<stem>` for an LFO source.
 */
struct TargetName {
    std::string stem;
    OpcodeSpec<float> spec;
};

absl::optional<TargetName> lfoOrEGTargetName(const ModKey& target)
{
    const ModKey::Parameters& p = target.parameters();
    switch (target.id()) {
    case ModId::Amplitude: return TargetName { "amplitude", Default::amplitudeMod };
    case ModId::Pan: return TargetName { "pan", Default::panMod };
    case ModId::Width: return TargetName { "width", Default::widthMod };
    case ModId::Position: return TargetName { "position", Default::positionMod };
    case ModId::Pitch: return TargetName { "pitch", Default::pitchMod };
    case ModId::Volume: return TargetName { "volume", Default::volumeMod };
    case ModId::FilCutoff: return TargetName { absl::StrCat("cutoff", index1(p.N)), Default::filterCutoffMod };
    case ModId::FilResonance: return TargetName { absl::StrCat("resonance", index1(p.N)), Default::filterResonanceMod };
    case ModId::FilGain: return TargetName { absl::StrCat("fil", index1(p.N), "gain"), Default::filterGainMod };
    case ModId::EqGain: return TargetName { absl::StrCat("eq", index1(p.N), "gain"), Default::eqGainMod };
    case ModId::EqFrequency: return TargetName { absl::StrCat("eq", index1(p.N), "freq"), Default::eqFrequencyMod };
    case ModId::EqBandwidth: return TargetName { absl::StrCat("eq", index1(p.N), "bw"), Default::eqBandwidthMod };
    case ModId::LFOFrequency: return TargetName { absl::StrCat("freq_lfo", index1(p.N)), Default::lfoFreqMod };
    default: return absl::nullopt;
    }
}

/**
 * @brief Opcode stem and spec of a connection whose source is not a CC,
 * for instance `lfo1_pitch` or `fileg_depth`.
 */
absl::optional<TargetName> connectionName(const ModKey& source, const ModKey& target)
{
    const ModKey::Parameters& sp = source.parameters();
    const ModKey::Parameters& tp = target.parameters();

    switch (source.id()) {
    case ModId::AmpLFO:
        if (target.id() == ModId::Volume)
            return TargetName { "amplfo_depth", Default::ampLFODepth };
        break;
    case ModId::PitchLFO:
        if (target.id() == ModId::Pitch)
            return TargetName { "pitchlfo_depth", Default::pitchLFODepth };
        break;
    case ModId::FilLFO:
        if (target.id() == ModId::FilCutoff && tp.N == 0)
            return TargetName { "fillfo_depth", Default::filLFODepth };
        break;
    case ModId::PitchEG:
        if (target.id() == ModId::Pitch)
            return TargetName { "pitcheg_depth", Default::egDepth };
        break;
    case ModId::FilEG:
        if (target.id() == ModId::FilCutoff && tp.N == 0)
            return TargetName { "fileg_depth", Default::egDepth };
        break;
    case ModId::LFO:
        if (auto name = lfoOrEGTargetName(target)) {
            if (target.id() == ModId::LFOFrequency)
                break;

            name->stem = absl::StrCat("lfo", index1(sp.N), "_", name->stem);
            return name;
        }
        break;
    case ModId::Envelope:
        if (auto name = lfoOrEGTargetName(target)) {
            name->stem = absl::StrCat("eg", index1(sp.N), "_", name->stem);
            return name;
        }
        break;
    case ModId::ChannelAftertouch:
    case ModId::PolyAftertouch: {
        const char* suffix = (source.id() == ModId::ChannelAftertouch) ? "chanaft" : "polyaft";
        switch (target.id()) {
        case ModId::FilCutoff:
            return TargetName { absl::StrCat("cutoff", index1(tp.N), "_", suffix), Default::filterCutoffMod };
        case ModId::AmpLFODepth:
            return TargetName { absl::StrCat("amplfo_depth", suffix), Default::volumeMod };
        case ModId::PitchLFODepth:
            return TargetName { absl::StrCat("pitchlfo_depth", suffix), Default::pitchMod };
        case ModId::FilLFODepth:
            return TargetName { absl::StrCat("fillfo_depth", suffix), Default::filterCutoffMod };
        case ModId::AmpLFOFrequency:
            return TargetName { absl::StrCat("amplfo_freq", suffix), Default::lfoFreqMod };
        case ModId::PitchLFOFrequency:
            return TargetName { absl::StrCat("pitchlfo_freq", suffix), Default::lfoFreqMod };
        case ModId::FilLFOFrequency:
            return TargetName { absl::StrCat("fillfo_freq", suffix), Default::lfoFreqMod };
        default:
            break;
        }
        break;
    }
    default:
        break;
    }

    return absl::nullopt;
}

/**
 * @brief Opcode stem and spec of a CC modulation target, as in `<stem>_onccN`
 */
absl::optional<TargetName> ccTargetName(const sfz::Region& region, const ModKey& target)
{
    const ModKey::Parameters& p = target.parameters();
    switch (target.id()) {
    case ModId::Amplitude: return TargetName { "amplitude", Default::amplitudeMod };
    case ModId::Pan: return TargetName { "pan", Default::panMod };
    case ModId::Width: return TargetName { "width", Default::widthMod };
    case ModId::Position: return TargetName { "position", Default::positionMod };
    case ModId::Pitch: return TargetName { "pitch", Default::pitchMod };
    case ModId::Volume: return TargetName { "volume", Default::volumeMod };
    case ModId::OscillatorDetune: return TargetName { "oscillator_detune", Default::oscillatorDetuneMod };
    case ModId::OscillatorModDepth: return TargetName { "oscillator_mod_depth", Default::oscillatorModDepthMod };
    case ModId::FilCutoff: return TargetName { absl::StrCat("cutoff", index1(p.N)), Default::filterCutoffMod };
    case ModId::FilResonance: return TargetName { absl::StrCat("resonance", index1(p.N)), Default::filterResonanceMod };
    case ModId::FilGain: return TargetName { absl::StrCat("fil", index1(p.N), "_gain"), Default::filterGainMod };
    case ModId::EqGain: return TargetName { absl::StrCat("eq", index1(p.N), "_gain"), Default::eqGainMod };
    case ModId::EqFrequency: return TargetName { absl::StrCat("eq", index1(p.N), "_freq"), Default::eqFrequencyMod };
    case ModId::EqBandwidth: return TargetName { absl::StrCat("eq", index1(p.N), "_bw"), Default::eqBandwidthMod };
    case ModId::PitchEGDepth: return TargetName { "pitcheg_depth", Default::pitchMod };
    case ModId::FilEGDepth: return TargetName { "fileg_depth", Default::filterCutoffMod };
    case ModId::AmpLFODepth: return TargetName { "amplfo_depth", Default::volumeMod };
    case ModId::PitchLFODepth: return TargetName { "pitchlfo_depth", Default::pitchMod };
    case ModId::FilLFODepth: return TargetName { "fillfo_depth", Default::filterCutoffMod };
    case ModId::AmpLFOFrequency: return TargetName { "amplfo_freq", Default::lfoFreqMod };
    case ModId::PitchLFOFrequency: return TargetName { "pitchlfo_freq", Default::lfoFreqMod };
    case ModId::FilLFOFrequency: return TargetName { "fillfo_freq", Default::lfoFreqMod };
    case ModId::LFOFrequency: return TargetName { absl::StrCat("lfo", index1(p.N), "_freq"), Default::lfoFreqMod };
    case ModId::LFOBeats: return TargetName { absl::StrCat("lfo", index1(p.N), "_beats"), Default::lfoBeatsMod };
    case ModId::LFOPhase: return TargetName { absl::StrCat("lfo", index1(p.N), "_phase"), Default::lfoPhaseMod };
    default:
        break;
    }

    // Depth of an LFO or EG modulation: named after the connection it modulates
    for (const sfz::Region::Connection& connection : region.connections) {
        if (connection.sourceDepthMod == target) {
            if (connection.source.id() == ModId::LFO || connection.source.id() == ModId::Envelope)
                return connectionName(connection.source, connection.target);
        }
    }

    return absl::nullopt;
}

bool isDefaultConnection(const sfz::Region& region, const sfz::Region::Connection& connection)
{
    const ModKey& source = connection.source;
    const ModKey& target = connection.target;

    // Amplitude envelope, added on load
    if (target.id() == ModId::MasterAmplitude && connection.sourceDepth == 1.0f) {
        if (source.id() == ModId::AmpEG)
            return true;

        if (source.id() == ModId::Envelope && region.flexAmpEG && source.parameters().N == *region.flexAmpEG)
            return true;
    }

    // Default controllers, added on load
    if (connection.implicitCC && source.id() == ModId::Controller && connection.sourceDepth == 1.0f) {
        const ModKey::Parameters& p = source.parameters();
        if (p.cc == 7 && p.curve == 4 && p.smooth == 10 && p.step == 0.0f && target.id() == ModId::Amplitude)
            return true;
        if (p.cc == 10 && p.curve == 1 && p.smooth == 10 && p.step == 0.0f && target.id() == ModId::Pan)
            return true;
        if (p.cc == 11 && p.curve == 4 && p.smooth == 10 && p.step == 0.0f && target.id() == ModId::Amplitude)
            return true;
    }

    return false;
}

void writeConnections(const sfz::Region& region, OpcodeWriter& writer)
{
    const ModKey::Parameters defaultParameters = ModKey::createCC(0, 0, 0, 0).parameters();

    for (const sfz::Region::Connection& connection : region.connections) {
        if (isDefaultConnection(region, connection))
            continue;

        const ModKey& source = connection.source;
        if (source.id() == ModId::Controller || source.id() == ModId::PerVoiceController) {
            const auto name = ccTargetName(region, connection.target);
            if (!name)
                continue;

            const ModKey::Parameters& p = source.parameters();
            if (connection.sourceDepthSet)
                writer.value(absl::StrCat(name->stem, "_oncc", p.cc), name->spec, connection.sourceDepth);
            if (p.curve != defaultParameters.curve)
                writer.value(absl::StrCat(name->stem, "_curvecc", p.cc), Default::curveCC, p.curve);
            if (p.step != defaultParameters.step)
                writer.value(absl::StrCat(name->stem, "_stepcc", p.cc), Default::stepCC, name->spec.denormalizeInput(p.step));
            if (p.smooth != defaultParameters.smooth)
                writer.value(absl::StrCat(name->stem, "_smoothcc", p.cc), Default::smoothCC, p.smooth);
            if (!connection.sourceDepthSet && p.curve == defaultParameters.curve
                && p.step == defaultParameters.step && p.smooth == defaultParameters.smooth)
                writer.value(absl::StrCat(name->stem, "_curvecc", p.cc), Default::curveCC, p.curve); // creates the connection
            continue;
        }

        const auto name = connectionName(source, connection.target);
        if (!name)
            continue;

        // Always written, as it creates the connection
        writer.value(name->stem, name->spec, connection.sourceDepth);

        if (connection.velToDepth != 0.0f) {
            if (source.id() == ModId::PitchEG)
                writer.value("pitcheg_veltodepth", Default::egVel2Depth, connection.velToDepth);
            else if (source.id() == ModId::FilEG)
                writer.value("fileg_veltodepth", Default::egVel2Depth, connection.velToDepth);
        }
    }
}

void writeEG(const sfz::EGDescription& eg, const sfz::EGDescription& reference,
    absl::string_view prefix, OpcodeWriter& writer)
{
    auto name = [prefix](absl::string_view param) { return absl::StrCat(prefix, param); };

    writer.changed(name("delay"), Default::egTime, eg.delay);
    writer.changed(name("start"), Default::egPercent, eg.start);
    writer.changed(name("attack"), Default::egTime, eg.attack);
    writer.changed(name("hold"), Default::egTime, eg.hold);
    writer.changed(name("decay"), Default::egTime, eg.decay);
    writer.changed(name("sustain"), Default::egPercent, eg.sustain, reference.sustain);
    writer.changed(name("release"), Default::egRelease, eg.release, reference.release);
    writer.optional(name("attack_shape"), Default::egShape, eg.attackShape);
    writer.optional(name("decay_shape"), Default::egShape, eg.decayShape);
    writer.optional(name("hold_shape"), Default::egShape, eg.holdShape);
    writer.optional(name("release_shape"), Default::egShape, eg.releaseShape);
    writer.optional(name("sustain_shape"), Default::egShape, eg.sustainShape);
    writer.changed(name("veltodelay"), Default::egTimeMod, eg.vel2delay);
    writer.changed(name("veltoattack"), Default::egTimeMod, eg.vel2attack);
    writer.changed(name("veltohold"), Default::egTimeMod, eg.vel2hold);
    writer.changed(name("veltodecay"), Default::egTimeMod, eg.vel2decay);
    writer.changed(name("veltosustain"), Default::egPercentMod, eg.vel2sustain);
    writer.changed(name("veltorelease"), Default::egTimeMod, eg.vel2release);

    const sfz::ModifierCurvePair<float> timeReference { Default::egTimeMod, Default::curveCC };
    const sfz::ModifierCurvePair<float> percentReference { Default::egPercentMod, Default::curveCC };
    writer.modifierCurveMap(name("delay_oncc"), name("delay_curvecc"), Default::egTimeMod, eg.ccDelay, timeReference);
    writer.modifierCurveMap(name("start_oncc"), name("start_curvecc"), Default::egPercentMod, eg.ccStart, percentReference);
    writer.modifierCurveMap(name("attack_oncc"), name("attack_curvecc"), Default::egTimeMod, eg.ccAttack, timeReference);
    writer.modifierCurveMap(name("hold_oncc"), name("hold_curvecc"), Default::egTimeMod, eg.ccHold, timeReference);
    writer.modifierCurveMap(name("decay_oncc"), name("decay_curvecc"), Default::egTimeMod, eg.ccDecay, timeReference);
    writer.modifierCurveMap(name("sustain_oncc"), name("sustain_curvecc"), Default::egPercentMod, eg.ccSustain, percentReference);
    writer.modifierCurveMap(name("release_oncc"), name("release_curvecc"), Default::egTimeMod, eg.ccRelease, timeReference);

    writer.changed(name("dynamic"), Default::egDynamic, eg.dynamic);
}

void writeLFOv1(const sfz::LFODescription& lfo, absl::string_view prefix, OpcodeWriter& writer)
{
    auto name = [prefix](absl::string_view param) { return absl::StrCat(prefix, param); };

    writer.changed(name("delay"), Default::lfoDelay, lfo.delay);
    writer.changed(name("fade"), Default::lfoFade, lfo.fade);
    writer.changed(name("freq"), Default::lfoFreq, lfo.freq);
    if (!lfo.sub.empty() && lfo.sub[0].wave != sfz::LFOWave::Sine)
        writer.value(name("wave"), Default::lfoWave, lfo.sub[0].wave);
}

void writeLFO(const sfz::LFODescription& lfo, unsigned index, OpcodeWriter& writer)
{
    const std::string prefix = absl::StrCat("lfo", index1(index), "_");
    auto name = [&prefix](absl::string_view param) { return absl::StrCat(prefix, param); };

    // Always written, as it creates the LFO
    writer.value(name("freq"), Default::lfoFreq, lfo.freq);
    writer.changed(name("beats"), Default::lfoBeats, lfo.beats);
    writer.changed(name("phase"), Default::lfoPhase, lfo.phase0);
    writer.changed(name("delay"), Default::lfoDelay, lfo.delay);
    writer.ccMap(name("delay_oncc"), "", Default::lfoDelayMod, lfo.delayCC, static_cast<float>(Default::lfoDelayMod));
    writer.changed(name("fade"), Default::lfoFade, lfo.fade);
    writer.ccMap(name("fade_oncc"), "", Default::lfoFadeMod, lfo.fadeCC, static_cast<float>(Default::lfoFadeMod));
    writer.changed(name("count"), Default::lfoCount, static_cast<uint32_t>(lfo.count));

    if (lfo.seq) {
        writer.value(name("steps"), Default::lfoSteps, static_cast<uint32_t>(lfo.seq->steps.size()));
        for (size_t i = 0; i < lfo.seq->steps.size(); ++i)
            writer.value(name(absl::StrCat("step", index1(i))), Default::lfoStepX, lfo.seq->steps[i]);
    }

    const sfz::LFODescription::Sub subReference;
    for (size_t i = 0; i < lfo.sub.size(); ++i) {
        const sfz::LFODescription::Sub& sub = lfo.sub[i];
        const std::string subIndex = index1(i);
        // The wave of the last sub is always written, as it creates the subs
        if (i + 1 == lfo.sub.size() && i > 0)
            writer.value(name(absl::StrCat("wave", subIndex)), Default::lfoWave, sub.wave);
        else
            writer.changed(name(absl::StrCat("wave", subIndex)), Default::lfoWave, sub.wave);
        writer.changed(name(absl::StrCat("offset", subIndex)), Default::lfoOffset, sub.offset);
        writer.changed(name(absl::StrCat("ratio", subIndex)), Default::lfoRatio, sub.ratio);
        writer.changed(name(absl::StrCat("scale", subIndex)), Default::lfoScale, sub.scale);
    }
}

void writeFlexEG(const sfz::FlexEGDescription& eg, unsigned index, OpcodeWriter& writer)
{
    const std::string prefix = absl::StrCat("eg", index1(index), "_");
    auto name = [&prefix](absl::string_view param) { return absl::StrCat(prefix, param); };

    writer.changed(name("dynamic"), Default::flexEGDynamic, eg.dynamic);
    writer.changed(name("sustain"), Default::flexEGSustain, static_cast<int32_t>(eg.sustain));
    writer.changed(name("ampeg"), Default::flexEGAmpeg, eg.ampeg);

    // Points are numbered from 0. Their time and level are always written,
    // as they create the points.
    for (size_t i = 0; i < eg.points.size(); ++i) {
        const sfz::FlexEGPoint& point = eg.points[i];
        const std::string pointIndex = absl::StrCat(i);
        writer.value(name(absl::StrCat("time", pointIndex)), Default::flexEGPointTime, point.time);
        writer.ccMap(name(absl::StrCat("time", pointIndex, "_oncc")), "", Default::flexEGPointTimeMod,
            point.ccTime, static_cast<float>(Default::flexEGPointTimeMod));
        writer.value(name(absl::StrCat("level", pointIndex)), Default::flexEGPointLevel, point.level);
        writer.ccMap(name(absl::StrCat("level", pointIndex, "_oncc")), "", Default::flexEGPointLevelMod,
            point.ccLevel, static_cast<float>(Default::flexEGPointLevelMod));
        if (point.shape() != Default::flexEGPointShape)
            writer.value(name(absl::StrCat("shape", pointIndex)), Default::flexEGPointShape, point.shape());

        if (point.curveIndex != Default::curveCC)
            writer.value(name(absl::StrCat("curve", pointIndex)), Default::curveCC, point.curveIndex);
    }

    if (eg.points.empty())
        writer.value(name("sustain"), Default::flexEGSustain, static_cast<int32_t>(eg.sustain));
}

} // namespace

void sfz::Region::generateOpcodes(std::vector<Opcode>& opcodes) const
{
    const Region& ref = defaultRegion();
    OpcodeWriter w(opcodes);

    // Sound source: sample playback
    if (!sampleId.filename().empty())
        w.text("sample", sampleId.filename());
    if (sampleId.isReverse())
        w.text("direction", "reverse");
    w.optional("sample_quality", Default::sampleQuality, sampleQuality);
    w.changed("delay", Default::delay, delay);
    w.modifierCurveMap("delay_oncc", "delay_curvecc", Default::delayMod, delayCC,
        ModifierCurvePair<float> { Default::delayMod, Default::curveCC });
    w.changed("delay_random", Default::delayRandom, delayRandom);
    w.changed("offset", Default::offset, offset);
    w.changed("offset_random", Default::offsetRandom, offsetRandom);
    w.modifierCurveMap("offset_oncc", "offset_curvecc", Default::offsetMod, offsetCC,
        ModifierCurvePair<int64_t> { Default::offsetMod, Default::curveCC });
    w.changed("sync_beats", Default::syncBeats, syncBeats);
    w.changed("sync_offset", Default::syncOffset, syncOffset);
    if (sampleEnd < fileSampleEnd && sampleEnd != ref.sampleEnd)
        w.value("end", Default::sampleEnd, sampleEnd);
    w.ccMap("end_oncc", "", Default::sampleEndMod, endCC, static_cast<int64_t>(Default::sampleEndMod));

    // The loop is set from the sample file on load when the opcodes leave
    // it unset, so only write what differs from the loop of the file.
    int64_t loadedLoopStart = ref.loopRange.getStart();
    int64_t loadedLoopEnd = ref.loopRange.getEnd();
    absl::optional<LoopMode> loadedLoopMode;
    if (!isOscillator()) {
        if (fileLoopRange) {
            loadedLoopStart = fileLoopRange->getStart();
            loadedLoopEnd = fileLoopRange->getEnd();
            loadedLoopMode = LoopMode::loop_continuous;
        } else {
            loadedLoopEnd = sampleEnd;
            if (isRelease())
                loadedLoopMode = LoopMode::one_shot;
        }

        if (!loopRange.isValid())
            loadedLoopMode = absl::nullopt;
    }

    // `count` sets the loop mode, which is written next
    w.optional("count", Default::sampleCount, sampleCount);
    if (loopMode && (loopMode != loadedLoopMode || sampleCount))
        w.value("loop_mode", Default::loopMode, *loopMode);
    if (loopRange.getStart() != loadedLoopStart)
        w.value("loop_start", Default::loopStart, loopRange.getStart());
    if (loopRange.getEnd() != loadedLoopEnd)
        w.value("loop_end", Default::loopEnd, loopRange.getEnd());
    w.ccMap("loop_start_oncc", "", Default::loopMod, loopStartCC, static_cast<int64_t>(Default::sampleEndMod));
    w.ccMap("loop_end_oncc", "", Default::loopMod, loopEndCC, static_cast<int64_t>(Default::sampleEndMod));
    w.optional("loop_count", Default::loopCount, loopCount);
    w.changed("loop_crossfade", Default::loopCrossfade, loopCrossfade);

    // Wavetable oscillator
    w.changed("oscillator_phase", Default::oscillatorPhase, oscillatorPhase);
    w.changed("oscillator", Default::oscillator, oscillatorEnabled);
    w.changed("oscillator_mode", Default::oscillatorMode, static_cast<int32_t>(oscillatorMode));
    w.changed("oscillator_multi", Default::oscillatorMulti, static_cast<int32_t>(oscillatorMulti));
    w.changed("oscillator_detune", Default::oscillatorDetune, oscillatorDetune);
    w.changed("oscillator_mod_depth", Default::oscillatorModDepth, oscillatorModDepth);
    if (oscillatorQuality)
        w.value("oscillator_quality", Default::oscillatorQuality, static_cast<int32_t>(*oscillatorQuality));

    // Instrument settings: voice lifecycle
    w.changed("group", Default::group, group);
    w.changed("output", Default::output, output);
    w.optional("off_by", Default::group, offBy);
    // `off_time` sets the off mode, which is written next
    w.changed("off_time", Default::offTime, offTime);
    if (offMode != ref.offMode || offTime != ref.offTime)
        w.value("off_mode", Default::offMode, offMode);
    w.optional("off_shape", Default::egShape, offShape);
    w.changed("polyphony", Default::polyphony, polyphony);
    w.optional("note_polyphony", Default::notePolyphony, notePolyphony);
    w.changed("note_selfmask", Default::selfMask, selfMask);
    w.changed("rt_dead", Default::rtDead, rtDead);

    // Region logic: key mapping
    if (!triggerOnNote) {
        // An invalid key disables note triggers, and resets the key range
        if (keyRange.getEnd() == Default::key)
            w.text("key", "-1");
        else
            w.text("hikey", "-1");
    }
    w.changed("lokey", Default::loKey, keyRange.getStart());
    if (triggerOnNote)
        w.changed("hikey", Default::hiKey, keyRange.getEnd());
    w.changed("lovel", Default::loVel, velocityRange.getStart());
    w.changed("hivel", Default::hiVel, velocityRange.getEnd());

    // Region logic: MIDI conditions
    w.changed("lobend", Default::loBend, bendRange.getStart());
    w.changed("hibend", Default::hiBend, bendRange.getEnd());
    w.changed("loprog", Default::loProgram, programRange.getStart());
    w.changed("hiprog", Default::hiProgram, programRange.getEnd());
    for (const auto& item : ccConditions) {
        const int cc = item.cc;
        const bool special = cc == ExtendedCCs::pitchBend || cc == ExtendedCCs::bipolarRandom
            || cc == AriaExtendedCCs::keydelta || cc == AriaExtendedCCs::absoluteKeydelta;
        const OpcodeSpec<float> fullRange { 0.0f, { -1000.0f, 1000.0f }, kPermissiveBounds };
        const OpcodeSpec<float> loSpec = special ? fullRange : Default::loNormalized;
        const OpcodeSpec<float> hiSpec = special ? fullRange : Default::hiNormalized;
        if (special || item.data.getStart() != Default::loNormalized)
            w.value(absl::StrCat("lohdcc", cc), loSpec, item.data.getStart());
        if (special || item.data.getEnd() != Default::hiNormalized)
            w.value(absl::StrCat("hihdcc", cc), hiSpec, item.data.getEnd());
    }

    if (lastKeyswitch)
        w.value("sw_last", Default::key, *lastKeyswitch);
    if (lastKeyswitchRange) {
        w.value("sw_lolast", Default::key, lastKeyswitchRange->getStart());
        w.value("sw_hilast", Default::key, lastKeyswitchRange->getEnd());
    }
    if (keyswitchLabel)
        w.text("sw_label", *keyswitchLabel);
    w.optional("sw_down", Default::key, downKeyswitch);
    w.optional("sw_up", Default::key, upKeyswitch);
    w.optional("sw_previous", Default::key, previousKeyswitch);
    w.optional("sw_default", Default::key, defaultSwitch);
    w.changed("sw_vel", Default::velocityOverride, velocityOverride);
    w.changed("sustain_cc", Default::sustainCC, sustainCC);
    w.changed("sostenuto_cc", Default::sostenutoCC, sostenutoCC);
    w.changed("sustain_lo", Default::sustainThreshold, sustainThreshold);
    w.changed("sostenuto_lo", Default::sostenutoThreshold, sostenutoThreshold);
    w.changed("sustain_sw", Default::checkSustain, checkSustain);
    w.changed("sostenuto_sw", Default::checkSostenuto, checkSostenuto);

    // Region logic: internal conditions
    w.changed("lochanaft", Default::loChannelAftertouch, aftertouchRange.getStart());
    w.changed("hichanaft", Default::hiChannelAftertouch, aftertouchRange.getEnd());
    w.changed("lopolyaft", Default::loPolyAftertouch, polyAftertouchRange.getStart());
    w.changed("hipolyaft", Default::hiPolyAftertouch, polyAftertouchRange.getEnd());
    w.changed("lobpm", Default::loBPM, bpmRange.getStart());
    w.changed("hibpm", Default::hiBPM, bpmRange.getEnd());
    w.changed("lorand", Default::loNormalized, randRange.getStart());
    w.changed("hirand", Default::hiNormalized, randRange.getEnd());
    w.changed("seq_length", Default::sequence, sequenceLength);
    if (usesSequenceSwitches)
        w.value("seq_position", Default::sequence, sequencePosition);
    if (useTimerRange) {
        w.value("lotimer", Default::loTimer, timerRange.getStart());
        w.value("hitimer", Default::hiTimer, timerRange.getEnd());
    }

    // Region logic: triggers
    w.changed("trigger", Default::trigger, trigger);
    for (const auto& item : ccTriggers) {
        if (triggerOnCC || item.data.getStart() != Default::loNormalized)
            w.value(absl::StrCat("start_lohdcc", item.cc), Default::loNormalized, item.data.getStart());
        if (triggerOnCC || item.data.getEnd() != Default::hiNormalized)
            w.value(absl::StrCat("start_hihdcc", item.cc), Default::hiNormalized, item.data.getEnd());
    }

    // Performance parameters: amplifier
    w.changed("volume", Default::volume, volume);
    w.changed("amplitude", Default::amplitude, amplitude);
    w.changed("pan", Default::pan, pan);
    w.changed("pan_law", Default::panLaw, panLaw);
    w.changed("width", Default::width, width);
    w.optional("width_law", Default::widthLaw, widthLaw);
    w.changed("position", Default::position, position);
    w.changed("amp_keycenter", Default::key, ampKeycenter);
    w.changed("amp_keytrack", Default::ampKeytrack, ampKeytrack);
    w.changed("amp_veltrack", Default::ampVeltrack, ampVeltrack);
    w.modifierCurveMap("amp_veltrack_oncc", "amp_veltrack_curvecc", Default::ampVeltrackMod, ampVeltrackCC,
        ModifierCurvePair<float> { Default::ampVeltrackMod, Default::curveCC });
    for (const auto& point : velocityPoints)
        w.value(absl::StrCat("amp_velcurve_", point.first), Default::ampVelcurve, point.second);
    w.changed("amp_random", Default::ampRandom, ampRandom);
    w.changed("xfin_lokey", Default::loKey, crossfadeKeyInRange.getStart());
    w.changed("xfin_hikey", Default::loKey, crossfadeKeyInRange.getEnd());
    w.changed("xfout_lokey", Default::hiKey, crossfadeKeyOutRange.getStart());
    w.changed("xfout_hikey", Default::hiKey, crossfadeKeyOutRange.getEnd());
    w.changed("xfin_lovel", Default::xfinLo, crossfadeVelInRange.getStart());
    w.changed("xfin_hivel", Default::xfinHi, crossfadeVelInRange.getEnd(), ref.crossfadeVelInRange.getEnd());
    w.changed("xfout_lovel", Default::xfoutLo, crossfadeVelOutRange.getStart());
    w.changed("xfout_hivel", Default::xfoutHi, crossfadeVelOutRange.getEnd());
    w.changed("xf_keycurve", Default::crossfadeCurve, crossfadeKeyCurve);
    w.changed("xf_velcurve", Default::crossfadeCurve, crossfadeVelCurve);
    w.changed("xf_cccurve", Default::crossfadeCurve, crossfadeCCCurve);
    for (const auto& item : crossfadeCCInRange) {
        w.value(absl::StrCat("xfin_locc", item.cc), Default::xfinLo, item.data.getStart());
        w.value(absl::StrCat("xfin_hicc", item.cc), Default::xfinHi, item.data.getEnd());
    }
    for (const auto& item : crossfadeCCOutRange) {
        w.value(absl::StrCat("xfout_locc", item.cc), Default::xfoutLo, item.data.getStart());
        w.value(absl::StrCat("xfout_hicc", item.cc), Default::xfoutHi, item.data.getEnd());
    }
    w.changed("rt_decay", Default::rtDecay, rtDecay);
    w.changed("global_amplitude", Default::amplitude, globalAmplitude);
    w.changed("master_amplitude", Default::amplitude, masterAmplitude);
    w.changed("group_amplitude", Default::amplitude, groupAmplitude);
    w.changed("global_volume", Default::volume, globalVolume);
    w.changed("master_volume", Default::volume, masterVolume);
    w.changed("group_volume", Default::volume, groupVolume);

    // Performance parameters: filters
    for (size_t i = 0; i < filters.size(); ++i) {
        const FilterDescription& filter = filters[i];
        const std::string n = index1(i);
        // Always written, as it creates the filter
        w.value(absl::StrCat("fil", n, "_type"), Default::filter, filter.type);
        w.changed(absl::StrCat("cutoff", n), Default::filterCutoff, filter.cutoff);
        w.changed(absl::StrCat("resonance", n), Default::filterResonance, filter.resonance);
        w.changed(absl::StrCat("fil", n, "_gain"), Default::filterGain, filter.gain);
        w.changed(absl::StrCat("fil", n, "_keytrack"), Default::filterKeytrack, filter.keytrack);
        w.changed(absl::StrCat("fil", n, "_keycenter"), Default::key, filter.keycenter);
        w.changed(absl::StrCat("fil", n, "_veltrack"), Default::filterVeltrack, filter.veltrack);
        w.modifierCurveMap(absl::StrCat("fil", n, "_veltrack_oncc"), absl::StrCat("fil", n, "_veltrack_curvecc"),
            Default::filterVeltrackMod, filter.veltrackCC, ModifierCurvePair<float> { Default::filterVeltrackMod, Default::curveCC });
        w.changed(absl::StrCat("fil", n, "_random"), Default::filterRandom, filter.random);
    }

    // Performance parameters: EQ
    for (size_t i = 0; i < equalizers.size(); ++i) {
        const EQDescription& eq = equalizers[i];
        const std::string n = index1(i);
        // Always written, as it creates the EQ
        w.value(absl::StrCat("eq", n, "_type"), Default::eq, eq.type);
        w.changed(absl::StrCat("eq", n, "_bw"), Default::eqBandwidth, eq.bandwidth);
        w.changed(absl::StrCat("eq", n, "_freq"), Default::eqFrequency, eq.frequency);
        w.changed(absl::StrCat("eq", n, "_gain"), Default::eqGain, eq.gain);
        w.changed(absl::StrCat("eq", n, "_keytrack"), Default::eqKeytrack, eq.keytrack);
        w.changed(absl::StrCat("eq", n, "_keycenter"), Default::key, eq.keycenter);
        w.changed(absl::StrCat("eq", n, "_veltofreq"), Default::eqVel2Frequency, eq.vel2frequency);
        w.changed(absl::StrCat("eq", n, "_veltogain"), Default::eqVel2Gain, eq.vel2gain);
    }

    // Performance parameters: pitch
    if (pitchKeycenterFromSample)
        w.text("pitch_keycenter", "sample");
    else
        w.changed("pitch_keycenter", Default::key, pitchKeycenter);
    w.changed("pitch_keytrack", Default::pitchKeytrack, pitchKeytrack);
    w.changed("pitch_veltrack", Default::pitchVeltrack, pitchVeltrack);
    w.modifierCurveMap("pitch_veltrack_oncc", "pitch_veltrack_curvecc", Default::pitchVeltrackMod, pitchVeltrackCC,
        ModifierCurvePair<float> { Default::pitchVeltrackMod, Default::curveCC });
    w.changed("pitch_random", Default::pitchRandom, pitchRandom);
    w.changed("transpose", Default::transpose, transpose);
    w.changed("pitch", Default::pitch, pitch);
    w.changed("bend_up", Default::bendUp, bendUp);
    w.changed("bend_down", Default::bendDown, bendDown);
    w.changed("bend_step", Default::bendStep, bendStep);
    w.changed("bend_smooth", Default::smoothCC, bendSmooth);

    // Effect sends, the first one being the main output
    for (size_t i = 1; i < gainToEffect.size(); ++i)
        w.value(absl::StrCat("effect", i), Default::effect, gainToEffect[i]);

    // Envelopes
    writeEG(amplitudeEG, ref.amplitudeEG, "ampeg_", w);
    if (pitchEG)
        writeEG(*pitchEG, EGDescription(), "pitcheg_", w);
    if (filterEG)
        writeEG(*filterEG, EGDescription(), "fileg_", w);
    for (size_t i = 0; i < flexEGs.size(); ++i)
        writeFlexEG(flexEGs[i], static_cast<unsigned>(i), w);

    // LFOs
    if (amplitudeLFO)
        writeLFOv1(*amplitudeLFO, "amplfo_", w);
    if (pitchLFO)
        writeLFOv1(*pitchLFO, "pitchlfo_", w);
    if (filterLFO)
        writeLFOv1(*filterLFO, "fillfo_", w);
    for (size_t i = 0; i < lfos.size(); ++i)
        writeLFO(lfos[i], static_cast<unsigned>(i), w);

    // Modulations
    writeConnections(*this, w);
}
