// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Catch.h"
#include "sfizz/Synth.h"
#include "TestHelpers.h"
#include <SpinMutex.h>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <vector>
#include <atomic>
#include <cmath>

TEST_CASE("[SpinMutex] Basic synchronization")
{
    constexpr size_t num_threads = 8;
    constexpr size_t num_iterations = 1000000;

    volatile size_t counter = 0;
    SpinMutex counter_mutex;

    std::thread threads[num_threads];

    volatile bool ready = false;
    std::condition_variable ready_cv;
    std::mutex ready_mtx;

    auto thread_run = [&]()
    {
        std::unique_lock<std::mutex> lock(ready_mtx);
        ready_cv.wait(lock, [&]() -> bool { return ready; });
        lock.unlock();

        for (size_t i = 0; i < num_iterations; ++i) {
            std::unique_lock<SpinMutex> lock(counter_mutex);
            ++counter;
        }
    };

    for (unsigned i = 0; i < num_threads; ++i)
        threads[i] = std::thread(thread_run);

    std::unique_lock<std::mutex> lock(ready_mtx);
    ready = true;
    ready_cv.notify_all();
    lock.unlock();

    for (unsigned i = 0; i < num_threads; ++i)
        threads[i].join();

    REQUIRE(counter == num_threads * num_iterations);
}

TEST_CASE("[Concurrency] Multiple synths render concurrently without interference")
{
    // Exercises the thread-safety fixes from 1919e10f:
    // - FilePool dispatch/garbage stop flags (atomic)
    // - Random::randomGenerator (thread_local)
    // - SIMD dispatch table (initialized once)
    // - Sinc interpolator tables (initialized once)
    // - Silence wavetable (thread-safe static)
    // - globalThreadPool weak_ptr (always under lock)
    //
    // Without TSan this cannot detect races directly, but it exercises the
    // code paths and would catch gross errors (crashes, deadlocks, corruption).

    constexpr int numThreads = 4;
    constexpr int numBlocks = 50;

    std::atomic<int> failures { 0 };
    std::vector<std::thread> threads;

    for (int t = 0; t < numThreads; ++t) {
        threads.emplace_back([&failures, t, numBlocks]() {
            sfz::Synth synth;
            synth.loadSfzString(testFile("concurrent.sfz"), R"(
                <region> sample=*saw key=60
                fil_type=lpf_2p cutoff=2000 resonance=5
                ampeg_attack=0.001 ampeg_sustain=100 ampeg_release=0.01
            )");
            synth.noteOn(0, 60 + t, 100);

            sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
            for (int block = 0; block < numBlocks; ++block) {
                synth.renderBlock(buffer);
                const auto left = buffer.getConstSpan(0);
                for (float v : left) {
                    if (!std::isfinite(v)) {
                        ++failures;
                        return;
                    }
                }
            }

            synth.noteOff(0, 60 + t, 0);
            for (int block = 0; block < 10; ++block)
                synth.renderBlock(buffer);
        });
    }

    for (auto& thread : threads)
        thread.join();

    REQUIRE(failures == 0);
}

TEST_CASE("[Concurrency] Synths constructed and destroyed concurrently")
{
    // Exercises the SIMD dispatch table and interpolator table initialization
    // being thread-safe (fixed in 1919e10f).

    constexpr int numThreads = 8;
    constexpr int numIterations = 20;

    std::atomic<int> failures { 0 };
    std::vector<std::thread> threads;

    for (int t = 0; t < numThreads; ++t) {
        threads.emplace_back([&failures, numIterations]() {
            for (int i = 0; i < numIterations; ++i) {
                sfz::Synth synth;
                synth.loadSfzString(testFile("concurrent_init.sfz"), R"(
                    <region> sample=*sine key=60
                )");
                synth.noteOn(0, 60, 100);

                sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
                synth.renderBlock(buffer);

                const auto left = buffer.getConstSpan(0);
                for (float v : left) {
                    if (!std::isfinite(v)) {
                        ++failures;
                        return;
                    }
                }
            }
        });
    }

    for (auto& thread : threads)
        thread.join();

    REQUIRE(failures == 0);
}
