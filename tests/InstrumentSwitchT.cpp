// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/Synth.h"
#include "sfizz/Instrument.h"
#include "sfizz/MidiState.h"
#include "sfizz/Resources.h"
#include "sfizz/Voice.h"
#include "sfizz/AudioBuffer.h"
#include "sfizz/Config.h"
#include "sfizz/Defaults.h"
#include "sfizz/Messaging.h"
#include "TestHelpers.h"
#include "Catch.h"
#include <absl/strings/str_cat.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <thread>
#include <string>
#include <vector>

namespace {

constexpr int blockSize = 256;

// Render a block and return the peak of its first two channels
float renderPeak(sfz::Synth& synth)
{
    sfz::AudioBuffer<float> buffer { 2, blockSize };
    synth.renderBlock(buffer);
    float peak = 0.0f;
    for (size_t c = 0; c < 2; ++c) {
        for (float x : buffer.getConstSpan(c))
            peak = std::max(peak, std::abs(x));
    }
    return peak;
}

void renderFor(sfz::Synth& synth, float seconds)
{
    const auto numBlocks = static_cast<int>(std::ceil(seconds * sfz::config::defaultSampleRate / blockSize));
    for (int i = 0; i < numBlocks; ++i)
        renderPeak(synth);
}

int currentVoices(sfz::Synth& synth)
{
    return static_cast<int>(synth.getInstrument().voiceManager.getNumActiveVoices());
}

// The default number of replaced instruments that can play out at once
const unsigned numSlots = static_cast<unsigned>(sfz::Default::retiringInstruments.defaultInputValue);

void setRetiring(sfz::Synth& synth, const char* path, int value)
{
    sfz::Client client(nullptr);
    sfizz_arg_t args[1];
    args[0].i = value;
    synth.dispatchMessage(client, 0, path, "i", args);
}

void setRetiring(sfz::Synth& synth, const char* path, float value)
{
    sfz::Client client(nullptr);
    sfizz_arg_t args[1];
    args[0].f = value;
    synth.dispatchMessage(client, 0, path, "f", args);
}

const char* sineFile = R"(
    <region> sample=*sine ampeg_release=0.01 ampeg_sustain=100
)";

const char* sawFile = R"(
    <region> sample=*saw ampeg_release=0.01 ampeg_sustain=100
)";

} // namespace

TEST_CASE("[Instrument switch] A held note plays on after loading another file")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    synth.noteOn(0, 60, 100);
    REQUIRE(renderPeak(synth) > 0.0f);

    REQUIRE(synth.loadSfzString(testFile("switch_saw.sfz"), sawFile));
    REQUIRE(synth.getNumActiveVoices() == 1);
    REQUIRE(currentVoices(synth) == 0);
    REQUIRE(renderPeak(synth) > 0.0f);

    // The note-off reaches the voice of the old instrument
    synth.noteOff(0, 60, 0);
    renderFor(synth, 0.1f);
    REQUIRE(synth.getNumActiveVoices() == 0);
    REQUIRE(renderPeak(synth) == 0.0f);
}

TEST_CASE("[Instrument switch] Reloading the same file lets the note play on")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    synth.noteOn(0, 60, 100);
    renderPeak(synth);

    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    REQUIRE(synth.getNumActiveVoices() == 1);
    REQUIRE(renderPeak(synth) > 0.0f);
}

TEST_CASE("[Instrument switch] New notes play on the new instrument only")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    synth.noteOn(0, 60, 100);
    renderPeak(synth);

    REQUIRE(synth.loadSfzString(testFile("switch_saw.sfz"), sawFile));
    synth.noteOn(0, 62, 100);
    renderPeak(synth);
    REQUIRE(synth.getNumActiveVoices() == 2);
    REQUIRE(currentVoices(synth) == 1);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "*saw", "*sine" });

    // A note-off for the new note does not touch the old one
    synth.noteOff(0, 62, 0);
    renderFor(synth, 0.1f);
    REQUIRE(synth.getNumActiveVoices() == 1);
    REQUIRE(currentVoices(synth) == 0);
}

TEST_CASE("[Instrument switch] The sustain pedal holds the old notes")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    synth.cc(0, 64, 127);
    synth.noteOn(0, 60, 100);
    renderPeak(synth);

    REQUIRE(synth.loadSfzString(testFile("switch_saw.sfz"), sawFile));
    synth.noteOff(0, 60, 0);
    renderFor(synth, 0.1f);
    REQUIRE(synth.getNumActiveVoices() == 1);

    synth.cc(0, 64, 0);
    renderFor(synth, 0.1f);
    REQUIRE(synth.getNumActiveVoices() == 0);
}

TEST_CASE("[Instrument switch] Release triggers only come from the current instrument")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(testFile("switch_release.sfz"), R"(
        <region> sample=*sine ampeg_release=0.01 ampeg_sustain=100
        <region> sample=*saw trigger=release ampeg_release=0.01
    )"));
    synth.noteOn(0, 60, 100);
    renderPeak(synth);

    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    synth.noteOff(0, 60, 0);
    renderPeak(synth);
    REQUIRE(playingSamples(synth).empty());
    renderFor(synth, 0.1f);
    REQUIRE(synth.getNumActiveVoices() == 0);
}

TEST_CASE("[Instrument switch] A failed load lets the old notes play on")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    synth.noteOn(0, 60, 100);
    renderPeak(synth);

    REQUIRE(!synth.loadSfzString(testFile("switch_empty.sfz"), ""));
    REQUIRE(synth.getNumRegions() == 0);
    REQUIRE(synth.getNumActiveVoices() == 1);
    REQUIRE(renderPeak(synth) > 0.0f);
}

TEST_CASE("[Instrument switch] The effects of the old instrument ring out")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(testFile("switch_reverb.sfz"), R"(
        <effect> type=fverb reverb_dry=0 reverb_wet=100 reverb_input=100 reverb_size=100
        <region> sample=*sine ampeg_release=0.01 ampeg_sustain=100
    )"));
    synth.noteOn(0, 60, 100);
    renderFor(synth, 0.2f);
    synth.noteOff(0, 60, 0);
    renderFor(synth, 0.1f);
    REQUIRE(synth.getNumActiveVoices() == 0);
    REQUIRE(renderPeak(synth) > 0.0f);

    REQUIRE(synth.loadSfzString(testFile("switch_saw.sfz"), sawFile));
    REQUIRE(renderPeak(synth) > 0.0f);
    renderFor(synth, 0.5f);
    REQUIRE(renderPeak(synth) > 0.0f);
}

TEST_CASE("[Instrument switch] An effect that never goes quiet is stopped after a while")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(testFile("switch_delay.sfz"), R"(
        <effect> type=com.mda.Delay
        <region> sample=*sine ampeg_release=0.01 ampeg_sustain=100
    )"));
    synth.noteOn(0, 60, 100);
    renderFor(synth, 0.2f);
    synth.noteOff(0, 60, 0);
    renderFor(synth, 0.1f);
    REQUIRE(synth.getNumActiveVoices() == 0);

    setRetiring(synth, "/retiring/max_tail", 2.0f);
    REQUIRE(synth.loadSfzString(testFile("switch_saw.sfz"), sawFile));
    renderFor(synth, 1.5f);
    REQUIRE(renderPeak(synth) > 0.0f);

    renderFor(synth, 1.0f);
    REQUIRE(renderPeak(synth) == 0.0f);
}

TEST_CASE("[Instrument switch] A load past the last slot stops the oldest replaced instrument")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));

    for (unsigned i = 0; i < numSlots; ++i) {
        synth.noteOn(0, 60 + static_cast<int>(i), 100);
        renderPeak(synth);
        REQUIRE(synth.loadSfzString(testFile(absl::StrCat("switch_", i, ".sfz")), sineFile));
    }

    synth.noteOn(0, 70, 100);
    renderPeak(synth);
    const auto numVoices = synth.getNumActiveVoices();
    REQUIRE(numVoices == static_cast<int>(numSlots) + 1);
    REQUIRE(synth.loadSfzString(testFile("switch_saw.sfz"), sawFile));
    renderOneBlock(synth);

    // One replaced instrument stopped to make room for the last one
    REQUIRE(synth.getNumRetiringInstruments() == static_cast<int>(numSlots));
    REQUIRE(currentVoices(synth) == 0);
    REQUIRE(synth.getNumActiveVoices() == numVoices - 1);

    // It was the oldest: its note 60 is gone, while note 61 still plays
    synth.noteOff(0, 60, 0);
    renderFor(synth, 0.1f);
    REQUIRE(synth.getNumActiveVoices() == numVoices - 1);
    synth.noteOff(0, 61, 0);
    renderFor(synth, 0.1f);
    REQUIRE(synth.getNumActiveVoices() == numVoices - 2);
}

TEST_CASE("[Instrument switch] Silent instruments take no room")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    for (unsigned i = 0; i < 2 * numSlots; ++i)
        REQUIRE(synth.loadSfzString(testFile(absl::StrCat("switch_", i, ".sfz")), sineFile));
}

TEST_CASE("[Instrument switch] All sound off stops the old instruments")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    synth.noteOn(0, 60, 100);
    renderPeak(synth);

    REQUIRE(synth.loadSfzString(testFile("switch_saw.sfz"), sawFile));
    synth.allSoundOff();
    REQUIRE(synth.getNumActiveVoices() == 0);
    REQUIRE(renderPeak(synth) == 0.0f);
}

TEST_CASE("[Instrument switch] Changing the sample rate stops the old instruments")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    synth.noteOn(0, 60, 100);
    renderPeak(synth);

    REQUIRE(synth.loadSfzString(testFile("switch_saw.sfz"), sawFile));
    synth.setSampleRate(44100);
    REQUIRE(synth.getNumActiveVoices() == 0);
}

TEST_CASE("[Instrument switch] Effects that were never fed take no room")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    const char* reverbFile = R"(
        <effect> type=fverb reverb_wet=100 reverb_input=100
        <region> sample=*sine ampeg_release=0.01 ampeg_sustain=100
    )";

    // Never played
    for (unsigned i = 0; i < 2 * numSlots; ++i)
        REQUIRE(synth.loadSfzString(testFile(absl::StrCat("switch_", i, ".sfz")), reverbFile));

    // Played, then all sound off
    for (unsigned i = 0; i < 2 * numSlots; ++i) {
        synth.noteOn(0, 60, 100);
        renderPeak(synth);
        synth.allSoundOff();
        REQUIRE(synth.loadSfzString(testFile(absl::StrCat("switch_", i, ".sfz")), reverbFile));
    }
}

TEST_CASE("[Instrument switch] Each instrument's voices count up to its own polyphony")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    synth.setNumVoices(2);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    synth.noteOn(0, 60, 100);
    synth.noteOn(0, 62, 100);
    renderPeak(synth);

    REQUIRE(synth.loadSfzString(testFile("switch_saw.sfz"), sawFile));
    synth.noteOn(0, 64, 100);
    synth.noteOn(0, 65, 100);
    renderPeak(synth);
    REQUIRE(synth.getNumActiveVoices() == 4);
}

TEST_CASE("[Instrument switch] The old voices keep their oversampling")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    synth.setSampleRate(48000);
    REQUIRE(synth.loadSfzString(testFile("switch_oversampled.sfz"), R"(
        <control> hint_min_samplerate=96000
        <region> sample=ramp_wave.wav oscillator=off loop_mode=loop_continuous
        ampeg_release=0.01 ampeg_sustain=100
    )"));
    REQUIRE(synth.getInstrument().oversampling == 2);
    synth.noteOn(0, 60, 100);
    renderPeak(synth);

    REQUIRE(synth.loadSfzString(testFile("switch_saw.sfz"), sawFile));
    REQUIRE(synth.getInstrument().oversampling == 1);
    REQUIRE(renderPeak(synth) > 0.0f);
    const auto voices = synth.getActiveVoices();
    REQUIRE(voices.size() == 1);
    REQUIRE(voices[0]->getInstrument()->oversampling == 2);

    // The old voice reads twice the block size from the buffer pool, which
    // stays large enough for it
    for (int i = 0; i < 8; ++i)
        REQUIRE(renderPeak(synth) > 0.0f);

    REQUIRE(synth.getNumActiveVoices() == 1);
}

TEST_CASE("[Instrument switch] Releasing a key that became a keyswitch ends the note")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), R"(
        <region> sample=*sine lokey=0 hikey=127 ampeg_release=0.01 ampeg_sustain=100
    )"));
    synth.noteOn(0, 36, 100);
    renderPeak(synth);
    REQUIRE(synth.getResources().getMidiState().getActiveNotes() == 1);

    REQUIRE(synth.loadSfzString(testFile("switch_keyswitch.sfz"), R"(
        <region> sw_lokey=36 sw_hikey=37 sw_last=36 sample=*saw key=60
    )"));
    synth.noteOff(0, 36, 0);
    REQUIRE(synth.getResources().getMidiState().getActiveNotes() == 0);
    renderFor(synth, 0.1f);
    REQUIRE(synth.getNumActiveVoices() == 0);
}

TEST_CASE("[Instrument switch] The replaced instruments leave their slot when they end")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    setRetiring(synth, "/retiring/instruments", 1);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    synth.noteOn(0, 60, 100);
    renderPeak(synth);
    REQUIRE(synth.loadSfzString(testFile("switch_saw.sfz"), sawFile));

    // The switch happens at the next call on the audio thread
    synth.noteOff(0, 60, 0);
    REQUIRE(synth.getNumRetiringInstruments() == 1);

    renderFor(synth, 0.1f);
    REQUIRE(synth.getNumActiveVoices() == 0);
    REQUIRE(synth.getNumRetiringInstruments() == 0);

    // The slot is free again for the next note to play out
    synth.noteOn(0, 62, 100);
    renderPeak(synth);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    renderPeak(synth);
    REQUIRE(synth.getNumRetiringInstruments() == 1);
}

TEST_CASE("[Instrument switch] The host chooses how many instruments play out")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    setRetiring(synth, "/retiring/instruments", 1);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    synth.noteOn(0, 60, 100);
    renderPeak(synth);
    REQUIRE(synth.loadSfzString(testFile("switch_saw.sfz"), sawFile));
    synth.noteOn(0, 62, 100);
    renderPeak(synth);
    REQUIRE(synth.getNumActiveVoices() == 2);

    // One slot: the next load stops the first instrument
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    renderPeak(synth);
    REQUIRE(synth.getNumRetiringInstruments() == 1);
    REQUIRE(synth.getNumActiveVoices() == 1);
    REQUIRE(currentVoices(synth) == 0);

    // None: a load stops the notes, as it used to
    setRetiring(synth, "/retiring/instruments", 0);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    renderPeak(synth);
    REQUIRE(synth.getNumActiveVoices() == 1);
    REQUIRE(currentVoices(synth) == 0);
}

TEST_CASE("[Instrument switch] The silence time ends an effect tail")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(testFile("switch_reverb.sfz"), R"(
        <effect> type=fverb reverb_dry=0 reverb_wet=100 reverb_input=100 reverb_size=100
        <region> sample=*sine ampeg_release=0.01 ampeg_sustain=100
    )"));
    synth.noteOn(0, 60, 100);
    renderFor(synth, 0.2f);
    synth.noteOff(0, 60, 0);
    renderFor(synth, 0.1f);

    // Everything under 0 dB is silence, so the tail stops after the time
    setRetiring(synth, "/retiring/silence_level", 0.0f);
    setRetiring(synth, "/retiring/silence_time", 0.2f);
    REQUIRE(synth.loadSfzString(testFile("switch_saw.sfz"), sawFile));
    REQUIRE(renderPeak(synth) > 0.0f);
    renderFor(synth, 0.3f);
    REQUIRE(renderPeak(synth) == 0.0f);
}

TEST_CASE("[Instrument switch] The audio thread switches at its next call")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    synth.noteOn(0, 60, 100);
    renderPeak(synth);

    // The control thread sees the new instrument at once, while the old one
    // still plays as the current one
    REQUIRE(synth.loadSfzString(testFile("switch_two.sfz"), R"(
        <region> sample=*saw key=60
        <region> sample=*saw key=62
    )"));
    REQUIRE(synth.getNumRegions() == 2);
    REQUIRE(synth.getNumRetiringInstruments() == 0);

    renderPeak(synth);
    REQUIRE(synth.getNumRetiringInstruments() == 1);
    REQUIRE(synth.getNumActiveVoices() == 1);
    REQUIRE(currentVoices(synth) == 0);
}

TEST_CASE("[Instrument switch] Only the last of several loads between two blocks plays")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    synth.noteOn(0, 60, 100);
    renderPeak(synth);

    REQUIRE(synth.loadSfzString(testFile("switch_saw.sfz"), sawFile));
    REQUIRE(synth.loadSfzString(testFile("switch_two.sfz"), R"(
        <region> sample=*saw key=60
        <region> sample=*saw key=62
    )"));
    renderPeak(synth);

    // The first replacement never played: only the sine plays out
    REQUIRE(synth.getNumRegions() == 2);
    REQUIRE(synth.getNumRetiringInstruments() == 1);
    REQUIRE(synth.getNumActiveVoices() == 1);

    synth.noteOn(0, 62, 100);
    renderPeak(synth);
    REQUIRE(currentVoices(synth) == 1);
}

TEST_CASE("[Instrument switch] Loads run while another thread renders")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));

    std::atomic<bool> running { true };
    std::atomic<int> numBlocks { 0 };
    std::thread audio([&]() {
        sfz::AudioBuffer<float> buffer { 2, blockSize };
        int block = 0;
        while (running.load()) {
            const int note = 60 + (block % 4);
            synth.cc(0, 1, block % 128);
            // Another value for each block, so that each one makes the tables again
            synth.setTuningFrequency(440.0f + static_cast<float>(block % 5));
            if (block % 3 == 0)
                synth.noteOn(10, note, 100);
            else
                synth.noteOff(blockSize / 2, note - 1, 0);

            synth.renderBlock(buffer);
            ++block;
            numBlocks.store(block);
        }

        synth.allSoundOff();
        synth.renderBlock(buffer);
    });

    const std::string files[] = {
        "<region> sample=*sine ampeg_release=0.05 lokey=0 hikey=127",
        "<control> set_cc1=20 <region> sample=*saw ampeg_release=0.05 lokey=0 hikey=127 <effect> type=lofi bus=main",
        "<region> sample=*triangle lokey=0 hikey=63 <region> sample=*square lokey=64 hikey=127 locc1=0 hicc1=60",
    };

    int numLoaded = 0;
    for (int i = 0; i < 60; ++i) {
        const auto& text = files[i % 3];
        if (synth.loadSfzString(testFile(absl::StrCat("switch_threaded_", i % 3, ".sfz")), text))
            ++numLoaded;

        // The host settings can change too
        synth.setLegacyLevels(i % 4 < 2);
        synth.setSustainCancelsRelease(i % 2 == 0);

        // So can the tuning
        if (i % 2 == 0)
            REQUIRE(synth.loadScalaString("5 tones\n5\n240.0\n480.0\n720.0\n960.0\n2/1\n"));
        else
            REQUIRE(synth.loadKbmString("0\n0\n127\n60\n69\n432.0\n0\n"));

        // The getters read the last loaded instrument
        REQUIRE(synth.getNumRegions() >= 1);
        REQUIRE(synth.getRegionView(0) != nullptr);

        // Let the audio thread switch now and then
        const int target = numBlocks.load() + (i % 2);
        while (numBlocks.load() < target)
            std::this_thread::yield();
    }

    running.store(false);
    audio.join();

    // A load stops the oldest replaced instrument when the slots are full
    REQUIRE(numLoaded == 60);
    REQUIRE(synth.getNumActiveVoices() == 0);
}
namespace {

// Render 40 blocks, and call the events function before each one
template <class F>
std::vector<float> renderBlocks(sfz::Synth& synth, F&& events)
{
    std::vector<float> output;
    sfz::AudioBuffer<float> buffer { 2, blockSize };
    for (int block = 0; block < 40; ++block) {
        events(synth, block);
        synth.renderBlock(buffer);
        for (size_t c = 0; c < 2; ++c)
            output.insert(output.end(), buffer.getConstSpan(c).begin(), buffer.getConstSpan(c).end());
    }

    return output;
}

// Hold a note of a file, load another one, and return what follows. The events
// function is called before each block. The next file has no sound of its own,
// so that only the note which started before the load is heard.
template <class F>
std::vector<float> renderAcrossLoad(const std::string& file, const std::vector<std::string>& nextFiles, F&& events)
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString("first.sfz", file));
    synth.noteOn(0, 60, 100);
    renderFor(synth, 0.1f);
    for (const std::string& next : nextFiles)
        REQUIRE(synth.loadSfzString("next.sfz", next));

    // The synth switches at the first block
    return renderBlocks(synth, [&](sfz::Synth& s, int block) {
        if (block == 1)
            REQUIRE(s.getNumRetiringInstruments() == 1);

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
    return absl::StrCat("<control> set_cc74=100 <region> sample=*saw ", opcodes);
}

}

TEST_CASE("[Instrument switch] The old notes keep the CC values that the next files change")
{
    const auto noteOff = [](sfz::Synth& synth, int block) {
        if (block == 10)
            synth.noteOff(20, 60, 0);
    };

    for (const std::string& opcodes : regionsWithCC74) {
        INFO(opcodes);
        const std::string file = fileWithCC74(opcodes);
        const auto expected = renderAcrossLoad(file, { silentRegion }, noteOff);
        CHECK(renderAcrossLoad(file, { "<control> set_cc74=0 " + silentRegion }, noteOff) == expected);
        CHECK(renderAcrossLoad(file, { "<control> set_cc74=10 " + silentRegion,
            "<control> set_cc74=20 " + silentRegion }, noteOff) == expected);
    }
}

TEST_CASE("[Instrument switch] The old notes follow the CCs that the host sends, from the value they had")
{
    // The second CC comes during the ramp of the first, and both ramps go on
    // past the end of their block
    const auto sendCCs = [](sfz::Synth& synth, int block) {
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
        CHECK(renderAcrossLoad(file, { "<control> set_cc74=0 " + silentRegion }, sendCCs) == expected);
    }
}

TEST_CASE("[Instrument switch] Resetting the controllers does not give the next file's defaults to the old notes")
{
    const std::string file = fileWithCC74("amplitude_oncc74=100");
    const std::string next = "<control> set_cc74=0 " + silentRegion;
    const auto nothing = [](sfz::Synth&, int) {};
    const auto reset = [](sfz::Synth& synth, int block) {
        if (block == 5)
            synth.cc(0, 121, 0);
    };
    const auto expected = renderAcrossLoad(file, { next }, nothing);
    REQUIRE(std::abs(*std::max_element(expected.end() - 2 * blockSize, expected.end())) > 0.01f);
    // The reset repeats the values of the other CCs, whose gains are then
    // computed for each sample, with another rounding
    const auto withReset = renderAcrossLoad(file, { next }, reset);
    CHECK(approxEqual<float>(withReset, expected, 1e-6f));

    // Once the host sent the CC, the old notes follow the reset too, even
    // while the ramp from the held value goes on
    const auto sendAndReset = [](sfz::Synth& synth, int block) {
        if (block == 5) {
            synth.cc(0, 74, 127);
            synth.cc(20, 121, 0);
        }
    };
    const auto output = renderAcrossLoad(file, { next }, sendAndReset);
    CHECK(std::all_of(output.end() - 2 * blockSize, output.end(), [](float x) { return std::abs(x) < 1e-5f; }));
}

TEST_CASE("[Instrument switch] Resetting the controllers does not release the old notes held by their file's pedal")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    const std::string file = "<control> set_cc64=127 <region> sample=*sine ampeg_release=0.01";
    REQUIRE(synth.loadSfzString("first.sfz", file));
    synth.noteOn(0, 60, 100);
    renderFor(synth, 0.1f);
    synth.noteOff(0, 60, 0);
    REQUIRE(synth.loadSfzString("next.sfz", "<control> set_cc64=0 " + silentRegion));
    renderFor(synth, 0.1f);
    REQUIRE(synth.getNumActiveVoices() == 1);

    synth.cc(0, 121, 0);
    renderFor(synth, 0.1f);
    REQUIRE(synth.getNumActiveVoices() == 1);
    REQUIRE(renderPeak(synth) > 0.01f);

    synth.cc(0, 64, 0);
    renderFor(synth, 0.1f);
    REQUIRE(synth.getNumActiveVoices() == 0);
}

TEST_CASE("[Instrument switch] Each old instrument keeps its own value of a CC")
{
    // The notes have the same values whether their files use the same CC,
    // which each load changes, or different ones, which no load changes
    const auto render = [](int cc1, int cc2, const std::string& lastControl) {
        const auto fileWithCC = [](int cc, int value) {
            return absl::StrCat("<control> set_cc", cc, "=", value,
                " <region> sample=*saw amplitude_oncc", cc, "=100");
        };
        sfz::Synth synth;
        synth.setSamplesPerBlock(blockSize);
        REQUIRE(synth.loadSfzString("first.sfz", fileWithCC(cc1, 100)));
        synth.noteOn(0, 60, 100);
        renderFor(synth, 0.1f);
        REQUIRE(synth.loadSfzString("second.sfz", fileWithCC(cc2, 50)));
        synth.noteOn(0, 67, 100);
        renderFor(synth, 0.1f);
        REQUIRE(synth.loadSfzString("last.sfz", lastControl + silentRegion));
        return renderBlocks(synth, [&](sfz::Synth&, int block) {
            if (block == 1)
                REQUIRE(synth.getNumRetiringInstruments() == 2);

            if (block != 10)
                return;

            synth.cc(blockSize - 60, cc1, 20);
            if (cc2 != cc1)
                synth.cc(blockSize - 60, cc2, 20);
        });
    };

    CHECK(render(74, 74, "<control> set_cc74=0 ") == render(74, 75, ""));
}

TEST_CASE("[Instrument switch] The new notes and the host see the CC values of the new file")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString("first.sfz", fileWithCC74("amplitude_oncc74=100 key=60")));
    synth.noteOn(0, 60, 100);
    renderFor(synth, 0.1f);
    REQUIRE(synth.loadSfzString("next.sfz", "<control> set_cc74=0 <region> sample=*saw key=62 amplitude_oncc74=100"));
    const float oldNote = renderPeak(synth);
    REQUIRE(synth.getHdcc(74) == 0.0f);
    REQUIRE(oldNote > 0.01f);

    synth.noteOff(0, 60, 0);
    renderFor(synth, 0.5f);
    REQUIRE(synth.getNumActiveVoices() == 0);
    synth.noteOn(0, 62, 100);
    renderFor(synth, 0.1f);
    REQUIRE(renderPeak(synth) < 1e-5f);
    REQUIRE(synth.getHdcc(74) == 0.0f);
}

TEST_CASE("[Instrument switch] The old notes keep their implicit volume and pan")
{
    // CC7 and CC10 start at 0 in the next file, which only mentions them
    const std::string file = "<region> sample=*saw";
    const std::string next = "<control> label_cc7=Foo label_cc10=Bar " + silentRegion;
    const auto nothing = [](sfz::Synth&, int) {};
    const auto expected = renderAcrossLoad(file, { silentRegion }, nothing);
    REQUIRE(*std::max_element(expected.end() - 2 * blockSize, expected.end()) > 0.01f);
    CHECK(renderAcrossLoad(file, { next }, nothing) == expected);

    const auto sendCCs = [](sfz::Synth& synth, int block) {
        if (block == 5)
            synth.cc(20, 7, 60);
        if (block == 10)
            synth.cc(20, 10, 100);
    };
    CHECK(renderAcrossLoad(file, { next }, sendCCs) == renderAcrossLoad(file, { silentRegion }, sendCCs));
}

TEST_CASE("[Instrument switch] Another file starts from its own CC values")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    const std::string first = "<control> set_cc20=127 set_cc21=64 <region> sample=*sine amplitude_oncc20=100 cutoff_oncc21=100";
    const std::string second = "<control> set_cc22=127 <region> sample=*sine pan_oncc20=100 cutoff_oncc22=100";
    const float expression = 1.0f; // CC11 starts at 1
    const auto load = [&synth](const char* path, const std::string& text) {
        const bool loaded = synth.loadSfzString(path, text);
        renderPeak(synth);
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
            CHECK(synth.getHdcc(cc) == synth.getDefaultHdcc(cc));
        }
        CHECK(synth.getHdcc(1) == 0.0f);
        CHECK(synth.getHdcc(11) == expression);
        CHECK(synth.getHdcc(20) == 0.0f);
        CHECK(synth.getHdcc(22) == 1.0f);
    }

    SECTION("The first load keeps the CCs already sent")
    {
        synth.hdcc(0, 22, 0.25f);
        REQUIRE(load("second.sfz", second));
        CHECK(synth.getHdcc(22) == 0.25f);
    }

    SECTION("Another file replaces the first before the audio thread switches")
    {
        synth.hdcc(0, 22, 0.25f);
        REQUIRE(synth.loadSfzString("first.sfz", first));
        REQUIRE(load("second.sfz", second));
        CHECK(synth.getHdcc(22) == 1.0f);
    }

    SECTION("A CC with events in progress is set at once")
    {
        const sfz::MidiState& midiState = synth.getResources().getMidiState();
        const auto isSettled = [&midiState](int cc, float value) {
            const sfz::EventVector& events = midiState.getCCEvents(cc);
            return events.size() == 1 && events.front().delay == 0 && events.front().value == value;
        };
        const std::string next = second + " <control> set_hdcc200=0.5";

        // The last value is another one than the default of the next file, or
        // the same. CC 200 does not ramp, but has an event later in the block.
        for (float value : { 0.25f, 1.0f }) {
            INFO(value);
            REQUIRE(load("first.sfz", first));
            synth.hdcc(blockSize - 10, 20, 1.0f - value);
            synth.hdcc(blockSize - 10, 22, value);
            synth.hdcc(blockSize - 10, 200, 0.5f * value);
            REQUIRE(synth.loadSfzString("second.sfz", next));
            synth.noteOn(0, 60, 100); // switches
            CHECK(isSettled(20, 0.0f));
            CHECK(isSettled(22, 1.0f));
            CHECK(isSettled(200, 0.5f));
        }
    }

    SECTION("A load right after a controller reset")
    {
        REQUIRE(load("first.sfz", first));
        synth.hdcc(0, 1, 1.0f);
        renderFor(synth, 0.1f);
        synth.cc(blockSize - 10, 121, 0);
        REQUIRE(synth.loadSfzString("second.sfz", second));
        synth.noteOn(0, 60, 100);
        CHECK(synth.getResources().getMidiState().getCCEvents(1).size() == 1);
        CHECK(synth.getHdcc(1) == 0.0f);
    }

    SECTION("The pitch wheel and the aftertouch stay")
    {
        REQUIRE(load("first.sfz", first));
        synth.hdPitchWheel(0, 0.5f);
        synth.hdChannelAftertouch(0, 0.25f);
        REQUIRE(load("second.sfz", second));
        const sfz::MidiState& midiState = synth.getResources().getMidiState();
        CHECK(midiState.getPitchBend() == 0.5f);
        CHECK(midiState.getChannelAftertouch() == 0.25f);
        CHECK(synth.getHdcc(sfz::ExtendedCCs::pitchBend) == 0.5f);
    }

    SECTION("A reload keeps the CCs sent since, and follows the file for the others")
    {
        REQUIRE(load("first.sfz", first));
        synth.hdcc(0, 1, 0.5f);
        synth.hdcc(0, 21, 0.25f);
        REQUIRE(load("first.sfz", "<control> set_cc20=0 set_cc21=0 <region> sample=*sine amplitude_oncc20=100"));
        CHECK(synth.getHdcc(1) == 0.5f);
        CHECK(synth.getHdcc(20) == 0.0f);
        CHECK(synth.getHdcc(21) == 0.25f);

        // Without a set_ccN any more
        REQUIRE(load("first.sfz", first));
        CHECK(synth.getHdcc(20) == 1.0f);
        REQUIRE(load("first.sfz", "<region> sample=*sine amplitude_oncc20=100"));
        CHECK(synth.getHdcc(20) == 0.0f);
        CHECK(synth.getHdcc(21) == 0.25f);
    }

    SECTION("A reload follows the file for the CCs sent before a reset")
    {
        REQUIRE(load("first.sfz", first));
        synth.hdcc(0, 20, 0.5f);
        synth.hdcc(0, 21, 0.5f);
        synth.cc(0, 121, 0);
        synth.hdcc(0, 21, 0.25f);
        REQUIRE(load("first.sfz", "<control> set_cc20=0 set_cc21=0 <region> sample=*sine amplitude_oncc20=100"));
        CHECK(synth.getHdcc(20) == 0.0f);
        CHECK(synth.getHdcc(21) == 0.25f);
    }

    SECTION("The CCs sent after a failed load stay when the file comes back")
    {
        REQUIRE(load("first.sfz", first));
        synth.hdcc(0, 22, 0.5f);
        REQUIRE(!load("second.sfz", ""));
        CHECK(synth.getHdcc(22) == 0.0f);
        synth.hdcc(0, 22, 0.25f);
        REQUIRE(load("second.sfz", second));
        CHECK(synth.getHdcc(22) == 0.25f);
    }

    SECTION("Several loads before the audio thread switches")
    {
        REQUIRE(load("first.sfz", first));
        synth.hdcc(0, 20, 0.5f);
        // The reload replaces the first load of the second file
        REQUIRE(synth.loadSfzString("second.sfz", second));
        REQUIRE(load("second.sfz", second));
        CHECK(synth.getHdcc(20) == 0.0f);

        // Back to the same file, through another one which never played
        synth.hdcc(0, 22, 0.5f);
        REQUIRE(synth.loadSfzString("first.sfz", first));
        REQUIRE(load("second.sfz", second));
        CHECK(synth.getHdcc(22) == 1.0f);
    }

    SECTION("Changing the block size switches too")
    {
        REQUIRE(load("first.sfz", first));
        synth.hdcc(0, 22, 0.5f);
        REQUIRE(synth.loadSfzString("second.sfz", second));
        synth.setSamplesPerBlock(blockSize / 2);
        CHECK(synth.getHdcc(22) == 1.0f);
    }
}

TEST_CASE("[Instrument switch] The old notes keep the CC values that the host sent")
{
    // The CCs still ramp when the next file is loaded. Loading the same path
    // keeps them; another one sets them to its defaults.
    const auto render = [](const std::string& opcodes, const std::string& nextPath, bool sendAfter) {
        sfz::Synth synth;
        synth.setSamplesPerBlock(blockSize);
        REQUIRE(synth.loadSfzString("first.sfz", fileWithCC74(opcodes)));
        synth.noteOn(0, 60, 100);
        renderFor(synth, 0.1f);
        synth.cc(blockSize - 20, 74, 50);
        synth.cc(blockSize - 20, 7, 127);
        REQUIRE(synth.loadSfzString(nextPath, silentRegion));
        return renderBlocks(synth, [&](sfz::Synth& s, int block) {
            if (block == 1)
                REQUIRE(s.getNumRetiringInstruments() == 1);

            if (sendAfter && block == 10)
                s.cc(20, 74, 110);

            if (block == 20)
                s.noteOff(20, 60, 0);
        });
    };

    for (const std::string& opcodes : regionsWithCC74) {
        INFO(opcodes);
        for (bool sendAfter : { false, true })
            CHECK(render(opcodes, "next.sfz", sendAfter) == render(opcodes, "first.sfz", sendAfter));
    }
}

TEST_CASE("[Instrument switch] The host's pedal holds the old notes across a load")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString("first.sfz", sineFile));
    synth.cc(0, 64, 127);
    synth.noteOn(0, 60, 100);
    renderFor(synth, 0.1f);
    REQUIRE(synth.loadSfzString("next.sfz", silentRegion));
    renderPeak(synth);
    REQUIRE(synth.getHdcc(64) == 0.0f);

    synth.noteOff(0, 60, 0);
    renderFor(synth, 0.1f);
    REQUIRE(synth.getNumActiveVoices() == 1);
    synth.cc(0, 64, 0);
    renderFor(synth, 0.1f);
    REQUIRE(synth.getNumActiveVoices() == 0);
}

TEST_CASE("[Instrument switch] All sound off frees the slots at once")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    synth.noteOn(0, 60, 100);
    renderPeak(synth);
    REQUIRE(synth.loadSfzString(testFile("switch_saw.sfz"), sawFile));
    synth.noteOn(0, 62, 100);
    renderPeak(synth);
    REQUIRE(synth.getNumRetiringInstruments() == 1);

    synth.allSoundOff();
    REQUIRE(synth.getNumRetiringInstruments() == 0);

    // Same through the all-notes-off CC
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    synth.noteOn(0, 60, 100);
    renderPeak(synth);
    REQUIRE(synth.loadSfzString(testFile("switch_saw.sfz"), sawFile));
    renderPeak(synth);
    REQUIRE(synth.getNumRetiringInstruments() == 1);
    synth.cc(0, 123, 0);
    REQUIRE(synth.getNumRetiringInstruments() == 0);
}

TEST_CASE("[Instrument switch] The old notes keep their CC values across a failed load")
{
    // The first file mentions CC10, which starts at 0; the empty instrument
    // of a failed load brings back its default
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString("first.sfz", "<region> sample=*saw ampeg_sustain=100 pan_oncc10=100"));
    synth.noteOn(0, 60, 100);
    renderFor(synth, 0.1f);

    const auto channelPeaks = [&synth]() {
        sfz::AudioBuffer<float> buffer { 2, blockSize };
        synth.renderBlock(buffer);
        std::array<float, 2> peaks {};
        for (size_t c = 0; c < 2; ++c) {
            for (float x : buffer.getConstSpan(c))
                peaks[c] = std::max(peaks[c], std::abs(x));
        }
        return peaks;
    };
    const auto before = channelPeaks();
    REQUIRE(before[0] > 0.01f);
    REQUIRE(before[1] == Approx(before[0]).epsilon(0.05));

    REQUIRE(!synth.loadSfzString("empty.sfz", "<control> label_cc1=Foo"));
    renderFor(synth, 0.1f);
    REQUIRE(synth.getNumRetiringInstruments() == 1);
    const auto after = channelPeaks();
    REQUIRE(after[0] == Approx(before[0]).epsilon(0.05));
    REQUIRE(after[1] == Approx(before[1]).epsilon(0.05));
}

TEST_CASE("[Instrument switch] Host settings apply at the next audio call")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    renderOneBlock(synth);

    synth.setLegacyLevels(true);
    synth.setSustainCancelsRelease(true);
    REQUIRE(synth.getLegacyLevels());
    REQUIRE(!synth.getResources().getSynthConfig().legacyLevels);
    REQUIRE(!synth.getResources().getSynthConfig().sustainCancelsRelease);

    renderOneBlock(synth);
    REQUIRE(synth.getResources().getSynthConfig().legacyLevels);
    REQUIRE(synth.getResources().getSynthConfig().sustainCancelsRelease);

    synth.setLegacyLevels(false);
    REQUIRE(!synth.getLegacyLevels());
    synth.noteOn(0, 60, 100);
    REQUIRE(!synth.getResources().getSynthConfig().legacyLevels);
}

TEST_CASE("[Instrument switch] A host setting leaves the hint of the file")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString("hint.sfz", "<control> hint_sustain_cancels_release=1 <region> sample=*sine"));
    renderOneBlock(synth);
    REQUIRE(synth.getResources().getSynthConfig().sustainCancelsRelease);

    synth.setLegacyLevels(true);
    renderOneBlock(synth);
    REQUIRE(synth.getResources().getSynthConfig().legacyLevels);
    REQUIRE(synth.getResources().getSynthConfig().sustainCancelsRelease);
}

TEST_CASE("[Instrument switch] Lowering the slot count stops the oldest instruments at the next load")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    for (unsigned i = 0; i < numSlots; ++i) {
        synth.noteOn(0, 60 + static_cast<int>(i), 100);
        renderPeak(synth);
        REQUIRE(synth.loadSfzString(testFile(absl::StrCat("switch_", i, ".sfz")), sineFile));
    }

    synth.noteOn(0, 70, 100);
    renderPeak(synth);
    REQUIRE(synth.getNumRetiringInstruments() == static_cast<int>(numSlots));

    // Only the instrument that this load replaces keeps playing out
    setRetiring(synth, "/retiring/instruments", 1);
    REQUIRE(synth.loadSfzString(testFile("switch_saw.sfz"), sawFile));
    renderPeak(synth);
    REQUIRE(synth.getNumRetiringInstruments() == 1);
    REQUIRE(synth.getNumActiveVoices() == 1);
    synth.noteOff(0, 70, 0);
    renderFor(synth, 0.1f);
    REQUIRE(synth.getNumActiveVoices() == 0);
}
