// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/Synth.h"
#include "sfizz/SynthConfig.h"
#include "sfizz/Instrument.h"
#include "sfizz/Region.h"
#include "sfizz/Layer.h"
#include "sfizz/SisterVoiceRing.h"
#include "sfizz/SfzHelpers.h"
#include "sfizz/Filesystem.h"
#include "sfizz/utility/NumericId.h"
#include "BitArray.h"
#include "TestHelpers.h"
#include "Catch.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
using namespace Catch::literals;
using namespace sfz::literals;

// Need these for the introspection of Synth
#include "sfizz/Effects.h"

TEST_CASE("[Synth] Play and check active voices")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzFile(testFile("groups_avl.sfz"));

    synth.noteOn(0, 36, 24);
    synth.noteOn(0, 36, 89);
    synth.renderBlock(buffer);
    REQUIRE(synth.getNumActiveVoices() == 2);
    // Render for a while
    for (int i = 0; i < 300; ++i)
        synth.renderBlock(buffer);
    REQUIRE(synth.getNumActiveVoices() == 0);
}

TEST_CASE("[Synth] All sound off")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzFile(testFile("groups_avl.sfz"));
    synth.noteOn(0, 36, 24);
    synth.noteOn(0, 36, 89);
    synth.renderBlock(buffer);
    REQUIRE(synth.getNumActiveVoices() == 2);
    synth.allSoundOff();
    synth.renderBlock(buffer);
    REQUIRE(synth.getNumActiveVoices() == 0);
}

TEST_CASE("[Synth] Change the number of voice while playing")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzFile(testFile("groups_avl.sfz"));

    synth.noteOn(0, 36, 24);
    synth.noteOn(0, 36, 89);
    synth.renderBlock(buffer);
    REQUIRE(synth.getNumActiveVoices() == 2);
    synth.setNumVoices(8);
    synth.renderBlock(buffer);
    REQUIRE(synth.getNumActiveVoices() == 2);
    REQUIRE(synth.getNumVoices() == 8);
}

TEST_CASE("[Synth] Check that the sample per block and sample rate are actually propagated to all voices even on recreation")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(256);
    synth.setSampleRate(96000);
    for (int i = 0; i < synth.getNumVoices(); ++i)
    {
        REQUIRE( synth.getVoiceView(i)->getSamplesPerBlock() == 256 );
        REQUIRE( synth.getVoiceView(i)->getSampleRate() == 96000.0f );
    }
    synth.setNumVoices(8);
    renderOneBlock(synth);
    for (int i = 0; i < synth.getNumVoices(); ++i)
    {
        REQUIRE( synth.getVoiceView(i)->getSamplesPerBlock() == 256 );
        REQUIRE( synth.getVoiceView(i)->getSampleRate() == 96000.0f );
    }
    synth.setSamplesPerBlock(128);
    synth.setSampleRate(48000);
    for (int i = 0; i < synth.getNumVoices(); ++i)
    {
        REQUIRE( synth.getVoiceView(i)->getSamplesPerBlock() == 128 );
        REQUIRE( synth.getVoiceView(i)->getSampleRate() == 48000.0f );
    }
    synth.setNumVoices(100);
    renderOneBlock(synth);
    for (int i = 0; i < synth.getNumVoices(); ++i)
    {
        REQUIRE( synth.getVoiceView(i)->getSamplesPerBlock() == 128 );
        REQUIRE( synth.getVoiceView(i)->getSampleRate() == 48000.0f );
    }
}

TEST_CASE("[Synth] Check that we can change the size of the preload before and after loading")
{
    sfz::Synth synth;
    synth.setPreloadSize(512);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzFile(testFile("groups_avl.sfz"));
    synth.setPreloadSize(1024);

    synth.noteOn(0, 36, 24);
    synth.noteOn(0, 36, 89);
    synth.renderBlock(buffer);
    synth.setPreloadSize(2048);
    synth.renderBlock(buffer);
}

TEST_CASE("[Synth] All notes offs/all sounds off")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.setNumVoices(8);
    synth.loadSfzString(testFile("sound_off.sfz"), R"(
        <region> key=60 sample=*noise
        <region> key=62 sample=*noise
    )");
    synth.noteOn(0, 60, 63);
    synth.noteOn(0, 62, 63);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 2 );
    synth.cc(0, 120, 63);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );

    synth.noteOn(0, 62, 63);
    synth.noteOn(0, 60, 63);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 2 );
    synth.cc(0, 123, 63);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
}

TEST_CASE("[Synth] Reset all controllers")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    const sfz::MidiState& midiState = synth.getResources().getMidiState();
    synth.cc(0, 12, 64);
    synth.renderBlock(buffer);
    REQUIRE(midiState.getCCValue(12) == 64_norm);
    synth.cc(0, 121, 64);
    synth.renderBlock(buffer);
    REQUIRE(midiState.getCCValue(12) == 0_norm);
}

TEST_CASE("[Synth] Releasing before the EG started smoothing (initial delay) kills the voice")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.setNumVoices(1);
    synth.loadSfzString(testFile("delay_release.sfz"), R"(
        <region> ampeg_delay=0.005 ampeg_release=1 sample=*noise
    )");
    synth.noteOn(0, 60, 63);
    synth.noteOff(100, 60, 63);
    synth.renderBlock(buffer);
    REQUIRE( synth.getVoiceView(0)->isFree() );
    synth.noteOn(200, 60, 63);
    synth.noteOff(1000, 60, 63);
    synth.renderBlock(buffer);
    REQUIRE( !synth.getVoiceView(0)->isFree() );
}

TEST_CASE("[Synth] Releasing after the initial and normal mode does not trigger a fast release")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer{ 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.setNumVoices(1);
    synth.loadSfzString(testFile("delay_release.sfz"), R"(
        <region> ampeg_delay=0.005 ampeg_release=1 sample=*noise
    )");
    synth.noteOn(200, 60, 63);
    synth.renderBlock(buffer);
    REQUIRE( !synth.getVoiceView(0)->isFree() );
    synth.noteOff(0, 60, 63);
    synth.renderBlock(buffer);
    REQUIRE( !synth.getVoiceView(0)->isFree() );
}

TEST_CASE("[Synth] Dynamic ampeg_delay still elapses and releases the note")
{
    // With ampeg_dynamic=1 the delay phase must still count down; otherwise the
    // envelope never leaves the delay stage and the note can never release.
    sfz::Synth synth;
    synth.setSampleRate(44100);
    synth.setSamplesPerBlock(256);
    sfz::AudioBuffer<float> buffer(2, 256);
    synth.setNumVoices(1);
    synth.loadSfzString(testFile("ampeg_delay_dynamic.sfz"), R"(
        <region> sample=*sine ampeg_delay=0.5 ampeg_release=0.05 ampeg_dynamic=1
    )");
    synth.noteOn(0, 60, 100);
    for (int i = 0; i < 44100 / 256 + 2; ++i) // hold past the delay
        synth.renderBlock(buffer);
    REQUIRE(synth.getNumActiveVoices() == 1);
    synth.noteOff(0, 60, 0);
    for (int i = 0; i < 2 * 44100 / 256; ++i)
        synth.renderBlock(buffer);
    REQUIRE(synth.getNumActiveVoices() == 0);
}

TEST_CASE("[Synth] Dynamic ampeg_delay self-terminating note does not get stuck")
{
    sfz::Synth synth;
    synth.setSampleRate(44100);
    synth.setSamplesPerBlock(256);
    sfz::AudioBuffer<float> buffer(2, 256);
    synth.setNumVoices(1);
    synth.loadSfzString(testFile("ampeg_delay_dynamic.sfz"), R"(
        <region> sample=*sine ampeg_delay=0.5 ampeg_sustain=0 ampeg_release=0.05 ampeg_dynamic=1
    )");
    synth.noteOn(0, 60, 100);
    for (int i = 0; i < 4 * 44100 / 256; ++i) {
        synth.renderBlock(buffer);
        if (synth.getNumActiveVoices() == 0)
            break;
    }
    REQUIRE(synth.getNumActiveVoices() == 0);
}

TEST_CASE("[Synth] Trigger=release and an envelope properly kills the voice at the end of the envelope")
{
    sfz::Synth synth;
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(480);
    sfz::AudioBuffer<float> buffer(2, 480);
    synth.setNumVoices(1);
    synth.loadSfzString(testFile("envelope_trigger_release.sfz"), R"(
        <group> lovel=0 hivel=127
        <region> sample=*silence
        <region> trigger=release sample=*noise loop_mode=one_shot
                 ampeg_attack=0.02 ampeg_decay=0.02 ampeg_release=0.1 ampeg_sustain=0
    )");
    synth.noteOn(0, 60, 63);
    synth.noteOff(10, 60, 63);
    synth.renderBlock(buffer); // Attack (0.02)
    REQUIRE( !synth.getVoiceView(0)->isFree() );
    synth.renderBlock(buffer);
    synth.renderBlock(buffer); // Decay (0.02)
    synth.renderBlock(buffer);
    synth.renderBlock(buffer); // Release (0.1)
    REQUIRE(synth.getVoiceView(0)->offedOrFree());
    // Release is 0.1s
    for (int i = 0; i < 10; ++i)
        synth.renderBlock(buffer);
    REQUIRE( synth.getVoiceView(0)->isFree() );
}

TEST_CASE("[Synth] Trigger=release_key and an envelope properly kills the voice at the end of the envelope")
{
    sfz::Synth synth;
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(480);
    sfz::AudioBuffer<float> buffer(2, 480);
    synth.setNumVoices(1);
    synth.loadSfzString(testFile("envelope_trigger_release_key.sfz"), R"(
        <group> lovel=0 hivel=127
        <region> trigger=release_key sample=*noise loop_mode=one_shot
                 ampeg_attack=0.02 ampeg_decay=0.02 ampeg_release=0.1 ampeg_sustain=0
    )");
    synth.noteOn(0, 60, 63);
    synth.noteOff(10, 60, 63);
    synth.renderBlock(buffer); // Attack (0.02)
    REQUIRE( !synth.getVoiceView(0)->isFree() );
    synth.renderBlock(buffer);
    synth.renderBlock(buffer); // Decay (0.02)
    synth.renderBlock(buffer);
    synth.renderBlock(buffer); // Release (0.1)
    REQUIRE(synth.getVoiceView(0)->released());
    // Release is 0.1s
    for (int i = 0; i < 10; ++i)
        synth.renderBlock(buffer);
    REQUIRE( synth.getVoiceView(0)->isFree() );
}

TEST_CASE("[Synth] loopmode=one_shot and an envelope properly kills the voice at the end of the envelope")
{
    sfz::Synth synth;
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(480);
    sfz::AudioBuffer<float> buffer(2, 480);
    synth.setNumVoices(1);
    synth.loadSfzString(testFile("envelope_one_shot.sfz"), R"(
        <group> lovel=0 hivel=127
        <region> sample=*noise loop_mode=one_shot
                 ampeg_attack=0.02 ampeg_decay=0.02 ampeg_release=0.1 ampeg_sustain=0
    )");
    synth.noteOn(0, 60, 63);
    synth.noteOff(0, 60, 63);
    synth.renderBlock(buffer); // Attack (0.02)
    REQUIRE( !synth.getVoiceView(0)->isFree() );
    synth.renderBlock(buffer);
    synth.renderBlock(buffer); // Decay (0.02)
    synth.renderBlock(buffer);
    synth.renderBlock(buffer); // Release (0.1)
    REQUIRE(synth.getVoiceView(0)->released());
    // Release is 0.1s
    for (int i = 0; i < 10; ++i)
        synth.renderBlock(buffer);
    REQUIRE( synth.getVoiceView(0)->isFree() );
}

TEST_CASE("[Synth] Number of effect buses and resetting behavior")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.loadSfzString(testFile("Effects/base.sfz"), R"(
        <region> lokey=0 hikey=127 sample=*sine
    )");
    REQUIRE( synth.getEffectBusView(0) != nullptr); // We have a main bus
    // Check that we can render blocks
    for (int i = 0; i < 100; ++i)
        synth.renderBlock(buffer);

    synth.loadSfzString(testFile("Effects/bitcrusher_2.sfz"), R"(
        <region> lokey=0 hikey=127 sample=*sine effect1=100
        <effect> directtomain=50 fx1tomain=50 type=lofi bus=fx1 bitred=90 decim=10
    )");
    REQUIRE( synth.getEffectBusView(0) != nullptr); // We have a main bus
    REQUIRE( synth.getEffectBusView(1) != nullptr); // and an FX bus
    // Check that we can render blocks
    for (int i = 0; i < 100; ++i)
        synth.renderBlock(buffer);

    synth.loadSfzString(testFile("Effects/base.sfz"), R"(
        <region> lokey=0 hikey=127 sample=*sine
    )");
    REQUIRE( synth.getEffectBusView(0) != nullptr); // We have a main bus
    REQUIRE( synth.getEffectBusView(1) == nullptr); // and no FX bus
    // Check that we can render blocks
    for (int i = 0; i < 100; ++i)
        synth.renderBlock(buffer);

    synth.loadSfzString(testFile("Effects/bitcrusher_3.sfz"), R"(
        <region> lokey=0 hikey=127 sample=*sine effect1=100
        <effect> directtomain=50 fx3tomain=50 type=lofi bus=fx3 bitred=90 decim=10
    )");
    REQUIRE( synth.getEffectBusView(0) != nullptr); // We have a main bus
    REQUIRE( synth.getEffectBusView(1) == nullptr); // empty/uninitialized fx bus
    REQUIRE( synth.getEffectBusView(2) == nullptr); // empty/uninitialized fx bus
    REQUIRE( synth.getEffectBusView(3) != nullptr); // and an FX bus (because we built up to fx3)
    REQUIRE( synth.getEffectBusView(3)->numEffects() == 1);
    // Check that we can render blocks
    for (int i = 0; i < 100; ++i)
        synth.renderBlock(buffer);
}

TEST_CASE("[Synth] No effect in the main bus")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("Effects/base.sfz"), R"(
        <region> lokey=0 hikey=127 sample=*sine
    )");
    auto bus = synth.getEffectBusView(0);
    REQUIRE( bus != nullptr); // We have a main bus
    REQUIRE( bus->numEffects() == 0 );
    REQUIRE( bus->gainToMain() == 1 );
    REQUIRE( bus->gainToMix() == 0 );
}

TEST_CASE("[Synth] One effect")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("Effects/bitcrusher_1.sfz"), R"(
        <region> lokey=0 hikey=127 sample=*sine
        <effect> type=lofi bitred=90 decim=10
    )");
    auto bus = synth.getEffectBusView(0);
    REQUIRE( bus != nullptr); // We have a main bus
    REQUIRE( bus->numEffects() == 1 );
    REQUIRE( bus->gainToMain() == 1 );
    REQUIRE( bus->gainToMix() == 0 );
}

TEST_CASE("[Synth] Effect on a second bus")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("Effects/bitcrusher_2.sfz"), R"(
        <region> lokey=0 hikey=127 sample=*sine effect1=100
        <effect> directtomain=50 fx1tomain=50 type=lofi bus=fx1 bitred=90 decim=10
    )");
    auto bus = synth.getEffectBusView(0);
    REQUIRE( bus != nullptr); // We have a main bus
    REQUIRE( bus->numEffects() == 0 );
    REQUIRE( bus->gainToMain() == 0.5 );
    REQUIRE( bus->gainToMix() == 0 );
    bus = synth.getEffectBusView(1);
    REQUIRE( bus != nullptr);
    REQUIRE( bus->numEffects() == 1 );
    REQUIRE( bus->gainToMain() == 0.5 );
    REQUIRE( bus->gainToMix() == 0 );
}


TEST_CASE("[Synth] Effect on a third bus")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("Effects/bitcrusher_3.sfz"), R"(
        <region> lokey=0 hikey=127 sample=*sine effect1=100
        <effect> directtomain=50 fx3tomain=50 type=lofi bus=fx3 bitred=90 decim=10
    )");
    auto bus = synth.getEffectBusView(0);
    REQUIRE( bus != nullptr); // We have a main bus
    REQUIRE( bus->numEffects() == 0 );
    REQUIRE( bus->gainToMain() == 0.5 );
    REQUIRE( bus->gainToMix() == 0 );
    bus = synth.getEffectBusView(3);
    REQUIRE( bus != nullptr);
    REQUIRE( bus->numEffects() == 1 );
    REQUIRE( bus->gainToMain() == 0.5 );
    REQUIRE( bus->gainToMix() == 0 );
}

TEST_CASE("[Synth] Gain to mix")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("Effects/to_mix.sfz"), R"(
        <region> lokey=0 hikey=127 sample=*sine effect1=100
        <effect> fx1tomix=50 bus=fx1 type=lofi bitred=90 decim=10
    )");
    auto bus = synth.getEffectBusView(0);
    REQUIRE( bus != nullptr); // We have a main bus
    REQUIRE( bus->numEffects() == 0 );
    REQUIRE( bus->gainToMain() == 1 );
    REQUIRE( bus->gainToMix() == 0 );
    bus = synth.getEffectBusView(1);
    REQUIRE( bus != nullptr);
    REQUIRE( bus->numEffects() == 1 );
    REQUIRE( bus->gainToMain() == 0 );
    REQUIRE( bus->gainToMix() == 0.5 );
}

TEST_CASE("[Synth] Effect with two outputs")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("Effects/bitcrusher_2.sfz"), R"(
        <region> lokey=0 hikey=127 sample=*sine effect1=100
        <region> lokey=0 hikey=127 sample=*sine effect1=100 output=1
        <effect> directtomain=50 fx1tomain=50 type=lofi bus=fx1 bitred=90 decim=10
    )");
    auto bus = synth.getEffectBusView(0);
    REQUIRE( bus != nullptr);
    REQUIRE( bus->numEffects() == 0 );
    REQUIRE( bus->gainToMain() == 0.5 );
    REQUIRE( bus->gainToMix() == 0 );
    bus = synth.getEffectBusView(1);
    REQUIRE( bus != nullptr);
    REQUIRE( bus->numEffects() == 1 );
    REQUIRE( bus->gainToMain() == 0.5 );
    REQUIRE( bus->gainToMix() == 0 );
    bus = synth.getEffectBusView(0, 1);
    REQUIRE( bus != nullptr);
    REQUIRE( bus->numEffects() == 0 );
    REQUIRE( bus->gainToMain() == 1 );
    REQUIRE( bus->gainToMix() == 0 );
    bus = synth.getEffectBusView(1, 1);
    REQUIRE( bus == nullptr);
}

TEST_CASE("[Synth] Effect on the second output, with two outputs")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("Effects/bitcrusher_2.sfz"), R"(
        <region> lokey=0 hikey=127 sample=*sine effect1=100
        <region> lokey=0 hikey=127 sample=*sine effect1=100 output=1
        <effect> directtomain=50 fx1tomain=50 type=lofi bus=fx1 bitred=90 decim=10 output=1
    )");
    auto bus = synth.getEffectBusView(0);
    REQUIRE( bus != nullptr);
    REQUIRE( bus->numEffects() == 0 );
    REQUIRE( bus->gainToMain() == 1 );
    REQUIRE( bus->gainToMix() == 0 );
    bus = synth.getEffectBusView(1);
    REQUIRE( bus == nullptr);
    bus = synth.getEffectBusView(0, 1);
    REQUIRE( bus != nullptr);
    REQUIRE( bus->numEffects() == 0 );
    REQUIRE( bus->gainToMain() == 0.5 );
    REQUIRE( bus->gainToMix() == 0 );
    bus = synth.getEffectBusView(1, 1);
    REQUIRE( bus != nullptr);
    REQUIRE( bus->numEffects() == 1 );
    REQUIRE( bus->gainToMain() == 0.5 );
    REQUIRE( bus->gainToMix() == 0 );
}

TEST_CASE("[Synth] Basic curves")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("curves.sfz"), R"(
        <region> sample=*sine
        <curve>curve_index=18 v000=0 v095=0.5 v127=1
        <curve>curve_index=17 v000=0 v095=0.5 v100=1
    )");
    // The curves belong to the loaded instrument
    const sfz::CurveSet& curves = synth.getInstrument().curves;
    REQUIRE( synth.getNumCurves() == 19 );
    REQUIRE( curves.getCurve(18).evalCC7(127) == 1.0f );
    REQUIRE( curves.getCurve(18).evalCC7(95) == 0.5f );
    REQUIRE( curves.getCurve(17).evalCC7(100) == 1.0f );
    REQUIRE( curves.getCurve(17).evalCC7(95) == 0.5f );
    // Default linear
    REQUIRE( curves.getCurve(16).evalCC7(63) == Approx(63_norm) );
}

TEST_CASE("[Synth] Velocity points")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("velocity_endpoints.sfz"), R"(
        <region> amp_velcurve_064=1 sample=*sine
        <region> amp_velcurve_064=1 amp_veltrack=-100 sample=*sine
    )");
    REQUIRE( !synth.getRegionView(0)->velocityPoints.empty());
    REQUIRE( synth.getRegionView(0)->velocityPoints[0].first == 64 );
    REQUIRE( synth.getRegionView(0)->velocityPoints[0].second == 1.0_a );
    REQUIRE( !synth.getRegionView(1)->velocityPoints.empty());
    REQUIRE( synth.getRegionView(1)->velocityPoints[0].first == 64 );
    REQUIRE( synth.getRegionView(1)->velocityPoints[0].second == 1.0_a );
}

TEST_CASE("[Synth] Region by identifier")
{
    sfz::Synth synth;
    synth.loadSfzString("regionByIdentifier.sfz", R"(
        <region>sample=*sine
        <region>sample=*sine
        <region>sample=doesNotExist.wav
        <region>sample=*sine
        <region>sample=doesNotExist.wav
        <region>sample=*sine
    )");

    // The regions without their sample keep their number
    REQUIRE(synth.getNumRegions() == 6);
    for (int i = 0; i < 6; ++i) {
        REQUIRE(synth.getRegionView(i) != nullptr);
        REQUIRE(synth.getRegionView(i) == synth.getRegionById(NumericId<sfz::Region>{i}));
        REQUIRE(synth.getLayerView(i)->getIndex() == i);
        REQUIRE(synth.getRegionView(i)->disabled() == (i == 2 || i == 4));
    }
    REQUIRE(nullptr == synth.getRegionById(NumericId<sfz::Region>{6}));
    REQUIRE(nullptr == synth.getRegionById(NumericId<sfz::Region>{}));
}

TEST_CASE("[Synth] Regions without their sample are not in the slots of the keys and keyswitches")
{
    sfz::Synth synth;
    REQUIRE(synth.loadSfzString(testFile("missing_samples.sfz"), R"(
        <region> key=60 sample=*sine sw_last=24
        <region> lokey=70 hikey=127 sample=*sine sw_lolast=26 sw_hilast=27
        <region> key=60 sample=*sine sw_last=30 sw_lolast=26 sw_hilast=27
        <region> key=61 sample=doesNotExist.wav sw_last=25
        <region> key=62 sample=doesNotExist.wav sw_lolast=28 sw_hilast=29
    )"));

    std::vector<int> slots;
    sfz::Client client(&slots);
    client.setReceiveCallback([](void* data, int, const char*, const char*, const sfizz_arg_t* args) {
        BitArray<128> bits;
        REQUIRE(args[0].b->size == bits.byte_size());
        std::memcpy(bits.data(), args[0].b->data, bits.byte_size());
        for (int key = 0; key < 128; ++key) {
            if (bits.test(key))
                static_cast<std::vector<int>*>(data)->push_back(key);
        }
    });

    std::vector<int> expected { 60 };
    for (int key = 70; key < 128; ++key)
        expected.push_back(key);

    synth.dispatchMessage(client, 0, "/key/slots", "", nullptr);
    REQUIRE(slots == expected);
    slots.clear();
    synth.dispatchMessage(client, 0, "/sw/last/slots", "", nullptr);
    REQUIRE(slots == std::vector<int> { 24, 26, 27 });
}

TEST_CASE("[Synth] Regions without their sample keep their number and never play")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    std::vector<std::string> messageList;
    sfz::Client client(&messageList);
    client.setReceiveCallback(&simpleMessageReceiver);

    REQUIRE(synth.loadSfzString(testFile("missing_samples.sfz"), R"(
        <region> key=60 sample=*sine
        <region> key=60 sample=doesNotExist.wav on_locc20=1 on_hicc20=127 tune_oncc21=100 output=3 eq1_gain=3
        <region> key=60
        <region> key=60 sample=doesNotExist.wav oscillator=on
        <region> key=62 sample=*saw eq1_gain=3
    )"));
    REQUIRE(synth.getNumRegions() == 5);
    REQUIRE(synth.getInstrument().numOutputs == 1);
    REQUIRE_FALSE(synth.getInstrument().usedCCs.test(20));
    REQUIRE_FALSE(synth.getInstrument().usedCCs.test(21));

    synth.noteOn(0, 60, 100);
    synth.cc(0, 20, 64);
    synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "*sine" });

    // The messages reach the regions of the file, and changing a region without
    // its sample does not make it play
    sfizz_arg_t args[2];
    args[0].f = 6.0f;
    synth.dispatchMessage(client, 0, "/region4/eq0/gain", "f", args);
    synth.dispatchMessage(client, 0, "/region1/eq0/gain", "f", args);
    args[0].i = 62;
    args[1].i = 62;
    synth.dispatchMessage(client, 0, "/region1/key_range", "ii", args);
    synth.dispatchMessage(client, 0, "/region4/sample", "", nullptr);
    synth.dispatchMessage(client, 0, "/region4/eq0/gain", "", nullptr);
    synth.dispatchMessage(client, 0, "/region4/enabled", "", nullptr);
    synth.dispatchMessage(client, 0, "/region1/eq0/gain", "", nullptr);
    synth.dispatchMessage(client, 0, "/region1/eq0/frequency", "", nullptr);
    synth.dispatchMessage(client, 0, "/region1/key_range", "", nullptr);
    synth.dispatchMessage(client, 0, "/region1/enabled", "", nullptr);
    REQUIRE(messageList == std::vector<std::string> {
        "/region4/sample,s : { *saw }",
        "/region4/eq0/gain,f : { 6 }",
        "/region4/enabled,T : {  }",
        "/region1/eq0/gain,f : { 6 }",
        "/region1/eq0/frequency,f : { 50 }",
        "/region1/key_range,ii : { 60, 60 }",
        "/region1/enabled,F : {  }",
    });

    synth.allSoundOff();
    synth.noteOn(0, 62, 100);
    synth.renderBlock(buffer);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "*saw" });
}

TEST_CASE("[Synth] sample quality")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.loadSfzString(testFile("sampleQuality.sfz"), R"(
        <region> sample=kick.wav key=60
        <region> sample=kick.wav key=61 sample_quality=5
    )");

    // default sample quality
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    REQUIRE(synth.getNumActiveVoices() == 1);
    REQUIRE(synth.getVoiceView(0)->getCurrentSampleQuality() == sfz::Default::sampleQuality);
    synth.allSoundOff();

    // default sample quality, freewheeling
    synth.enableFreeWheeling();
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    REQUIRE(synth.getNumActiveVoices() == 1);
    REQUIRE(synth.getVoiceView(0)->getCurrentSampleQuality() == sfz::Default::freewheelingSampleQuality);
    synth.allSoundOff();
    synth.disableFreeWheeling();

    // user-defined sample quality
    synth.setSampleQuality(sfz::Synth::ProcessLive, 3);
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    REQUIRE(synth.getNumActiveVoices() == 1);
    REQUIRE(synth.getVoiceView(0)->getCurrentSampleQuality() == 3);
    synth.allSoundOff();

    // user-defined sample quality, freewheeling
    synth.enableFreeWheeling();
    synth.setSampleQuality(sfz::Synth::ProcessFreewheeling, 8);
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    REQUIRE(synth.getNumActiveVoices() == 1);
    REQUIRE(synth.getVoiceView(0)->getCurrentSampleQuality() == 8);
    synth.allSoundOff();
    synth.disableFreeWheeling();

    // region sample quality
    synth.noteOn(0, 61, 100);
    synth.renderBlock(buffer);
    REQUIRE(synth.getNumActiveVoices() == 1);
    REQUIRE(synth.getVoiceView(0)->getCurrentSampleQuality() == 5);
    synth.allSoundOff();

    // region sample quality, freewheeling
    synth.enableFreeWheeling();
    synth.noteOn(0, 61, 100);
    synth.renderBlock(buffer);
    REQUIRE(synth.getNumActiveVoices() == 1);
    REQUIRE(synth.getVoiceView(0)->getCurrentSampleQuality() == 5);
    synth.allSoundOff();
    synth.disableFreeWheeling();
}


TEST_CASE("[Synth] Sister voices")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("sister_voices.sfz"), R"(
        <region> key=61 sample=*sine
        <region> key=62 sample=*sine
        <region> key=62 sample=*sine
        <region> key=63 sample=*saw
        <region> key=63 sample=*saw
        <region> key=63 sample=*saw
    )");
    synth.noteOn(0, 61, 85);
    synth.renderBlock(buffer);
    REQUIRE( sfz::SisterVoiceRing::countSisterVoices(synth.getVoiceView(0)) == 1 );
    REQUIRE( synth.getVoiceView(0)->getNextSisterVoice() == synth.getVoiceView(0) );
    REQUIRE( synth.getVoiceView(0)->getPreviousSisterVoice() == synth.getVoiceView(0) );
    synth.noteOn(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 3 );
    REQUIRE( sfz::SisterVoiceRing::countSisterVoices(synth.getVoiceView(1)) == 2 );
    REQUIRE( synth.getVoiceView(1)->getNextSisterVoice() == synth.getVoiceView(2) );
    REQUIRE( synth.getVoiceView(1)->getPreviousSisterVoice() == synth.getVoiceView(2) );
    REQUIRE( sfz::SisterVoiceRing::countSisterVoices(synth.getVoiceView(2)) == 2 );
    REQUIRE( synth.getVoiceView(2)->getNextSisterVoice() == synth.getVoiceView(1) );
    REQUIRE( synth.getVoiceView(2)->getPreviousSisterVoice() == synth.getVoiceView(1) );
    synth.noteOn(0, 63, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 6 );
    REQUIRE( sfz::SisterVoiceRing::countSisterVoices(synth.getVoiceView(3)) == 3 );
    REQUIRE( synth.getVoiceView(3)->getNextSisterVoice() == synth.getVoiceView(4) );
    REQUIRE( synth.getVoiceView(3)->getPreviousSisterVoice() == synth.getVoiceView(5) );
    REQUIRE( sfz::SisterVoiceRing::countSisterVoices(synth.getVoiceView(4)) == 3 );
    REQUIRE( synth.getVoiceView(4)->getNextSisterVoice() == synth.getVoiceView(5) );
    REQUIRE( synth.getVoiceView(4)->getPreviousSisterVoice() == synth.getVoiceView(3) );
    REQUIRE( sfz::SisterVoiceRing::countSisterVoices(synth.getVoiceView(5)) == 3 );
    REQUIRE( synth.getVoiceView(5)->getNextSisterVoice() == synth.getVoiceView(3) );
    REQUIRE( synth.getVoiceView(5)->getPreviousSisterVoice() == synth.getVoiceView(4) );
}

TEST_CASE("[Synth] Apply function on sisters")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("sister_voices.sfz"), R"(
        <region> key=63 sample=*saw
        <region> key=63 sample=*saw
        <region> key=63 sample=*saw
    )");
    synth.noteOn(0, 63, 85);
    synth.renderBlock(buffer);
    REQUIRE( sfz::SisterVoiceRing::countSisterVoices(synth.getVoiceView(0)) == 3 );
    float start = 1.0f;
    sfz::SisterVoiceRing::applyToRing(synth.getVoiceView(0), [&](const sfz::Voice* v) {
        start += static_cast<float>(v->getTriggerEvent().number);
    });
    REQUIRE( start == 1.0f + 3.0f * 63.0f );
}

TEST_CASE("[Synth] Sisters and off-by")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("sister_voices.sfz"), R"(
        <region> key=62 sample=*sine
        <group> group=1 off_by=2 <region> key=62 sample=*sine
        <group> group=2 <region> key=63 sample=*saw
    )");
    synth.noteOn(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( sfz::SisterVoiceRing::countSisterVoices(synth.getVoiceView(0)) == 2 );
    REQUIRE( synth.getNumActiveVoices() == 2 );
    synth.noteOn(0, 63, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 3 );
    for (unsigned i = 0; i < 100; ++i)
        synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 2 );
    REQUIRE( sfz::SisterVoiceRing::countSisterVoices(synth.getVoiceView(0)) == 1 );
}

TEST_CASE("[Synth] Release (basic behavior with sample)")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(4096);
    sfz::AudioBuffer<float> buffer { 2, 4096 };
    synth.loadSfzString(testFile("release_key_sample.sfz"), R"(
        <region> key=62 sample=*sine
        <region> key=62 sample=closedhat.wav trigger=release_key
    )");
    synth.noteOn(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*sine" } );
    synth.noteOff(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "closedhat.wav" } );
}

TEST_CASE("[Synth] Release key (basic behavior with sample)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("release_key_sample.sfz"), R"(
        <region> key=62 sample=closedhat.wav trigger=release_key
    )");
    synth.noteOn(0, 62, 85);
    synth.noteOff(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "closedhat.wav" } );
}

TEST_CASE("[Synth] Release key (pedal)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("release_key_pedal.sfz"), R"(
        <region> key=62 sample=*sine trigger=release_key
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 64, 127);
    synth.noteOff(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 1 );
}

TEST_CASE("[Synth] Release")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("release.sfz"), R"(
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 64, 127);
    synth.noteOff(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
    synth.cc(0, 64, 0);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 2 );
}

TEST_CASE("[Synth] Release (pedal was already down)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("release.sfz"), R"(
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
    )");
    synth.cc(0, 64, 127);
    synth.noteOn(0, 62, 85);
    synth.noteOff(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
    synth.cc(0, 64, 0);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 2 );
}

TEST_CASE("[Synth] Release samples don't play unless there is another playing region that matches")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("release.sfz"), R"(
        <region> key=62 sample=*sine trigger=release
    )");
    synth.noteOn(0, 62, 85);
    synth.noteOff(0, 62, 0);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.cc(0, 64, 127);
    synth.noteOn(0, 62, 85);
    synth.noteOff(0, 62, 0);
    synth.cc(0, 64, 0);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
}

TEST_CASE("[Synth] Release key (Different sustain CC)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("release.sfz"), R"(
        <global> sustain_cc=54
        <region> key=62 sample=*sine trigger=release_key
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 54, 127);
    synth.noteOff(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
}

TEST_CASE("[Synth] Release (Different sustain CC)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("release.sfz"), R"(
        <global> sustain_cc=54
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 54, 127);
    synth.noteOff(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
    synth.cc(0, 54, 0);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 2 );
}

TEST_CASE("[Synth] Release (don't check sustain)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("release.sfz"), R"(
        <global>sustain_cc=54 sustain_sw=off
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 54, 127);
    synth.noteOff(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*sine" } );
}

TEST_CASE("[Synth] Release key (Different sostenuto CC)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("release.sfz"), R"(
        <global> sostenuto_cc=54
        <region> key=62 sample=*sine trigger=release_key
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 54, 127);
    synth.noteOff(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
}

TEST_CASE("[Synth] Release (don't check sostenuto)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("release.sfz"), R"(
        <global> sostenuto_cc=54 sostenuto_sw=off
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 54, 127);
    synth.noteOff(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*sine" } );
}

TEST_CASE("[Synth] Release (Different sostenuto CC)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("release.sfz"), R"(
        <global> sostenuto_cc=54
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
        <region> key=64 sample=*silence
        <region> key=64 sample=*sine trigger=release
    )");
    SECTION("One note with sostenuto")
    {
        synth.noteOn(0, 62, 85);
        synth.cc(1, 54, 127);
        synth.noteOff(2, 62, 85);
        synth.renderBlock(buffer);
        REQUIRE( synth.getNumActiveVoices() == 1 );
        synth.cc(3, 54, 0);
        synth.renderBlock(buffer);
        REQUIRE( synth.getNumActiveVoices() == 2 );
    }
    SECTION("Two notes, only one with sostenuto")
    {
        synth.noteOn(0, 62, 85);
        synth.cc(1, 54, 127);
        synth.noteOn(2, 64, 85);
        synth.noteOff(3, 62, 85);
        synth.noteOff(3, 64, 85);
        synth.renderBlock(buffer);
        REQUIRE( synth.getNumActiveVoices() == 3 );
        synth.cc(4, 54, 0);
        synth.renderBlock(buffer);
        REQUIRE( synth.getNumActiveVoices() == 4 );
    }
}

TEST_CASE("[Synth] Release (sustain + sostenuto)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("release.sfz"), R"(
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
        <region> key=64 sample=*silence
        <region> key=64 sample=*sine trigger=release
    )");
    SECTION("Sustain up first")
    {
        synth.noteOn(0, 62, 85);
        synth.cc(1, 66, 127);
        synth.cc(1, 64, 127);
        synth.noteOff(2, 62, 85);
        synth.renderBlock(buffer);
        REQUIRE( synth.getNumActiveVoices() == 1 );
        synth.cc(3, 64, 0);
        synth.renderBlock(buffer);
        REQUIRE( synth.getNumActiveVoices() == 1 );
        synth.cc(4, 66, 0);
        synth.renderBlock(buffer);
        REQUIRE( synth.getNumActiveVoices() == 2 );
    }
    SECTION("Sostenuto up first")
    {
        synth.noteOn(0, 62, 85);
        synth.cc(1, 66, 127);
        synth.cc(1, 64, 127);
        synth.noteOff(2, 62, 85);
        synth.renderBlock(buffer);
        REQUIRE( synth.getNumActiveVoices() == 1 );
        synth.cc(3, 66, 0);
        synth.renderBlock(buffer);
        REQUIRE( synth.getNumActiveVoices() == 1 );
        synth.cc(4, 64, 0);
        synth.renderBlock(buffer);
        REQUIRE( synth.getNumActiveVoices() == 2 );
    }
}

TEST_CASE("[Synth] One shot regions with sustain + sostenuto")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("one_shot_sustain.sfz"), R"(
        <region> key=60 sample=kick.wav loop_mode=one_shot
    )");
    SECTION("Sustain")
    {
        synth.noteOn(0, 60, 85);
        synth.cc(1, 64, 127);
        synth.noteOff(2, 60, 85);
        synth.renderBlock(buffer);
        REQUIRE( numPlayingVoices(synth) == 1 );
        synth.cc(1, 64, 0);
        synth.renderBlock(buffer);
        REQUIRE( numPlayingVoices(synth) == 1 );
    }
    SECTION("Sostenuto")
    {
        synth.noteOn(0, 60, 85);
        synth.cc(1, 66, 127);
        synth.noteOff(2, 60, 85);
        synth.renderBlock(buffer);
        REQUIRE( numPlayingVoices(synth) == 1 );
        synth.cc(1, 66, 0);
        synth.renderBlock(buffer);
        REQUIRE( numPlayingVoices(synth) == 1 );
    }
    SECTION("Sostenuto up first")
    {
        synth.noteOn(0, 60, 85);
        synth.cc(1, 66, 127);
        synth.cc(1, 64, 127);
        synth.noteOff(2, 60, 85);
        synth.renderBlock(buffer);
        REQUIRE( numPlayingVoices(synth) == 1 );
        synth.cc(3, 66, 0);
        synth.renderBlock(buffer);
        REQUIRE( numPlayingVoices(synth) == 1 );
        synth.cc(4, 64, 0);
        synth.renderBlock(buffer);
        REQUIRE( numPlayingVoices(synth) == 1 );
    }
}

TEST_CASE("[Synth] Sustain threshold default")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("release.sfz"), R"(
        <region> key=62 sample=*sine trigger=release
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 64, 1);
    synth.noteOff(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
}

TEST_CASE("[Synth] Sustain threshold")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("release.sfz"), R"(
        <global> sustain_lo=63
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 64, 1);
    synth.noteOff(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*sine" } );
    synth.noteOn(0, 62, 85);
    synth.noteOff(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*sine", "*sine" } );
    synth.noteOn(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*sine", "*sine", "*silence" } );
    synth.cc(0, 64, 64);
    synth.noteOff(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> {"*sine", "*sine",  "*silence" } );
}

TEST_CASE("[Synth] Sustain")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("sostenuto.sfz"), R"(
        <region> sample=*sine
    )");

    SECTION("1 note")
    {
        synth.noteOn(0, 62, 85);
        synth.renderBlock(buffer);
        REQUIRE( numPlayingVoices(synth) == 1 );
        synth.cc(1, 64, 1);
        synth.noteOff(2, 62, 85);
        synth.renderBlock(buffer);
        REQUIRE( numPlayingVoices(synth) == 1 );
        synth.cc(3, 64, 0);
        synth.renderBlock(buffer);
        REQUIRE( numPlayingVoices(synth) == 0 );
    }

    SECTION("2 notes")
    {
        synth.noteOn(0, 62, 85);
        synth.noteOn(0, 64, 85);
        synth.cc(1, 64, 1);
        synth.noteOff(2, 62, 85);
        synth.noteOff(2, 64, 85);
        synth.renderBlock(buffer);
        REQUIRE( numPlayingVoices(synth) == 2 );
        synth.cc(3, 64, 0);
        synth.renderBlock(buffer);
        REQUIRE( numPlayingVoices(synth) == 0 );
    }

    SECTION("1 note after the pedal is depressed")
    {
        synth.cc(0, 64, 1);
        synth.noteOn(1, 62, 85);
        synth.noteOff(2, 62, 85);
        synth.renderBlock(buffer);
        REQUIRE( numPlayingVoices(synth) == 1 );
        synth.cc(3, 64, 0);
        synth.renderBlock(buffer);
        REQUIRE( numPlayingVoices(synth) == 0 );
    }

    SECTION("2 notes, 1 after the pedal is depressed")
    {
        synth.noteOn(0, 62, 85);
        synth.cc(1, 64, 1);
        synth.noteOn(2, 64, 85);
        synth.noteOff(3, 62, 85);
        synth.noteOff(3, 64, 85);
        synth.renderBlock(buffer);
        REQUIRE( numPlayingVoices(synth) == 2 );
        synth.cc(4, 64, 0);
        synth.renderBlock(buffer);
        REQUIRE( numPlayingVoices(synth) == 0 );
    }
}

TEST_CASE("[Synth] Sostenuto")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("sostenuto.sfz"), R"(
        <region> sample=*sine
    )");

    SECTION("1 note")
    {
        synth.noteOn(0, 62, 85);
        synth.cc(1, 66, 1);
        synth.noteOff(2, 62, 85);
        synth.renderBlock(buffer);
        REQUIRE( numPlayingVoices(synth) == 1 );
        synth.cc(3, 66, 0);
        synth.renderBlock(buffer);
        REQUIRE( numPlayingVoices(synth) == 0 );
    }

    SECTION("2 notes")
    {
        synth.noteOn(0, 62, 85);
        synth.noteOn(0, 64, 85);
        synth.cc(1, 66, 1);
        synth.noteOff(2, 62, 85);
        synth.noteOff(2, 64, 85);
        synth.renderBlock(buffer);
        REQUIRE( numPlayingVoices(synth) == 2 );
        synth.cc(3, 66, 0);
        synth.renderBlock(buffer);
        REQUIRE( numPlayingVoices(synth) == 0 );
    }

    SECTION("1 note but after the pedal is depressed")
    {
        synth.cc(0, 66, 1);
        synth.noteOn(1, 62, 85);
        synth.noteOff(2, 62, 85);
        synth.renderBlock(buffer);
        REQUIRE( numPlayingVoices(synth) == 0 );
    }

    SECTION("2 notes, 1 after the pedal is depressed")
    {
        synth.noteOn(0, 62, 85);
        synth.cc(1, 66, 1);
        synth.noteOn(2, 64, 85);
        synth.noteOff(3, 62, 85);
        synth.noteOff(3, 64, 85);
        synth.renderBlock(buffer);
        REQUIRE( numPlayingVoices(synth) == 1 );
        REQUIRE( getActiveVoices(synth)[0]->getTriggerEvent().number == 62 );
    }
}

TEST_CASE("[Synth] Release (Multiple notes, release_key ignores the pedal)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("release.sfz"), R"(
        <region> lokey=62 hikey=64 sample=*sine trigger=release_key
    )");
    synth.noteOn(0, 62, 85);
    synth.noteOn(0, 63, 78);
    synth.noteOn(0, 64, 34);
    synth.cc(0, 64, 127);
    synth.noteOff(0, 64, 0);
    synth.noteOff(0, 63, 2);
    synth.noteOff(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( activeVelocities(synth) == std::vector<float> { 34_norm, 78_norm, 85_norm} );
}

TEST_CASE("[Synth] Release (Multiple notes, release, cleared the delayed voices after)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("release.sfz"), R"(
        <region> lokey=62 hikey=64 sample=*silence
        <region> lokey=62 hikey=64 sample=*sine trigger=release
            loopmode=one_shot ampeg_attack=0.02 ampeg_release=0.1
    )");
    synth.noteOn(0, 62, 85);
    synth.noteOn(0, 63, 78);
    synth.noteOn(0, 64, 34);
    synth.cc(0, 64, 127);
    synth.noteOff(0, 64, 0);
    synth.noteOff(0, 63, 2);
    synth.noteOff(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 3 );
    synth.cc(0, 64, 0);
    synth.renderBlock(buffer);
    auto velocities = activeVelocities(synth);
    absl::c_sort(velocities);
    REQUIRE( velocities == std::vector<float> { 34_norm, 34_norm, 78_norm, 78_norm, 85_norm, 85_norm } );
    REQUIRE( synth.getLayerView(1)->delayedSustainReleases_.empty() );
}

TEST_CASE("[Synth] Release (Multiple notes after pedal is down, release, cleared the delayed voices after)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("release.sfz"), R"(
        <region> lokey=62 hikey=64 sample=*silence
        <region> lokey=62 hikey=64 sample=*sine trigger=release
            loopmode=one_shot ampeg_attack=0.02 ampeg_release=0.1
    )");
    synth.cc(0, 64, 127);
    synth.noteOn(1, 62, 85);
    synth.noteOn(1, 63, 78);
    synth.noteOn(1, 64, 34);
    synth.noteOff(2, 64, 0);
    synth.noteOff(2, 63, 2);
    synth.noteOff(2, 62, 3);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 3 );
    synth.cc(3, 64, 0);
    synth.renderBlock(buffer);
    auto velocities = activeVelocities(synth);
    absl::c_sort(velocities);
    REQUIRE( velocities == std::vector<float> { 34_norm, 34_norm, 78_norm, 78_norm, 85_norm, 85_norm } );
    REQUIRE( synth.getLayerView(1)->delayedSustainReleases_.empty() );
}

TEST_CASE("[Synth] Release (Multiple note ons during pedal down)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("release.sfz"), R"(
        <region> lokey=62 hikey=64 sample=*silence
        <region> lokey=62 hikey=64 sample=*sine trigger=release
            loopmode=one_shot ampeg_attack=0.02 ampeg_release=0.1
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 64, 127);
    synth.noteOff(0, 62, 0);
    synth.noteOn(0, 62, 78);
    synth.noteOff(0, 62, 2);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 2 );
    synth.cc(0, 64, 0);
    synth.renderBlock(buffer);
    auto velocities = activeVelocities(synth);
    absl::c_sort(velocities);
    REQUIRE( velocities == std::vector<float> { 78_norm, 78_norm, 85_norm, 85_norm } );
    REQUIRE( synth.getLayerView(1)->delayedSustainReleases_.empty() );
}

TEST_CASE("[Synth] No release sample after the main sample stopped sounding by default")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(4096);
    sfz::AudioBuffer<float> buffer { 2, 4096 };

    synth.loadSfzString(testFile("release.sfz"), R"(
        <region> lokey=62 hikey=64 sample=closedhat.wav loop_mode=one_shot
        <region> lokey=62 hikey=64 sample=*sine trigger=release
            loopmode=one_shot ampeg_attack=0.02 ampeg_release=0.1
    )");
    synth.noteOn(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
    for (unsigned i = 0; i < 100; ++i) {
        synth.renderBlock(buffer);
    }
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.noteOff(0, 62, 0);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );

    synth.noteOn(0, 62, 85);
    synth.cc(0, 64, 127);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
    for (unsigned i = 0; i < 100; ++i) {
        synth.renderBlock(buffer);
    }
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.noteOff(0, 62, 0);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.cc(0, 64, 0);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );

    REQUIRE( synth.getLayerView(1)->delayedSustainReleases_.empty() );
}

TEST_CASE("[Synth] If rt_dead is active the release sample can sound after the attack sample died")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(4096);
    sfz::AudioBuffer<float> buffer { 2, 4096 };

    synth.loadSfzString(testFile("release.sfz"), R"(
        <region> lokey=62 hikey=64 sample=closedhat.wav loop_mode=one_shot
        <region> lokey=62 hikey=64 sample=*sine trigger=release
            loopmode=one_shot ampeg_attack=0.02 ampeg_release=0.1
    )");
    synth.noteOn(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
    for (unsigned i = 0; i < 100; ++i) {
        synth.renderBlock(buffer);
    }
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.noteOff(0, 62, 0);
    REQUIRE( synth.getNumActiveVoices() == 0 );

    synth.noteOn(0, 62, 85);
    synth.cc(0, 64, 127);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
    for (unsigned i = 0; i < 100; ++i) {
        synth.renderBlock(buffer);
    }
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.noteOff(0, 62, 0);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.cc(0, 64, 0);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );

    REQUIRE( synth.getLayerView(1)->delayedSustainReleases_.empty() );
}

TEST_CASE("[Synth] sw_default works at a global level")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFilesDir(), R"(
        <global> sw_default=36 sw_lokey=36 sw_hikey=39
        <region> sw_last=36 key=62 sample=*sine
        <region> sw_last=37 key=63 sample=*sine
    )");
    synth.noteOn(0, 63, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.noteOn(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
}

TEST_CASE("[Synth] sw_default works at a master level")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFilesDir(), R"(
        <master> sw_default=36 sw_lokey=36 sw_hikey=39
        <region> sw_last=36 key=62 sample=*sine
        <region> sw_last=37 key=63 sample=*sine
    )");
    synth.noteOn(0, 63, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.noteOn(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
}

TEST_CASE("[Synth] sw_default works at a group level")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFilesDir(), R"(
        <group> sw_default=36 sw_lokey=36 sw_hikey=39
        <region> sw_last=36 key=62 sample=*sine
        <region> sw_last=37 key=63 sample=*sine
    )");
    synth.noteOn(0, 63, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.noteOn(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
}

TEST_CASE("[Synth] Used CCs")
{
    sfz::Synth synth;
    REQUIRE( !synth.getUsedCCs().any() );
    synth.loadSfzString(testFilesDir(), R"(
        <global> amplitude_cc1=100
        <group> volume_oncc2=5
        <region> locc4=64 hicc67=32 pan_cc5=200 sample=*sine
        <region> width_cc98=200 sample=*sine
        <region> position_cc42=200 pitch_oncc56=200 sample=*sine
        <region> start_locc44=120 hikey=-1 sample=*sine
    )");
    auto usedCCs = synth.getUsedCCs();
    REQUIRE( usedCCs.test(1) );
    REQUIRE( usedCCs.test(2) );
    REQUIRE( !usedCCs.test(3) );
    REQUIRE( usedCCs.test(4) );
    REQUIRE( usedCCs.test(5) );
    REQUIRE( !usedCCs.test(6) );
    REQUIRE( usedCCs.test(42) );
    REQUIRE( usedCCs.test(44) );
    REQUIRE( usedCCs.test(56) );
    REQUIRE( usedCCs.test(67) );
    REQUIRE( usedCCs.test(98) );
    REQUIRE( !usedCCs.test(127) );
}

TEST_CASE("[Synth] Used CCs EGs")
{
    sfz::Synth synth;
    REQUIRE( !synth.getUsedCCs().any() );
    synth.loadSfzString(testFilesDir(), R"(
        <region>
            ampeg_attack_oncc1=1
            ampeg_sustain_oncc2=2
            ampeg_start_oncc3=3
            ampeg_hold_oncc4=4
            ampeg_decay_oncc5=5
            ampeg_delay_oncc6=6
            ampeg_release_oncc7=7
            sample=*sine
        <region>
            pitcheg_attack_oncc11=11
            pitcheg_sustain_oncc12=12
            pitcheg_start_oncc13=13
            pitcheg_hold_oncc14=14
            pitcheg_decay_oncc15=15
            pitcheg_delay_oncc16=16
            pitcheg_release_oncc17=17
            sample=*sine
        <region>
            fileg_attack_oncc21=21
            fileg_sustain_oncc22=22
            fileg_start_oncc23=23
            fileg_hold_oncc24=24
            fileg_decay_oncc25=25
            fileg_delay_oncc26=26
            fileg_release_oncc27=27
            sample=*sine
    )");
    auto usedCCs = synth.getUsedCCs();
    REQUIRE( usedCCs.test(1) );
    REQUIRE( usedCCs.test(2) );
    REQUIRE( usedCCs.test(3) );
    REQUIRE( usedCCs.test(4) );
    REQUIRE( usedCCs.test(5) );
    REQUIRE( usedCCs.test(6) );
    REQUIRE( usedCCs.test(7) );
    // FIXME: enable when supported
    // REQUIRE( !usedCCs.test(8) );
    // REQUIRE( usedCCs.test(11) );
    // REQUIRE( usedCCs.test(12) );
    // REQUIRE( usedCCs.test(13) );
    // REQUIRE( usedCCs.test(14) );
    // REQUIRE( usedCCs.test(15) );
    // REQUIRE( usedCCs.test(16) );
    // REQUIRE( usedCCs.test(17) );
    // REQUIRE( !usedCCs.test(18) );
    // REQUIRE( usedCCs.test(21) );
    // REQUIRE( usedCCs.test(22) );
    // REQUIRE( usedCCs.test(23) );
    // REQUIRE( usedCCs.test(24) );
    // REQUIRE( usedCCs.test(25) );
    // REQUIRE( usedCCs.test(26) );
    // REQUIRE( usedCCs.test(27) );
    // REQUIRE( !usedCCs.test(28) );
}

TEST_CASE("[Synth] Activate also on the sustain CC")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFilesDir(), R"(
        <region> locc64=64 key=53 sample=*sine
    )");
    synth.noteOn(0, 53, 127);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.cc(1, 64, 127);
    synth.noteOn(2, 53, 127);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
}

TEST_CASE("[Synth] Trigger also on the sustain CC")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFilesDir(), R"(
        <region> on_locc64=64 sample=*sine
    )");
    synth.cc(0, 64, 127);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
}

TEST_CASE("[Synth] locc/hicc on the key extended CC 133")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFilesDir(), R"(
        <region> locc133=60 hicc133=127 sample=*sine
    )");
    synth.noteOn(0, 30, 100);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.noteOff(0, 30, 0);
    synth.renderBlock(buffer);
    synth.noteOn(0, 90, 100);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
}

TEST_CASE("[Synth] locc/hicc on the velocity extended CC 131")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFilesDir(), R"(
        <region> locc131=64 hicc131=127 sample=*sine
    )");
    synth.noteOn(0, 60, 32);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.noteOff(0, 60, 0);
    synth.renderBlock(buffer);
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
}

TEST_CASE("[Synth] locc/hicc on both key and velocity extended CCs")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFilesDir(), R"(
        <region> locc133=0 hicc133=59 locc131=64 hicc131=127 sample=*sine
        <region> locc133=60 hicc133=127 locc131=0 hicc131=63 sample=*sine
    )");
    synth.noteOn(0, 30, 100);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
    synth.noteOff(0, 30, 0);
    for (int i = 0; i < 10; ++i)
        synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.noteOn(0, 90, 100);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.noteOff(0, 90, 0);
    for (int i = 0; i < 10; ++i)
        synth.renderBlock(buffer);
    synth.noteOn(0, 90, 32);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
}

TEST_CASE("[Synth] locc/hicc on the note gate extended CC 134")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFilesDir(), R"(
        <region> locc134=127 hicc134=127 sample=*sine
    )");
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.noteOn(0, 62, 100);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
    synth.noteOff(0, 60, 0);
    synth.noteOff(0, 62, 0);
    for (int i = 0; i < 10; ++i)
        synth.renderBlock(buffer);
    synth.noteOn(0, 64, 100);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
}

TEST_CASE("[Synth] locc/hicc on the alternate extended CC 137")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFilesDir(), R"(
        <region> locc137=127 hicc137=127 sample=*sine
    )");
    // Alternate starts at 1, so the first note-on matches
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
    synth.noteOff(0, 60, 0);
    for (int i = 0; i < 10; ++i)
        synth.renderBlock(buffer);
    // Second note-on toggles alternate to 0, region does not match
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.noteOff(0, 60, 0);
    for (int i = 0; i < 10; ++i)
        synth.renderBlock(buffer);
    // Third note-on toggles alternate back to 1, region matches again
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
}

TEST_CASE("[Synth] locc/hicc on the unipolar random extended CC 135 accepts any note")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFilesDir(), R"(
        <region> locc135=0 hicc135=127 sample=*sine
    )");
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
}

TEST_CASE("[Synth] extended CC conditions combine with regular CC conditions")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFilesDir(), R"(
        <region> locc4=64 hicc4=127 locc133=60 hicc133=127 sample=*sine
    )");
    synth.noteOn(0, 90, 100);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.cc(0, 4, 127);
    synth.noteOn(0, 90, 100);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
    synth.noteOff(0, 90, 0);
    for (int i = 0; i < 10; ++i)
        synth.renderBlock(buffer);
    synth.cc(0, 4, 0);
    synth.noteOn(0, 90, 100);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
}

TEST_CASE("[Synth] end=-1 voices are immediately killed after triggering but they kill other voices")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.loadSfzString(testFilesDir(), R"(
        <region> key=60 end=-1 sample=*sine
        <region> key=61 end=-1 sample=*silence
        <region> key=62 sample=*sine off_by=2
        <region> key=63 end=-1 sample=*saw group=2
    )");
    synth.noteOn(0, 60, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.noteOn(0, 61, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.noteOn(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
    REQUIRE( numPlayingVoices(synth) == 1 );
    synth.noteOn(1, 63, 85);
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 0 );
}

TEST_CASE("[Synth] end=0 voices are immediately killed after triggering but they kill other voices")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.loadSfzString(testFilesDir(), R"(
        <region> key=60 end=0 sample=*sine
        <region> key=61 end=0 sample=*silence
        <region> key=62 sample=*sine off_by=2
        <region> key=63 end=0 sample=*saw group=2
    )");
    synth.noteOn(0, 60, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.noteOn(0, 61, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.noteOn(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
    REQUIRE( numPlayingVoices(synth) == 1 );
    synth.noteOn(1, 63, 85);
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 0 );
}

TEST_CASE("[Synth] ampeg_sustain = 0 puts the ampeg envelope in free-running mode, which kills the voice almost instantly in most cases")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.loadSfzString(testFilesDir(), R"(
        <region> key=60 sample=*sine ampeg_sustain=0
        <region> key=61 sample=*sine ampeg_sustain=0 ampeg_attack=0.1 ampeg_decay=0.1
    )");

    synth.noteOn(0, 60, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
    synth.noteOn(0, 61, 85);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
    // Render a bit; this does not kill the voice
    for (unsigned i = 0; i < 5; ++i)
        synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1 );
    // Render about half a second
    for (unsigned i = 0; i < 100; ++i)
        synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0 );
}

TEST_CASE("[Synth] Off by standard")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.loadSfzString(testFilesDir(), R"(
        <region> group=1 off_by=2 sample=*saw transpose=12 key=60
        <region> group=2 off_by=1 sample=*triangle key=62
    )");
    synth.noteOn(0, 60, 85);
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 1 );
    synth.noteOn(10, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 1 );
    auto playingVoices = getPlayingVoices(synth);
    REQUIRE( playingVoices.front()->getRegion()->keyRange.containsWithEnd(62) );
    synth.noteOn(10, 60, 85);
    synth.renderBlock(buffer);
    playingVoices = getPlayingVoices(synth);
    REQUIRE( playingVoices.front()->getRegion()->keyRange.containsWithEnd(60) );
}

TEST_CASE("[Synth] Off by negative groups")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.loadSfzString(testFilesDir(), R"(
        <region> group=-1 off_by=-2 sample=*saw transpose=12 key=60
        <region> group=-2 off_by=-1 sample=*triangle key=62
    )");
    synth.noteOn(0, 60, 85);
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 1 );
    synth.noteOn(10, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 1 );
    auto playingVoices = getPlayingVoices(synth);
    REQUIRE( playingVoices.front()->getRegion()->keyRange.containsWithEnd(62) );
    synth.noteOn(10, 60, 85);
    synth.renderBlock(buffer);
    playingVoices = getPlayingVoices(synth);
    REQUIRE( playingVoices.front()->getRegion()->keyRange.containsWithEnd(60) );
}

TEST_CASE("[Synth] Off by same group")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.loadSfzString(testFilesDir(), R"(
        <region> group=1 off_by=1 sample=*saw transpose=12 key=60
        <region> group=1 off_by=1 sample=*triangle key=62
    )");
    synth.noteOn(0, 60, 85);
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 1 );
    synth.noteOn(10, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 1 );
    auto playingVoices = getPlayingVoices(synth);
    REQUIRE( playingVoices.front()->getRegion()->keyRange.containsWithEnd(62) );
    synth.noteOn(10, 60, 85);
    synth.renderBlock(buffer);
    playingVoices = getPlayingVoices(synth);
    REQUIRE( playingVoices.front()->getRegion()->keyRange.containsWithEnd(60) );
}

TEST_CASE("[Synth] Off by alone and repeated")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.loadSfzString(testFilesDir(), R"(
        <region> group=1 off_by=1 sample=*sine key=60
    )");
    synth.noteOn(0, 60, 85);
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 1 );
    synth.noteOn(0, 60, 85);
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 1 );
    synth.noteOn(0, 60, 85);
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 1 );
}

TEST_CASE("[Synth] Off by alone and repeated with hint_self_choke=cakewalk")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.loadSfzString(testFilesDir(), R"(
        <control> hint_self_choke=cakewalk
        <region> group=1 off_by=1 sample=*sine key=60
    )");
    synth.noteOn(0, 60, 85);
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 1 );
    synth.noteOn(0, 60, 85);
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 2 );
    synth.noteOn(0, 60, 85);
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 3 );
}

TEST_CASE("[Synth] Off by with staccato notes")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.loadSfzString(testFilesDir(), R"(
        <region> group=1 off_by=1 sample=*sine ampeg_release=2
    )");
    synth.noteOn(0, 60, 85);
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 1 );
    synth.noteOff(0, 60, 85);
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 0 );
    REQUIRE( numActiveVoices(synth) == 1 );
    synth.noteOn(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( numActiveVoices(synth) == 1 );
}


TEST_CASE("[Synth] Off by same note and group")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.loadSfzString(testFilesDir(), R"(
        <region> group=1 off_by=1 sample=*saw transpose=12 key=60
        <region> group=1 off_by=1 sample=*triangle key=60
    )");
    synth.noteOn(0, 60, 85);
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 1 );
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*triangle" } );
}

TEST_CASE("[Synth] Off by same note and group with hint_self_choke=cakewalk")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.loadSfzString(testFilesDir(), R"(
        <control> hint_self_choke=cakewalk
        <region> group=1 off_by=1 sample=*saw transpose=12 key=60
        <region> group=1 off_by=1 sample=*triangle key=60
    )");
    synth.noteOn(0, 60, 85);
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 2 );
}


TEST_CASE("[Synth] Off by with CC switches")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.loadSfzString(testFilesDir(), R"(
        <group> ampeg_decay=5 ampeg_sustain=0 ampeg_release=5 key=60
        <region> sample=*saw transpose=12   group=1   off_by=2 hicc4=63
        <region> sample=*triangle           group=2   off_by=1 locc4=64
    )");
    synth.noteOn(0, 60, 85);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*saw" });
    synth.cc(0, 4, 127);
    synth.noteOn(0, 60, 85);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*triangle" });
    synth.cc(0, 4, 0);
    synth.noteOn(0, 60, 85);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*saw" });
}

TEST_CASE("[Synth] Off by a CC event")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.loadSfzString(testFilesDir(), R"(
        <region> group=1 off_by=2 sample=*saw
        <region> group=2 hikey=-1 on_locc67=127 on_hicc67=127 sample=*sine
    )");
    synth.noteOn(0, 60, 85);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*saw" });
    synth.cc(10, 67, 127);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*sine" });
}

TEST_CASE("[Synth] CC triggered off by a CC event")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.loadSfzString(testFilesDir(), R"(
        <region> group=1 off_by=2 sample=*saw hikey=-1 on_locc64=126 on_hicc64=127
        <region> group=2 sample=*triangle hikey=-1 on_locc64=0 on_hicc64=1
    )");
    synth.cc(0, 64, 127);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*saw" });
    synth.cc(0, 64, 0);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*triangle" });
}

TEST_CASE("[Synth] Off by a note-off event")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.loadSfzString(testFilesDir(), R"(
        <region> key=60 group=1 off_by=2 sample=*saw
        <region> key=62 sample=*sine
        <region> key=62 trigger=release group=2 sample=*silence
    )");
    synth.noteOn(0, 60, 85);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*saw" });
    synth.noteOn(0, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*saw", "*sine" });
    synth.noteOff(10, 62, 85);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*silence" });
}

TEST_CASE("[Synth] Initial values of CC")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.loadSfzString(testFile("init_cc.sfz"), R"(
        <region> sample=*sine
    )");

    REQUIRE(synth.getHdcc(111) == 0.0f);
    REQUIRE(synth.getDefaultHdcc(111) == 0.0f);
    REQUIRE(synth.getHdcc(7) == Approx(100.0f / 127)); // default volume
    REQUIRE(synth.getDefaultHdcc(7) == Approx(100.0f / 127));
    REQUIRE(synth.getHdcc(10) == 0.5f); // default pan
    REQUIRE(synth.getDefaultHdcc(10) == 0.5f);
    REQUIRE(synth.getHdcc(11) == 1.0f); // default expression
    REQUIRE(synth.getDefaultHdcc(11) == 1.0f);

    synth.hdcc(0, 10, 0.7f);
    synth.renderBlock(buffer);
    REQUIRE(synth.getHdcc(10) == 0.7f);
    REQUIRE(synth.getDefaultHdcc(10) == 0.5f);

    synth.loadSfzString(testFile("init_cc_new_file.sfz"), R"(
        <control> set_hdcc111=0.1234 set_cc112=77
        <region> sample=*sine
    )");
    synth.renderBlock(buffer);

    REQUIRE(synth.getHdcc(111) == Approx(0.1234f));
    REQUIRE(synth.getDefaultHdcc(111) == Approx(0.1234f));
    REQUIRE(synth.getHdcc(112) == Approx(77.0f / 127));
    REQUIRE(synth.getDefaultHdcc(112) == Approx(77.0f / 127));
}

TEST_CASE("[Synth] CC7 and CC10 start at 0 once the file mentions them")
{
    sfz::Synth synth;
    const auto load = [&synth](const char* name, const std::string& sfz) {
        INFO(sfz);
        REQUIRE(synth.loadSfzString(testFile(name), sfz));
        renderOneBlock(synth);
    };
    const auto requireCCs = [&synth](float cc7, float cc10) {
        REQUIRE(synth.getDefaultHdcc(7) == Approx(cc7));
        REQUIRE(synth.getHdcc(7) == Approx(cc7));
        REQUIRE(synth.getDefaultHdcc(10) == Approx(cc10));
        REQUIRE(synth.getHdcc(10) == Approx(cc10));
    };
    const std::string plain = "<region> sample=*sine";
    const std::string mapped = "<region> sample=*sine amplitude_oncc7=100 pan_oncc10=100";

    SECTION("Default values")
    {
        load("plain.sfz", plain);
        requireCCs(100_norm, 0.5f);
        load("mapped.sfz", mapped);
        requireCCs(0.0f, 0.0f);
        load("set.sfz", "<control> set_cc7=32 set_hdcc10=0.25 " + mapped);
        requireCCs(32_norm, 0.25f);
        // The last file must not mute this one
        load("plain.sfz", plain);
        requireCCs(100_norm, 0.5f);
    }

    SECTION("CC conditions")
    {
        load("condition.sfz", "<region> sample=*sine locc7=1 hicc7=127 <region> sample=*saw locc7=0 hicc7=0");
        synth.noteOn(0, 60, 100);
        REQUIRE(playingSamples(synth) == std::vector<std::string> { "*saw" });
    }

    SECTION("The values from the host only stay for the same file")
    {
        load("mapped.sfz", mapped);
        synth.hdcc(0, 7, 0.0f);
        synth.automateHdcc(0, 10, 0.125f);
        load("mapped.sfz", mapped);
        REQUIRE(synth.getHdcc(7) == 0.0f);
        REQUIRE(synth.getHdcc(10) == 0.125f);
        // The CC7 of the other file must not mute this one
        load("plain.sfz", plain);
        requireCCs(100_norm, 0.5f);
        synth.hdcc(0, 7, 0.75f);
        load("mapped.sfz", mapped);
        requireCCs(0.0f, 0.0f);
    }

    SECTION("Legacy levels")
    {
        // The host may only set them after the load, and then load the file again
        load("label.sfz", "<control> label_cc7=Volume label_cc10=Pan <region> sample=*sine");
        requireCCs(0.0f, 0.0f);
        synth.setLegacyLevels(true);
        load("label.sfz", "<control> label_cc7=Volume label_cc10=Pan <region> sample=*sine");
        requireCCs(100_norm, 0.5f);
        load("mapped.sfz", mapped);
        requireCCs(100_norm, 0.5f);
    }
}

TEST_CASE("[Synth] Levels with CC7")
{
    const auto peak = [](const std::string& sfz, int cc7 = -1) {
        INFO(sfz);
        sfz::Synth synth;
        REQUIRE(synth.loadSfzString(testFile("cc7_levels.sfz"), sfz));
        if (cc7 >= 0)
            synth.cc(0, 7, cc7);
        renderLeftChannel(synth, 24000); // CC7 is smoothed
        synth.noteOn(0, 69, 127);
        const std::vector<float> output = renderLeftChannel(synth, 24000);
        return *std::max_element(output.begin(), output.end());
    };
    const auto curve = [](int cc7) { return (cc7 / 127.0f) * (cc7 / 127.0f); };

    const std::string region = "<region> sample=*sine key=69 ";
    const float full = peak(region, 127);
    REQUIRE(full > 0.1f);

    // Volume
    REQUIRE(peak(region) == Approx(full * curve(100)).epsilon(0.01));
    REQUIRE(peak(region, 32) == Approx(full * curve(32)).epsilon(0.01));
    REQUIRE(peak(region, 0) == Approx(0.0f).margin(1e-6));

    // Mentioned without any mapping
    for (int cc7 : { -1, 0, 32, 127 }) {
        REQUIRE(peak("<control> set_cc7=0 " + region, cc7) == Approx(full).epsilon(0.01));
        REQUIRE(peak("<control> set_cc7=100 " + region, cc7) == Approx(full).epsilon(0.01));
        REQUIRE(peak("<control> label_cc7=Foo " + region, cc7) == Approx(full).epsilon(0.01));
    }

    // Mapped
    REQUIRE(peak(region + "amplitude_oncc7=100") == Approx(0.0f).margin(1e-6));
    REQUIRE(peak(region + "amplitude_oncc7=100", 32) == Approx(full * 32 / 127.0f).epsilon(0.01));
    REQUIRE(peak("<control> set_cc7=100 " + region + "amplitude_oncc7=100") == Approx(full * 100 / 127.0f).epsilon(0.01));
    REQUIRE(peak(region + "volume_oncc7=-12") == Approx(full).epsilon(0.01));
}

TEST_CASE("[Synth] Default ampeg_release")
{
    sfz::Synth synth;

    synth.loadSfzString(testFile("default_release.sfz"), R"(
        <region> sample=*sine
    )");

    REQUIRE(synth.getRegionView(0)->amplitudeEG.release == 0.03f);
}

TEST_CASE("[Synth] Send CC vs. Automate CC")
{
    {
        sfz::Synth synth;
        sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

        synth.loadSfzString(testFile("send_cc.sfz"), R"(
            <region> sample=*sine
        )");

        synth.noteOn(0, 60, 100);
        synth.hdcc(1, 120, 0.0f);

        synth.renderBlock(buffer);
        REQUIRE(synth.getNumActiveVoices() == 0);
   }

    {
        sfz::Synth synth;
        sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

        synth.loadSfzString(testFile("automate_cc.sfz"), R"(
            <region> sample=*sine
        )");

        synth.noteOn(0, 60, 100);
        synth.automateHdcc(1, 120, 0.0f);

        synth.renderBlock(buffer);
        REQUIRE(synth.getNumActiveVoices() == 1);
   }
}

TEST_CASE("[Keyswitches] Trigger from aftertouch extended CC")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("aftertouch_trigger.sfz"), R"(
        <region> start_locc129=100 start_hicc129=127 sample=*saw
    )");
    synth.renderBlock(buffer);
    REQUIRE(synth.getNumActiveVoices() == 0);
    synth.channelAftertouch(0, 90);
    synth.renderBlock(buffer);
    REQUIRE(synth.getNumActiveVoices() == 0);
    synth.channelAftertouch(0, 110);
    synth.renderBlock(buffer);
    REQUIRE(synth.getNumActiveVoices() == 1);
    synth.channelAftertouch(0, 120);
    synth.renderBlock(buffer);
    REQUIRE(synth.getNumActiveVoices() == 2);
}

TEST_CASE("[Synth] Short empty files are turned into *silence")
{
    sfz::Synth synth;
    std::vector<std::string> messageList;
    sfz::Client client(&messageList);
    client.setReceiveCallback(&simpleMessageReceiver);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("aftertouch_trigger.sfz"), R"(
        <region> sample=silence.wav
    )");
    synth.dispatchMessage(client, 0, "/region0/sample", "", nullptr);
    std::vector<std::string> expected {
        "/region0/sample,s : { *silence }",
    };
    REQUIRE(messageList == expected);
}

TEST_CASE("[Synth] Sustain cancels release (Flex EG)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <control> hint_sustain_cancels_release=1
        <region> sample=*sine
            eg01_ampeg=1 eg01_sustain=2
            eg01_time1=0 eg01_level1=0.00
            eg01_time2=0.06 eg01_level2=0.92
            eg01_time3=1.00 eg01_level3=0.00 eg01_shape3=-3
    )");
    synth.noteOn(0, 60, 63 );
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*sine" } );
    synth.noteOff(0, 60, 0 );
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { } );
    synth.renderBlock(buffer);
    synth.renderBlock(buffer);
    synth.cc(0, 64, 127);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*sine" } );
}

TEST_CASE("[Synth] Sustain cancels release (Flex EG) is off by default")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <region> sample=*sine
            eg01_ampeg=1 eg01_sustain=2
            eg01_time1=0 eg01_level1=0.00
            eg01_time2=0.06 eg01_level2=0.92
            eg01_time3=1.00 eg01_level3=0.00 eg01_shape3=-3
    )");
    synth.noteOn(0, 60, 63 );
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*sine" } );
    synth.noteOff(0, 60, 0 );
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { } );
    synth.renderBlock(buffer);
    synth.renderBlock(buffer);
    synth.cc(0, 64, 127);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { } );
}

TEST_CASE("[Synth] Sustain cancels release")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <control> hint_sustain_cancels_release=1
        <region> sample=*sine ampeg_release=10
    )");
    synth.noteOn(0, 60, 63 );
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*sine" } );
    synth.noteOff(0, 60, 0 );
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { } );
    synth.renderBlock(buffer);
    synth.renderBlock(buffer);
    synth.cc(0, 64, 127);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*sine" } );
}

TEST_CASE("[Synth] Sustain cancels release is off by default")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <region> sample=*sine ampeg_release=10
    )");
    synth.noteOn(0, 60, 63 );
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*sine" } );
    synth.noteOff(0, 60, 0 );
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { } );
    synth.renderBlock(buffer);
    synth.renderBlock(buffer);
    synth.cc(0, 64, 127);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { } );
}

TEST_CASE("[Synth] Resets all controllers to default values")
{
    sfz::Synth synth;
    std::vector<std::string> messageList;
    sfz::Client client(&messageList);
    client.setReceiveCallback(&simpleMessageReceiver);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("default_cc.sfz"), R"(
        <control> set_cc56=64
        <region> sample=*sine
    )");
    synth.renderBlock(buffer);
    REQUIRE( synth.getHdcc(56) == 64_norm );
    REQUIRE( synth.getHdcc(78) == 0.0f );
    synth.cc(0, 56, 10);
    synth.cc(0, 78, 100);
    synth.renderBlock(buffer);
    REQUIRE( synth.getHdcc(56) == 10_norm );
    REQUIRE( synth.getHdcc(78) == 100_norm );
    synth.cc(0, 121, 127);
    synth.cc(0, 121, 0);
    synth.renderBlock(buffer);
    REQUIRE( synth.getHdcc(56) == 64_norm );
    REQUIRE( synth.getHdcc(78) == 0.0f );
}

TEST_CASE("[Synth] Sequences also work on cc triggers")
{
    sfz::Synth synth;
    std::vector<std::string> messageList;
    sfz::Client client(&messageList);
    client.setReceiveCallback(&simpleMessageReceiver);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("sequence_cc_triggers.sfz"), R"(
        <global> seq_length=3
        <region> sample=*sine hikey=-1 start_locc61=0 start_hicc61=64 seq_position=1
        <region> sample=*saw hikey=-1 start_locc61=0 start_hicc61=64 seq_position=2
    )");
    synth.cc(0, 61, 10);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*sine" } );
    synth.cc(0, 61, 20);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*sine", "*saw" } );
    synth.cc(0, 61, 21);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*sine", "*saw" } );
    synth.cc(0, 61, 22);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*sine", "*saw", "*sine" } );
}

TEST_CASE("[Synth] Loading resets note and octave offsets")
{
    sfz::Synth synth;
    std::vector<std::string> messageList;
    sfz::Client client(&messageList);
    client.setReceiveCallback(&simpleMessageReceiver);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("octave_offset.sfz"), R"(
        <control> note_offset=1 octave_offset=-1
        <region> sample=*sine
    )");
    synth.dispatchMessage(client, 0, "/note_offset", "", nullptr);
    synth.dispatchMessage(client, 0, "/octave_offset", "", nullptr);
    synth.loadSfzString(testFile("octave_offset.sfz"), R"(
        <region> sample=*sine
    )");
    synth.dispatchMessage(client, 0, "/note_offset", "", nullptr);
    synth.dispatchMessage(client, 0, "/octave_offset", "", nullptr);
    std::vector<std::string> expected {
        "/note_offset,i : { 1 }",
        "/octave_offset,i : { -1 }",
        "/note_offset,i : { 0 }",
        "/octave_offset,i : { 0 }",
    };
    REQUIRE(messageList == expected);
}


TEST_CASE("[Synth] Default CC values")
{
    sfz::Synth synth;
    std::vector<std::string> messageList;
    sfz::Client client(&messageList);
    client.setReceiveCallback(&simpleMessageReceiver);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("default.sfz"), R"(
        <region> sample=*sine
    )");
    synth.renderBlock(buffer);
    synth.dispatchMessage(client, 0, "/cc7/value", "", nullptr);
    synth.dispatchMessage(client, 0, "/cc10/value", "", nullptr);
    synth.dispatchMessage(client, 0, "/cc11/value", "", nullptr);

    std::vector<std::string> expected {
        "/cc7/value,f : { 0.787402 }",
        "/cc10/value,f : { 0.5 }",
        "/cc11/value,f : { 1 }",
    };
    REQUIRE(messageList == expected);
}

TEST_CASE("[Synth] Loading a new file resets the CCs, but not the pitch wheel and aftertouch")
{
    sfz::Synth synth;
    std::vector<std::string> messageList;
    sfz::Client client(&messageList);
    client.setReceiveCallback(&simpleMessageReceiver);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("sine.sfz"), R"(
        <region> sample=*sine
    )");

    synth.hdcc(10, 63, 0.4f);
    synth.hdcc(10, 7, 0.41f);
    synth.hdcc(10, 10, 0.42f);
    synth.hdcc(10, 11, 0.43f);
    synth.hdChannelAftertouch(20, 0.1f);
    synth.hdPolyAftertouch(30, 64, 0.2f);
    synth.hdPitchWheel(40, 0.3f);
    synth.renderBlock(buffer);
    synth.dispatchMessage(client, 0, "/cc63/value", "", nullptr);
    synth.dispatchMessage(client, 0, "/cc7/value", "", nullptr);
    synth.dispatchMessage(client, 0, "/cc10/value", "", nullptr);
    synth.dispatchMessage(client, 0, "/cc11/value", "", nullptr);
    synth.dispatchMessage(client, 0, "/aftertouch", "", nullptr);
    synth.dispatchMessage(client, 0, "/poly_aftertouch/64", "", nullptr);
    synth.dispatchMessage(client, 0, "/pitch_bend", "", nullptr);

    synth.loadSfzString(testFile("saw.sfz"), R"(
        <region> sample=*saw
    )");
    synth.renderBlock(buffer);
    synth.dispatchMessage(client, 0, "/cc63/value", "", nullptr);
    synth.dispatchMessage(client, 0, "/cc7/value", "", nullptr);
    synth.dispatchMessage(client, 0, "/cc10/value", "", nullptr);
    synth.dispatchMessage(client, 0, "/cc11/value", "", nullptr);
    synth.dispatchMessage(client, 0, "/aftertouch", "", nullptr);
    synth.dispatchMessage(client, 0, "/poly_aftertouch/64", "", nullptr);
    synth.dispatchMessage(client, 0, "/pitch_bend", "", nullptr);

    std::vector<std::string> expected {
        "/cc63/value,f : { 0.4 }",
        "/cc7/value,f : { 0.41 }",
        "/cc10/value,f : { 0.42 }",
        "/cc11/value,f : { 0.43 }",
        "/aftertouch,f : { 0.1 }",
        "/poly_aftertouch/64,f : { 0.2 }",
        "/pitch_bend,f : { 0.3 }",
        "/cc63/value,f : { 0 }",
        "/cc7/value,f : { 0.787402 }",
        "/cc10/value,f : { 0.5 }",
        "/cc11/value,f : { 1 }",
        "/aftertouch,f : { 0.1 }",
        "/poly_aftertouch/64,f : { 0.2 }",
        "/pitch_bend,f : { 0.3 }",
    };
    REQUIRE(messageList == expected);
}

TEST_CASE("[Synth] A reload keeps the CCs the host set, and another file applies its `set_ccN`")
{
    sfz::Synth synth;
    std::vector<std::string> messageList;
    sfz::Client client(&messageList);
    client.setReceiveCallback(&simpleMessageReceiver);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("sine.sfz"), R"(
        <control> set_cc1=0
        <region> sample=*sine
    )");

    synth.hdcc(10, 1, 0.4f);
    synth.renderBlock(buffer);
    synth.dispatchMessage(client, 0, "/cc1/value", "", nullptr);

    // Same file
    synth.loadSfzString(testFile("sine.sfz"), R"(
        <control> set_cc1=0
        <region> sample=*sine
    )");
    synth.renderBlock(buffer);
    synth.dispatchMessage(client, 0, "/cc1/value", "", nullptr);

    // Different file
    synth.loadSfzString(testFile("saw.sfz"), R"(
        <control> set_cc1=0
        <region> sample=*saw
    )");
    synth.renderBlock(buffer);
    synth.dispatchMessage(client, 0, "/cc1/value", "", nullptr);

    std::vector<std::string> expected {
        "/cc1/value,f : { 0.4 }",
        "/cc1/value,f : { 0.4 }",
        "/cc1/value,f : { 0 }",
    };

    REQUIRE(messageList == expected);
}

TEST_CASE("[Synth] Reloading preserves default CC labels and updates defaultCCValues")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    REQUIRE(synth.loadSfzString(testFile("reload_defaults.sfz"), R"(
        <control> set_hdcc20=0.25
        <region> sample=*sine
    )"));
    synth.renderBlock(buffer);
    REQUIRE(synth.getDefaultHdcc(20) == Approx(0.25f));
    REQUIRE(synth.getHdcc(20) == Approx(0.25f));

    synth.hdcc(0, 20, 0.7f);
    synth.renderBlock(buffer);
    REQUIRE(synth.getHdcc(20) == Approx(0.7f));

    REQUIRE(synth.loadSfzString(testFile("reload_defaults.sfz"), R"(
        <control> set_hdcc20=0.5
        <region> sample=*sine
    )"));
    synth.renderBlock(buffer);
    REQUIRE(synth.getDefaultHdcc(20) == Approx(0.5f));
    REQUIRE(synth.getHdcc(20) == Approx(0.7f));

    const auto& labels = synth.getCCLabels();
    REQUIRE(std::find(labels.begin(), labels.end(), sfz::CCNamePair{ 7, "Volume" }) != labels.end());
    REQUIRE(std::find(labels.begin(), labels.end(), sfz::CCNamePair{ 10, "Pan" }) != labels.end());
    REQUIRE(std::find(labels.begin(), labels.end(), sfz::CCNamePair{ 11, "Expression" }) != labels.end());
}

TEST_CASE("[Synth] Failed load clears half-parsed instrument state")
{
    sfz::Synth synth;
    const auto predefinedCurves = sfz::CurveSet::createPredefined().getNumCurves();

    REQUIRE(!synth.loadSfzString(testFile("failed_load.sfz"), R"(
        <control> label_cc42=Cutoff
        <curve> v000=0 v127=1
        <master>
        <group>
    )"));

    REQUIRE(synth.getNumRegions() == 0);
    REQUIRE(synth.getNumGroups() == 0);
    REQUIRE(synth.getNumMasters() == 0);
    REQUIRE(synth.getUnknownOpcodes().empty());
    REQUIRE(synth.getInstrument().curves.getNumCurves() == predefinedCurves);
    REQUIRE(synth.getInstrument().ccLabels.get(42) == nullptr);
    REQUIRE(synth.getInstrument().ccLabels.get(7) != nullptr);
    REQUIRE(*synth.getInstrument().ccLabels.get(7) == "Volume");
}

TEST_CASE("[Synth] Reuse offed voices in the last case scenario for new notes")
{
    sfz::Synth synth;
    synth.setNumVoices(2);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <region> sample=*sine ampeg_release=10
    )");
    synth.noteOn(0, 60, 63);
    synth.renderBlock(buffer);
    REQUIRE( playingNotes(synth) == std::vector<int> { 60 } );
    for (int i = 61; i < 80; ++i) {
        synth.noteOn(0, i, 63);
        synth.renderBlock(buffer);
        auto notes = playingNotes(synth);
        std::sort(notes.begin(), notes.end());
        REQUIRE( notes == std::vector<int> { i - 1, i } );
    }
}

TEST_CASE("[Synth] Note on and off at the maximum delay")
{
    sfz::Synth synth;
    synth.setSampleRate(12800);
    synth.setSamplesPerBlock(128);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("noteonoff.sfz"), R"(
        <region> loop_start=4 loop_end=124 ampeg_release=0.5 sample=looped_flute.wav
    )");
    synth.setNumVoices(128);
    synth.noteOn(127, 64, 64);
    CHECK(synth.getNumActiveVoices() == 1);
    synth.noteOff(127, 64, 0);
    CHECK(synth.getNumActiveVoices() == 1);
    // Render for a while
    for (int i = 0; i < 100; ++i)
        synth.renderBlock(buffer);
    CHECK(synth.getNumActiveVoices() == 0);
}

TEST_CASE("[Synth] Note on and off with delay")
{
    sfz::Synth synth;
    synth.setSampleRate(12800);
    synth.setSamplesPerBlock(128);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("noteonoff.sfz"), R"(
        <region> loop_start=4 loop_end=124 ampeg_release=0.5 sample=looped_flute.wav
    )");
    synth.setNumVoices(128);

    int i;
    for (i = 0; i < 127; ++i) {
        synth.noteOn(i, i, 64);
        synth.noteOff(i+1, i, 0);
    }
    CHECK(synth.getNumActiveVoices() == 127);
    // Render for a while
    for (int i = 0; i < 100; ++i)
        synth.renderBlock(buffer);
    CHECK(synth.getNumActiveVoices() == 0);
}

TEST_CASE("[Synth] Sample end modulated to zero does not crash")
{
    sfz::Synth synth;
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(128);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("sample_end_zero.sfz"), R"(
        <region> sample=kick.wav ampeg_release=0.001 end_cc1=-1000000
    )");
    synth.cc(0, 1, 127);
    synth.noteOn(0, 60, 100);
    CHECK(synth.getNumActiveVoices() == 1);
    for (int i = 0; i < 10; ++i)
        synth.renderBlock(buffer);
    CHECK(synth.getNumActiveVoices() == 0);
}

TEST_CASE("[Synth] Offset past the sample length mutes the voice instead of crashing (issue #1302)")
{
    sfz::Synth synth;
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(128);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    const auto renderAndCheckSilent = [&](int blocks) {
        for (int i = 0; i < blocks; ++i) {
            synth.renderBlock(buffer);
            REQUIRE_FALSE(hasNanInf(buffer.getConstSpan(0)));
            REQUIRE_FALSE(hasNanInf(buffer.getConstSpan(1)));
            for (unsigned j = 0; j < buffer.getNumFrames(); ++j)
                REQUIRE(buffer.getSample(0, j) == 0.0f);
        }
    };

    SECTION("One-shot with offset beyond the sample end")
    {
        synth.loadSfzString(testFile("issue_1302_oneshot.sfz"), R"(
            <region> sample=kick.wav ampeg_release=0.001 offset=100000
        )");
        synth.noteOn(0, 60, 100);
        renderAndCheckSilent(10);
        synth.noteOff(0, 60, 0);
        renderAndCheckSilent(100);
    }

    SECTION("Looped sample with offset beyond the sample end")
    {
        synth.loadSfzString(testFile("issue_1302_loop.sfz"), R"(
            <region> sample=looped_flute.wav ampeg_release=0.001 offset=1000000 loop_mode=loop_continuous loop_start=100 loop_end=200
        )");
        synth.noteOn(0, 60, 100);
        renderAndCheckSilent(10);
        synth.noteOff(0, 60, 0);
        renderAndCheckSilent(100);
    }

    SECTION("Looped sample with loop count and offset beyond the sample end")
    {
        synth.loadSfzString(testFile("issue_1302_loop_count.sfz"), R"(
            <region> sample=looped_flute.wav ampeg_release=0.001 offset=1000000 loop_mode=loop_continuous loop_start=100 loop_end=200 loop_count=3
        )");
        synth.noteOn(0, 60, 100);
        renderAndCheckSilent(10);
        synth.noteOff(0, 60, 0);
        renderAndCheckSilent(100);
    }

    SECTION("Offset pushed beyond the sample end by offset_cc")
    {
        synth.loadSfzString(testFile("issue_1302_offset_cc.sfz"), R"(
            <region> sample=kick.wav ampeg_release=0.001 offset_cc1=1000000
        )");
        synth.cc(0, 1, 127);
        synth.noteOn(0, 60, 100);
        renderAndCheckSilent(10);
        synth.noteOff(0, 60, 0);
        renderAndCheckSilent(100);
    }

    SECTION("Same samples without offset still play")
    {
        synth.loadSfzString(testFile("issue_1302_control.sfz"), R"(
            <region> sample=kick.wav ampeg_release=0.001
            <region> sample=looped_flute.wav ampeg_release=0.001 loop_mode=loop_continuous loop_start=100 loop_end=200 lovel=0 hivel=127
        )");
        synth.noteOn(0, 60, 100);
        bool audible = false;
        for (int i = 0; i < 20; ++i) {
            synth.renderBlock(buffer);
            for (unsigned j = 0; j < buffer.getNumFrames(); ++j)
                audible = audible || (buffer.getSample(0, j) != 0.0f);
        }
        REQUIRE(audible);
    }
}

TEST_CASE("[Synth] Sample count with high pitch or invalid size does not crash")
{
    sfz::Synth synth;
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(128);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    SECTION("High pitch over short range")
    {
        synth.loadSfzString(testFile("sample_count_fast.sfz"), R"(
            <region> sample=kick.wav ampeg_release=0.001 offset=10 end=14 count=4 pitch_keycenter=12
        )");
        synth.noteOn(0, 120, 100);
        CHECK(synth.getNumActiveVoices() == 1);
        for (int i = 0; i < 100; ++i)
            synth.renderBlock(buffer);
        CHECK(synth.getNumActiveVoices() == 0);
    }

    SECTION("Offset past end with count")
    {
        synth.loadSfzString(testFile("sample_count_invalid.sfz"), R"(
            <region> sample=kick.wav ampeg_release=0.001 offset=100 end=50 count=4
        )");
        synth.noteOn(0, 60, 100);
        CHECK(synth.getNumActiveVoices() == 1);
        for (int i = 0; i < 100; ++i)
            synth.renderBlock(buffer);
        CHECK(synth.getNumActiveVoices() == 0);
    }
}

TEST_CASE("[Synth] Loop count exit with large crossfade does not crash")
{
    sfz::Synth synth;
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(128);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("loop_count_xfade.sfz"), R"(
        <region> sample=looped_flute.wav ampeg_release=0.001 loop_mode=loop_continuous loop_start=100 loop_end=105 loop_count=1 loop_crossfade=1.0 end_cc1=-1000000
    )");
    synth.cc(0, 1, 127);
    synth.noteOn(0, 60, 100);
    CHECK(synth.getNumActiveVoices() == 1);
    for (int i = 0; i < 10; ++i)
        synth.renderBlock(buffer);
    synth.noteOff(0, 60, 0);
    for (int i = 0; i < 100; ++i)
        synth.renderBlock(buffer);
    CHECK(synth.getNumActiveVoices() == 0);
}

TEST_CASE("[Synth] Extreme pitch shifts do not crash or produce NaN/Inf")
{
    sfz::Synth synth;
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(256);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    const auto renderAndCheckFinite = [&](int blocks) {
        for (int i = 0; i < blocks; ++i) {
            synth.renderBlock(buffer);
            REQUIRE_FALSE(hasNanInf(buffer.getConstSpan(0)));
            REQUIRE_FALSE(hasNanInf(buffer.getConstSpan(1)));
        }
    };

    SECTION("Short looped sample with high pitch envelope sweep (issue #1311)")
    {
        synth.loadSfzString(testFile("issue_1311_sweep.sfz"), R"(
            <region> sample=short_non_wavetable.wav pitch_keycenter=93
            loop_mode=loop_continuous loop_start=38 loop_end=62
            ampeg_release=0.01
            eg01_pitch=11000 eg01_time1=0 eg01_level1=1 eg01_time2=0.5 eg01_level2=0 eg01_sustain=2
        )");
        for (int note : { 41, 60, 93, 127 }) {
            synth.noteOn(0, note, 100);
            renderAndCheckFinite(20);
            synth.noteOff(0, note, 0);
            renderAndCheckFinite(20);
        }
    }

    SECTION("Overflowing centsFactor on one-shot and normal samples")
    {
        synth.loadSfzString(testFile("extreme_pitch_oneshot.sfz"), R"(
            <region> sample=kick.wav loop_mode=one_shot
            pitch_keycenter=0 pitch_keytrack=1200 transpose=127
            pitcheg_depth=12000 pitcheg_attack=0 pitcheg_decay=0.1
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=0.2 eg01_level2=0
            pitch_oncc1=100000
        )");
        synth.cc(0, 1, 127);
        synth.noteOn(0, 127, 127);
        renderAndCheckFinite(20);
        CHECK(synth.getNumActiveVoices() == 0);
    }

    SECTION("Overflowing pitch on stereo sample at freewheeling sinc quality")
    {
        synth.enableFreeWheeling();
        synth.loadSfzString(testFile("extreme_pitch_stereo_hq.sfz"), R"(
            <region> sample=stereo_sample.wav ampeg_release=0.005
            pitch_keycenter=0 pitch_keytrack=1200 transpose=127
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=0.2 eg01_level2=0
        )");
        synth.noteOn(0, 127, 127);
        renderAndCheckFinite(10);
        synth.noteOff(0, 127, 0);
        renderAndCheckFinite(20);
        synth.disableFreeWheeling();
    }

    SECTION("Extreme pitch on tiny continuous loop with crossfade (no spin or overflow)")
    {
        synth.loadSfzString(testFile("extreme_pitch_tiny_loop.sfz"), R"(
            <region> sample=looped_flute.wav key=60 ampeg_release=0.005
            loop_mode=loop_continuous loop_start=100 loop_end=101 loop_crossfade=1.0
            pitch_keycenter=0 pitch_keytrack=1200 transpose=127
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
            <region> sample=looped_flute.wav key=61 ampeg_release=0.005
            loop_mode=loop_continuous loop_start=0 loop_end=0 loop_crossfade=1000000
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
            <region> sample=looped_flute.wav key=62 ampeg_release=0.005
            loop_mode=loop_continuous loop_start=10 loop_end=10 loop_crossfade=1000000
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
        )");
        for (int note : { 60, 61, 62 }) {
            synth.noteOn(0, note, 127);
            renderAndCheckFinite(10);
            synth.noteOff(0, note, 0);
            renderAndCheckFinite(20);
        }
    }

    SECTION("Extreme pitch on loop_sustain and loop_count")
    {
        synth.loadSfzString(testFile("extreme_pitch_loop_sustain_count.sfz"), R"(
            <region> sample=looped_flute.wav key=60 ampeg_release=0.005
            loop_mode=loop_sustain loop_start=0 loop_end=3 loop_crossfade=0.5
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
            <region> sample=looped_flute.wav key=61 ampeg_release=0.005
            loop_mode=loop_continuous loop_start=50 loop_end=55 loop_count=3 loop_crossfade=0.5
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
        )");
        synth.noteOn(0, 60, 100);
        renderAndCheckFinite(10);
        synth.noteOff(0, 60, 0);
        renderAndCheckFinite(20);

        synth.noteOn(0, 61, 100);
        renderAndCheckFinite(20);
        synth.noteOff(0, 61, 0);
        renderAndCheckFinite(20);
    }

    SECTION("Extreme pitch on sample count with large count (no spin or overflow)")
    {
        synth.loadSfzString(testFile("extreme_pitch_count.sfz"), R"(
            <region> sample=kick.wav ampeg_release=0.005
            offset=10 end=15 count=1000000
            pitch_keycenter=0 pitch_keytrack=1200 transpose=127
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
        )");
        synth.noteOn(0, 127, 100);
        renderAndCheckFinite(20);
        synth.noteOff(0, 127, 0);
        renderAndCheckFinite(20);
    }

    SECTION("Large offset near INT_MAX does not overflow sourcePosition")
    {
        synth.loadSfzString(testFile("extreme_offset.sfz"), R"(
            <region> sample=kick.wav key=60 ampeg_release=0.005
            offset=2147483640
            eg01_pitch=12000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
            <region> sample=looped_flute.wav key=61 ampeg_release=0.005
            offset=2147483640 loop_mode=loop_continuous loop_start=100 loop_end=200
            eg01_pitch=12000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
        )");
        for (int note : { 60, 61 }) {
            synth.noteOn(0, note, 100);
            renderAndCheckFinite(10);
            synth.noteOff(0, note, 0);
            renderAndCheckFinite(20);
        }
    }

    SECTION("Opposing extreme static and dynamic pitch do not produce NaN")
    {
        synth.loadSfzString(testFile("opposing_extreme_pitch.sfz"), R"(
            <region> sample=looped_flute.wav ampeg_release=0.005
            loop_mode=loop_continuous loop_start=100 loop_end=200
            pitch_keycenter=0 pitch_keytrack=1200 transpose=127
            eg01_pitch=-200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
        )");
        synth.noteOn(0, 127, 100);
        renderAndCheckFinite(10);
        synth.noteOff(0, 127, 0);
        renderAndCheckFinite(20);
    }

    SECTION("Extreme negative pitch sweep")
    {
        synth.loadSfzString(testFile("extreme_negative_pitch.sfz"), R"(
            <region> sample=looped_flute.wav ampeg_release=0.005
            loop_mode=loop_continuous loop_start=100 loop_end=200
            pitch_keycenter=127 pitch_keytrack=1200 transpose=-127
            eg01_pitch=-200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
        )");
        synth.noteOn(0, 0, 100);
        renderAndCheckFinite(10);
        synth.noteOff(0, 0, 0);
        renderAndCheckFinite(20);
    }

    SECTION("Extreme pitch on wavetable oscillators (single, unison, FM, file)")
    {
        synth.loadSfzString(testFile("extreme_pitch_osc.sfz"), R"(
            <region> sample=*sine key=60 ampeg_release=0.005
            pitch_keycenter=0 pitch_keytrack=1200 transpose=127
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
            <region> sample=*saw key=61 ampeg_release=0.005
            oscillator_multi=5 oscillator_detune=12000
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
            <region> sample=*sine key=62 ampeg_release=0.005
            oscillator_mode=2 oscillator_mod_depth=10000
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
            <region> sample=wavetables/surge.wav key=63 ampeg_release=0.005
            eg01_pitch=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
        )");
        for (int note : { 60, 61, 62, 63 }) {
            synth.noteOn(0, note, 127);
            renderAndCheckFinite(10);
            synth.noteOff(0, note, 0);
            renderAndCheckFinite(20);
        }
    }

    SECTION("Extreme pitch with filter cutoff modulation")
    {
        synth.loadSfzString(testFile("extreme_pitch_filter.sfz"), R"(
            <region> sample=kick.wav key=60 ampeg_release=0.005
            fil_type=lpf_2p cutoff=1000 resonance=10
            eg01_pitch=200000 eg01_cutoff=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
            <region> sample=kick.wav key=61 ampeg_release=0.005
            fil_type=lpf_2p cutoff=0 resonance=10
            eg01_pitch=200000 eg01_cutoff=200000 eg01_time1=0 eg01_level1=1 eg01_time2=1.0 eg01_level2=0
        )");
        for (int note : { 60, 61 }) {
            synth.noteOn(0, note, 127);
            renderAndCheckFinite(10);
            synth.noteOff(0, note, 0);
            renderAndCheckFinite(20);
        }
    }
}

TEST_CASE("[Synth] Normal sample looping and count playback behavior")
{
    constexpr int sampleRate = 44100;

    // Render ramp_wave.wav (1024 strictly increasing frames at 44100 Hz) unlooped
    // in a single block as a sample-accurate reference for verifying indices and crossfades.
    std::vector<float> ref(1024);
    {
        sfz::Synth refSynth;
        refSynth.setSampleRate(sampleRate);
        refSynth.setSamplesPerBlock(1024);
        sfz::AudioBuffer<float> buf { 2, 1024 };
        refSynth.loadSfzString(testFile("ramp_ref.sfz"), R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
        )");
        refSynth.noteOn(0, 60, 127);
        refSynth.renderBlock(buf);
        auto left = buf.getConstSpan(0);
        for (int i = 0; i < 1024; ++i)
            ref[i] = left[i];

        for (size_t i = 1; i + 1 < ref.size(); ++i)
            REQUIRE(ref[i] > ref[i - 1]);
    }

    auto renderBlock = [](sfz::Synth& synth, int blockSize) {
        sfz::AudioBuffer<float> buf { 2, static_cast<unsigned>(blockSize) };
        synth.renderBlock(buf);
        auto left = buf.getConstSpan(0);
        return std::vector<float>(left.begin(), left.end());
    };

    SECTION("loop_continuous wraps accurately at 1x, 2x, 0.5x, and multi-wrap rates")
    {
        constexpr int blockSize = 512;
        sfz::Synth synth;
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);

        // 1x rate, loop_start=0 loop_end=99 (loop.size=100, xfSize=0)
        synth.loadSfzString(testFile("loop_cont_1x.sfz"), R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
            loop_mode=loop_continuous loop_start=0 loop_end=99
        )");
        synth.noteOn(0, 60, 127);
        auto out1x = renderBlock(synth, blockSize);
        REQUIRE(synth.getNumActiveVoices() == 1);
        REQUIRE(synth.getVoiceView(0)->getSourcePosition() == ((blockSize - 1) % 100));
        for (size_t i = 0; i < out1x.size(); ++i)
            REQUIRE(out1x[i] == Approx(ref[i % 100]).margin(1e-5f));

        // 2x rate (transpose=12), loop_start=0 loop_end=99
        // A load lets the previous note play out; stop it to hear the new one alone
        synth.allSoundOff();
        synth.loadSfzString(testFile("loop_cont_2x.sfz"), R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 transpose=12 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
            loop_mode=loop_continuous loop_start=0 loop_end=99
        )");
        synth.noteOn(0, 60, 127);
        auto out2x = renderBlock(synth, blockSize);
        REQUIRE(synth.getVoiceView(0)->getSourcePosition() == ((2 * (blockSize - 1)) % 100));
        for (size_t i = 0; i < out2x.size(); ++i)
            REQUIRE(out2x[i] == Approx(ref[(2 * i) % 100]).margin(1e-5f));

        // 0.5x rate (transpose=-12, linear interpolation), loop_start=0 loop_end=99
        // A load lets the previous note play out; stop it to hear the new one alone
        synth.allSoundOff();
        synth.loadSfzString(testFile("loop_cont_half.sfz"), R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=1
            pitch_keycenter=60 transpose=-12 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
            loop_mode=loop_continuous loop_start=0 loop_end=99
        )");
        synth.noteOn(0, 60, 127);
        auto outHalf = renderBlock(synth, blockSize);
        REQUIRE(synth.getVoiceView(0)->getSourcePosition() == (((blockSize - 1) / 2) % 100));
        for (size_t i = 0; i < outHalf.size(); i += 2) {
            const size_t srcIdx = (i / 2) % 100;
            REQUIRE(outHalf[i] == Approx(ref[srcIdx]).margin(1e-5f));
        }

        // 16x rate (transpose=48) over a 10-frame loop (multi-wrap every single sample)
        // A load lets the previous note play out; stop it to hear the new one alone
        synth.allSoundOff();
        synth.loadSfzString(testFile("loop_cont_16x.sfz"), R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 transpose=48 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
            loop_mode=loop_continuous loop_start=0 loop_end=9
        )");
        synth.noteOn(0, 60, 127);
        auto out16x = renderBlock(synth, blockSize);
        REQUIRE(synth.getVoiceView(0)->getSourcePosition() == ((16 * (blockSize - 1)) % 10));
        for (size_t i = 0; i < out16x.size(); ++i)
            REQUIRE(out16x[i] == Approx(ref[(16 * i) % 10]).margin(1e-5f));
    }

    SECTION("loop_continuous advances seamlessly across consecutive blocks from block 0")
    {
        constexpr int blockSize = 64;
        sfz::Synth synth;
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);
        synth.loadSfzString(testFile("loop_cont_multiblock.sfz"), R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
            loop_mode=loop_continuous loop_start=0 loop_end=99
        )");
        synth.noteOn(0, 60, 127);

        for (int b = 0; b < 5; ++b) {
            auto block = renderBlock(synth, blockSize);
            for (int i = 0; i < blockSize; ++i) {
                const int sampleIdx = b * blockSize + i;
                REQUIRE(block[i] == Approx(ref[sampleIdx % 100]).margin(1e-5f));
            }
            REQUIRE(synth.getVoiceView(0)->getAge() == (b + 1) * blockSize);
            REQUIRE(synth.getVoiceView(0)->getSourcePosition() == (((b + 1) * blockSize - 1) % 100));
        }

        // Verify trigger delay is subtracted from voice age on the first block
        synth.allSoundOff();
        synth.noteOn(10, 60, 127);
        renderBlock(synth, blockSize);
        REQUIRE(synth.getVoiceView(0)->getAge() == blockSize - 10);
        renderBlock(synth, blockSize);
        REQUIRE(synth.getVoiceView(0)->getAge() == 2 * blockSize - 10);
    }

    SECTION("loop_continuous with loop_start > 0 applies S-curve crossfade and repeats seamlessly")
    {
        constexpr int blockSize = 512;
        sfz::Synth synth;
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);
        // loop_start=100, loop_end=199 -> loop.size=100
        // loop_crossfade=0.001 at 44100 Hz -> xfSize=44, xfOutStart=156, xfInStart=56
        synth.loadSfzString(testFile("loop_cont_xfade.sfz"), R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
            loop_mode=loop_continuous loop_start=100 loop_end=199 loop_crossfade=0.001
        )");
        synth.noteOn(0, 60, 127);
        auto out = renderBlock(synth, blockSize);

        // Pre-crossfade lead-in: frames 0..155 match reference verbatim
        for (int i = 0; i < 156; ++i)
            REQUIRE(out[i] == Approx(ref[i]).margin(1e-5f));

        // Crossfade region: frames 156..199 blend ref[156+k] out and ref[56+k] in with S-curve
        for (int k = 0; k < 44; ++k) {
            const float t = static_cast<float>(k) / 44.0f;
            const float wIn = 0.5f * (1.0f - std::cos(pi<float>() * t));
            const float wOut = 1.0f - wIn;
            const float expected = wOut * ref[156 + k] + wIn * ref[56 + k];
            REQUIRE(out[156 + k] == Approx(expected).margin(1e-3f));
        }

        // After wrap at sample 200: plays loop body 100..155 verbatim, then repeats crossfade 156..199
        for (int i = 0; i < 56; ++i)
            REQUIRE(out[200 + i] == Approx(ref[100 + i]).margin(1e-5f));

        for (int k = 0; k < 44; ++k)
            REQUIRE(out[256 + k] == Approx(out[156 + k]).margin(1e-5f));

        // Subsequent wraps match identically
        for (int i = 0; i < 56; ++i)
            REQUIRE(out[300 + i] == Approx(ref[100 + i]).margin(1e-5f));

        for (int k = 0; k < 44; ++k)
            REQUIRE(out[356 + k] == Approx(out[156 + k]).margin(1e-5f));

        REQUIRE(synth.getVoiceView(0)->getSourcePosition() == 111);
    }

    SECTION("loop_count executes exact restarts then exits cleanly to sample end")
    {
        constexpr int blockSize = 512;
        sfz::Synth synth;
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);

        // No crossfade (loop_start=0, loop_end=49, loop.size=50), end=199, loop_count=2
        // Expected trajectory: 0..49 (pass 0), 0..49 (restart 1), 0..199 (restart 2 -> exit to end)
        synth.loadSfzString(testFile("loop_count_exact.sfz"), R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100 ampeg_release=0.001
            loop_mode=loop_continuous loop_start=0 loop_end=49 end=199 loop_count=2
        )");
        synth.noteOn(0, 60, 127);
        auto out = renderBlock(synth, blockSize);
        for (int i = 0; i < 50; ++i)
            REQUIRE(out[i] == Approx(ref[i]).margin(1e-5f));

        for (int i = 0; i < 50; ++i)
            REQUIRE(out[50 + i] == Approx(ref[i]).margin(1e-5f));

        for (int i = 0; i < 199; ++i)
            REQUIRE(out[100 + i] == Approx(ref[i]).margin(1e-5f));

        // After reaching end=199 and completing fast off decay, voice finishes
        for (int b = 0; b < 10; ++b)
            renderBlock(synth, blockSize);

        REQUIRE(synth.getNumActiveVoices() == 0);

        // With crossfade active (loop_start=100, loop_end=149, xfSize=44), loop_count=1, end=249
        // Pass 0 crossfades 106..149; after restart 1 at sample 150, plays 100..249 without crossfade
        synth.loadSfzString(testFile("loop_count_xfade_exit.sfz"), R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100 ampeg_release=0.001
            loop_mode=loop_continuous loop_start=100 loop_end=149 end=249 loop_count=1 loop_crossfade=0.001
        )");
        synth.noteOn(0, 60, 127);
        auto outXf = renderBlock(synth, blockSize);
        for (int i = 0; i < 106; ++i)
            REQUIRE(outXf[i] == Approx(ref[i]).margin(1e-5f));

        // Pass 0 crossfades 106..149 with S-curve against 56..99
        for (int k = 0; k < 44; ++k) {
            const float t = static_cast<float>(k) / 44.0f;
            const float wIn = 0.5f * (1.0f - std::cos(pi<float>() * t));
            const float wOut = 1.0f - wIn;
            const float expected = wOut * ref[106 + k] + wIn * ref[56 + k];
            REQUIRE(outXf[106 + k] == Approx(expected).margin(1e-3f));
        }

        // After loop_count=1 exit, plays 100..248 cleanly without crossfade
        for (int i = 0; i < 149; ++i)
            REQUIRE(outXf[150 + i] == Approx(ref[100 + i]).margin(1e-5f));

        for (int b = 0; b < 10; ++b)
            renderBlock(synth, blockSize);

        REQUIRE(synth.getNumActiveVoices() == 0);

        // Multi-wrap loop_count exit at 8x speed (transpose=36)
        synth.loadSfzString(testFile("loop_count_fast_exit.sfz"), R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 transpose=36 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100 ampeg_release=0.001
            loop_mode=loop_continuous loop_start=10 loop_end=19 end=200 loop_count=2
        )");
        synth.noteOn(0, 60, 127);
        for (int b = 0; b < 10; ++b)
            renderBlock(synth, blockSize);

        REQUIRE(synth.getNumActiveVoices() == 0);
    }

    SECTION("loop_sustain loops while held and plays tail after noteOff")
    {
        constexpr int blockSize = 64;
        sfz::Synth synth;
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);
        synth.loadSfzString(testFile("loop_sustain_behavior.sfz"), R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100 ampeg_release=1.0
            loop_mode=loop_sustain loop_start=0 loop_end=49 end=199
        )");
        synth.noteOn(0, 60, 127);
        for (int b = 0; b < 3; ++b) {
            auto heldBlock = renderBlock(synth, blockSize);
            for (int i = 0; i < blockSize; ++i) {
                const int sampleIdx = b * blockSize + i;
                REQUIRE(heldBlock[i] == Approx(ref[sampleIdx % 50]).margin(1e-5f));
            }
        }
        const int expectedPos = (3 * blockSize - 1) % 50; // 41
        REQUIRE(synth.getNumActiveVoices() == 1);
        REQUIRE(synth.getVoiceView(0)->getSourcePosition() == expectedPos);

        // Release note: playhead exits loop and advances past loop_end=49 toward end=199
        synth.noteOff(0, 60, 0);
        renderBlock(synth, blockSize);
        REQUIRE(synth.getNumActiveVoices() == 1);
        REQUIRE(synth.getVoiceView(0)->getSourcePosition() == expectedPos + blockSize);
        REQUIRE(synth.getVoiceView(0)->getSourcePosition() > 49);

        // Advances to end=199 and finishes voice after fast off decay
        for (int b = 0; b < 2; ++b)
            renderBlock(synth, blockSize);

        REQUIRE(synth.getVoiceView(0)->getSourcePosition() == 199);
        for (int b = 0; b < 80; ++b)
            renderBlock(synth, blockSize);

        REQUIRE(synth.getNumActiveVoices() == 0);
    }

    SECTION("sample count restarts the exact expected number of times then turns off")
    {
        constexpr int blockSize = 256;
        sfz::Synth synth;
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);
        // offset=10, end=50 -> sampleSize = 50 - 10 - 1 = 39, count=3
        // Pass 1: 10..49 (40 samples), Pass 2: 11..49 (39 samples), Pass 3: 11..49 (39 samples) -> off at sample 118
        synth.loadSfzString(testFile("sample_count_exact.sfz"), R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100 ampeg_release=0.001
            offset=10 end=50 count=3
        )");
        synth.noteOn(0, 60, 127);
        auto out = renderBlock(synth, blockSize);
        for (int i = 0; i < 40; ++i)
            REQUIRE(out[i] == Approx(ref[10 + i]).margin(1e-5f));

        for (int i = 0; i < 39; ++i)
            REQUIRE(out[40 + i] == Approx(ref[11 + i]).margin(1e-5f));

        for (int i = 0; i < 39; ++i)
            REQUIRE(out[79 + i] == Approx(ref[11 + i]).margin(1e-5f));

        for (int b = 0; b < 20; ++b)
            renderBlock(synth, blockSize);

        REQUIRE(synth.getNumActiveVoices() == 0);
    }

    SECTION("dynamic loop_start_oncc and loop_end_oncc update loop bounds cleanly")
    {
        constexpr int blockSize = 64;
        sfz::Synth synth;
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);
        synth.loadSfzString(testFile("loop_dynamic_cc.sfz"), R"(
            <region> sample=ramp_wave.wav oscillator=off sample_quality=0
            pitch_keycenter=60 amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100
            loop_mode=loop_continuous loop_start=0 loop_end=49
            loop_start_oncc1=20 loop_end_oncc2=30
        )");
        synth.noteOn(0, 60, 127);
        renderBlock(synth, blockSize);
        renderBlock(synth, blockSize);
        int posBefore = synth.getVoiceView(0)->getSourcePosition();
        REQUIRE(posBefore >= 0);
        REQUIRE(posBefore <= 49);

        // Shift loop range to [20, 79]
        synth.cc(0, 1, 127);
        synth.cc(0, 2, 127);
        for (int b = 0; b < 5; ++b) {
            renderBlock(synth, blockSize);
            int pos = synth.getVoiceView(0)->getSourcePosition();
            REQUIRE(pos >= 20);
            REQUIRE(pos <= 79);
        }
    }
}

namespace {
void writeTestFile(const fs::path& path, const std::string& content)
{
    fs::ofstream stream(path);
    stream << content;
}
} // namespace

TEST_CASE("[Synth] shouldReloadFile detects SFZ file change")
{
    TempDir dir("sfizz_synth_test");
    const fs::path sfzPath = dir.path / "test.sfz";

    writeTestFile(sfzPath, "<region> sample=*sine key=60\n");

    sfz::Synth synth;
    synth.setSampleRate(44100.0f);
    synth.loadSfzFile(sfzPath);
    REQUIRE(synth.getNumRegions() == 1);

    // No reload needed initially
    REQUIRE_FALSE(synth.shouldReloadFile());

    // Modify the file and bump mtime explicitly instead of sleeping
    const auto prevTime = fs::last_write_time(sfzPath);
    writeTestFile(sfzPath, "<region> sample=*sine key=60\n<region> sample=*sine key=61\n");
    fs::last_write_time(sfzPath, prevTime + std::chrono::seconds(2));

    // Now reload should be detected
    REQUIRE(synth.shouldReloadFile());

    // After detection, reload the file
    synth.loadSfzFile(sfzPath);
    REQUIRE(synth.getNumRegions() == 2);

    // No further reload needed
    REQUIRE_FALSE(synth.shouldReloadFile());

    // Also verify changes to an #included file trigger shouldReloadFile()
    const fs::path incPath = dir.path / "included.sfz";
    writeTestFile(incPath, "<region> sample=*sine key=62\n");
    writeTestFile(sfzPath, "#include \"included.sfz\"\n");
    REQUIRE(synth.loadSfzFile(sfzPath));
    REQUIRE_FALSE(synth.shouldReloadFile());

    const auto prevIncTime = fs::last_write_time(incPath);
    writeTestFile(incPath, "<region> sample=*sine key=62\n<region> sample=*sine key=63\n");
    fs::last_write_time(incPath, prevIncTime + std::chrono::seconds(2));
    REQUIRE(synth.shouldReloadFile());
}

TEST_CASE("[Synth] shouldReloadFile false when no file loaded")
{
    sfz::Synth synth;
    REQUIRE_FALSE(synth.shouldReloadFile());
}

TEST_CASE("[Synth] loadKbmFile and shouldReloadKbm through Synth API")
{
    TempDir dir("sfizz_synth_test");
    const fs::path kbmPath = dir.path / "test.kbm";

    writeTestFile(kbmPath,
        "! A440\n"
        "12\n0\n127\n60\n69\n440.0\n12\n"
        "0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n");

    sfz::Synth synth;
    REQUIRE(synth.loadKbmFile(kbmPath));
    REQUIRE_FALSE(synth.shouldReloadKbm());

    // Modify file and bump mtime explicitly instead of sleeping
    const auto prevTime = fs::last_write_time(kbmPath);
    writeTestFile(kbmPath,
        "! A432\n"
        "12\n0\n127\n60\n69\n432.0\n12\n"
        "0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n");
    fs::last_write_time(kbmPath, prevTime + std::chrono::seconds(2));

    REQUIRE(synth.shouldReloadKbm());
}

static float centerPannedSinePeak(bool legacyLevels)
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(256);
    synth.setLegacyLevels(legacyLevels);
    synth.loadSfzString(fs::current_path() / "tests/TestFiles/level.sfz",
        "<control> set_cc7=127\n<region> sample=*sine key=69");
    sfz::AudioBuffer<float> buffer { 2, 256 };
    synth.noteOn(0, 69, 127);
    for (int i = 0; i < 20; ++i)
        synth.renderBlock(buffer);
    float peak = 0.0f;
    for (int i = 0; i < 20; ++i) {
        synth.renderBlock(buffer);
        for (float x : buffer.getConstSpan(0))
            peak = std::max(peak, std::abs(x));
    }
    return peak;
}

TEST_CASE("[Synth] Default levels: unity master, -3dB at center pan")
{
    REQUIRE( centerPannedSinePeak(false) == Approx(0.7071).margin(0.005) );
    REQUIRE( centerPannedSinePeak(true) == Approx(0.9988).margin(0.005) );
}

TEST_CASE("[Synth] Unmapped KBM keys do not trigger voices")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("kbm_unmapped.sfz"), R"(
        <region> sample=*sine lokey=0 hikey=127
    )");

    const std::string kbmText =
        "! D4 (62) is unmapped\n"
        "12\n0\n127\n60\n69\n440.0\n12\n"
        "0\n1\nx\n3\n4\n5\n6\n7\n8\n9\n10\n11\n";
    REQUIRE(synth.loadKbmString(kbmText));

    // Unmapped key 62 must not start a voice
    synth.noteOn(0, 62, 100);
    REQUIRE(synth.getNumActiveVoices() == 0);

    // Mapped key 60 starts a voice normally
    synth.noteOn(0, 60, 100);
    REQUIRE(synth.getNumActiveVoices() == 1);
}

TEST_CASE("[Synth] Extended CC conditions with ARIA native units (CC 136, 140, 141)")
{
    SECTION("CC 140 signed keydelta ascending and descending")
    {
        sfz::Synth synth;
        synth.loadSfzString(testFile("cc140_keydelta.sfz"), R"(
            <region> lohdcc140=5 hihdcc140=12 sample=*sine
            <region> lohdcc140=-12 hihdcc140=-5 sample=*saw
        )");

        // First note has keydelta 0 -> neither region matches
        synth.noteOn(0, 60, 100);
        REQUIRE(playingSamples(synth).empty());

        // Ascending +7 semitones -> matches first region (*sine)
        synth.noteOn(0, 67, 100);
        REQUIRE(playingSamples(synth) == std::vector<std::string> { "*sine" });

        // Descending -7 semitones -> matches second region (*saw)
        synth.noteOn(0, 60, 100);
        REQUIRE(playingSamples(synth) == std::vector<std::string> { "*sine", "*saw" });
    }

    SECTION("CC 141 absolute keydelta")
    {
        sfz::Synth synth;
        synth.loadSfzString(testFile("cc141_abs_keydelta.sfz"), R"(
            <region> lohdcc141=5 hihdcc141=12 sample=*sine
        )");

        synth.noteOn(0, 60, 100);
        REQUIRE(numPlayingVoices(synth) == 0);

        // +3 semitones -> below range
        synth.noteOn(0, 63, 100);
        REQUIRE(numPlayingVoices(synth) == 0);

        // -7 semitones -> |delta| == 7, in [5, 12]
        synth.noteOn(0, 56, 100);
        REQUIRE(numPlayingVoices(synth) == 1);
    }

    SECTION("CC 136 bipolar random full range [-1, 1] always matches")
    {
        sfz::Synth synth;
        synth.loadSfzString(testFile("cc136_bipolar.sfz"), R"(
            <region> lohdcc136=-1 hihdcc136=1 sample=*sine
        )");

        for (int i = 0; i < 20; ++i)
            synth.noteOn(0, 60, 100);

        REQUIRE(numPlayingVoices(synth) == 20);
    }
}

TEST_CASE("[Synth] Looped sample with offset at or past mid-file end stays silent across blocks")
{
    sfz::Synth synth;
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(64);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    const auto checkSilent = [&]() {
        for (int i = 0; i < 20; ++i) {
            synth.renderBlock(buffer);
            for (unsigned j = 0; j < buffer.getNumFrames(); ++j) {
                REQUIRE(buffer.getSample(0, j) == 0.0f);
                REQUIRE(buffer.getSample(1, j) == 0.0f);
            }
        }
        REQUIRE(synth.getNumActiveVoices() == 0);
    };

    SECTION("offset == sampleEnd on loop_continuous with long release")
    {
        synth.loadSfzString(testFile("offset_eq_end_loop.sfz"), R"(
            <region> sample=looped_flute.wav end=500 offset=500 ampeg_release=0.5 loop_mode=loop_continuous loop_start=100 loop_end=200
        )");
        synth.noteOn(0, 60, 100);
        checkSilent();
    }

    SECTION("offset > sampleEnd on loop_continuous with long release does not wrap on block 2")
    {
        synth.loadSfzString(testFile("offset_gt_end_loop.sfz"), R"(
            <region> sample=looped_flute.wav end=500 offset=1000 ampeg_release=0.5 loop_mode=loop_continuous loop_start=100 loop_end=200
        )");
        synth.noteOn(0, 60, 100);
        checkSilent();
    }
}

static int blocksUntilSilent(float minimumNoteDuration)
{
    sfz::Synth synth;
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(480);
    synth.setMinimumNoteDuration(minimumNoteDuration);
    synth.loadSfzString(testFilesDir(), "<region> sample=*sine ampeg_release=0");
    sfz::AudioBuffer<float> buffer { 2, 480 };
    synth.noteOn(0, 60, 100);
    synth.noteOff(10, 60, 0);
    for (int i = 0; i < 100; ++i) {
        synth.renderBlock(buffer);
        if (synth.getNumActiveVoices() == 0)
            return i;
    }
    return -1;
}

static int64_t firstAudibleSample(const std::string& sfz, bool playing, int beatsPerBar = 4)
{
    sfz::Synth synth;
    synth.setSampleRate(48000);
    synth.setSamplesPerBlock(480);
    synth.loadSfzString(testFilesDir(), sfz);
    synth.bpmTempo(0, 120); // 0.5 s per beat, 24000 samples per beat
    synth.timeSignature(0, beatsPerBar, 4);
    synth.timePosition(0, 0, 2.0); // host position at beat 2
    synth.playbackState(0, playing ? 1 : 0);
    sfz::AudioBuffer<float> buffer { 2, 480 };
    synth.renderBlock(buffer); // let the beat clock reach beat 2
    synth.noteOn(0, 60, 100);
    for (int i = 0; i < 500; ++i) {
        synth.renderBlock(buffer);
        for (unsigned j = 0; j < buffer.getNumFrames(); ++j) {
            if (std::abs(buffer.getSample(0, j)) > 1e-4f)
                return int64_t(i) * 480 + j;
        }
    }
    return -1;
}

TEST_CASE("[Synth] sync_beats and sync_offset postpone playback to the beat grid")
{
    // note-on lands at beat 2 + 480/24000; at 120 bpm one beat is 24000 samples
    constexpr int64_t beat = 24000;
    constexpr int64_t posOffset = 480;

    SECTION("No sync starts immediately")
    {
        const int64_t first = firstAudibleSample("<region> sample=*sine", true);
        REQUIRE(first >= 0);
        REQUIRE(first < 2 * 480);
    }

    SECTION("sync_beats=4 from beat ~2 waits until beat 4")
    {
        const int64_t first = firstAudibleSample("<region> sample=*sine sync_beats=4", true);
        const int64_t expected = (4 * beat) - (2 * beat + posOffset);
        REQUIRE(first >= expected - 480);
        REQUIRE(first <= expected + 480);
    }

    SECTION("sync_offset shifts the grid target")
    {
        const int64_t first = firstAudibleSample("<region> sample=*sine sync_beats=4 sync_offset=1", true);
        const int64_t expected = (5 * beat) - (2 * beat + posOffset);
        REQUIRE(first >= expected - 480);
        REQUIRE(first <= expected + 480);
    }

    SECTION("No sync when the transport is stopped")
    {
        const int64_t first = firstAudibleSample("<region> sample=*sine sync_beats=4", false);
        REQUIRE(first >= 0);
        REQUIRE(first < 2 * 480);
    }
}

TEST_CASE("[Synth] Minimum note duration")
{
    sfz::Synth synth;
    REQUIRE( synth.getMinimumNoteDuration() == 0.0f );
    synth.setMinimumNoteDuration(-1.0f);
    REQUIRE( synth.getMinimumNoteDuration() == 0.0f );
    synth.setMinimumNoteDuration(0.1f);
    REQUIRE( synth.getMinimumNoteDuration() == 0.1f );

    // With 100 ms at 48 kHz, a note released after 10 samples has its
    // release postponed by about 10 blocks of 480 samples
    const int baseline = blocksUntilSilent(0.0f);
    REQUIRE( baseline >= 0 );
    const int postponed = blocksUntilSilent(0.1f);
    REQUIRE( postponed - baseline >= 8 );
    REQUIRE( postponed - baseline <= 11 );
    // A note longer than the minimum is not affected
    REQUIRE( blocksUntilSilent(0.0001f) == baseline );
}

TEST_CASE("[Synth] The buffer pool does not run dry with crossfades and an amplitude LFO")
{
    sfz::Synth synth;
    synth.setLogBufferingEnabled(true);
    synth.loadSfzString(testFile("buffer_pool.sfz"), R"(
        <region> sample=*noise
        xfin_locc1=0 xfin_hicc1=64 xfout_locc1=64 xfout_hicc1=127
        amplfo_freq=5 amplfo_depth=3 gain_cc1=24
    )");

    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.noteOn(0, 60, 100);
    for (int i = 0; i < 10; ++i) {
        synth.cc(0, 1, 16 + 8 * i);
        synth.renderBlock(buffer);
    }
    REQUIRE( synth.getNumActiveVoices() == 1 );

    std::vector<std::string> warnings;
    const auto sink = [](void* data, const sfizz_log_record_t* record) {
        if (record->level == SFIZZ_LOG_WARNING)
            static_cast<std::vector<std::string>*>(data)->emplace_back(record->text, record->length);
    };
    synth.pumpLog(sink, &warnings);
    for (const auto& warning : warnings)
        REQUIRE( warning.find("No free buffers") == std::string::npos );
}

TEST_CASE("[Synth] hint_sustain_cancels_release only lasts for its file")
{
    sfz::Synth synth;
    const sfz::SynthConfig& config = synth.getResources().getSynthConfig();
    REQUIRE(!config.sustainCancelsRelease);

    synth.loadSfzString(testFile("sustain_cancels_a.sfz"), R"(
        <control> hint_sustain_cancels_release=1
        <region> sample=*sine
    )");
    renderOneBlock(synth);
    REQUIRE(config.sustainCancelsRelease);

    // A file without the hint goes back to the default
    synth.loadSfzString(testFile("sustain_cancels_b.sfz"), "<region> sample=*sine");
    renderOneBlock(synth);
    REQUIRE(!config.sustainCancelsRelease);

    // ...or to what the host set
    synth.setSustainCancelsRelease(true);
    synth.loadSfzString(testFile("sustain_cancels_c.sfz"), R"(
        <control> hint_sustain_cancels_release=0
        <region> sample=*sine
    )");
    renderOneBlock(synth);
    REQUIRE(!config.sustainCancelsRelease);
    synth.loadSfzString(testFile("sustain_cancels_b.sfz"), "<region> sample=*sine");
    renderOneBlock(synth);
    REQUIRE(config.sustainCancelsRelease);
}
