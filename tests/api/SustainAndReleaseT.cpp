// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// What a note-off does: the release regions, the sustain and sostenuto pedals

#include "ApiHelpers.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

using Catch::Approx;

static int numReleaseVoices(api::Synth& synth)
{
    const auto voices = synth.voices();
    return static_cast<int>(std::count_if(voices.begin(), voices.end(), [](const api::Voice& voice) {
        return voice.trigger == "note_off";
    }));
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
    for (int numAttacks = 1; numAttacks <= 3; ++numAttacks) {
        CAPTURE( numAttacks );
        api::Synth synth;
        std::string sfz;
        for (int attack = 0; attack < numAttacks; ++attack)
            sfz += "<region> sample=*sine key=60 trigger=first\n";

        sfz += "<region> sample=*saw key=60 trigger=release ampeg_release=1\n";
        synth.load(sfz);
        synth.noteOn(0, 60, 64);
        synth.render();
        REQUIRE( synth.numVoices() == numAttacks );
        REQUIRE( numReleaseVoices(synth) == 0 );

        synth.noteOff(0, 60, 64);
        synth.render();
        CHECK( numReleaseVoices(synth) == numAttacks );
    }
}

TEST_CASE("[Sustain] Retriggered attacks keep a single release voice", "[sustain][release]")
{
    api::Synth synth;
    synth.load(R"(
        <region> sample=*sine key=60 ampeg_release=1
        <region> sample=*saw key=60 trigger=release ampeg_release=1
    )");
    synth.noteOn(0, 60, 64);
    synth.render();
    synth.noteOn(0, 60, 64);
    synth.render();
    REQUIRE( synth.numVoices() == 2 );
    REQUIRE( numReleaseVoices(synth) == 0 );

    synth.noteOff(0, 60, 64);
    synth.render();
    REQUIRE( numReleaseVoices(synth) == 1 );
}

TEST_CASE("[Sustain] Other release paths keep a single voice with multiple attacks", "[sustain][release]")
{
    const auto load = [](api::Synth& synth, const std::string& releaseRegion) {
        std::string sfz;
        for (int attack = 0; attack < 3; ++attack)
            sfz += "<region> sample=*sine key=60 trigger=first ampeg_release=1\n";

        synth.load(sfz + releaseRegion);
    };

    for (const char* trigger : { "release_key", "release rt_dead=on" }) {
        CAPTURE( trigger );
        api::Synth synth;
        load(synth, "<region> sample=*saw key=60 trigger=" + std::string(trigger) + " ampeg_release=1\n");
        synth.noteOn(0, 60, 64);
        synth.render();
        REQUIRE( synth.numVoices() == 3 );
        REQUIRE( numReleaseVoices(synth) == 0 );

        synth.noteOff(0, 60, 64);
        synth.render();
        REQUIRE( numReleaseVoices(synth) == 1 );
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
        REQUIRE( numReleaseVoices(synth) == 0 );

        synth.cc(0, ccNumber, 0);
        synth.render();
        REQUIRE( numReleaseVoices(synth) == 1 );
    }
}

TEST_CASE("[Sustain] Release gain matches the attack voice count", "[sustain][release]")
{
    constexpr int sampleRate = api::Synth::sampleRate;
    constexpr int blockSize = api::Synth::blockSize;
    constexpr int noteOnFrame = sampleRate / 2;
    constexpr int noteOffFrame = 3 * sampleRate / 2;
    constexpr int fitEndFrame = 2 * sampleRate;
    constexpr int numBlocks = fitEndFrame / blockSize + 1;
    constexpr double pi = 3.14159265358979323846;

    const auto makeSample = [](double frequency, double duration) {
        std::vector<float> frames(static_cast<size_t>(duration * sampleRate));
        for (size_t i = 0; i < frames.size(); ++i) {
            const double t = static_cast<double>(i) / sampleRate;
            const double envelope = std::min(1.0, t / 0.02) * std::min(1.0, (duration - t) / 0.10);
            frames[i] = static_cast<float>(0.5 * std::sin(2.0 * pi * frequency * t) * envelope);
        }

        return frames;
    };

    const char* sustainNames[] { "sustain-f.wav", "sustain-p.wav", "sustain-q.wav" };
    const std::vector<float> sustainSamples[] {
        makeSample(660.0, 2.0),
        makeSample(1320.0, 2.0),
        makeSample(990.0, 2.0),
    };
    const std::vector<float> releaseSample = makeSample(310.0, 0.5);

    const auto render = [&](int numAttacks, bool withRelease) {
        api::Synth synth;
        for (int i = 0; i < 3; ++i)
            synth.addSample(sustainNames[i], sustainSamples[i]);

        synth.addSample("release.wav", releaseSample);
        std::string sfz;
        for (int i = 0; i < numAttacks; ++i) {
            sfz += "<region> sample=";
            sfz += sustainNames[i];
            sfz += " key=60 pitch_keycenter=c4 trigger=first\n";
        }

        if (withRelease)
            sfz += "<region> sample=release.wav key=60 pitch_keycenter=c4 trigger=release loop_mode=one_shot\n";

        synth.load(sfz);
        std::vector<float> output;
        output.reserve(static_cast<size_t>(numBlocks * blockSize));
        for (int block = 0; block < numBlocks; ++block) {
            if (block == noteOnFrame / blockSize)
                synth.noteOn(noteOnFrame % blockSize, 60, 64);

            if (block == noteOffFrame / blockSize)
                synth.noteOff(noteOffFrame % blockSize, 60, 64);

            const auto stereo = synth.renderStereo();
            for (int frame = 0; frame < blockSize; ++frame)
                output.push_back(0.5f * (stereo.left[frame] + stereo.right[frame]));
        }

        return output;
    };

    std::array<std::vector<float>, 3> releaseComponents;
    for (int numAttacks = 1; numAttacks <= 3; ++numAttacks) {
        const std::vector<float> base = render(numAttacks, false);
        const std::vector<float> withRelease = render(numAttacks, true);
        REQUIRE( withRelease.size() == base.size() );
        std::vector<float>& component = releaseComponents[numAttacks - 1];
        component.resize(base.size());
        float earlyPeak = 0.0f;
        for (size_t i = 0; i < base.size(); ++i) {
            component[i] = withRelease[i] - base[i];
            if (i < static_cast<size_t>(noteOffFrame))
                earlyPeak = std::max(earlyPeak, std::abs(component[i]));
        }

        CAPTURE( numAttacks );
        CHECK( earlyPeak == 0.0f );
    }

    double referenceEnergy = 0.0;
    for (int i = noteOffFrame; i < fitEndFrame; ++i) {
        const double sample = releaseComponents[0][i];
        referenceEnergy += sample * sample;
    }

    REQUIRE( referenceEnergy > 0.0 );
    for (int numAttacks = 1; numAttacks <= 3; ++numAttacks) {
        double dot = 0.0;
        for (int i = noteOffFrame; i < fitEndFrame; ++i) {
            dot += static_cast<double>(releaseComponents[numAttacks - 1][i])
                * releaseComponents[0][i];
        }

        CAPTURE( numAttacks );
        CHECK( dot / referenceEnergy == Approx(static_cast<double>(numAttacks)).margin(1e-5) );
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
