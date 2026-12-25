// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// The synth as a whole: loading files, its settings and its voices

#include "ApiHelpers.h"
#include <string>
#include <vector>

using api::OSC;

TEST_CASE("[Synth] Play and check active voices", "[synth]") // bd5f491f
{
    api::Synth synth { R"(
        <region> sample=*noise ampeg_decay=0.1 ampeg_sustain=0 hivel=30
        <region> sample=*noise ampeg_decay=0.2 ampeg_sustain=0 lovel=31
    )" };
    synth.noteOn(0, 36, 24);
    synth.noteOn(0, 36, 89);
    synth.render();
    REQUIRE(synth.numVoices() == 2);

    SECTION("The voices end")
    {
        synth.renderSeconds(0.5f);
        REQUIRE(synth.numVoices() == 0);
    }

    SECTION("All sound off")
    {
        synth.allSoundOff();
        synth.render();
        REQUIRE(synth.numVoices() == 0);
    }

    SECTION("Change the number of voices while playing")
    {
        synth.setNumVoices(8);
        synth.render();
        REQUIRE(synth.numVoices() == 2);
        REQUIRE(synth.read<int32_t>("/num_voices") == 8);
    }
}

TEST_CASE("[Synth] The block size and the sample rate reach all the voices, even new ones", "[synth]") // bd5f491f
{
    // Each voice plays another key
    const auto render = [](api::Synth& synth, int numVoices) {
        synth.load("<region> sample=*sine ampeg_attack=0.01 cutoff=2000 lfo1_freq=5 lfo1_pitch=100");
        synth.setNumVoices(numVoices);
        for (int key = 0; key < numVoices; ++key)
            synth.noteOn(0, key, 100);

        REQUIRE(synth.numVoices() == numVoices);
        const auto output = synth.render(2048 / synth.samplesPerBlock());
        synth.allSoundOff();
        return output;
    };
    const auto expected = [&render](int sampleRate, int blockSize, int numVoices) {
        api::Synth synth;
        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);
        return render(synth, numVoices);
    };

    api::Synth synth;
    synth.setSamplesPerBlock(256);
    synth.setSampleRate(96000);
    CHECK(api::maxDifference(render(synth, 64), expected(96000, 256, 64)) == 0.0f);
    CHECK(api::maxDifference(render(synth, 8), expected(96000, 256, 8)) == 0.0f);
    synth.setSamplesPerBlock(128);
    synth.setSampleRate(44100);
    CHECK(api::maxDifference(render(synth, 8), expected(44100, 128, 8)) == 0.0f);
    CHECK(api::maxDifference(render(synth, 100), expected(44100, 128, 100)) == 0.0f);
}

TEST_CASE("[Synth] Check that we can change the size of the preload before and after loading", "[synth]") // 6713640b
{
    const auto render = [](bool change) {
        api::Synth synth;
        synth.addTestFile("looped_flute.wav");
        sfizz_enable_freewheeling(synth.get()); // Waits for the samples
        sfizz_set_preload_size(synth.get(), 512);
        synth.load("<region> sample=looped_flute.wav");
        if (change)
            sfizz_set_preload_size(synth.get(), 1024);

        synth.noteOn(0, 36, 24);
        synth.noteOn(0, 36, 89);
        auto output = synth.render();
        if (change)
            sfizz_set_preload_size(synth.get(), 2048);

        const auto next = synth.render(4);
        output.insert(output.end(), next.begin(), next.end());
        return output;
    };
    const auto output = render(true);
    CHECK(api::rms(output) > 0.0);
    CHECK(api::maxDifference(output, render(false)) == 0.0f);
}

TEST_CASE("[Synth] Regions without their sample are not in the slots of the keys and keyswitches", "[synth][keyswitch]") // #1488
{
    api::Synth synth { R"(
        <region> key=60 sample=*sine sw_last=24
        <region> lokey=70 hikey=127 sample=*sine sw_lolast=26 sw_hilast=27
        <region> key=60 sample=*sine sw_last=30 sw_lolast=26 sw_hilast=27
        <region> key=61 sample=doesNotExist.wav sw_last=25
        <region> key=62 sample=doesNotExist.wav sw_lolast=28 sw_hilast=29
    )", 1 };

    std::vector<int> expected { 60 };
    for (int key = 70; key < 128; ++key)
        expected.push_back(key);

    REQUIRE(synth.slots("/key/slots") == expected);
    REQUIRE(synth.slots("/sw/last/slots") == std::vector<int> { 24, 26, 27 });
}

TEST_CASE("[Synth] Regions without their sample keep their number and never play", "[synth]") // #1487
{
    api::Synth synth { R"(
        <region> key=60 sample=*sine
        <region> key=60 sample=doesNotExist.wav on_locc20=1 on_hicc20=127 tune_oncc21=100 output=3 eq1_gain=3
        <region> key=60
        <region> key=60 sample=doesNotExist.wav oscillator=on
        <region> key=62 sample=*saw eq1_gain=3
        <region> key=64 sample=doesNotExist.wav sw_last=24
    )", 1 };
    REQUIRE(synth.numRegions() == 6);
    REQUIRE(synth.slots("/key/slots") == std::vector<int> { 60, 62 });
    REQUIRE(synth.slots("/sw/last/slots").empty());
    REQUIRE(synth.read<int32_t>("/num_outputs") == 1);
    REQUIRE_FALSE(synth.usesCC(20));
    REQUIRE_FALSE(synth.usesCC(21));

    synth.noteOn(0, 60, 100);
    synth.cc(0, 20, 64);
    synth.render();
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "*sine" });

    // The messages reach the regions of the file, and changing a region without
    // its sample does not make it play
    CHECK(synth.sendAndRead("/region4/eq0/gain", 6.0f) == 6.0f);
    CHECK(synth.sendAndRead("/region1/eq0/gain", 6.0f) == 6.0f);
    CHECK(synth.sendAndReadAll<int32_t>("/region1/key_range", { 62, 62 }) == std::vector<int32_t> { 60, 60 });
    CHECK(synth.read<std::string>("/region4/sample") == "*saw");
    CHECK(synth.read<OSC>("/region4/enabled") == OSC::True);
    CHECK(synth.read<float>("/region1/eq0/frequency") == 50.0f);
    CHECK(synth.read<OSC>("/region1/enabled") == OSC::False);

    synth.allSoundOff();
    synth.noteOn(0, 62, 100);
    synth.render();
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "*saw" });
}

TEST_CASE("[Synth] Failed load clears half-parsed instrument state", "[synth]") // #1428
{
    api::Synth synth;
    REQUIRE(!synth.tryLoad("test.sfz", R"(
        <control> label_cc42=Cutoff
        <curve> v000=0 v127=1
        <master>
        <group>
    )"));

    REQUIRE(synth.numRegions() == 0);
    REQUIRE(synth.read<int32_t>("/num_groups") == 0);
    REQUIRE(synth.read<int32_t>("/num_masters") == 0);
    REQUIRE(synth.read<OSC>("/cc42/label") == OSC::None);
    REQUIRE(synth.read<std::string>("/cc7/label") == "Volume");
    REQUIRE(synth.query<int32_t>("/num_unknown_opcodes") == 0);
}

TEST_CASE("[Synth] The buffer pool does not run dry with crossfades and an amplitude LFO", "[synth][crossfade][lfo]") // #1404
{
    api::Synth synth { R"(
        <region> sample=*noise
        xfin_locc1=0 xfin_hicc1=64 xfout_locc1=64 xfout_hicc1=127
        amplfo_freq=5 amplfo_depth=3 gain_cc1=24
    )" };
    synth.log();
    synth.noteOn(0, 60, 100);
    for (int i = 0; i < 10; ++i) {
        synth.cc(0, 1, 16 + 8 * i);
        synth.render();
    }
    REQUIRE( synth.numVoices() == 1 );
    for (const auto& line : synth.log())
        REQUIRE( line.text.find("No free buffers") == std::string::npos );
}

TEST_CASE("[Synth] shouldReloadFile false when no file loaded", "[synth]") // #1344
{
    api::Synth synth;
    REQUIRE_FALSE(sfizz_should_reload_file(synth.get()));
}

TEST_CASE("[Synth] A note-off releases the oldest held note of its key", "[synth]") // #1456
{
    // The same key struck again before its note-off: the note-off ends the first
    // note only, the second one keeps playing until its own note-off.
    api::Synth synth { R"(
        <region> sample=*sine ampeg_release=0.01
        <region> sample=*saw ampeg_release=0.01
    )" };
    synth.noteOn(0, 60, 100);
    synth.render();
    synth.noteOn(0, 60, 100);
    synth.render();
    REQUIRE( synth.numVoices() == 4 );
    synth.noteOff(0, 60);
    synth.settle();
    REQUIRE( synth.numVoices() == 2 );
    synth.noteOff(0, 60);
    synth.settle();
    REQUIRE( synth.numVoices() == 0 );
}
