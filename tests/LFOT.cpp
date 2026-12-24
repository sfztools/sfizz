// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "DataHelpers.h"
#include "TestHelpers.h"
#include "sfizz/Synth.h"
#include "sfizz/Instrument.h"
#include "sfizz/LFO.h"
#include "sfizz/Region.h"
#include "sfizz/MidiState.h"
#include "sfizz/SfzHelpers.h"
#include "sfizz/modulations/ModMatrix.h"
#include "Catch.h"

using namespace sfz::literals;

static bool computeLFO(DataPoints& dp, const fs::path& sfzPath, double sampleRate, size_t numFrames)
{
    sfz::Synth synth;
    sfz::Resources& resources = synth.getResources();

    if (!synth.loadSfzFile(sfzPath))
        return false;

    if (synth.getNumRegions() != 1)
        return false;

    size_t bufferSize = static_cast<size_t>(synth.getSamplesPerBlock());

    const std::vector<sfz::LFODescription>& desc = synth.getRegionView(0)->lfos;
    size_t numLfos = desc.size();
    std::vector<std::unique_ptr<sfz::LFO>> lfos(numLfos);

    for (size_t l = 0; l < numLfos; ++l) {
        sfz::LFO* lfo = new sfz::LFO(resources);
        lfos[l].reset(lfo);
        lfo->setSampleRate(sampleRate);
        lfo->configure(&desc[l], synth.getInstrument().modulations->modMatrix);
    }

    std::vector<float> outputMemory(numLfos * numFrames);

    for (size_t l = 0; l < numLfos; ++l) {
        lfos[l]->start(0);
    }

    std::vector<absl::Span<float>> lfoOutputs(numLfos);
    for (size_t l = 0; l < numLfos; ++l) {
        lfoOutputs[l] = absl::MakeSpan(&outputMemory[l * numFrames], numFrames);
        for (size_t i = 0, currentFrames; i < numFrames; i += currentFrames) {
            currentFrames = std::min(numFrames - i, bufferSize);
            lfos[l]->process(lfoOutputs[l].subspan(i, currentFrames));
        }
    }

    dp.rows = numFrames;
    dp.cols = numLfos + 1;
    dp.data.reset(new float[dp.rows * dp.cols]);

    for (size_t i = 0; i < numFrames; ++i) {
        dp(i, 0) = i / sampleRate;
        for (size_t l = 0; l < numLfos; ++l)
            dp(i, 1 + l) = lfoOutputs[l][i];
    }

    return true;
}

double meanSquareError(const float* a, const float* b, size_t count, size_t step)
{
    double sum = 0;
    for (size_t i = 0; i < count; ++i) {
        double diff = a[i * step] - b[i * step];
        sum += diff * diff;
    }
    return sum / count;
}

static constexpr double mseThreshold = 1e-3;

TEST_CASE("[LFO] Waves")
{
    DataPoints ref;
    REQUIRE(load_txt_file(ref, testDir("lfo/lfo_waves_reference.dat")));

    DataPoints cur;
    REQUIRE(computeLFO(cur, testDir("lfo/lfo_waves.sfz"), 100.0, ref.rows));

    REQUIRE(ref.rows == cur.rows);
    REQUIRE(ref.cols == cur.cols);

    for (size_t l = 1; l < cur.cols; ++l) {
        double mse = meanSquareError(&ref.data[l], &cur.data[l], ref.rows, ref.cols);
        REQUIRE(mse < mseThreshold);
    }
}

TEST_CASE("[LFO] Subwave")
{
    DataPoints ref;
    REQUIRE(load_txt_file(ref, testDir("lfo/lfo_subwave_reference.dat")));

    DataPoints cur;
    REQUIRE(computeLFO(cur, testDir("lfo/lfo_subwave.sfz"), 100.0, ref.rows));

    REQUIRE(ref.rows == cur.rows);
    REQUIRE(ref.cols == cur.cols);

    for (size_t l = 1; l < cur.cols; ++l) {
        double mse = meanSquareError(&ref.data[l], &cur.data[l], ref.rows, ref.cols);
        REQUIRE(mse < mseThreshold);
    }
}

TEST_CASE("[LFO] Fade and delay")
{
    DataPoints ref;
    REQUIRE(load_txt_file(ref, testDir("lfo/lfo_fade_and_delay_reference.dat")));

    DataPoints cur;
    REQUIRE(computeLFO(cur, testDir("lfo/lfo_fade_and_delay.sfz"), 100.0, ref.rows));

    REQUIRE(ref.rows == cur.rows);
    REQUIRE(ref.cols == cur.cols);

    for (size_t l = 1; l < cur.cols; ++l) {
        double mse = meanSquareError(&ref.data[l], &cur.data[l], ref.rows, ref.cols);
        REQUIRE(mse < mseThreshold);
    }
}

TEST_CASE("[LFO] Advancing an LFO leaves it where processing it would")
{
    // A modulation which nobody reads moves its LFO on with advance(): once
    // read again, the LFO must give what it would have if it had run all along
    const double sampleRate = 1000.0;
    const size_t blockSize = 64;
    const size_t numBlocks = 40;
    const size_t numSkipped = 13;

    sfz::Synth synth;
    sfz::Resources& resources = synth.getResources();
    REQUIRE(synth.loadSfzString(fs::current_path() / "tests/TestFiles/lfo_advance.sfz", R"(
        <region> sample=*sine
        lfo1_freq=3.3 lfo1_wave=1 lfo1_delay=0.1 lfo1_fade=0.5
        lfo2_freq=1.7 lfo2_wave=3 lfo2_phase=0.3
        lfo2_wave2=6 lfo2_ratio2=2.5 lfo2_scale2=0.5
        lfo3_freq=2 lfo3_steps=4 lfo3_step1=0.1 lfo3_step2=0.5 lfo3_step3=-0.3 lfo3_step4=1
        lfo4_freq=5 lfo4_wave=12
    )"));
    REQUIRE(synth.getNumRegions() == 1);

    const std::vector<sfz::LFODescription>& desc = synth.getRegionView(0)->lfos;
    REQUIRE(desc.size() == 4);

    for (size_t l = 0; l < desc.size(); ++l) {
        CAPTURE(l);
        sfz::LFO processed(resources);
        sfz::LFO advanced(resources);
        for (sfz::LFO* lfo : { &processed, &advanced }) {
            lfo->setSampleRate(sampleRate);
            lfo->configure(&desc[l], synth.getInstrument().modulations->modMatrix);
            lfo->start(0);
        }

        const bool sampleAndHold = desc[l].sub[0].wave == sfz::LFOWave::RandomSH;
        std::vector<float> expected(blockSize), actual(blockSize);
        for (size_t b = 0; b < numBlocks; ++b) {
            CAPTURE(b);
            processed.process(absl::MakeSpan(expected));
            if (b < numSkipped) {
                // A sample-and-hold is not a function of the frames alone
                REQUIRE(advanced.advance(blockSize) == !sampleAndHold);
                if (sampleAndHold)
                    advanced.process(absl::MakeSpan(actual));

                continue;
            }

            advanced.process(absl::MakeSpan(actual));
            if (!sampleAndHold)
                REQUIRE(actual == expected);
        }
    }
}

TEST_CASE("[LFO] Advancing an LFO with constant rate and phase modulation")
{
    // A static CC offset on the rate or phase, set_cc for instance, is
    // constant over the block: advance() moves the LFO on, folding the rate
    // offset into the base frequency as generatePhase() does. A CC which
    // moves during the block is varying: advance() declines and the cycle is
    // processed in full.
    const double sampleRate = 1000.0;
    const size_t blockSize = 64;
    const size_t numBlocks = 40;
    const size_t numSkipped = 13;
    const size_t movingBlock = 5;

    sfz::Synth synth;
    sfz::Resources& resources = synth.getResources();
    REQUIRE(synth.loadSfzString(fs::current_path() / "tests/TestFiles/lfo_advance_modulated.sfz", R"(
        <control> set_cc112=25
        <region> sample=*sine
        lfo1_freq=3.3 lfo1_wave=1 lfo1_delay=0.1 lfo1_fade=0.5 lfo1_freq_oncc112=7
        lfo2_freq=1.7 lfo2_wave=3 lfo2_phase_oncc112=1
        lfo3_freq=2.9 lfo3_wave=5 lfo3_freq_oncc112=7
    )"));
    REQUIRE(synth.getNumRegions() == 1);
    renderOneBlock(synth);

    sfz::MidiState& midiState = resources.getMidiState();
    REQUIRE(midiState.getCCValue(112) == 25_norm);

    const std::vector<sfz::LFODescription>& desc = synth.getRegionView(0)->lfos;
    REQUIRE(desc.size() == 3);

    sfz::ModMatrix& modMatrix = synth.getInstrument().modulations->modMatrix;
    const NumericId<sfz::Region> regionId = synth.getRegionView(0)->getId();
    const NumericId<sfz::Voice> voiceId(0);

    for (size_t l = 0; l < desc.size(); ++l) {
        CAPTURE(l);
        sfz::LFO processed(resources);
        sfz::LFO advanced(resources);
        for (sfz::LFO* lfo : { &processed, &advanced }) {
            lfo->setSampleRate(sampleRate);
            lfo->configure(&desc[l], synth.getInstrument().modulations->modMatrix);
            lfo->start(0);
        }

        std::vector<float> expected(blockSize), actual(blockSize);
        for (size_t b = 0; b < numBlocks; ++b) {
            CAPTURE(b);
            // The CC moves in the middle of this block for the last LFO:
            // its rate modulation is varying, and advance() must decline
            const bool movingCc = (l == 2 && b == movingBlock);
            if (movingCc)
                midiState.ccEvent(blockSize / 2, 112, 100_norm, false);

            modMatrix.beginCycle(blockSize);
            modMatrix.beginVoice(voiceId, regionId, 1.0f);

            processed.process(absl::MakeSpan(expected));

            bool moved = false;
            if (b < numSkipped) {
                moved = advanced.advance(blockSize);
                REQUIRE(moved == !movingCc);
            }

            if (b >= numSkipped || !moved) {
                advanced.process(absl::MakeSpan(actual));
                REQUIRE(actual == expected);
            }

            modMatrix.endVoice();
            modMatrix.endCycle();
            midiState.advanceTime(blockSize);
        }
    }
}
