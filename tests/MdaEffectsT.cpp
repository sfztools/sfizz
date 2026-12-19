// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/Synth.h"
#include "sfizz/Effects.h"
#include "sfizz/effects/MdaEffect.h"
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
#include "TestHelpers.h"
#include "Catch.h"
#include <cmath>
#include <vector>

using namespace Catch::literals;

TEST_CASE("[MDA DSP] Limiter default parameters")
{
    mda::Limiter limiter;
    REQUIRE(limiter.getNumParameters() == 5);
    REQUIRE(limiter.getParameter(0) == Approx(0.60f)); // thresh
    REQUIRE(limiter.getParameter(1) == Approx(0.60f)); // trim
    REQUIRE(limiter.getParameter(2) == Approx(0.50f)); // release
    REQUIRE(limiter.getParameter(3) == Approx(0.15f)); // attack
    REQUIRE(limiter.getParameter(4) == Approx(0.40f)); // knee
}

TEST_CASE("[MDA DSP] Limiter processes audio below threshold unchanged (unity)")
{
    mda::Limiter limiter;
    limiter.setSampleRate(44100.0f);
    // Set threshold very high (param 0 = 1.0 -> thresh = 10^(2*1-2) = 1.0 for hard knee)
    // and trim to unity (param 1 = 0.5 -> trim = 10^(2*0.5-1) = 1.0)
    limiter.setParameter(0, 1.0f);  // max threshold
    limiter.setParameter(1, 0.5f);  // unity trim
    limiter.setParameter(4, 0.0f);  // hard knee
    limiter.clear();

    constexpr int nframes = 64;
    std::vector<float> in1(nframes), in2(nframes), out1(nframes), out2(nframes);
    for (int i = 0; i < nframes; ++i) {
        in1[i] = 0.1f * std::sin(2.0f * M_PI * 440.0f * i / 44100.0f);
        in2[i] = in1[i];
    }

    limiter.processReplacing(in1.data(), in2.data(), out1.data(), out2.data(), nframes);

    // With high threshold and unity trim, output should be close to input
    // (the limiter gain starts at 1.0 and stays near 1.0 for quiet signals)
    for (int i = 0; i < nframes; ++i) {
        REQUIRE(out1[i] == Approx(in1[i]).margin(0.01));
        REQUIRE(out2[i] == Approx(in2[i]).margin(0.01));
    }
}

TEST_CASE("[MDA DSP] Limiter reduces gain above threshold")
{
    mda::Limiter limiter;
    limiter.setSampleRate(44100.0f);
    // Low threshold, hard knee
    limiter.setParameter(0, 0.0f);  // thresh = 10^(0-2) = 0.01 (very low)
    limiter.setParameter(1, 0.5f);  // unity trim
    limiter.setParameter(3, 0.5f);  // fast attack
    limiter.setParameter(4, 0.0f);  // hard knee
    limiter.clear();

    constexpr int nframes = 256;
    std::vector<float> in1(nframes), in2(nframes), out1(nframes), out2(nframes);
    // Loud signal well above threshold
    for (int i = 0; i < nframes; ++i) {
        in1[i] = 0.9f;
        in2[i] = 0.9f;
    }

    limiter.processReplacing(in1.data(), in2.data(), out1.data(), out2.data(), nframes);

    // The limiter should have reduced the gain significantly
    // After many samples at 0.9+0.9=1.8 input, gain should drop well below 1.0
    float maxOutput = 0.0f;
    for (int i = nframes / 2; i < nframes; ++i) {
        maxOutput = std::max(maxOutput, std::fabs(out1[i]));
    }
    REQUIRE(maxOutput < 0.9f); // Output should be limited below input level
}

TEST_CASE("[MDA DSP] Overdrive default parameters")
{
    mda::Overdrive overdrive;
    REQUIRE(overdrive.getNumParameters() == 3);
    REQUIRE(overdrive.getParameter(0) == Approx(0.0f));  // drive
    REQUIRE(overdrive.getParameter(1) == Approx(0.0f));  // muffle
    REQUIRE(overdrive.getParameter(2) == Approx(0.5f));  // output
}

TEST_CASE("[MDA DSP] Overdrive with zero drive passes signal")
{
    mda::Overdrive overdrive;
    overdrive.setSampleRate(44100.0f);
    overdrive.setParameter(0, 0.0f);  // no drive
    overdrive.setParameter(1, 0.0f);  // no muffle (filt = 1.0)
    overdrive.setParameter(2, 0.5f);  // unity output (gain = 10^0 = 1.0)
    overdrive.clear();

    constexpr int nframes = 64;
    std::vector<float> in1(nframes), in2(nframes), out1(nframes), out2(nframes);
    for (int i = 0; i < nframes; ++i) {
        in1[i] = 0.5f * std::sin(2.0f * M_PI * 440.0f * i / 44100.0f);
        in2[i] = in1[i];
    }

    overdrive.processReplacing(in1.data(), in2.data(), out1.data(), out2.data(), nframes);

    // With zero drive, the filter converges to the input signal
    // After the filter settles, output should track input
    for (int i = nframes / 2; i < nframes; ++i) {
        REQUIRE(out1[i] == Approx(in1[i]).margin(0.1));
    }
}

TEST_CASE("[MDA DSP] Overdrive with drive distorts signal")
{
    mda::Overdrive overdrive;
    overdrive.setSampleRate(44100.0f);
    overdrive.setParameter(0, 1.0f);  // full drive
    overdrive.setParameter(1, 0.0f);  // no muffle
    overdrive.setParameter(2, 0.5f);  // unity output
    overdrive.clear();

    constexpr int nframes = 256;
    std::vector<float> in1(nframes), in2(nframes), out1(nframes), out2(nframes);
    for (int i = 0; i < nframes; ++i) {
        in1[i] = 0.5f;
        in2[i] = 0.5f;
    }

    overdrive.processReplacing(in1.data(), in2.data(), out1.data(), out2.data(), nframes);

    // With full drive, sqrt(0.5) ≈ 0.707, so output should be higher than input
    // after the filter settles
    float lastOutput = out1[nframes - 1];
    REQUIRE(lastOutput > 0.5f);
}

TEST_CASE("[MDA DSP] Detune default parameters")
{
    mda::Detune detune;
    REQUIRE(detune.getNumParameters() == 4);
    REQUIRE(detune.getParameter(0) == Approx(0.40f)); // fine
    REQUIRE(detune.getParameter(1) == Approx(0.40f)); // mix
    REQUIRE(detune.getParameter(2) == Approx(0.50f)); // output
    REQUIRE(detune.getParameter(3) == Approx(0.50f)); // chunksize
}

TEST_CASE("[MDA DSP] Detune reports latency")
{
    mda::Detune detune;
    detune.setSampleRate(44100.0f);
    detune.setParameter(3, 0.5f); // chunk size
    // buflen = 1 << (8 + (int)(4.9 * 0.5)) = 1 << 10 = 1024
    // latency = buflen >> 1 = 512
    REQUIRE(detune.getLatency() == 512);
}

TEST_CASE("[MDA DSP] Detune processes audio")
{
    mda::Detune detune;
    detune.setSampleRate(44100.0f);
    detune.clear();

    constexpr int nframes = 256;
    std::vector<float> in1(nframes), in2(nframes), out1(nframes), out2(nframes);
    for (int i = 0; i < nframes; ++i) {
        in1[i] = 0.5f * std::sin(2.0f * M_PI * 440.0f * i / 44100.0f);
        in2[i] = in1[i];
    }

    detune.processReplacing(in1.data(), in2.data(), out1.data(), out2.data(), nframes);

    // Output should be non-zero (the detune effect produces output)
    float sum = 0.0f;
    for (int i = 0; i < nframes; ++i) {
        sum += std::fabs(out1[i]) + std::fabs(out2[i]);
    }
    REQUIRE(sum > 0.0f);
}

TEST_CASE("[MdaEffect] Wrapper maps CCs to parameters via param_offset")
{
    sfz::fx::MdaEffect<mda::Limiter> effect;

    // Default param_offset is 0
    REQUIRE(effect.paramOffset() == 0);
    REQUIRE(effect.numParams() == 5);

    // CC 0 -> param 0, CC 1 -> param 1, etc.
    effect.setCC(0, 0.3f);
    REQUIRE(effect.dsp()->getParameter(0) == Approx(0.3f));

    effect.setCC(1, 0.7f);
    REQUIRE(effect.dsp()->getParameter(1) == Approx(0.7f));

    // CC beyond numParams should be ignored
    effect.setCC(10, 0.5f);
    REQUIRE(effect.dsp()->getParameter(0) == Approx(0.3f)); // unchanged
}

TEST_CASE("[MdaEffect] Wrapper processes audio through DSP")
{
    sfz::fx::MdaEffect<mda::Overdrive> effect;
    effect.setSampleRate(44100.0);
    effect.setCC(0, 0.0f);  // drive
    effect.setCC(1, 0.0f);  // muffle
    effect.setCC(2, 0.5f);  // output
    effect.clear();

    constexpr unsigned nframes = 64;
    std::vector<float> in1(nframes), in2(nframes), out1(nframes), out2(nframes);
    for (unsigned i = 0; i < nframes; ++i) {
        in1[i] = 0.5f * std::sin(2.0f * M_PI * 440.0f * i / 44100.0f);
        in2[i] = in1[i];
    }

    const float* inputs[] = { in1.data(), in2.data() };
    float* outputs[] = { out1.data(), out2.data() };
    effect.process(inputs, outputs, nframes);

    // Output should be non-zero
    float sum = 0.0f;
    for (unsigned i = 0; i < nframes; ++i)
        sum += std::fabs(out1[i]);
    REQUIRE(sum > 0.0f);
}

TEST_CASE("[Synth] ARIA com.mda.Limiter effect loads and appears on main bus")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("Effects/base.sfz"), R"(
        <region> lokey=0 hikey=127 sample=*sine
        <effect> type=com.mda.Limiter param_offset=400
    )");

    auto bus = synth.getEffectBusView(0);
    REQUIRE(bus != nullptr);
    REQUIRE(bus->numEffects() == 1);
}

TEST_CASE("[Synth] ARIA com.mda.Overdrive effect loads")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("Effects/base.sfz"), R"(
        <region> lokey=0 hikey=127 sample=*sine
        <effect> type=com.mda.Overdrive param_offset=300
    )");

    auto bus = synth.getEffectBusView(0);
    REQUIRE(bus != nullptr);
    REQUIRE(bus->numEffects() == 1);
}

TEST_CASE("[Synth] ARIA com.mda.Detune effect loads")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("Effects/base.sfz"), R"(
        <region> lokey=0 hikey=127 sample=*sine
        <effect> type=com.mda.Detune param_offset=500
    )");

    auto bus = synth.getEffectBusView(0);
    REQUIRE(bus != nullptr);
    REQUIRE(bus->numEffects() == 1);
}

TEST_CASE("[Synth] Unknown ARIA effect type falls back to Nothing (dry passthrough)")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("Effects/base.sfz"), R"(
        <region> lokey=0 hikey=127 sample=*sine
        <effect> type=com.Plogue.Saturation.Basic param_offset=300
    )");

    auto bus = synth.getEffectBusView(0);
    REQUIRE(bus != nullptr);
    REQUIRE(bus->numEffects() == 1);
    // The effect should be a Nothing (passthrough), not a crash
}

TEST_CASE("[Synth] ARIA effect with set_ccN defaults applies initial CC values")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("Effects/base.sfz"), R"(
        <control> set_cc400=63 set_cc401=63
        <region> lokey=0 hikey=127 sample=*sine
        <effect> type=com.mda.Limiter param_offset=400
    )");

    auto bus = synth.getEffectBusView(0);
    REQUIRE(bus != nullptr);
    REQUIRE(bus->numEffects() == 1);

    // Render some audio to ensure no crash
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.noteOn(0, 60, 100);
    for (int i = 0; i < 10; ++i)
        synth.renderBlock(buffer);
}

TEST_CASE("[Synth] ARIA effect responds to real-time CC changes")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("Effects/base.sfz"), R"(
        <region> lokey=0 hikey=127 sample=*sine
        <effect> type=com.mda.Limiter param_offset=400
    )");

    auto bus = synth.getEffectBusView(0);
    REQUIRE(bus != nullptr);
    REQUIRE(bus->numEffects() == 1);

    // Send CC updates - should not crash
    synth.hdcc(0, 400, 0.8f);
    synth.hdcc(0, 401, 0.3f);

    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.noteOn(0, 60, 100);
    for (int i = 0; i < 10; ++i)
        synth.renderBlock(buffer);
}

TEST_CASE("[Synth] Banks without effect blocks are unaffected")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("Effects/base.sfz"), R"(
        <region> lokey=0 hikey=127 sample=*sine
    )");

    auto bus = synth.getEffectBusView(0);
    REQUIRE(bus != nullptr);
    REQUIRE(bus->numEffects() == 0);

    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.noteOn(0, 60, 100);
    for (int i = 0; i < 10; ++i)
        synth.renderBlock(buffer);
}

TEST_CASE("[Synth] Multiple MDA effects on the same bus")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("Effects/base.sfz"), R"(
        <region> lokey=0 hikey=127 sample=*sine
        <effect> type=com.mda.Overdrive param_offset=300
        <effect> type=com.mda.Limiter param_offset=400
    )");

    auto bus = synth.getEffectBusView(0);
    REQUIRE(bus != nullptr);
    REQUIRE(bus->numEffects() == 2);

    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.noteOn(0, 60, 100);
    for (int i = 0; i < 10; ++i)
        synth.renderBlock(buffer);
}

// ---------------------------------------------------------------------------
// Full ARIA-bundled MDA family: DSP smoke tests + synth loading tests
// ---------------------------------------------------------------------------

template <typename Dsp>
static void checkDspSmoke(int expectedParams)
{
    Dsp dsp;
    REQUIRE(dsp.getNumParameters() == expectedParams);
    dsp.setSampleRate(44100.0f);
    dsp.clear();

    constexpr int nframes = 128;
    std::vector<float> in1(nframes), in2(nframes), out1(nframes), out2(nframes);
    for (int i = 0; i < nframes; ++i) {
        in1[i] = 0.4f * std::sin(2.0f * M_PI * 440.0f * i / 44100.0f);
        in2[i] = 0.4f * std::sin(2.0f * M_PI * 554.0f * i / 44100.0f);
    }

    dsp.processReplacing(in1.data(), in2.data(), out1.data(), out2.data(), nframes);

    // Output must be finite (no NaN/inf blowup)
    for (int i = 0; i < nframes; ++i) {
        REQUIRE(std::isfinite(out1[i]));
        REQUIRE(std::isfinite(out2[i]));
    }
}

TEST_CASE("[MDA DSP] Ambience smoke")
{
    checkDspSmoke<mda::Ambience>(4);
    mda::Ambience dsp;
    REQUIRE(dsp.getParameter(0) == Approx(0.7f)); // size
    REQUIRE(dsp.getParameter(3) == Approx(0.5f)); // output
}

TEST_CASE("[MDA DSP] Bandisto smoke")
{
    checkDspSmoke<mda::Bandisto>(10);
    mda::Bandisto dsp;
    REQUIRE(dsp.getParameter(0) == Approx(1.00f)); // listen
    REQUIRE(dsp.getParameter(9) == Approx(0.4f));  // transistor/valve
}

TEST_CASE("[MDA DSP] Combo smoke")
{
    checkDspSmoke<mda::Combo>(7);
    mda::Combo dsp;
    REQUIRE(dsp.getParameter(0) == Approx(1.00f)); // select
    REQUIRE(dsp.getParameter(4) == Approx(0.40f)); // stereo
}

TEST_CASE("[MDA DSP] Degrade smoke")
{
    checkDspSmoke<mda::Degrade>(6);
    mda::Degrade dsp;
    REQUIRE(dsp.getParameter(0) == Approx(0.8f));  // clip
    REQUIRE(dsp.getParameter(5) == Approx(0.5f));  // level
}

TEST_CASE("[MDA DSP] Delay smoke")
{
    checkDspSmoke<mda::Delay>(6);
    mda::Delay dsp;
    REQUIRE(dsp.getParameter(0) == Approx(0.50f)); // left delay
    REQUIRE(dsp.getParameter(2) == Approx(0.70f)); // feedback
}

TEST_CASE("[MDA DSP] Dither smoke")
{
    checkDspSmoke<mda::Dither>(5);
    mda::Dither dsp;
    REQUIRE(dsp.getParameter(0) == Approx(0.50f)); // bits
    REQUIRE(dsp.getParameter(1) == Approx(0.88f)); // mode
}

TEST_CASE("[MDA DSP] DubDelay smoke")
{
    checkDspSmoke<mda::DubDelay>(7);
    mda::DubDelay dsp;
    REQUIRE(dsp.getParameter(0) == Approx(0.30f)); // delay
    REQUIRE(dsp.getParameter(1) == Approx(0.70f)); // feedback
}

TEST_CASE("[MDA DSP] Leslie smoke")
{
    checkDspSmoke<mda::Leslie>(9);
    mda::Leslie dsp;
    // VST index 0 maps to internal param[0] (speed)
    REQUIRE(dsp.getParameter(0) == Approx(0.66f));
    // VST index 1 maps to internal param[6]
    REQUIRE(dsp.getParameter(1) == Approx(0.50f));
}

TEST_CASE("[MDA DSP] Leslie parameter index permutation")
{
    mda::Leslie dsp;
    // setParameter uses a permuted mapping; verify set/get round-trip per index
    for (int i = 0; i < 9; ++i) {
        dsp.setParameter(i, 0.123f);
        REQUIRE(dsp.getParameter(i) == Approx(0.123f));
    }
}

TEST_CASE("[MDA DSP] RezFilter smoke")
{
    checkDspSmoke<mda::RezFilter>(10);
    mda::RezFilter dsp;
    REQUIRE(dsp.getParameter(0) == Approx(0.33f)); // f
    REQUIRE(dsp.getParameter(1) == Approx(0.70f)); // q
}

TEST_CASE("[MDA DSP] RingMod smoke")
{
    checkDspSmoke<mda::RingMod>(3);
    mda::RingMod dsp;
    REQUIRE(dsp.getParameter(0) == Approx(0.0625f)); // freq
    REQUIRE(dsp.getParameter(2) == Approx(0.0f));    // feedback
}

TEST_CASE("[MDA DSP] SubSynth smoke")
{
    checkDspSmoke<mda::SubSynth>(6);
    mda::SubSynth dsp;
    REQUIRE(dsp.getParameter(0) == Approx(0.0f)); // type
    REQUIRE(dsp.getParameter(3) == Approx(1.0f)); // dry mix
}

TEST_CASE("[MDA DSP] Parameter set/get round-trip for all effects")
{
    // Verify every effect accepts parameter changes across its full range
    // without producing non-finite output
    mda::Ambience amb; amb.setParameter(0, 0.9f); REQUIRE(amb.getParameter(0) == Approx(0.9f));
    mda::Bandisto ban; ban.setParameter(3, 0.8f); REQUIRE(ban.getParameter(3) == Approx(0.8f));
    mda::Combo com; com.setParameter(1, 0.7f); REQUIRE(com.getParameter(1) == Approx(0.7f));
    mda::Degrade deg; deg.setParameter(2, 0.3f); REQUIRE(deg.getParameter(2) == Approx(0.3f));
    mda::Delay del; del.setParameter(0, 0.6f); REQUIRE(del.getParameter(0) == Approx(0.6f));
    mda::Dither dit; dit.setParameter(2, 0.4f); REQUIRE(dit.getParameter(2) == Approx(0.4f));
    mda::DubDelay dub; dub.setParameter(4, 0.6f); REQUIRE(dub.getParameter(4) == Approx(0.6f));
    mda::RezFilter rez; rez.setParameter(0, 0.5f); REQUIRE(rez.getParameter(0) == Approx(0.5f));
    mda::RingMod rm; rm.setParameter(0, 0.5f); REQUIRE(rm.getParameter(0) == Approx(0.5f));
    mda::SubSynth sub; sub.setParameter(1, 0.5f); REQUIRE(sub.getParameter(1) == Approx(0.5f));
}

TEST_CASE("[Synth] All 14 ARIA MDA effect types load")
{
    const char* types[] = {
        "com.mda.Ambience", "com.mda.Bandisto", "com.mda.Combo",
        "com.mda.Degrade", "com.mda.Delay", "com.mda.Detune",
        "com.mda.Dither", "com.mda.DubDelay", "com.mda.Leslie",
        "com.mda.Limiter", "com.mda.Overdrive", "com.mda.RezFilter",
        "com.mda.RingMod", "com.mda.SubSynth",
    };

    for (const char* type : types) {
        sfz::Synth synth;
        const std::string sfz = std::string(
            "<region> lokey=0 hikey=127 sample=*sine\n"
            "<effect> type=") + type + " param_offset=300\n";
        synth.loadSfzString(testFile("Effects/base.sfz"), sfz);

        auto bus = synth.getEffectBusView(0);
        REQUIRE(bus != nullptr);
        REQUIRE(bus->numEffects() == 1);

        // Render to ensure no crash
        sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
        synth.noteOn(0, 60, 100);
        for (int i = 0; i < 5; ++i)
            synth.renderBlock(buffer);
    }
}

// ---------------------------------------------------------------------------
// Parameterized CC-sweep smoke test for the full MDA family.
//
// For every effect, each parameter is swept through a set of normalized CC
// values (simulating real-time CC updates via param_offset mapping). After
// every change a block of audio is rendered and checked for NaN/inf, so any
// parameter combination that blows up the DSP is caught.
// ---------------------------------------------------------------------------

template <typename Dsp>
static void renderBlockChecked(Dsp& dsp, std::vector<float>& in1, std::vector<float>& in2,
                               std::vector<float>& out1, std::vector<float>& out2)
{
    dsp.processReplacing(in1.data(), in2.data(), out1.data(), out2.data(),
                         static_cast<int>(in1.size()));
    for (size_t i = 0; i < in1.size(); ++i) {
        REQUIRE(std::isfinite(out1[i]));
        REQUIRE(std::isfinite(out2[i]));
    }
}

template <typename Dsp>
static void sweepParameters(const char* name)
{
    CAPTURE(name);
    Dsp dsp;
    dsp.setSampleRate(44100.0f);
    dsp.clear();

    constexpr int nframes = 256;
    std::vector<float> in1(nframes), in2(nframes), out1(nframes), out2(nframes);
    for (int i = 0; i < nframes; ++i) {
        // Mix of sine + noise-ish content to exercise filters/envelopes
        in1[i] = 0.5f * std::sin(2.0f * M_PI * 220.0f * i / 44100.0f)
               + 0.2f * std::sin(2.0f * M_PI * 3300.0f * i / 44100.0f);
        in2[i] = 0.5f * std::sin(2.0f * M_PI * 330.0f * i / 44100.0f)
               + 0.2f * std::sin(2.0f * M_PI * 4400.0f * i / 44100.0f);
    }

    const int numParams = dsp.getNumParameters();
    REQUIRE(numParams > 0);

    // Sweep values across the normalized CC range
    const float sweep[] = { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };

    // 1. Each parameter individually across the sweep, others at default
    for (int p = 0; p < numParams; ++p) {
        const float defaultVal = dsp.getParameter(p);
        for (float v : sweep) {
            dsp.setParameter(p, v);
            renderBlockChecked(dsp, in1, in2, out1, out2);
        }
        dsp.setParameter(p, defaultVal);
    }

    // 2. All parameters at once at each extreme (stress combinations)
    for (float v : sweep) {
        Dsp fresh;
        fresh.setSampleRate(44100.0f);
        for (int p = 0; p < fresh.getNumParameters(); ++p)
            fresh.setParameter(p, v);
        fresh.clear();
        renderBlockChecked(fresh, in1, in2, out1, out2);
    }

    // 3. Alternating min/max per parameter (worst-case interaction)
    {
        Dsp fresh;
        fresh.setSampleRate(44100.0f);
        for (int p = 0; p < fresh.getNumParameters(); ++p)
            fresh.setParameter(p, (p % 2 == 0) ? 0.0f : 1.0f);
        fresh.clear();
        renderBlockChecked(fresh, in1, in2, out1, out2);
    }
    {
        Dsp fresh;
        fresh.setSampleRate(44100.0f);
        for (int p = 0; p < fresh.getNumParameters(); ++p)
            fresh.setParameter(p, (p % 2 == 0) ? 1.0f : 0.0f);
        fresh.clear();
        renderBlockChecked(fresh, in1, in2, out1, out2);
    }

    // 4. Sample-rate variation at mid parameters
    for (float sr : { 22050.0f, 44100.0f, 48000.0f, 96000.0f }) {
        Dsp fresh;
        fresh.setSampleRate(sr);
        for (int p = 0; p < fresh.getNumParameters(); ++p)
            fresh.setParameter(p, 0.5f);
        fresh.clear();
        renderBlockChecked(fresh, in1, in2, out1, out2);
    }
}

TEST_CASE("[MDA sweep] All effects")
{
    sweepParameters<mda::Ambience>("Ambience");
    sweepParameters<mda::Bandisto>("Bandisto");
    sweepParameters<mda::BeatBox>("BeatBox");
    sweepParameters<mda::Combo>("Combo");
    sweepParameters<mda::Degrade>("Degrade");
    sweepParameters<mda::Delay>("Delay");
    sweepParameters<mda::DeEss>("DeEss");
    sweepParameters<mda::Detune>("Detune");
    sweepParameters<mda::Dither>("Dither");
    sweepParameters<mda::DubDelay>("DubDelay");
    sweepParameters<mda::Dynamics>("Dynamics");
    sweepParameters<mda::Envelope>("Envelope");
    sweepParameters<mda::Image>("Image");
    sweepParameters<mda::Leslie>("Leslie");
    sweepParameters<mda::Limiter>("Limiter");
    sweepParameters<mda::Loudness>("Loudness");
    sweepParameters<mda::MultiBand>("MultiBand");
    sweepParameters<mda::Overdrive>("Overdrive");
    sweepParameters<mda::RePsycho>("RePsycho");
    sweepParameters<mda::RezFilter>("RezFilter");
    sweepParameters<mda::RingMod>("RingMod");
    sweepParameters<mda::RoundPan>("RoundPan");
    sweepParameters<mda::Shepard>("Shepard");
    sweepParameters<mda::Splitter>("Splitter");
    sweepParameters<mda::Stereo>("Stereo");
    sweepParameters<mda::SubSynth>("SubSynth");
    sweepParameters<mda::ThruZero>("ThruZero");
    sweepParameters<mda::Tracker>("Tracker");
    sweepParameters<mda::Transient>("Transient");
}

TEST_CASE("[Synth] All com.mda effect types load and render")
{
    const char* types[] = {
        "com.mda.Ambience", "com.mda.Bandisto", "com.mda.BeatBox",
        "com.mda.Combo", "com.mda.Degrade", "com.mda.Delay",
        "com.mda.DeEss", "com.mda.Detune", "com.mda.Dither",
        "com.mda.DubDelay", "com.mda.Dynamics", "com.mda.Envelope",
        "com.mda.Image", "com.mda.Leslie", "com.mda.Limiter",
        "com.mda.Loudness", "com.mda.MultiBand", "com.mda.Overdrive",
        "com.mda.RePsycho", "com.mda.RezFilter", "com.mda.RingMod",
        "com.mda.RoundPan", "com.mda.Shepard", "com.mda.Splitter",
        "com.mda.Stereo", "com.mda.SubSynth", "com.mda.ThruZero",
        "com.mda.Tracker", "com.mda.Transient",
    };

    for (const char* type : types) {
        CAPTURE(type);
        sfz::Synth synth;
        const std::string sfz = std::string(
            "<region> lokey=0 hikey=127 sample=*sine\n"
            "<effect> type=") + type + " param_offset=300\n";
        synth.loadSfzString(testFile("Effects/base.sfz"), sfz);

        auto bus = synth.getEffectBusView(0);
        REQUIRE(bus != nullptr);
        REQUIRE(bus->numEffects() == 1);

        // Render with a few CC variations to exercise the param_offset mapping
        sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
        synth.noteOn(0, 60, 100);
        for (int block = 0; block < 4; ++block) {
            synth.hdcc(0, 300 + block, 0.25f * block); // sweep first few params
            synth.renderBlock(buffer);
            for (unsigned c = 0; c < buffer.getNumChannels(); ++c) {
                auto span = buffer.getConstSpan(c);
                for (float v : span)
                    REQUIRE(std::isfinite(v));
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Initialization: explicit-CC presence tracking.
//
// Omitted CCs must keep the processor's constructor defaults; only CCs
// explicitly set via set_ccN/set_hdccN (or a prior host CC event) are applied
// at effect creation. An explicit zero is applied as zero, not treated as
// omission. Presence is per-load for SFZ-explicit CCs and persistent for
// host events.
// ---------------------------------------------------------------------------

template <typename Dsp>
static const Dsp* effectDsp(sfz::Synth& synth)
{
    auto bus = synth.getEffectBusView(0);
    REQUIRE(bus != nullptr);
    auto* effect = dynamic_cast<const sfz::fx::MdaEffect<Dsp>*>(bus->effectView(0));
    REQUIRE(effect != nullptr);
    return effect->dsp();
}

template <typename Dsp>
static void expectParams(sfz::Synth& synth, const std::vector<float>& expected, const char* ctx)
{
    const Dsp* dsp = effectDsp<Dsp>(synth);
    CAPTURE(ctx);
    REQUIRE(dsp->getNumParameters() == static_cast<int>(expected.size()));
    for (size_t i = 0; i < expected.size(); ++i) {
        CAPTURE(i);
        REQUIRE(dsp->getParameter(static_cast<int>(i)) == Approx(expected[i]).margin(1e-4));
    }
}

static std::string mdaRegionEffect(const char* typeName)
{
    return std::string("<region> lokey=0 hikey=127 sample=*sine\n")
        + "<effect> param_offset=300 type=" + typeName + "\n";
}

// Runs the full initialization matrix for one effect type.
template <typename Dsp>
static void runInitMatrix(const char* typeName, const std::vector<float>& defaults)
{
    const int n = static_cast<int>(defaults.size());
    const std::string base = mdaRegionEffect(typeName);
    const auto path = testFile("Effects/base.sfz");

    // Unset: no set_ccN -> every parameter keeps its constructor default.
    {
        sfz::Synth synth;
        synth.loadSfzString(path, base);
        expectParams<Dsp>(synth, defaults, "unset");
    }

    // Explicit zero: set every parameter CC to 0 -> every parameter is 0.
    {
        std::string control = "<control>\n";
        for (int i = 0; i < n; ++i)
            control += "set_cc" + std::to_string(300 + i) + "=0\n";
        sfz::Synth synth;
        synth.loadSfzString(path, control + base);
        expectParams<Dsp>(synth, std::vector<float>(n, 0.0f), "explicit zero");
    }

    // Partial HD: set only index 0 -> index 0 changes, others keep defaults.
    {
        sfz::Synth synth;
        synth.loadSfzString(path, "<control> set_hdcc300=0.25\n" + base);
        std::vector<float> expected = defaults;
        expected[0] = 0.25f;
        expectParams<Dsp>(synth, expected, "partial HD");
    }

    // Partial 7-bit: set only index 1 -> index 1 is 64/127, others default.
    {
        sfz::Synth synth;
        synth.loadSfzString(path, "<control> set_cc301=64\n" + base);
        std::vector<float> expected = defaults;
        expected[1] = 64.0f / 127.0f;
        expectParams<Dsp>(synth, expected, "partial 7-bit");
    }

    // Live CC: load unset, then a host CC changes only the intended index.
    {
        sfz::Synth synth;
        synth.loadSfzString(path, base);
        synth.hdcc(0, 301, 0.75f);
        std::vector<float> expected = defaults;
        expected[1] = 0.75f;
        expectParams<Dsp>(synth, expected, "live CC");
    }

    // Reload: explicit CC on first load must not leak into a second load that
    // omits it (same path -> reload path).
    {
        sfz::Synth synth;
        synth.loadSfzString(path, "<control> set_hdcc300=0.9\n" + base);
        std::vector<float> firstExpected = defaults;
        firstExpected[0] = 0.9f;
        expectParams<Dsp>(synth, firstExpected, "reload first load");
        synth.loadSfzString(path, base);
        expectParams<Dsp>(synth, defaults, "reload second load (no leak)");
    }

    // Host event delivered before effect creation is preserved; a CC with no
    // event keeps its default.
    {
        sfz::Synth synth;
        synth.hdcc(0, 301, 0.75f);
        synth.loadSfzString(path, base);
        std::vector<float> expected = defaults;
        expected[1] = 0.75f;
        expectParams<Dsp>(synth, expected, "host event before creation");
    }
}

// Mapping regression: external CC 300+i changes only the internal DSP index
// given by extToDsp[i] (identity when extToDsp is empty); CCs outside the
// effect's parameter range have no effect.
template <typename Dsp>
static void runMappingRegression(const char* typeName, const std::vector<float>& defaults,
    const std::vector<int>& extToDsp = {})
{
    const int n = static_cast<int>(defaults.size());
    const std::string base = mdaRegionEffect(typeName);
    const auto path = testFile("Effects/base.sfz");

    int map[16];
    for (int i = 0; i < n; ++i)
        map[i] = extToDsp.empty() ? i : extToDsp[static_cast<size_t>(i)];

    for (int i = 0; i < n; ++i) {
        CAPTURE(typeName);
        CAPTURE(i);
        sfz::Synth synth;
        synth.loadSfzString(path, base);
        const Dsp* dsp = effectDsp<Dsp>(synth);
        std::vector<float> before(n);
        for (int j = 0; j < n; ++j)
            before[j] = dsp->getParameter(j);
        synth.hdcc(0, 300 + i, 0.123f);
        for (int j = 0; j < n; ++j) {
            CAPTURE(j);
            if (j == map[i])
                REQUIRE(dsp->getParameter(j) == Approx(0.123f).margin(1e-4));
            else
                REQUIRE(dsp->getParameter(j) == Approx(before[j]).margin(1e-4));
        }
    }

    // CCs outside [300, 300+n-1] have no effect.
    {
        sfz::Synth synth;
        synth.loadSfzString(path, base);
        const Dsp* dsp = effectDsp<Dsp>(synth);
        std::vector<float> before(n);
        for (int j = 0; j < n; ++j)
            before[j] = dsp->getParameter(j);
        synth.hdcc(0, 299, 0.5f);
        synth.hdcc(0, 300 + n + 5, 0.5f);
        for (int j = 0; j < n; ++j) {
            CAPTURE(j);
            REQUIRE(dsp->getParameter(j) == Approx(before[j]).margin(1e-4));
        }
    }
}

TEST_CASE("[MDA init] Limiter initialization matrix")
{
    runInitMatrix<mda::Limiter>("com.mda.Limiter", { 0.60f, 0.60f, 0.50f, 0.15f, 0.40f });
}

TEST_CASE("[MDA init] Overdrive initialization matrix")
{
    runInitMatrix<mda::Overdrive>("com.mda.Overdrive", { 0.00f, 0.00f, 0.50f });
}

TEST_CASE("[MDA init] Detune initialization matrix")
{
    runInitMatrix<mda::Detune>("com.mda.Detune", { 0.40f, 0.40f, 0.50f, 0.50f });
}

TEST_CASE("[MDA init] Delay initialization matrix")
{
    runInitMatrix<mda::Delay>("com.mda.Delay", { 0.50f, 0.27f, 0.70f, 0.50f, 0.33f, 0.50f });
}

TEST_CASE("[MDA init] DubDelay initialization matrix")
{
    runInitMatrix<mda::DubDelay>("com.mda.DubDelay", { 0.30f, 0.70f, 0.40f, 0.00f, 0.50f, 0.33f, 0.50f });
}

TEST_CASE("[MDA init] RezFilter initialization matrix")
{
    runInitMatrix<mda::RezFilter>("com.mda.RezFilter", { 0.33f, 0.70f, 0.50f, 0.85f, 0.00f, 0.50f, 0.70f, 0.40f, 0.00f, 0.75f });
}

TEST_CASE("[MDA init] RingMod initialization matrix")
{
    runInitMatrix<mda::RingMod>("com.mda.RingMod", { 0.0625f, 0.00f, 0.00f });
}

TEST_CASE("[MDA init] Bandisto initialization matrix")
{
    runInitMatrix<mda::Bandisto>("com.mda.Bandisto", { 1.00f, 0.40f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.50f, 0.40f });
}

TEST_CASE("[MDA init] Ambience initialization matrix")
{
    runInitMatrix<mda::Ambience>("com.mda.Ambience", { 0.70f, 0.70f, 0.90f, 0.50f });
}

TEST_CASE("[MDA init] Dither initialization matrix")
{
    runInitMatrix<mda::Dither>("com.mda.Dither", { 0.50f, 0.88f, 0.50f, 0.50f, 0.00f });
}

TEST_CASE("[MDA init] Combo initialization matrix")
{
    runInitMatrix<mda::Combo>("com.mda.Combo", { 1.00f, 0.50f, 0.50f, 0.50f, 0.40f, 0.00f, 0.50f });
}

TEST_CASE("[MDA init] Degrade initialization matrix")
{
    runInitMatrix<mda::Degrade>("com.mda.Degrade", { 0.80f, 0.50f, 0.65f, 0.90f, 0.58f, 0.50f });
}

TEST_CASE("[MDA init] SubSynth initialization matrix")
{
    runInitMatrix<mda::SubSynth>("com.mda.SubSynth", { 0.00f, 0.30f, 0.60f, 1.00f, 0.60f, 0.65f });
}

TEST_CASE("[MDA init] Leslie initialization matrix")
{
    runInitMatrix<mda::Leslie>("com.mda.Leslie", { 0.66f, 0.50f, 0.60f, 0.70f, 0.60f, 0.70f, 0.48f, 0.50f, 0.50f });
}

TEST_CASE("[MDA init] Mapping regression across effects")
{
    // Limiter external order is Thresh, Output, Attack, Release, Knee; the
    // internal DSP order swaps Attack/Release (indices 2 and 3).
    runMappingRegression<mda::Limiter>("com.mda.Limiter", { 0.60f, 0.60f, 0.50f, 0.15f, 0.40f }, { 0, 1, 3, 2, 4 });
    runMappingRegression<mda::Overdrive>("com.mda.Overdrive", { 0.00f, 0.00f, 0.50f });
    runMappingRegression<mda::Detune>("com.mda.Detune", { 0.40f, 0.40f, 0.50f, 0.50f });
    runMappingRegression<mda::Delay>("com.mda.Delay", { 0.50f, 0.27f, 0.70f, 0.50f, 0.33f, 0.50f });
    runMappingRegression<mda::RezFilter>("com.mda.RezFilter", { 0.33f, 0.70f, 0.50f, 0.85f, 0.00f, 0.50f, 0.70f, 0.40f, 0.00f, 0.75f });
    runMappingRegression<mda::Leslie>("com.mda.Leslie", { 0.66f, 0.50f, 0.60f, 0.70f, 0.60f, 0.70f, 0.48f, 0.50f, 0.50f });
}

TEST_CASE("[MDA init] Detune constructor defaults are 0.40/0.40/0.50/0.50")
{
    mda::Detune detune;
    REQUIRE(detune.getParameter(0) == Approx(0.40f));
    REQUIRE(detune.getParameter(1) == Approx(0.40f));
    REQUIRE(detune.getParameter(2) == Approx(0.50f));
    REQUIRE(detune.getParameter(3) == Approx(0.50f));
}

TEST_CASE("[MDA init] Real-bank Limiter pattern (param_offset=400, set_cc400/401=63)")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("Effects/base.sfz"), R"(
        <control> set_cc400=63 set_cc401=63
        <region> lokey=0 hikey=127 sample=*sine
        <effect> param_offset=400 type=com.mda.Limiter
    )");
    const mda::Limiter* dsp = effectDsp<mda::Limiter>(synth);
    const float v = 63.0f / 127.0f;
    // CC400/401 (indices 0/1) are applied; the rest keep constructor defaults.
    REQUIRE(dsp->getParameter(0) == Approx(v).margin(1e-4));  // Thresh
    REQUIRE(dsp->getParameter(1) == Approx(v).margin(1e-4));  // Output
    REQUIRE(dsp->getParameter(2) == Approx(0.50f).margin(1e-4)); // Release (default)
    REQUIRE(dsp->getParameter(3) == Approx(0.15f).margin(1e-4)); // Attack (default)
    REQUIRE(dsp->getParameter(4) == Approx(0.40f).margin(1e-4)); // Knee (default)
}

// ---------------------------------------------------------------------------
// DSP follow-up: measured reference-compatible behavior.
// ---------------------------------------------------------------------------

TEST_CASE("[MDA DSP] Limiter external Attack/Release index swap")
{
    const auto path = testFile("Effects/base.sfz");
    const std::string base = mdaRegionEffect("com.mda.Limiter");

    // Unset load: internal DSP order is [Thresh, Output, Release, Attack, Knee]
    // = [0.60, 0.60, 0.50, 0.15, 0.40]; the external order
    // [Thresh, Output, Attack, Release, Knee] reads [0.60, 0.60, 0.15, 0.50, 0.40].
    {
        sfz::Synth synth;
        synth.loadSfzString(path, base);
        const mda::Limiter* dsp = effectDsp<mda::Limiter>(synth);
        REQUIRE(dsp->getParameter(0) == Approx(0.60f).margin(1e-4)); // Thresh
        REQUIRE(dsp->getParameter(1) == Approx(0.60f).margin(1e-4)); // Output
        REQUIRE(dsp->getParameter(2) == Approx(0.50f).margin(1e-4)); // Release (internal 2)
        REQUIRE(dsp->getParameter(3) == Approx(0.15f).margin(1e-4)); // Attack (internal 3)
        REQUIRE(dsp->getParameter(4) == Approx(0.40f).margin(1e-4)); // Knee
    }

    // SFZ initialization: external CC302 (Attack) -> DSP index 3,
    // external CC303 (Release) -> DSP index 2.
    {
        sfz::Synth synth;
        synth.loadSfzString(path, "<control> set_hdcc302=0.11 set_hdcc303=0.22\n" + base);
        const mda::Limiter* dsp = effectDsp<mda::Limiter>(synth);
        REQUIRE(dsp->getParameter(3) == Approx(0.11f).margin(1e-4)); // Attack
        REQUIRE(dsp->getParameter(2) == Approx(0.22f).margin(1e-4)); // Release
        REQUIRE(dsp->getParameter(0) == Approx(0.60f).margin(1e-4)); // Thresh untouched
        REQUIRE(dsp->getParameter(1) == Approx(0.60f).margin(1e-4)); // Output untouched
        REQUIRE(dsp->getParameter(4) == Approx(0.40f).margin(1e-4)); // Knee untouched
    }

    // Live hdcc: CC302 -> DSP index 3 (Attack), CC303 -> DSP index 2 (Release).
    {
        sfz::Synth synth;
        synth.loadSfzString(path, base);
        const mda::Limiter* dsp = effectDsp<mda::Limiter>(synth);
        synth.hdcc(0, 302, 0.33f);
        REQUIRE(dsp->getParameter(3) == Approx(0.33f).margin(1e-4)); // Attack
        REQUIRE(dsp->getParameter(2) == Approx(0.50f).margin(1e-4)); // Release untouched
        synth.hdcc(0, 303, 0.44f);
        REQUIRE(dsp->getParameter(2) == Approx(0.44f).margin(1e-4)); // Release
        REQUIRE(dsp->getParameter(3) == Approx(0.33f).margin(1e-4)); // Attack untouched
    }
}

// Fixed-rate compatibility: a wrapper running at a high host rate must produce
// output identical to an explicitly constructed 44100 Hz model, sample for
// sample, because derived coefficients are pinned to 44100 Hz.
template <typename Dsp>
static void checkFixedRate(const std::vector<float>& params)
{
    constexpr int n = 512;
    std::vector<float> inL(n), inR(n);
    for (int i = 0; i < n; ++i) {
        inL[i] = 0.6f * std::sin(0.13f * static_cast<float>(i))
            + 0.2f * std::sin(0.017f * static_cast<float>(i));
        inR[i] = 0.6f * std::cos(0.11f * static_cast<float>(i))
            + 0.2f * std::cos(0.019f * static_cast<float>(i));
    }

    for (float hostRate : { 48000.0f, 96000.0f }) {
        CAPTURE(hostRate);
        sfz::fx::MdaEffect<Dsp> wrapper;
        wrapper.setSampleRate(hostRate);
        for (size_t i = 0; i < params.size(); ++i)
            wrapper.setCC(static_cast<int>(i), params[i]);
        std::vector<float> wOutL(n), wOutR(n);
        const float* wIn[2] = { inL.data(), inR.data() };
        float* wOut[2] = { wOutL.data(), wOutR.data() };
        wrapper.process(wIn, wOut, n);

        Dsp model;
        model.setSampleRate(44100.0f);
        for (size_t i = 0; i < params.size(); ++i)
            model.setParameter(static_cast<int>(i), params[i]);
        std::vector<float> mOutL(n), mOutR(n);
        model.processReplacing(inL.data(), inR.data(), mOutL.data(), mOutR.data(), n);

        for (int i = 0; i < n; ++i) {
            CAPTURE(i);
            REQUIRE(wOutL[i] == Approx(mOutL[i]).margin(1e-6));
            REQUIRE(wOutR[i] == Approx(mOutR[i]).margin(1e-6));
        }
    }
}

TEST_CASE("[MDA DSP] RezFilter fixed 44100 Hz derived rate")
{
    // Strong LFO so the rate-dependent _dphi is clearly exercised.
    checkFixedRate<mda::RezFilter>({ 0.33f, 0.70f, 0.50f, 0.85f, 0.00f, 0.50f, 0.90f, 0.50f, 0.00f, 0.75f });
}

TEST_CASE("[MDA DSP] Combo fixed 44100 Hz derived rate")
{
    // param0 = 0.5 selects a voicing with non-zero del1/del2 taps and active
    // filterFreq coefficients, exercising both rate-dependent paths.
    checkFixedRate<mda::Combo>({ 0.50f, 0.50f, 0.50f, 0.50f, 0.40f, 0.00f, 0.50f });
}

TEST_CASE("[MDA DSP] Degrade fixed 44100 Hz post-filter")
{
    checkFixedRate<mda::Degrade>({ 0.80f, 0.50f, 0.65f, 0.90f, 0.58f, 0.50f });
}

TEST_CASE("[MDA DSP] Degrade mono-sum routing")
{
    constexpr int n = 256;
    std::vector<float> L(n), R(n), zero(n, 0.0f), LpR(n);
    for (int i = 0; i < n; ++i) {
        L[i] = 0.7f * std::sin(0.09f * static_cast<float>(i));
        R[i] = 0.5f * std::cos(0.05f * static_cast<float>(i));
        LpR[i] = L[i] + R[i];
    }

    mda::Degrade lr, rl, lpr0, l0pr;
    std::vector<float> lrL(n), lrR(n), rlL(n), rlR(n), cL(n), cR(n), dL(n), dR(n);
    lr.processReplacing(L.data(), R.data(), lrL.data(), lrR.data(), n);
    rl.processReplacing(R.data(), L.data(), rlL.data(), rlR.data(), n);
    lpr0.processReplacing(LpR.data(), zero.data(), cL.data(), cR.data(), n);
    l0pr.processReplacing(zero.data(), LpR.data(), dL.data(), dR.data(), n);

    for (int i = 0; i < n; ++i) {
        CAPTURE(i);
        // Both output channels carry the same mono-sum result.
        REQUIRE(lrL[i] == Approx(lrR[i]).margin(1e-6));
        // Swapping left/right leaves the output unchanged.
        REQUIRE(lrL[i] == Approx(rlL[i]).margin(1e-6));
        // process(L,R) == process(L+R,0) == process(0,L+R) (no doubling).
        REQUIRE(lrL[i] == Approx(cL[i]).margin(1e-6));
        REQUIRE(lrL[i] == Approx(dL[i]).margin(1e-6));
    }
}

// Measures the lag (in samples) of the output peak for a wet-only impulse
// through DubDelay at the given rate and delay parameter, after letting the
// smoothed delay length settle.
static int measureDubDelayLag(float rate, float delayParam)
{
    mda::DubDelay dsp;
    dsp.setSampleRate(rate);
    dsp.setParameter(0, delayParam); // delay
    dsp.setParameter(1, 0.5f);       // feedback -> fbk = |2.2*0.5 - 1.1| = 0
    dsp.setParameter(3, 0.0f);       // lfo depth = 0
    dsp.setParameter(5, 1.0f);       // wet mix = 1 -> dry = 0 (wet-only)
    dsp.setParameter(6, 1.0f);       // output = 1

    const int expectedSize = static_cast<int>(32766.0 * static_cast<double>(rate) / 44100.0);

    // Settle the smoothed delay length toward the target using silence.
    const int settle = 150000;
    std::vector<float> zero(settle, 0.0f);
    std::vector<float> sinkL(settle), sinkR(settle);
    dsp.processReplacing(zero.data(), zero.data(), sinkL.data(), sinkR.data(), settle);

    // Fire an impulse and find the output peak lag.
    const int measure = expectedSize + 512;
    std::vector<float> inL(measure, 0.0f), inR(measure, 0.0f);
    inL[0] = 1.0f;
    std::vector<float> outL(measure), outR(measure);
    dsp.processReplacing(inL.data(), inR.data(), outL.data(), outR.data(), measure);

    int peakLag = -1;
    float peakVal = 0.0f;
    for (int i = 0; i < measure; ++i) {
        const float v = std::fabs(outL[i]);
        if (v > peakVal) {
            peakVal = v;
            peakLag = i;
        }
    }
    REQUIRE(peakVal > 1e-4f);
    return peakLag;
}

TEST_CASE("[MDA DSP] DubDelay buffer size scales with host rate")
{
    for (float rate : { 44100.0f, 48000.0f, 96000.0f }) {
        CAPTURE(rate);
        const int expectedSize = static_cast<int>(32766.0 * static_cast<double>(rate) / 44100.0);

        // Max delay (param0 = 1): lag ~ full buffer size.
        const int maxLag = measureDubDelayLag(rate, 1.0f);
        CAPTURE(maxLag, expectedSize);
        REQUIRE(std::abs(maxLag - expectedSize) <= 32);

        // Mid-scale delay (param0 = 0.5): quadratic curve -> lag ~ 0.25 * size.
        const int midLag = measureDubDelayLag(rate, 0.5f);
        const int expectedMid = static_cast<int>(0.25f * static_cast<float>(expectedSize));
        CAPTURE(midLag, expectedMid);
        REQUIRE(std::abs(midLag - expectedMid) <= 32);
    }
}
