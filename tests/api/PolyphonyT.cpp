// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <catch2/generators/catch_generators.hpp>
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

TEST_CASE("[Polyphony] The limit of a header applies to the regions below it") // #142, #275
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

TEST_CASE("[Polyphony] The limit of a master does not apply to the next one") // #275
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

TEST_CASE("[Polyphony] The limit of a master applies to all its groups, until an empty master") // #171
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
        sfizz_all_sound_off(synth.get());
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

TEST_CASE("[Polyphony] The limit of a polyphony group applies to all its regions, in any header") // #142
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

TEST_CASE("[Polyphony] note_polyphony stops the softest note, unless note_selfmask is off") // #142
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

TEST_CASE("[Polyphony] note_polyphony also stops a note as loud as the new one") // #349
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

TEST_CASE("[Polyphony] note_polyphony keeps a note louder than the new one") // #352
{
    api::Synth synth { R"(<region> sample=*sine key=64 note_polyphony=1)" };
    synth.noteOn(0, 64, 63);
    synth.noteOn(1, 64, 62);
    synth.settle();
    REQUIRE( synth.velocities() == Velocities { 62, 63 } );
}

TEST_CASE("[Polyphony] note_polyphony counts the regions of the same polyphony group together") // #352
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

TEST_CASE("[Polyphony] note_polyphony counts the regions of other keyswitches, in the same polyphony group") // #352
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

TEST_CASE("[Polyphony] note_polyphony applies to release voices, by the velocity of their note-on") // #393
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

TEST_CASE("[Polyphony] note_polyphony applies to the release voices that the sustain pedal starts together") // #393
{
    api::Synth synth { R"(
        <region> key=48 sample=*sine
        <region> key=48 note_polyphony=1 sample=*saw trigger=release ampeg_attack=1 ampeg_decay=1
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
    REQUIRE( synth.voices() == (louder
        ? Voices { { "note_off", 48, 63 } }
        : Voices { { "note_off", 48, 61 }, { "note_off", 48, 62 }, { "note_off", 48, 63 } }) );
}

TEST_CASE("[Polyphony] A note and its release voice choke each other") // #634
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

TEST_CASE("[Polyphony] A new note chokes a long release tail") // #929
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

TEST_CASE("[Polyphony] A note chokes the same one of a region which is switched off since") // #1024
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

TEST_CASE("[Polyphony] A repeated note chokes the previous one in a self-choke group, unless cakewalk") // #1421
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

TEST_CASE("[Polyphony] Choking by polyphonic aftertouch only applies to its key") // #1077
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

TEST_CASE("[Polyphony] A note chokes the ones which start before it or with it") // #1225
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
