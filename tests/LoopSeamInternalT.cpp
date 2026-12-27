// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/Synth.h"
#include "sfizz/Voice.h"
#include "TestHelpers.h"
#include "Catch.h"
#include <cstdint>
#include <limits>
#include <vector>

TEST_CASE("[Loop seam] Reads across the seam after billions of loop restarts")
{
    // A 1-frame loop played at the maximum rate restarts about 2^24 times per
    // block, so the restart count passes 2^32 within 300 blocks. It saturates
    // instead of wrapping around, which could land on 0 and make the voice
    // read the frame before the loop again as if it never wrapped.
    TempDir dir { "sfizz_loop_seam" };
    constexpr int kSampleRate = 44100;
    // Full-scale content around the looped frame, which shows if it is read
    std::vector<float> frames;
    for (int i = 0; i < 64; ++i)
        frames.push_back((i % 2) ? 0.9f : -0.9f);

    frames[10] = 0.5f;
    REQUIRE(writeMonoFloatWav(dir.path / "looped.wav", frames, kSampleRate));
    constexpr int blockSize = 1024;
    constexpr int numBlocks = 300;
    sfz::Synth synth;
    synth.setSampleRate(kSampleRate);
    synth.setSamplesPerBlock(blockSize);
    REQUIRE(synth.loadSfzString(dir.path / "looped.sfz",
        "<region> sample=looped.wav loop_mode=loop_continuous loop_start=10 loop_end=10"
        " sample_quality=2 pitch_keycenter=0 pitch_keytrack=1200 transpose=127"
        " amp_veltrack=0 ampeg_attack=0 ampeg_sustain=100"));
    synth.noteOn(0, 60, 127);
    const auto output = renderLeftChannel(synth, numBlocks * blockSize);

    // Past the first block, the voice plays the looped frame and nothing else
    const float expected = output[blockSize];
    REQUIRE(expected != 0.0f);
    for (int i = blockSize; i < numBlocks * blockSize; ++i) {
        INFO("frame " << i);
        REQUIRE(output[i] == Approx(expected).margin(1e-6f));
    }

    REQUIRE(synth.getNumActiveVoices() == 1);
    REQUIRE(synth.getVoiceView(0)->getLoopRestarts() == std::numeric_limits<uint32_t>::max());
}
