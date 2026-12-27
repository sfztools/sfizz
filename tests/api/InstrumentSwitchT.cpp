// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// What a load does to the notes which play, and to the state of the player

#include "ApiHelpers.h"
#include <atomic>
#include <chrono>
#include <string>
#include <thread>
#include <vector>

using namespace api::literals;

namespace {

constexpr int blockSize = api::Synth::blockSize;

// The default of /retiring/instruments
constexpr int numSlots = 4;

const std::string sineFile = R"(
    <region> sample=*sine ampeg_release=0.01 ampeg_sustain=100
)";

const std::string sawFile = R"(
    <region> sample=*saw ampeg_release=0.01 ampeg_sustain=100
)";

int currentVoices(api::Synth& synth)
{
    return static_cast<int>(synth.voiceSlots().size());
}

// Play a short note and return the samples that it started
std::vector<std::string> samplesOfNote(api::Synth& synth, int key)
{
    synth.noteOn(0, key, 100);
    std::vector<std::string> samples = synth.playingSamples();
    synth.noteOff(1, key, 0);
    synth.allSoundOff();
    return samples;
}

// Render 40 blocks, and call the events function before each one. Return the
// left and the right output of each block.
template <class F>
std::vector<float> renderBlocks(api::Synth& synth, F&& events)
{
    std::vector<float> output;
    for (int block = 0; block < 40; ++block) {
        events(synth, block);
        const auto [left, right] = synth.renderStereo();
        output.insert(output.end(), left.begin(), left.end());
        output.insert(output.end(), right.begin(), right.end());
    }

    return output;
}

std::vector<float> lastBlock(const std::vector<float>& output)
{
    return { output.end() - 2 * blockSize, output.end() };
}

// Not with ==, which would print all the samples
bool same(const std::vector<float>& a, const std::vector<float>& b)
{
    return api::maxDifference(a, b) == 0.0f;
}

} // namespace

TEST_CASE("[Instrument switch] A held note plays on after loading another file") // #1439
{
    api::Synth synth;
    synth.loadAs("switch_sine.sfz", sineFile);
    synth.noteOn(0, 60, 100);
    REQUIRE(api::peak(synth.render()) > 0.0f);

    synth.loadAs("switch_saw.sfz", sawFile);
    REQUIRE(synth.numVoices() == 1);
    REQUIRE(currentVoices(synth) == 0);
    REQUIRE(api::peak(synth.render()) > 0.0f);

    // The note-off reaches the voice of the old instrument
    synth.noteOff(0, 60, 0);
    synth.renderSeconds(0.1f);
    REQUIRE(synth.numVoices() == 0);
    REQUIRE(api::peak(synth.render()) == 0.0f);
}

TEST_CASE("[Instrument switch] Reloading the same file lets the note play on") // #1439
{
    api::Synth synth;
    synth.loadAs("switch_sine.sfz", sineFile);
    synth.noteOn(0, 60, 100);
    synth.render();

    synth.loadAs("switch_sine.sfz", sineFile);
    REQUIRE(synth.numVoices() == 1);
    REQUIRE(api::peak(synth.render()) > 0.0f);
}

TEST_CASE("[Instrument switch] New notes play on the new instrument only") // #1439
{
    api::Synth synth;
    synth.loadAs("switch_sine.sfz", sineFile);
    synth.noteOn(0, 60, 100);
    synth.render();

    synth.loadAs("switch_saw.sfz", sawFile);
    synth.noteOn(0, 62, 100);
    synth.render();
    REQUIRE(synth.numVoices() == 2);
    REQUIRE(currentVoices(synth) == 1);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "*saw" });

    // A note-off for the new note does not touch the old one
    synth.noteOff(0, 62, 0);
    synth.renderSeconds(0.1f);
    REQUIRE(synth.numVoices() == 1);
    REQUIRE(currentVoices(synth) == 0);
}

TEST_CASE("[Instrument switch] The sustain pedal holds the old notes") // #1439
{
    api::Synth synth;
    synth.loadAs("switch_sine.sfz", sineFile);
    synth.cc(0, 64, 127);
    synth.noteOn(0, 60, 100);
    synth.render();

    synth.loadAs("switch_saw.sfz", sawFile);
    synth.noteOff(0, 60, 0);
    synth.renderSeconds(0.1f);
    REQUIRE(synth.numVoices() == 1);

    synth.cc(0, 64, 0);
    synth.renderSeconds(0.1f);
    REQUIRE(synth.numVoices() == 0);
}

TEST_CASE("[Instrument switch] Release triggers only come from the current instrument") // #1439
{
    api::Synth synth;
    synth.loadAs("switch_release.sfz", R"(
        <region> sample=*sine ampeg_release=0.01 ampeg_sustain=100
        <region> sample=*saw trigger=release ampeg_release=0.01
    )");
    synth.noteOn(0, 60, 100);
    synth.render();

    synth.loadAs("switch_sine.sfz", sineFile);
    synth.noteOff(0, 60, 0);
    synth.render();
    REQUIRE(synth.playingSamples().empty());
    synth.renderSeconds(0.1f);
    REQUIRE(synth.numVoices() == 0);
}

TEST_CASE("[Instrument switch] A failed load lets the old notes play on") // #1439
{
    api::Synth synth;
    synth.loadAs("switch_sine.sfz", sineFile);
    synth.noteOn(0, 60, 100);
    synth.render();

    REQUIRE(!synth.tryLoad("switch_empty.sfz", ""));
    REQUIRE(synth.numRegions() == 0);
    REQUIRE(synth.numVoices() == 1);
    REQUIRE(api::peak(synth.render()) > 0.0f);
}

TEST_CASE("[Instrument switch] The effects of the old instrument ring out") // #1439
{
    api::Synth synth;
    synth.loadAs("switch_reverb.sfz", R"(
        <effect> type=fverb reverb_dry=0 reverb_wet=100 reverb_input=100 reverb_size=100
        <region> sample=*sine ampeg_release=0.01 ampeg_sustain=100
    )");
    synth.noteOn(0, 60, 100);
    synth.renderSeconds(0.2f);
    synth.noteOff(0, 60, 0);
    synth.renderSeconds(0.1f);
    REQUIRE(synth.numVoices() == 0);
    REQUIRE(api::peak(synth.render()) > 0.0f);

    synth.loadAs("switch_saw.sfz", sawFile);
    REQUIRE(api::peak(synth.render()) > 0.0f);
    synth.renderSeconds(0.5f);
    REQUIRE(api::peak(synth.render()) > 0.0f);
}

TEST_CASE("[Instrument switch] An effect that never goes quiet is stopped after a while") // #1439
{
    api::Synth synth;
    synth.loadAs("switch_delay.sfz", R"(
        <effect> type=com.mda.Delay
        <region> sample=*sine ampeg_release=0.01 ampeg_sustain=100
    )");
    synth.noteOn(0, 60, 100);
    synth.renderSeconds(0.2f);
    synth.noteOff(0, 60, 0);
    synth.renderSeconds(0.1f);
    REQUIRE(synth.numVoices() == 0);

    synth.setOption("/retiring/max_tail", 2.0f);
    synth.loadAs("switch_saw.sfz", sawFile);
    synth.renderSeconds(1.5f);
    REQUIRE(api::peak(synth.render()) > 0.0f);

    synth.renderSeconds(1.0f);
    REQUIRE(api::peak(synth.render()) == 0.0f);
}

TEST_CASE("[Instrument switch] A load past the last slot stops the oldest replaced instrument") // #1442
{
    api::Synth synth;
    synth.loadAs("switch_sine.sfz", sineFile);

    for (int i = 0; i < numSlots; ++i) {
        synth.noteOn(0, 60 + i, 100);
        synth.render();
        synth.loadAs("switch_" + std::to_string(i) + ".sfz", sineFile);
    }

    synth.noteOn(0, 70, 100);
    synth.render();
    const auto numVoices = synth.numVoices();
    REQUIRE(numVoices == numSlots + 1);
    synth.loadAs("switch_saw.sfz", sawFile);
    synth.render();

    // One replaced instrument stopped to make room for the last one
    REQUIRE(synth.numRetiring() == numSlots);
    REQUIRE(currentVoices(synth) == 0);
    REQUIRE(synth.numVoices() == numVoices - 1);

    // It was the oldest: its note 60 is gone, while note 61 still plays
    synth.noteOff(0, 60, 0);
    synth.renderSeconds(0.1f);
    REQUIRE(synth.numVoices() == numVoices - 1);
    synth.noteOff(0, 61, 0);
    synth.renderSeconds(0.1f);
    REQUIRE(synth.numVoices() == numVoices - 2);
}

TEST_CASE("[Instrument switch] Silent instruments take no room") // #1439
{
    api::Synth synth;
    for (int i = 0; i < 2 * numSlots; ++i)
        synth.loadAs("switch_" + std::to_string(i) + ".sfz", sineFile);

    synth.render();
    REQUIRE(synth.numRetiring() == 0);
}

TEST_CASE("[Instrument switch] All sound off stops the old instruments") // #1439
{
    api::Synth synth;
    synth.loadAs("switch_sine.sfz", sineFile);
    synth.noteOn(0, 60, 100);
    synth.render();

    synth.loadAs("switch_saw.sfz", sawFile);
    synth.allSoundOff();
    REQUIRE(synth.numVoices() == 0);
    REQUIRE(api::peak(synth.render()) == 0.0f);
}

TEST_CASE("[Instrument switch] Changing the sample rate stops the old instruments") // #1439
{
    api::Synth synth;
    synth.loadAs("switch_sine.sfz", sineFile);
    synth.noteOn(0, 60, 100);
    synth.render();

    synth.loadAs("switch_saw.sfz", sawFile);
    synth.setSampleRate(44100);
    REQUIRE(synth.numVoices() == 0);
}

TEST_CASE("[Instrument switch] A file sounds the same if the sample rate changes before or after the load") // #1461
{
    for (const char* opcodes : { "cutoff=800", "eq1_freq=500 eq1_gain=12", "lfo01_freq=5 lfo01_pitch=30", "pitcheg_attack=0.05 pitcheg_depth=1200" }) {
        CAPTURE(opcodes);
        const std::string text = std::string { "<region> sample=*saw " } + opcodes;
        api::Synth before;
        before.setSampleRate(96000);
        before.load(text);
        before.noteOn(0, 60, 100);

        api::Synth after;
        after.load(text);
        after.setSampleRate(96000);
        after.noteOn(0, 60, 100);

        const auto output = before.render(10);
        REQUIRE(api::peak(output) > 0.01f);
        REQUIRE(same(output, after.render(10)));
    }
}

TEST_CASE("[Instrument switch] The sample rate and the block size change while another thread loads") // #1461
{
    std::string text = R"(
        <control> hint_min_samplerate=60000
        <region> sample=*saw key=60 cutoff=800 fil_type=lpf_2p lfo01_freq=5 lfo01_pitch=30 effect1=50
        <effect> type=lofi bus=fx1 bitred=20 decim=10 fx1tomain=100
        <effect> type=eq bus=main eq1_freq=500 eq1_gain=6
    )";
    // Long enough to load for the changes to come at any time of it
    for (int i = 0; i < 2000; ++i)
        text += "<region> sample=*sine key=" + std::to_string(i % 60) + " lfo01_freq=2 lfo01_volume=3\n";

    // More voices than at first, for sfizz_set_num_voices() to make some, and
    // enough notes to play them
    constexpr int numVoices = 128;
    constexpr int sampleRate = 44100;
    const auto play = [](api::Synth& synth) {
        for (int key : { 60, 0, 1, 2 })
            synth.noteOn(0, key, 100);

        REQUIRE(synth.numVoices() > 100);
        return synth.render(5);
    };

    api::Synth reference;
    reference.setSampleRate(sampleRate);
    reference.setNumVoices(numVoices);
    reference.load(text);
    const std::vector<float> expected = play(reference);

    for (int i = 0; i < 20; ++i) {
        api::Synth synth;
        std::atomic<bool> loaded { false };
        std::atomic<bool> loading { false };
        bool ok = false;
        std::thread loader([&]() {
            loading.store(true);
            ok = synth.tryLoad("test.sfz", text);
            synth.setNumVoices(numVoices);
            loaded.store(true);
        });
        while (!loading.load())
            std::this_thread::yield();

        // The last change comes at another time of the load for each synth, and
        // for some of them after it
        for (int change = 0; change < i && !loaded.load(); ++change) {
            synth.setSampleRate(change % 2 ? 22050 : 96000);
            synth.setSamplesPerBlock(change % 2 ? 64 : 2048);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }

        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);
        loader.join();
        REQUIRE(ok);
        REQUIRE(same(play(synth), expected));
    }
}

TEST_CASE("[Instrument switch] Effects that were never fed take no room") // #1439
{
    api::Synth synth;
    const char* reverbFile = R"(
        <effect> type=fverb reverb_wet=100 reverb_input=100
        <region> sample=*sine ampeg_release=0.01 ampeg_sustain=100
    )";

    // Never played
    for (int i = 0; i < 2 * numSlots; ++i)
        synth.loadAs("switch_" + std::to_string(i) + ".sfz", reverbFile);

    synth.render();
    REQUIRE(synth.numRetiring() == 0);

    // Played, then all sound off
    for (int i = 0; i < 2 * numSlots; ++i) {
        synth.noteOn(0, 60, 100);
        synth.render();
        synth.allSoundOff();
        synth.loadAs("switch_" + std::to_string(i) + ".sfz", reverbFile);
    }
    synth.render();
    REQUIRE(synth.numRetiring() == 0);
}

TEST_CASE("[Instrument switch] Each instrument's voices count up to its own polyphony") // #1439
{
    api::Synth synth;
    synth.setNumVoices(2);
    synth.loadAs("switch_sine.sfz", sineFile);
    synth.noteOn(0, 60, 100);
    synth.noteOn(0, 62, 100);
    synth.render();

    synth.loadAs("switch_saw.sfz", sawFile);
    synth.noteOn(0, 64, 100);
    synth.noteOn(0, 65, 100);
    synth.render();
    REQUIRE(synth.numVoices() == 4);
}

TEST_CASE("[Instrument switch] The old voices keep their oversampling") // #1439
{
    const std::string region = R"(
        <region> sample=ramp_wave.wav oscillator=off loop_mode=loop_continuous
        ampeg_release=0.01 ampeg_sustain=100
    )";
    const std::string hint = "<control> hint_min_samplerate=96000\n";
    const auto render = [](const std::string& file, const std::string& next) {
        api::Synth synth;
        synth.addTestFile("ramp_wave.wav");
        synth.loadAs("first.sfz", file);
        synth.noteOn(0, 90, 100);
        synth.render();
        synth.loadAs("next.sfz", next);
        const auto output = synth.render(8);
        REQUIRE(synth.numRetiring() == 1);
        REQUIRE(synth.numVoices() == 1);
        return output;
    };

    const auto oversampled = render(hint + region, hint + sawFile);
    REQUIRE(api::peak(oversampled) > 0.01f);
    CHECK(same(render(hint + region, sawFile), oversampled));
    CHECK(!same(render(region, sawFile), oversampled));
}

TEST_CASE("[Instrument switch] Releasing a key that became a keyswitch ends the note") // #1439
{
    api::Synth synth { R"(
        <region> sample=*sine lokey=0 hikey=127 ampeg_release=0.01 ampeg_sustain=100
    )" };
    synth.noteOn(0, 36, 100);
    synth.render();

    synth.loadAs("switch_keyswitch.sfz", R"(
        <region> sw_lokey=36 sw_hikey=37 sw_last=36 sample=*saw key=60
        <region> trigger=first sample=*triangle key=62
    )");
    CHECK(samplesOfNote(synth, 62).empty());
    synth.noteOn(0, 36, 100);
    synth.noteOff(0, 36, 0);
    synth.renderSeconds(0.1f);
    REQUIRE(synth.numVoices() == 0);
    // No key is held any more
    CHECK(samplesOfNote(synth, 62) == std::vector<std::string> { "*triangle" });
}

TEST_CASE("[Instrument switch] The replaced instruments leave their slot when they end") // #1442
{
    api::Synth synth;
    synth.setOption("/retiring/instruments", 1.0f);
    synth.loadAs("switch_sine.sfz", sineFile);
    synth.noteOn(0, 60, 100);
    synth.render();
    synth.loadAs("switch_saw.sfz", sawFile);

    // The switch happens at the next call on the audio thread
    synth.noteOff(0, 60, 0);
    REQUIRE(synth.numRetiring() == 1);

    synth.renderSeconds(0.1f);
    REQUIRE(synth.numVoices() == 0);
    REQUIRE(synth.numRetiring() == 0);

    // The slot is free again for the next note to play out
    synth.noteOn(0, 62, 100);
    synth.render();
    synth.loadAs("switch_sine.sfz", sineFile);
    synth.render();
    REQUIRE(synth.numRetiring() == 1);
}

TEST_CASE("[Instrument switch] The host chooses how many instruments play out") // #1439
{
    api::Synth synth;
    synth.setOption("/retiring/instruments", 1.0f);
    synth.loadAs("switch_sine.sfz", sineFile);
    synth.noteOn(0, 60, 100);
    synth.render();
    synth.loadAs("switch_saw.sfz", sawFile);
    synth.noteOn(0, 62, 100);
    synth.render();
    REQUIRE(synth.numVoices() == 2);

    // One slot: the next load stops the first instrument
    synth.loadAs("switch_sine.sfz", sineFile);
    synth.render();
    REQUIRE(synth.numRetiring() == 1);
    REQUIRE(synth.numVoices() == 1);
    REQUIRE(currentVoices(synth) == 0);

    // None: a load stops the notes, as it used to
    synth.noteOn(0, 64, 100);
    synth.render();
    REQUIRE(synth.numVoices() == 2);
    REQUIRE(currentVoices(synth) == 1);
    synth.setOption("/retiring/instruments", 0.0f);
    synth.loadAs("switch_sine.sfz", sineFile);
    synth.render();
    REQUIRE(synth.numVoices() == 1);
    REQUIRE(currentVoices(synth) == 0);
}

TEST_CASE("[Instrument switch] The silence time ends an effect tail") // #1439
{
    api::Synth synth;
    synth.loadAs("switch_reverb.sfz", R"(
        <effect> type=fverb reverb_dry=0 reverb_wet=100 reverb_input=100 reverb_size=100
        <region> sample=*sine ampeg_release=0.01 ampeg_sustain=100
    )");
    synth.noteOn(0, 60, 100);
    synth.renderSeconds(0.2f);
    synth.noteOff(0, 60, 0);
    synth.renderSeconds(0.1f);

    // Everything under 0 dB is silence, so the tail stops after the time
    synth.setOption("/retiring/silence_level", 0.0f);
    synth.setOption("/retiring/silence_time", 0.2f);
    synth.loadAs("switch_saw.sfz", sawFile);
    REQUIRE(api::peak(synth.render()) > 0.0f);
    synth.renderSeconds(0.3f);
    REQUIRE(api::peak(synth.render()) == 0.0f);
}

TEST_CASE("[Instrument switch] The audio thread switches at its next call") // #1442
{
    api::Synth synth;
    synth.loadAs("switch_sine.sfz", sineFile);
    synth.noteOn(0, 60, 100);
    synth.render();

    // The control thread sees the new instrument at once, while the old one
    // still plays as the current one
    synth.loadAs("switch_two.sfz", R"(
        <region> sample=*saw key=60
        <region> sample=*saw key=62
    )");
    REQUIRE(synth.numRegions() == 2);
    REQUIRE(synth.numVoices() == 1);

    synth.render();
    REQUIRE(synth.numRetiring() == 1);
    REQUIRE(synth.numVoices() == 1);
    REQUIRE(currentVoices(synth) == 0);
}

TEST_CASE("[Instrument switch] Only the last of several loads between two blocks plays") // #1442
{
    api::Synth synth;
    synth.loadAs("switch_sine.sfz", sineFile);
    synth.noteOn(0, 60, 100);
    synth.render();

    synth.loadAs("switch_saw.sfz", sawFile);
    synth.loadAs("switch_two.sfz", R"(
        <region> sample=*saw key=60
        <region> sample=*saw key=62
    )");
    synth.render();

    // The first replacement never played: only the sine plays out
    REQUIRE(synth.numRegions() == 2);
    REQUIRE(synth.numRetiring() == 1);
    REQUIRE(synth.numVoices() == 1);

    synth.noteOn(0, 62, 100);
    synth.render();
    REQUIRE(currentVoices(synth) == 1);
}

TEST_CASE("[Instrument switch] Loads run while another thread renders") // #1442
{
    api::Synth synth { sineFile };
    std::atomic<bool> running { true };
    std::atomic<int> numBlocks { 0 };
    std::thread audio([&]() {
        int block = 0;
        while (running.load()) {
            const int note = 60 + (block % 4);
            synth.cc(0, 1, block % 128);
            // Another value for each block, so that each one makes the tables again
            sfizz_set_option(synth.get(), "/tuning_frequency", 440.0f + static_cast<float>(block % 5));
            if (block % 3 == 0)
                synth.noteOn(10, note, 100);
            else
                synth.noteOff(blockSize / 2, note - 1, 0);

            synth.render();
            ++block;
            numBlocks.store(block);
        }

        synth.allSoundOff();
        synth.render();
    });

    const std::string files[] = {
        "<region> sample=*sine ampeg_release=0.05 lokey=0 hikey=127",
        "<control> set_cc1=20 <region> sample=*saw ampeg_release=0.05 lokey=0 hikey=127 <effect> type=lofi bus=main",
        "<region> sample=*triangle lokey=0 hikey=63 <region> sample=*square lokey=64 hikey=127 locc1=0 hicc1=60",
    };

    int numLoaded = 0;
    for (int i = 0; i < 60; ++i) {
        numLoaded += synth.tryLoad("switch_threaded_" + std::to_string(i % 3) + ".sfz", files[i % 3]);

        // The host settings can change too
        synth.setOption("/legacy_levels", i % 4 < 2 ? 1.0f : 0.0f);
        synth.setOption("/sustain_cancels_release", i % 2 == 0 ? 1.0f : 0.0f);

        // So can the tuning
        if (i % 2 == 0)
            REQUIRE(sfizz_load_scala_string(synth.get(), "5 tones\n5\n240.0\n480.0\n720.0\n960.0\n2/1\n"));
        else
            REQUIRE(sfizz_load_kbm_string(synth.get(), "0\n0\n127\n60\n69\n432.0\n0\n"));

        // This reads the last loaded instrument
        REQUIRE(synth.numRegions() == (i % 3 == 2 ? 2 : 1));

        // Let the audio thread switch now and then
        const int target = numBlocks.load() + (i % 2);
        while (numBlocks.load() < target)
            std::this_thread::yield();
    }

    running.store(false);
    audio.join();

    // A load stops the oldest replaced instrument when the slots are full
    REQUIRE(numLoaded == 60);
    REQUIRE(synth.numVoices() == 0);
}

namespace {

// Hold a note of a file, load another one, and return what follows. The events
// function is called before each block. The next file has no sound of its own,
// so that only the note which started before the load is heard.
template <class F>
std::vector<float> renderAcrossLoad(const std::string& file, const std::vector<std::string>& nextFiles, F&& events)
{
    api::Synth synth;
    synth.loadAs("first.sfz", file);
    synth.noteOn(0, 60, 100);
    synth.renderSeconds(0.1f);
    for (const std::string& next : nextFiles)
        synth.loadAs("next.sfz", next);

    // The synth switches at the first block
    return renderBlocks(synth, [&](api::Synth& s, int block) {
        if (block == 1)
            REQUIRE(s.numRetiring() == 1);

        events(s, block);
    });
}

const std::string silentRegion = "<region> sample=*silence";

const std::vector<std::string> regionsWithCC74 = {
    "amplitude_oncc74=100",
    "amplitude_oncc74=100 amplitude_smoothcc74=50",
    "pan_oncc74=100",
    "cutoff=200 cutoff_oncc74=4800",
    "xfin_locc74=0 xfin_hicc74=127",
    "ampeg_dynamic=1 ampeg_release=0.01 ampeg_release_oncc74=0.5",
};

std::string fileWithCC74(const std::string& opcodes)
{
    return "<control> set_cc74=100 <region> sample=*saw " + opcodes;
}

}

TEST_CASE("[Instrument switch] The old notes keep the CC values that the next files change") // #1441
{
    const auto noteOff = [](api::Synth& synth, int block) {
        if (block == 10)
            synth.noteOff(20, 60, 0);
    };

    for (const std::string& opcodes : regionsWithCC74) {
        INFO(opcodes);
        const std::string file = fileWithCC74(opcodes);
        const auto expected = renderAcrossLoad(file, { silentRegion }, noteOff);
        CHECK(same(renderAcrossLoad(file, { "<control> set_cc74=0 " + silentRegion }, noteOff), expected));
        CHECK(same(renderAcrossLoad(file, { "<control> set_cc74=10 " + silentRegion,
            "<control> set_cc74=20 " + silentRegion }, noteOff), expected));
    }
}

TEST_CASE("[Instrument switch] The old notes follow the CCs that the host sends, from the value they had") // #1441
{
    // The second CC comes during the ramp of the first, and both ramps go on
    // past the end of their block
    const auto sendCCs = [](api::Synth& synth, int block) {
        if (block == 5) {
            synth.cc(blockSize - 60, 74, 30);
            synth.cc(blockSize - 20, 74, 60);
        }
        if (block == 20)
            synth.cc(10, 74, 110);
    };

    for (const std::string& opcodes : regionsWithCC74) {
        INFO(opcodes);
        const std::string file = fileWithCC74(opcodes);
        const auto expected = renderAcrossLoad(file, { silentRegion }, sendCCs);
        CHECK(same(renderAcrossLoad(file, { "<control> set_cc74=0 " + silentRegion }, sendCCs), expected));
    }
}

TEST_CASE("[Instrument switch] Resetting the controllers does not give the next file's defaults to the old notes") // #1441
{
    const std::string file = fileWithCC74("amplitude_oncc74=100");
    const std::string next = "<control> set_cc74=0 " + silentRegion;
    const auto nothing = [](api::Synth&, int) {};
    const auto reset = [](api::Synth& synth, int block) {
        if (block == 5)
            synth.cc(0, 121, 0);
    };
    const auto expected = renderAcrossLoad(file, { next }, nothing);
    REQUIRE(api::peak(lastBlock(expected)) > 0.01f);
    // The reset repeats the values of the other CCs, whose gains are then
    // computed for each sample, with another rounding
    const auto withReset = renderAcrossLoad(file, { next }, reset);
    CHECK(api::maxDifference(withReset, expected) < 1e-6f);

    // Once the host sent the CC, the old notes follow the reset too, even
    // while the ramp from the held value goes on
    const auto sendAndReset = [](api::Synth& synth, int block) {
        if (block == 5) {
            synth.cc(0, 74, 127);
            synth.cc(20, 121, 0);
        }
    };
    const auto output = renderAcrossLoad(file, { next }, sendAndReset);
    CHECK(api::peak(lastBlock(output)) < 1e-5f);
}

TEST_CASE("[Instrument switch] Resetting the controllers does not release the old notes held by their file's pedal") // #1441
{
    api::Synth synth;
    const std::string file = "<control> set_cc64=127 <region> sample=*sine ampeg_release=0.01";
    synth.loadAs("first.sfz", file);
    synth.noteOn(0, 60, 100);
    synth.renderSeconds(0.1f);
    synth.noteOff(0, 60, 0);
    synth.loadAs("next.sfz", "<control> set_cc64=0 " + silentRegion);
    synth.renderSeconds(0.1f);
    REQUIRE(synth.numVoices() == 1);

    synth.cc(0, 121, 0);
    synth.renderSeconds(0.1f);
    REQUIRE(synth.numVoices() == 1);
    REQUIRE(api::peak(synth.render()) > 0.01f);

    synth.cc(0, 64, 0);
    synth.renderSeconds(0.1f);
    REQUIRE(synth.numVoices() == 0);
}

TEST_CASE("[Instrument switch] Each old instrument keeps its own value of a CC") // #1441
{
    // The notes have the same values whether their files use the same CC,
    // which each load changes, or different ones, which no load changes
    const auto render = [](int cc1, int cc2, const std::string& lastControl) {
        const auto fileWithCC = [](int cc, int value) {
            const std::string number = std::to_string(cc);
            return "<control> set_cc" + number + "=" + std::to_string(value)
                + " <region> sample=*saw amplitude_oncc" + number + "=100";
        };
        api::Synth synth;
        synth.loadAs("first.sfz", fileWithCC(cc1, 100));
        synth.noteOn(0, 60, 100);
        synth.renderSeconds(0.1f);
        synth.loadAs("second.sfz", fileWithCC(cc2, 50));
        synth.noteOn(0, 67, 100);
        synth.renderSeconds(0.1f);
        synth.loadAs("last.sfz", lastControl + silentRegion);
        return renderBlocks(synth, [&](api::Synth&, int block) {
            if (block == 1)
                REQUIRE(synth.numRetiring() == 2);

            if (block != 10)
                return;

            synth.cc(blockSize - 60, cc1, 20);
            if (cc2 != cc1)
                synth.cc(blockSize - 60, cc2, 20);
        });
    };

    CHECK(same(render(74, 74, "<control> set_cc74=0 "), render(74, 75, "")));
}

TEST_CASE("[Instrument switch] The new notes and the host see the CC values of the new file") // #1441
{
    api::Synth synth;
    synth.loadAs("first.sfz", fileWithCC74("amplitude_oncc74=100 key=60"));
    synth.noteOn(0, 60, 100);
    synth.renderSeconds(0.1f);
    synth.loadAs("next.sfz", "<control> set_cc74=0 <region> sample=*saw key=62 amplitude_oncc74=100");
    const float oldNote = api::peak(synth.render());
    REQUIRE(synth.read<float>("/cc74/value") == 0.0f);
    REQUIRE(oldNote > 0.01f);

    synth.noteOff(0, 60, 0);
    synth.renderSeconds(0.5f);
    REQUIRE(synth.numVoices() == 0);
    synth.noteOn(0, 62, 100);
    synth.renderSeconds(0.1f);
    REQUIRE(api::peak(synth.render()) < 1e-5f);
    REQUIRE(synth.read<float>("/cc74/value") == 0.0f);
}

TEST_CASE("[Instrument switch] The old notes keep their implicit volume and pan") // #1441
{
    // CC7 and CC10 start at 0 in the next file, which only mentions them
    const std::string file = "<region> sample=*saw";
    const std::string next = "<control> label_cc7=Foo label_cc10=Bar " + silentRegion;
    const auto nothing = [](api::Synth&, int) {};
    const auto expected = renderAcrossLoad(file, { silentRegion }, nothing);
    REQUIRE(api::peak(lastBlock(expected)) > 0.01f);
    CHECK(same(renderAcrossLoad(file, { next }, nothing), expected));

    const auto sendCCs = [](api::Synth& synth, int block) {
        if (block == 5)
            synth.cc(20, 7, 60);
        if (block == 10)
            synth.cc(20, 10, 100);
    };
    CHECK(same(renderAcrossLoad(file, { next }, sendCCs), renderAcrossLoad(file, { silentRegion }, sendCCs)));
}

TEST_CASE("[Instrument switch] Another file starts from its own CC values") // #1442
{
    api::Synth synth;
    const std::string first = "<control> set_cc20=127 set_cc21=64 <region> sample=*sine amplitude_oncc20=100 cutoff_oncc21=100";
    const std::string second = "<control> set_cc22=127 <region> sample=*sine pan_oncc20=100 cutoff=500 cutoff_oncc22=100";
    const float expression = 1.0f; // CC11 starts at 1
    const auto load = [&synth](const char* path, const std::string& text) {
        const bool loaded = synth.tryLoad(path, text);
        synth.render();
        return loaded;
    };

    SECTION("The CCs of the host and of the previous file go")
    {
        REQUIRE(load("first.sfz", first));
        synth.hdcc(0, 1, 0.5f);
        synth.hdcc(0, 11, 0.25f);
        synth.hdcc(0, 22, 0.25f);
        REQUIRE(load("second.sfz", second));
        for (int cc = 0; cc < 128; ++cc) {
            INFO(cc);
            const std::string path = "/cc" + std::to_string(cc);
            CHECK(synth.read<float>(path + "/value") == synth.read<float>(path + "/default"));
        }
        CHECK(synth.read<float>("/cc1/value") == 0.0f);
        CHECK(synth.read<float>("/cc11/value") == expression);
        CHECK(synth.read<float>("/cc20/value") == 0.0f);
        CHECK(synth.read<float>("/cc22/value") == 1.0f);
    }

    SECTION("The first load keeps the CCs already sent")
    {
        synth.hdcc(0, 22, 0.25f);
        REQUIRE(load("second.sfz", second));
        CHECK(synth.read<float>("/cc22/value") == 0.25f);
    }

    SECTION("Another file replaces the first before the audio thread switches")
    {
        synth.hdcc(0, 22, 0.25f);
        synth.loadAs("first.sfz", first);
        REQUIRE(load("second.sfz", second));
        CHECK(synth.read<float>("/cc22/value") == 1.0f);
    }

    // The next note sounds as if the second file was the first one
    const auto noteOf = [](api::Synth& other) {
        other.noteOn(0, 60, 100);
        return renderBlocks(other, [](api::Synth&, int) {});
    };
    const auto isAsNew = [&](const std::string& text) {
        api::Synth other;
        other.loadAs("second.sfz", text);
        synth.loadAs("second.sfz", text);
        const auto expected = noteOf(other);
        REQUIRE(api::peak(expected) > 0.01f);
        return same(noteOf(synth), expected);
    };

    SECTION("A CC with events in progress is set at once")
    {
        const std::string next = second + " volume_oncc200=6 <control> set_hdcc200=0.5";

        // The last value is another one than the default of the next file, or
        // the same. CC 200 does not ramp, but has an event later in the block.
        for (float value : { 0.25f, 1.0f }) {
            INFO(value);
            REQUIRE(load("first.sfz", first));
            synth.hdcc(blockSize - 10, 20, 1.0f - value);
            synth.hdcc(blockSize - 10, 22, value);
            synth.hdcc(blockSize - 10, 200, 0.5f * value);
            CHECK(isAsNew(next));
            synth.allSoundOff();
        }
    }

    SECTION("A load right after a controller reset")
    {
        REQUIRE(load("first.sfz", first));
        synth.hdcc(0, 1, 1.0f);
        synth.renderSeconds(0.1f);
        synth.cc(blockSize - 10, 121, 0);
        CHECK(isAsNew(second + " volume_oncc1=6"));
        CHECK(synth.read<float>("/cc1/value") == 0.0f);
    }

    SECTION("The pitch wheel and the aftertouch stay")
    {
        REQUIRE(load("first.sfz", first));
        synth.hdPitchWheel(0, 0.5f);
        synth.hdChannelAftertouch(0, 0.25f);
        REQUIRE(load("second.sfz", second));
        CHECK(synth.read<float>("/pitch_bend") == 0.5f);
        CHECK(synth.read<float>("/aftertouch") == 0.25f);
        CHECK(synth.read<float>("/cc128/value") == 0.5f);
    }

    SECTION("A reload keeps the CCs sent since, and follows the file for the others")
    {
        REQUIRE(load("first.sfz", first));
        synth.hdcc(0, 1, 0.5f);
        synth.hdcc(0, 21, 0.25f);
        REQUIRE(load("first.sfz", "<control> set_cc20=0 set_cc21=0 <region> sample=*sine amplitude_oncc20=100"));
        CHECK(synth.read<float>("/cc1/value") == 0.5f);
        CHECK(synth.read<float>("/cc20/value") == 0.0f);
        CHECK(synth.read<float>("/cc21/value") == 0.25f);

        // Without a set_ccN any more
        REQUIRE(load("first.sfz", first));
        CHECK(synth.read<float>("/cc20/value") == 1.0f);
        REQUIRE(load("first.sfz", "<region> sample=*sine amplitude_oncc20=100"));
        CHECK(synth.read<float>("/cc20/value") == 0.0f);
        CHECK(synth.read<float>("/cc21/value") == 0.25f);
    }

    SECTION("A reload follows the file for the CCs sent before a reset")
    {
        REQUIRE(load("first.sfz", first));
        synth.hdcc(0, 20, 0.5f);
        synth.hdcc(0, 21, 0.5f);
        synth.cc(0, 121, 0);
        synth.hdcc(0, 21, 0.25f);
        REQUIRE(load("first.sfz", "<control> set_cc20=0 set_cc21=0 <region> sample=*sine amplitude_oncc20=100"));
        CHECK(synth.read<float>("/cc20/value") == 0.0f);
        CHECK(synth.read<float>("/cc21/value") == 0.25f);
    }

    SECTION("The CCs sent after a failed load stay when the file comes back")
    {
        REQUIRE(load("first.sfz", first));
        synth.hdcc(0, 22, 0.5f);
        REQUIRE(!load("second.sfz", ""));
        CHECK(synth.read<float>("/cc22/value") == 0.0f);
        synth.hdcc(0, 22, 0.25f);
        REQUIRE(load("second.sfz", second));
        CHECK(synth.read<float>("/cc22/value") == 0.25f);
    }

    SECTION("Several loads before the audio thread switches")
    {
        REQUIRE(load("first.sfz", first));
        synth.hdcc(0, 20, 0.5f);
        // The reload replaces the first load of the second file
        synth.loadAs("second.sfz", second);
        REQUIRE(load("second.sfz", second));
        CHECK(synth.read<float>("/cc20/value") == 0.0f);

        // Back to the same file, through another one which never played
        synth.hdcc(0, 22, 0.5f);
        synth.loadAs("first.sfz", first);
        REQUIRE(load("second.sfz", second));
        CHECK(synth.read<float>("/cc22/value") == 1.0f);
    }

    SECTION("Changing the block size switches too")
    {
        REQUIRE(load("first.sfz", first));
        synth.hdcc(0, 22, 0.5f);
        synth.loadAs("second.sfz", second);
        synth.setSamplesPerBlock(blockSize / 2);
        CHECK(synth.read<float>("/cc22/value") == 1.0f);
    }
}

TEST_CASE("[Instrument switch] The old notes keep the CC values that the host sent") // #1442
{
    // The CCs still ramp when the next file is loaded. Loading the same path
    // keeps them; another one sets them to its defaults.
    const auto render = [](const std::string& opcodes, const std::string& nextPath, bool sendAfter) {
        api::Synth synth;
        synth.loadAs("first.sfz", fileWithCC74(opcodes));
        synth.noteOn(0, 60, 100);
        synth.renderSeconds(0.1f);
        synth.cc(blockSize - 20, 74, 50);
        synth.cc(blockSize - 20, 7, 127);
        synth.loadAs(nextPath, silentRegion);
        return renderBlocks(synth, [&](api::Synth& s, int block) {
            if (block == 1)
                REQUIRE(s.numRetiring() == 1);

            if (sendAfter && block == 10)
                s.cc(20, 74, 110);

            if (block == 20)
                s.noteOff(20, 60, 0);
        });
    };

    for (const std::string& opcodes : regionsWithCC74) {
        INFO(opcodes);
        for (bool sendAfter : { false, true })
            CHECK(same(render(opcodes, "next.sfz", sendAfter), render(opcodes, "first.sfz", sendAfter)));
    }
}

TEST_CASE("[Instrument switch] The host's pedal holds the old notes across a load") // #1442
{
    api::Synth synth;
    synth.loadAs("first.sfz", sineFile);
    synth.cc(0, 64, 127);
    synth.noteOn(0, 60, 100);
    synth.renderSeconds(0.1f);
    synth.loadAs("next.sfz", silentRegion);
    synth.render();
    REQUIRE(synth.read<float>("/cc64/value") == 0.0f);

    synth.noteOff(0, 60, 0);
    synth.renderSeconds(0.1f);
    REQUIRE(synth.numVoices() == 1);
    synth.cc(0, 64, 0);
    synth.renderSeconds(0.1f);
    REQUIRE(synth.numVoices() == 0);
}

TEST_CASE("[Instrument switch] All sound off frees the slots at once") // #1442
{
    api::Synth synth;
    synth.loadAs("switch_sine.sfz", sineFile);
    synth.noteOn(0, 60, 100);
    synth.render();
    synth.loadAs("switch_saw.sfz", sawFile);
    synth.noteOn(0, 62, 100);
    synth.render();
    REQUIRE(synth.numRetiring() == 1);

    synth.allSoundOff();
    REQUIRE(synth.numRetiring() == 0);

    // Same through the all-notes-off CC
    synth.loadAs("switch_sine.sfz", sineFile);
    synth.noteOn(0, 60, 100);
    synth.render();
    synth.loadAs("switch_saw.sfz", sawFile);
    synth.render();
    REQUIRE(synth.numRetiring() == 1);
    synth.cc(0, 123, 0);
    REQUIRE(synth.numRetiring() == 0);
}

TEST_CASE("[Instrument switch] The old notes keep their CC values across a failed load") // #1442
{
    // The first file mentions CC10, which starts at 0; the empty instrument
    // of a failed load brings back its default
    api::Synth synth;
    synth.loadAs("first.sfz", "<region> sample=*saw ampeg_sustain=100 pan_oncc10=100");
    synth.noteOn(0, 60, 100);
    synth.renderSeconds(0.1f);

    const auto channelPeaks = [&synth]() {
        const auto [left, right] = synth.renderStereo();
        return std::vector<float> { api::peak(left), api::peak(right) };
    };
    const auto before = channelPeaks();
    REQUIRE(before[0] > 0.01f);
    REQUIRE(before[1] == Approx(before[0]).epsilon(0.05));

    REQUIRE(!synth.tryLoad("empty.sfz", "<control> label_cc1=Foo"));
    synth.renderSeconds(0.1f);
    REQUIRE(synth.numRetiring() == 1);
    const auto after = channelPeaks();
    REQUIRE(after[0] == Approx(before[0]).epsilon(0.05));
    REQUIRE(after[1] == Approx(before[1]).epsilon(0.05));
}

TEST_CASE("[Instrument switch] Host settings apply without another load") // #1442
{
    // The width of a stereo sample has another law
    const std::string file = "<region> sample=stereo_sample.wav width=50";
    const auto render = [&file](bool legacyBefore, bool legacyAfter) {
        api::Synth synth;
        synth.addTestFile("stereo_sample.wav");
        synth.setOption("/legacy_levels", legacyBefore);
        synth.load(file);
        synth.render();
        synth.setOption("/legacy_levels", legacyAfter);
        synth.noteOn(0, 60, 100);
        return synth.render(4);
    };

    const auto legacy = render(true, true);
    const auto current = render(false, false);
    REQUIRE(api::peak(current) > 0.01f);
    CHECK(!same(legacy, current));
    CHECK(same(render(false, true), legacy));
    CHECK(same(render(true, false), current));
}

TEST_CASE("[Instrument switch] A host setting leaves the hint of the file") // #1442
{
    api::Synth synth { R"(
        <control> hint_sustain_cancels_release=1
        <region> sample=*sine ampeg_release=10
    )" };
    // Whether the pedal holds a released note again
    const auto pedalHolds = [&synth]() {
        synth.allSoundOff();
        synth.noteOn(0, 60, 100);
        synth.noteOff(1, 60);
        synth.render();
        REQUIRE(synth.numPlayingVoices() == 0);
        synth.cc(0, 64, 127);
        synth.render();
        const int numHeld = synth.numPlayingVoices();
        synth.cc(0, 64, 0);
        return numHeld == 1;
    };
    REQUIRE(pedalHolds());

    synth.setOption("/legacy_levels", 1.0f);
    REQUIRE(pedalHolds());
}

TEST_CASE("[Instrument switch] Lowering the slot count stops the oldest instruments at the next load") // #1442
{
    api::Synth synth;
    synth.loadAs("switch_sine.sfz", sineFile);
    for (int i = 0; i < numSlots; ++i) {
        synth.noteOn(0, 60 + i, 100);
        synth.render();
        synth.loadAs("switch_" + std::to_string(i) + ".sfz", sineFile);
    }

    synth.noteOn(0, 70, 100);
    synth.render();
    REQUIRE(synth.numRetiring() == numSlots);

    // Only the instrument that this load replaces keeps playing out
    synth.setOption("/retiring/instruments", 1.0f);
    synth.loadAs("switch_saw.sfz", sawFile);
    synth.render();
    REQUIRE(synth.numRetiring() == 1);
    REQUIRE(synth.numVoices() == 1);
    synth.noteOff(0, 70, 0);
    synth.renderSeconds(0.1f);
    REQUIRE(synth.numVoices() == 0);
}

namespace {

void setPreloadSize(api::Synth& synth, unsigned size)
{
    sfizz_set_preload_size(synth.get(), size);
}

// Render a note, call `change` in the middle of it, and return the whole output
template <class F>
std::vector<float> renderAcrossChange(const std::string& file, F&& change)
{
    api::Synth synth;
    synth.addTestFile("looped_flute.wav");
    sfizz_enable_freewheeling(synth.get()); // Waits for the samples, so that the output is the same each time
    setPreloadSize(synth, 1024);
    synth.load(file);
    return renderBlocks(synth, [&](api::Synth& s, int block) {
        if (block == 0)
            s.noteOn(0, 60, 100);

        if (block == 10)
            change(s);

        if (block == 20)
            s.noteOff(30, 60, 0);
    });
}

const std::vector<std::string> liveChangeFiles = {
    "<region> sample=*saw ampeg_release=0.05 cutoff=500 lfo1_freq=5 lfo1_cutoff=1200",
    "<region> sample=looped_flute.wav ampeg_release=0.05 eg1_time1=0.1 eg1_level1=1 eg1_pitch=100",
    // The release trigger and the effect carry on in the same instrument
    "<region> sample=looped_flute.wav ampeg_release=0.05 <region> sample=*sine trigger=release ampeg_decay=0.05 ampeg_sustain=0"
    " <effect> type=fverb reverb_wet=100 reverb_input=100",
};

} // namespace

TEST_CASE("[Live settings] Changing the number of voices or the preload size does not change the playing notes") // #1452
{
    for (const std::string& file : liveChangeFiles) {
        INFO(file);
        const auto expected = renderAcrossChange(file, [](api::Synth&) {});
        REQUIRE(api::peak(expected) > 0.01f);
        CHECK(same(renderAcrossChange(file, [](api::Synth& s) { s.setNumVoices(100); }), expected));
        CHECK(same(renderAcrossChange(file, [](api::Synth& s) { s.setNumVoices(8); }), expected));
        CHECK(same(renderAcrossChange(file, [](api::Synth& s) { setPreloadSize(s, 4096); }), expected));
        CHECK(same(renderAcrossChange(file, [](api::Synth& s) { setPreloadSize(s, 256); }), expected));
        CHECK(same(renderAcrossChange(file, [](api::Synth& s) {
            for (int i = 1; i < 100; ++i) {
                s.setNumVoices(i);
                setPreloadSize(s, static_cast<unsigned>(100 * i));
            }
        }), expected));
    }
}

TEST_CASE("[Live settings] New notes follow the new number of voices") // #1452
{
    api::Synth synth;
    synth.setNumVoices(4);
    synth.loadAs("switch_sine.sfz", sineFile);
    const auto playNotes = [&synth](int first, int last) {
        for (int key = first; key < last; ++key)
            synth.noteOn(0, key, 100);
    };

    playNotes(20, 30);
    REQUIRE(synth.numPlayingVoices() == 4);
    synth.renderSeconds(0.1f);

    // Several changes before the audio thread sees one
    synth.setNumVoices(8);
    synth.setNumVoices(2);
    synth.setNumVoices(20);
    playNotes(30, 60);
    REQUIRE(synth.numPlayingVoices() == 20);
    synth.renderSeconds(0.1f);
    REQUIRE(synth.numPlayingVoices() == 20);

    // With less, the notes stay, and each new one takes the place of another
    synth.setNumVoices(2);
    synth.renderSeconds(0.1f);
    REQUIRE(synth.numPlayingVoices() == 20);
    playNotes(60, 70);
    REQUIRE(synth.numPlayingVoices() == 20);
    synth.renderSeconds(0.1f);

    // Once they have ended, the limit is the new one
    for (int key = 0; key < 128; ++key)
        synth.noteOff(0, key, 0);

    synth.renderSeconds(0.1f);
    REQUIRE(synth.numVoices() == 0);
    playNotes(60, 70);
    REQUIRE(synth.numPlayingVoices() == 2);
    // The choked voices take no more than the overflow voices
    REQUIRE(currentVoices(synth) <= 6);
}

TEST_CASE("[Live settings] A load before the audio thread runs has the new number of voices") // #1452
{
    api::Synth synth { sineFile };
    synth.render();
    constexpr int numVoices = 90;

    SECTION("The change comes before the load")
    {
        synth.setNumVoices(numVoices);
        synth.loadAs("next.sfz", sineFile);
    }

    SECTION("The change comes after the load")
    {
        synth.loadAs("next.sfz", sineFile);
        synth.setNumVoices(numVoices);
    }

    SECTION("The changes come before and after the load")
    {
        synth.setNumVoices(80);
        synth.loadAs("next.sfz", sineFile);
        synth.setNumVoices(numVoices);
    }

    SECTION("The sample rate changes before the audio thread runs")
    {
        synth.setNumVoices(numVoices);
        synth.setSampleRate(96000);
    }

    synth.render();
    CHECK(synth.read<int32_t>("/num_voices") == numVoices);
    for (int key = 0; key < numVoices + 10; ++key)
        synth.noteOn(0, key, 100);

    CHECK(synth.numPlayingVoices() == numVoices);
}

TEST_CASE("[Live settings] The keyswitch and the changes made to the regions stay") // #1452
{
    api::Synth synth;
    synth.addTestFile("looped_flute.wav");
    synth.loadAs("live_keyswitch.sfz", R"(
        <global> sw_lokey=36 sw_hikey=37 sw_default=36 key=60
        <region> sw_last=36 sample=*sine
        <region> sw_last=37 sample=looped_flute.wav
    )");
    synth.noteOn(0, 37, 100);
    synth.noteOff(0, 37, 0);
    synth.send("/region1/pan", 50.0f);
    synth.render();
    REQUIRE(synth.read<float>("/region1/pan") == 50.0f);

    synth.setNumVoices(100);
    setPreloadSize(synth, 1024);
    synth.noteOn(0, 60, 100);
    REQUIRE(synth.playingSamples() == std::vector<std::string> { "looped_flute.wav" });
    REQUIRE(synth.read<float>("/region1/pan") == 50.0f);
}

TEST_CASE("[Reload] The keyswitch that the player chose stays") // #1481
{
    using Samples = std::vector<std::string>;
    const std::string path = "reload_keyswitch.sfz";
    const std::string regions = R"(
        <region> sw_last=36 key=60 sample=*sine
        <region> sw_last=37 key=60 sample=*saw
        <region> sw_last=38 key=60 sample=*triangle
    )";
    const std::string from36 = "<global> sw_default=36 " + regions;
    const std::string from38 = "<global> sw_default=38 " + regions;

    api::Synth synth;
    synth.loadAs(path, from36);
    CHECK(samplesOfNote(synth, 60) == Samples { "*sine" });

    SECTION("Without a choice, the new default applies")
    {
        synth.loadAs(path, from38);
        CHECK(samplesOfNote(synth, 60) == Samples { "*triangle" });
    }

    SECTION("The choice wins over the default, over several reloads")
    {
        synth.noteOn(0, 37, 100);
        synth.noteOff(1, 37, 0);
        synth.loadAs(path, from36);
        CHECK(samplesOfNote(synth, 60) == Samples { "*saw" });
        // The audio thread never sees the first of these
        synth.loadAs(path, from36);
        synth.loadAs(path, from38);

        CHECK(synth.read<int32_t>("/sw/last/current") == 37);
        CHECK(samplesOfNote(synth, 60) == Samples { "*saw" });

        // The next keyswitch replaces it
        synth.noteOn(0, 36, 100);
        CHECK(samplesOfNote(synth, 60) == Samples { "*sine" });
    }

    SECTION("Choosing the default counts as a choice")
    {
        synth.noteOn(0, 36, 100);
        synth.loadAs(path, from38);
        CHECK(samplesOfNote(synth, 60) == Samples { "*sine" });
    }

    SECTION("A version without the keyswitch uses its default")
    {
        synth.noteOn(0, 37, 100);
        synth.loadAs(path, R"(
            <global> sw_default=36
            <region> sw_last=36 key=60 sample=*sine
            <region> sw_last=38 key=60 sample=*triangle
        )");
        CHECK(samplesOfNote(synth, 60) == Samples { "*sine" });

        // The keyswitch is back
        synth.loadAs(path, from36);
        CHECK(samplesOfNote(synth, 60) == Samples { "*saw" });
    }

    SECTION("A version which fails to load does not lose it")
    {
        synth.noteOn(0, 37, 100);
        REQUIRE(!synth.tryLoad(path, "<regoin> sample=*sine"));
        synth.render();
        synth.loadAs(path, from36);
        CHECK(samplesOfNote(synth, 60) == Samples { "*saw" });
    }

    SECTION("Another file starts from its default")
    {
        synth.noteOn(0, 37, 100);
        synth.loadAs("other_keyswitch.sfz", from38);
        CHECK(samplesOfNote(synth, 60) == Samples { "*triangle" });
        synth.loadAs(path, from36);
        CHECK(samplesOfNote(synth, 60) == Samples { "*sine" });
    }
}

TEST_CASE("[Reload] The regions follow the held keys and the previous note") // #1481
{
    using Samples = std::vector<std::string>;
    const std::string path = "reload_held_keys.sfz";
    const std::string text = R"(
        <region> sw_down=36 key=60 sample=*sine
        <region> sw_up=36 key=60 sample=*saw
        <region> sw_previous=62 key=61 sample=*triangle
    )";

    api::Synth synth;
    synth.loadAs(path, text);
    synth.noteOn(0, 36, 100);
    CHECK(samplesOfNote(synth, 60) == Samples { "*sine" });

    synth.loadAs(path, text);
    CHECK(samplesOfNote(synth, 60) == Samples { "*sine" });
    synth.loadAs("other_held_keys.sfz", text);
    CHECK(samplesOfNote(synth, 60) == Samples { "*sine" });
    synth.noteOff(0, 36, 0);
    CHECK(samplesOfNote(synth, 60) == Samples { "*saw" });

    synth.noteOn(0, 62, 100);
    synth.loadAs("other_held_keys.sfz", text);
    CHECK(samplesOfNote(synth, 61) == Samples { "*triangle" });
}

TEST_CASE("[Reload] The round robins carry on") // #1481
{
    using Samples = std::vector<std::string>;
    const std::string path = "reload_round_robin.sfz";
    const std::string regions = R"(
        <group> lokey=60 hikey=61 seq_length=3
        <region> seq_position=1 sample=*sine
        <region> seq_position=2 sample=*saw
        <region> seq_position=3 sample=*triangle
    )";

    api::Synth synth;
    synth.loadAs(path, regions);
    CHECK(samplesOfNote(synth, 60) == Samples { "*sine" });

    SECTION("Same regions")
    {
        synth.loadAs(path, regions);
        CHECK(samplesOfNote(synth, 61) == Samples { "*saw" });
        synth.loadAs(path, regions);
        CHECK(samplesOfNote(synth, 60) == Samples { "*triangle" });
        CHECK(samplesOfNote(synth, 60) == Samples { "*sine" });
    }

    SECTION("More regions before, and notes out of the range")
    {
        samplesOfNote(synth, 59);
        samplesOfNote(synth, 62);
        synth.loadAs(path, "<region> key=20 sample=*noise " + regions);
        CHECK(samplesOfNote(synth, 60) == Samples { "*saw" });
    }

    SECTION("Another file starts from the first position")
    {
        synth.loadAs("other_round_robin.sfz", regions);
        CHECK(samplesOfNote(synth, 60) == Samples { "*sine" });
    }
}
