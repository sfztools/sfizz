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
#include "SIMDHelpers.h"
#include "SpinMutex.h"
#include "LoggerMixin.h"
#include "utility/Timing.h"
#include "utility/LeakDetector.h"
#include "utility/MemoryHelpers.h"
#include "Filesystem.h"
#include <absl/container/flat_hash_map.h>
#include <absl/types/optional.h>
#include <absl/strings/string_view.h>
#include <atomic_queue/atomic_queue.h>
#include <atomic>
#include <chrono>
#include <thread>
#include <future>
#include <memory>
class ThreadPool;

namespace sfz {
using FileAudioBuffer = AudioBuffer<float, 2, config::defaultAlignment,
                                    sfz::config::excessFileFrames, sfz::config::excessFileFrames>;
using FileAudioBufferPtr = std::shared_ptr<FileAudioBuffer>;

struct FileInformation {
    int64_t end { Default::sampleEnd };
    int64_t maxOffset { 0 };
    int64_t loopStart { Default::loopStart };
    int64_t loopEnd { Default::loopEnd };
    bool hasLoop { false };
    double sampleRate { config::defaultSampleRate };
    int numChannels { 0 };
    int rootKey { 0 };
    absl::optional<WavetableInfo> wavetable;
};

// Strict C++11 disallows member initialization if aggregate initialization is to be used...
struct FileData
{
    enum class Status { Invalid, Preloaded, Streaming, Done, GarbageCollecting };
    FileData() = default;
    FileData(FileAudioBuffer preloaded, FileInformation info)
    : preloadedData(std::move(preloaded)), information(std::move(info))
    {

    }
    AudioSpan<const float> getData()
    {
        ASSERT(readerCount > 0);
        if (status != Status::GarbageCollecting && availableFrames > preloadedData.getNumFrames())
            return AudioSpan<const float>(fileData).first(availableFrames);
        else
            return AudioSpan<const float>(preloadedData);
    }

    FileData(const FileData& other) = delete;
    FileData& operator=(const FileData& other) = delete;
    FileData(FileData&& other)
    {
        ASSERT(other.readerCount == 0); // Probably should not be moving this...
        information = std::move(other.information);
        preloadedData = std::move(other.preloadedData);
        fileData = std::move(other.fileData);
        preloadCallCount = other.preloadCallCount;
        availableFrames = other.availableFrames.load();
        lastViewerLeftAt = other.lastViewerLeftAt;
        status = other.status.load();
        fullyLoaded = other.fullyLoaded;
    }
    FileData& operator=(FileData&& other)
    {
        ASSERT(other.readerCount == 0); // Probably should not be moving this...
        information = std::move(other.information);
        preloadedData = std::move(other.preloadedData);
        fileData = std::move(other.fileData);
        preloadCallCount = other.preloadCallCount;
        availableFrames = other.availableFrames.load();
        lastViewerLeftAt = other.lastViewerLeftAt;
        status = other.status.load();
        fullyLoaded = other.fullyLoaded;
        return *this;
    }

    /**
     * @brief Replace the preloaded data, along with what describes it.
     * Only for a file data that nothing reads.
     */
    void setPreloadedData(FileAudioBuffer data, uint32_t maxOffset, bool fully) noexcept
    {
        preloadedData = std::move(data);
        information.maxOffset = maxOffset;
        fullyLoaded = fully;
    }

    FileAudioBuffer preloadedData;
    FileInformation information;
    FileAudioBuffer fileData {};
    int preloadCallCount { 0 };
    std::atomic<Status> status { Status::Invalid };
    bool fullyLoaded { false };
    std::atomic<size_t> availableFrames { 0 };
    std::atomic<int> readerCount { 0 };
    std::chrono::time_point<std::chrono::high_resolution_clock> lastViewerLeftAt;

    LEAK_DETECTOR(FileData);
};


class FileDataHolder {
public:
    FileDataHolder() = default;
    FileDataHolder(const FileDataHolder&) = delete;
    FileDataHolder& operator=(const FileDataHolder&) = delete;
    FileDataHolder(FileDataHolder&& other)
    {
        this->data = other.data;
        other.data = nullptr;
    }
    FileDataHolder& operator=(FileDataHolder&& other)
    {
        this->data = other.data;
        other.data = nullptr;
        return *this;
    }
    FileDataHolder(FileData* data) : data(data)
    {
        if (!data)
            return;

        data->readerCount += 1;
    }
    void reset()
    {
        if (!data)
            return;

        data->readerCount -= 1;
        data->lastViewerLeftAt = highResNow();
        data = nullptr;
    }
    ~FileDataHolder()
    {
        ASSERT(!data || data->readerCount > 0);
        reset();
    }
    FileData& operator*() { return *data; }
    FileData* operator->() { return data; }
    explicit operator bool() const { return data != nullptr; }
private:
    FileData* data { nullptr };
    LEAK_DETECTOR(FileDataHolder);
};

/**
 * @brief This is a singleton-designed class that holds all the preloaded data
 * as well as functions to request new file data and collect the file handles to
 * close after they are read.
 *
 * This object caches the file data that was already preloaded in case it is
 * asked again by a region using the same sample. In this situation, both
 * regions have a handle on the same preloaded data.
 *
 * The file request is immediately served using the preloaded data. A promise is
 * then provided to the voice that requested the file, and the file loading
 * happens in the background. The file is read in chunks, and the promise
 * contains a counter for the frames that are loaded. When the voice dies it releases its handle on the
 * promise, which should decrease the  reference count to 1. A garbage
 * collection thread then runs regularly to clear the memory of all file handles
 * with a reference count of 1.
 */


class FilePool : public LoggerMixin {
public:
    using FileMap = absl::flat_hash_map<FileId, FileData*>;

    class Staging;

    /**
     * @brief Start reading files for an instrument that is built while
     * another one plays. Not on the audio thread, which may keep reading
     * the pool. No load or other staging may run concurrently.
     *
     * Until endStaging(), preloadFile() and loadFile() fill copies of the
     * file maps instead of the maps the audio thread reads. A file that
     * needs a longer preload gets a new file data: the one the audio thread
     * may be reading is never changed.
     *
     * The sequence for a switch is:
     * - beginStaging(), then read the files of the new instrument;
     * - endStaging() on the control thread;
     * - commitStaging() on the audio thread, which swaps the maps in;
     * - destroy the staging on the control thread once nothing reads the
     *   old maps anymore: after the commit it holds them.
     *
     * Destroying a staging before endStaging() drops what was read.
     */
    std::unique_ptr<Staging> beginStaging();
    /**
     * @brief Stop staging files and keep what was read, ready to commit.
     */
    void endStaging(Staging& staging);
    /**
     * @brief Swap the staged maps in. Audio thread, wait-free.
     * The staging then holds the previous maps.
     */
    void commitStaging(Staging& staging) noexcept;
    /**
     * @brief Whether preloadFile() and loadFile() currently read files into
     * a staging rather than into the maps the audio thread reads.
     */
    bool stagingNewFiles() const noexcept { return staging_ != nullptr; }

    /**
     * @brief Construct a new File Pool object.
     *
     * This creates the background threads based on config::numBackgroundThreads
     * as well as the garbage collection thread.
     */
    FilePool();

    ~FilePool();
    /**
     * @brief Set the root directory from which to search for files to load
     *
     * On Windows the directory is stored with the extended-length prefix so
     * that sample paths beyond MAX_PATH can be used without further wrapping.
     *
     * @param directory
     */
    void setRootDirectory(const fs::path& directory)
    {
        rootDirectory = extendedLengthPath(directory);
        readFileInformation.clear();
    }
    /**
     * @brief Get the number of preloaded sample files
     *
     * @return size_t
     */
    size_t getNumPreloadedSamples() const noexcept { return preloadedFiles.size() + loadedFiles.size(); }

    /**
     * @brief Get metadata information about a file.
     *
     * A file's header is read once until forgetReadFileInformation() or clear(),
     * so that the regions of a load which share a file read it once.
     *
     * Unless @p readPreloadData is false, the initial preload chunk is read
     * during the same file open and stored in the preloaded files, so that a
     * later preloadFile() call does not need to re-open the file.
     *
     * @param fileId
     * @param readPreloadData whether to also read the initial preload chunk
     * @return absl::optional<FileInformation>
     */
    absl::optional<FileInformation> getFileInformation(const FileId& fileId, bool readPreloadData = true) noexcept;

    /**
     * @brief Forget the file headers read by getFileInformation(), at the end of a load.
     */
    void forgetReadFileInformation()
    {
        readFileInformation.clear();
        readPreloadBuffers.clear();
    }

    /**
     * @brief Preload a file with the proper offset bounds
     *
     * @param fileId
     * @param maxOffset the maximum offset to consider for preloading. The total preloaded
     *                  size will be preloadSize + offset
     * @return true if the preloading went fine
     * @return false if something went wrong ()
     */
    bool preloadFile(const FileId& fileId, uint32_t maxOffset) noexcept;

    /**
     * @brief Load a file and return its information. The file pool will store this
     * data for future requests so use this function responsibly.
     *
     * @param fileId
     * @return A handle on the file data
     */
    FileDataHolder loadFile(const FileId& fileId) noexcept;

    /**
     * @brief Load a file from RAM and return its information. The file pool will store\
     * this data for future requests so use this function responsibly.
     *
     * @param fileId
     * @param data
     * @return A handle on the file data
     */
    FileDataHolder loadFromRam(const FileId& fileId, const std::vector<char>& data) noexcept;

    /**
     * @brief Check that the sample exists. If not, try to find it in a case insensitive way.
     *
     * @param filename the sample filename; may be updated by the method
     * @return true if the sample exists or was updated properly
     * @return false if no sample was found even with a case insensitive search
     */
    bool checkSample(std::string& filename) const noexcept;

    /**
     * @brief Check that the sample exists. If not, try to find it in a case insensitive way.
     *
     * @param fileId the sample file identifier; may be updated by the method
     * @return true if the sample exists or was updated properly
     * @return false if no sample was found even with a case insensitive search
     */
    bool checkSampleId(FileId& fileId) const noexcept;

    /**
     * @brief Clear all preloaded files.
     *
     */
    void clear();

    /**
     * @brief Reset the number of preloadFile counts for each sample.
     */
    void resetPreloadCallCounts() noexcept;

    /**
     * @brief Clear all files with a preload call count of 0.
     */
    void removeUnusedPreloadedData() noexcept;

    /**
     * @brief Get a handle on a file, which triggers background loading
     *
     * @param fileId the file to preload
     * @param canLoadNow when the loading queue is full, load the file on the
     *                   calling thread instead of playing only its preloaded
     *                   part. Freewheeling renders use this, so that with
     *                   `waitForBackgroundLoading` a voice always plays the
     *                   whole file. It may read the disk: never set it on a
     *                   real-time thread.
     * @return FileDataHolder a file data handle
     */
    FileDataHolder getFilePromise(const std::shared_ptr<FileId>& fileId, bool canLoadNow = false) noexcept;
    /**
     * @brief Change the preloading size. This will trigger a full
     * reload of all samples, so don't call it on the audio thread.
     *
     * @param preloadSize
     */
    void setPreloadSize(uint32_t preloadSize) noexcept;
    /**
     * @brief Get the current preload size.
     *
     * @return uint32_t
     */
    uint32_t getPreloadSize() const noexcept;
    /**
     * @brief Empty the file loading queues without actually loading
     * the files. All promises will be unfulfilled. Don't call this
     * method on the audio thread as it will spinlock.
     *
     */
    void emptyFileLoadingQueues() noexcept
    {
        // nothing to do in this implementation,
        // deleting the region and its sample ID take care of it
    }
    /**
     * @brief Wait for the background loading to finish for all promises
     * in the queue.
     */
    void waitForBackgroundLoading() noexcept;
    /**
     * @brief Assign the current thread a priority which is appropriate
     * for background sample file processing.
     */
    void raiseCurrentThreadPriority() noexcept;
    /**
     * @brief Change whether all samples are loaded in ram.
     * This will trigger a purge and reloading.
     *
     * @param loadInRam
     */
    void setRamLoading(bool loadInRam) noexcept;
    /**
     * @brief Whether all samples are loaded in ram.
     */
    bool getRamLoading() const noexcept { return loadInRam; }
    /**
     * @brief Prepares unused data to be freed on a background thread.
     * This should be called regularly by the Synth, otherwise memory
     * risk building up.
     */
    void triggerGarbageCollection() noexcept;
private:
    absl::optional<sfz::FileInformation> checkExistingFileInformation(const FileId& fileId) noexcept;
    fs::path samplePath(const std::string& filename) const;
    fs::path rootDirectory;

    bool loadInRam { config::loadInRam };
    uint32_t preloadSize { config::preloadSize };

    // Signals
    std::atomic<bool> dispatchFlag { true };
    std::atomic<bool> garbageFlag { true };
    std::atomic<bool> priorityWarningLogged_ { false };
    RTSemaphore dispatchBarrier;
    RTSemaphore semGarbageBarrier;

    // Structures for the background loaders
    struct QueuedFileData
    {
        QueuedFileData() noexcept {}
        QueuedFileData(std::weak_ptr<FileId> id, FileData* data) noexcept
        : id(id), data(data) {}
        std::weak_ptr<FileId> id;
        FileData* data { nullptr };
    };

    using FileQueue = atomic_queue::AtomicQueue2<QueuedFileData, config::maxVoices>;
    aligned_unique_ptr<FileQueue> filesToLoad;

    void dispatchingJob() noexcept;
    /**
     * @brief Pop one file from the loading queue and start its loading job.
     * Must be called with `loadingJobsMutex` held.
     *
     * @return true if a file was popped from the queue
     */
    bool dispatchQueuedFile() noexcept;
    void garbageJob() noexcept;
    void loadingJob(const QueuedFileData& data) noexcept;
    /**
     * @brief Load the rest of a preloaded file into its file data, unless
     * another job loads it or has loaded it already.
     */
    void streamFile(const FileId& id, FileData& data) noexcept;
    std::mutex loadingJobsMutex;
    std::vector<std::future<void>> loadingJobs;
    // Started at the end of the constructor, once every member they use exists
    std::thread dispatchThread;
    std::thread garbageThread;

    SpinMutex garbageAndLastUsedMutex;
    std::vector<FileId> lastUsedFiles;
    std::vector<FileAudioBuffer> garbageToCollect;

    std::shared_ptr<ThreadPool> threadPool;

    // Preloaded data
    // The maps read on the audio thread. The file data they point to is owned
    // by `fileStorage`, so that its address never changes: voices and loading
    // jobs keep raw pointers to it, and a staging can swap in new maps.
    FileMap preloadedFiles;
    FileMap loadedFiles;
    // Owns every file data; only touched outside of the audio thread
    std::vector<std::unique_ptr<FileData>> fileStorage;
    // The maps that preloadFile() and loadFile() fill: the live ones, or the
    // maps of the staging being prepared
    FileMap* preloadTarget_ { &preloadedFiles };
    FileMap* loadTarget_ { &loadedFiles };
    Staging* staging_ { nullptr };

    void dropStaging(Staging& staging) noexcept;
    // Stores a new file data, read by one more region, and lists it in `map`
    FileData* addFileData(FileMap& map, const FileId& fileId, FileAudioBuffer buffer,
        const FileInformation& information, bool fullyLoaded);
    void freeUnreferencedFileData();
    // The headers read by getFileInformation() during a load
    absl::flat_hash_map<FileId, FileInformation> readFileInformation;
    // Preload chunks read by getFileInformation() during the same file open,
    // moved into preloadedFiles by preloadFile(). Cleared with the headers.
    absl::flat_hash_map<FileId, FileAudioBuffer> readPreloadBuffers;
    LEAK_DETECTOR(FilePool);
};

/**
 * @brief Files read by FilePool::beginStaging(), owned by the caller.
 */
class FilePool::Staging {
public:
    ~Staging() { if (pool_ != nullptr) pool_->dropStaging(*this); }
    Staging(const Staging&) = delete;
    Staging& operator=(const Staging&) = delete;

private:
    friend class FilePool;
    explicit Staging(FilePool& pool) : pool_(&pool) {}
    // Set until endStaging(), to drop what was read if destroyed before
    FilePool* pool_ { nullptr };
    FileMap preloadedFiles;
    FileMap loadedFiles;
    // File data read by this staging, until they join the pool's storage
    std::vector<std::unique_ptr<FileData>> newData;
};
}
