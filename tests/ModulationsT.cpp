// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/modulations/ModMatrix.h"
#include "sfizz/modulations/ModId.h"
#include "sfizz/modulations/ModKey.h"
#include "sfizz/Synth.h"
#include "sfizz/Instrument.h"
#include "TestHelpers.h"
#include "Catch.h"
#include <algorithm>
#include <memory>
#include <vector>
#include <absl/strings/str_replace.h>

TEST_CASE("[Modulations] Identifiers")
{
    // check that modulations are well defined as either source and target
    // and all targets have their default value defined

    sfz::ModIds::forEachSourceId([](sfz::ModId id)
    {
        REQUIRE(sfz::ModIds::isSource(id));
        REQUIRE(!sfz::ModIds::isTarget(id));
    });

    sfz::ModIds::forEachTargetId([](sfz::ModId id)
    {
        REQUIRE(sfz::ModIds::isTarget(id));
        REQUIRE(!sfz::ModIds::isSource(id));
    });
}

TEST_CASE("[Modulations] Flags")
{
    // check validity of modulation flags

    static auto* checkBasicFlags = +[](int flags)
    {
        REQUIRE(flags != sfz::kModFlagsInvalid);
        REQUIRE((bool(flags & sfz::kModIsPerCycle) +
                 bool(flags & sfz::kModIsPerVoice)) == 1);
    };
    static auto* checkSourceFlags = +[](int flags)
    {
        checkBasicFlags(flags);
        REQUIRE((bool(flags & sfz::kModIsAdditive) +
                 bool(flags & sfz::kModIsMultiplicative)) == 0);
    };
    static auto* checkTargetFlags = +[](int flags)
    {
        checkBasicFlags(flags);
        REQUIRE((bool(flags & sfz::kModIsAdditive) +
                 bool(flags & sfz::kModIsMultiplicative)) == 1);
    };

    sfz::ModIds::forEachSourceId([](sfz::ModId id)
    {
        checkSourceFlags(sfz::ModIds::flags(id));
    });

    sfz::ModIds::forEachTargetId([](sfz::ModId id)
    {
        checkTargetFlags(sfz::ModIds::flags(id));
    });
}

TEST_CASE("[Modulations] Display names")
{
    // check all modulations are implemented in `toString`

    sfz::ModIds::forEachSourceId([](sfz::ModId id)
    {
        REQUIRE(!sfz::ModKey(id).toString().empty());
    });

    sfz::ModIds::forEachTargetId([](sfz::ModId id)
    {
        REQUIRE(!sfz::ModKey(id).toString().empty());
    });
}

TEST_CASE("[Modulations] Connection graph from SFZ")
{
    sfz::Synth synth;
    synth.loadSfzString("/modulation.sfz", R"(
<region>
sample=*sine
amplitude_oncc20=59 amplitude_curvecc20=3
pitch_oncc42=71 pitch_smoothcc42=32
pan_oncc36=12.5 pan_stepcc36=0.5
width_oncc425=29
)");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createDefaultGraph({
        R"("Controller 20 {curve=3, smooth=0, step=0}" -> "Amplitude {0}")",
        R"("Controller 42 {curve=0, smooth=32, step=0}" -> "Pitch {0}")",
        R"("Controller 36 {curve=0, smooth=0, step=0.04}" -> "Pan {0}")",
        R"("Controller 425 {curve=0, smooth=0, step=0}" -> "Width {0}")",
    }));
}

TEST_CASE("[Modulations] smoothcc/stepcc/curvecc without oncc create no modulation")
{
    sfz::Synth synth;
    synth.loadSfzString("/modulation.sfz", R"(
<region>
sample=*sine
amplitude_smoothcc50=100
pitch_smoothcc36=32 pitch_oncc36=1200
amplitude_oncc20=35
)");

    // a lone smoothcc must not wire the CC into the modulation matrix,
    // matching ARIA/Sforzando and LinuxSampler where it has no effect
    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createDefaultGraph({
        R"("Controller 20 {curve=0, smooth=0, step=0}" -> "Amplitude {0}")",
        R"("Controller 36 {curve=0, smooth=32, step=0}" -> "Pitch {0}")",
    }));

    // the connection is kept (e.g. for a later oncc) but without a depth
    const auto* region = synth.getRegionView(0);
    const RegionCCView amplitudeView(*region, sfz::ModKey::createNXYZ(sfz::ModId::Amplitude, region->getId()));
    REQUIRE(amplitudeView.valueAt(50) == Approx(0.0f));
    REQUIRE(amplitudeView.valueAt(20) == Approx(0.35f));

    // opcode order within the region does not matter
    sfz::Synth synthReversed;
    synthReversed.loadSfzString("/modulation.sfz", R"(
<region>
sample=*sine
amplitude_smoothcc50=100
pitch_oncc36=1200 pitch_smoothcc36=32
amplitude_oncc20=35
)");
    REQUIRE(synthReversed.getInstrument().modMatrix->toDotGraph() == graph);
}

TEST_CASE("[Modulations] Filter CC connections")
{
    sfz::Synth synth;
    synth.loadSfzString("/modulation.sfz", R"(
        <region> sample=*sine
        cutoff=100 fil1_gain_oncc3=5 fil1_gain_stepcc3=0.5
        cutoff2=300 cutoff2_cc2=100 cutoff2_curvecc2=2
        resonance3=-1 resonance3_oncc1=2 resonance3_smoothcc1=10
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createDefaultGraph({
        R"("Controller 1 {curve=0, smooth=10, step=0}" -> "FilterResonance {0, N=3}")",
        R"("Controller 2 {curve=2, smooth=0, step=0}" -> "FilterCutoff {0, N=2}")",
        R"("Controller 3 {curve=0, smooth=0, step=0.1}" -> "FilterGain {0, N=1}")",
    }));
}

TEST_CASE("[Modulations] EQ CC connections")
{
    sfz::Synth synth;
    synth.loadSfzString("/modulation.sfz", R"(
        <region> sample=*sine
        eq1_gain_oncc2=5 eq1_gain_stepcc2=0.5
        eq2_freq_oncc3=300 eq2_freq_curvecc3=3
        eq3_bw_oncc1=2 eq3_bw_smoothcc1=10
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createDefaultGraph({
        R"("Controller 1 {curve=0, smooth=10, step=0}" -> "EqBandwidth {0, N=3}")",
        R"("Controller 2 {curve=0, smooth=0, step=0.1}" -> "EqGain {0, N=1}")",
        R"("Controller 3 {curve=3, smooth=0, step=0}" -> "EqFrequency {0, N=2}")",
    }));
}

TEST_CASE("[Modulations] LFO Filter connections")
{
    sfz::Synth synth;
    synth.loadSfzString("/modulation.sfz", R"(
        <region> sample=*sine
        lfo1_freq=0.1 lfo1_cutoff1=1
        lfo2_freq=1 lfo2_cutoff=2
        lfo3_freq=2 lfo3_resonance=3
        lfo4_freq=0.5 lfo4_resonance1=4
        lfo5_freq=0.5 lfo5_resonance2=5
        lfo6_freq=3 lfo6_fil1gain=-1
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createDefaultGraph({
        R"("LFO 1 {0}" -> "FilterCutoff {0, N=1}")",
        R"("LFO 2 {0}" -> "FilterCutoff {0, N=1}")",
        R"("LFO 3 {0}" -> "FilterResonance {0, N=1}")",
        R"("LFO 4 {0}" -> "FilterResonance {0, N=1}")",
        R"("LFO 5 {0}" -> "FilterResonance {0, N=2}")",
        R"("LFO 6 {0}" -> "FilterGain {0, N=1}")",
    }));
}

TEST_CASE("[Modulations] EG Filter connections")
{
    sfz::Synth synth;
    synth.loadSfzString("/modulation.sfz", R"(
        <region> sample=*sine
        eg1_time1=0.1 eg1_cutoff1=1
        eg2_time1=1 eg2_cutoff=2
        eg3_time1=2 eg3_resonance=3
        eg4_time1=0.5 eg4_resonance1=4
        eg5_time1=0.5 eg5_resonance2=5
        eg6_time1=3 eg6_fil1gain=-1
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createDefaultGraph({
        R"("EG 1 {0}" -> "FilterCutoff {0, N=1}")",
        R"("EG 2 {0}" -> "FilterCutoff {0, N=1}")",
        R"("EG 3 {0}" -> "FilterResonance {0, N=1}")",
        R"("EG 4 {0}" -> "FilterResonance {0, N=1}")",
        R"("EG 5 {0}" -> "FilterResonance {0, N=2}")",
        R"("EG 6 {0}" -> "FilterGain {0, N=1}")",
    }));
}

TEST_CASE("[Modulations] LFO EQ connections")
{
    sfz::Synth synth;
    synth.loadSfzString("/modulation.sfz", R"(
        <region> sample=*sine
        lfo1_freq=0.1 lfo1_eq1bw=1
        lfo2_freq=1 lfo2_eq2freq=2
        lfo3_freq=2 lfo3_eq3gain=3
        lfo4_freq=0.5 lfo4_eq3bw=4
        lfo5_freq=0.5 lfo5_eq2gain=5
        lfo6_freq=3 lfo6_eq1freq=-1
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createDefaultGraph({
        R"("LFO 1 {0}" -> "EqBandwidth {0, N=1}")",
        R"("LFO 2 {0}" -> "EqFrequency {0, N=2}")",
        R"("LFO 3 {0}" -> "EqGain {0, N=3}")",
        R"("LFO 4 {0}" -> "EqBandwidth {0, N=3}")",
        R"("LFO 5 {0}" -> "EqGain {0, N=2}")",
        R"("LFO 6 {0}" -> "EqFrequency {0, N=1}")",
    }));
}

TEST_CASE("[Modulations] EG EQ connections")
{
    sfz::Synth synth;
    synth.loadSfzString("/modulation.sfz", R"(
        <region> sample=*sine
        eg1_freq=0.1 eg1_eq1bw=1
        eg2_freq=1 eg2_eq2freq=2
        eg3_freq=2 eg3_eq3gain=3
        eg4_freq=0.5 eg4_eq3bw=4
        eg5_freq=0.5 eg5_eq2gain=5
        eg6_freq=3 eg6_eq1freq=-1
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createDefaultGraph({
        R"("EG 1 {0}" -> "EqBandwidth {0, N=1}")",
        R"("EG 2 {0}" -> "EqFrequency {0, N=2}")",
        R"("EG 3 {0}" -> "EqGain {0, N=3}")",
        R"("EG 4 {0}" -> "EqBandwidth {0, N=3}")",
        R"("EG 5 {0}" -> "EqGain {0, N=2}")",
        R"("EG 6 {0}" -> "EqFrequency {0, N=1}")",
    }));
}


TEST_CASE("[Modulations] FlexEG Ampeg target")
{
    sfz::Synth synth;

    synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg1_time1=0  eg1_level1=1
        eg1_time2=1  eg1_level2=0
        eg1_time3=1  eg1_level3=.5 eg1_sustain=3
        eg1_time4=1  eg1_level4=1
        eg1_ampeg=1
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createModulationDotGraph({
        R"("Controller 10 {curve=1, smooth=10, step=0}" -> "Pan {0}")",
        R"("Controller 7 {curve=4, smooth=10, step=0}" -> "Amplitude {0}")",
        R"("EG 1 {0}" -> "MasterAmplitude {0}")",
    }));
}

TEST_CASE("[Modulations] FlexEG Ampeg target with 2 FlexEGs")
{
    sfz::Synth synth;

    synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg1_time1=0  eg1_level1=1
        eg1_time2=1  eg1_level2=0
        eg1_time3=1  eg1_level3=.5 eg1_sustain=3
        eg1_time4=1  eg1_level4=1
        eg2_time1=0  eg2_level1=1
        eg2_time2=1  eg2_level2=0
        eg2_time3=1  eg2_level3=.5 eg1_sustain=3
        eg2_ampeg=1
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createModulationDotGraph({
        R"("Controller 10 {curve=1, smooth=10, step=0}" -> "Pan {0}")",
        R"("Controller 7 {curve=4, smooth=10, step=0}" -> "Amplitude {0}")",
        R"("EG 2 {0}" -> "MasterAmplitude {0}")",
    }));
}


TEST_CASE("[Modulations] FlexEG Ampeg target with multiple EGs targeting ampeg")
{
    sfz::Synth synth;

    synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg1_time1=0  eg1_level1=1
        eg1_time2=1  eg1_level2=0
        eg1_time3=1  eg1_level3=.5 eg1_sustain=3
        eg1_time4=1  eg1_level4=1
        eg1_ampeg=1
        eg2_time1=0  eg2_level1=1
        eg2_time2=1  eg2_level2=0
        eg2_time3=1  eg2_level3=.5 eg1_sustain=3
        eg2_ampeg=1
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createModulationDotGraph({
        R"("Controller 10 {curve=1, smooth=10, step=0}" -> "Pan {0}")",
        R"("Controller 7 {curve=4, smooth=10, step=0}" -> "Amplitude {0}")",
        R"("EG 1 {0}" -> "MasterAmplitude {0}")",
    }));
}

TEST_CASE("[Modulations] Override the default volume controller")
{
    sfz::Synth synth;

    synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine tune_oncc7=1200
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createModulationDotGraph({
        R"("AmplitudeEG {0}" -> "MasterAmplitude {0}")",
        R"("Controller 10 {curve=1, smooth=10, step=0}" -> "Pan {0}")",
        R"("Controller 7 {curve=0, smooth=0, step=0}" -> "Pitch {0}")",
    }));
}

TEST_CASE("[Modulations] Override the default pan controller")
{
    sfz::Synth synth;

    synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine on_locc10=127 on_hicc10=127
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createModulationDotGraph({
        R"("AmplitudeEG {0}" -> "MasterAmplitude {0}")",
        R"("Controller 7 {curve=4, smooth=10, step=0}" -> "Amplitude {0}")",
    }));
}

TEST_CASE("[Modulations] Aftertouch connections")
{
    sfz::Synth synth;
    synth.loadSfzString("/modulation.sfz", R"(
        <region> sample=*sine cutoff_chanaft=1000
        <region> sample=*sine cutoff2_chanaft=1000
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createDefaultGraph({
        R"("ChannelAftertouch" -> "FilterCutoff {0, N=1}")",
        R"("ChannelAftertouch" -> "FilterCutoff {1, N=2}")",
    }, 2));
}

TEST_CASE("[Modulations] LFO v1 connections")
{
    sfz::Synth synth;
    synth.loadSfzString("/modulation.sfz", R"(
        <region> sample=*sine amplfo_freq=1.0
        <region> sample=*sine pitchlfo_freq=1.0
        <region> sample=*sine fillfo_freq=1.0
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createDefaultGraph({
        R"("AmplitudeLFO {0}" -> "Volume {0}")",
        R"("PitchLFO {1}" -> "Pitch {1}")",
        R"("FilterLFO {2}" -> "FilterCutoff {2, N=1}")",
    }, 3));
}

TEST_CASE("[Modulations] LFO v1 CC connections")
{
    sfz::Synth synth;
    synth.loadSfzString("/modulation.sfz", R"(
        <region> sample=*sine amplfo_depth_oncc1=10
        <region> sample=*sine pitchlfo_depth_oncc2=1200
        <region> sample=*sine fillfo_depth_oncc3=-3600
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createDefaultGraph({
        R"("Controller 1 {curve=0, smooth=0, step=0}" -> "AmplitudeLFODepth {0}")",
        R"("Controller 2 {curve=0, smooth=0, step=0}" -> "PitchLFODepth {1}")",
        R"("Controller 3 {curve=0, smooth=0, step=0}" -> "FilterLFODepth {2}")",
        R"("AmplitudeLFO {0}" -> "Volume {0}")",
        R"("PitchLFO {1}" -> "Pitch {1}")",
        R"("FilterLFO {2}" -> "FilterCutoff {2, N=1}")",
    }, 3));
}

TEST_CASE("[Modulations] LFO v1 CC frequency connections")
{
    sfz::Synth synth;
    synth.loadSfzString("/modulation.sfz", R"(
        <region> sample=*sine amplfo_freq_oncc1=10
        <region> sample=*sine pitchlfo_freq_cc2=1200
        <region> sample=*sine fillfo_freqcc3=-3600
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createDefaultGraph({
        R"("Controller 1 {curve=0, smooth=0, step=0}" -> "AmplitudeLFOFrequency {0}")",
        R"("Controller 2 {curve=0, smooth=0, step=0}" -> "PitchLFOFrequency {1}")",
        R"("Controller 3 {curve=0, smooth=0, step=0}" -> "FilterLFOFrequency {2}")",
        R"("AmplitudeLFO {0}" -> "Volume {0}")",
        R"("PitchLFO {1}" -> "Pitch {1}")",
        R"("FilterLFO {2}" -> "FilterCutoff {2, N=1}")",
    }, 3));
}

TEST_CASE("[Modulations] LFO v1 aftertouch connections")
{
    sfz::Synth synth;
    synth.loadSfzString("/modulation.sfz", R"(
        <region> sample=*sine amplfo_depthchanaft=10
        <region> sample=*sine pitchlfo_depthchanaft=1200
        <region> sample=*sine fillfo_depthchanaft=-3600
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createDefaultGraph({
        R"("ChannelAftertouch" -> "AmplitudeLFODepth {0}")",
        R"("ChannelAftertouch" -> "PitchLFODepth {1}")",
        R"("ChannelAftertouch" -> "FilterLFODepth {2}")",
        R"("AmplitudeLFO {0}" -> "Volume {0}")",
        R"("PitchLFO {1}" -> "Pitch {1}")",
        R"("FilterLFO {2}" -> "FilterCutoff {2, N=1}")",
    }, 3));
}

TEST_CASE("[Modulations] LFO v1 aftertouch frequency connections")
{
    sfz::Synth synth;
    synth.loadSfzString("/modulation.sfz", R"(
        <region> sample=*sine amplfo_freqchanaft=10
        <region> sample=*sine pitchlfo_freqchanaft=1200
        <region> sample=*sine fillfo_freqchanaft=-3600
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createDefaultGraph({
        R"("ChannelAftertouch" -> "AmplitudeLFOFrequency {0}")",
        R"("ChannelAftertouch" -> "PitchLFOFrequency {1}")",
        R"("ChannelAftertouch" -> "FilterLFOFrequency {2}")",
        R"("AmplitudeLFO {0}" -> "Volume {0}")",
        R"("PitchLFO {1}" -> "Pitch {1}")",
        R"("FilterLFO {2}" -> "FilterCutoff {2, N=1}")",
    }, 3));
}

TEST_CASE("[Modulations] LFO v1 poly aftertouch connections")
{
    sfz::Synth synth;
    synth.loadSfzString("/modulation.sfz", R"(
        <region> sample=*sine amplfo_depthpolyaft=10
        <region> sample=*sine pitchlfo_depthpolyaft=1200
        <region> sample=*sine fillfo_depthpolyaft=-3600
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createDefaultGraph({
        R"("PolyAftertouch" -> "AmplitudeLFODepth {0}")",
        R"("PolyAftertouch" -> "PitchLFODepth {1}")",
        R"("PolyAftertouch" -> "FilterLFODepth {2}")",
        R"("AmplitudeLFO {0}" -> "Volume {0}")",
        R"("PitchLFO {1}" -> "Pitch {1}")",
        R"("FilterLFO {2}" -> "FilterCutoff {2, N=1}")",
    }, 3));
}

TEST_CASE("[Modulations] LFO v1 poly aftertouch frequency connections")
{
    sfz::Synth synth;
    synth.loadSfzString("/modulation.sfz", R"(
        <region> sample=*sine amplfo_freqpolyaft=10
        <region> sample=*sine pitchlfo_freqpolyaft=1200
        <region> sample=*sine fillfo_freqpolyaft=-3600
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createDefaultGraph({
        R"("PolyAftertouch" -> "AmplitudeLFOFrequency {0}")",
        R"("PolyAftertouch" -> "PitchLFOFrequency {1}")",
        R"("PolyAftertouch" -> "FilterLFOFrequency {2}")",
        R"("AmplitudeLFO {0}" -> "Volume {0}")",
        R"("PitchLFO {1}" -> "Pitch {1}")",
        R"("FilterLFO {2}" -> "FilterCutoff {2, N=1}")",
    }, 3));
}

TEST_CASE("[Modulations] EG v1 CC connections")
{
    sfz::Synth synth;
    synth.loadSfzString("/modulation.sfz", R"(
        <region> sample=*sine pitcheg_depth_oncc2=1200
        <region> sample=*sine fileg_depth_oncc3=-3600
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createDefaultGraph({
        R"("Controller 2 {curve=0, smooth=0, step=0}" -> "PitchEGDepth {0}")",
        R"("Controller 3 {curve=0, smooth=0, step=0}" -> "FilterEGDepth {1}")",
        R"("PitchEG {0}" -> "Pitch {0}")",
        R"("FilterEG {1}" -> "FilterCutoff {1, N=1}")",
    }, 2));
}

TEST_CASE("[Modulations] EG v1 depthcc connections")
{
    sfz::Synth synth;
    synth.loadSfzString("/modulation.sfz", R"(
        <region> sample=*sine pitcheg_depthcc2=1200
        <region> sample=*sine fileg_depthcc3=-3600
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createDefaultGraph({
        R"("Controller 2 {curve=0, smooth=0, step=0}" -> "PitchEGDepth {0}")",
        R"("Controller 3 {curve=0, smooth=0, step=0}" -> "FilterEGDepth {1}")",
        R"("PitchEG {0}" -> "Pitch {0}")",
        R"("FilterEG {1}" -> "FilterCutoff {1, N=1}")",
    }, 2));
}

TEST_CASE("[Modulations] LFO CC connections")
{
    sfz::Synth synth;
    synth.loadSfzString("/modulation.sfz", R"(
        <region> sample=*sine
            pitch_oncc128=1200
            pitch_oncc129=1200
            pitch_oncc131=1200
            pitch_oncc132=1200
            pitch_oncc133=1200
            pitch_oncc134=1200
            pitch_oncc135=1200
            pitch_oncc136=1200
            pitch_oncc137=1200
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createDefaultGraph({
        R"("Controller 128 {curve=0, smooth=0, step=0}" -> "Pitch {0}")",
        R"("Controller 129 {curve=0, smooth=0, step=0}" -> "Pitch {0}")",
        R"("PerVoiceController 131 {curve=0, smooth=0, step=0, region=0}" -> "Pitch {0}")",
        R"("PerVoiceController 132 {curve=0, smooth=0, step=0, region=0}" -> "Pitch {0}")",
        R"("PerVoiceController 133 {curve=0, smooth=0, step=0, region=0}" -> "Pitch {0}")",
        R"("PerVoiceController 134 {curve=0, smooth=0, step=0, region=0}" -> "Pitch {0}")",
        R"("PerVoiceController 135 {curve=0, smooth=0, step=0, region=0}" -> "Pitch {0}")",
        R"("PerVoiceController 136 {curve=0, smooth=0, step=0, region=0}" -> "Pitch {0}")",
        R"("PerVoiceController 137 {curve=0, smooth=0, step=0, region=0}" -> "Pitch {0}")",
    }, 1));
}

TEST_CASE("[Modulations] Extended CCs connections")
{
    sfz::Synth synth;
    synth.loadSfzString("/modulation.sfz", R"(
        <region> sample=*sine
        lfo1_freq=2 lfo1_freq_cc1=0.1 lfo1_volume=0.5
        lfo2_freq=0.1 lfo2_freq_cc1=2 lfo2_freq_smoothcc1=10 lfo2_freq_stepcc1=0.2 lfo2_freq_curvecc1=1 lfo2_pitch=1200
        lfo3_freq=0.1 lfo3_phase_cc1=2 lfo3_phase_smoothcc1=10 lfo3_phase_stepcc1=0.2 lfo3_phase_curvecc1=1 lfo3_amplitude=50
    )");

    const std::string graph = synth.getInstrument().modMatrix->toDotGraph();
    REQUIRE(graph == createDefaultGraph({
        R"("LFO 1 {0}" -> "Volume {0}")",
        R"("LFO 2 {0}" -> "Pitch {0}")",
        R"("LFO 3 {0}" -> "Amplitude {0}")",
        R"("Controller 1 {curve=0, smooth=0, step=0}" -> "LFOFrequency {0, N=1}")",
        R"("Controller 1 {curve=1, smooth=10, step=0.1}" -> "LFOFrequency {0, N=2}")",
        R"("Controller 1 {curve=1, smooth=10, step=0.1}" -> "LFOPhase {0, N=3}")",
    }, 1));
}

TEST_CASE("[Modulations] CC11 expression is only connected with legacy levels")
{
    sfz::Synth synth;
    synth.setLegacyLevels(true);

    const std::string legacyGraph = createModulationDotGraph({
        R"("AmplitudeEG {0}" -> "MasterAmplitude {0}")",
        R"("Controller 10 {curve=1, smooth=10, step=0}" -> "Pan {0}")",
        R"("Controller 11 {curve=4, smooth=10, step=0}" -> "Amplitude {0}")",
        R"("Controller 7 {curve=4, smooth=10, step=0}" -> "Amplitude {0}")",
    });

    synth.loadSfzString(testFilesDir(), R"(<region> sample=*sine)");
    REQUIRE(synth.getInstrument().modMatrix->toDotGraph() == legacyGraph);

    // The host setting is kept across file loads
    synth.loadSfzString(testFilesDir(), R"(<region> sample=*sine key=61)");
    REQUIRE(synth.getInstrument().modMatrix->toDotGraph() == legacyGraph);

    synth.setLegacyLevels(false);
    synth.loadSfzString(testFilesDir(), R"(<region> sample=*sine)");
    REQUIRE(synth.getInstrument().modMatrix->toDotGraph() == createDefaultGraph({}));
}

TEST_CASE("[Modulations] CC7 and CC10 have an implicit target unless the file mentions them")
{
    const std::string volume = R"("Controller 7 {curve=4, smooth=10, step=0}" -> "Amplitude {0}")";
    const std::string pan = R"("Controller 10 {curve=1, smooth=10, step=0}" -> "Pan {0}")";
    const std::string envelope = R"("AmplitudeEG {0}" -> "MasterAmplitude {0}")";

    sfz::Synth synth;
    const auto graphOf = [&synth](const std::string& sfz) {
        INFO(sfz);
        REQUIRE(synth.loadSfzString(testFilesDir(), sfz));
        return synth.getInstrument().modMatrix->toDotGraph();
    };

    for (const std::string& sfz : {
             "<region> sample=*sine",
             "<control> set_cc8=64 label_cc70=Foo <region> sample=*sine",
             "<region> sample=*sine sustain_cc=7 sostenuto_cc=10",
             "<curve> curve_index=17 v007=0.5 <region> sample=*sine",
             "// cutoff_oncc7=1 cutoff_oncc10=1\n<region> sample=*sine",
         })
        REQUIRE(graphOf(sfz) == createModulationDotGraph({ envelope, volume, pan }));

    // None of these connects the CC to anything
    for (const std::string& mention : {
             "<control> set_ccN=100 <region> sample=*sine",
             "<control> set_hdccN=0.5 <region> sample=*sine",
             "<control> label_ccN=Foo <region> sample=*sine",
             "<control> unknown_ccN=1 <region> sample=*sine",
             "<region> sample=*sine loccN=0 hiccN=127",
             "<region> sample=*sine amplitude_smoothccN=100",
             "<region> sample=*sine unknown_onccN=1",
             "<region> sample=*sine <group> tune_onccN=1",
             "<region> sample=*sine <region> sample=missing.wav tune_onccN=1",
             "<region> sample=*sine <effect> type=eq bus=main eq1_gain_onccN=1",
             "<unknown> tune_onccN=1 <region> sample=*sine",
         }) {
        REQUIRE(graphOf(absl::StrReplaceAll(mention, { { "ccN", "cc7" } })) == createModulationDotGraph({ envelope, pan }));
        REQUIRE(graphOf(absl::StrReplaceAll(mention, { { "ccN", "cc10" } })) == createModulationDotGraph({ envelope, volume }));
    }

    // Only the regions matter with legacy levels
    synth.setLegacyLevels(true);
    const std::string expression = R"("Controller 11 {curve=4, smooth=10, step=0}" -> "Amplitude {0}")";
    REQUIRE(graphOf("<control> set_cc7=100 label_cc10=Foo <region> sample=*sine")
        == createModulationDotGraph({ envelope, volume, pan, expression }));
    REQUIRE(graphOf("<region> sample=*sine locc7=1 on_locc10=1 on_hicc10=2")
        == createModulationDotGraph({ envelope, expression }));
}

TEST_CASE("[Modulations] Synths sum the sources of a target in the same order")
{
    // (1200 - 1200) + 0.0001 and (1200 + 0.0001) - 1200 differ in float, so the
    // order the sources are summed in shows in the output. Synths alive at the
    // same time hold their connection tables at different addresses.
    const std::string sfz = R"(
        <control> set_cc20=127 set_cc21=127 set_cc22=127
        <region> sample=*sine pitch_oncc20=1200 pitch_oncc21=-1200 pitch_oncc22=0.0001
    )";

    constexpr size_t numSynths = 64;
    std::vector<std::unique_ptr<sfz::Synth>> synths;
    for (size_t i = 0; i < numSynths; ++i) {
        synths.emplace_back(new sfz::Synth);
        synths.back()->loadSfzString(fs::current_path() / "tests/TestFiles/mod_order.sfz", sfz);
    }

    std::vector<std::vector<float>> outputs;
    for (auto& synth : synths) {
        synth->noteOn(0, 60, 100);
        sfz::AudioBuffer<float> buffer { 2, 256 };
        synth->renderBlock(buffer);
        const auto left = buffer.getConstSpan(0);
        outputs.emplace_back(left.begin(), left.end());
    }

    REQUIRE(std::any_of(outputs[0].begin(), outputs[0].end(), [](float x) { return x != 0.0f; }));
    for (const auto& output : outputs)
        REQUIRE(output == outputs[0]);
}

TEST_CASE("[Modulations] Regions with different modulations do not mix them up")
{
    // The regions share the buffers of the modulations: together, they have to
    // sound like the sum of each one by itself
    const std::string sfz = R"(
        <region> key=60 sample=*sine lfo1_freq=5 lfo1_pitch=50 amplitude_oncc20=50
        <region> key=62 sample=*saw pitcheg_decay=0.1 pitcheg_depth=600
            cutoff=800 cutoff_oncc21=1200 lfo1_freq=3 lfo1_cutoff=600 lfo1_freq_oncc22=2
            eg1_time1=0.05 eg1_level1=1 eg1_sustain=1 eg1_volume=-6 pan_oncc23=40
        <region> key=64 sample=*sine
    )";

    auto render = [&sfz](const std::vector<int>& notes) {
        sfz::Synth synth;
        synth.loadSfzString(fs::current_path() / "tests/TestFiles/shared_buffers.sfz", sfz);
        synth.setSamplesPerBlock(512);
        for (int cc : { 20, 21, 22, 23 })
            synth.cc(0, cc, 90);

        for (int note : notes)
            synth.noteOn(0, note, 100);

        REQUIRE(numPlayingVoices(synth) == notes.size());
        std::vector<float> output;
        for (int block = 0; block < 20; ++block) {
            sfz::AudioBuffer<float> buffer { 2, 512 };
            synth.renderBlock(buffer);
            for (int channel : { 0, 1 }) {
                const auto samples = buffer.getConstSpan(channel);
                output.insert(output.end(), samples.begin(), samples.end());
            }
        }
        return output;
    };

    std::vector<float> sum = render({ 60 });
    for (int note : { 62, 64 }) {
        const std::vector<float> single = render({ note });
        for (size_t i = 0; i < sum.size(); ++i)
            sum[i] += single[i];
    }

    REQUIRE(approxEqual<float>(render({ 60, 62, 64 }), sum, 1e-5f));
}
