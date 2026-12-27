// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// What a load does to the notes which play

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

std::vector<float> lastBlock(const std::vector<float>& output)
{
    return { output.end() - 2 * blockSize, output.end() };
}

} // namespace

TEST_CASE("[Instrument switch] A held note plays on after loading another file", "[load]") // #1439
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

TEST_CASE("[Instrument switch] Reloading the same file lets the note play on", "[load]") // #1439
{
    api::Synth synth;
    synth.loadAs("switch_sine.sfz", sineFile);
    synth.noteOn(0, 60, 100);
    synth.render();

    synth.loadAs("switch_sine.sfz", sineFile);
    REQUIRE(synth.numVoices() == 1);
    REQUIRE(api::peak(synth.render()) > 0.0f);
}

TEST_CASE("[Instrument switch] New notes play on the new instrument only", "[load]") // #1439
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

TEST_CASE("[Instrument switch] The sustain pedal holds the old notes", "[load][sustain]") // #1439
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

TEST_CASE("[Instrument switch] Release triggers only come from the current instrument", "[load][release]") // #1439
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

TEST_CASE("[Instrument switch] A failed load lets the old notes play on", "[load]") // #1439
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

TEST_CASE("[Instrument switch] The effects of the old instrument ring out", "[load][effect]") // #1439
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

TEST_CASE("[Instrument switch] An effect that never goes quiet is stopped after a while", "[load][effect]") // #1439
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

TEST_CASE("[Instrument switch] A load past the last slot stops the oldest replaced instrument", "[load]") // #1442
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

TEST_CASE("[Instrument switch] Silent instruments take no room", "[load]") // #1439
{
    api::Synth synth;
    for (int i = 0; i < 2 * numSlots; ++i)
        synth.loadAs("switch_" + std::to_string(i) + ".sfz", sineFile);

    synth.render();
    REQUIRE(synth.numRetiring() == 0);
}

TEST_CASE("[Instrument switch] All sound off stops the old instruments", "[load][choke]") // #1439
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

TEST_CASE("[Instrument switch] Changing the sample rate stops the old instruments", "[load]") // #1439
{
    api::Synth synth;
    synth.loadAs("switch_sine.sfz", sineFile);
    synth.noteOn(0, 60, 100);
    synth.render();

    synth.loadAs("switch_saw.sfz", sawFile);
    synth.setSampleRate(44100);
    REQUIRE(synth.numVoices() == 0);
}

TEST_CASE("[Instrument switch] A file sounds the same if the sample rate changes before or after the load", "[load]") // #1461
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
        REQUIRE(api::same(output, after.render(10)));
    }
}

TEST_CASE("[Instrument switch] The sample rate and the block size change while another thread loads", "[load][threads]") // #1461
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
        REQUIRE(api::same(play(synth), expected));
    }
}

TEST_CASE("[Instrument switch] Effects that were never fed take no room", "[load][effect]") // #1439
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

TEST_CASE("[Instrument switch] Each instrument's voices count up to its own polyphony", "[load][polyphony]") // #1439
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

TEST_CASE("[Instrument switch] The old voices keep their oversampling", "[load][oversampling]") // #1439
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
    CHECK(api::same(render(hint + region, sawFile), oversampled));
    CHECK(!api::same(render(region, sawFile), oversampled));
}

TEST_CASE("[Instrument switch] Releasing a key that became a keyswitch ends the note", "[load][keyswitch]") // #1439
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
    CHECK(api::samplesOfNote(synth, 62).empty());
    synth.noteOn(0, 36, 100);
    synth.noteOff(0, 36, 0);
    synth.renderSeconds(0.1f);
    REQUIRE(synth.numVoices() == 0);
    // No key is held any more
    CHECK(api::samplesOfNote(synth, 62) == std::vector<std::string> { "*triangle" });
}

TEST_CASE("[Instrument switch] The replaced instruments leave their slot when they end", "[load]") // #1442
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

TEST_CASE("[Instrument switch] The host chooses how many instruments play out", "[load]") // #1439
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

TEST_CASE("[Instrument switch] The silence time ends an effect tail", "[load][effect]") // #1439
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

TEST_CASE("[Instrument switch] The audio thread switches at its next call", "[load][threads]") // #1442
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

TEST_CASE("[Instrument switch] Only the last of several loads between two blocks plays", "[load]") // #1442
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

TEST_CASE("[Instrument switch] Loads run while another thread renders", "[load][threads]") // #1442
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
    return api::renderBlocks(synth, [&](api::Synth& s, int block) {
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

TEST_CASE("[Instrument switch] The old notes keep the CC values that the next files change", "[load][cc]") // #1441
{
    const auto noteOff = [](api::Synth& synth, int block) {
        if (block == 10)
            synth.noteOff(20, 60, 0);
    };

    for (const std::string& opcodes : regionsWithCC74) {
        INFO(opcodes);
        const std::string file = fileWithCC74(opcodes);
        const auto expected = renderAcrossLoad(file, { silentRegion }, noteOff);
        CHECK(api::same(renderAcrossLoad(file, { "<control> set_cc74=0 " + silentRegion }, noteOff), expected));
        CHECK(api::same(renderAcrossLoad(file, { "<control> set_cc74=10 " + silentRegion,
            "<control> set_cc74=20 " + silentRegion }, noteOff), expected));
    }
}

TEST_CASE("[Instrument switch] The old notes follow the CCs that the host sends, from the value they had", "[load][cc]") // #1441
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
        CHECK(api::same(renderAcrossLoad(file, { "<control> set_cc74=0 " + silentRegion }, sendCCs), expected));
    }
}

TEST_CASE("[Instrument switch] Resetting the controllers does not give the next file's defaults to the old notes", "[load][cc]") // #1441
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

TEST_CASE("[Instrument switch] Resetting the controllers does not release the old notes held by their file's pedal", "[load][cc]") // #1441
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

TEST_CASE("[Instrument switch] Each old instrument keeps its own value of a CC", "[load][cc]") // #1441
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
        return api::renderBlocks(synth, [&](api::Synth&, int block) {
            if (block == 1)
                REQUIRE(synth.numRetiring() == 2);

            if (block != 10)
                return;

            synth.cc(blockSize - 60, cc1, 20);
            if (cc2 != cc1)
                synth.cc(blockSize - 60, cc2, 20);
        });
    };

    CHECK(api::same(render(74, 74, "<control> set_cc74=0 "), render(74, 75, "")));
}

TEST_CASE("[Instrument switch] The new notes and the host see the CC values of the new file", "[load][cc]") // #1441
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

TEST_CASE("[Instrument switch] The old notes keep their implicit volume and pan", "[load]") // #1441
{
    // CC7 and CC10 start at 0 in the next file, which only mentions them
    const std::string file = "<region> sample=*saw";
    const std::string next = "<control> label_cc7=Foo label_cc10=Bar " + silentRegion;
    const auto nothing = [](api::Synth&, int) {};
    const auto expected = renderAcrossLoad(file, { silentRegion }, nothing);
    REQUIRE(api::peak(lastBlock(expected)) > 0.01f);
    CHECK(api::same(renderAcrossLoad(file, { next }, nothing), expected));

    const auto sendCCs = [](api::Synth& synth, int block) {
        if (block == 5)
            synth.cc(20, 7, 60);
        if (block == 10)
            synth.cc(20, 10, 100);
    };
    CHECK(api::same(renderAcrossLoad(file, { next }, sendCCs), renderAcrossLoad(file, { silentRegion }, sendCCs)));
}

TEST_CASE("[Instrument switch] Another file starts from its own CC values", "[load][cc]") // #1442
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
        return api::renderBlocks(other, [](api::Synth&, int) {});
    };
    const auto isAsNew = [&](const std::string& text) {
        api::Synth other;
        other.loadAs("second.sfz", text);
        synth.loadAs("second.sfz", text);
        const auto expected = noteOf(other);
        REQUIRE(api::peak(expected) > 0.01f);
        return api::same(noteOf(synth), expected);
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

TEST_CASE("[Instrument switch] The old notes keep the CC values that the host sent", "[load][cc]") // #1442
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
        return api::renderBlocks(synth, [&](api::Synth& s, int block) {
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
            CHECK(api::same(render(opcodes, "next.sfz", sendAfter), render(opcodes, "first.sfz", sendAfter)));
    }
}

TEST_CASE("[Instrument switch] The host's pedal holds the old notes across a load", "[load]") // #1442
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

TEST_CASE("[Instrument switch] All sound off frees the slots at once", "[load][choke]") // #1442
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

TEST_CASE("[Instrument switch] The old notes keep their CC values across a failed load", "[load][cc]") // #1442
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

TEST_CASE("[Instrument switch] Host settings apply without another load", "[load]") // #1442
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
    CHECK(!api::same(legacy, current));
    CHECK(api::same(render(false, true), legacy));
    CHECK(api::same(render(true, false), current));
}

TEST_CASE("[Instrument switch] A host setting leaves the hint of the file", "[load]") // #1442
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

TEST_CASE("[Instrument switch] Lowering the slot count stops the oldest instruments at the next load", "[load]") // #1442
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
