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
#include "AudioReader.h"
#include "Buffer.h"
#include "AudioBuffer.h"
#include "AudioSpan.h"
#include "Config.h"
#include "utility/SwapAndPop.h"
#include "utility/Debug.h"
#include "utility/U8Strings.h"
#include <ThreadPool.h>
#include <absl/types/span.h>
#include <absl/strings/match.h>
#include <absl/memory/memory.h>
#include <algorithm>
#include <memory>
#include <thread>
#include <system_error>
#include <atomic_queue/defs.h>
#if defined(_WIN32)
#include <windows.h>
#elif defined(__ANDROID__)
#include <sys/resource.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#else
#include <pthread.h>
#endif
using namespace std::placeholders;

static std::weak_ptr<ThreadPool> globalThreadPoolWeakPtr;
static std::mutex globalThreadPoolMutex;

static std::shared_ptr<ThreadPool> globalThreadPool()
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

    while (!inputEof && inputFrameCounter < numFrames)
    {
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
            filledFrames->fetch_add(outputChunkSize);
    }
}

sfz::FilePool::FilePool()
    : LoggerMixin("filepool"),
      filesToLoad(alignedNew<FileQueue>()),
      threadPool(globalThreadPool())
{
    loadingJobs.reserve(config::maxVoices);
    lastUsedFiles.reserve(config::maxVoices);
    garbageToCollect.reserve(config::maxVoices);
    dispatchThread = std::thread(&FilePool::dispatchingJob, this);
    garbageThread = std::thread(&FilePool::garbageJob, this);
}

sfz::FilePool::~FilePool()
{
    std::error_code ec;

    garbageFlag = false;
    semGarbageBarrier.post(ec);
    garbageThread.join();

    dispatchFlag = false;
    dispatchBarrier.post(ec);
    dispatchThread.join();

    for (auto& job : loadingJobs)
        job.wait();
}

fs::path sfz::FilePool::samplePath(const std::string& filename) const
{
    return extendedLengthPath(rootDirectory / u8Path(filename));
}

bool sfz::FilePool::checkSample(std::string& filename) const noexcept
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
            log(LogMessage::Error, "Error creating a directory iterator for %s (error code: %s)", filename.c_str(), ec.message().c_str());
            return false;
        }

        auto searchPredicate = [&part](const fs::directory_entry &ent) -> bool {
            return absl::EqualsIgnoreCase(
                u8EncodedString(ent.path().filename()), u8EncodedString(part));
        };

        while (it != fs::directory_iterator {} && !searchPredicate(*it))
            it.increment(ec);

        if (it == fs::directory_iterator {}) {
            log(LogMessage::Error, "File not found, could not resolve %s", filename.c_str());
            return false;
        }

        path /= it->path().filename();
    }

    const auto newPath = fs::relative(path, rootDirectory, ec);
    if (ec) {
        log(LogMessage::Error, "Error extracting the new relative path for %s (error code: %s)", filename.c_str(), ec.message().c_str());
        return false;
    }
    std::string newFilename = u8EncodedString(newPath);
    log(LogMessage::Debug, "Updating %s to %s", filename.c_str(), newFilename.c_str());
    filename = std::move(newFilename);
    return true;
}

bool sfz::FilePool::checkSampleId(FileId& fileId) const noexcept
{
    if (loadIndex_.contains(fileId))
        return true;

    std::string filename = fileId.filename();
    bool result = checkSample(filename);
    if (result)
        fileId = FileId(std::move(filename), fileId.isReverse());
    return result;
}

absl::optional<sfz::FileInformation> getReaderInformation(sfz::AudioReader* reader) noexcept
{
    // A file without frames has no end frame, nothing to play: the regions
    // using it are dropped
    if (reader->frames() <= 0)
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
            //   prehaps it can make use of SF_LOOP_BACKWARD?
        }
    }

    // Check for wavetable info
    sfz::WavetableInfo wt {};
    if (reader->getWavetableInfo(wt))
        returnedValue.wavetable = wt;

    return returnedValue;
}

absl::optional<sfz::FileInformation> sfz::FilePool::checkExistingFileInformation(const FileId& fileId) noexcept
{
    const auto loadedFile = loadIndex_.find(fileId);
    if (loadedFile != loadIndex_.end())
        return loadedFile->second->information;

    const auto preloadedFile = preloadIndex_.find(fileId);
    if (preloadedFile != preloadIndex_.end())
        return preloadedFile->second->information;

    return {};
}

absl::optional<sfz::FileInformation> sfz::FilePool::getFileInformation(const FileId& fileId, bool readPreloadData) noexcept
{
    auto existingInformation = checkExistingFileInformation(fileId);
    if (existingInformation)
        return existingInformation;

    const auto read = readFileInformation.find(fileId);
    if (read != readFileInformation.end())
        return read->second;

    const fs::path file { samplePath(fileId.filename()) };

    if (!fs::exists(file))
        return {};

    AudioReaderPtr reader = createAudioReader(file, fileId.isReverse());
    auto information = getReaderInformation(reader.get());
    if (information) {
        readFileInformation.insert_or_assign(fileId, *information);

        // Read the initial preload chunk during the same file open, so that
        // preloadFile() can use it without re-opening the file.
        if (readPreloadData && readPreloadBuffers.find(fileId) == readPreloadBuffers.end()) {
            const auto frames = static_cast<uint32_t>(reader->frames());
            const auto framesToLoad = min(frames, preloadSize);
            if (framesToLoad > 0)
                readPreloadBuffers.insert_or_assign(fileId, readFromFile(*reader, framesToLoad));
        }
    }

    return information;
}

namespace {
sfz::FileData* findFile(const sfz::FileMap& map, const sfz::FileId& fileId) noexcept
{
    const auto it = map.find(fileId);
    return it != map.end() ? it->second : nullptr;
}
}

sfz::FileData* sfz::FilePool::storeFile(const FileId& fileId, FileAudioBuffer buffer,
    const FileInformation& information, bool fullyLoaded, bool whole)
{
    auto owned = std::make_unique<FileData>(std::move(buffer), information);
    FileData* data = owned.get();
    data->status = FileData::Status::Preloaded;
    data->fullyLoaded = fullyLoaded;
    storage_.push_back({ fileId, std::move(owned), whole });
    (whole ? loadIndex_ : preloadIndex_).insert_or_assign(fileId, data);
    return data;
}

void sfz::FilePool::listFile(FileSet& set, FileMap& map, const FileId& fileId, FileData* data) noexcept
{
    ASSERT(set.pool_ == nullptr || set.pool_ == this);
    set.pool_ = this;

    auto it = map.find(fileId);
    if (it != map.end()) {
        if (it->second == data)
            return;

        it->second->setCount--;
        it->second = data;
    } else {
        map.insert({ fileId, data });
    }
    data->setCount++;
}

void sfz::FilePool::release(FileSet& set) noexcept
{
    ASSERT(set.pool_ == this);
    for (auto& file : set.preloaded_)
        file.second->setCount--;
    for (auto& file : set.loaded_)
        file.second->setCount--;

    set.preloaded_.clear();
    set.loaded_.clear();
    set.pool_ = nullptr;
}

sfz::FileSet::~FileSet()
{
    reset();
}

void sfz::FileSet::reset() noexcept
{
    if (pool_ != nullptr)
        pool_->release(*this);
}

size_t sfz::FileSet::size() const noexcept
{
    size_t count = loaded_.size();
    for (const auto& file : preloaded_)
        count += loaded_.contains(file.first) ? 0 : 1;
    return count;
}

bool sfz::FilePool::preloadFile(FileSet& set, const FileId& fileId, uint32_t maxOffset) noexcept
{
    // A file read whole needs no preloading
    if (FileData* whole = findFile(set.loaded_, fileId)) {
        listFile(set, set.loaded_, fileId, whole);
        return true;
    }
    if (FileData* whole = findFile(loadIndex_, fileId)) {
        listFile(set, set.loaded_, fileId, whole);
        return true;
    }

    auto fileInformation = getFileInformation(fileId);
    if (!fileInformation)
        return false;

    fileInformation->maxOffset = maxOffset;

    // Use the cached metadata for the frame count instead of re-opening the
    // file just to query it.
    const auto frames = static_cast<uint32_t>(fileInformation->end + 1);
    const auto framesToLoad = [&]() {
        if (loadInRam)
            return frames;
        else
            return min(frames, maxOffset + preloadSize);
    }();
    const bool fullyLoaded = framesToLoad == frames;

    FileData* existing = findFile(set.preloaded_, fileId);
    if (existing == nullptr)
        existing = findFile(preloadIndex_, fileId);

    if (existing != nullptr) {
        if (framesToLoad <= existing->preloadedData.getNumFrames()) {
            listFile(set, set.preloaded_, fileId, existing);
            return true;
        }

        // The preloaded part is too short: re-open and read more.
        const fs::path file { samplePath(fileId.filename()) };
        AudioReaderPtr reader = createAudioReader(file, fileId.isReverse());
        const bool listedHere = findFile(set.preloaded_, fileId) == existing;
        const int otherSets = existing->setCount - (listedHere ? 1 : 0);
        if (otherSets == 0 && existing->readerCount == 0) {
            // Nothing else reads it: it can grow in place
            existing->setPreloadedData(readFromFile(*reader, framesToLoad), maxOffset, fullyLoaded);
            listFile(set, set.preloaded_, fileId, existing);
            return true;
        }

        // Another set lists it, and the audio thread may read it: preload
        // into a new file data instead.
        fileInformation->sampleRate = existing->information.sampleRate;
        FileData* data = storeFile(fileId, readFromFile(*reader, framesToLoad), *fileInformation, fullyLoaded, false);
        listFile(set, set.preloaded_, fileId, data);
        return true;
    }

    // Check if getFileInformation() already read a preload chunk during the
    // same file open. If it covers what we need, use it.
    const auto readBuffer = readPreloadBuffers.find(fileId);
    if (readBuffer != readPreloadBuffers.end()
        && readBuffer->second.getNumFrames() >= framesToLoad) {
        auto buffer = std::move(readBuffer->second);
        readPreloadBuffers.erase(readBuffer);
        FileData* data = storeFile(fileId, std::move(buffer), *fileInformation, fullyLoaded, false);
        listFile(set, set.preloaded_, fileId, data);
        return true;
    }

    const fs::path file { samplePath(fileId.filename()) };
    AudioReaderPtr reader = createAudioReader(file, fileId.isReverse());
    fileInformation->sampleRate = static_cast<double>(reader->sampleRate());
    FileData* data = storeFile(fileId, readFromFile(*reader, framesToLoad), *fileInformation, fullyLoaded, false);
    listFile(set, set.preloaded_, fileId, data);
    return true;
}

void sfz::FilePool::freeUnusedFiles() noexcept
{
    // A file that no set lists cannot be queued anymore: the audio thread
    // reaches files through sets. Let the loading jobs already queued finish,
    // so that none of them reads a file data freed here.
    waitForBackgroundLoading();

    auto isUnused = [](const FileData& data) {
        return data.setCount == 0 && data.readerCount == 0;
    };

    // The garbage collection reads the last used files on the audio thread
    std::lock_guard<SpinMutex> guard { garbageAndLastUsedMutex };
    lastUsedFiles.erase(
        std::remove_if(lastUsedFiles.begin(), lastUsedFiles.end(),
            [&](const LastUsedFile& file) { return isUnused(*file.data); }),
        lastUsedFiles.end());

    auto unindex = [](FileMap& index, const StoredFile& file) {
        const auto it = index.find(file.id);
        if (it != index.end() && it->second == file.data.get())
            index.erase(it);
    };

    storage_.erase(
        std::remove_if(storage_.begin(), storage_.end(), [&](const StoredFile& file) {
            if (!isUnused(*file.data))
                return false;

            log(LogMessage::Debug, "Freeing %s", file.id.filename().c_str());
            unindex(file.whole ? loadIndex_ : preloadIndex_, file);
            return true;
        }),
        storage_.end());
}

sfz::FileDataHolder sfz::FilePool::loadFile(FileSet& set, const FileId& fileId) noexcept
{
    // This reads the entire file: don't read a partial preload chunk first.
    auto fileInformation = getFileInformation(fileId, false);
    if (!fileInformation)
        return {};

    FileData* existing = findFile(set.loaded_, fileId);
    if (existing == nullptr)
        existing = findFile(loadIndex_, fileId);

    if (existing != nullptr) {
        listFile(set, set.loaded_, fileId, existing);
        return { existing };
    }

    const fs::path file { samplePath(fileId.filename()) };
    AudioReaderPtr reader = createAudioReader(file, fileId.isReverse());

    const auto frames = static_cast<uint32_t>(reader->frames());
    FileData* data = storeFile(fileId, readFromFile(*reader, frames), *fileInformation, true, true);
    listFile(set, set.loaded_, fileId, data);
    return { data };
}

sfz::FileDataHolder sfz::FilePool::loadFromRam(FileSet& set, const FileId& fileId, const std::vector<char>& data) noexcept
{
    if (FileData* existing = findFile(loadIndex_, fileId)) {
        listFile(set, set.loaded_, fileId, existing);
        return { existing };
    }

    auto reader = createAudioReaderFromMemory(data.data(), data.size(), fileId.isReverse());
    auto fileInformation = getReaderInformation(reader.get());
    if (!fileInformation) {
        log(LogMessage::Warning, "Embedded sample data for %s holds no playable audio", fileId.filename().c_str());
        return {};
    }

    const auto frames = static_cast<uint32_t>(reader->frames());
    FileData* fileData = storeFile(fileId, readFromFile(*reader, frames), *fileInformation, true, true);
    listFile(set, set.loaded_, fileId, fileData);
    log(LogMessage::Debug, "Added a file %s", fileId.filename().c_str());
    return { fileData };
}

sfz::FileDataHolder sfz::FilePool::getFilePromise(const FileSet& set, const std::shared_ptr<FileId>& fileId, bool canLoadNow) noexcept
{
    if (FileData* whole = findFile(set.loaded_, *fileId))
        return { whole };

    FileData* preloaded = findFile(set.preloaded_, *fileId);
    if (preloaded == nullptr) {
        log(LogMessage::Error, "File not found in the preloaded files: %s", fileId->filename().c_str());
        return {};
    }

    auto& fileData = *preloaded;
    const auto status = fileData.status.load();
    const bool needsLoading = status == FileData::Status::Preloaded
        || status == FileData::Status::GarbageCollecting;
    // Queue the file only if no loading job has taken it yet: a job for a file
    // already streaming or loaded returns at once, so queuing it again only
    // fills the queue.
    if (!fileData.fullyLoaded && needsLoading) {
        QueuedFileData queuedData { fileId, &fileData };
        if (!filesToLoad->try_push(queuedData)) {
            if (canLoadNow) {
                FileDataHolder holder { &fileData };
                streamFile(*fileId, fileData);
                return holder;
            }

            // Play from the preloaded data rather than refusing the voice: the
            // file is most likely queued already, by an earlier promise.
            log(LogMessage::Warning, "Could not enqueue the file to load for %s (queue capacity %d)",
                fileId->filename().c_str(), static_cast<int>(filesToLoad->capacity()));
            return { &fileData };
        }

        std::error_code ec;
        dispatchBarrier.post(ec);
        ASSERT(!ec);
    }

    return { preloaded };
}

void sfz::FilePool::setPreloadSize(uint32_t preloadSize) noexcept
{
    this->preloadSize = preloadSize;
    if (loadInRam)
        return;

    // Update all the preloaded sizes
    for (auto& stored : storage_) {
        if (stored.whole)
            continue;

        const FileId& fileId = stored.id;
        FileData& fileData = *stored.data;
        const auto maxOffset = fileData.information.maxOffset;
        fs::path file { samplePath(fileId.filename()) };
        AudioReaderPtr reader = createAudioReader(file, fileId.isReverse());
        const auto frames = reader->frames();
        const auto framesToLoad = min(frames, maxOffset + preloadSize);
        fileData.setPreloadedData(readFromFile(*reader, static_cast<uint32_t>(framesToLoad)), maxOffset, frames == framesToLoad);
    }
}

void sfz::FilePool::loadingJob(const QueuedFileData& data) noexcept
{
    raiseCurrentThreadPriority();

    std::shared_ptr<FileId> id = data.id.lock();
    if (!id) {
        // file ID was nulled, it means the region was deleted, ignore
        return;
    }

    streamFile(*id, *data.data);
}

void sfz::FilePool::streamFile(const FileId& id, FileData& data) noexcept
{
    const fs::path file { samplePath(id.filename()) };
    std::error_code readError;
    AudioReaderPtr reader = createAudioReader(file, id.isReverse(), &readError);

    if (readError) {
        log(LogMessage::Error, "Reading the file errored for %s with code %d: %s",
            id.filename().c_str(), readError.value(), readError.message().c_str());
        return;
    }

    FileData::Status currentStatus;

    unsigned spinCounter { 0 };

    while (1) {
        currentStatus = data.status.load();
        while (currentStatus == FileData::Status::Invalid) {
            // Spin until the state changes
            if (spinCounter > 1024) {
                log(LogMessage::Warning, "%s is stuck on Invalid; leaving the load", id.filename().c_str());
                return;
            }

            std::this_thread::sleep_for(std::chrono::microseconds(100));
            currentStatus = data.status.load();
            spinCounter += 1;
        }
        // wait for garbage collection
        if (currentStatus == FileData::Status::GarbageCollecting) {
            atomic_queue::spin_loop_pause();
            atomic_queue::spin_loop_pause();
            atomic_queue::spin_loop_pause();
            atomic_queue::spin_loop_pause();
            continue;
        }
        // Already loading or loaded
        if (currentStatus != FileData::Status::Preloaded)
            return;

        // go outside loop if this gets token
        if (data.status.compare_exchange_strong(currentStatus, FileData::Status::Streaming))
            break;
    }

    log(LogMessage::Debug, "Starting to load %s", id.filename().c_str());
    streamFromFile(*reader, data.fileData, &data.availableFrames);

    data.status = FileData::Status::Done;
    log(LogMessage::Debug, "Loaded %s", id.filename().c_str());

    std::lock_guard<SpinMutex> guard { garbageAndLastUsedMutex };
    const bool listed = absl::c_any_of(lastUsedFiles,
        [&data](const LastUsedFile& file) { return file.data == &data; });
    if (!listed)
        lastUsedFiles.push_back({ id, &data });
}

uint32_t sfz::FilePool::getPreloadSize() const noexcept
{
    return preloadSize;
}

template <typename R>
bool is_ready(std::future<R> const& f)
{
    return f.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

void sfz::FilePool::dispatchingJob() noexcept
{
    while (dispatchBarrier.wait(), dispatchFlag) {
        std::lock_guard<std::mutex> guard { loadingJobsMutex };

        dispatchQueuedFile();

        // Clear finished jobs
        swapAndPopAll(loadingJobs, [](std::future<void>& future) {
            return is_ready(future);
        });
    }
}

void sfz::FilePool::garbageJob() noexcept
{
    while (semGarbageBarrier.wait(), garbageFlag) {
        std::lock_guard<SpinMutex> guard { garbageAndLastUsedMutex };
        garbageToCollect.clear();
    }
}

bool sfz::FilePool::dispatchQueuedFile() noexcept
{
    QueuedFileData queuedData;
    if (!filesToLoad->try_pop(queuedData))
        return false;

    if (queuedData.id.expired()) {
        // file ID was nulled, it means the region was deleted, ignore
    }
    else
        loadingJobs.push_back(
            threadPool->enqueue([this](const QueuedFileData& data) { loadingJob(data); }, std::move(queuedData)));

    return true;
}

void sfz::FilePool::waitForBackgroundLoading() noexcept
{
    std::lock_guard<std::mutex> guard { loadingJobsMutex };

    // Files may have been queued by `getFilePromise` without the dispatching
    // thread having picked them up yet (e.g. when it was not scheduled in
    // time). Dispatch them here, otherwise we would not wait for them and
    // the voices would only play the preloaded part of the file.
    while (dispatchQueuedFile())
        continue;

    for (auto& job : loadingJobs)
        job.wait();

    loadingJobs.clear();
}

void sfz::FilePool::raiseCurrentThreadPriority() noexcept
{
#if defined(_WIN32)
    HANDLE thread = GetCurrentThread();
    const int priority = THREAD_PRIORITY_ABOVE_NORMAL; /*THREAD_PRIORITY_HIGHEST*/
    if (!SetThreadPriority(thread, priority)) {
        if (!priorityWarningLogged_.exchange(true, std::memory_order_relaxed)) {
            std::system_error error(GetLastError(), std::system_category());
            log(LogMessage::Warning, "Cannot set current thread priority: %s", error.what());
        }
    }
#elif defined(__ANDROID__)
    int tid = gettid(); // Android specific function to get thread ID
    int priority = -2;  // android.os.Process.THREAD_PRIORITY_FOREGROUND
    if (setpriority(PRIO_PROCESS, tid, priority) != 0) {
        // setpriority sets errno on failure
        if (!priorityWarningLogged_.exchange(true, std::memory_order_relaxed))
            log(LogMessage::Warning, "Cannot set current thread priority: %s", std::strerror(errno));
    }
#elif !defined(__wasm__)
    pthread_t thread = pthread_self();
    int policy;
    sched_param param;

    if (pthread_getschedparam(thread, &policy, &param) != 0) {
        if (!priorityWarningLogged_.exchange(true, std::memory_order_relaxed))
            log(LogMessage::Warning, "Cannot get current thread scheduling parameters");

        return;
    }

    policy = SCHED_RR;
    const int minprio = sched_get_priority_min(policy);
    const int maxprio = sched_get_priority_max(policy);
    param.sched_priority = minprio + config::backgroundLoaderPthreadPriority * (maxprio - minprio) / 100;

    if (pthread_setschedparam(thread, policy, &param) != 0) {
        if (!priorityWarningLogged_.exchange(true, std::memory_order_relaxed))
            log(LogMessage::Warning, "Cannot set current thread scheduling parameters");

        return;
    }
#endif
}

void sfz::FilePool::setRamLoading(bool loadInRam) noexcept
{
    if (loadInRam == this->loadInRam)
        return;

    this->loadInRam = loadInRam;

    if (loadInRam) {
        for (auto& stored : storage_) {
            if (stored.whole)
                continue;

            fs::path file { samplePath(stored.id.filename()) };
            AudioReaderPtr reader = createAudioReader(file, stored.id.isReverse());
            auto& fileData = *stored.data;
            fileData.preloadedData = readFromFile(
                *reader,
                fileData.information.end
            );
            fileData.fullyLoaded = true;
        }
    } else {
        setPreloadSize(preloadSize);
    }
}

void sfz::FilePool::triggerGarbageCollection() noexcept
{
    const std::unique_lock<SpinMutex> guard { garbageAndLastUsedMutex, std::try_to_lock };
    if (!guard.owns_lock())
        return;

    const auto now = std::chrono::high_resolution_clock::now();
    swapAndPopAll(lastUsedFiles, [&](const LastUsedFile& file) {
        if (garbageToCollect.size() == garbageToCollect.capacity())
           return false;

        // freeUnusedFiles() takes a file data out of this list before freeing it
        const FileId& id = file.id;
        sfz::FileData& data = *file.data;

        if (data.readerCount != 0)
            return false;

        const auto secondsIdle = std::chrono::duration_cast<std::chrono::seconds>(now - data.lastViewerLeftAt).count();
        if (secondsIdle < config::fileClearingPeriod)
            return false;

        auto status = data.status.load();
        if (status == FileData::Status::Preloaded) {
            // do the garbage collection when availableFrames != 0
            if (data.availableFrames == 0) {
                return true;
            }
        }
        else if (status != FileData::Status::Done) {
            return false;
        }

        // do garbage collection when changing the status is success
        if (data.status.compare_exchange_strong(status, FileData::Status::GarbageCollecting)) {
            // recheck readerCount
            auto readerCount = data.readerCount.load();
            if (readerCount == 0) {
                data.availableFrames = 0;
                garbageToCollect.push_back(std::move(data.fileData));
                data.status = FileData::Status::Preloaded;
                // Real-time thread: the memory is freed by the garbage thread
                log(LogMessage::Debug, "Unloading %s", id.filename().c_str());
                return true;
            }
            data.status = status;
        }
        return false;
    });

    std::error_code ec;
    semGarbageBarrier.post(ec);
    ASSERT(!ec);
}
