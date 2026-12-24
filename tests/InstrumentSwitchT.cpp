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
#include <atomic>
#include <cmath>
#include <thread>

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

TEST_CASE("[Instrument switch] A load is refused while all the replaced instruments still play")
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
    REQUIRE(!synth.loadSfzString(testFile("switch_saw.sfz"), sawFile));

    // Nothing changed
    REQUIRE(synth.getNumRegions() == 1);
    REQUIRE(currentVoices(synth) == 1);
    REQUIRE(synth.getNumActiveVoices() == numVoices);

    // Once an old instrument has ended, there is room again
    synth.noteOff(0, 60, 0);
    renderFor(synth, 0.1f);
    REQUIRE(synth.loadSfzString(testFile("switch_saw.sfz"), sawFile));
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
    REQUIRE(!synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    REQUIRE(synth.getNumActiveVoices() == 2);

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

    // A load is only refused when the replaced instruments fill every slot
    REQUIRE(numLoaded > 0);
    REQUIRE(synth.getNumActiveVoices() == 0);
}

TEST_CASE("[Instrument switch] A load works right after all sound off, with every slot taken")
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
    REQUIRE(!synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));

    synth.allSoundOff();
    REQUIRE(synth.getNumRetiringInstruments() == 0);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));

    // Same through the all-notes-off CC
    synth.noteOn(0, 60, 100);
    renderPeak(synth);
    REQUIRE(synth.loadSfzString(testFile("switch_saw.sfz"), sawFile));
    synth.noteOn(0, 62, 100);
    renderPeak(synth);
    REQUIRE(!synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    synth.cc(0, 123, 0);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
}
