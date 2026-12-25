// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "Catch.h"
#include "sfizz/FilePool.h"
#include "sfizz/Logger.h"
#include "sfizz/Resources.h"
#include "sfizz/Synth.h"
#include "TestHelpers.h"
#include <SpinMutex.h>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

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

TEST_CASE("[Concurrency] Control thread FileLoader and RT thread FilePool promises run concurrently")
{
    TempDir dirA { "sfizz_tsan_dir_a" };
    TempDir dirB { "sfizz_tsan_dir_b" };
    const fs::path editedWav = dirB.path / "dynamic.wav";
    REQUIRE(writeMonoFloatWav(dirA.path / "sample.wav", std::vector<float>(4096, 0.25f), 44100));
    REQUIRE(writeMonoFloatWav(editedWav, std::vector<float>(4096, 0.5f), 44100));

    sfz::FilePool pool;
    auto logger = std::make_shared<sfz::Logger>();
    logger->setBufferingEnabled(true);

    sfz::FileDataPtr activeStream;
    sfz::FileDataPtr activeRam;
    {
        sfz::FileLoader initLoader { pool, testFilesDir(), 512, false, {}, logger.get() };
        activeStream = initLoader.loadFile(sfz::FileId("looped_flute.wav"), 0);
        sfz::FileLoader ramLoader { pool, testFilesDir(), 512, true, {}, logger.get() };
        activeRam = ramLoader.loadFile(sfz::FileId("kick.wav"), 0);
    }
    REQUIRE(activeStream);
    REQUIRE(activeRam);

    std::atomic<bool> stop { false };
    std::atomic<int> failures { 0 };

    std::thread controlThread([&]() {
        std::vector<sfz::FileDataPtr> retained;
        for (int iter = 0; iter < 40; ++iter) {
            const uint32_t offset = static_cast<uint32_t>((iter % 4) * 256);
            {
                sfz::FileLoader loader { pool, testFilesDir(), 512, (iter % 5) == 0, {}, logger.get() };
                auto f = loader.loadFile(sfz::FileId("looped_flute.wav"), offset);
                if (!f || f->preloadedData.getNumFrames() == 0) {
                    ++failures;
                    break;
                }
                retained.push_back(std::move(f));
            }
            {
                sfz::FileLoader loaderA { pool, dirA.path, 256, false };
                sfz::FileLoader loaderB { pool, dirB.path, 256, false };
                auto a = loaderA.loadFile(sfz::FileId("sample.wav"), 0);
                auto b = loaderB.loadFile(sfz::FileId("dynamic.wav"), 0);
                if (!a || !b) {
                    ++failures;
                    break;
                }
                retained.push_back(std::move(a));
                retained.push_back(std::move(b));
            }

            if ((iter % 8) == 0) {
                const float val = (iter % 16 == 0) ? 0.5f : -0.5f;
                writeMonoFloatWav(editedWav, std::vector<float>(4096, val), 44100);
                std::error_code ec;
                const auto t = fs::last_write_time(editedWav, ec);
                if (!ec)
                    fs::last_write_time(editedWav, t + std::chrono::seconds(1), ec);
            }

            if (retained.size() > 12)
                retained.clear();

            pool.collectGarbage();
        }
        stop.store(true, std::memory_order_release);
    });

    std::vector<std::thread> rtThreads;
    for (int t = 0; t < 2; ++t) {
        rtThreads.emplace_back([&]() {
            while (!stop.load(std::memory_order_acquire)) {
                sfz::FileDataHolder h1 = pool.getFilePromise(activeStream, false, logger);
                sfz::FileDataHolder h2 = pool.getFilePromise(activeRam, false, logger);
                if (!h1 || !h2) {
                    ++failures;
                    return;
                }

                const auto s1 = h1->getData();
                const auto s2 = h2->getData();
                if (s1.getNumFrames() == 0 || s2.getNumFrames() == 0) {
                    ++failures;
                    return;
                }

                if (!std::isfinite(s1.getConstSpan(0)[0]) || !std::isfinite(s2.getConstSpan(0)[0])) {
                    ++failures;
                    return;
                }
            }
        });
    }

    controlThread.join();
    for (auto& rt : rtThreads)
        rt.join();

    pool.waitForBackgroundLoading();
    REQUIRE(failures.load() == 0);
}

TEST_CASE("[Concurrency] Streaming and garbage collection race stress")
{
    if (!sfz::config::useThreads)
        SKIP("Nothing streams without threads");

    sfz::FilePool pool;
    sfz::FileDataPtr data;
    {
        sfz::FileLoader loader { pool, testFilesDir(), 512, false };
        data = loader.loadFile(sfz::FileId("looped_flute.wav"), 0);
    }
    REQUIRE(data);
    REQUIRE(!data->fullyLoaded);

    std::atomic<bool> stop { false };
    std::atomic<int> failures { 0 };

    std::thread gcThread([&]() {
        while (!stop.load(std::memory_order_acquire)) {
            const auto oldNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count()
                - static_cast<int64_t>(10 * sfz::config::fileClearingPeriod) * 1000000000LL;
            data->lastViewerLeftNs.store(oldNs, std::memory_order_release);
            pool.collectGarbage();
        }
    });

    std::thread readerThread([&]() {
        for (int i = 0; i < 80; ++i) {
            sfz::FileDataHolder holder = pool.getFilePromise(data);
            if (!holder) {
                ++failures;
                break;
            }
            const auto span = holder->getData();
            if (span.getNumFrames() == 0) {
                ++failures;
                break;
            }
            if (!std::isfinite(span.getConstSpan(0)[0])) {
                ++failures;
                break;
            }
            if ((i % 10) == 0)
                pool.waitForBackgroundLoading();

            holder.reset();
        }
        stop.store(true, std::memory_order_release);
    });

    readerThread.join();
    gcThread.join();
    pool.waitForBackgroundLoading();
    REQUIRE(failures.load() == 0);
}

TEST_CASE("[Concurrency] Multiple loaders and readers share one FilePool safely")
{
    auto sharedPool = std::make_shared<sfz::FilePool>();
    std::atomic<int> failures { 0 };
    std::vector<std::thread> threads;

    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&, t]() {
            sfz::Resources res { sharedPool };
            res.getLogger().setBufferingEnabled(true);
            for (int iter = 0; iter < 25; ++iter) {
                const bool ramBased = ((iter + t) % 4) == 0;
                const uint32_t maxOffset = static_cast<uint32_t>((iter % 3) * 512);
                sfz::FileLoader loader {
                    res.getFilePool(), testFilesDir(), 512, ramBased, {}, res.getLoggerPtr().get()
                };
                sfz::FileDataPtr sample = loader.loadFile(sfz::FileId("looped_flute.wav"), maxOffset);
                if (!sample) {
                    ++failures;
                    return;
                }

                sfz::FileDataHolder holder = res.getFilePool().getFilePromise(
                    sample, false, res.getLoggerPtr());
                if (!holder) {
                    ++failures;
                    return;
                }

                const auto span = holder->getData();
                if (span.getNumFrames() == 0 || !std::isfinite(span.getConstSpan(0)[0])) {
                    ++failures;
                    return;
                }

                if ((iter % 7) == 0)
                    res.getFilePool().collectGarbage();
            }
        });
    }

    for (auto& th : threads)
        th.join();

    sharedPool->waitForBackgroundLoading();
    sharedPool->collectGarbage();
    REQUIRE(failures.load() == 0);
    REQUIRE(sharedPool->getNumCachedFiles() == 0);
}

