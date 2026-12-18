// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Tests for Synth::unrandomizeRegions().

#include "TestHelpers.h"
#include "sfizz/LFOCommon.h"
#include "sfizz/Region.h"
#include "sfizz/Synth.h"
#include "Catch.h"

using namespace sfz;

TEST_CASE("[Synth] Unrandomize regions clears random modulation depths")
{
    Synth synth;
    synth.loadSfzString("/tests/unrandomize.sfz", R"(
        <region> sample=*sine
        delay_random=1.5 offset_random=100 amp_random=2.0 pitch_random=50
        fil1_random=30 cutoff2_random=20
    )");

    REQUIRE(synth.getNumRegions() == 1);
    const Region* region = synth.getRegionView(0);
    REQUIRE(region->delayRandom != 0.0f);
    REQUIRE(region->offsetRandom != 0);
    REQUIRE(region->ampRandom != 0.0f);
    REQUIRE(region->pitchRandom != 0.0f);

    synth.unrandomizeRegions();

    REQUIRE(region->delayRandom == 0.0f);
    REQUIRE(region->offsetRandom == 0);
    REQUIRE(region->ampRandom == 0.0f);
    REQUIRE(region->pitchRandom == 0.0f);

    for (const auto& filter : region->filters)
        REQUIRE(filter.random == 0.0f);
}

TEST_CASE("[Synth] Unrandomize regions widens the random range")
{
    Synth synth;
    synth.loadSfzString("/tests/unrandomize.sfz", R"(
        <region> sample=*sine lorand=0.2 hirand=0.8
    )");

    REQUIRE(synth.getNumRegions() == 1);
    const Region* region = synth.getRegionView(0);
    REQUIRE(region->randRange.getStart() != 0.0f);
    REQUIRE(region->randRange.getEnd() != 1.0f);

    synth.unrandomizeRegions();

    REQUIRE(region->randRange.getStart() == 0.0f);
    REQUIRE(region->randRange.getEnd() == 1.0f);
}

TEST_CASE("[Synth] Unrandomize regions fixes the oscillator phase")
{
    Synth synth;
    synth.loadSfzString("/tests/unrandomize.sfz", R"(
        <region> sample=*sine oscillator=on oscillator_phase=-1
    )");

    REQUIRE(synth.getNumRegions() == 1);
    const Region* region = synth.getRegionView(0);
    REQUIRE(region->oscillatorPhase < 0.0f);

    synth.unrandomizeRegions();

    REQUIRE(region->oscillatorPhase == 0.0f);
}

TEST_CASE("[Synth] Unrandomize regions keeps a fixed oscillator phase")
{
    Synth synth;
    synth.loadSfzString("/tests/unrandomize.sfz", R"(
        <region> sample=*sine oscillator=on oscillator_phase=0.5
    )");

    REQUIRE(synth.getNumRegions() == 1);
    const Region* region = synth.getRegionView(0);
    REQUIRE(region->oscillatorPhase == 0.5f);

    synth.unrandomizeRegions();

    REQUIRE(region->oscillatorPhase == 0.5f);
}

TEST_CASE("[Synth] Unrandomize regions replaces random LFO waves")
{
    Synth synth;
    synth.loadSfzString("/tests/unrandomize.sfz", R"(
        <region> sample=*sine
        lfo1_wave=12 amplfo_wave=12 pitchlfo_wave=12 fillfo_wave=12
    )");

    REQUIRE(synth.getNumRegions() == 1);
    const Region* region = synth.getRegionView(0);

    synth.unrandomizeRegions();

    for (const auto& lfo : region->lfos) {
        for (const auto& sub : lfo.sub)
            REQUIRE(sub.wave != LFOWave::RandomSH);
    }

    if (region->amplitudeLFO) {
        for (const auto& sub : region->amplitudeLFO->sub)
            REQUIRE(sub.wave != LFOWave::RandomSH);
    }

    if (region->pitchLFO) {
        for (const auto& sub : region->pitchLFO->sub)
            REQUIRE(sub.wave != LFOWave::RandomSH);
    }

    if (region->filterLFO) {
        for (const auto& sub : region->filterLFO->sub)
            REQUIRE(sub.wave != LFOWave::RandomSH);
    }
}

TEST_CASE("[Synth] Unrandomize regions keeps deterministic LFO waves")
{
    Synth synth;
    synth.loadSfzString("/tests/unrandomize.sfz", R"(
        <region> sample=*sine lfo1_wave=1 lfo2_wave=7
    )");

    REQUIRE(synth.getNumRegions() == 1);
    const Region* region = synth.getRegionView(0);

    synth.unrandomizeRegions();

    REQUIRE(region->lfos.size() == 2);
    REQUIRE(region->lfos[0].sub[0].wave == LFOWave::Sine);
    REQUIRE(region->lfos[1].sub[0].wave == LFOWave::Saw);
}
