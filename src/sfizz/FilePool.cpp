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

#include "FilePool.h"
#include "AudioBuffer.h"
#include "AudioReader.h"
#include "AudioSpan.h"
#include "Buffer.h"
#include "Config.h"
#include "Logger.h"
#include "utility/Debug.h"
#include "utility/SwapAndPop.h"
#include "utility/U8Strings.h"
#include <ThreadPool.h>
#include <absl/algorithm/container.h>
#include <absl/strings/match.h>
#include <algorithm>
#include <atomic_queue/defs.h>
#include <chrono>
#include <limits>
#include <memory>
#include <system_error>
#include <thread>
#if defined(_WIN32)
#include <windows.h>
#elif defined(__ANDROID__)
#include <cerrno>
#include <cstring>
#include <sys/resource.h>
#include <unistd.h>
#else
#include <pthread.h>
#endif

namespace {

constexpr sfz::LogSource kFilePoolLogSource { "filepool" };

std::weak_ptr<ThreadPool> globalThreadPoolWeakPtr;
std::mutex globalThreadPoolMutex;

std::shared_ptr<ThreadPool> globalThreadPool()
{
    // The weak pointer itself is not thread-safe, so every access must hold the lock.
    std::lock_guard<std::mutex> lock(globalThreadPoolMutex);
    std::shared_ptr<ThreadPool> threadPool = globalThreadPoolWeakPtr.lock();
    if (threadPool)
        return threadPool;

    unsigned numThreads = std::thread::hardware_concurrency();
    numThreads = (numThreads > 2) ? (numThreads - 2) : 1;
    threadPool.reset(new ThreadPool(numThreads));
    globalThreadPoolWeakPtr = threadPool;
    return threadPool;
}

std::weak_ptr<sfz::FilePool> globalFilePoolWeakPtr;
std::mutex globalFilePoolMutex;

template <typename R>
bool isFutureReady(std::future<R> const& f)
{
    return f.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

void readBaseFile(sfz::AudioReader& reader, sfz::FileAudioBuffer& output, uint32_t numFrames)
{
    output.reset();
    output.resize(numFrames);

    const unsigned channels = reader.channels();

    if (channels == 1) {
        output.addChannel();
        output.clear();
        reader.readNextBlock(output.channelWriter(0), numFrames);
    } else if (channels == 2) {
        output.addChannel();
        output.addChannel();
        output.clear();
        sfz::Buffer<float> tempReadBuffer { 2 * numFrames };
        reader.readNextBlock(tempReadBuffer.data(), numFrames);
        sfz::readInterleaved(tempReadBuffer, output.getSpan(0), output.getSpan(1));
    }
}

sfz::FileAudioBuffer readFromFile(sfz::AudioReader& reader, uint32_t numFrames)
{
    sfz::FileAudioBuffer baseBuffer;
    readBaseFile(reader, baseBuffer, numFrames);
    return baseBuffer;
}

void streamFromFile(sfz::AudioReader& reader, sfz::FileAudioBuffer& output, std::atomic<size_t>* filledFrames = nullptr)
{
    const auto numFrames = static_cast<size_t>(reader.frames());
    const auto numChannels = reader.channels();
    const auto chunkSize = static_cast<size_t>(sfz::config::fileChunkSize);

    output.reset();
    output.addChannels(reader.channels());
    output.resize(numFrames);
    output.clear();

    sfz::Buffer<float> fileBlock { chunkSize * numChannels };
    size_t inputFrameCounter { 0 };
    size_t outputFrameCounter { 0 };
    bool inputEof = false;

    while (!inputEof && inputFrameCounter < numFrames) {
        auto thisChunkSize = std::min(chunkSize, numFrames - inputFrameCounter);
        const auto numFramesRead = static_cast<size_t>(
            reader.readNextBlock(fileBlock.data(), thisChunkSize));
        if (numFramesRead == 0)
            break;

        if (numFramesRead < thisChunkSize) {
            inputEof = true;
            thisChunkSize = numFramesRead;
        }
        const auto outputChunkSize = thisChunkSize;

        for (size_t chanIdx = 0; chanIdx < numChannels; chanIdx++) {
            const auto outputChunk = output.getSpan(chanIdx).subspan(outputFrameCounter, outputChunkSize);
            for (size_t i = 0; i < thisChunkSize; ++i)
                outputChunk[i] = fileBlock[i * numChannels + chanIdx];
        }
        inputFrameCounter += thisChunkSize;
        outputFrameCounter += outputChunkSize;

        if (filledFrames != nullptr)
            filledFrames->fetch_add(outputChunkSize, std::memory_order_release);
    }
}

absl::optional<sfz::FileInformation> getReaderInformation(sfz::AudioReader* reader) noexcept
{
    // A file without frames has no end frame, nothing to play: the regions
    // using it are dropped.
    if (!reader || reader->frames() <= 0)
        return {};

    const unsigned channels = reader->channels();
    if (channels != 1 && channels != 2)
        return {};

    sfz::FileInformation returnedValue;
    returnedValue.end = static_cast<uint32_t>(reader->frames()) - 1;
    returnedValue.sampleRate = static_cast<double>(reader->sampleRate());
    returnedValue.numChannels = static_cast<int>(channels);

    // Check for instrument info
    sfz::InstrumentInfo instrumentInfo {};
    if (reader->getInstrumentInfo(instrumentInfo)) {
        returnedValue.rootKey = clamp<uint8_t>(instrumentInfo.basenote, 0, 127);
        if (reader->type() == sfz::AudioReaderType::Forward) {
            if (instrumentInfo.loop_count > 0) {
                returnedValue.hasLoop = true;
                returnedValue.loopStart = instrumentInfo.loops[0].start;
                returnedValue.loopEnd =
                    min(returnedValue.end, static_cast<int64_t>(instrumentInfo.loops[0].end - 1));
            }
        } else {
            // TODO loops ignored when reversed
            //   perhaps it can make use of SF_LOOP_BACKWARD?
        }
    }

    // Check for wavetable info
    sfz::WavetableInfo wt {};
    if (reader->getWavetableInfo(wt))
        returnedValue.wavetable = wt;

    return returnedValue;
}

int64_t steadyNowNs() noexcept
{
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
}

} // namespace

namespace sfz {

// =============================================================================
// FileData
// =============================================================================

FileData::FileData(FileCacheKey key,
                   FileAudioBuffer preloaded, FileInformation info, bool fullyLoaded)
    : key(std::move(key))
    , displayPath(u8EncodedString(this->key.path))
    , preloadedData(std::move(preloaded))
    , information(std::move(info))
    , fullyLoaded(fullyLoaded)
{
}

// =============================================================================
// FilePool
// =============================================================================

FilePool::FilePool()
    : filesToLoad_(alignedNew<FileQueue>())
    , threadPool_(globalThreadPool())
{
    loadingJobs_.reserve(config::maxVoices);
    lastUsedFiles_.reserve(config::maxVoices);
    dispatchThread_ = std::thread(&FilePool::dispatchingJob, this);
    garbageThread_ = std::thread(&FilePool::garbageJob, this);
}

FilePool::~FilePool()
{
    std::error_code ec;

    garbageFlag_.store(false, std::memory_order_release);
    semGarbageBarrier_.post(ec);
    garbageThread_.join();

    dispatchFlag_.store(false, std::memory_order_release);
    dispatchBarrier_.post(ec);
    dispatchThread_.join();

    std::lock_guard<std::mutex> guard { loadingJobsMutex_ };
    for (auto& job : loadingJobs_)
        job.wait();

    loadingJobs_.clear();
}

std::shared_ptr<FilePool> FilePool::sharedInstance()
{
    std::lock_guard<std::mutex> lock(globalFilePoolMutex);
    std::shared_ptr<FilePool> pool = globalFilePoolWeakPtr.lock();
    if (pool)
        return pool;

    pool = std::make_shared<FilePool>();
    globalFilePoolWeakPtr = pool;
    return pool;
}

size_t FilePool::getNumCachedFiles() const noexcept
{
    std::lock_guard<std::mutex> guard { cacheMutex_ };
    size_t count = 0;
    for (const auto& entry : cache_) {
        if (!entry.second.expired())
            ++count;
    }
    return count;
}

FileDataPtr FilePool::findCached(const FileCacheKey& key, uint32_t minFrames, bool requireFull, bool exactSize) const
{
    std::lock_guard<std::mutex> guard { cacheMutex_ };
    const auto it = cache_.find(key);
    if (it == cache_.end())
        return {};

    FileDataPtr data = it->second.lock();
    if (!data)
        return {};

    const size_t numFrames = data->preloadedData.getNumFrames();
    if (!data->fullyLoaded && (requireFull || numFrames < minFrames))
        return {};

    if (exactSize && !requireFull && numFrames > minFrames)
        return {};

    return data;
}

FileDataPtr FilePool::publishCached(FileDataPtr data, bool exactSize)
{
    if (!data)
        return {};

    const FileCacheKey& key = data->key;
    const size_t newFrames = data->preloadedData.getNumFrames();
    std::lock_guard<std::mutex> guard { cacheMutex_ };
    const auto it = cache_.find(key);
    if (it != cache_.end()) {
        if (FileDataPtr existing = it->second.lock()) {
            const size_t numFrames = existing->preloadedData.getNumFrames();
            const bool enough = existing->fullyLoaded
                || (!data->fullyLoaded && numFrames >= newFrames);
            if (enough && (!exactSize || numFrames <= newFrames))
                return existing;
        }
        it->second = data;
    } else {
        cache_.emplace(key, data);
    }

    return data;
}

FileDataHolder FilePool::getFilePromise(const FileDataPtr& fileData,
                                        bool canLoadNow,
                                        const std::shared_ptr<Logger>& logger) noexcept
{
    if (!fileData)
        return {};

    // Pin readerCount BEFORE inspecting status (pairs with collectGarbage's seq_cst CAS).
    FileDataHolder holder { fileData.get() };

    if (!fileData->fullyLoaded) {
        const auto status = fileData->status.load(std::memory_order_seq_cst);
        const bool needsLoading = status == FileData::Status::Preloaded
            || status == FileData::Status::GarbageCollecting;
        // Queue the file only if no loading job has taken it yet: a job for a file
        // already streaming or loaded returns at once, so queuing it again only
        // fills the queue.
        if (needsLoading) {
            QueuedFileData queuedData { fileData, logger };
            if (!filesToLoad_->try_push(std::move(queuedData))) {
                if (canLoadNow) {
                    streamFile(fileData, logger.get());
                } else if (logger) {
                    // Play from preloaded data rather than refusing the voice: the
                    // file is most likely queued already by an earlier promise.
                    logger->log(LogMessage::Warning, kFilePoolLogSource,
                        "Could not enqueue the file to load for %s (queue capacity %d)",
                        fileData->displayPath.c_str(),
                        static_cast<int>(filesToLoad_->capacity()));
                }
            } else {
                std::error_code ec;
                dispatchBarrier_.post(ec);
                ASSERT(!ec);
            }
        }
    }

    return holder;
}

void FilePool::loadingJob(const QueuedFileData& queued) noexcept
{
    raiseCurrentThreadPriority();

    FileDataPtr data = queued.data.lock();
    if (!data)
        return; // All instruments referencing this sample retired before the job ran.

    std::shared_ptr<Logger> logger = queued.logger.lock();
    streamFile(data, logger.get());
}

void FilePool::streamFile(const FileDataPtr& data, Logger* logger) noexcept
{
    std::error_code readError;
    AudioReaderPtr reader = createAudioReader(data->key.path, data->key.reverse, &readError);

    if (readError) {
        if (logger) {
            logger->log(LogMessage::Error, kFilePoolLogSource,
                "Reading the file errored for %s with code %d: %s",
                data->displayPath.c_str(),
                readError.value(), readError.message().c_str());
        }
        return;
    }

    FileData::Status currentStatus;
    while (true) {
        currentStatus = data->status.load(std::memory_order_acquire);
        // Wait for garbage collection to finish returning the file to Preloaded.
        if (currentStatus == FileData::Status::GarbageCollecting) {
            atomic_queue::spin_loop_pause();
            atomic_queue::spin_loop_pause();
            atomic_queue::spin_loop_pause();
            atomic_queue::spin_loop_pause();
            continue;
        }
        // Already streaming or done.
        if (currentStatus != FileData::Status::Preloaded)
            return;

        if (data->status.compare_exchange_strong(
                currentStatus, FileData::Status::Streaming,
                std::memory_order_acq_rel, std::memory_order_acquire))
            break;
    }

    if (logger) {
        logger->log(LogMessage::Debug, kFilePoolLogSource,
            "Starting to load %s", data->displayPath.c_str());
    }

    streamFromFile(*reader, data->fileData, &data->availableFrames);

    data->status.store(FileData::Status::Done, std::memory_order_release);

    if (logger) {
        logger->log(LogMessage::Debug, kFilePoolLogSource,
            "Loaded %s", data->displayPath.c_str());
    }

    std::lock_guard<std::mutex> guard { lastUsedMutex_ };
    const bool alreadyListed = absl::c_any_of(lastUsedFiles_,
        [&data](const std::weak_ptr<FileData>& w) {
            return !w.owner_before(data) && !data.owner_before(w);
        });
    if (!alreadyListed)
        lastUsedFiles_.emplace_back(data);
}

void FilePool::dispatchingJob() noexcept
{
    while (dispatchBarrier_.wait(), dispatchFlag_.load(std::memory_order_acquire)) {
        std::lock_guard<std::mutex> guard { loadingJobsMutex_ };

        dispatchQueuedFile();

        // Clear finished jobs.
        swapAndPopAll(loadingJobs_, [](std::future<void>& future) {
            return isFutureReady(future);
        });
    }
}

void FilePool::garbageJob() noexcept
{
    std::error_code ec;
    const uint32_t waitMs = static_cast<uint32_t>(config::fileClearingPeriod) * 1000u;
    while (garbageFlag_.load(std::memory_order_acquire)) {
        semGarbageBarrier_.timed_wait(waitMs, ec);
        if (!garbageFlag_.load(std::memory_order_acquire))
            break;

        if (freewheelingCount_.load(std::memory_order_acquire) == 0)
            collectGarbage();
    }
}

bool FilePool::dispatchQueuedFile() noexcept
{
    QueuedFileData queuedData;
    if (!filesToLoad_->try_pop(queuedData))
        return false;

    if (!queuedData.data.expired()) {
        loadingJobs_.push_back(
            threadPool_->enqueue([this](const QueuedFileData& data) { loadingJob(data); }, std::move(queuedData)));
    }

    return true;
}

void FilePool::waitForBackgroundLoading() noexcept
{
    std::lock_guard<std::mutex> guard { loadingJobsMutex_ };

    // Files may have been queued by getFilePromise() without the dispatching
    // thread having picked them up yet. Dispatch them here so offline renders
    // always wait for every requested file to finish streaming.
    while (dispatchQueuedFile())
        continue;

    for (auto& job : loadingJobs_)
        job.wait();

    loadingJobs_.clear();
}

void FilePool::beginFreeWheeling() noexcept
{
    freewheelingCount_.fetch_add(1, std::memory_order_acq_rel);
}

void FilePool::endFreeWheeling() noexcept
{
    if (freewheelingCount_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        std::error_code ec;
        semGarbageBarrier_.post(ec);
        ASSERT(!ec);
    }
}

void FilePool::collectGarbage() noexcept
{
    if (freewheelingCount_.load(std::memory_order_acquire) > 0)
        return;

    const int64_t nowNs = steadyNowNs();
    const int64_t clearingPeriodNs = static_cast<int64_t>(config::fileClearingPeriod) * 1000000000LL;

    // Collect buffers and FileDataPtrs to destroy outside locks.
    std::vector<FileAudioBuffer> toFreeBuffers;
    std::vector<FileDataPtr> toDropData;

    {
        std::lock_guard<std::mutex> guard { lastUsedMutex_ };
        swapAndPopAll(lastUsedFiles_, [&](const std::weak_ptr<FileData>& weak) {
            FileDataPtr data = weak.lock();
            if (!data)
                return true;

            if (data->readerCount.load(std::memory_order_acquire) != 0)
                return false;

            const int64_t idleNs = nowNs - data->lastViewerLeftNs.load(std::memory_order_acquire);
            if (idleNs < clearingPeriodNs)
                return false;

            FileData::Status status = data->status.load(std::memory_order_acquire);
            if (status == FileData::Status::Preloaded) {
                if (data->availableFrames.load(std::memory_order_acquire) == 0)
                    return true;

                return false;
            }
            if (status != FileData::Status::Done)
                return false;

            if (data->status.compare_exchange_strong(
                    status, FileData::Status::GarbageCollecting,
                    std::memory_order_seq_cst, std::memory_order_seq_cst)) {
                if (data->readerCount.load(std::memory_order_seq_cst) == 0) {
                    data->availableFrames.store(0, std::memory_order_release);
                    toFreeBuffers.push_back(std::move(data->fileData));
                    data->fileData.reset();
                    data->status.store(FileData::Status::Preloaded, std::memory_order_release);
                    toDropData.push_back(std::move(data));
                    return true;
                }
                data->status.store(status, std::memory_order_release);
            }

            return false;
        });
    }

    {
        std::lock_guard<std::mutex> guard { replacedMutex_ };
        swapAndPopAll(replacedFiles_, [&](FileDataPtr& data) {
            // The voices get their readers from the regions: once the regions
            // have dropped their references, no new reader can come. The fence
            // orders the count of the references before that of the readers.
            if (data.use_count() != 1)
                return false;

            std::atomic_thread_fence(std::memory_order_acquire);
            if (data->readerCount.load(std::memory_order_acquire) != 0)
                return false;

            toDropData.push_back(std::move(data));
            return true;
        });
    }

    // Destroy freed audio buffers and any final FileData references outside mutexes.
    toFreeBuffers.clear();
    toDropData.clear();

    // Prune expired weak_ptrs from the deduplication cache.
    std::lock_guard<std::mutex> guard { cacheMutex_ };
    for (auto it = cache_.begin(), end = cache_.end(); it != end;) {
        auto copyIt = it++;
        if (copyIt->second.expired())
            cache_.erase(copyIt);
    }
}

void FilePool::releaseWhenUnused(FileDataPtr data)
{
    if (!data)
        return;

    std::lock_guard<std::mutex> guard { replacedMutex_ };
    replacedFiles_.push_back(std::move(data));
}

void FilePool::raiseCurrentThreadPriority() noexcept
{
#if defined(_WIN32)
    HANDLE thread = GetCurrentThread();
    const int priority = THREAD_PRIORITY_ABOVE_NORMAL;
    if (!SetThreadPriority(thread, priority)) {
        if (!priorityWarningLogged_.exchange(true, std::memory_order_relaxed)) {
            std::system_error error(GetLastError(), std::system_category());
            (void)error;
        }
    }
#elif defined(__ANDROID__)
    int tid = gettid();
    int priority = -2;
    if (setpriority(PRIO_PROCESS, tid, priority) != 0)
        priorityWarningLogged_.exchange(true, std::memory_order_relaxed);
#elif !defined(__wasm__)
    pthread_t thread = pthread_self();
    int policy;
    sched_param param;

    if (pthread_getschedparam(thread, &policy, &param) != 0) {
        priorityWarningLogged_.exchange(true, std::memory_order_relaxed);
        return;
    }

    policy = SCHED_RR;
    const int minprio = sched_get_priority_min(policy);
    const int maxprio = sched_get_priority_max(policy);
    param.sched_priority = minprio + config::backgroundLoaderPthreadPriority * (maxprio - minprio) / 100;

    if (pthread_setschedparam(thread, policy, &param) != 0) {
        priorityWarningLogged_.exchange(true, std::memory_order_relaxed);
        return;
    }
#endif
}

// =============================================================================
// FileLoader
// =============================================================================

FileLoader::FileLoader(FilePool& pool,
                       fs::path rootDirectory,
                       uint32_t preloadSize,
                       bool ramBased,
                       absl::flat_hash_map<FileId, FileDataPtr> embeddedSamples,
                       Logger* logger)
    : pool_(pool)
    , rootDirectory_(extendedLengthPath(rootDirectory))
    , preloadSize_(preloadSize)
    , ramBased_(ramBased)
    , embeddedSamples_(std::move(embeddedSamples))
    , logger_(logger)
{
}

fs::path FileLoader::samplePath(const std::string& filename) const
{
    return extendedLengthPath(rootDirectory_ / u8Path(filename));
}

FileDataPtr FileLoader::loadFromMemory(const FileId& id,
                                       absl::Span<const char> bytes,
                                       Logger* logger) noexcept
{
    auto reader = createAudioReaderFromMemory(bytes.data(), bytes.size(), id.isReverse());
    auto fileInformation = getReaderInformation(reader.get());
    if (!fileInformation) {
        if (logger) {
            logger->log(LogMessage::Warning, kFilePoolLogSource,
                "Embedded sample data for %s holds no playable audio",
                id.filename().c_str());
        }
        return {};
    }

    const auto frames = static_cast<uint32_t>(reader->frames());
    FileCacheKey key;
    key.reverse = id.isReverse();
    auto fileData = std::make_shared<FileData>(
        std::move(key), readFromFile(*reader, frames), *fileInformation, true);
    if (logger) {
        logger->log(LogMessage::Debug, kFilePoolLogSource,
            "Added a file %s", id.filename().c_str());
    }
    return fileData;
}

bool FileLoader::checkSample(std::string& filename) const noexcept
{
    fs::path path { samplePath(filename) };
    std::error_code ec;
    if (fs::exists(path, ec))
        return true;

    fs::path oldPath = std::move(path);
    path = oldPath.root_path();

    static const fs::path dot { "." };
    static const fs::path dotdot { ".." };

    for (const fs::path& part : oldPath.relative_path()) {
#if defined(_WIN32)
        // On MSVC STL, `\\?\C:\dir` splits as root_path `\\?\` followed by `C:`
        // in relative_path(); append the drive root directly instead of iterating `\\?\`.
        if (path == L"\\\\?\\" && part.wstring().size() == 2 && part.wstring()[1] == L':') {
            path = fs::path { path.wstring() + part.wstring() + L'\\' };
            continue;
        }
#endif
        if (part == dot || part == dotdot) {
            path /= part;
            continue;
        }

        if (fs::exists(path / part, ec)) {
            path /= part;
            continue;
        }

        auto it = path.empty() ? fs::directory_iterator { dot, ec } : fs::directory_iterator { path, ec };
        if (ec) {
            if (logger_) {
                logger_->log(LogMessage::Error, kFilePoolLogSource,
                    "Error creating a directory iterator for %s (error code: %s)",
                    filename.c_str(), ec.message().c_str());
            }
            return false;
        }

        auto searchPredicate = [&part](const fs::directory_entry& ent) -> bool {
            return absl::EqualsIgnoreCase(
                u8EncodedString(ent.path().filename()), u8EncodedString(part));
        };

        while (it != fs::directory_iterator {} && !searchPredicate(*it))
            it.increment(ec);

        if (it == fs::directory_iterator {}) {
            if (logger_) {
                logger_->log(LogMessage::Error, kFilePoolLogSource,
                    "File not found, could not resolve %s", filename.c_str());
            }
            return false;
        }

        path /= it->path().filename();
    }

    const auto newPath = fs::relative(path, rootDirectory_, ec);
    if (ec) {
        if (logger_) {
            logger_->log(LogMessage::Error, kFilePoolLogSource,
                "Error extracting the new relative path for %s (error code: %s)",
                filename.c_str(), ec.message().c_str());
        }
        return false;
    }
    std::string newFilename = u8EncodedString(newPath);
    if (logger_) {
        logger_->log(LogMessage::Debug, kFilePoolLogSource,
            "Updating %s to %s", filename.c_str(), newFilename.c_str());
    }
    filename = std::move(newFilename);
    return true;
}

bool FileLoader::checkSampleId(FileId& fileId) const noexcept
{
    if (embeddedSamples_.contains(fileId))
        return true;

    std::string filename = fileId.filename();
    const bool result = checkSample(filename);
    if (result)
        fileId = FileId(std::move(filename), fileId.isReverse());

    return result;
}

absl::optional<FileCacheKey> FileLoader::resolveKey(const FileId& fileId) const noexcept
{
    const fs::path raw = samplePath(fileId.filename());
    std::error_code ec;
    if (!fs::exists(raw, ec) || ec)
        return {};

    fs::path normalized = fs::weakly_canonical(raw, ec);
    if (ec)
        normalized = raw.lexically_normal();

    normalized = extendedLengthPath(normalized);

    const auto size = fs::file_size(normalized, ec);
    if (ec)
        return {};

    const auto mtime = fs::last_write_time(normalized, ec);
    if (ec)
        return {};

    FileCacheKey key;
    key.path = std::move(normalized);
    key.reverse = fileId.isReverse();
    key.fileSize = static_cast<uint64_t>(size);
    key.mtimeNs = static_cast<int64_t>(mtime.time_since_epoch().count());

    return key;
}

FileDataPtr FileLoader::loadFile(const FileId& fileId, uint32_t maxOffset, bool forceFull, bool exactSize) noexcept
{
    const auto embedded = embeddedSamples_.find(fileId);
    if (embedded != embeddedSamples_.end())
        return embedded->second;

    const auto key = resolveKey(fileId);
    if (!key)
        return {};

    const bool loadFull = forceFull || ramBased_;
    const uint64_t requestedFrames = static_cast<uint64_t>(maxOffset) + preloadSize_;
    const uint32_t minFrames = loadFull
        ? 0u
        : static_cast<uint32_t>(std::min<uint64_t>(requestedFrames, std::numeric_limits<uint32_t>::max()));
    if (FileDataPtr pooled = pool_.findCached(*key, minFrames, loadFull, exactSize))
        return pooled;

    AudioReaderPtr reader = createAudioReader(key->path, key->reverse);
    auto information = getReaderInformation(reader.get());
    if (!information)
        return {};

    const auto frames = static_cast<uint32_t>(information->end + 1);
    const bool full = loadFull || information->wavetable.has_value();
    const auto framesToLoad = full
        ? frames
        : static_cast<uint32_t>(std::min<uint64_t>(frames, requestedFrames));
    const bool fullyLoaded = (framesToLoad == frames);

    auto created = std::make_shared<FileData>(
        *key, readFromFile(*reader, framesToLoad), *information, fullyLoaded);
    return pool_.publishCached(std::move(created), exactSize);
}

} // namespace sfz
