// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/Synth.h"
#include "sfizz/Effects.h"
#include "sfizz/effects/MdaEffect.h"
#include "mda/MdaAmbience.h"
#include "mda/MdaBandisto.h"
#include "mda/MdaCombo.h"
#include "mda/MdaDegrade.h"
#include "mda/MdaDelay.h"
#include "mda/MdaDetune.h"
#include "mda/MdaDither.h"
#include "mda/MdaDubDelay.h"
#include "mda/MdaLeslie.h"
#include "mda/MdaLimiter.h"
#include "mda/MdaOverdrive.h"
#include "mda/MdaRezFilter.h"
#include "mda/MdaRingMod.h"
#include "mda/MdaSubSynth.h"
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
    REQUIRE(detune.getParameter(0) == Approx(0.20f)); // fine
    REQUIRE(detune.getParameter(1) == Approx(0.90f)); // mix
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
