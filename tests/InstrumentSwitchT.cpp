// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/FilePool.h"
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
#include <chrono>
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

// Play a short note and return the samples that it started
std::vector<std::string> samplesOfNote(sfz::Synth& synth, int key)
{
    synth.noteOn(0, key, 100);
    std::vector<std::string> samples = playingSamples(synth);
    synth.noteOff(1, key, 0);
    synth.allSoundOff();
    return samples;
}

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

// Play a note, and return the left channel
std::vector<float> playNote(sfz::Synth& synth)
{
    synth.noteOn(0, 60, 100);
    std::vector<float> output;
    sfz::AudioBuffer<float> buffer { 2, blockSize };
    for (int block = 0; block < 20; ++block) {
        synth.renderBlock(buffer);
        output.insert(output.end(), buffer.getConstSpan(0).begin(), buffer.getConstSpan(0).end());
    }
    return output;
}

TEST_CASE("[Instrument switch] A file sounds the same if the sample rate changes before or after the load")
{
    for (const char* opcodes : { "cutoff=800", "eq1_freq=500 eq1_gain=12", "lfo01_freq=5 lfo01_pitch=30", "pitcheg_attack=0.05 pitcheg_depth=1200" }) {
        CAPTURE(opcodes);
        const std::string text = absl::StrCat("<region> sample=*saw ", opcodes);
        std::vector<float> outputs[2];
        for (const bool before : { false, true }) {
            sfz::Synth synth;
            synth.setSamplesPerBlock(blockSize);
            if (before)
                synth.setSampleRate(96000.0f);

            REQUIRE(synth.loadSfzString(testFile("switch_rate.sfz"), text));
            if (!before)
                synth.setSampleRate(96000.0f);

            outputs[before] = playNote(synth);
        }

        // Not in the macro, which would print all of it
        const bool same = outputs[0] == outputs[1];
        REQUIRE(same);
    }
}

TEST_CASE("[Instrument switch] The sample rate and the block size change while another thread loads")
{
    std::string text = R"(
        <control> hint_min_samplerate=60000
        <region> sample=*saw key=60 cutoff=800 fil_type=lpf_2p lfo01_freq=5 lfo01_pitch=30 effect1=50
        <effect> type=lofi bus=fx1 bitred=20 decim=10 fx1tomain=100
        <effect> type=eq bus=main eq1_freq=500 eq1_gain=6
    )";
    // Long enough to load for the changes to come at any time of it
    for (int i = 0; i < 2000; ++i)
        absl::StrAppend(&text, "<region> sample=*sine key=", i % 60, " lfo01_freq=2 lfo01_volume=3\n");

    // More voices than at first, for setNumVoices() to make some
    constexpr int numVoices = sfz::config::numVoices * 2;
    constexpr float sampleRate = 44100.0f;

    sfz::Synth reference;
    reference.setSampleRate(sampleRate);
    reference.setSamplesPerBlock(blockSize);
    reference.setNumVoices(numVoices);
    REQUIRE(reference.loadSfzString(testFile("switch_rate.sfz"), text));
    const std::vector<float> expected = playNote(reference);

    for (int i = 0; i < 20; ++i) {
        sfz::Synth synth;
        std::atomic<bool> loaded { false };
        std::atomic<bool> loading { false };
        bool ok = false;
        std::thread loader([&]() {
            loading.store(true);
            ok = synth.loadSfzString(testFile("switch_rate.sfz"), text);
            synth.setNumVoices(numVoices);
            loaded.store(true);
        });
        while (!loading.load())
            std::this_thread::yield();

        // The last change comes at another time of the load for each synth, and
        // for some of them after it
        for (int change = 0; change < i && !loaded.load(); ++change) {
            synth.setSampleRate(change % 2 ? 22050.0f : 96000.0f);
            synth.setSamplesPerBlock(change % 2 ? 64 : 1024);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }

        synth.setSampleRate(sampleRate);
        synth.setSamplesPerBlock(blockSize);
        loader.join();
        REQUIRE(ok);
        // Not in the macro, which would print all of it
        const bool same = playNote(synth) == expected;
        REQUIRE(same);

        // The voices that setNumVoices() added have the new settings too
        const auto& instrument = synth.getInstrument();
        REQUIRE(instrument.settingsPerVoice.sampleRate == sampleRate);
        REQUIRE(instrument.settingsPerVoice.samplesPerBlock == blockSize);
        REQUIRE(instrument.oversampling == 2);
        for (auto voice = instrument.voiceManager.cbegin(); voice != instrument.voiceManager.cend(); ++voice)
            REQUIRE(voice->getSampleRate() == sampleRate);
    }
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

namespace {

// Render a note, call `change` in the middle of it, and return the whole output
template <class F>
std::vector<float> renderAcrossChange(const std::string& file, F&& change)
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    synth.enableFreeWheeling(); // Waits for the samples, so that the output is the same each time
    synth.setPreloadSize(1024);
    REQUIRE(synth.loadSfzString(testFile("live_change.sfz"), file));
    return renderBlocks(synth, [&](sfz::Synth& s, int block) {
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

TEST_CASE("[Live settings] Changing the number of voices or the preload size does not change the playing notes")
{
    for (const std::string& file : liveChangeFiles) {
        INFO(file);
        const auto expected = renderAcrossChange(file, [](sfz::Synth&) {});
        REQUIRE(*std::max_element(expected.begin(), expected.end()) > 0.01f);
        CHECK(renderAcrossChange(file, [](sfz::Synth& s) { s.setNumVoices(100); }) == expected);
        CHECK(renderAcrossChange(file, [](sfz::Synth& s) { s.setNumVoices(8); }) == expected);
        CHECK(renderAcrossChange(file, [](sfz::Synth& s) { s.setPreloadSize(4096); }) == expected);
        CHECK(renderAcrossChange(file, [](sfz::Synth& s) { s.setPreloadSize(256); }) == expected);
        CHECK(renderAcrossChange(file, [](sfz::Synth& s) {
            for (int i = 1; i < 100; ++i) {
                s.setNumVoices(i);
                s.setPreloadSize(static_cast<uint32_t>(100 * i));
            }
        }) == expected);
    }
}

TEST_CASE("[Live settings] New notes follow the new number of voices")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    synth.setNumVoices(4);
    REQUIRE(synth.loadSfzString(testFile("switch_sine.sfz"), sineFile));
    const auto numPlaying = [&synth]() {
        int count = 0;
        for (const sfz::Voice* voice : synth.getActiveVoices())
            count += !voice->offedOrFree();

        return count;
    };
    const auto playNotes = [&synth](int first, int last) {
        for (int key = first; key < last; ++key)
            synth.noteOn(0, key, 100);
    };

    playNotes(20, 30);
    REQUIRE(numPlaying() == 4);
    renderFor(synth, 0.1f);

    // Several changes before the audio thread sees one
    synth.setNumVoices(8);
    synth.setNumVoices(2);
    synth.setNumVoices(20);
    playNotes(30, 60);
    REQUIRE(numPlaying() == 20);
    renderFor(synth, 0.1f);
    REQUIRE(numPlaying() == 20);
    REQUIRE(synth.getNumVoiceSlots() == 50);

    // With less, the notes stay, and each new one takes the place of another
    synth.setNumVoices(2);
    renderFor(synth, 0.1f);
    REQUIRE(numPlaying() == 20);
    playNotes(60, 70);
    REQUIRE(numPlaying() == 20);
    renderFor(synth, 0.1f);

    // Once they have ended, the limit is the new one
    for (int key = 0; key < 128; ++key)
        synth.noteOff(0, key, 0);

    renderFor(synth, 0.1f);
    REQUIRE(synth.getNumActiveVoices() == 0);
    playNotes(60, 70);
    REQUIRE(numPlaying() == 2);
    // The choked voices take no more than the overflow voices
    REQUIRE(currentVoices(synth) <= 6);
}

TEST_CASE("[Live settings] A load before the audio thread runs has the new number of voices and preload size")
{
    if (!sfz::config::useThreads)
        SKIP("Nothing streams without threads");

    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    synth.setPreloadSize(512);
    const std::string file = "<region> sample=looped_flute.wav";
    REQUIRE(synth.loadSfzString(testFile("live_1.sfz"), file));
    renderOneBlock(synth);

    const auto check = [&synth](int numVoices, size_t preloadSize) {
        renderOneBlock(synth);
        CHECK(synth.getInstrument().voiceManager.getNumRequiredVoices() == numVoices);
        CHECK(synth.getVoiceView(numVoices - 1) != nullptr);
        CHECK(synth.getVoiceView(numVoices) == nullptr);
        CHECK(synth.getRegionView(0)->sampleData->preloadedData.getNumFrames() == preloadSize);
    };

    SECTION("The changes come before the load")
    {
        synth.setNumVoices(90);
        synth.setPreloadSize(1024);
        REQUIRE(synth.loadSfzString(testFile("live_2.sfz"), file));
        check(90, 1024);
    }

    SECTION("The changes come after the load")
    {
        REQUIRE(synth.loadSfzString(testFile("live_2.sfz"), file));
        synth.setNumVoices(90);
        synth.setPreloadSize(1024);
        check(90, 1024);
    }

    SECTION("The changes come before and after the load")
    {
        synth.setNumVoices(80);
        synth.setPreloadSize(2048);
        REQUIRE(synth.loadSfzString(testFile("live_2.sfz"), file));
        synth.setNumVoices(90);
        synth.setPreloadSize(256);
        check(90, 256);
    }

    SECTION("The preload size goes back before the audio thread runs")
    {
        synth.setPreloadSize(2048);
        synth.setPreloadSize(512);
        check(sfz::config::numVoices, 512);
    }

    SECTION("The sample rate changes before the audio thread runs")
    {
        synth.setNumVoices(90);
        synth.setSampleRate(96000);
        check(90, 512);
        CHECK(synth.getVoiceView(89)->getSampleRate() == 96000.0f);
    }
}

TEST_CASE("[Live settings] The keyswitch and the changes made to the regions stay")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(testFile("live_keyswitch.sfz"), R"(
        <global> sw_lokey=36 sw_hikey=37 sw_default=36 key=60
        <region> sw_last=36 sample=*sine
        <region> sw_last=37 sample=looped_flute.wav
    )"));
    synth.noteOn(0, 37, 100);
    synth.noteOff(0, 37, 0);
    sfz::Client client(nullptr);
    sfizz_arg_t args[1];
    args[0].f = 0.5f;
    synth.dispatchMessage(client, 0, "/region1/pan", "f", args);
    renderOneBlock(synth);
    const float pan = synth.getRegionView(1)->pan;
    REQUIRE(pan != 0.0f);

    synth.setNumVoices(100);
    synth.setPreloadSize(1024);
    synth.noteOn(0, 60, 100);
    REQUIRE(playingSamples(synth) == std::vector<std::string> { "looped_flute.wav" });
    REQUIRE(synth.getRegionView(1)->pan == pan);
}

TEST_CASE("[Live settings] The settings change while another thread renders")
{
    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    const std::string files[] = {
        "<control> hint_stealing=envelope_and_age <region> sample=looped_flute.wav ampeg_release=0.05 cutoff=500",
        "<region> sample=kick.wav ampeg_release=0.05 <region> sample=looped_flute.wav trigger=release offset=100",
    };
    REQUIRE(synth.loadSfzString(testFile("live_threaded_0.sfz"), files[0]));

    std::atomic<bool> running { true };
    std::atomic<int> numBlocks { 0 };
    std::thread audio([&]() {
        sfz::AudioBuffer<float> buffer { 2, blockSize };
        for (int block = 0; running.load(); ++block) {
            synth.noteOn(10, 40 + block % 40, 100);
            synth.noteOff(blockSize / 2, 40 + (block + 20) % 40, 0);
            synth.renderBlock(buffer);
            numBlocks.store(block + 1);
        }

        synth.allSoundOff();
        synth.renderBlock(buffer);
    });

    sfz::FilePool& filePool = synth.getResources().getFilePool();
    for (int i = 0; i < 200; ++i) {
        synth.setNumVoices(1 + (i * 37) % 200);
        synth.setPreloadSize(static_cast<uint32_t>(128 << (i % 5)));
        if (i % 20 == 19)
            synth.loadSfzString(testFile(absl::StrCat("live_threaded_", (i / 20) % 2, ".sfz")), files[(i / 20) % 2]);

        // As the background thread does every few seconds
        filePool.collectGarbage();

        const int target = numBlocks.load() + (i % 3);
        while (numBlocks.load() < target)
            std::this_thread::yield();
    }

    running.store(false);
    audio.join();
    REQUIRE(synth.getNumActiveVoices() == 0);
}

TEST_CASE("[Reload] The keyswitch that the player chose stays")
{
    using Samples = std::vector<std::string>;
    const std::string path = testFile("reload_keyswitch.sfz");
    const std::string regions = R"(
        <region> sw_last=36 key=60 sample=*sine
        <region> sw_last=37 key=60 sample=*saw
        <region> sw_last=38 key=60 sample=*triangle
    )";
    const std::string from36 = "<global> sw_default=36 " + regions;
    const std::string from38 = "<global> sw_default=38 " + regions;

    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(path, from36));
    CHECK(samplesOfNote(synth, 60) == Samples { "*sine" });

    SECTION("Without a choice, the new default applies")
    {
        REQUIRE(synth.loadSfzString(path, from38));
        CHECK(samplesOfNote(synth, 60) == Samples { "*triangle" });
    }

    SECTION("The choice wins over the default, over several reloads")
    {
        synth.noteOn(0, 37, 100);
        synth.noteOff(1, 37, 0);
        REQUIRE(synth.loadSfzString(path, from36));
        CHECK(samplesOfNote(synth, 60) == Samples { "*saw" });
        // The audio thread never sees the first of these
        REQUIRE(synth.loadSfzString(path, from36));
        REQUIRE(synth.loadSfzString(path, from38));

        std::vector<std::string> messages;
        sfz::Client client(&messages);
        client.setReceiveCallback(&simpleMessageReceiver);
        synth.dispatchMessage(client, 0, "/sw/last/current", "", nullptr);
        CHECK(messages == std::vector<std::string> { "/sw/last/current,i : { 37 }" });
        CHECK(samplesOfNote(synth, 60) == Samples { "*saw" });

        // The next keyswitch replaces it
        synth.noteOn(0, 36, 100);
        CHECK(samplesOfNote(synth, 60) == Samples { "*sine" });
    }

    SECTION("Choosing the default counts as a choice")
    {
        synth.noteOn(0, 36, 100);
        REQUIRE(synth.loadSfzString(path, from38));
        CHECK(samplesOfNote(synth, 60) == Samples { "*sine" });
    }

    SECTION("A version without the keyswitch uses its default")
    {
        synth.noteOn(0, 37, 100);
        REQUIRE(synth.loadSfzString(path, R"(
            <global> sw_default=36
            <region> sw_last=36 key=60 sample=*sine
            <region> sw_last=38 key=60 sample=*triangle
        )"));
        CHECK(samplesOfNote(synth, 60) == Samples { "*sine" });

        // The keyswitch is back
        REQUIRE(synth.loadSfzString(path, from36));
        CHECK(samplesOfNote(synth, 60) == Samples { "*saw" });
    }

    SECTION("A version which fails to load does not lose it")
    {
        synth.noteOn(0, 37, 100);
        REQUIRE(!synth.loadSfzString(path, "<regoin> sample=*sine"));
        renderPeak(synth);
        REQUIRE(synth.loadSfzString(path, from36));
        CHECK(samplesOfNote(synth, 60) == Samples { "*saw" });
    }

    SECTION("Another file starts from its default")
    {
        synth.noteOn(0, 37, 100);
        REQUIRE(synth.loadSfzString(testFile("other_keyswitch.sfz"), from38));
        CHECK(samplesOfNote(synth, 60) == Samples { "*triangle" });
        REQUIRE(synth.loadSfzString(path, from36));
        CHECK(samplesOfNote(synth, 60) == Samples { "*sine" });
    }
}

TEST_CASE("[Reload] The regions follow the held keys and the previous note")
{
    using Samples = std::vector<std::string>;
    const std::string path = testFile("reload_held_keys.sfz");
    const std::string text = R"(
        <region> sw_down=36 key=60 sample=*sine
        <region> sw_up=36 key=60 sample=*saw
        <region> sw_previous=62 key=61 sample=*triangle
    )";

    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(path, text));
    synth.noteOn(0, 36, 100);
    CHECK(samplesOfNote(synth, 60) == Samples { "*sine" });

    REQUIRE(synth.loadSfzString(path, text));
    CHECK(samplesOfNote(synth, 60) == Samples { "*sine" });
    REQUIRE(synth.loadSfzString(testFile("other_held_keys.sfz"), text));
    CHECK(samplesOfNote(synth, 60) == Samples { "*sine" });
    synth.noteOff(0, 36, 0);
    CHECK(samplesOfNote(synth, 60) == Samples { "*saw" });

    synth.noteOn(0, 62, 100);
    REQUIRE(synth.loadSfzString(testFile("other_held_keys.sfz"), text));
    CHECK(samplesOfNote(synth, 61) == Samples { "*triangle" });
}

TEST_CASE("[Reload] The round robins carry on")
{
    using Samples = std::vector<std::string>;
    const std::string path = testFile("reload_round_robin.sfz");
    const std::string regions = R"(
        <group> lokey=60 hikey=61 seq_length=3
        <region> seq_position=1 sample=*sine
        <region> seq_position=2 sample=*saw
        <region> seq_position=3 sample=*triangle
    )";

    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(path, regions));
    CHECK(samplesOfNote(synth, 60) == Samples { "*sine" });

    SECTION("Same regions")
    {
        REQUIRE(synth.loadSfzString(path, regions));
        CHECK(samplesOfNote(synth, 61) == Samples { "*saw" });
        REQUIRE(synth.loadSfzString(path, regions));
        CHECK(samplesOfNote(synth, 60) == Samples { "*triangle" });
        CHECK(samplesOfNote(synth, 60) == Samples { "*sine" });
    }

    SECTION("More regions before, and notes out of the range")
    {
        samplesOfNote(synth, 59);
        samplesOfNote(synth, 62);
        REQUIRE(synth.loadSfzString(path, "<region> key=20 sample=*noise " + regions));
        CHECK(samplesOfNote(synth, 60) == Samples { "*saw" });
    }

    SECTION("Another file starts from the first position")
    {
        REQUIRE(synth.loadSfzString(testFile("other_round_robin.sfz"), regions));
        CHECK(samplesOfNote(synth, 60) == Samples { "*sine" });
    }
}
