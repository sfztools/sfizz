// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz


#include "sfizz/Synth.h"
#include "sfizz/Instrument.h"
#include "sfizz/AudioBuffer.h"
#include "sfizz/FlexEnvelope.h"
#include "sfizz/modulations/ModMatrix.h"
#include "Catch.h"
#include "TestHelpers.h"
#include <algorithm>
#include <array>
using namespace Catch::literals;
using namespace sfz::literals;

TEST_CASE("[FlexEG] Values")
{
    sfz::Synth synth;

    synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg1_amplitude=1
        eg1_time1=.1  eg1_level1=.25
        eg1_time2=.2  eg1_level2=1
        eg1_time3=.2  eg1_level3=.5 eg1_sustain=3
        eg1_time4=.4  eg1_level4=1
    )");
    REQUIRE(synth.getNumRegions() == 1);
    const auto* region = synth.getRegionView(0);
    REQUIRE( region->flexEGs.size() == 1 );
    const auto& egDescription = region->flexEGs[0];
    REQUIRE( egDescription.points.size() == 5 );
    REQUIRE( egDescription.points[0].time == 0.0_a );
    REQUIRE( egDescription.points[0].level == 0.0_a );
    REQUIRE( egDescription.points[1].time == .1_a );
    REQUIRE( egDescription.points[1].level == .25_a );
    REQUIRE( egDescription.points[2].time == .2_a );
    REQUIRE( egDescription.points[2].level == 1.0_a );
    REQUIRE( egDescription.points[3].time == .2_a );
    REQUIRE( egDescription.points[3].level == .5_a );
    REQUIRE( egDescription.points[4].time == .4_a );
    REQUIRE( egDescription.points[4].level == 1.0_a );
    REQUIRE( egDescription.sustain == 3 );
    REQUIRE(synth.getInstrument().modMatrix->toDotGraph() == createDefaultGraph({
        R"("EG 1 {0}" -> "Amplitude {0}")",
    }));
}

TEST_CASE("[FlexEG] Default values")
{
    sfz::Synth synth;

    synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg3_time2=.1  eg3_level2=.25
    )");
    REQUIRE(synth.getNumRegions() == 1);
    const auto* region = synth.getRegionView(0);
    REQUIRE( region->flexEGs.size() == 3 );
    REQUIRE( region->flexEGs[0].points.size() == 0 );
    REQUIRE( region->flexEGs[1].points.size() == 0 );
    const auto& egDescription = region->flexEGs[2];
    REQUIRE( egDescription.points.size() == 3 );
    REQUIRE( egDescription.points[0].time == 0.0_a );
    REQUIRE( egDescription.points[0].level == 0.0_a );
    REQUIRE( egDescription.points[1].time == 0.0_a );
    REQUIRE( egDescription.points[1].level == 0.0_a );
    REQUIRE( egDescription.points[2].time == .1_a );
    REQUIRE( egDescription.points[2].level == .25_a );
    REQUIRE( synth.getInstrument().modMatrix->toDotGraph() == createDefaultGraph({}) );
}

TEST_CASE("[FlexEG] Connections")
{
    sfz::Synth synth;

    synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine eg1_amplitude=1 eg1_time1=.1  eg1_level1=.25
        <region> sample=*sine eg1_pan=1 eg1_time1=.1  eg1_level1=.25
        <region> sample=*sine eg1_width=1 eg1_time1=.1  eg1_level1=.25
        <region> sample=*sine eg1_position=1 eg1_time1=.1  eg1_level1=.25
        <region> sample=*sine eg1_pitch=1 eg1_time1=.1  eg1_level1=.25
        <region> sample=*sine eg1_volume=1 eg1_time1=.1  eg1_level1=.25
    )");
    REQUIRE(synth.getNumRegions() == 6);
    REQUIRE( synth.getRegionView(0)->flexEGs.size() == 1 );
    REQUIRE( synth.getRegionView(0)->flexEGs[0].points.size() == 2 );
    REQUIRE( synth.getInstrument().modMatrix->toDotGraph() == createDefaultGraph({
        R"("EG 1 {0}" -> "Amplitude {0}")",
        R"("EG 1 {1}" -> "Pan {1}")",
        R"("EG 1 {2}" -> "Width {2}")",
        R"("EG 1 {3}" -> "Position {3}")",
        R"("EG 1 {4}" -> "Pitch {4}")",
        R"("EG 1 {5}" -> "Volume {5}")",
    }, 6));
}

TEST_CASE("[FlexEG] Coarse numerical envelope test (No release)")
{
    sfz::Synth synth;

    synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg1_time1=.5  eg1_level1=.25
        eg1_time2=0.5  eg1_level2=1
        eg1_sustain=2
    )");
    sfz::FlexEnvelope envelope(synth.getResources().getMidiState());
    REQUIRE(synth.getNumRegions() == 1);
    REQUIRE( synth.getRegionView(0)->flexEGs.size() == 1 );
    envelope.configure(&synth.getRegionView(0)->flexEGs[0], synth.getInstrument().curves);
    std::vector<float> output;
    envelope.setSampleRate(10);
    output.resize(16);
    envelope.start(1);
    envelope.process(absl::MakeSpan(output));
    REQUIRE( output[0] == 0.0_a ); // Trigger delay
    REQUIRE( output[5] == 0.25_a ); // 0.25 at time == 0.5s (5 samples at samplerate 10 + trigger delay)
    REQUIRE( output[10] == 1.0_a ); // 1 at time == 1s (5 samples at samplerate 10 + trigger delay)
    REQUIRE( output[15] == 1.0_a ); // sustaining
}

TEST_CASE("[FlexEG] Detailed numerical envelope test")
{
    sfz::Synth synth;

    synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg1_time1=.5  eg1_level1=.25
        eg1_time2=0.5  eg1_level2=1
        eg1_sustain=2
    )");
    sfz::FlexEnvelope envelope(synth.getResources().getMidiState());
    REQUIRE(synth.getNumRegions() == 1);
    REQUIRE( synth.getRegionView(0)->flexEGs.size() == 1 );
    envelope.configure(&synth.getRegionView(0)->flexEGs[0], synth.getInstrument().curves);
    std::vector<float> output;
    std::vector<float> expected { 0.0f, 0.05f, 0.1f, 0.15f, 0.2f, 0.25f, 0.4f, 0.55f, 0.7f, 0.85f, 1.0f, 1.0f, 1.0f };
    output.resize(expected.size());
    envelope.setSampleRate(10);
    envelope.start(1);
    envelope.process(absl::MakeSpan(output));
    REQUIRE( approxEqual<float>(output, expected) );
}

TEST_CASE("[FlexEG] Coarse numerical envelope test (with release)")
{
    sfz::Synth synth;

    synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg1_time1=.5  eg1_level1=.25
        eg1_time2=0.5  eg1_level2=1
        eg1_sustain=2
    )");
    sfz::FlexEnvelope envelope(synth.getResources().getMidiState());
    REQUIRE(synth.getNumRegions() == 1);
    REQUIRE( synth.getRegionView(0)->flexEGs.size() == 1 );
    envelope.configure(&synth.getRegionView(0)->flexEGs[0], synth.getInstrument().curves);
    std::vector<float> output;
    envelope.setSampleRate(10);
    output.resize(32);
    envelope.start(1);
    envelope.release(15);
    envelope.process(absl::MakeSpan(output));
    REQUIRE( output[0] == 0.0_a ); // Trigger delay
    REQUIRE( output[5] == 0.25_a ); // 0.25 at time == 0.5s (5 samples at samplerate 10 + trigger delay)
    REQUIRE( output[10] == 1.0_a ); // 1 at time == 1s (5 samples at samplerate 10 + trigger delay)
    REQUIRE( output[15] == 1.0_a ); // sustaining
    REQUIRE( output[16] == 0.0_a ); // released
    REQUIRE( output[31] == 0.0_a ); // released
}

TEST_CASE("[FlexEG] Detailed numerical envelope test (with release and release ramp)")
{
    sfz::Synth synth;

    synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg1_time1=.5  eg1_level1=.25
        eg1_time2=0.5  eg1_level2=1
        eg1_time3=0.5  eg1_level3=0
        eg1_sustain=2
    )");
    sfz::FlexEnvelope envelope(synth.getResources().getMidiState());
    REQUIRE(synth.getNumRegions() == 1);
    REQUIRE( synth.getRegionView(0)->flexEGs.size() == 1 );
    envelope.configure(&synth.getRegionView(0)->flexEGs[0], synth.getInstrument().curves);
    std::vector<float> output;
    std::vector<float> expected {
        0.0f,
        0.05f, 0.1f, 0.15f, 0.2f, 0.25f,
        0.4f, 0.55f, 0.7f, 0.85f, 1.0f,
        1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
        0.8f, 0.6f, 0.4f, 0.2f, 0.0f,
        0.0f, 0.0f, 0.0f, 0.0f, 0.0f
    };
    output.resize(expected.size());
    envelope.setSampleRate(10);
    envelope.start(1);
    envelope.release(15);
    envelope.process(absl::MakeSpan(output));
    REQUIRE( approxEqual<float>(output, expected) );
}

TEST_CASE("[FlexEG] Coarse numerical envelope test (with shapes)")
{
    sfz::Synth synth;

    synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg1_time1=.5  eg1_level1=.25 eg1_shape1=2
        eg1_time2=0.5  eg1_level2=1 eg1_shape2=0.5
        eg1_sustain=2
        eg1_time3=0.5  eg1_level3=0 eg1_shape3=4
    )");
    sfz::FlexEnvelope envelope(synth.getResources().getMidiState());
    REQUIRE(synth.getNumRegions() == 1);
    REQUIRE( synth.getRegionView(0)->flexEGs.size() == 1 );
    envelope.configure(&synth.getRegionView(0)->flexEGs[0], synth.getInstrument().curves);
    std::vector<float> output;
    envelope.setSampleRate(10);
    output.resize(32);
    envelope.start(1);
    envelope.release(15);
    envelope.process(absl::MakeSpan(output));
    REQUIRE( output[0] == 0.0_a ); // Trigger delay
    REQUIRE( output[5] == 0.25_a ); // 0.25 at time == 0.5s (5 samples at samplerate 10 + trigger delay)
    REQUIRE( output[10] == 1.0_a ); // 1 at time == 1s (5 samples at samplerate 10 + trigger delay)
    REQUIRE( output[15] == 1.0_a ); // sustaining
    REQUIRE( output[31] == 0.0_a ); // released
}

TEST_CASE("[FlexEG] Detailed numerical envelope test (with shapes)")
{
    sfz::Synth synth;

    synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg1_time1=.5  eg1_level1=.25 eg1_shape1=2
        eg1_time2=0.5  eg1_level2=1 eg1_shape2=0.5
        eg1_time3=0.5  eg1_level3=0 eg1_shape3=4
        eg1_sustain=2
    )");
    sfz::FlexEnvelope envelope(synth.getResources().getMidiState());
    REQUIRE(synth.getNumRegions() == 1);
    REQUIRE( synth.getRegionView(0)->flexEGs.size() == 1 );
    envelope.configure(&synth.getRegionView(0)->flexEGs[0], synth.getInstrument().curves);
    std::vector<float> output;
    std::vector<float> expected {
        0.0f,
        0.002f, 0.016f, 0.054f, 0.128f, 0.25f,
        0.317f, 0.44f, 0.6f, 0.787f, 1.0f,
        1.0f, 1.0f, 1.0f, 1.0f, 1.0f,
        1.0f, 0.99f, 0.922f, 0.672f, 0.0f,
        0.0f, 0.0f, 0.0f, 0.0f, 0.0f
    };
    output.resize(expected.size());
    envelope.setSampleRate(10);
    envelope.start(1);
    envelope.release(15);
    envelope.process(absl::MakeSpan(output));
    REQUIRE( approxEqual<float>(output, expected, 0.01f) );
}

TEST_CASE("[FlexEG] Zero delay transitions")
{
    sfz::Synth synth;

    synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg1_time1=0  eg1_level1=1
        eg1_time2=1  eg1_level2=0
        eg1_time3=1  eg1_level3=.5 eg1_sustain=3
        eg1_time4=1  eg1_level4=1
    )");
    sfz::FlexEnvelope envelope(synth.getResources().getMidiState());
    REQUIRE(synth.getNumRegions() == 1);
    REQUIRE(synth.getRegionView(0)->flexEGs.size() == 1);
    envelope.configure(&synth.getRegionView(0)->flexEGs[0], synth.getInstrument().curves);
    envelope.setSampleRate(10);
    envelope.start(1);

    std::array<float, 2> output;
    envelope.process(absl::MakeSpan(output));
    REQUIRE(output[0] == 0.0f);
    REQUIRE(output[1] == Approx(0.9f).margin(0.01f));
    // Note(jpc): 0.9 is because EG pre-increments the time counter, slope is
    //            1 frame off into the future
}

TEST_CASE("[FlexEG] Early release")
{
    for (int i = 0; i < 3; ++i) {
        sfz::Synth synth;

        synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg1_ampeg=1
        eg1_time1=1.0  eg1_level1=1.0
        eg1_time2=1.0  eg1_level2=1.0 eg1_sustain=2
        eg1_time3=1.0  eg1_level3=0.0
    )");
        sfz::FlexEnvelope envelope(synth.getResources().getMidiState());
        REQUIRE(synth.getNumRegions() == 1);
        REQUIRE(synth.getRegionView(0)->flexEGs.size() == 1);
        envelope.configure(&synth.getRegionView(0)->flexEGs[0], synth.getInstrument().curves);
        envelope.setSampleRate(100);

        envelope.start(0);
        switch (i) {
        case 0:
            // A normal release: up 1s, sustain 1s, down 1s
            envelope.release(200);
            break;
        case 1:
            // A fast release: up 1s, down 1s
            envelope.release(100);
            break;
        case 2:
            // A faster release: up 0.5s, down 0.5s
            envelope.release(50);
            break;
        }

        std::array<float, 400> output;
        envelope.process(absl::MakeSpan(output));

        // Theoretical output at 0.5s interval
        const std::array<float, 7> ref0 {{ 0.0, 0.5, 1.0, 1.0, 1.0, 0.5, 0.0 }};
        const std::array<float, 5> ref1 {{ 0.0, 0.5, 1.0, 0.5, 0.0 }};
        const std::array<float, 3> ref2 {{ 0.0, 0.5, 0.25 }};

        const float m = 0.015f;
        switch (i) {
        case 0:
            REQUIRE(output[  0] == Approx(ref0[0]).margin(m));
            REQUIRE(output[ 50] == Approx(ref0[1]).margin(m));
            REQUIRE(output[100] == Approx(ref0[2]).margin(m));
            REQUIRE(output[150] == Approx(ref0[3]).margin(m));
            REQUIRE(output[200] == Approx(ref0[4]).margin(m));
            REQUIRE(output[250] == Approx(ref0[5]).margin(m));
            REQUIRE(output[300] == Approx(ref0[6]).margin(m));
            break;
        case 1:
            REQUIRE(output[  0] == Approx(ref1[0]).margin(m));
            REQUIRE(output[ 50] == Approx(ref1[1]).margin(m));
            REQUIRE(output[100] == Approx(ref1[2]).margin(m));
            REQUIRE(output[150] == Approx(ref1[3]).margin(m));
            REQUIRE(output[200] == Approx(ref1[4]).margin(m));
            break;
        case 2:
            REQUIRE(output[  0] == Approx(ref2[0]).margin(m));
            REQUIRE(output[ 50] == Approx(ref2[1]).margin(m));
            REQUIRE(output[100] == Approx(ref2[2]).margin(m));
            break;
        }
    }
}

TEST_CASE("[FlexEG] Free-running flex AmpEG (no sustain)")
{
    sfz::Synth synth;

    synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*noise
            key=60
            loop_mode=one_shot
            eg1_ampeg=1
            eg1_time1=0    eg1_level1=1
            eg1_time2=0.03 eg1_level2=0.6
            eg1_time3=0.06 eg1_level3=0.3
            eg1_time4=0.12 eg1_level4=0.1
            eg1_time5=0.3  eg1_level5=0
        <region> sample=*noise
            key=62
            loop_mode=one_shot
            eg1_ampeg=1
            eg1_time1=0    eg1_level1=1
            eg1_time2=0.03 eg1_level2=0.6
            eg1_time3=0.06 eg1_level3=0.3
            eg1_time4=0.12 eg1_level4=0.1
            eg1_time5=0.3  eg1_level5=0 eg1_sustain=5
        <region> sample=*noise
            key=64
            eg1_ampeg=1
            eg1_time1=0    eg1_level1=1
            eg1_time2=0.03 eg1_level2=0.6
            eg1_time3=0.06 eg1_level3=0.3
            eg1_time4=0.12 eg1_level4=0.1
            eg1_time5=0.3  eg1_level5=0 eg1_sustain=5
    )");
    synth.noteOn(0, 60, 0);
    sfz::AudioBuffer<float> buffer { 2, 256 };
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
    for (unsigned i = 0; i < 100; ++i)
        synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );

    synth.noteOn(0, 62, 0);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
    for (unsigned i = 0; i < 100; ++i)
        synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );

    synth.noteOn(0, 64, 0);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
    for (unsigned i = 0; i < 100; ++i)
        synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
    synth.noteOff(0, 64, 0); // the release stage is 0 duration
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
}

TEST_CASE("[FlexEG] Modulation of time and level")
{
    sfz::Synth synth;

    synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*noise
            eg1_time1=0           eg1_level1=1
            eg1_time2=0.7         eg1_level2=0.5
            eg1_time2_oncc1=-0.7  eg1_level2_oncc2=0.5
            eg1_time3=0.3         eg1_level3=0.0
    )");

    REQUIRE( synth.getNumRegions() == 1 );
    const sfz::Region* region = synth.getRegionView(0);
    REQUIRE( region->flexEGs.size() == 1 );
    const sfz::FlexEGDescription& desc = synth.getRegionView(0)->flexEGs[0];
    REQUIRE( desc.points.size() == 4 );

    REQUIRE( desc.points[2].time == Approx(0.7f) );
    REQUIRE( desc.points[2].level == Approx(0.5f) );

    sfz::MidiState state;

    REQUIRE( desc.points[2].getTime(state) == Approx(0.7f) );
    state.ccEvent(0, 1, 0.0f);
    REQUIRE( desc.points[2].getTime(state) == Approx(0.7f) );
    state.ccEvent(0, 1, 0.5f);
    REQUIRE( desc.points[2].getTime(state) == Approx(0.35f) );
    state.ccEvent(0, 1, 1.0f);
    REQUIRE( desc.points[2].getTime(state) == Approx(0.0f) );

    REQUIRE( desc.points[2].getLevel(state) == Approx(0.5f) );
    state.ccEvent(0, 2, 0.0f);
    REQUIRE( desc.points[2].getLevel(state) == Approx(0.5f) );
    state.ccEvent(0, 2, 0.5f);
    REQUIRE( desc.points[2].getLevel(state) == Approx(0.75f) );
    state.ccEvent(0, 2, 1.0f);
    REQUIRE( desc.points[2].getLevel(state) == Approx(1.0f) );
}

TEST_CASE("[FlexEG] Segment curves with egN_curveX")
{
    sfz::Synth synth;

    synth.loadSfzString(testFilesDir(), R"(
        <curve> curve_index=7 v000=0 v063=0 v127=1
        <region> sample=*sine
        eg1_time1=1 eg1_level1=1 eg1_curve1=7
        eg1_time2=1 eg1_level2=0
        eg1_sustain=1
    )");
    REQUIRE(synth.getNumRegions() == 1);
    const auto* region = synth.getRegionView(0);
    REQUIRE( region->flexEGs.size() == 1 );
    const auto& egDescription = region->flexEGs[0];
    REQUIRE( egDescription.points.size() == 3 );
    REQUIRE( egDescription.points[1].curveIndex == 7 );
    REQUIRE( egDescription.points[2].curveIndex == 0 );

    sfz::FlexEnvelope envelope(synth.getResources().getMidiState());
    envelope.configure(&egDescription, synth.getInstrument().curves);
    std::vector<float> output(24);
    envelope.setSampleRate(10);
    envelope.start(1);
    envelope.release(12);
    envelope.process(absl::MakeSpan(output));
    REQUIRE( output[0] == 0.0_a ); // Trigger delay
    // Curve 7 stays low for the first half of the segment, where a linear
    // segment would already be at 0.5
    REQUIRE( output[3] < 0.1f );
    REQUIRE( output[6] < 0.3f );
    REQUIRE( output[11] == 1.0_a ); // sustaining
    // The release segment uses the default linear curve
    REQUIRE( output[17] == Approx(0.5f).margin(0.1f) );
}

TEST_CASE("[FlexEG] Advancing an envelope leaves it where processing it would")
{
    // A modulation which nobody reads moves its envelope on with advance():
    // once read again, the envelope must give what it would have if it had
    // run all along, bit for bit.
    const double sampleRate = 1000.0;
    const size_t blockSize = 64;
    const size_t numBlocks = 40;
    const size_t numSkipped = 13;

    sfz::Synth synth;
    sfz::Resources& resources = synth.getResources();
    REQUIRE(synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg1_time1=0.01 eg1_level1=0.5
        eg1_time2=0.02 eg1_level2=1.0
        eg1_time3=0.03 eg1_level3=0.7 eg1_sustain=3
        eg1_time4=0.04 eg1_level4=0.0
        eg2_time1=0.0 eg2_level1=1.0
        eg2_time2=0.005 eg2_level2=0.2
        eg2_time3=0.1 eg2_level3=0.9 eg2_sustain=2
        eg2_time4=0.05 eg2_level4=0.0
        eg3_time1=0.02 eg3_level1=0.3 eg3_shape1=2
        eg3_time2=0.02 eg3_level2=0.8 eg3_shape2=-1
        eg3_time3=0.02 eg3_level3=0.0
    )"));
    REQUIRE(synth.getNumRegions() == 1);

    const std::vector<sfz::FlexEGDescription>& descs = synth.getRegionView(0)->flexEGs;
    REQUIRE(descs.size() == 3);

    for (size_t e = 0; e < descs.size(); ++e) {
        CAPTURE(e);
        // releaseBlock: -1 is no release, otherwise the skipped block during
        // which the release comes in
        for (int releaseBlock = -1; releaseBlock < 2; ++releaseBlock) {
            CAPTURE(releaseBlock);
            sfz::FlexEnvelope processed(resources.getMidiState());
            sfz::FlexEnvelope advanced(resources.getMidiState());
            for (sfz::FlexEnvelope* eg : { &processed, &advanced }) {
                eg->setSampleRate(sampleRate);
                eg->configure(&descs[e], synth.getInstrument().curves);
                eg->start(0);
            }

            std::vector<float> expected(blockSize), actual(blockSize);
            for (size_t b = 0; b < numBlocks; ++b) {
                CAPTURE(b);
                if (b == static_cast<size_t>(releaseBlock)) {
                    processed.release(blockSize / 2);
                    advanced.release(blockSize / 2);
                }

                processed.process(absl::MakeSpan(expected));
                if (b < numSkipped) {
                    REQUIRE(advanced.advance(blockSize));
                    continue;
                }

                advanced.process(absl::MakeSpan(actual));
                REQUIRE(actual == expected);
            }
        }
    }
}

TEST_CASE("[FlexEG] Advancing an envelope with a trigger delay")
{
    // The initial delay folds into the advance like process() skips it.
    const double sampleRate = 1000.0;
    const size_t blockSize = 64;
    const size_t numBlocks = 20;
    const size_t numSkipped = 7;

    sfz::Synth synth;
    sfz::Resources& resources = synth.getResources();
    REQUIRE(synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg1_time1=0.01 eg1_level1=0.5
        eg1_time2=0.02 eg1_level2=1.0
        eg1_time3=0.03 eg1_level3=0.0
    )"));
    REQUIRE(synth.getNumRegions() == 1);

    const sfz::FlexEGDescription& desc = synth.getRegionView(0)->flexEGs[0];

    sfz::FlexEnvelope processed(resources.getMidiState());
    sfz::FlexEnvelope advanced(resources.getMidiState());
    for (sfz::FlexEnvelope* eg : { &processed, &advanced }) {
        eg->setSampleRate(sampleRate);
        eg->configure(&desc, synth.getInstrument().curves);
        eg->start(blockSize / 2); // trigger delay of half a block
    }

    std::vector<float> expected(blockSize), actual(blockSize);
    for (size_t b = 0; b < numBlocks; ++b) {
        CAPTURE(b);
        processed.process(absl::MakeSpan(expected));
        if (b < numSkipped) {
            REQUIRE(advanced.advance(blockSize));
            continue;
        }

        advanced.process(absl::MakeSpan(actual));
        REQUIRE(actual == expected);
    }
}

TEST_CASE("[FlexEG] Advancing a dynamic envelope declines")
{
    // A dynamic envelope re-reads its parameters from the MIDI state within
    // the block: advance() refuses and the caller processes the cycle.
    const double sampleRate = 1000.0;
    const size_t blockSize = 64;

    sfz::Synth synth;
    sfz::Resources& resources = synth.getResources();
    REQUIRE(synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg1_dynamic=1
        eg1_time1=0.01 eg1_level1=0.5
        eg1_time2=0.02 eg1_level2=1.0
    )"));
    REQUIRE(synth.getNumRegions() == 1);

    const sfz::FlexEGDescription& desc = synth.getRegionView(0)->flexEGs[0];
    REQUIRE(desc.dynamic);

    sfz::FlexEnvelope envelope(resources.getMidiState());
    envelope.setSampleRate(sampleRate);
    envelope.configure(&desc, synth.getInstrument().curves);
    envelope.start(0);

    REQUIRE(!envelope.advance(blockSize));
}

TEST_CASE("[FlexEG] Reports constant blocks")
{
    const double sampleRate = 1000.0;
    const size_t blockSize = 64;

    sfz::Synth synth;
    sfz::Resources& resources = synth.getResources();
    REQUIRE(synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg1_time0=0 eg1_level0=-1
        eg1_time1=0 eg1_level1=0.25 eg1_sustain=1
        eg1_time2=0.1 eg1_level2=0
        eg2_time0=0 eg2_level0=-1
        eg2_time1=0 eg2_level1=0.25 eg2_time1_oncc20=0.2 eg2_sustain=1
        eg2_time2=0.1 eg2_level2=0
    )"));
    REQUIRE(synth.getNumRegions() == 1);
    const std::vector<sfz::FlexEGDescription>& descs = synth.getRegionView(0)->flexEGs;
    REQUIRE(descs.size() == 2);

    std::vector<float> output(blockSize);
    const auto allEqual = [&output](float value) {
        return std::all_of(output.begin(), output.end(), [value](float x) { return x == value; });
    };

    sfz::FlexEnvelope envelope(resources.getMidiState());
    envelope.setSampleRate(sampleRate);

    SECTION("Sustain, release and end")
    {
        envelope.configure(&descs[0], synth.getInstrument().curves);
        envelope.start(0);
        for (int i = 0; i < 4; ++i) {
            REQUIRE(envelope.process(absl::MakeSpan(output)));
            REQUIRE(allEqual(0.25f));
        }

        // The release starts within the block, then takes 100 frames
        envelope.release(blockSize / 2);
        REQUIRE(!envelope.process(absl::MakeSpan(output)));
        REQUIRE(output[blockSize / 2 - 1] == 0.25f);
        REQUIRE(output[blockSize / 2] < 0.25f);
        REQUIRE(!envelope.process(absl::MakeSpan(output)));
        REQUIRE(!envelope.process(absl::MakeSpan(output)));
        REQUIRE(envelope.isFinished());
        REQUIRE(envelope.process(absl::MakeSpan(output)));
        REQUIRE(allEqual(0.0f));
    }

    SECTION("Trigger delay")
    {
        envelope.configure(&descs[0], synth.getInstrument().curves);
        envelope.start(blockSize + blockSize / 2);
        REQUIRE(envelope.process(absl::MakeSpan(output)));
        REQUIRE(allEqual(0.0f));
        REQUIRE(!envelope.process(absl::MakeSpan(output)));
        REQUIRE(output[0] == 0.0f);
        REQUIRE(output[blockSize - 1] == 0.25f);
        REQUIRE(envelope.process(absl::MakeSpan(output)));
        REQUIRE(allEqual(0.25f));
    }

    SECTION("Moving to the sustain")
    {
        // A glide of 200 frames, which ends in the fourth block
        resources.getMidiState().ccEvent(0, 20, 1.0f);
        envelope.configure(&descs[1], synth.getInstrument().curves);
        envelope.start(0);
        for (int i = 0; i < 4; ++i) {
            REQUIRE(!envelope.process(absl::MakeSpan(output)));
            REQUIRE(output.front() < output.back());
        }

        REQUIRE(output.back() == 0.25f);
        REQUIRE(envelope.process(absl::MakeSpan(output)));
        REQUIRE(allEqual(0.25f));
    }
}

TEST_CASE("[FlexEG] A dynamic envelope is constant until a CC moves it")
{
    const size_t blockSize = 1024;

    sfz::Synth synth;
    sfz::MidiState& state = synth.getResources().getMidiState();
    REQUIRE(synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine
        eg1_dynamic=1
        eg1_time1=0 eg1_level1=0.25 eg1_level1_oncc20=0.5 eg1_sustain=1
    )"));
    REQUIRE(synth.getNumRegions() == 1);

    sfz::FlexEnvelope envelope(state);
    envelope.setSampleRate(48000.0);
    envelope.configure(&synth.getRegionView(0)->flexEGs[0], synth.getInstrument().curves);
    envelope.start(0);

    std::vector<float> output(blockSize);
    REQUIRE(envelope.process(absl::MakeSpan(output)));
    REQUIRE(output.front() == 0.25f);
    REQUIRE(output.back() == 0.25f);

    state.ccEvent(blockSize / 2, 20, 1.0f);
    REQUIRE(!envelope.process(absl::MakeSpan(output)));
    REQUIRE(output.front() == 0.25f);
    REQUIRE(output.back() == 0.75f);
}
