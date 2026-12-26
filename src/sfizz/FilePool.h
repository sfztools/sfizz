// SPDX-License-Identifier: BSD-2-Clause

// Copyright (c) 2019-2020, Paul Ferrand, Andrea Zanellato
// All rights reserved.

// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:

// 1. Redistributions of source code must retain the above copyright notice, this
//    list of conditions and the following disclaimer.
// 2. Redistributions in binary form must reproduce the above copyright notice,
//    this list of conditions and the following disclaimer in the documentation
//    and/or other materials provided with the distribution.

// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
// ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
// WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
// DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR
// ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
// (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
// LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
// ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
// (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
// SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

#pragma once
#include "Config.h"
#include "Defaults.h"
#include "RTSemaphore.h"
#include "AudioBuffer.h"
#include "AudioSpan.h"
#include "FileId.h"
#include "FileMetadata.h"
#include "FileSource.h"
#include "Filesystem.h"
#include "utility/Debug.h"
#include "utility/LeakDetector.h"
#include "utility/MemoryHelpers.h"
#include <absl/container/flat_hash_map.h>
#include <absl/hash/hash.h>
#include <absl/types/optional.h>
#include <absl/types/span.h>
#include <atomic_queue/atomic_queue.h>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <future>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

class ThreadPool;

namespace sfz {

class Logger;

using FileAudioBuffer = AudioBuffer<float, 2, config::defaultAlignment,
                                    sfz::config::excessFileFrames, sfz::config::excessFileFrames>;

struct FileInformation {
    int64_t end { Default::sampleEnd };
    int64_t loopStart { Default::loopStart };
    int64_t loopEnd { Default::loopEnd };
    bool hasLoop { false };
    double sampleRate { config::defaultSampleRate };
    int numChannels { 0 };
    int rootKey { 0 };
    absl::optional<WavetableInfo> wavetable;
};

struct FileCacheKey {
    // What FileSource::identity() gives, or null for the embedded samples. The
    // sample data keeps its source, so no other source can have the same
    // identity while the data is alive.
    const void* sourceIdentity { nullptr };
    fs::path path;
    bool reverse { false };
    uint64_t fileSize { 0 };
    int64_t version { 0 };

    bool operator==(const FileCacheKey& other) const noexcept
    {
        return reverse == other.reverse
            && fileSize == other.fileSize
            && version == other.version
            && sourceIdentity == other.sourceIdentity
            && path == other.path;
    }

    template <typename H>
    friend H AbslHashValue(H h, const FileCacheKey& key)
    {
        return H::combine(std::move(h), key.sourceIdentity, key.path.native(), key.reverse, key.fileSize, key.version);
    }
};

/**
 * @brief Immutable metadata and preloaded prefix for a sample file, together
 * with its thread-safe streaming and garbage-collection state.
 *
 * Always heap-allocated and owned via std::shared_ptr<FileData>.
 */
struct FileData {
    enum class Status { Preloaded, Streaming, Done, GarbageCollecting };

    FileData(std::shared_ptr<const FileSource> source, FileCacheKey key,
             FileAudioBuffer preloaded, FileInformation info, bool fullyLoaded);

    FileData(const FileData&) = delete;
    FileData& operator=(const FileData&) = delete;
    FileData(FileData&&) = delete;
    FileData& operator=(FileData&&) = delete;

    AudioSpan<const float> getData() const noexcept
    {
        ASSERT(readerCount.load(std::memory_order_relaxed) > 0);
        // seq_cst pairs with FileDataHolder's readerCount.fetch_add(1, seq_cst)
        // and collectGarbage()'s seq_cst CAS + readerCount.load(seq_cst) so a
        // voice never reads fileData that the GC is about to free on weakly
        // ordered architectures (e.g. ARM).
        const Status st = status.load(std::memory_order_seq_cst);
        if (st == Status::Streaming || st == Status::Done) {
            const size_t avail = availableFrames.load(std::memory_order_acquire);
            if (avail > preloadedData.getNumFrames())
                return makeConstSpan(fileData, avail);
        }

        return makeConstSpan(preloadedData, preloadedData.getNumFrames());
    }

    // Immutable after construction (safe to read from any thread without locking).
    // The data streams from the source, which is null for the embedded samples.
    const std::shared_ptr<const FileSource> source;
    const FileCacheKey key;
    const std::string displayPath;
    const FileAudioBuffer preloadedData;
    const FileInformation information;
    const bool fullyLoaded { false };

    // Streaming and GC state.
    FileAudioBuffer fileData {};
    std::atomic<Status> status { Status::Preloaded };
    std::atomic<size_t> availableFrames { 0 };
    std::atomic<int> readerCount { 0 };
    // Steady-clock nanoseconds since epoch; written before readerCount drops.
    std::atomic<int64_t> lastViewerLeftNs { 0 };

    LEAK_DETECTOR(FileData);

private:
    static AudioSpan<const float> makeConstSpan(const FileAudioBuffer& buf, size_t numFrames) noexcept
    {
        std::array<const float*, config::maxChannels> ptrs {};
        const size_t numChannels = buf.getNumChannels();
        for (size_t i = 0; i < numChannels; ++i)
            ptrs[i] = buf.channelReader(i);

        return AudioSpan<const float>(ptrs, numChannels, 0, numFrames);
    }
};

using FileDataPtr = std::shared_ptr<FileData>;

/**
 * @brief Real-time safe RAII reader handle that pins a FileData's streamed
 * buffer against background garbage collection while a voice reads it.
 */
class FileDataHolder {
public:
    FileDataHolder() = default;
    FileDataHolder(const FileDataHolder&) = delete;
    FileDataHolder& operator=(const FileDataHolder&) = delete;
    FileDataHolder(FileDataHolder&& other) noexcept
        : data(other.data)
    {
        other.data = nullptr;
    }

    FileDataHolder& operator=(FileDataHolder&& other) noexcept
    {
        if (this == &other)
            return *this;

        reset();
        this->data = other.data;
        other.data = nullptr;
        return *this;
    }

    FileDataHolder(FileData* data) noexcept
        : data(data)
    {
        if (!data)
            return;

        // seq_cst pairs with collectGarbage()'s seq_cst CAS + readerCount check.
        data->readerCount.fetch_add(1, std::memory_order_seq_cst);
    }

    void reset() noexcept
    {
        if (!data)
            return;

        const auto now = std::chrono::steady_clock::now().time_since_epoch();
        const int64_t ns = std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
        data->lastViewerLeftNs.store(ns, std::memory_order_release);
        data->readerCount.fetch_sub(1, std::memory_order_acq_rel);
        data = nullptr;
    }

    ~FileDataHolder()
    {
        ASSERT(!data || data->readerCount.load(std::memory_order_relaxed) > 0);
        reset();
    }

    FileData& operator*() noexcept { return *data; }
    const FileData& operator*() const noexcept { return *data; }
    FileData* operator->() noexcept { return data; }
    const FileData* operator->() const noexcept { return data; }
    explicit operator bool() const noexcept { return data != nullptr; }

private:
    FileData* data { nullptr };
    LEAK_DETECTOR(FileDataHolder);
};

class FileLoader;

/**
 * @brief Thread-safe, stateless (per-synth) sample cache, background streaming
 * engine, and background garbage collector.
 *
 * Preloaded/cached sample ownership lives in FileDataPtr (std::shared_ptr<FileData>)
 * held by regions; FilePool only retains weak_ptrs for cross-load and cross-synth
 * deduplication. Per-load state lives in FileLoader.
 */
class FilePool {
public:
    /**
     * @brief Build a pool, which starts its threads unless @p useThreads is false.
     *
     * Without threads nothing can stream, so the loaders of the pool load every
     * sample in full. The garbage is collected each time a FileLoader is made.
     */
    explicit FilePool(bool useThreads = config::useThreads);
    ~FilePool();

    FilePool(const FilePool&) = delete;
    FilePool& operator=(const FilePool&) = delete;

    /**
     * @brief Return the process-wide shared FilePool, creating it on demand.
     */
    static std::shared_ptr<FilePool> sharedInstance();

    /**
     * @brief Acquire a reader handle on @p fileData and queue background
     * streaming if it is not yet fully loaded. Real-time safe when @p canLoadNow
     * is false.
     *
     * @param fileData the sample data handle held by the region
     * @param canLoadNow when true and the queue is full, stream on the calling
     *                   thread (used during freewheeling renders only)
     * @param logger optional synth logger for queue/streaming diagnostics
     */
    FileDataHolder getFilePromise(const FileDataPtr& fileData,
                                  bool canLoadNow = false,
                                  const std::shared_ptr<Logger>& logger = {}) noexcept;

    /**
     * @brief Wait for all queued and active background streaming jobs to finish.
     */
    void waitForBackgroundLoading() noexcept;

    /**
     * @brief Mark a synth as entering freewheeling mode (suspends background GC).
     */
    void beginFreeWheeling() noexcept;

    /**
     * @brief Mark a synth as leaving freewheeling mode (wakes background GC
     * when the last freewheeling synth exits). Real-time safe.
     */
    void endFreeWheeling() noexcept;

    /**
     * @brief Take a reference on sample data which the regions stop using, and
     * drop it in collectGarbage() once no region and no voice has it. The
     * audio thread can then drop its own references without freeing the data.
     * Not real-time safe.
     */
    void releaseWhenUnused(FileDataPtr data);

    /**
     * @brief Release streamed buffers for idle files, drop the replaced sample
     * data that nothing uses anymore (see releaseWhenUnused()), and prune expired cache
     * entries. Safe to call from any non-RT thread (also run periodically by
     * the background garbage thread, if the pool has threads).
     */
    void collectGarbage() noexcept;

    /**
     * @brief Assign the current thread a priority appropriate for background
     * sample file processing.
     */
    void raiseCurrentThreadPriority() noexcept;

    /**
     * @brief Number of live (non-expired) entries currently in the cache.
     */
    size_t getNumCachedFiles() const noexcept;

    /**
     * @brief Whether the pool streams the samples from background threads.
     */
    bool usesThreads() const noexcept { return threadPool_ != nullptr; }

private:
    friend class FileLoader;

    // With exactSize, data with more frames than asked for is not reused: it
    // stays with those who have it, and the new one takes its place in the cache
    FileDataPtr findCached(const FileCacheKey& key, uint32_t minFrames, bool requireFull = false, bool exactSize = false) const;
    FileDataPtr publishCached(FileDataPtr data, bool exactSize = false);

    struct QueuedFileData {
        QueuedFileData() noexcept = default;
        QueuedFileData(std::weak_ptr<FileData> data, std::weak_ptr<Logger> logger) noexcept
            : data(std::move(data))
            , logger(std::move(logger))
        {
        }

        std::weak_ptr<FileData> data;
        std::weak_ptr<Logger> logger;
    };

    static constexpr unsigned queueCapacity = 1024;
    using FileQueue = atomic_queue::AtomicQueue2<QueuedFileData, queueCapacity>;
    aligned_unique_ptr<FileQueue> filesToLoad_;

    void dispatchingJob() noexcept;
    bool dispatchQueuedFile() noexcept;
    void garbageJob() noexcept;
    void loadingJob(const QueuedFileData& queued) noexcept;
    void streamFile(const FileDataPtr& data, Logger* logger) noexcept;

    std::atomic<int> freewheelingCount_ { 0 };
    std::atomic<bool> dispatchFlag_ { true };
    std::atomic<bool> garbageFlag_ { true };
    std::atomic<bool> priorityWarningLogged_ { false };
    RTSemaphore dispatchBarrier_;
    RTSemaphore semGarbageBarrier_;

    std::mutex loadingJobsMutex_;
    std::vector<std::future<void>> loadingJobs_;

    mutable std::mutex cacheMutex_;
    absl::flat_hash_map<FileCacheKey, std::weak_ptr<FileData>> cache_;

    std::mutex lastUsedMutex_;
    std::vector<std::weak_ptr<FileData>> lastUsedFiles_;

    std::mutex replacedMutex_;
    std::vector<FileDataPtr> replacedFiles_;

    // Null when the pool does not use threads.
    std::shared_ptr<ThreadPool> threadPool_;
    // Started at the end of the constructor, once every member they use exists.
    std::thread dispatchThread_;
    std::thread garbageThread_;

    LEAK_DETECTOR(FilePool);
};

/**
 * @brief Short-lived, per-load sample loader living on the control thread.
 *
 * Owns only per-load configuration (file source, root directory, preload size,
 * RAM loading flag, and embedded <sample> buffers) with no hidden scratch caches so that
 * FilePool itself remains completely free of per-synth or per-load state.
 */
class FileLoader {
public:
    FileLoader(FilePool& pool,
               fs::path rootDirectory,
               uint32_t preloadSize,
               bool ramBased,
               absl::flat_hash_map<FileId, FileDataPtr> embeddedSamples = {},
               Logger* logger = nullptr,
               std::shared_ptr<const FileSource> source = FileSource::fileSystem());

    FileLoader(const FileLoader&) = delete;
    FileLoader& operator=(const FileLoader&) = delete;

    /**
     * @brief Decode an embedded <sample> buffer into a fully loaded,
     * instrument-local FileData that is never inserted into FilePool's cache.
     */
    static FileDataPtr loadFromMemory(const FileId& id,
                                      absl::Span<const char> bytes,
                                      Logger* logger = nullptr) noexcept;

    /**
     * @brief Check that the sample exists under rootDirectory, falling back to
     * a case-insensitive search. Updates @p filename if resolved with new casing.
     */
    bool checkSample(std::string& filename) const noexcept;

    /**
     * @brief Check that a sample exists, embedded or in the file source, updating @p fileId
     * if resolved with different casing.
     */
    bool checkSampleId(FileId& fileId) const noexcept;

    /**
     * @brief Load a sample into a FileDataPtr, reusing FilePool's cache when a
     * compatible entry already exists.
     *
     * Loads at least (maxOffset + preloadSize) frames, or the entire file when
     * ramBased or @p forceFull is true (or the file carries wavetable metadata,
     * or the pool does not use threads).
     *
     * With @p exactSize, a cached entry with more frames is not reused, to
     * free memory when the preload size goes down.
     */
    FileDataPtr loadFile(const FileId& fileId,
                         uint32_t maxOffset = 0,
                         bool forceFull = false,
                         bool exactSize = false) noexcept;

private:
    absl::optional<FileCacheKey> resolveKey(const FileId& fileId) const noexcept;

    FilePool& pool_;
    fs::path rootDirectory_;
    uint32_t preloadSize_;
    bool ramBased_;
    absl::flat_hash_map<FileId, FileDataPtr> embeddedSamples_;
    Logger* logger_ { nullptr };
    std::shared_ptr<const FileSource> source_;
};

} // namespace sfz
