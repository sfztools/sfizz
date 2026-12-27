// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <algorithm>
#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <vector>

// The assertions of Catch are not for several threads, so the threads count
// their failures and do not use api::Synth, which has some.

using SynthPtr = std::unique_ptr<sfizz_synth_t, api::Deleter>;

/// Renders some blocks, and returns whether they sound, with finite frames
static bool sounds(const SynthPtr& synth, int numBlocks)
{
    float peak = 0.0f;
    std::vector<float> left(1024), right(1024);
    float* channels[] { left.data(), right.data() };
    for (int i = 0; i < numBlocks; ++i) {
        sfizz_render_block(synth.get(), channels, 2, 1024);
        if (!api::allFinite(left) || !api::allFinite(right))
            return false;

        peak = std::max({ peak, api::peak(left), api::peak(right) });
    }

    return peak > 0.01f;
}

template <class F>
static int numFailures(int numThreads, F&& run)
{
    std::atomic<int> failures { 0 };
    std::vector<std::thread> threads;
    for (int i = 0; i < numThreads; ++i)
        threads.emplace_back([&failures, &run, i] {
            if (!run(i))
                ++failures;
        });

    for (std::thread& thread : threads)
        thread.join();

    return failures;
}

TEST_CASE("[Concurrency] Multiple synths render concurrently without interference", "[threads]") // #1403
{
    // What the synths share: the background threads, the random generator, the
    // SIMD dispatch table, the interpolator tables and the silence wavetable.
    // Without TSan this only catches gross errors (crashes, deadlocks, corruption).
    REQUIRE( numFailures(4, [](int thread) {
        const SynthPtr synth { sfizz_create_synth() };
        const bool loaded = sfizz_load_string(synth.get(), "concurrent.sfz", R"(
            <region> sample=*saw lokey=60 hikey=63
            fil_type=lpf_2p cutoff=2000 resonance=5
            ampeg_attack=0.001 ampeg_sustain=100 ampeg_release=0.01
        )");
        sfizz_send_note_on(synth.get(), 0, 60 + thread, 100);
        const bool played = sounds(synth, 50);
        sfizz_send_note_off(synth.get(), 0, 60 + thread, 0);
        return loaded && played && sounds(synth, 10);
    }) == 0 );
}

TEST_CASE("[Concurrency] Synths constructed and destroyed concurrently", "[threads]") // #1403
{
    // For the initialization of the SIMD dispatch and interpolator tables
    REQUIRE( numFailures(8, [](int) {
        for (int i = 0; i < 20; ++i) {
            const SynthPtr synth { sfizz_create_synth() };
            const bool loaded = sfizz_load_string(synth.get(), "concurrent_init.sfz", "<region> sample=*sine key=60");
            sfizz_send_note_on(synth.get(), 0, 60, 100);
            if (!loaded || !sounds(synth, 1))
                return false;
        }
        return true;
    }) == 0 );
}
