// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "TestHelpers.h"
#include "sfizz/MidiState.h"
#include "sfizz/Region.h"
#include "sfizz/Layer.h"
#include "sfizz/SfzHelpers.h"
#include "sfizz/modulations/ModId.h"
#include "sfizz/modulations/ModKey.h"
#include "Catch.h"
#include <stdexcept>
using namespace Catch::literals;
using namespace sfz::literals;
using namespace sfz;

TEST_CASE("[Direct Region Tests] amp_velcurve")
{
    Region region { 0 };
    region.parseOpcode({ "amp_velcurve_6", "0.4" });
    REQUIRE(region.velocityPoints.back() == std::pair<uint8_t, float>(6, 0.4f));
    region.parseOpcode({ "amp_velcurve_127", "-1.0" });
    REQUIRE(region.velocityPoints.back() == std::pair<uint8_t, float>(127, -1.0f));
    region.parseOpcode({ "amp_velcurve_008", "0.3" });
    REQUIRE(region.velocityPoints.back() == std::pair<uint8_t, float>(8, 0.3f));
    region.parseOpcode({ "amp_velcurve_064", "0.9" });
    REQUIRE(region.velocityPoints.back() == std::pair<uint8_t, float>(64, 0.9f));
}

TEST_CASE("[Direct Region Tests] Release and release key")
{
    MidiState midiState;
    Region region { 0 };
    region.parseOpcode({ "lokey", "63" });
    region.parseOpcode({ "hikey", "65" });
    region.parseOpcode({ "sample", "*sine" });
    SECTION("Release key without sustain")
    {
        region.parseOpcode({ "trigger", "release_key" });
        Layer layer { region, midiState };
        layer.delayedSustainReleases_.reserve(config::delayedReleaseVoices);
        midiState.ccEvent(0, 64, 0.0f);
        layer.updateCCState(64, 0.0f);
        REQUIRE( !layer.registerNoteOn(63, 0.5f, 0.0f) );
        REQUIRE( layer.registerNoteOff(63, 0.5f, 0.0f) );
    }
    SECTION("Release key with sustain")
    {
        region.parseOpcode({ "trigger", "release_key" });
        Layer layer { region, midiState };
        layer.delayedSustainReleases_.reserve(config::delayedReleaseVoices);
        midiState.ccEvent(0, 64, 1.0f);
        layer.updateCCState(64, 1.0f);
        REQUIRE( !layer.registerNoteOn(63, 0.5f, 0.0f) );
        REQUIRE( layer.registerNoteOff(63, 0.5f, 0.0f) );
    }

    SECTION("Release without sustain")
    {
        region.parseOpcode({ "trigger", "release" });
        Layer layer { region, midiState };
        layer.delayedSustainReleases_.reserve(config::delayedReleaseVoices);
        midiState.ccEvent(0, 64, 0.0f);
        layer.updateCCState(64, 0.0f);
        REQUIRE( !layer.registerNoteOn(63, 0.5f, 0.0f) );
        REQUIRE( layer.registerNoteOff(63, 0.5f, 0.0f) );
    }

    SECTION("Release with sustain")
    {
        region.parseOpcode({ "trigger", "release" });
        Layer layer { region, midiState };
        layer.delayedSustainReleases_.reserve(config::delayedReleaseVoices);
        midiState.ccEvent(0, 64, 1.0f);
        layer.updateCCState(64, 1.0f);
        midiState.noteOnEvent(0, 63, 0.5f);
        REQUIRE( !layer.registerNoteOn(63, 0.5f, 0.0f) );
        REQUIRE( !layer.registerNoteOff(63, 0.5f, 0.0f) );
        REQUIRE( layer.delayedSustainReleases_.size() == 1 );
        std::vector<std::pair<int, float>> expected = {
            { 63, 0.5f }
        };
        REQUIRE( layer.delayedSustainReleases_ == expected );
    }

    SECTION("Release with sustain and 2 notes")
    {
        region.parseOpcode({ "trigger", "release" });
        Layer layer { region, midiState };
        layer.delayedSustainReleases_.reserve(config::delayedReleaseVoices);
        midiState.ccEvent(0, 64, 1.0f);
        layer.updateCCState(64, 1.0f);
        midiState.noteOnEvent(0, 63, 0.5f);
        REQUIRE( !layer.registerNoteOn(63, 0.5f, 0.0f) );
        midiState.noteOnEvent(0, 64, 0.6f);
        REQUIRE( !layer.registerNoteOn(64, 0.6f, 0.0f) );
        REQUIRE( !layer.registerNoteOff(63, 0.0f, 0.0f) );
        REQUIRE( !layer.registerNoteOff(64, 0.2f, 0.0f) );
        REQUIRE( layer.delayedSustainReleases_.size() == 2 );
        std::vector<std::pair<int, float>> expected = {
            { 63, 0.5f },
            { 64, 0.6f }
        };
        REQUIRE( layer.delayedSustainReleases_ == expected );
    }

    SECTION("Release with sustain and 2 notes but 1 outside")
    {
        region.parseOpcode({ "trigger", "release" });
        Layer layer { region, midiState };
        layer.delayedSustainReleases_.reserve(config::delayedReleaseVoices);
        midiState.ccEvent(0, 64, 1.0f);
        layer.updateCCState(64, 1.0f);
        midiState.noteOnEvent(0, 63, 0.5f);
        REQUIRE( !layer.registerNoteOn(63, 0.5f, 0.0f) );
        midiState.noteOnEvent(0, 66, 0.6f);
        REQUIRE( !layer.registerNoteOn(66, 0.6f, 0.0f) );
        REQUIRE( !layer.registerNoteOff(63, 0.0f, 0.0f) );
        REQUIRE( !layer.registerNoteOff(66, 0.2f, 0.0f) );
        REQUIRE( layer.delayedSustainReleases_.size() == 1 );
        std::vector<std::pair<int, float>> expected = {
            { 63, 0.5f }
        };
        REQUIRE( layer.delayedSustainReleases_ == expected );
    }
}

TEST_CASE("[Direct Region Tests] Enharmonic note names")
{
    Region region { 0 };

    SECTION("lokey accepts enharmonic note names")
    {
        REQUIRE( region.parseOpcode({ "lokey", "b#4" }) == Region::ParseResult::Ok );
        REQUIRE( region.keyRange.getStart() == 72 );
        REQUIRE( region.parseOpcode({ "lokey", "e#4" }) == Region::ParseResult::Ok );
        REQUIRE( region.keyRange.getStart() == 65 );
        REQUIRE( region.parseOpcode({ "lokey", "cb4" }) == Region::ParseResult::Ok );
        REQUIRE( region.keyRange.getStart() == 59 );
        REQUIRE( region.parseOpcode({ "lokey", "fb4" }) == Region::ParseResult::Ok );
        REQUIRE( region.keyRange.getStart() == 64 );
    }

    SECTION("hikey accepts enharmonic note names without muting the region")
    {
        REQUIRE( region.parseOpcode({ "hikey", "b#4" }) == Region::ParseResult::Ok );
        REQUIRE( region.keyRange.getEnd() == 72 );
        REQUIRE( region.triggerOnNote );
        REQUIRE( region.parseOpcode({ "hikey", "e#4" }) == Region::ParseResult::Ok );
        REQUIRE( region.keyRange.getEnd() == 65 );
        REQUIRE( region.triggerOnNote );
        REQUIRE( region.parseOpcode({ "hikey", "cb4" }) == Region::ParseResult::Ok );
        REQUIRE( region.keyRange.getEnd() == 59 );
        REQUIRE( region.triggerOnNote );
        REQUIRE( region.parseOpcode({ "hikey", "fb4" }) == Region::ParseResult::Ok );
        REQUIRE( region.keyRange.getEnd() == 64 );
        REQUIRE( region.triggerOnNote );
    }

    SECTION("pitch_keycenter accepts enharmonic note names")
    {
        REQUIRE( region.parseOpcode({ "pitch_keycenter", "b#4" }) == Region::ParseResult::Ok );
        REQUIRE( region.pitchKeycenter == 72 );
        REQUIRE( region.parseOpcode({ "pitch_keycenter", "e#4" }) == Region::ParseResult::Ok );
        REQUIRE( region.pitchKeycenter == 65 );
        REQUIRE( region.parseOpcode({ "pitch_keycenter", "cb4" }) == Region::ParseResult::Ok );
        REQUIRE( region.pitchKeycenter == 59 );
        REQUIRE( region.parseOpcode({ "pitch_keycenter", "fb4" }) == Region::ParseResult::Ok );
        REQUIRE( region.pitchKeycenter == 64 );
    }

    SECTION("enharmonic note names match their canonical equivalent")
    {
        Region enharmonic { 0 };
        Region canonical { 0 };
        REQUIRE( enharmonic.parseOpcode({ "lokey", "b#4" }) == Region::ParseResult::Ok );
        REQUIRE( canonical.parseOpcode({ "lokey", "c5" }) == Region::ParseResult::Ok );
        REQUIRE( enharmonic.parseOpcode({ "hikey", "cb4" }) == Region::ParseResult::Ok );
        REQUIRE( canonical.parseOpcode({ "hikey", "b3" }) == Region::ParseResult::Ok );
        REQUIRE( enharmonic.parseOpcode({ "pitch_keycenter", "fb4" }) == Region::ParseResult::Ok );
        REQUIRE( canonical.parseOpcode({ "pitch_keycenter", "e4" }) == Region::ParseResult::Ok );
        REQUIRE( enharmonic.keyRange == canonical.keyRange );
        REQUIRE( enharmonic.pitchKeycenter == canonical.pitchKeycenter );
    }
}

TEST_CASE("[Direct Region Tests] Note name parse failures")
{
    Region region { 0 };

    SECTION("unparseable note names report an unknown value")
    {
        REQUIRE( region.parseOpcode({ "lokey", "bogus" }) == Region::ParseResult::UnknownValue );
        REQUIRE( region.parseOpcode({ "hikey", "bogus" }) == Region::ParseResult::UnknownValue );
        REQUIRE( region.parseOpcode({ "key", "bogus" }) == Region::ParseResult::UnknownValue );
        REQUIRE( region.parseOpcode({ "pitch_keycenter", "bogus" }) == Region::ParseResult::UnknownValue );
        REQUIRE( region.parseOpcode({ "amp_keycenter", "bogus" }) == Region::ParseResult::UnknownValue );
        REQUIRE( region.parseOpcode({ "sw_down", "bogus" }) == Region::ParseResult::UnknownValue );
        REQUIRE( region.parseOpcode({ "xfin_lokey", "bogus" }) == Region::ParseResult::UnknownValue );
        REQUIRE( region.parseOpcode({ "fil1_keycenter", "bogus" }) == Region::ParseResult::UnknownValue );
        REQUIRE( region.parseOpcode({ "eq1_keycenter", "bogus" }) == Region::ParseResult::UnknownValue );
    }

    SECTION("numeric sentinels keep their silent fail-soft behavior")
    {
        REQUIRE( region.parseOpcode({ "lokey", "-1" }) == Region::ParseResult::Ok );
        REQUIRE( region.keyRange.getStart() == 0 );
        REQUIRE( region.parseOpcode({ "hikey", "-1" }) == Region::ParseResult::Ok );
        REQUIRE( !region.triggerOnNote );
        REQUIRE( region.parseOpcode({ "key", "-1" }) == Region::ParseResult::Ok );
        REQUIRE( !region.triggerOnNote );
    }
}
