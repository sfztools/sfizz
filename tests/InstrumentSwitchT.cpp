// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// What the C API does not show: the size of the preloaded data and the garbage
// collector. The other tests of the loads are in api/InstrumentSwitchT.cpp.

#include "sfizz/FilePool.h"
#include "sfizz/Synth.h"
#include "sfizz/Resources.h"
#include "sfizz/AudioBuffer.h"
#include "sfizz/Config.h"
#include "TestHelpers.h"
#include "Catch.h"
#include <absl/strings/str_cat.h>
#include <atomic>
#include <string>
#include <thread>

constexpr int blockSize = 256;

TEST_CASE("[Live settings] A load before the audio thread runs has the new preload size")
{
    if (!sfz::config::useThreads)
        SKIP("Nothing streams without threads");

    sfz::Synth synth;
    synth.setSamplesPerBlock(blockSize);
    synth.setPreloadSize(512);
    const std::string file = "<region> sample=looped_flute.wav";
    REQUIRE(synth.loadSfzString(testFile("live_1.sfz"), file));
    renderOneBlock(synth);

    const auto check = [&synth](size_t preloadSize) {
        renderOneBlock(synth);
        CHECK(synth.getRegionView(0)->sampleData->preloadedData.getNumFrames() == preloadSize);
    };

    SECTION("The changes come before the load")
    {
        synth.setPreloadSize(1024);
        REQUIRE(synth.loadSfzString(testFile("live_2.sfz"), file));
        check(1024);
    }

    SECTION("The changes come after the load")
    {
        REQUIRE(synth.loadSfzString(testFile("live_2.sfz"), file));
        synth.setPreloadSize(1024);
        check(1024);
    }

    SECTION("The changes come before and after the load")
    {
        synth.setPreloadSize(2048);
        REQUIRE(synth.loadSfzString(testFile("live_2.sfz"), file));
        synth.setPreloadSize(256);
        check(256);
    }

    SECTION("The preload size goes back before the audio thread runs")
    {
        synth.setPreloadSize(2048);
        synth.setPreloadSize(512);
        check(512);
    }

    SECTION("The sample rate changes before the audio thread runs")
    {
        synth.setSampleRate(96000);
        check(512);
    }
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
