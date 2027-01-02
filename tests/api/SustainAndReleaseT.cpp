// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// What a note-off does: the release regions, the sustain and sostenuto pedals

#include "ApiHelpers.h"
#include <catch2/generators/catch_generators.hpp>
#include <string>
#include <utility>
#include <vector>

static std::string repeatRegion(int count, const std::string& region)
{
    std::string sfz;
    for (int i = 0; i < count; ++i) {
        sfz += region;
        sfz += '\n';
    }

    return sfz;
}

TEST_CASE("[Sustain] All notes offs/all sounds off", "[sustain]") // 8e39ffc1
{
    api::Synth synth;
    synth.setNumVoices(8);
    synth.load(R"(
        <region> key=60 sample=*noise
        <region> key=62 sample=*noise
    )");
    synth.noteOn(0, 60, 63);
    synth.noteOn(0, 62, 63);
    synth.render();
    REQUIRE( synth.numVoices() == 2 );
    synth.cc(0, 120, 63);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );

    synth.noteOn(0, 62, 63);
    synth.noteOn(0, 60, 63);
    synth.render();
    REQUIRE( synth.numVoices() == 2 );
    synth.cc(0, 123, 63);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
}

TEST_CASE("[Sustain] Release (basic behavior with sample)", "[sustain][release]") // #414
{
    api::Synth synth;
    synth.addTestFile("closedhat.wav");
    synth.setSamplesPerBlock(4096);
    synth.load(R"(
        <region> key=62 sample=*sine
        <region> key=62 sample=closedhat.wav trigger=release_key
    )");
    synth.noteOn(0, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "closedhat.wav" } );
}

TEST_CASE("[Sustain] Release key (basic behavior with sample)", "[sustain][release]") // #414
{
    api::Synth synth;
    synth.addTestFile("closedhat.wav");
    synth.load(R"(
        <region> key=62 sample=closedhat.wav trigger=release_key
    )");
    synth.noteOn(0, 62, 85);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "closedhat.wav" } );
}

TEST_CASE("[Sustain] Release key (pedal)", "[sustain][release]") // #414
{
    api::Synth synth;
    synth.load(R"(
        <region> key=62 sample=*sine trigger=release_key
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 64, 127);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 1 );
}

TEST_CASE("[Sustain] Release", "[sustain][release]") // #298
{
    api::Synth synth;
    synth.load(R"(
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 64, 127);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    synth.cc(0, 64, 0);
    synth.render();
    REQUIRE( synth.numVoices() == 2 );
}

TEST_CASE("[Sustain] Release starts once per attack voice", "[sustain][release]")
{
    for (const char* trigger : { "attack", "first" }) {
        for (int numAttacks = 1; numAttacks <= 3; ++numAttacks) {
            CAPTURE( trigger );
            CAPTURE( numAttacks );
            api::Synth synth;
            synth.load(repeatRegion(numAttacks,
                              "<region> sample=*sine key=60 trigger=" + std::string(trigger) + " ampeg_release=1")
                + "<region> sample=*saw key=60 trigger=release ampeg_release=1\n");
            synth.noteOn(0, 60, 64);
            synth.render();
            REQUIRE( synth.numVoices() == numAttacks );
            REQUIRE( api::numReleaseVoices(synth) == 0 );

            synth.noteOff(0, 60, 64);
            synth.render();
            CHECK( api::numReleaseVoices(synth) == numAttacks );
        }
    }
}

TEST_CASE("[Sustain] Release includes attacks in normal tails", "[sustain][release]")
{
    for (const char* attack : {
             "<region> sample=*sine key=60 ampeg_release=1",
             "<region> sample=attack.wav key=60 loop_mode=one_shot" }) {
        CAPTURE( attack );
        api::Synth synth;
        synth.addConstantSample("attack.wav", 1.0f);
        synth.addConstantSample("release.wav", 0.05f);
        synth.load(repeatRegion(2, attack)
            + "<region> sample=release.wav key=60 trigger=release loop_mode=one_shot\n");
        synth.noteOn(0, 60, 64);
        synth.render();
        synth.noteOff(0, 60, 64);
        synth.render();
        REQUIRE( api::numReleaseVoices(synth) == 2 );

        synth.render(10);
        REQUIRE( api::numReleaseVoices(synth) == 0 );
        synth.noteOn(0, 60, 64);
        synth.render();
        synth.noteOff(0, 60, 64);
        synth.render();
        REQUIRE( api::numReleaseVoices(synth) == 4 );
    }
}

TEST_CASE("[Sustain] Overlapping retriggers release every attack once", "[sustain][release]")
{
    api::Synth synth;
    synth.load(repeatRegion(2, "<region> sample=*sine key=60 ampeg_release=1")
        + "<region> sample=*saw key=60 trigger=release ampeg_release=1\n");
    synth.noteOn(0, 60, 64);
    synth.render();
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE( synth.numVoices() == 4 );
    REQUIRE( api::numReleaseVoices(synth) == 0 );

    synth.noteOff(0, 60, 64);
    synth.render();
    REQUIRE( api::numReleaseVoices(synth) == 4 );
    synth.noteOff(0, 60, 64);
    synth.render();
    REQUIRE( api::numReleaseVoices(synth) == 4 );
}

TEST_CASE("[Sustain] Duplicate note-off only triggers release_key", "[sustain][release]")
{
    for (const char* trigger : { "release", "release rt_dead=on", "release_key" }) {
        CAPTURE( trigger );
        api::Synth synth;
        synth.load("<region> sample=*sine key=60 ampeg_release=1\n"
                   "<region> sample=*saw key=60 trigger="
            + std::string(trigger) + " ampeg_release=1\n");
        synth.noteOn(0, 60, 64);
        synth.render();
        synth.noteOff(0, 60, 64);
        synth.render();
        REQUIRE( api::numReleaseVoices(synth) == 1 );

        synth.noteOff(0, 60, 64);
        synth.render();
        REQUIRE( api::numReleaseVoices(synth) == (std::string(trigger) == "release_key" ? 2 : 1) );
    }
}

TEST_CASE("[Sustain] Other release paths keep their dispatch rules", "[sustain][release]")
{
    const auto load = [](api::Synth& synth, const std::string& releaseRegion) {
        synth.load(repeatRegion(3, "<region> sample=*sine key=60 ampeg_release=1") + releaseRegion);
    };

    for (const char* trigger : { "release_key", "release rt_dead=on" }) {
        CAPTURE( trigger );
        // release_key does not depend on the attack voices
        const int numReleases = std::string(trigger) == "release_key" ? 1 : 3;
        api::Synth synth;
        load(synth, "<region> sample=*saw key=60 trigger=" + std::string(trigger) + " ampeg_release=1\n");
        synth.noteOn(0, 60, 64);
        synth.render();
        REQUIRE( synth.numVoices() == 3 );
        REQUIRE( api::numReleaseVoices(synth) == 0 );

        synth.noteOff(0, 60, 64);
        synth.render();
        REQUIRE( api::numReleaseVoices(synth) == numReleases );
    }

    for (int ccNumber : { 64, 66 }) {
        CAPTURE( ccNumber );
        api::Synth synth;
        load(synth, "<region> sample=*saw key=60 trigger=release ampeg_release=1\n");
        synth.noteOn(0, 60, 64);
        synth.render();
        synth.cc(0, ccNumber, 127);
        synth.noteOff(0, 60, 64);
        synth.render();
        REQUIRE( api::numReleaseVoices(synth) == 0 );

        synth.cc(0, ccNumber, 0);
        synth.render();
        REQUIRE( api::numReleaseVoices(synth) == 3 );
    }
}

TEST_CASE("[Sustain] Sustain releases each attack from every note-on", "[sustain][release]")
{
    api::Synth synth;
    synth.load(repeatRegion(2, "<region> sample=*sine key=60 ampeg_release=1")
        + "<region> sample=*saw key=60 trigger=release ampeg_release=1\n");
    synth.cc(0, 64, 127);
    synth.noteOn(0, 60, 85);
    synth.noteOff(1, 60, 85);
    synth.noteOn(2, 60, 78);
    synth.noteOff(3, 60, 78);
    synth.render();
    REQUIRE( api::numReleaseVoices(synth) == 0 );

    synth.cc(4, 64, 0);
    synth.render();
    REQUIRE( api::numReleaseVoices(synth) == 4 );
}

TEST_CASE("[Sustain] Normal choke tails remain eligible for release", "[sustain][release]")
{
    for (bool partial : { false, true }) {
        CAPTURE( partial );
        api::Synth synth;
        std::string sfz = "<region> sample=*sine key=60 group=1 off_by=2 off_mode=normal ampeg_release=1\n";
        sfz += partial
            ? "<region> sample=*sine key=60 group=3 off_by=4 off_mode=normal ampeg_release=1\n"
            : "<region> sample=*sine key=60 group=1 off_by=2 off_mode=normal ampeg_release=1\n";
        sfz += "<region> sample=*triangle key=62 group=2\n"
               "<region> sample=*saw key=60 trigger=release ampeg_release=1\n";
        synth.load(sfz);
        synth.noteOn(0, 60, 64);
        synth.render();
        synth.noteOn(0, 62, 64);
        synth.render();
        synth.noteOff(0, 60, 64);
        synth.render();
        REQUIRE( api::numReleaseVoices(synth) == 2 );
    }
}

TEST_CASE("[Sustain] Fast and time chokes are not eligible for release", "[sustain][release]")
{
    for (const char* offMode : { "fast", "time off_time=1" }) {
        CAPTURE( offMode );
        api::Synth synth;
        synth.load(repeatRegion(2, "<region> sample=*sine key=60 group=1 off_by=2 off_mode=" + std::string(offMode) + " ampeg_release=1")
            + "<region> sample=*triangle key=62 group=2\n"
              "<region> sample=*saw key=60 trigger=release ampeg_release=1\n");
        synth.noteOn(0, 60, 64);
        synth.render();
        synth.noteOn(0, 62, 64);
        synth.noteOff(0, 60, 64);
        synth.render();
        REQUIRE( api::numReleaseVoices(synth) == 0 );
    }
}

TEST_CASE("[Sustain] Self-choke leaves independent attacks eligible", "[sustain][release]")
{
    api::Synth synth;
    synth.load(repeatRegion(2, "<region> sample=*sine key=60 group=1 off_by=1 off_mode=fast ampeg_release=1")
        + "<region> sample=*sine key=60 group=2 ampeg_release=1\n"
          "<region> sample=*saw key=60 trigger=release ampeg_release=1\n");
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE( synth.numPlayingVoices() == 2 );
    synth.noteOff(0, 60, 64);
    synth.render();
    REQUIRE( api::numReleaseVoices(synth) == 2 );
}

TEST_CASE("[Sustain] Release layer order preserves independent attack dispatch", "[sustain][release]")
{
    for (const char* offMode : { "fast", "normal" }) {
        for (bool reverse : { false, true }) {
            CAPTURE( offMode );
            CAPTURE( reverse );
            const std::string mode = offMode;
            const std::string first = "<region> sample=*saw key=60 group=2 trigger=release ampeg_release=1\n";
            const std::string second = "<region> sample=*square key=60 group=3 trigger=release ampeg_release=1\n";
            api::Synth synth;
            synth.load(repeatRegion(2, "<region> sample=*sine key=60 group=1 off_by=2 off_mode=" + mode + " ampeg_release=1")
                + (reverse ? second + first : first + second));
            synth.noteOn(0, 60, 64);
            synth.render();
            synth.noteOff(0, 60, 64);
            synth.render();
            REQUIRE( api::numReleaseVoices(synth) == (mode == "normal" ? 4 : 2) );
            const auto expectedSamples = mode == "normal"
                ? std::vector<std::string> { "*saw", "*saw", "*square", "*square" }
                : std::vector<std::string> { "*saw", "*square" };
            REQUIRE( synth.playingSamples() == expectedSamples );
        }
    }
}

TEST_CASE("[Sustain] Release polyphony is independent per attack voice", "[sustain][release][polyphony]")
{
    for (const char* limit : { "polyphony", "note_polyphony" }) {
        for (int cap = 1; cap <= 2; ++cap) {
            for (int numReleaseLayers = 1; numReleaseLayers <= 2; ++numReleaseLayers) {
                CAPTURE( limit );
                CAPTURE( cap );
                CAPTURE( numReleaseLayers );
                api::Synth synth;
                synth.load(repeatRegion(3, "<region> sample=*sine key=60 ampeg_release=1")
                    + repeatRegion(numReleaseLayers, "<region> sample=*saw key=60 group=2 trigger=release ampeg_release=1 "
                        + std::string(limit) + "=" + std::to_string(cap)));
                synth.noteOn(0, 60, 64);
                synth.render();
                synth.noteOff(0, 60, 64);
                synth.settle();
                REQUIRE( api::numReleaseVoices(synth) == cap );
            }
        }
    }
}

TEST_CASE("[Sustain] Release requires an attack on the exact key", "[sustain][release]")
{
    api::Synth synth;
    synth.load(R"(
        <region> sample=*sine key=62 ampeg_release=1
        <region> sample=*saw lokey=60 hikey=62 trigger=release ampeg_release=1
    )");
    synth.noteOn(0, 60, 64);
    synth.noteOn(0, 62, 64);
    synth.render();
    synth.noteOff(0, 60, 64);
    synth.render();
    REQUIRE( api::numReleaseVoices(synth) == 0 );
}

TEST_CASE("[Sustain] Release gain matches the attack voice count", "[sustain][release]")
{
    const auto render = [](int numAttacks, bool withRelease) {
        api::Synth synth;
        synth.addConstantSample("attack.wav", 1.0f, 0.25f);
        synth.addConstantSample("release.wav", 1.0f, 0.5f);
        std::string sfz = repeatRegion(numAttacks, "<region> sample=attack.wav key=60");
        if (withRelease)
            sfz += "<region> sample=release.wav key=60 trigger=release loop_mode=one_shot\n";

        synth.load(sfz);
        synth.noteOn(0, 60, 64);
        auto before = synth.render();
        synth.noteOff(0, 60, 64);
        auto after = synth.render();
        return std::make_pair(std::move(before), std::move(after));
    };

    std::vector<float> reference;
    for (int numAttacks = 1; numAttacks <= 3; ++numAttacks) {
        const auto base = render(numAttacks, false);
        const auto withRelease = render(numAttacks, true);
        CAPTURE( numAttacks );
        REQUIRE( api::maxDifference(base.first, withRelease.first) == 0.0f );
        std::vector<float> component(base.second.size());
        for (size_t i = 0; i < component.size(); ++i)
            component[i] = withRelease.second[i] - base.second[i];

        if (numAttacks == 1) {
            reference = component;
            REQUIRE( api::peak(reference) > 0.0f );
        }

        std::vector<float> scaled(reference.size());
        for (size_t i = 0; i < scaled.size(); ++i)
            scaled[i] = numAttacks * reference[i];

        CHECK( api::maxDifference(component, scaled) < 1e-5f );
    }
}

TEST_CASE("[Sustain] Release (pedal was already down)", "[sustain][release]") // #324
{
    api::Synth synth;
    synth.load(R"(
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
    )");
    synth.cc(0, 64, 127);
    synth.noteOn(0, 62, 85);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    synth.cc(0, 64, 0);
    synth.render();
    REQUIRE( synth.numVoices() == 2 );
}

TEST_CASE("[Sustain] Release samples don't play unless there is another playing region that matches", "[sustain][release]") // #324
{
    api::Synth synth;
    synth.load(R"(
        <region> key=62 sample=*sine trigger=release
    )");
    synth.noteOn(0, 62, 85);
    synth.noteOff(0, 62, 0);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.cc(0, 64, 127);
    synth.noteOn(0, 62, 85);
    synth.noteOff(0, 62, 0);
    synth.cc(0, 64, 0);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
}

TEST_CASE("[Sustain] Release key (Different sustain CC)", "[sustain][release][cc]") // #298
{
    api::Synth synth;
    synth.load(R"(
        <global> sustain_cc=54
        <region> key=62 sample=*sine trigger=release_key
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 54, 127);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[Sustain] Release (Different sustain CC)", "[sustain][release][cc]") // #298
{
    api::Synth synth;
    synth.load(R"(
        <global> sustain_cc=54
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 54, 127);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    synth.cc(0, 54, 0);
    synth.render();
    REQUIRE( synth.numVoices() == 2 );
}

TEST_CASE("[Sustain] Release (don't check sustain)", "[sustain][release]") // #739
{
    api::Synth synth;
    synth.load(R"(
        <global>sustain_cc=54 sustain_sw=off
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 54, 127);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
}

TEST_CASE("[Sustain] Release key (Different sostenuto CC)", "[sustain][release][sostenuto][cc]") // #739
{
    api::Synth synth;
    synth.load(R"(
        <global> sostenuto_cc=54
        <region> key=62 sample=*sine trigger=release_key
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 54, 127);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
}

TEST_CASE("[Sustain] Release (don't check sostenuto)", "[sustain][release][sostenuto]") // #739
{
    api::Synth synth;
    synth.load(R"(
        <global> sostenuto_cc=54 sostenuto_sw=off
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 54, 127);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
}

TEST_CASE("[Sustain] Release (Different sostenuto CC)", "[sustain][release][sostenuto][cc]") // #739
{
    api::Synth synth;
    synth.load(R"(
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
        synth.render();
        REQUIRE( synth.numVoices() == 1 );
        synth.cc(3, 54, 0);
        synth.render();
        REQUIRE( synth.numVoices() == 2 );
    }
    SECTION("Two notes, only one with sostenuto")
    {
        synth.noteOn(0, 62, 85);
        synth.cc(1, 54, 127);
        synth.noteOn(2, 64, 85);
        synth.noteOff(3, 62, 85);
        synth.noteOff(3, 64, 85);
        synth.render();
        REQUIRE( synth.numVoices() == 3 );
        synth.cc(4, 54, 0);
        synth.render();
        REQUIRE( synth.numVoices() == 4 );
    }
}

TEST_CASE("[Sustain] Release (sustain + sostenuto)", "[sustain][release][sostenuto]") // #739
{
    api::Synth synth;
    synth.load(R"(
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
        synth.render();
        REQUIRE( synth.numVoices() == 1 );
        synth.cc(3, 64, 0);
        synth.render();
        REQUIRE( synth.numVoices() == 1 );
        synth.cc(4, 66, 0);
        synth.render();
        REQUIRE( synth.numVoices() == 2 );
    }
    SECTION("Sostenuto up first")
    {
        synth.noteOn(0, 62, 85);
        synth.cc(1, 66, 127);
        synth.cc(1, 64, 127);
        synth.noteOff(2, 62, 85);
        synth.render();
        REQUIRE( synth.numVoices() == 1 );
        synth.cc(3, 66, 0);
        synth.render();
        REQUIRE( synth.numVoices() == 1 );
        synth.cc(4, 64, 0);
        synth.render();
        REQUIRE( synth.numVoices() == 2 );
    }
}

TEST_CASE("[Sustain] One shot regions with sustain + sostenuto", "[sustain][sostenuto]") // #778
{
    api::Synth synth;
    synth.addTestFile("kick.wav");
    synth.load(R"(
        <region> key=60 sample=kick.wav loop_mode=one_shot
    )");
    SECTION("Sustain")
    {
        synth.noteOn(0, 60, 85);
        synth.cc(1, 64, 127);
        synth.noteOff(2, 60, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
        synth.cc(1, 64, 0);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
    }
    SECTION("Sostenuto")
    {
        synth.noteOn(0, 60, 85);
        synth.cc(1, 66, 127);
        synth.noteOff(2, 60, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
        synth.cc(1, 66, 0);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
    }
    SECTION("Sostenuto up first")
    {
        synth.noteOn(0, 60, 85);
        synth.cc(1, 66, 127);
        synth.cc(1, 64, 127);
        synth.noteOff(2, 60, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
        synth.cc(3, 66, 0);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
        synth.cc(4, 64, 0);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
    }
}

TEST_CASE("[Sustain] Sustain threshold default", "[sustain]") // #327
{
    api::Synth synth;
    synth.load(R"(
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 64, 1);
    synth.noteOff(0, 62, 85);
    synth.render();
    // The pedal holds the note
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*silence" } );
}

TEST_CASE("[Sustain] Sustain threshold", "[sustain]") // #327
{
    api::Synth synth;
    synth.load(R"(
        <global> sustain_lo=63
        <region> key=62 sample=*silence
        <region> key=62 sample=*sine trigger=release
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 64, 1);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
    synth.noteOn(0, 62, 85);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine", "*sine" } );
    synth.noteOn(0, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*silence", "*sine", "*sine" } );
    synth.cc(0, 64, 64);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*silence", "*sine", "*sine" } );
}

TEST_CASE("[Sustain] Sustain", "[sustain]") // #739
{
    api::Synth synth;
    synth.load(R"(
        <region> sample=*sine
    )");

    SECTION("1 note")
    {
        synth.noteOn(0, 62, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
        synth.cc(1, 64, 1);
        synth.noteOff(2, 62, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
        synth.cc(3, 64, 0);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 0 );
    }

    SECTION("2 notes")
    {
        synth.noteOn(0, 62, 85);
        synth.noteOn(0, 64, 85);
        synth.cc(1, 64, 1);
        synth.noteOff(2, 62, 85);
        synth.noteOff(2, 64, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 2 );
        synth.cc(3, 64, 0);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 0 );
    }

    SECTION("1 note after the pedal is depressed")
    {
        synth.cc(0, 64, 1);
        synth.noteOn(1, 62, 85);
        synth.noteOff(2, 62, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
        synth.cc(3, 64, 0);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 0 );
    }

    SECTION("2 notes, 1 after the pedal is depressed")
    {
        synth.noteOn(0, 62, 85);
        synth.cc(1, 64, 1);
        synth.noteOn(2, 64, 85);
        synth.noteOff(3, 62, 85);
        synth.noteOff(3, 64, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 2 );
        synth.cc(4, 64, 0);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 0 );
    }
}

TEST_CASE("[Sustain] Sustain cancels release (Flex EG)", "[sustain]") // #898
{
    api::Synth synth;
    synth.load(R"(
        <control> hint_sustain_cancels_release=1
        <region> sample=*sine
            eg01_ampeg=1 eg01_sustain=2
            eg01_time1=0 eg01_level1=0.00
            eg01_time2=0.06 eg01_level2=0.92
            eg01_time3=1.00 eg01_level3=0.00 eg01_shape3=-3
    )");
    synth.noteOn(0, 60, 63 );
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
    synth.noteOff(0, 60, 0 );
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { } );
    synth.render();
    synth.render();
    synth.cc(0, 64, 127);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
}

TEST_CASE("[Sustain] Sustain cancels release (Flex EG) is off by default", "[sustain]") // #898
{
    api::Synth synth;
    synth.load(R"(
        <region> sample=*sine
            eg01_ampeg=1 eg01_sustain=2
            eg01_time1=0 eg01_level1=0.00
            eg01_time2=0.06 eg01_level2=0.92
            eg01_time3=1.00 eg01_level3=0.00 eg01_shape3=-3
    )");
    synth.noteOn(0, 60, 63 );
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
    synth.noteOff(0, 60, 0 );
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { } );
    synth.render();
    synth.render();
    synth.cc(0, 64, 127);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { } );
}

TEST_CASE("[Sustain] Sustain cancels release", "[sustain]") // #898
{
    api::Synth synth;
    synth.load(R"(
        <control> hint_sustain_cancels_release=1
        <region> sample=*sine ampeg_release=10
    )");
    synth.noteOn(0, 60, 63 );
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
    synth.noteOff(0, 60, 0 );
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { } );
    synth.render();
    synth.render();
    synth.cc(0, 64, 127);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
}

TEST_CASE("[Sustain] Sustain cancels release is off by default", "[sustain]") // #898
{
    api::Synth synth;
    synth.load(R"(
        <region> sample=*sine ampeg_release=10
    )");
    synth.noteOn(0, 60, 63 );
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
    synth.noteOff(0, 60, 0 );
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { } );
    synth.render();
    synth.render();
    synth.cc(0, 64, 127);
    synth.render();
    REQUIRE( synth.playingSamples() == std::vector<std::string> { } );
}

TEST_CASE("[Sustain] Sostenuto", "[sustain][sostenuto]") // #739
{
    api::Synth synth;
    synth.loadAs("sostenuto.sfz", R"(
        <region> sample=*sine key=62
        <region> sample=*saw key=64
    )");

    SECTION("1 note")
    {
        synth.noteOn(0, 62, 85);
        synth.cc(1, 66, 1);
        synth.noteOff(2, 62, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
        synth.cc(3, 66, 0);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 0 );
    }

    SECTION("2 notes")
    {
        synth.noteOn(0, 62, 85);
        synth.noteOn(0, 64, 85);
        synth.cc(1, 66, 1);
        synth.noteOff(2, 62, 85);
        synth.noteOff(2, 64, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 2 );
        synth.cc(3, 66, 0);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 0 );
    }

    SECTION("1 note but after the pedal is depressed")
    {
        synth.cc(0, 66, 1);
        synth.noteOn(1, 62, 85);
        synth.noteOff(2, 62, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 0 );
    }

    SECTION("2 notes, 1 after the pedal is depressed")
    {
        synth.noteOn(0, 62, 85);
        synth.cc(1, 66, 1);
        synth.noteOn(2, 64, 85);
        synth.noteOff(3, 62, 85);
        synth.noteOff(3, 64, 85);
        synth.render();
        REQUIRE( synth.numPlayingVoices() == 1 );
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
    }
}

TEST_CASE("[Sustain] Release (Multiple notes, release_key ignores the pedal)", "[sustain][release]") // #324
{
    api::Synth synth;
    synth.loadAs("release.sfz", R"(
        <region> lokey=62 hikey=64 sample=*sine trigger=release_key
    )");
    synth.noteOn(0, 62, 85);
    synth.noteOn(0, 63, 78);
    synth.noteOn(0, 64, 34);
    synth.cc(0, 64, 127);
    synth.noteOff(0, 64, 0);
    synth.noteOff(0, 63, 2);
    synth.noteOff(0, 62, 85);
    synth.render();
    REQUIRE( synth.velocities() == std::vector<int> { 85, 78, 34 } );
}

TEST_CASE("[Sustain] Release (Multiple notes, release, cleared the delayed voices after)", "[sustain][release]") // #324
{
    api::Synth synth;
    synth.loadAs("release.sfz", R"(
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
    synth.render();
    REQUIRE( synth.numVoices() == 3 );
    synth.cc(0, 64, 0);
    synth.render();
    REQUIRE( synth.velocities() == std::vector<int> { 85, 85, 78, 78, 34, 34 } );

    // Nothing is left to release. The held note lets the release region play.
    synth.allSoundOff();
    synth.noteOn(0, 62, 50);
    synth.cc(0, 64, 127);
    synth.cc(1, 64, 0);
    synth.render();
    REQUIRE( synth.velocities() == std::vector<int> { 50 } );
}

TEST_CASE("[Sustain] Release (Multiple notes after pedal is down, release, cleared the delayed voices after)", "[sustain][release]") // #324
{
    api::Synth synth;
    synth.loadAs("release.sfz", R"(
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
    synth.render();
    REQUIRE( synth.numVoices() == 3 );
    synth.cc(3, 64, 0);
    synth.render();
    REQUIRE( synth.velocities() == std::vector<int> { 85, 85, 78, 78, 34, 34 } );

    // Nothing is left to release. The held note lets the release region play.
    synth.allSoundOff();
    synth.noteOn(0, 62, 50);
    synth.cc(0, 64, 127);
    synth.cc(1, 64, 0);
    synth.render();
    REQUIRE( synth.velocities() == std::vector<int> { 50 } );
}

TEST_CASE("[Sustain] Release (Multiple note ons during pedal down)", "[sustain][release]") // #324
{
    api::Synth synth;
    synth.loadAs("release.sfz", R"(
        <region> lokey=62 hikey=64 sample=*silence
        <region> lokey=62 hikey=64 sample=*sine trigger=release
            loopmode=one_shot ampeg_attack=0.02 ampeg_release=0.1
    )");
    synth.noteOn(0, 62, 85);
    synth.cc(0, 64, 127);
    synth.noteOff(0, 62, 0);
    synth.noteOn(0, 62, 78);
    synth.noteOff(0, 62, 2);
    synth.render();
    REQUIRE( synth.numVoices() == 2 );
    synth.cc(0, 64, 0);
    synth.render();
    REQUIRE( synth.velocities() == std::vector<int> { 78, 78, 85, 85 } );

    // Nothing is left to release. The held note lets the release region play.
    synth.allSoundOff();
    synth.noteOn(0, 62, 50);
    synth.cc(0, 64, 127);
    synth.cc(1, 64, 0);
    synth.render();
    REQUIRE( synth.velocities() == std::vector<int> { 50 } );
}

TEST_CASE("[Sustain] No release sample after the main sample stopped sounding by default", "[sustain][release]") // #324
{
    api::Synth synth;
    synth.addTestFile("closedhat.wav");
    synth.setSamplesPerBlock(4096);

    synth.loadAs("release.sfz", R"(
        <region> lokey=62 hikey=64 sample=closedhat.wav loop_mode=one_shot
        <region> lokey=62 hikey=64 sample=*sine trigger=release
            loopmode=one_shot ampeg_attack=0.02 ampeg_release=0.1
    )");
    synth.noteOn(0, 62, 85);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    synth.render(100);
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOff(0, 62, 0);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );

    synth.noteOn(0, 62, 85);
    synth.cc(0, 64, 127);
    synth.render();
    REQUIRE( synth.numVoices() == 1 );
    synth.render(100);
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOff(0, 62, 0);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.cc(0, 64, 0);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
}

TEST_CASE("[Sustain] If rt_dead is active the release sample can sound after the attack sample died", "[sustain][release]") // #324
{
    api::Synth synth;
    synth.addTestFile("closedhat.wav");
    synth.setSamplesPerBlock(4096);
    synth.load(R"(
        <region> lokey=62 hikey=64 sample=closedhat.wav loop_mode=one_shot
        <region> lokey=62 hikey=64 sample=*sine trigger=release rt_dead=on
            loop_mode=one_shot ampeg_attack=0.02 ampeg_release=0.1
    )");
    synth.noteOn(0, 62, 85);
    synth.render(100);
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOff(0, 62, 0);
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
    synth.allSoundOff();

    synth.noteOn(0, 62, 85);
    synth.cc(0, 64, 127);
    synth.render(100);
    REQUIRE( synth.numVoices() == 0 );
    synth.noteOff(0, 62, 0);
    synth.render();
    REQUIRE( synth.numVoices() == 0 );
    synth.cc(0, 64, 0);
    REQUIRE( synth.playingSamples() == std::vector<std::string> { "*sine" } );
}

TEST_CASE("[Sustain] Minimum note duration", "[sustain]") // #1378
{
    api::Synth synth;
    REQUIRE( synth.read<float>("/minimum_note_duration") == 0.0f );
    synth.setOption("/minimum_note_duration", -1.0f);
    synth.render();
    REQUIRE( synth.read<float>("/minimum_note_duration") == 0.0f );

    const auto blocksUntilSilent = [](float minimumNoteDuration) {
        api::Synth other;
        other.setSamplesPerBlock(480);
        other.setOption("/minimum_note_duration", minimumNoteDuration);
        other.load("<region> sample=*sine ampeg_release=0");
        other.noteOn(0, 60, 100);
        other.noteOff(10, 60, 0);
        int numBlocks = 0;
        for (; other.numVoices() > 0 && numBlocks < 100; ++numBlocks)
            other.render();

        return numBlocks;
    };

    // With 100 ms at 48 kHz, a note released after 10 samples has its
    // release postponed by about 10 blocks of 480 samples
    const int baseline = blocksUntilSilent(0.0f);
    REQUIRE( baseline < 100 );
    const int postponed = blocksUntilSilent(0.1f);
    REQUIRE( postponed - baseline >= 8 );
    REQUIRE( postponed - baseline <= 11 );
    // A note longer than the minimum is not affected
    REQUIRE( blocksUntilSilent(0.0001f) == baseline );
}

TEST_CASE("[Sustain] hint_sustain_cancels_release only lasts for its file", "[sustain]") // #1428
{
    api::Synth synth;
    // Whether the pedal holds a released note again
    const auto pedalHolds = [&synth](const std::string& name, const std::string& control) {
        synth.loadAs(name, control + " <region> sample=*sine ampeg_release=10");
        synth.noteOn(0, 60, 100);
        synth.noteOff(1, 60);
        synth.render();
        synth.cc(0, 64, 127);
        synth.render();
        const int numHeld = synth.numPlayingVoices();
        synth.allSoundOff();
        synth.cc(0, 64, 0);
        return numHeld == 1;
    };
    CHECK(!pedalHolds("plain.sfz", ""));
    CHECK(pedalHolds("on.sfz", "<control> hint_sustain_cancels_release=1"));

    // A file without the hint goes back to the default
    CHECK(!pedalHolds("plain.sfz", ""));

    // ...or to what the host set
    synth.setOption("/sustain_cancels_release", true);
    CHECK(!pedalHolds("off.sfz", "<control> hint_sustain_cancels_release=0"));
    CHECK(pedalHolds("plain.sfz", ""));
}

TEST_CASE("[Sustain] Delayed release layers do not steal the attack voice from later layers", "[sustain][sostenuto][release][polyphony]")
{
    for (int pedalCC : { 64, 66 }) {
        CAPTURE(pedalCC);
        api::Synth synth { R"(
            <group> key=60 ampeg_release=5 off_mode=fast note_polyphony=1 note_selfmask=off
            <region> sample=*silence
            <region> sample=*sine trigger=release
            <region> sample=*saw trigger=release
        )" };
        synth.noteOn(0, 60, 64);
        synth.render();
        synth.cc(0, pedalCC, 127);
        synth.render();
        synth.noteOff(0, 60);
        synth.render();
        REQUIRE( api::numReleaseVoices(synth) == 0 );

        synth.cc(0, pedalCC, 0);
        synth.settle();
        REQUIRE( synth.playingSamples() == std::vector<std::string> { "*saw" } );
    }
}

namespace {

/// Plays the key 60 for 0.2 s, and releases it: directly if the CC is 0, or with the
/// sustain or the sostenuto pedal
void releaseThroughPedal(api::Synth& synth, int pedalCC, int velocity = 64)
{
    synth.noteOn(0, 60, velocity);
    synth.render();
    if (pedalCC != 0)
        synth.cc(0, pedalCC, 127);

    synth.render(8);
    synth.noteOff(0, 60);
    if (pedalCC != 0) {
        synth.render();
        REQUIRE( api::numReleaseVoices(synth) == 0 );
        synth.cc(0, pedalCC, 0);
    }

    synth.settle();
}

using Samples = std::vector<std::string>;

} // namespace

TEST_CASE("[Sustain] The pedals start the releases in the order of the file, as a note-off", "[sustain][sostenuto][release][polyphony]")
{
    const int pedalCC = GENERATE(0, 64, 66);
    CAPTURE(pedalCC);

    SECTION("rt_dead last")
    {
        api::Synth synth { R"(
            <group> key=60 off_mode=fast note_polyphony=1 note_selfmask=off
            <region> sample=*silence
            <region> sample=*sine trigger=release
            <region> sample=*saw trigger=release rt_dead=on
        )" };
        releaseThroughPedal(synth, pedalCC);
        REQUIRE( synth.playingSamples() == Samples { "*saw" } );
    }

    SECTION("rt_dead first")
    {
        api::Synth synth { R"(
            <group> key=60 off_mode=fast note_polyphony=1 note_selfmask=off
            <region> sample=*silence
            <region> sample=*saw trigger=release rt_dead=on
            <region> sample=*sine trigger=release
        )" };
        releaseThroughPedal(synth, pedalCC);
        REQUIRE( synth.playingSamples() == Samples { "*sine" } );
    }

    SECTION("The release of an attack chokes the next one")
    {
        api::Synth synth { R"(
            <group> key=60 off_mode=fast note_polyphony=2 note_selfmask=off
            <region> sample=*silence
            <region> sample=*silence
            <region> sample=*sine trigger=release
        )" };
        releaseThroughPedal(synth, pedalCC);
        REQUIRE( synth.playingSamples() == Samples { "*sine" } );
    }
}

TEST_CASE("[Sustain] The releases of the pedals choke other notes with off_by", "[sustain][sostenuto][release][choke]")
{
    const int pedalCC = GENERATE(0, 64, 66);
    const char* rtDead = GENERATE("", " rt_dead=on");
    CAPTURE(pedalCC, rtDead);
    api::Synth synth { std::string(R"(
        <region> key=60 sample=*silence
        <region> key=62 sample=*triangle group=5 off_by=7 off_mode=fast
        <region> key=60 sample=*sine group=7 trigger=release)") + rtDead };
    synth.noteOn(0, 62, 64);
    releaseThroughPedal(synth, pedalCC);
    REQUIRE( synth.playingSamples() == Samples { "*sine" } );
}

TEST_CASE("[Sustain] lotimer and hitimer follow the previous release layers, for a pedal as for a note-off", "[sustain][sostenuto][release][trigger]")
{
    const int pedalCC = GENERATE(0, 64, 66);
    CAPTURE(pedalCC);

    SECTION("lotimer")
    {
        api::Synth synth { R"(
            <group> key=60
            <region> sample=*silence
            <region> sample=*sine trigger=release
            <region> sample=*saw trigger=release lotimer=0.1
        )" };
        releaseThroughPedal(synth, pedalCC);
        REQUIRE( synth.playingSamples() == Samples { "*sine" } );
    }

    SECTION("hitimer")
    {
        api::Synth synth { R"(
            <group> key=60
            <region> sample=*silence
            <region> sample=*sine trigger=release
            <region> sample=*saw trigger=release hitimer=0.1
        )" };
        releaseThroughPedal(synth, pedalCC);
        REQUIRE( synth.playingSamples() == Samples { "*saw", "*sine" } );
    }
}

TEST_CASE("[Sustain] lotimer lets a pedal release all the notes of a chord", "[sustain][release][trigger]")
{
    api::Synth synth { R"(
        <region> sample=*silence
        <region> sample=*sine trigger=release lotimer=0.1
    )" };
    synth.cc(0, 64, 127);
    for (int key : { 60, 64, 67 })
        synth.noteOn(0, key, 64);

    synth.render(8);
    for (int key : { 60, 64, 67 })
        synth.noteOff(0, key);

    synth.cc(1, 64, 0);
    synth.render();
    REQUIRE( api::numReleaseVoices(synth) == 3 );
}

TEST_CASE("[Sustain] A pedal does not release a note whose key is held", "[sustain][sostenuto][release]")
{
    const int pedalCC = GENERATE(64, 66);
    const char* rtDead = GENERATE("", " rt_dead=on");
    CAPTURE(pedalCC, rtDead);
    api::Synth synth { std::string(R"(
        <region> key=60 sample=*sine
        <region> key=60 sample=*saw trigger=release)") + rtDead };

    SECTION("Held since before the pedal")
    {
        synth.noteOn(0, 60, 64);
        synth.render();
        synth.cc(0, pedalCC, 127);
        synth.render();
        synth.cc(0, pedalCC, 0);
        synth.settle();
        REQUIRE( synth.playingSamples() == Samples { "*sine" } );

        synth.noteOff(0, 60);
        synth.settle();
        REQUIRE( synth.playingSamples() == Samples { "*saw" } );
    }

    SECTION("Played again with the pedal down")
    {
        synth.noteOn(0, 60, 64);
        synth.render();
        synth.cc(0, pedalCC, 127);
        synth.render();
        synth.noteOff(0, 60);
        synth.render();
        synth.noteOn(0, 60, 64);
        synth.render();
        synth.cc(0, pedalCC, 0);
        synth.settle();
        REQUIRE( synth.playingSamples() == Samples { "*sine", "*sine" } );

        synth.noteOff(0, 60);
        synth.settle();
        REQUIRE( synth.playingSamples() == Samples { "*saw", "*saw" } );
    }
}

TEST_CASE("[Sustain] A pedal releases the notes which are off with /note_off_releases_oldest", "[sustain][release]")
{
    api::Synth synth { R"(
        <region> key=60 sample=*sine
        <region> key=60 sample=*saw trigger=release
    )" };
    synth.setOption("/note_off_releases_oldest", true);
    synth.cc(0, 64, 127);
    synth.noteOn(0, 60, 64);
    synth.render();
    synth.noteOff(0, 60);
    synth.render();
    synth.noteOn(0, 60, 64);
    synth.render();
    synth.cc(0, 64, 0);
    synth.settle();
    REQUIRE( synth.playingSamples() == Samples { "*saw", "*sine" } );

    synth.noteOff(0, 60);
    synth.settle();
    REQUIRE( synth.playingSamples() == Samples { "*saw", "*saw" } );
}

TEST_CASE("[Sustain] The releases take the velocity of their attack", "[sustain][sostenuto][release]")
{
    const int pedalCC = GENERATE(0, 64, 66);
    const char* rtDead = GENERATE("", " rt_dead=on");
    CAPTURE(pedalCC, rtDead);
    api::Synth synth { std::string(R"(
        <region> key=60 sample=*silence
        <region> key=60 sample=*sine trigger=release)") + rtDead };
    synth.noteOn(0, 60, 100);
    synth.render();
    releaseThroughPedal(synth, pedalCC, 40);
    REQUIRE( synth.voices() == std::vector<api::Voice> { { "note_off", 60, 40 }, { "note_off", 60, 100 } } );
}

TEST_CASE("[Sustain] The sustain and sostenuto pedals can have the same CC", "[sustain][sostenuto][release]")
{
    api::Synth synth { R"(
        <global> sustain_cc=64 sostenuto_cc=64
        <region> key=60 sample=*silence
        <region> key=60 sample=*sine trigger=release
    )" };
    releaseThroughPedal(synth, 64);
    REQUIRE( synth.playingSamples() == Samples { "*sine" } );
}
