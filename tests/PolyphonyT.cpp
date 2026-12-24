// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/Synth.h"
#include "sfizz/SfzHelpers.h"
#include "TestHelpers.h"
#include <absl/algorithm/container.h>
#include <absl/strings/str_cat.h>
#include <catch2/generators/catch_generators.hpp>
#include <map>
#include "Catch.h"

// Need these for the introspection of Synth
#include "sfizz/PolyphonyGroup.h"
#include "sfizz/RegionSet.h"

using namespace Catch::literals;
using namespace sfz::literals;

TEST_CASE("[Polyphony] Polyphony in hierarchy")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <region> key=61 sample=*sine polyphony=2
        <group> polyphony=2
        <region> key=62 sample=*sine
        <master> polyphony=3
        <region> key=63 sample=*sine
        <region> key=63 sample=*sine
        <region> key=63 sample=*sine
        <group> polyphony=4
        <region> key=64 sample=*sine polyphony=5
        <region> key=64 sample=*sine
        <region> key=64 sample=*sine
        <region> key=64 sample=*sine
    )");
    REQUIRE( synth.getRegionView(0)->polyphony == 2 );
    REQUIRE( synth.getRegionSetView(0)->getPolyphonyLimit() == 2 );
    REQUIRE( synth.getRegionView(1)->polyphony == 2 );
    REQUIRE( synth.getRegionSetView(1)->getPolyphonyLimit() == 3 );
    REQUIRE( synth.getRegionSetView(1)->getRegions()[0]->polyphony == 3 );
    REQUIRE( synth.getRegionSetView(2)->getPolyphonyLimit() == 4 );
    REQUIRE( synth.getRegionSetView(2)->getRegions()[0]->polyphony == 5 );
    REQUIRE( synth.getRegionSetView(2)->getRegions()[1]->polyphony == 4 );
}

TEST_CASE("[Polyphony] Polyphony groups")
{
    sfz::Synth synth;
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <group> polyphony=2
        <region> key=62 sample=*sine
        <group> group=1 polyphony=3
        <region> key=63 sample=*sine
        <region> key=63 sample=*sine group=2 polyphony=4
        <region> key=63 sample=*sine group=4 polyphony=5
        <group> group=4
        <region> key=62 sample=*sine
    )");
    REQUIRE( synth.getNumPolyphonyGroups() == 4 );
    REQUIRE( synth.getNumRegions() == 5 );
    REQUIRE( synth.getRegionView(0)->group == 0 );
    REQUIRE( synth.getRegionView(1)->group == 1 );
    REQUIRE( synth.getRegionView(2)->group == 2 );
    REQUIRE( synth.getRegionView(3)->group == 4 );
    REQUIRE( synth.getRegionView(3)->polyphony == 5 );
    REQUIRE( synth.getRegionView(4)->group == 4 );
    REQUIRE( synth.getPolyphonyGroupView(1)->getPolyphonyLimit() == 3 );
    REQUIRE( synth.getPolyphonyGroupView(2)->getPolyphonyLimit() == 4 );
    REQUIRE( !synth.getPolyphonyGroupView(3) );
    REQUIRE( synth.getPolyphonyGroupView(4)->getPolyphonyLimit() == 5 );
}

TEST_CASE("[Polyphony] group polyphony limits")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <group> group=1 polyphony=2
        <region> sample=*sine key=65
    )");
    synth.noteOn(0, 65, 64);
    synth.noteOn(1, 65, 64);
    synth.noteOn(2, 65, 64);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 3 );
    REQUIRE( numPlayingVoices(synth) == 2 ); // One is releasing
}

TEST_CASE("[Polyphony] Hierarchy polyphony limits")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <group> polyphony=2
        <region> sample=*sine key=65
    )");
    synth.noteOn(0, 65, 64);
    synth.noteOn(1, 65, 64);
    synth.noteOn(2, 65, 64);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 3 );
    REQUIRE( numPlayingVoices(synth) == 2 ); // One is releasing
}

TEST_CASE("[Polyphony] Hierarchy polyphony limits (group)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <group> polyphony=2
        <region> sample=*sine key=65
    )");
    synth.noteOn(0, 65, 64);
    synth.noteOn(1, 65, 64);
    synth.noteOn(2, 65, 64);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 3 );
    REQUIRE( numPlayingVoices(synth) == 2 ); // One is releasing
}

TEST_CASE("[Polyphony] Hierarchy polyphony limits (master)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <master> polyphony=2
        <group> polyphony=5
        <region> sample=*sine key=65
    )");
    synth.noteOn(0, 65, 64);
    synth.noteOn(1, 65, 64);
    synth.noteOn(2, 65, 64);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 3 );
    REQUIRE( numPlayingVoices(synth) == 2 ); // One is releasing
}

TEST_CASE("[Polyphony] Hierarchy polyphony limits (limit in another master)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <master> polyphony=2
        <region> sample=*saw key=65
        <master>
        <group> polyphony=5
        <region> sample=*sine key=66
    )");
    synth.noteOn(0, 65, 64);
    synth.noteOn(1, 65, 64);
    synth.noteOn(2, 65, 64);
    synth.noteOn(3, 66, 64);
    synth.noteOn(4, 66, 64);
    synth.noteOn(5, 66, 64);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 6);
    REQUIRE( numPlayingVoices(synth) == 5); // One is releasing
}

TEST_CASE("[Polyphony] Hierarchy polyphony limits (global)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <global> polyphony=2
        <group> polyphony=5
        <region> sample=*sine key=65
    )");
    synth.noteOn(0, 65, 64);
    synth.noteOn(1, 65, 64);
    synth.noteOn(2, 65, 64);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 3 );
    REQUIRE( numPlayingVoices(synth) == 2 ); // One is releasing
}

TEST_CASE("[Polyphony] Polyphony in master")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <master> polyphony=2
        <group> group=2
        <region> sample=*sine key=65
        <group> group=3
        <region> sample=*sine key=63
        <master> // Empty master resets the polyphony
        <region> sample=*sine key=61
    )");
    synth.noteOn(0, 65, 64);
    synth.noteOn(1, 65, 64);
    synth.noteOn(2, 65, 64);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 3 );
    REQUIRE( numPlayingVoices(synth) == 2 ); // One is releasing
    synth.allSoundOff();
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0);
    synth.noteOn(0, 63, 64);
    synth.noteOn(1, 63, 64);
    synth.noteOn(2, 63, 64);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 3 );
    REQUIRE( numPlayingVoices(synth) == 2 ); // One is releasing
    synth.allSoundOff();
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 0);
    synth.noteOn(0, 61, 64);
    synth.noteOn(1, 61, 64);
    synth.noteOn(2, 61, 64);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 3 );
    REQUIRE( numPlayingVoices(synth) == 3 );
}


TEST_CASE("[Polyphony] Self-masking")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <region> sample=*sine key=64 note_polyphony=2
    )");
    synth.noteOn(0, 64, 63);
    synth.noteOn(1, 64, 62);
    synth.noteOn(2, 64, 64);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 3 ); // One of these is releasing
    REQUIRE( numPlayingVoices(synth) == 2 );
    REQUIRE( synth.getVoiceView(0)->getTriggerEvent().value == 63_norm);
    REQUIRE(!synth.getVoiceView(0)->offedOrFree());
    REQUIRE( synth.getVoiceView(1)->getTriggerEvent().value == 62_norm);
    REQUIRE( synth.getVoiceView(1)->offedOrFree()); // The lowest velocity voice is the masking candidate
    REQUIRE( synth.getVoiceView(2)->getTriggerEvent().value == 64_norm);
    REQUIRE(!synth.getVoiceView(2)->offedOrFree());
}

TEST_CASE("[Polyphony] Not self-masking")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <region> sample=*sine key=66 note_polyphony=2 note_selfmask=off
    )");
    synth.noteOn(0, 66, 63 );
    synth.noteOn(1, 66, 62 );
    synth.noteOn(2, 66, 64);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 3 ); // One of these is releasing
    REQUIRE( numPlayingVoices(synth) == 2 );
    REQUIRE( synth.getVoiceView(0)->getTriggerEvent().value == 63_norm);
    REQUIRE( synth.getVoiceView(0)->offedOrFree());
    REQUIRE( synth.getVoiceView(1)->getTriggerEvent().value == 62_norm);
    REQUIRE(!synth.getVoiceView(1)->offedOrFree());
    REQUIRE( synth.getVoiceView(2)->getTriggerEvent().value == 64_norm);
    REQUIRE(!synth.getVoiceView(2)->offedOrFree());
}

TEST_CASE("[Polyphony] Self-masking with the exact same velocity")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFilesDir(), R"(
        <region> sample=*sine key=64 note_polyphony=2
    )");
    synth.noteOn(0, 64, 64);
    synth.noteOn(1, 64, 63 );
    synth.noteOn(2, 64, 63 );
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 3 ); // One of these is releasing
    REQUIRE( numPlayingVoices(synth) == 2 );
    REQUIRE( synth.getVoiceView(0)->getTriggerEvent().value == 64_norm);
    REQUIRE(!synth.getVoiceView(0)->offedOrFree());
    REQUIRE( synth.getVoiceView(1)->getTriggerEvent().value == 63_norm);
    REQUIRE( synth.getVoiceView(1)->offedOrFree()); // The first one is the masking candidate since they have the same velocity
    REQUIRE( synth.getVoiceView(2)->getTriggerEvent().value == 63_norm);
    REQUIRE(!synth.getVoiceView(2)->offedOrFree());
}

TEST_CASE("[Polyphony] Self-masking only works from low to high")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <region> sample=*sine key=64 note_polyphony=1
    )");
    synth.noteOn(0, 64, 63 );
    synth.noteOn(1, 64, 62 );
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 2 ); // Both notes are playing
    REQUIRE( numPlayingVoices(synth) == 2 ); // id
    REQUIRE( synth.getVoiceView(0)->getTriggerEvent().value == 63_norm);
    REQUIRE(!synth.getVoiceView(0)->offedOrFree());
    REQUIRE( synth.getVoiceView(1)->getTriggerEvent().value == 62_norm);
    REQUIRE(!synth.getVoiceView(1)->offedOrFree());
}

TEST_CASE("[Polyphony] Note polyphony checks works across regions in the same polyphony group (default)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <region> sample=*saw key=64 note_polyphony=1
        <region> sample=*sine key=64 note_polyphony=1
    )");
    synth.noteOn(0, 64, 62 );
    synth.noteOn(1, 64, 63 );
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 1 );
    REQUIRE( synth.getVoiceView(0)->getTriggerEvent().value == 62_norm);
    REQUIRE( synth.getVoiceView(0)->offedOrFree()); // got killed
    REQUIRE( synth.getVoiceView(1)->getTriggerEvent().value == 62_norm);
    REQUIRE( synth.getVoiceView(1)->offedOrFree()); // got killed
    REQUIRE( synth.getVoiceView(2)->getTriggerEvent().value == 63_norm);
    REQUIRE( synth.getVoiceView(2)->offedOrFree()); // got killed
    REQUIRE( synth.getVoiceView(3)->getTriggerEvent().value == 63_norm);
    REQUIRE(!synth.getVoiceView(3)->offedOrFree());
}

TEST_CASE("[Polyphony] Note polyphony checks works across regions in the same polyphony group (default, with keyswitches)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <global> sw_lokey=36 sw_hikey=37 sw_default=36
        <region> sw_last=36 key=48 note_polyphony=1 sample=*saw
        <region> sw_last=37 key=48 transpose=12 note_polyphony=1 sample=*tri
    )");
    synth.noteOn(0, 48, 63 );
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1);
    synth.cc(1, 64, 127);
    synth.noteOn(2, 37, 127);
    synth.noteOff(3, 37, 0);
    synth.noteOn(4, 48, 64);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 2 );
    REQUIRE( numPlayingVoices(synth) == 1 );
    REQUIRE( synth.getVoiceView(0)->getTriggerEvent().value == 63_norm);
    REQUIRE( synth.getVoiceView(0)->offedOrFree());
    REQUIRE( synth.getVoiceView(1)->getTriggerEvent().value == 64_norm);
    REQUIRE(!synth.getVoiceView(1)->offedOrFree());
}


TEST_CASE("[Polyphony] Note polyphony do not operate across polyphony groups")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <region> group=1 sample=*saw key=64 note_polyphony=1
        <region> group=2 sample=*sine key=64 note_polyphony=1
    )");
    synth.noteOn(0, 64, 62 );
    synth.noteOn(1, 64, 63 );
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 4); // Both notes are playing
    REQUIRE(numPlayingVoices(synth) == 2 );
    REQUIRE( synth.getVoiceView(0)->getTriggerEvent().value == 62_norm);
    REQUIRE( synth.getVoiceView(0)->offedOrFree()); // got killed
    REQUIRE( synth.getVoiceView(1)->getTriggerEvent().value == 62_norm);
    REQUIRE( synth.getVoiceView(1)->offedOrFree()); // got killed
    REQUIRE( synth.getVoiceView(2)->getTriggerEvent().value == 63_norm);
    REQUIRE(!synth.getVoiceView(2)->offedOrFree());
    REQUIRE( synth.getVoiceView(3)->getTriggerEvent().value == 63_norm);
    REQUIRE(!synth.getVoiceView(3)->offedOrFree());
}

TEST_CASE("[Polyphony] Note polyphony do not operate across polyphony groups (with keyswitches)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <global> sw_lokey=36 sw_hikey=37 sw_default=36
        <region> group=1 sw_last=36 key=48 note_polyphony=1 sample=*saw
        <region> group=2 sw_last=37 key=48 transpose=12 note_polyphony=1 sample=*tri
    )");
    synth.noteOn(0, 48, 63 );
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1);
    synth.cc(1, 64, 127);
    synth.noteOn(2, 37, 127);
    synth.noteOff(3, 37, 0);
    synth.noteOn(4, 48, 64);
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 2 );
    REQUIRE(numPlayingVoices(synth) == 2 );
    REQUIRE( synth.getVoiceView(0)->getTriggerEvent().value == 63_norm);
    REQUIRE(!synth.getVoiceView(0)->offedOrFree());
    REQUIRE( synth.getVoiceView(1)->getTriggerEvent().value == 64_norm);
    REQUIRE(!synth.getVoiceView(1)->offedOrFree());
}

TEST_CASE("[Polyphony] Note polyphony operates on release voices")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <region> key=48 note_polyphony=1 sample=*saw trigger=release_key ampeg_attack=1 ampeg_decay=1
    )");
    synth.noteOn(0, 48, 63 );
    synth.noteOff(10, 48, 0 );
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1);
    synth.noteOn(20, 48, 65 );
    synth.noteOff(30, 48, 10 );
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 2 );
    REQUIRE(numPlayingVoices(synth) == 1 );
    REQUIRE( synth.getVoiceView(0)->getTriggerEvent().value == 63_norm);
    REQUIRE( synth.getVoiceView(0)->offedOrFree());
    REQUIRE( synth.getVoiceView(1)->getTriggerEvent().value == 65_norm);
    REQUIRE(!synth.getVoiceView(1)->offedOrFree());
}

TEST_CASE("[Polyphony] Note polyphony operates on release voices (masking works from low to high but takes into account the replaced velocity)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <region> key=48 note_polyphony=1 sample=*saw trigger=release_key ampeg_attack=1 ampeg_decay=1
    )");
    synth.noteOn(0, 48, 63 );
    synth.noteOff(10, 48, 0 );
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 1);
    REQUIRE( numPlayingVoices(synth) == 1 );
    synth.noteOn(20, 48, 61 );
    synth.noteOff(30, 48, 10 );
    synth.renderBlock(buffer);
    REQUIRE( synth.getNumActiveVoices() == 2 );
    REQUIRE( numPlayingVoices(synth) == 2 );
    REQUIRE( synth.getVoiceView(0)->getTriggerEvent().value == 63_norm);
    REQUIRE(!synth.getVoiceView(0)->offedOrFree());
    REQUIRE( synth.getVoiceView(1)->getTriggerEvent().value == 61_norm);
    REQUIRE(!synth.getVoiceView(1)->offedOrFree());
}

TEST_CASE("[Polyphony] Note polyphony operates on release voices and sustain pedal")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <region> key=48 sample=*sine
        <region> key=48 note_polyphony=1 sample=*saw trigger=release ampeg_attack=1 ampeg_decay=1
    )");
    synth.cc(0, 64, 127);
    synth.noteOn(0, 48, 61 );
    synth.noteOff(1, 48, 0 );
    synth.noteOn(2, 48, 62 );
    synth.noteOff(3, 48, 0 );
    synth.noteOn(4, 48, 63 );
    synth.noteOff(5, 48, 0 );
    synth.renderBlock(buffer);
    std::vector<std::string> expectedSamples { "*sine", "*sine", "*sine" };
    REQUIRE( playingSamples(synth) == expectedSamples );
    synth.cc(20, 64, 0);
    synth.renderBlock(buffer);
    std::vector<std::string> expectedSamples2 { "*saw" };
    std::vector<float> expectedVelocities { 63_norm };
    REQUIRE( playingVelocities(synth) == expectedVelocities );
    REQUIRE( playingSamples(synth) == expectedSamples2 );
}

TEST_CASE("[Polyphony] Note polyphony operates on release voices and sustain pedal (masking)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <region> key=48 sample=*sine
        <region> key=48 note_polyphony=1 sample=*saw trigger=release ampeg_attack=1 ampeg_decay=1
    )");
    synth.cc(0, 64, 127);
    synth.noteOn(0, 48, 63 );
    synth.noteOff(1, 48, 0 );
    synth.noteOn(2, 48, 62 );
    synth.noteOff(3, 48, 0 );
    synth.noteOn(4, 48, 61 );
    synth.noteOff(5, 48, 0 );
    synth.renderBlock(buffer);
    std::vector<std::string> expectedSamples { "*sine", "*sine", "*sine" };
    REQUIRE( playingSamples(synth) == expectedSamples );
    synth.cc(20, 64, 0);
    synth.renderBlock(buffer);
    std::vector<std::string> expectedSamples2 { "*saw", "*saw", "*saw" };
    std::vector<float> expectedVelocities { 63_norm, 62_norm, 61_norm };
    REQUIRE( playingSamples(synth) == expectedSamples2 );
    REQUIRE( playingVelocities(synth) == expectedVelocities );
}

TEST_CASE("[Polyphony] Bi-directional choking (with polyphony)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <group> key=60 polyphony=1
        <region> sample=kick.wav loop_mode=one_shot
        <region> sample=snare.wav trigger=release
    )");
    synth.noteOn(0, 60, 63 );
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "kick.wav" } );
    synth.noteOff(10, 60, 63 );
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "snare.wav" } );
    synth.noteOn(20, 60, 63 );
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "kick.wav" } );
}

TEST_CASE("[Polyphony] Bi-directional choking (with note_polyphony)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <group> key=60 note_polyphony=1
        <region> sample=kick.wav loop_mode=one_shot
        <region> sample=snare.wav trigger=release
    )");
    synth.noteOn(0, 60, 63 );
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "kick.wav" } );
    synth.noteOff(10, 60, 63 );
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "snare.wav" } );
    synth.noteOn(20, 60, 63 );
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "kick.wav" } );
}

TEST_CASE("[Polyphony] Choke long release tails")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <region> sample=*saw ampeg_attack=0.1 ampeg_release=10 polyphony=1
    )");
    int attackBlocks = static_cast<int>(0.1f / synth.getSamplesPerBlock() * 48000.0f) + 1;
    synth.noteOn(0, 60, 63 );
    for (int i = 0; i < attackBlocks; ++i)
        synth.renderBlock(buffer);
    synth.noteOff(10, 60, 63 );
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 0 ); // Released
    REQUIRE( numActiveVoices(synth) == 1 );
    synth.noteOn(0, 60, 63 );
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 1 ); // Not released, attack phase
    REQUIRE( numActiveVoices(synth) == 1 );
}

TEST_CASE("[Polyphony] Choke long release tails with note_polyphony")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <region> sample=*saw ampeg_attack=0.1 ampeg_release=10 note_polyphony=1
    )");
    int attackBlocks = static_cast<int>(0.1f / synth.getSamplesPerBlock() * 48000.0f) + 1;
    synth.noteOn(0, 60, 63 );
    for (int i = 0; i < attackBlocks; ++i)
        synth.renderBlock(buffer);
    synth.noteOff(10, 60, 63 );
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 0 ); // Released
    REQUIRE( numActiveVoices(synth) == 1 );
    synth.noteOn(0, 60, 63 );
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 1 ); // Not released, attack phase
    REQUIRE( numActiveVoices(synth) == 1 );
}

TEST_CASE("[Polyphony] Choke same group and note if the region is switched off (e.g. by a CC switch)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    const bool cakewalk = GENERATE(false, true);
    CAPTURE(cakewalk);
    synth.loadSfzString(testFile("polyphony.sfz"), absl::StrCat(
        cakewalk ? "<control> hint_self_choke=cakewalk\n" : "",
        R"(
        <global> group=1 off_by=1
        <region> locc1=0 hicc1=63 sample=*saw
        <region> locc1=64 hicc1=127 sample=*sine
    )"));
    synth.noteOn(0, 60, 63 );
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*saw" } );
    synth.cc(0, 1, 127);
    synth.noteOn(0, 60, 63 );
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*sine" } );
}

TEST_CASE("[Polyphony] Same-note retrigger in a self-choke group chokes the previous voice, unless cakewalk")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    const bool cakewalk = GENERATE(false, true);
    CAPTURE(cakewalk);
    synth.loadSfzString(testFile("polyphony.sfz"), absl::StrCat(
        cakewalk ? "<control> hint_self_choke=cakewalk\n" : "",
        R"(
        <region> group=3 off_by=3 sample=*sine key=35 off_mode=normal ampeg_release=10
    )"));
    synth.noteOn(0, 35, 100);
    synth.renderBlock(buffer);
    REQUIRE( numPlayingVoices(synth) == 1 );
    synth.noteOn(0, 35, 100);
    synth.renderBlock(buffer);
    REQUIRE( activeSamples(synth).size() == 2 );
    REQUIRE( numPlayingVoices(synth) == (cakewalk ? 2 : 1) );
    synth.noteOn(0, 35, 100);
    synth.renderBlock(buffer);
    REQUIRE( activeSamples(synth).size() == 3 );
    REQUIRE( numPlayingVoices(synth) == (cakewalk ? 3 : 1) );
}

TEST_CASE("[Polyphony] Choking on poly-aftertouch respects the note number")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyat_choke.sfz"), R"(
        <region> key=55 group=1 off_by=2 sample=*saw
        <region> key=55 group=2 on_locc130=127 on_hicc130=127 trigger=release sample=*sine
    )");
    synth.noteOn(0, 55, 63 );
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*saw" } );
    synth.hdPolyAftertouch(0, 54, 1.0f);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*saw" } );
    synth.hdPolyAftertouch(0, 57, 1.0f);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*saw" } );
    synth.hdPolyAftertouch(0, 55, 1.0f);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*sine"} );
    synth.hdPolyAftertouch(0, 55, 0.0f);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "*sine"} );
}

TEST_CASE("[Polyphony] A note coming at the same time as another can choke it")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <region> key=69 off_by=2 off_mode=normal tune=-3200 ampeg_release=1 sample=snare.wav
        <region> key=81 group=2 sample=kick.wav
    )");
    synth.noteOn(1, 69, 63);
    synth.noteOn(1, 81, 127);
    synth.renderBlock(buffer);
    REQUIRE( activeSamples(synth) == std::vector<std::string> { "snare.wav", "kick.wav" } );
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "kick.wav" } );
}

TEST_CASE("[Polyphony] A note coming one sample after another note can choke it")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <region> key=69 off_by=2 off_mode=normal tune=-3200 ampeg_release=1 sample=snare.wav
        <region> key=81 group=2 sample=kick.wav
    )");
    synth.noteOn(1, 69, 63);
    synth.noteOn(2, 81, 127);
    synth.renderBlock(buffer);
    REQUIRE( activeSamples(synth) == std::vector<std::string> { "snare.wav", "kick.wav" } );
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "kick.wav" } );
}

TEST_CASE("[Polyphony] A note coming one sample before another note cannot choke it")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(testFile("polyphony.sfz"), R"(
        <region> key=69 off_by=2 off_mode=normal tune=-3200 ampeg_release=1 sample=snare.wav
        <region> key=81 group=2 sample=kick.wav
    )");
    synth.noteOn(1, 81, 127);
    synth.noteOn(2, 69, 63);
    synth.renderBlock(buffer);
    REQUIRE( playingSamples(synth) == std::vector<std::string> { "kick.wav", "snare.wav" } );
}

namespace {
// The keys of the voices which are neither released nor stolen, by sample
std::map<std::string, std::vector<int>> heldKeys(const sfz::Synth& synth)
{
    std::map<std::string, std::vector<int>> keys;
    for (const sfz::Voice* voice : synth.getActiveVoices()) {
        if (!voice->released() && !voice->offedOrFree())
            keys[voice->getRegion()->sampleId.filename()].push_back(voice->getTriggerEvent().number);
    }

    for (auto& k : keys)
        std::sort(k.second.begin(), k.second.end());

    return keys;
}
}

TEST_CASE("[Polyphony] Release voices yield to held notes at the engine polyphony")
{
    // A chord at the polyphony limit, three of its notes let go: each starts
    // a release voice, which takes the oldest voice, a held note, when
    // release voices don't yield. When they do, the first one takes a released
    // note, and each of the next ones the release voice before it.
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.setNumVoices(8);
    const bool yield = GENERATE(false, true);
    CAPTURE(yield);
    REQUIRE(synth.loadSfzString(fs::current_path() / "tests/TestFiles/release_yield.sfz", absl::StrCat(R"(
        <control> hint_release_voices_yield=)", yield ? "1" : "0", R"(
        <region> lokey=60 hikey=80 sample=*sine ampeg_release=5
        <region> lokey=60 hikey=80 sample=*saw trigger=release ampeg_release=5
    )")));

    for (int key = 60; key < 68; ++key)
        synth.noteOn(0, key, 100);

    synth.renderBlock(buffer);
    for (int key = 65; key < 68; ++key)
        synth.noteOff(10, key, 0);

    synth.renderBlock(buffer);
    using Keys = std::map<std::string, std::vector<int>>;
    if (yield)
        REQUIRE(heldKeys(synth) == Keys { { "*sine", { 60, 61, 62, 63, 64 } }, { "*saw", { 67 } } });
    else
        REQUIRE(heldKeys(synth) == Keys { { "*sine", { 63, 64 } }, { "*saw", { 65, 66, 67 } } });
}

TEST_CASE("[Polyphony] A release voice which finds only held notes does not start when release voices yield")
{
    TempDir tempDir { "sfizz_release_yield" };
    REQUIRE(writeMonoFloatWav(tempDir.path / "long.wav", std::vector<float>(48000 * 4, 0.5f), 48000));

    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.setNumVoices(4);
    const bool yield = GENERATE(false, true);
    CAPTURE(yield);
    REQUIRE(synth.loadSfzString(tempDir.path / "release_yield.sfz", absl::StrCat(R"(
        <control> hint_release_voices_yield=)", yield ? "1" : "0", R"(
        <region> lokey=60 hikey=70 sample=*sine ampeg_release=5
        <region> key=71 sample=long.wav loop_mode=one_shot
        <region> key=71 sample=*saw trigger=release ampeg_release=5
    )")));

    // A one-shot note is not released by its note-off, so it stays a held
    // note when its release voice starts
    for (int key = 60; key < 63; ++key)
        synth.noteOn(0, key, 100);

    synth.noteOn(0, 71, 100);
    synth.renderBlock(buffer);
    synth.noteOff(10, 71, 0);
    synth.renderBlock(buffer);

    using Keys = std::map<std::string, std::vector<int>>;
    if (yield)
        REQUIRE(heldKeys(synth) == Keys { { "*sine", { 60, 61, 62 } }, { "long.wav", { 71 } } });
    else
        REQUIRE(heldKeys(synth) == Keys { { "*sine", { 61, 62 } }, { "long.wav", { 71 } }, { "*saw", { 71 } } });
}

TEST_CASE("[Polyphony] A new note takes a released note before a held one, unless release voices don't yield")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.setNumVoices(4);
    const bool yield = GENERATE(false, true);
    CAPTURE(yield);
    REQUIRE(synth.loadSfzString(fs::current_path() / "tests/TestFiles/release_yield.sfz", absl::StrCat(R"(
        <control> hint_release_voices_yield=)", yield ? "1" : "0", R"(
        <region> lokey=60 hikey=80 sample=*sine ampeg_release=5
    )")));

    for (int key = 60; key < 64; ++key)
        synth.noteOn(0, key, 100);

    synth.renderBlock(buffer);
    synth.noteOff(0, 63, 0);
    synth.noteOn(10, 64, 100);
    synth.renderBlock(buffer);

    // The released note still sounds, unless it was taken
    std::vector<int> sounding;
    for (const sfz::Voice* voice : synth.getActiveVoices()) {
        if (!voice->offedOrFree())
            sounding.push_back(voice->getTriggerEvent().number);
    }

    std::sort(sounding.begin(), sounding.end());
    if (yield)
        REQUIRE(sounding == std::vector<int> { 60, 61, 62, 64 });
    else
        REQUIRE(sounding == std::vector<int> { 61, 62, 63, 64 });
}

TEST_CASE("[Polyphony] Release voices yield by default, and on a new load")
{
    sfz::Synth synth;
    REQUIRE(synth.getReleaseVoicesYield());
    REQUIRE(synth.loadSfzString(fs::current_path() / "tests/TestFiles/release_yield.sfz", R"(
        <control> hint_release_voices_yield=0
        <region> sample=*sine
    )"));
    REQUIRE(!synth.getReleaseVoicesYield());
    REQUIRE(synth.loadSfzString(fs::current_path() / "tests/TestFiles/release_yield2.sfz", R"(
        <region> sample=*sine
    )"));
    REQUIRE(synth.getReleaseVoicesYield());
}

TEST_CASE("[Polyphony] Walking the active voice slots visits the voices that are not free, in slot order")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(64);
    sfz::AudioBuffer<float> buffer { 2, 64 };
    synth.setNumVoices(96);
    synth.loadSfzString(fs::current_path() / "tests/TestFiles/active_slots.sfz", R"(
        <region> sample=*sine ampeg_release=0.05 key=60
        <region> sample=*saw ampeg_attack=0.01 ampeg_release=0.2 lokey=61 hikey=100
        <region> sample=*sine trigger=release ampeg_release=0.02 lokey=61 hikey=100
        <region> sample=*noise group=2 off_by=3 lokey=101 hikey=110 ampeg_release=0.01
        <region> sample=*noise group=3 lokey=111 hikey=127 ampeg_release=0.01
    )");

    auto check = [&]() {
        std::vector<int> scan, walk;
        for (int k = 0; k < synth.getNumVoiceSlots(); ++k) {
            if (!synth.getVoiceSlotView(k)->isFree())
                scan.push_back(k);
        }

        for (int k = synth.nextActiveVoiceSlot(-1); k >= 0; k = synth.nextActiveVoiceSlot(k))
            walk.push_back(k);

        REQUIRE(walk == scan);
        return scan.size();
    };

    uint32_t seed = 1;
    auto next = [&](int n) {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<int>((seed >> 8) % static_cast<uint32_t>(n));
    };

    REQUIRE(synth.getNumVoiceSlots() > 64);
    size_t most = 0;
    for (int step = 0; step < 3000; ++step) {
        const int key = 60 + next(68);
        if (next(3) == 0)
            synth.noteOff(next(64), key, 0);
        else
            synth.noteOn(next(64), key, 1 + next(127));

        if (next(4) == 0)
            synth.renderBlock(buffer);

        most = std::max(most, check());
    }

    REQUIRE(most > 64); // past the first word of the set
    synth.allSoundOff();
    REQUIRE(check() == 0);
}

// Such as in Pure Data, where the notes still come while its DSP is off
TEST_CASE("[Polyphony] Notes without any rendering don't corrupt the sister voices (sfizz-ui issue #92)")
{
    sfz::Synth synth;
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.loadSfzString(fs::current_path() / "tests/TestFiles/polyphony.sfz", R"(
        <region> sample=*sine ampeg_release=1
        <region> sample=*saw trigger=release
        <region> sample=*sine lokey=40 group=1 off_by=1
    )");

    uint32_t seed = 1;
    auto next = [&](int n) {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<int>((seed >> 8) % static_cast<uint32_t>(n));
    };

    for (int round = 0; round < 20; ++round) {
        const bool rendering = round % 2 == 0;
        for (int i = 0; i < (rendering ? 100 : 2000); ++i) {
            const int key = 20 + next(88);
            if (next(2) == 0)
                synth.noteOn(0, key, 1 + next(127));
            else
                synth.noteOff(0, key, 0);

            if (rendering)
                synth.renderBlock(buffer);
        }

        for (int i = 0; i < synth.getNumVoiceSlots(); ++i) {
            // Each ring comes back to its first voice, both ways
            const sfz::Voice* voice = synth.getVoiceSlotView(i);
            int count = 0;
            for (const sfz::Voice* v = voice->getNextSisterVoice(); v != voice; v = v->getNextSisterVoice()) {
                REQUIRE(v->getNextSisterVoice()->getPreviousSisterVoice() == v);
                REQUIRE(!v->isFree());
                REQUIRE(++count < synth.getNumVoiceSlots());
            }
        }
    }

    synth.allSoundOff();
    REQUIRE(synth.getNumActiveVoices() == 0);
}
