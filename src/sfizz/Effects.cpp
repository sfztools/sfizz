// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Effects.h"
#include "AudioSpan.h"
#include "BitArray.h"
#include "MidiState.h"
#include "Opcode.h"
#include "SIMDHelpers.h"
#include "Config.h"
#include "effects/Nothing.h"
#include "effects/Filter.h"
#include "effects/Eq.h"
#include "effects/Apan.h"
#include "effects/Lofi.h"
#include "effects/Limiter.h"
#include "effects/Compressor.h"
#include "effects/Gate.h"
#include "effects/Disto.h"
#include "effects/Strings.h"
#include "effects/Fverb.h"
#include "effects/Rectify.h"
#include "effects/Gain.h"
#include "effects/Width.h"
#include "effects/MdaEffect.h"
#include "mda/MdaAmbience.h"
#include "mda/MdaBandisto.h"
#include "mda/MdaBeatBox.h"
#include "mda/MdaCombo.h"
#include "mda/MdaDegrade.h"
#include "mda/MdaDelay.h"
#include "mda/MdaDeEss.h"
#include "mda/MdaDetune.h"
#include "mda/MdaDither.h"
#include "mda/MdaDubDelay.h"
#include "mda/MdaDynamics.h"
#include "mda/MdaEnvelope.h"
#include "mda/MdaImage.h"
#include "mda/MdaLeslie.h"
#include "mda/MdaLimiter.h"
#include "mda/MdaLoudness.h"
#include "mda/MdaMultiBand.h"
#include "mda/MdaOverdrive.h"
#include "mda/MdaRePsycho.h"
#include "mda/MdaRezFilter.h"
#include "mda/MdaRingMod.h"
#include "mda/MdaRoundPan.h"
#include "mda/MdaShepard.h"
#include "mda/MdaSplitter.h"
#include "mda/MdaStereo.h"
#include "mda/MdaSubSynth.h"
#include "mda/MdaThruZero.h"
#include "mda/MdaTracker.h"
#include "mda/MdaTransient.h"
#include <algorithm>

namespace sfz {

void EffectFactory::registerStandardEffectTypes()
{
    // TODO
    registerEffectType("filter", fx::Filter::makeInstance);
    registerEffectType("eq", fx::Eq::makeInstance);
    registerEffectType("apan", fx::Apan::makeInstance);
    registerEffectType("lofi", fx::Lofi::makeInstance);
    registerEffectType("limiter", fx::Limiter::makeInstance);
    registerEffectType("comp", fx::Compressor::makeInstance);
    registerEffectType("gate", fx::Gate::makeInstance);
    registerEffectType("disto", fx::Disto::makeInstance);
    registerEffectType("strings", fx::Strings::makeInstance);
    registerEffectType("fverb", fx::Fverb::makeInstance);

    // extensions (book)
    registerEffectType("rectify", fx::Rectify::makeInstance);
    registerEffectType("gain", fx::Gain::makeInstance);
    registerEffectType("width", fx::Width::makeInstance);

    // MDA effect family (com.mda.<Name>)
    registerEffectType("com.mda.Ambience", fx::MdaEffect<mda::Ambience>::makeInstance);
    registerEffectType("com.mda.Bandisto", fx::MdaEffect<mda::Bandisto>::makeInstance);
    registerEffectType("com.mda.BeatBox", fx::MdaEffect<mda::BeatBox>::makeInstance);
    registerEffectType("com.mda.Combo", fx::MdaEffect<mda::Combo>::makeInstance);
    registerEffectType("com.mda.Degrade", fx::MdaEffect<mda::Degrade>::makeInstance);
    registerEffectType("com.mda.Delay", fx::MdaEffect<mda::Delay>::makeInstance);
    registerEffectType("com.mda.DeEss", fx::MdaEffect<mda::DeEss>::makeInstance);
    registerEffectType("com.mda.Detune", fx::MdaEffect<mda::Detune>::makeInstance);
    registerEffectType("com.mda.Dither", fx::MdaEffect<mda::Dither>::makeInstance);
    registerEffectType("com.mda.DubDelay", fx::MdaEffect<mda::DubDelay>::makeInstance);
    registerEffectType("com.mda.Dynamics", fx::MdaEffect<mda::Dynamics>::makeInstance);
    registerEffectType("com.mda.Envelope", fx::MdaEffect<mda::Envelope>::makeInstance);
    registerEffectType("com.mda.Image", fx::MdaEffect<mda::Image>::makeInstance);
    registerEffectType("com.mda.Leslie", fx::MdaEffect<mda::Leslie>::makeInstance);
    registerEffectType("com.mda.Limiter", fx::MdaEffect<mda::Limiter>::makeInstance);
    registerEffectType("com.mda.Loudness", fx::MdaEffect<mda::Loudness>::makeInstance);
    registerEffectType("com.mda.MultiBand", fx::MdaEffect<mda::MultiBand>::makeInstance);
    registerEffectType("com.mda.Overdrive", fx::MdaEffect<mda::Overdrive>::makeInstance);
    registerEffectType("com.mda.RePsycho", fx::MdaEffect<mda::RePsycho>::makeInstance);
    registerEffectType("com.mda.RezFilter", fx::MdaEffect<mda::RezFilter>::makeInstance);
    registerEffectType("com.mda.RingMod", fx::MdaEffect<mda::RingMod>::makeInstance);
    registerEffectType("com.mda.RoundPan", fx::MdaEffect<mda::RoundPan>::makeInstance);
    registerEffectType("com.mda.Shepard", fx::MdaEffect<mda::Shepard>::makeInstance);
    registerEffectType("com.mda.Splitter", fx::MdaEffect<mda::Splitter>::makeInstance);
    registerEffectType("com.mda.Stereo", fx::MdaEffect<mda::Stereo>::makeInstance);
    registerEffectType("com.mda.SubSynth", fx::MdaEffect<mda::SubSynth>::makeInstance);
    registerEffectType("com.mda.ThruZero", fx::MdaEffect<mda::ThruZero>::makeInstance);
    registerEffectType("com.mda.Tracker", fx::MdaEffect<mda::Tracker>::makeInstance);
    registerEffectType("com.mda.Transient", fx::MdaEffect<mda::Transient>::makeInstance);
}

void EffectFactory::registerEffectType(absl::string_view name, Effect::MakeInstance& make)
{
    FactoryEntry ent;
    ent.name = std::string(name);
    ent.make = &make;
    _entries.push_back(std::move(ent));
}

std::unique_ptr<Effect> EffectFactory::makeEffect(absl::Span<const Opcode> members)
{
    const Opcode* opcode = nullptr;

    for (auto it = members.rbegin(); it != members.rend() && !opcode; ++it) {
        if (it->lettersOnlyHash == hash("type"))
            opcode = &*it;
    }

    if (!opcode) {
        log(LogMessage::Warning, "The effect does not specify a type");
        return absl::make_unique<sfz::fx::Nothing>();
    }

    const absl::string_view type = opcode->value;

    const auto it = absl::c_find_if(_entries, [&](const FactoryEntry& entry) { return entry.name == type; });
    if (it == _entries.end()) {
        log(LogMessage::Warning, "Unsupported effect type: %.*s", static_cast<int>(type.size()), type.data());
        return absl::make_unique<sfz::fx::Nothing>();
    }

    auto fx = it->make(members);
    if (!fx) {
        log(LogMessage::Warning, "Could not instantiate effect of type: %.*s", static_cast<int>(type.size()), type.data());
        return absl::make_unique<sfz::fx::Nothing>();
    }

    return fx;
}

///
EffectBus::EffectBus()
{
}

EffectBus::~EffectBus()
{
}

void EffectBus::addEffect(std::unique_ptr<Effect> fx)
{
    _effects.emplace_back(std::move(fx));
}

const Effect* EffectBus::effectView(unsigned index) const
{
    if (index > _effects.size())
        return {};

    return _effects[index].get();
}

void EffectBus::clearInputs(unsigned nframes)
{
    AudioSpan<float>(_inputs).first(nframes).fill(0.0f);
    AudioSpan<float>(_outputs).first(nframes).fill(0.0f);
}

void EffectBus::addToInputs(const float* const addInput[], float addGain, unsigned nframes)
{
    if (addGain == 0)
        return;

    for (unsigned c = 0; c < EffectChannels; ++c) {
        absl::Span<const float> addIn { addInput[c], nframes };
        sfz::multiplyAdd1(addGain, addIn, _inputs.getSpan(c).first(nframes));
    }
}

void EffectBus::applyGain(const float* gain, unsigned nframes)
{
    if (!gain)
        return;

    absl::Span<const float> gainSpan { gain, nframes };
    for (unsigned c = 0; c < EffectChannels; ++c) {
        sfz::applyGain<float>(gainSpan, _inputs.getSpan(c).first(nframes));
    }
}

void EffectBus::setSampleRate(double sampleRate)
{
    for (const auto& effectPtr : _effects)
        effectPtr->setSampleRate(sampleRate);
}

void EffectBus::clear()
{
    for (const auto& effectPtr : _effects)
        effectPtr->clear();
}

void EffectBus::process(unsigned nframes)
{
    size_t numEffects = _effects.size();

    // TODO: Can we have only one buffer and pass stuff without copies?
    if (numEffects > 0 && hasNonZeroOutput()) {
        _effects[0]->process(
            AudioSpan<float>(_inputs), AudioSpan<float>(_outputs), nframes);
        for (size_t i = 1; i < numEffects; ++i)
            _effects[i]->process(
                AudioSpan<float>(_outputs), AudioSpan<float>(_outputs), nframes);
    } else {
        fx::Nothing().process(
            AudioSpan<float>(_inputs), AudioSpan<float>(_outputs), nframes);
    }
}

void EffectBus::mixOutputsTo(float* const mainOutput[], float* const mixOutput[], unsigned nframes)
{
    const float gainToMain = _gainToMain;
    const float gainToMix = _gainToMix;

    for (unsigned c = 0; c < EffectChannels; ++c) {
        auto fxOut = _outputs.getConstSpan(c).first(nframes);
        sfz::multiplyAdd1(gainToMain, fxOut, absl::Span<float>(mainOutput[c], nframes));
        sfz::multiplyAdd1(gainToMix, fxOut, absl::Span<float>(mixOutput[c], nframes));
    }
}

size_t EffectBus::numEffects() const noexcept
{
    return _effects.size();
}

void EffectBus::setSamplesPerBlock(int samplesPerBlock) noexcept
{
    _inputs.resize(samplesPerBlock);
    _outputs.resize(samplesPerBlock);

    for (const auto& effectPtr : _effects)
        effectPtr->setSamplesPerBlock(samplesPerBlock);
}

void EffectBus::setCC(int ccNumber, float normValue)
{
    for (const auto& effectPtr : _effects)
        effectPtr->setCC(ccNumber, normValue);
}

void EffectBus::collectUsedCCs(BitArray<config::numCCs>& usedCCs) const noexcept
{
    for (const auto& fx : _effects) {
        const int paramOffset = fx->paramOffset();
        if (paramOffset < 0 || paramOffset >= config::numCCs)
            continue;

        for (int i = 0; i < fx->numParams() && paramOffset + i < config::numCCs; ++i)
            usedCCs.set(paramOffset + i);
    }
}

void EffectBus::syncInitialCCs(const MidiState& midiState, const BitArray<config::numCCs>& ccsToSync)
{
    for (const auto& fx : _effects) {
        const int paramOffset = fx->paramOffset();
        const int numParams = fx->numParams();
        if (paramOffset < 0 || paramOffset >= config::numCCs || numParams <= 0)
            continue;

        for (int i = 0; i < numParams; ++i) {
            const int ccNumber = paramOffset + i;
            if (ccNumber >= 0 && ccNumber < config::numCCs && ccsToSync.test(ccNumber))
                fx->setCC(ccNumber, midiState.getCCValue(ccNumber));
        }
    }
}

int EffectBus::getLatency() const
{
    int latency = 0;
    for (const auto& effectPtr : _effects)
        latency += effectPtr->getLatency();
    return latency;
}

} // namespace sfz
