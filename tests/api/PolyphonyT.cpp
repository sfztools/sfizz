// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <string>
#include <vector>

// A voice which is stolen or choked fades out, and still counts as active in
// the meantime. So most tests let the synth settle, and look at which notes
// are left.

using Keys = std::vector<int>;
using Velocities = std::vector<int>;
using Voices = std::vector<api::Voice>;

namespace {

// Three notes on a key, told apart by their velocities
void playThree(api::Synth& synth, int key)
{
    synth.noteOn(0, key, 62);
    synth.noteOn(1, key, 63);
    synth.noteOn(2, key, 64);
    synth.render();
}

} // namespace

TEST_CASE("[Polyphony] The limit of a header applies to the regions below it", "[polyphony]") // #142, #275
{
    const char* sfz = GENERATE(
        R"(<group> group=1 polyphony=2 <region> sample=*sine key=65)",
        R"(<group> polyphony=2 <region> sample=*sine key=65)",
        R"(<master> polyphony=2 <group> polyphony=5 <region> sample=*sine key=65)",
        R"(<global> polyphony=2 <group> polyphony=5 <region> sample=*sine key=65)");
    CAPTURE(sfz);
    api::Synth synth { sfz };
    playThree(synth, 65);
    REQUIRE( synth.numVoices() == 3 ); // The first one fades out
    synth.settle();
    REQUIRE( synth.velocities() == Velocities { 63, 64 } );
}

TEST_CASE("[Polyphony] The limit of a master does not apply to the next one", "[polyphony]") // #275
{
    api::Synth synth { R"(
        <master> polyphony=2
        <region> sample=*saw key=65
        <master>
        <group> polyphony=5
        <region> sample=*sine key=66
    )" };
    playThree(synth, 65);
    playThree(synth, 66);
    synth.settle();
    REQUIRE( synth.keys() == Keys { 65, 65, 66, 66, 66 } );
}

TEST_CASE("[Polyphony] The limit of a master applies to all its groups, until an empty master", "[polyphony]") // #171
{
    api::Synth synth { R"(
        <master> polyphony=2
        <group> group=2
        <region> sample=*sine key=65
        <group> group=3
        <region> sample=*sine key=63
        <master>
        <region> sample=*sine key=61
    )" };
    const auto numLeft = [&synth](int key) {
        playThree(synth, key);
        REQUIRE( synth.numVoices() == 3 );
        synth.settle();
        const int numVoices = synth.numVoices();
        synth.allSoundOff();
        synth.render();
        REQUIRE( synth.numVoices() == 0 );
        return numVoices;
    };
    REQUIRE( numLeft(65) == 2 );
    REQUIRE( numLeft(63) == 2 );
    REQUIRE( numLeft(61) == 3 );

    // The two groups count together
    synth.noteOn(0, 65, 64);
    synth.noteOn(1, 63, 64);
    synth.noteOn(2, 63, 64);
    synth.settle();
    REQUIRE( synth.keys() == Keys { 63, 63 } );
}

TEST_CASE("[Polyphony] The limit of a polyphony group applies to all its regions, in any header", "[polyphony]") // #142
{
    api::Synth synth { R"(
        <group>
        <region> key=65 group=1 polyphony=2 sample=*sine
        <group>
        <region> key=66 group=1 sample=*sine
        <region> key=67 sample=*sine
    )" };
    for (int key : { 65, 66, 66, 67, 67, 67 })
        synth.noteOn(0, key, 64);

    synth.settle();
    REQUIRE( synth.keys() == Keys { 66, 66, 67, 67, 67 } );
}

TEST_CASE("[Polyphony] note_polyphony stops the softest note, unless note_selfmask is off", "[polyphony]") // #142
{
    const bool selfMask = GENERATE(true, false);
    CAPTURE(selfMask);
    api::Synth synth { std::string(R"(<region> sample=*sine key=64 note_polyphony=2 note_selfmask=)") + (selfMask ? "on" : "off") };
    for (int velocity : { 63, 62, 64 }) {
        synth.noteOn(0, 64, velocity);
        synth.render(); // The voices only age as they render
    }

    REQUIRE( synth.numVoices() == 3 );
    synth.settle();
    // Without the mask, it stops the oldest one
    REQUIRE( synth.velocities() == (selfMask ? Velocities { 63, 64 } : Velocities { 62, 64 }) );
}

TEST_CASE("[Polyphony] note_polyphony also stops a note as loud as the new one", "[polyphony]") // #349
{
    api::Synth synth { R"(<region> sample=*sine key=64 note_polyphony=2)" };
    synth.noteOn(0, 64, 64);
    synth.noteOn(1, 64, 63);
    synth.noteOn(2, 64, 63);
    synth.render();
    REQUIRE( synth.numVoices() == 3 );
    synth.settle();
    REQUIRE( synth.velocities() == Velocities { 63, 64 } );
}

TEST_CASE("[Polyphony] note_polyphony keeps a note louder than the new one", "[polyphony]") // #352
{
    api::Synth synth { R"(<region> sample=*sine key=64 note_polyphony=1)" };
    synth.noteOn(0, 64, 63);
    synth.noteOn(1, 64, 62);
    synth.settle();
    REQUIRE( synth.velocities() == Velocities { 62, 63 } );
}

TEST_CASE("[Polyphony] note_polyphony counts the regions of the same polyphony group together", "[polyphony]") // #352
{
    const bool sameGroup = GENERATE(true, false);
    CAPTURE(sameGroup);
    api::Synth synth { std::string(R"(<global> key=64 note_polyphony=1 <region> group=1 sample=*saw <region> sample=*sine group=)")
        + (sameGroup ? "1" : "2") };
    synth.noteOn(0, 64, 62);
    synth.noteOn(1, 64, 63);
    synth.render();
    REQUIRE( synth.numVoices() == 4 );
    synth.settle();
    // In the same group, the second region also stops the first one of its own note
    REQUIRE( synth.velocities() == (sameGroup ? Velocities { 63 } : Velocities { 63, 63 }) );
}

TEST_CASE("[Polyphony] note_polyphony of the first region applies to later regions of the same note", "[polyphony]")
{
    const bool sameGroup = GENERATE(true, false);
    CAPTURE(sameGroup);
    api::Synth synth { std::string(R"(<region> sample=*sine key=60 group=1 note_polyphony=1
<region> sample=*saw key=60 group=)") + (sameGroup ? "1" : "2") };
    synth.noteOn(0, 60, 64);
    synth.settle();
    if (sameGroup)
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" } );
    else
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw", "*sine" } );
}

TEST_CASE("[Polyphony] note_polyphony of a later region does not steal earlier regions of the same note", "[polyphony]")
{
    api::Synth synth { R"(<region> sample=*sine key=60
<region> sample=*saw key=60 note_polyphony=1)" };
    synth.noteOn(0, 60, 64);
    synth.settle();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw", "*sine" } );
}

TEST_CASE("[Polyphony] note_polyphony of a middle region does not steal earlier regions of the same note", "[polyphony]")
{
    api::Synth synth { R"(<region> sample=*sine key=60
<region> sample=*sine key=60 transpose=12 note_polyphony=1
<region> sample=*sine key=60 transpose=24)" };
    synth.noteOn(0, 60, 64);
    synth.settle();
    REQUIRE( synth.numPlayingVoices() == 3 );
}

TEST_CASE("[Polyphony] note_selfmask of the first region applies to later regions and earlier notes", "[polyphony]")
{
    const bool selfMask = GENERATE(true, false);
    CAPTURE(selfMask);
    api::Synth synth { std::string(R"(<group> key=60 ampeg_release=5
<region> sample=*sine note_polyphony=1 note_selfmask=)") + (selfMask ? "on" : "off") + R"(
<region> sample=*saw note_selfmask=)" + (selfMask ? "off" : "on") };
    synth.noteOn(0, 60, 64);
    synth.render();
    synth.noteOn(0, 60, 20);
    synth.settle();
    if (selfMask)
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw", "*saw" } );
    else
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" } );
}

TEST_CASE("[Polyphony] note_polyphony of an end=-1 first region applies to later regions", "[polyphony]")
{
    api::Synth synth { R"(<region> sample=*silence key=60 end=-1 note_polyphony=1 note_selfmask=off
<region> sample=*sine key=60
<region> sample=*saw key=60)" };
    synth.noteOn(0, 60, 64);
    synth.settle();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" } );
}

TEST_CASE("[Polyphony] note_polyphony counts the regions of other keyswitches, in the same polyphony group", "[polyphony][keyswitch]") // #352
{
    const bool sameGroup = GENERATE(true, false);
    CAPTURE(sameGroup);
    api::Synth synth { std::string(R"(
        <global> sw_lokey=36 sw_hikey=37 sw_default=36 key=48 note_polyphony=1
        <region> sw_last=36 group=1 sample=*saw
        <region> sw_last=37 transpose=12 sample=*tri group=)") + (sameGroup ? "1" : "2") };
    synth.noteOn(0, 48, 63);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    synth.cc(1, 64, 127);
    synth.noteOn(2, 37, 127);
    synth.noteOff(3, 37);
    synth.noteOn(4, 48, 64);
    synth.render();
    REQUIRE( synth.numVoices() == 2 );
    synth.settle();
    REQUIRE( synth.velocities() == (sameGroup ? Velocities { 64 } : Velocities { 63, 64 }) );
}

TEST_CASE("[Polyphony] note_polyphony applies to release voices, by the velocity of their note-on", "[polyphony][velocity]") // #393
{
    api::Synth synth { R"(<region> key=48 note_polyphony=1 sample=*saw trigger=release_key ampeg_attack=1 ampeg_decay=1)" };
    const int second = GENERATE(65, 61);
    CAPTURE(second);
    synth.noteOn(0, 48, 63);
    synth.noteOff(10, 48);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    synth.noteOn(20, 48, second);
    synth.noteOff(30, 48, 10);
    synth.render();
    REQUIRE( synth.numVoices() == 2 );
    synth.settle();
    REQUIRE( synth.velocities() == (second > 63 ? Velocities { 65 } : Velocities { 61, 63 }) );
}

TEST_CASE("[Polyphony] note_polyphony applies to the release voices that the sustain pedal starts together", "[polyphony][sustain]") // #393
{
    api::Synth synth { R"(
        <region> key=48 sample=*sine
        <region> key=48 group=1 note_polyphony=1 sample=*saw trigger=release ampeg_attack=1 ampeg_decay=1
    )" };
    const bool louder = GENERATE(true, false);
    CAPTURE(louder);
    synth.cc(0, 64, 127);
    synth.noteOn(0, 48, louder ? 61 : 63);
    synth.noteOff(1, 48);
    synth.noteOn(2, 48, 62);
    synth.noteOff(3, 48);
    synth.noteOn(4, 48, louder ? 63 : 61);
    synth.noteOff(5, 48);
    synth.settle();
    REQUIRE( synth.voices() == Voices { { "note_on", 48, 61 }, { "note_on", 48, 62 }, { "note_on", 48, 63 } } );
    synth.cc(20, 64, 0);
    synth.settle();
    // A note only stops the softer ones
    if (louder)
        REQUIRE( synth.voices() == Voices { { "note_off", 48, 63 } } );
    else
        REQUIRE( synth.voices() == Voices { { "note_off", 48, 61 }, { "note_off", 48, 62 }, { "note_off", 48, 63 } } );
}

TEST_CASE("[Polyphony] note_polyphony of the first region in a group applies to release_key voices", "[polyphony][release]")
{
    SECTION("First region limited")
    {
        api::Synth synth { R"(
            <group> key=60 ampeg_release=5 off_mode=fast
            <region> sample=*sine trigger=release_key note_polyphony=1 note_selfmask=off
            <region> sample=*saw trigger=release_key
        )" };
        synth.noteOn(0, 60, 64);
        synth.noteOff(10, 60);
        synth.settle();
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" } );
    }

    SECTION("Last region limited")
    {
        api::Synth synth { R"(
            <group> key=60 ampeg_release=5 off_mode=fast
            <region> sample=*sine trigger=release_key
            <region> sample=*saw trigger=release_key note_polyphony=1 note_selfmask=off
        )" };
        synth.noteOn(0, 60, 64);
        synth.noteOff(10, 60);
        synth.settle();
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw", "*sine" } );
    }

    SECTION("Separate groups")
    {
        api::Synth synth { R"(
            <group> key=60 ampeg_release=5 off_mode=fast
            <region> sample=*sine trigger=release_key group=1 note_polyphony=1 note_selfmask=off
            <region> sample=*saw trigger=release_key group=2
        )" };
        synth.noteOn(0, 60, 64);
        synth.noteOff(10, 60);
        synth.settle();
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw", "*sine" } );
    }
}

TEST_CASE("[Polyphony] note_polyphony of the first region in a group applies to release voices", "[polyphony][release][sustain]")
{
    const bool sustain = GENERATE(false, true);
    CAPTURE(sustain);
    const auto playRelease = [sustain](api::Synth& synth) {
        if (sustain)
            synth.cc(0, 64, 127);

        synth.noteOn(0, 60, 64);
        synth.render();
        synth.noteOff(0, 60);
        if (sustain) {
            synth.render();
            synth.cc(0, 64, 0);
        }

        synth.settle();
    };

    SECTION("Unlimited attack region first in group 0 leaves releases unlimited")
    {
        api::Synth synth { R"(
            <group> key=60 ampeg_release=5 off_mode=fast
            <region> sample=*silence
            <region> sample=*sine trigger=release note_polyphony=1 note_selfmask=off
            <region> sample=*saw trigger=release
        )" };
        playRelease(synth);
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw", "*sine" } );
    }

    SECTION("Limited attack region first in group 0 limits releases")
    {
        api::Synth synth { R"(
            <group> key=60 ampeg_release=5 off_mode=fast
            <region> sample=*silence note_polyphony=1 note_selfmask=off
            <region> sample=*sine trigger=release
            <region> sample=*saw trigger=release
        )" };
        playRelease(synth);
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" } );
    }

    SECTION("Attack in another group does not override release group's first region")
    {
        api::Synth limited { R"(
            <group> key=60 ampeg_release=5 off_mode=fast
            <region> sample=*silence group=2
            <region> sample=*sine trigger=release group=1 note_polyphony=1 note_selfmask=off
            <region> sample=*saw trigger=release group=1
        )" };
        playRelease(limited);
        REQUIRE( limited.playingSamples() == std::vector<std::string> { "*saw" } );

        api::Synth unlimited { R"(
            <group> key=60 ampeg_release=5 off_mode=fast
            <region> sample=*silence group=2
            <region> sample=*sine trigger=release group=1
            <region> sample=*saw trigger=release group=1 note_polyphony=1 note_selfmask=off
        )" };
        playRelease(unlimited);
        REQUIRE( unlimited.playingSamples() == std::vector<std::string> { "*saw", "*sine" } );
    }
}

TEST_CASE("[Polyphony] Unmatched first region sets note_polyphony and note_selfmask for its group", "[polyphony]")
{
    SECTION("Attack unmatched by key (limited)")
    {
        api::Synth synth { R"(
            <region> sample=*silence key=70 note_polyphony=1 note_selfmask=off
            <region> sample=*sine key=60
            <region> sample=*saw key=60
        )" };
        synth.noteOn(0, 60, 64);
        synth.settle();
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" } );
    }

    SECTION("Attack unmatched by velocity (limited)")
    {
        api::Synth synth { R"(
            <region> sample=*silence key=60 lovel=1 hivel=10 note_polyphony=1 note_selfmask=off
            <region> sample=*sine key=60
            <region> sample=*saw key=60
        )" };
        synth.noteOn(0, 60, 64);
        synth.settle();
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" } );
    }

    SECTION("Attack unmatched by key (unlimited)")
    {
        api::Synth synth { R"(
            <region> sample=*silence key=70
            <region> sample=*sine key=60 note_polyphony=1 note_selfmask=off
            <region> sample=*saw key=60
        )" };
        synth.noteOn(0, 60, 64);
        synth.settle();
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw", "*sine" } );
    }

    SECTION("Attack unmatched first region sets note_selfmask")
    {
        const bool mask = GENERATE(true, false);
        CAPTURE(mask);
        api::Synth masked { R"(
            <group> ampeg_release=5 off_mode=fast
            <region> sample=*silence key=70 note_polyphony=1 note_selfmask=on
            <region> sample=*sine key=60 note_selfmask=off
        )" };
        api::Synth unmasked { R"(
            <group> ampeg_release=5 off_mode=fast
            <region> sample=*silence key=70 note_polyphony=1 note_selfmask=off
            <region> sample=*sine key=60 note_selfmask=on
        )" };
        api::Synth& synth = mask ? masked : unmasked;
        synth.noteOn(0, 60, 64);
        synth.render();
        synth.noteOn(0, 60, 20);
        synth.settle();
        REQUIRE( synth.velocities() == (mask ? Velocities { 20, 64 } : Velocities { 20 }) );
    }

    SECTION("Release_key unmatched first region sets note_selfmask")
    {
        const bool mask = GENERATE(true, false);
        CAPTURE(mask);
        api::Synth masked { R"(
            <group> ampeg_release=5 off_mode=fast
            <region> sample=*silence key=70 note_polyphony=1 note_selfmask=on
            <region> sample=*sine key=60 trigger=release_key note_selfmask=off
        )" };
        api::Synth unmasked { R"(
            <group> ampeg_release=5 off_mode=fast
            <region> sample=*silence key=70 note_polyphony=1 note_selfmask=off
            <region> sample=*sine key=60 trigger=release_key note_selfmask=on
        )" };
        api::Synth& synth = mask ? masked : unmasked;
        synth.noteOn(0, 60, 64);
        synth.noteOff(10, 60);
        synth.render();
        synth.noteOn(0, 60, 20);
        synth.noteOff(10, 60);
        synth.settle();
        REQUIRE( synth.velocities() == (mask ? Velocities { 20, 64 } : Velocities { 20 }) );
    }
}

TEST_CASE("[Polyphony] Empty group header does not set note_polyphony for later regions", "[polyphony]")
{
    SECTION("Empty header is ignored")
    {
        api::Synth synth { R"(
            <group> group=1 note_polyphony=1 note_selfmask=off
            <group> key=60 group=1 ampeg_release=5 off_mode=fast
            <region> sample=*sine
            <region> sample=*saw
        )" };
        synth.noteOn(0, 60, 64);
        synth.settle();
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw", "*sine" } );
    }

    SECTION("First region across two group headers with the same ID wins")
    {
        api::Synth synth { R"(
            <group> key=60 group=1 ampeg_release=5 off_mode=fast note_polyphony=1 note_selfmask=off
            <region> sample=*sine
            <group> key=60 group=1 ampeg_release=5 off_mode=fast
            <region> sample=*saw
        )" };
        synth.noteOn(0, 60, 64);
        synth.settle();
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" } );
    }
}

TEST_CASE("[Polyphony] First region note_polyphony numeric limit wins over later regions", "[polyphony]")
{
    SECTION("Limit 2 before limit 1 keeps 2")
    {
        api::Synth synth { R"(
            <group> key=60 ampeg_release=5 off_mode=fast
            <region> sample=*sine trigger=release_key note_polyphony=2 note_selfmask=off
            <region> sample=*saw trigger=release_key note_polyphony=1 note_selfmask=off
        )" };
        synth.noteOn(0, 60, 64);
        synth.noteOff(10, 60);
        synth.settle();
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw", "*sine" } );
    }

    SECTION("Limit 1 before limit 2 keeps 1")
    {
        api::Synth synth { R"(
            <group> key=60 ampeg_release=5 off_mode=fast
            <region> sample=*sine trigger=release_key note_polyphony=1 note_selfmask=off
            <region> sample=*saw trigger=release_key note_polyphony=2 note_selfmask=off
        )" };
        synth.noteOn(0, 60, 64);
        synth.noteOff(10, 60);
        synth.settle();
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" } );
    }
}

TEST_CASE("[Polyphony] note_polyphony of the first region in a group applies to CC triggers", "[polyphony][cc]")
{
    SECTION("First CC region limited")
    {
        api::Synth synth { R"(
            <group> key=60 ampeg_release=5 off_mode=fast
            <region> sample=*sine on_locc20=127 on_hicc20=127 note_polyphony=1 note_selfmask=off
            <region> sample=*saw on_locc20=127 on_hicc20=127
        )" };
        synth.cc(0, 20, 127);
        synth.settle();
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" } );
    }

    SECTION("Last CC region limited")
    {
        api::Synth synth { R"(
            <group> key=60 ampeg_release=5 off_mode=fast
            <region> sample=*sine on_locc20=127 on_hicc20=127
            <region> sample=*saw on_locc20=127 on_hicc20=127 note_polyphony=1 note_selfmask=off
        )" };
        synth.cc(0, 20, 127);
        synth.settle();
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw", "*sine" } );
    }

    SECTION("Unmatched first region limits CC regions")
    {
        api::Synth synth { R"(
            <group> ampeg_release=5 off_mode=fast
            <region> sample=*silence key=70 note_polyphony=1 note_selfmask=off
            <region> sample=*sine key=60 on_locc20=127 on_hicc20=127
            <region> sample=*saw key=60 on_locc20=127 on_hicc20=127
        )" };
        synth.cc(0, 20, 127);
        synth.settle();
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" } );
    }
}

TEST_CASE("[Polyphony] A note and its release voice choke each other", "[polyphony][choke]") // #634
{
    const char* limit = GENERATE("polyphony=1", "note_polyphony=1");
    CAPTURE(limit);
    api::Synth synth;
    synth.addConstantSample("kick.wav", 4.0f);
    synth.addConstantSample("snare.wav", 4.0f);
    synth.load(std::string(R"(<group> key=60 )") + limit + R"(
        <region> sample=kick.wav loop_mode=one_shot
        <region> sample=snare.wav trigger=release
    )");
    synth.noteOn(0, 60, 63);
    synth.settle();
    REQUIRE( synth.voices() == Voices { { "note_on", 60, 63 } } );
    synth.noteOff(10, 60, 63);
    synth.settle();
    REQUIRE( synth.voices() == Voices { { "note_off", 60, 63 } } );
    synth.noteOn(20, 60, 63);
    synth.settle();
    REQUIRE( synth.voices() == Voices { { "note_on", 60, 63 } } );
}

TEST_CASE("[Polyphony] A new note chokes a long release tail", "[polyphony][choke]") // #929
{
    const char* limit = GENERATE("polyphony=1", "note_polyphony=1");
    CAPTURE(limit);
    api::Synth synth { std::string(R"(<region> sample=*saw ampeg_attack=0.1 ampeg_release=10 )") + limit };
    synth.noteOn(0, 60, 63);
    synth.renderSeconds(0.1f);
    synth.noteOff(10, 60);
    synth.settle();
    REQUIRE( synth.velocities() == Velocities { 63 } ); // Still in its release
    synth.noteOn(0, 60, 64);
    synth.settle();
    REQUIRE( synth.velocities() == Velocities { 64 } );
}

TEST_CASE("[Polyphony] A note chokes the same one of a region which is switched off since", "[polyphony][choke]") // #1024
{
    const bool cakewalk = GENERATE(false, true);
    CAPTURE(cakewalk);
    api::Synth synth { std::string(cakewalk ? "<control> hint_self_choke=cakewalk\n" : "") + R"(
        <global> group=1 off_by=1
        <region> locc1=0 hicc1=63 sample=*saw
        <region> locc1=64 hicc1=127 sample=*sine
    )" };
    synth.noteOn(0, 60, 63);
    synth.settle();
    REQUIRE( synth.velocities() == Velocities { 63 } );
    synth.cc(0, 1, 127);
    synth.noteOn(0, 60, 64);
    synth.settle();
    REQUIRE( synth.velocities() == Velocities { 64 } );
}

TEST_CASE("[Polyphony] A repeated note chokes the previous one in a self-choke group, unless cakewalk", "[polyphony][choke]") // #1421
{
    const bool cakewalk = GENERATE(false, true);
    CAPTURE(cakewalk);
    api::Synth synth { std::string(cakewalk ? "<control> hint_self_choke=cakewalk\n" : "")
        + R"(<region> group=3 off_by=3 sample=*sine key=35 off_mode=normal ampeg_release=1)" };
    for (int velocity : { 98, 99, 100 }) {
        synth.noteOn(0, 35, velocity);
        synth.render();
    }

    REQUIRE( synth.numVoices() == 3 ); // off_mode=normal uses the release
    synth.renderSeconds(1.5f);
    REQUIRE( synth.velocities() == (cakewalk ? Velocities { 98, 99, 100 } : Velocities { 100 }) );
}

TEST_CASE("[Polyphony] Choking by polyphonic aftertouch only applies to its key", "[polyphony]") // #1077
{
    api::Synth synth { R"(
        <region> key=55 group=1 off_by=2 sample=*saw
        <region> key=55 group=2 on_locc130=127 on_hicc130=127 trigger=release sample=*sine
    )" };
    synth.noteOn(0, 55, 63);
    synth.polyAftertouch(1, 54, 127);
    synth.polyAftertouch(2, 57, 127);
    synth.settle();
    REQUIRE( synth.voices() == Voices { { "note_on", 55, 63 } } );
    synth.polyAftertouch(0, 55, 127);
    synth.settle();
    REQUIRE( synth.voices() == Voices { { "cc", 55, 127 } } );
    synth.polyAftertouch(0, 55, 0);
    synth.settle();
    REQUIRE( synth.voices() == Voices { { "cc", 55, 127 } } );
}

TEST_CASE("[Polyphony] A note chokes the ones which start before it or with it", "[polyphony][choke]") // #1225
{
    api::Synth synth;
    synth.addConstantSample("kick.wav", 4.0f);
    synth.addConstantSample("snare.wav", 4.0f);
    synth.load(R"(
        <region> key=69 off_by=2 off_mode=normal tune=-3200 ampeg_release=1 sample=snare.wav
        <region> key=81 pitch_keycenter=81 group=2 sample=kick.wav
    )");
    const int chokeDelay = GENERATE(3, 2, 1);
    CAPTURE(chokeDelay);
    if (chokeDelay < 2) {
        synth.noteOn(chokeDelay, 81, 127);
        synth.noteOn(2, 69, 63);
    } else {
        synth.noteOn(2, 69, 63);
        synth.noteOn(chokeDelay, 81, 127);
    }
    synth.render();
    REQUIRE( synth.keys() == Keys { 69, 81 } );
    synth.renderSeconds(1.5f);
    REQUIRE( synth.keys() == (chokeDelay < 2 ? Keys { 69, 81 } : Keys { 81 }) );
}

TEST_CASE("[Polyphony] A region takes the limit of the closest header, unless it has its own", "[polyphony]") // #275
{
    api::Synth synth { R"(
        <region> key=61 sample=*sine polyphony=2
        <group> polyphony=2
        <region> key=62 sample=*sine
        <master> polyphony=3
        <region> key=63 sample=*sine
        <group> polyphony=4
        <region> key=64 sample=*sine polyphony=5
        <region> key=65 sample=*sine
    )" };
    std::vector<int> limits;
    for (int i = 0; i < 5; ++i)
        limits.push_back(synth.read<int32_t>("/region" + std::to_string(i) + "/polyphony"));

    REQUIRE( limits == std::vector<int> { 2, 2, 3, 5, 4 } );
}

TEST_CASE("[Polyphony] A region sets the limit of its polyphony group", "[polyphony]") // #142
{
    api::Synth synth { R"(
        <group> polyphony=2
        <region> key=60 sample=*sine
        <group> group=1 polyphony=3
        <region> key=61 sample=*sine
        <region> key=62 sample=*sine group=2 polyphony=4
        <region> key=63 sample=*sine group=4 polyphony=5
        <group> group=4
        <region> key=64 sample=*sine
    )" };
    // Plays more notes than any limit
    const auto play = [&synth](int key) {
        for (int i = 0; i < 6; ++i)
            synth.noteOn(0, key, 64);

        synth.settle();
        const int numVoices = synth.numVoices();
        synth.allSoundOff();
        synth.render();
        return numVoices;
    };
    REQUIRE( play(60) == 2 );
    REQUIRE( play(61) == 3 );
    REQUIRE( play(62) == 4 );
    REQUIRE( play(64) == 5 ); // The limit from the previous header
}

namespace {

// By default the release voices yield, and a load goes back to it
struct YieldHint {
    const char* text;
    bool yields;
};
const YieldHint yieldHints[] { { "hint_release_voices_yield=0", false }, { "hint_release_voices_yield=1", true }, { "", true } };

void loadWithHint(api::Synth& synth, const YieldHint& hint, const std::string& sfz)
{
    synth.load("<control> hint_release_voices_yield=0 <region> sample=*sine");
    synth.load(std::string("<control> ") + hint.text + "\n" + sfz);
    synth.render(); // Switches to the new instrument
}

} // namespace

TEST_CASE("[Polyphony] Release voices yield to held notes at the engine polyphony", "[polyphony][release]") // #1398
{
    // A chord at the polyphony limit, three of its notes let go: each starts
    // a release voice, which takes the oldest voice, a held note, when
    // release voices don't yield. When they do, the first one takes a released
    // note, and each of the next ones the release voice before it.
    const YieldHint& hint = GENERATE(from_range(yieldHints));
    CAPTURE(hint.text);
    api::Synth synth;
    synth.setNumVoices(8);
    loadWithHint(synth, hint, R"(
        <region> lokey=60 hikey=80 sample=*sine
        <region> lokey=60 hikey=80 sample=*saw trigger=release
    )");
    for (int key = 60; key < 68; ++key)
        synth.noteOn(0, key, 100);

    synth.render();
    for (int key = 65; key < 68; ++key)
        synth.noteOff(10, key);

    synth.settle();
    if (hint.yields)
        REQUIRE( synth.voices() == Voices { { "note_on", 60, 100 }, { "note_on", 61, 100 }, { "note_on", 62, 100 },
            { "note_on", 63, 100 }, { "note_on", 64, 100 }, { "note_off", 67, 100 } } );
    else
        REQUIRE( synth.voices() == Voices { { "note_on", 63, 100 }, { "note_on", 64, 100 },
            { "note_off", 65, 100 }, { "note_off", 66, 100 }, { "note_off", 67, 100 } } );
}

TEST_CASE("[Polyphony] A release voice which finds only held notes does not start when release voices yield", "[polyphony]") // #1398
{
    const YieldHint& hint = GENERATE(from_range(yieldHints));
    CAPTURE(hint.text);
    api::Synth synth;
    synth.addConstantSample("long.wav", 4.0f);
    synth.setNumVoices(4);
    loadWithHint(synth, hint, R"(
        <region> lokey=60 hikey=70 sample=*sine
        <region> key=71 sample=long.wav loop_mode=one_shot
        <region> key=71 sample=*saw trigger=release
    )");
    for (int key = 60; key < 63; ++key)
        synth.noteOn(0, key, 100);

    // A one-shot note is not released by its note-off, so it stays a held
    // note when its release voice starts
    synth.noteOn(0, 71, 100);
    synth.render();
    synth.noteOff(10, 71);
    synth.settle();
    REQUIRE( synth.keys() == (hint.yields ? Keys { 60, 61, 62, 71 } : Keys { 61, 62, 71, 71 }) );
}

TEST_CASE("[Polyphony] A new note takes a released note before a held one, unless release voices don't yield", "[polyphony]") // #1398
{
    const YieldHint& hint = GENERATE(from_range(yieldHints));
    CAPTURE(hint.text);
    api::Synth synth;
    synth.setNumVoices(4);
    loadWithHint(synth, hint, R"(<region> lokey=60 hikey=80 sample=*sine ampeg_release=5)");
    for (int key = 60; key < 64; ++key)
        synth.noteOn(0, key, 100);

    synth.render();
    synth.noteOff(0, 63);
    synth.noteOn(10, 64, 100);
    synth.settle();
    // The released note still sounds, unless it was taken
    REQUIRE( synth.keys() == (hint.yields ? Keys { 60, 61, 62, 64 } : Keys { 61, 62, 63, 64 }) );
}
