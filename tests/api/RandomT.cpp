// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <cmath>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

using SynthPtr = std::unique_ptr<sfizz_synth_t, api::Deleter>;

// Key 60 uses several random values, and the others one kind of noise
static const char* const randomFile = R"(
    <region> key=60 sample=*saw amp_random=12 pitch_random=1200 delay_random=0.01
        oscillator_phase=-1 cutoff=1000 fil_random=1200 pan_oncc136=100
        lfo1_freq=50 lfo1_wave=12 lfo1_volume=6
    <region> key=61 sample=*noise
    <region> key=62 sample=*gnoise
)";

static api::Synth::Stereo play(api::Synth& synth, const std::vector<int>& keys)
{
    for (int key : keys)
        synth.noteOn(0, key, 100);

    const auto output = synth.renderStereo(8);
    for (int key : keys)
        synth.noteOff(0, key);

    synth.settle();
    return output;
}

TEST_CASE("[Random] The same seed gives the same output", "[random]")
{
    // Each opcode alone, or another one could hide that it ignores the seed
    const struct { const char* name; const char* sfz; } cases[] {
        { "amp_random", R"(<region> sample=*sine amp_random=24)" },
        { "pitch_random", R"(<region> sample=*sine pitch_random=1200)" },
        { "delay_random", R"(<region> sample=*sine delay_random=0.02)" },
        { "offset_random", R"(<region> sample=ramp.wav offset_random=40000)" },
        { "oscillator_phase", R"(<region> sample=*sine oscillator_phase=-1)" },
        { "fil_random", R"(<region> sample=*saw cutoff=500 fil_random=2400)" },
        { "unipolar random CC", R"(<region> sample=*sine volume_oncc135=-24)" },
        { "bipolar random CC", R"(<region> sample=*sine volume_oncc136=-24)" },
        { "sample-and-hold LFO", R"(<region> sample=*sine lfo1_freq=100 lfo1_wave=12 lfo1_volume=12)" },
        { "noise", R"(<region> sample=*noise)" },
        { "gnoise", R"(<region> sample=*gnoise)" },
        { "lorand and hirand on a note on", R"(
            <region> sample=*sine hirand=0.5
            <region> sample=*saw lorand=0.5
        )" },
        { "lorand and hirand on a note off", R"(
            <global> trigger=release_key
            <region> sample=*sine hirand=0.5
            <region> sample=*saw lorand=0.5
        )" },
        { "lorand and hirand on a CC", R"(
            <global> hikey=-1 start_locc20=64 start_hicc20=127
            <region> sample=*sine hirand=0.5
            <region> sample=*saw lorand=0.5
        )" },
    };
    std::vector<float> ramp(48000);
    for (size_t i = 0; i < ramp.size(); ++i)
        ramp[i] = static_cast<float>(i) / static_cast<float>(ramp.size());

    for (const auto& c : cases) {
        CAPTURE( c.name );
        api::Synth first, second;
        for (api::Synth* synth : { &first, &second }) {
            synth->addSample("ramp.wav", ramp);
            synth->load(c.sfz);
        }

        // Enough notes for two seeds not to choose the same regions by chance
        const auto playNotes = [](api::Synth& synth) {
            std::vector<float> output;
            const auto render = [&] {
                const auto block = synth.render(2);
                output.insert(output.end(), block.begin(), block.end());
            };
            for (int note = 0; note < 16; ++note) {
                synth.noteOn(0, 60, 100);
                render();
                synth.noteOff(0, 60);
                render();
                synth.cc(0, 20, 127);
                render();
                synth.cc(0, 20, 0);
                synth.allSoundOff();
                synth.render();
            }
            return output;
        };

        first.setOption("/random_seed", 1234);
        second.setOption("/random_seed", 1234);
        const auto output = playNotes(first);
        REQUIRE( api::peak(output) > 0.01f );
        // Another synth on the same thread changes nothing
        REQUIRE( api::same(output, playNotes(second)) );

        // The next notes have other values
        const auto next = playNotes(first);
        REQUIRE( api::maxDifference(output, next) > 0.01f );
        REQUIRE( api::same(next, playNotes(second)) );

        second.setOption("/random_seed", 1235);
        REQUIRE( api::maxDifference(output, playNotes(second)) > 0.01f );
    }
}

TEST_CASE("[Random] A new seed leaves the voices which already sound", "[random]")
{
    for (const char* sfz : {
        R"(<region> sample=*noise)",
        R"(<region> sample=*gnoise)",
        R"(<region> sample=*sine amp_random=24 lfo1_freq=100 lfo1_wave=12 lfo1_volume=6)",
    }) {
        CAPTURE( sfz );
        api::Synth expected { sfz };
        api::Synth reseeded { sfz };
        expected.noteOn(0, 60, 100);
        reseeded.noteOn(0, 60, 100);
        REQUIRE( api::same(expected.render(2), reseeded.render(2)) );
        reseeded.setOption("/random_seed", 1234);
        REQUIRE( api::same(expected.render(4), reseeded.render(4)) );
    }
}

TEST_CASE("[Random] Setting the seed restarts the sequence, and a load does not", "[random]")
{
    api::Synth synth { "<region> sample=*sine amp_random=24" };
    const auto level = [&] { return api::peak(play(synth, { 60 })); };
    const std::vector<float> levels { level(), level(), level() };
    REQUIRE( levels[0] != levels[1] );
    REQUIRE( levels[1] != levels[2] );

    synth.setOption("/random_seed", 1); // As in api::Synth
    REQUIRE( level() == levels[0] );
    synth.load("<region> sample=*sine amp_random=24");
    REQUIRE( level() == levels[1] );
    synth.send("/random_seed", 1);
    REQUIRE( level() == levels[0] );
}

TEST_CASE("[Random] Each new synth has its own seed", "[random][host]")
{
    const auto makeSynth = [] {
        SynthPtr synth { sfizz_create_synth() };
        REQUIRE( sfizz_load_string(synth.get(), "random.sfz", "<region> sample=*noise") );
        return synth;
    };
    const auto seed = [](const SynthPtr& synth) {
        sfizz_value_t value {};
        REQUIRE( sfizz_get_option(synth.get(), "/random_seed", &value) );
        REQUIRE( value.type == 'i' );
        return value.i;
    };
    const auto noise = [](const SynthPtr& synth) {
        std::vector<float> left(1024), right(1024);
        float* channels[] { left.data(), right.data() };
        sfizz_send_note_on(synth.get(), 0, 60, 127);
        sfizz_render_block(synth.get(), channels, 2, 1024);
        return left;
    };

    const SynthPtr first = makeSynth();
    const SynthPtr second = makeSynth();
    REQUIRE( seed(first) != seed(second) );
    const std::vector<float> output = noise(first);
    REQUIRE( api::maxDifference(output, noise(second)) > 0.01f );

    // The seed that a synth picked gives the same output again
    const SynthPtr third = makeSynth();
    REQUIRE( sfizz_set_option(third.get(), "/random_seed", sfizz_value_int(seed(first))) );
    REQUIRE( api::same(output, noise(third)) );
}

TEST_CASE("[Random] Range of the seed", "[random][host]")
{
    api::Synth synth;
    REQUIRE( synth.sendAndRead("/random_seed", 16777215) == 16777215 );
    REQUIRE( synth.sendAndRead("/random_seed", 16777214) == 16777214 );
    REQUIRE( synth.sendAndRead("/random_seed", 16777216) == 16777215 );
    REQUIRE( synth.sendAndRead("/random_seed", -1) == 0 );
    REQUIRE_FALSE( sfizz_set_option(synth.get(), "/random_seed", sfizz_value_float(1.0f)) );
}

TEST_CASE("[Random] The length of a noise does not change the values after it", "[random]")
{
    for (int noise : { 61, 62 }) {
        CAPTURE( noise );
        const auto noteAfter = [&](int numBlocks) {
            api::Synth synth { randomFile };
            synth.noteOn(0, noise, 100);
            synth.render(numBlocks);
            synth.allSoundOff();
            synth.render();
            // The next noise is the same too
            auto output = play(synth, { 60 }).left;
            const auto nextNoise = play(synth, { noise }).left;
            output.insert(output.end(), nextNoise.begin(), nextNoise.end());
            return output;
        };
        REQUIRE( api::same(noteAfter(1), noteAfter(7)) );
    }
}

TEST_CASE("[Random] A sample-and-hold LFO does not change the values after it", "[random][lfo]")
{
    const char* const file = R"(
        <region> key=60 sample=*sine amp_random=24
        <region> key=61 sample=*sine lfo1_freq=100 lfo1_wave=12 lfo1_wave2=12 lfo1_ratio2=1.7 lfo1_volume=6
    )";
    const auto notesAfter = [&](int blockSize, int numFrames) {
        api::Synth synth { file };
        synth.setSamplesPerBlock(blockSize);
        synth.noteOn(0, 61, 100);
        synth.render(numFrames / blockSize);
        synth.allSoundOff();
        synth.setSamplesPerBlock(api::Synth::blockSize);
        // A second LFO takes the same values too
        auto output = play(synth, { 60 }).left;
        const auto nextLFO = play(synth, { 61 }).left;
        output.insert(output.end(), nextLFO.begin(), nextLFO.end());
        return output;
    };
    const auto expected = notesAfter(1024, 8192);
    REQUIRE( api::same(notesAfter(1024, 1024), expected) );
    REQUIRE( api::same(notesAfter(128, 8192), expected) );

    // The LFO itself has other values in each note
    api::Synth synth { file };
    const auto first = play(synth, { 61 });
    REQUIRE( api::maxDifference(first, play(synth, { 61 })) > 0.01f );
}

TEST_CASE("[Random] Two notes have unrelated noises", "[random]")
{
    // The generators follow the same cycle: without mixed seeds, a noise would
    // be the previous one with a few frames of delay
    for (int key : { 61, 62 }) {
        CAPTURE( key );
        api::Synth synth { randomFile };
        const auto first = play(synth, { key }).left;
        const auto second = play(synth, { key }).left;
        const double level = api::rms(first);
        REQUIRE( level > 0.001 );

        // After the attack
        constexpr size_t begin = 1024, length = 4096;
        constexpr int maxShift = 16;
        for (int shift = -maxShift; shift <= maxShift; ++shift) {
            CAPTURE( shift );
            double product = 0.0;
            for (size_t i = begin; i < begin + length; ++i)
                product += first[i] * second[static_cast<size_t>(static_cast<int>(i) + shift)];

            REQUIRE( std::abs(product / length) < 0.2 * level * level );
        }
    }
}
