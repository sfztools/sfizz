// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <string>
#include <vector>

TEST_CASE("[VoiceMessages] The region and the state of the voices", "[message][voice]")
{
    api::Synth synth { R"(
        <region> key=60 sample=*sine ampeg_release=1
        <region> key=61 sample=missing.wav
        <region> key=62 sample=*sine group=1 off_by=2 off_mode=normal ampeg_release=1
        <region> key=63 sample=*sine group=2
    )", 1 };
    // By region, as the slots of the voices are free to change
    const auto states = [&synth] {
        std::vector<std::string> states(4);
        for (int slot : synth.voiceSlots()) {
            const std::string prefix = "/voice" + std::to_string(slot);
            states.at(synth.read<int32_t>(prefix + "/region")) = synth.read<std::string>(prefix + "/state");
        }
        return states;
    };
    REQUIRE( states() == std::vector<std::string> { "", "", "", "" } );
    synth.noteOn(0, 60, 64);
    synth.noteOn(0, 62, 64);
    synth.render();
    REQUIRE( states() == std::vector<std::string> { "playing", "", "playing", "" } );
    synth.cc(0, 64, 127);
    synth.noteOff(1, 60);
    synth.render();
    REQUIRE( states() == std::vector<std::string> { "playing", "", "playing", "" } ); // Held by the pedal
    synth.cc(0, 64, 0);
    synth.noteOn(1, 63, 64);
    synth.render();
    REQUIRE( states() == std::vector<std::string> { "released", "", "choked", "playing" } );
    synth.renderSeconds(1.5f);
    REQUIRE( states() == std::vector<std::string> { "", "", "", "playing" } );
}

TEST_CASE("[VoiceMessages] The messages reach the voices above the polyphony", "[message][voice][polyphony]")
{
    api::Synth synth;
    synth.setNumVoices(2);
    synth.load(R"(<region> sample=*sine)");
    // Late in the block, so that the notes above the polyphony still fade out
    for (int key = 60; key < 64; ++key)
        synth.noteOn(api::Synth::blockSize - 1, key, 64);

    synth.render();
    REQUIRE( synth.keys() == std::vector<int> { 60, 61, 62, 63 } );
    synth.settle();
    REQUIRE( synth.keys() == std::vector<int> { 62, 63 } );
}

TEST_CASE("[VoiceMessages] The voices which are over do not answer", "[message][voice]")
{
    api::Synth synth { R"(
        <region> key=60 sample=*sine ampeg_delay=1
        <region> key=61 sample=*sine end=-1
    )" };
    synth.noteOn(0, 60, 64);
    REQUIRE( synth.readVoice<std::string>("state") == "playing" );
    const std::string voice = "/voice" + std::to_string(synth.voiceSlots().front());
    // Released before its start. The voice only becomes free in the next render.
    synth.noteOff(0, 60);
    REQUIRE( synth.voiceSlots().empty() );
    REQUIRE( !synth.replied(voice + "/state") );

    // Never started
    synth.noteOn(0, 61, 64);
    REQUIRE( synth.voiceSlots().empty() );
}

TEST_CASE("[VoiceMessages] The slots out of range do not answer", "[message][voice]")
{
    api::Synth synth { "<region> sample=*sine" };
    synth.noteOn(0, 60, 64);
    for (const char* slot : { "100000", "2147483647", "2147483648", "4294967295" }) {
        CAPTURE( slot );
        REQUIRE( !synth.replied(std::string("/voice") + slot + "/state") );
        REQUIRE( !synth.replied(std::string("/voice") + slot + "/trigger_value") );
    }
}
