// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "TestHelpers.h"
#include "sfizz.h"
#include "sfizz/Synth.h"
#include "sfizz/FilePool.h"
#include "sfizz/Wavetables.h"
#include "sfizz/parser/Parser.h"
#include "sfizz/utility/U8Strings.h"
#include "Catch.h"
#include "sfizz/Filesystem.h"
#include <algorithm>
#include <chrono>
#include <limits>
#include <thread>
#include <catch2/generators/catch_generators.hpp>
#if defined(__APPLE__)
#include <unistd.h> // pathconf
#endif
using namespace sfz;

TEST_CASE("[Files] Recursive include (with include guard)")
{
    Synth synth;
    Parser& parser = synth.getParser();
    parser.setRecursiveIncludeGuardEnabled(true);
    synth.loadSfzFile(testFile("Includes/root_recursive.sfz"));
    REQUIRE(synth.getNumRegions() == 2);
    REQUIRE(synth.getRegionView(0)->sampleId.filename() == "dummy_recursive2.wav");
    REQUIRE(synth.getRegionView(1)->sampleId.filename() == "dummy_recursive1.wav");
}

TEST_CASE("[Files] Include loops (with include guard)")
{
    Synth synth;
    Parser& parser = synth.getParser();
    parser.setRecursiveIncludeGuardEnabled(true);
    synth.loadSfzFile(testFile("Includes/root_loop.sfz"));
    REQUIRE(synth.getNumRegions() == 2);
    REQUIRE(synth.getRegionView(0)->sampleId.filename() == "dummy_loop2.wav");
    REQUIRE(synth.getRegionView(1)->sampleId.filename() == "dummy_loop1.wav");
}

TEST_CASE("[Files] Case sentitiveness")
{
    const fs::path sfzFilePath = testFile("case_insensitive.sfz");

#if defined(_WIN32)
    const bool caseSensitiveFs = false;
#elif defined(__APPLE__)
    const bool caseSensitiveFs = pathconf(sfzFilePath.string().c_str(), _PC_CASE_SENSITIVE) != 0;
#else
    const bool caseSensitiveFs = true;
#endif

    if (caseSensitiveFs) {
        Synth synth;
        synth.loadSfzFile(sfzFilePath);
        REQUIRE(synth.getNumRegions() == 4);
        REQUIRE(synth.getRegionView(0)->sampleId.filename() == "dummy1.wav");
        REQUIRE(synth.getRegionView(1)->sampleId.filename() == "Regions/dummy.wav");
        REQUIRE(synth.getRegionView(2)->sampleId.filename() == "Regions/dummy.wav");
        REQUIRE(synth.getRegionView(3)->sampleId.filename() == "Regions/dummy.wav");
    }
}

TEST_CASE("[Files] Non-ASCII path through the UTF-8 string API")
{
    sfizz_synth_t* cSynth = sfizz_create_synth();
    const auto queryCount = [cSynth](const char* path) {
        sfizz_value_t value {};
        REQUIRE(sfizz_query_instrument(cSynth, path, &value));
        REQUIRE(value.type == 'h');
        return value.h;
    };
    const fs::path sfzPath = testFile("Unicode/pàth-é/instrument.sfz");
    REQUIRE(sfizz_load_file(cSynth, u8EncodedString(sfzPath).c_str()));
    REQUIRE(queryCount("/num_regions") == 1);
    REQUIRE(queryCount("/num_samples") == 1);

    // Also verify a non-ASCII sample= filename
    TempDir dir("sfizz_utf8_sample");
    const fs::path sampleDest = dir.path / u8Path("café.wav");
    std::error_code ec;
    fs::copy_file(testFile("Regions/dummy.wav"), sampleDest, fs::copy_options::overwrite_existing, ec);
    REQUIRE(!ec);
    const fs::path utf8Sfz = dir.path / u8Path("inst-é.sfz");
    {
        std::ofstream stream { extendedLengthPath(utf8Sfz) };
        stream << "<region> sample=café.wav\n";
    }

    REQUIRE(sfizz_load_file(cSynth, u8EncodedString(utf8Sfz).c_str()));
    REQUIRE(queryCount("/num_regions") == 1);
    REQUIRE(queryCount("/num_samples") == 1);
    sfizz_free(cSynth);
}

TEST_CASE("[Files] Sample in a path longer than MAX_PATH")
{
    TempDir root("sfizz_long_path_test");
    const std::string segment(48, 'd');
    fs::path dir = root.path;
    while ((dir / "soundfiles" / "dummy.wav").string().size() < 300)
        dir /= segment;

    std::error_code ec;
    fs::create_directories(extendedLengthPath(dir / "soundfiles"), ec);
    REQUIRE(!ec);
    fs::copy_file(
        testFile("Regions/dummy.wav"),
        extendedLengthPath(dir / "soundfiles" / "dummy.wav"),
        fs::copy_options::overwrite_existing, ec);
    REQUIRE(!ec);
    {
        std::ofstream stream { extendedLengthPath(dir / "instrument.sfz") };
        stream << "<region> sample=soundfiles/dummy.wav\n";
    }

    Synth synth;
    REQUIRE(synth.loadSfzFile(dir / "instrument.sfz"));
    REQUIRE(synth.getNumRegions() == 1);
    REQUIRE(synth.getNumPreloadedSamples() == 1);
}

TEST_CASE("[Files] Empty file")
{
    Synth synth;
    Parser& parser = synth.getParser();
    REQUIRE(!synth.loadSfzFile(""));
    REQUIRE(parser.getIncludedFiles().empty());
    REQUIRE(!synth.loadSfzFile({}));
    REQUIRE(parser.getIncludedFiles().empty());
}

TEST_CASE("[Files] Lists the files on disk that a load did not find")
{
    TempDir tempDir { "sfizz_missing_files" };
    const fs::path& dir = tempDir.path;
    const auto pathOf = [&dir](const char* name) { return (dir / name).u8string(); };
    sfz::Synth synth;
    REQUIRE_FALSE(synth.loadSfzFile(dir / "absent.sfz"));
    REQUIRE(synth.getMissingFiles() == std::vector<std::string> { pathOf("absent.sfz") });
    synth.loadSfzString(dir / "main.sfz", "<region> sample=late.wav");
    REQUIRE(synth.getMissingFiles() == std::vector<std::string> { pathOf("late.wav") });
    REQUIRE_FALSE(synth.loadSfzString(dir / "main.sfz", "#include \"regions.sfzh\""));
    REQUIRE(synth.getMissingFiles() == std::vector<std::string> { pathOf("regions.sfzh") });
}

TEST_CASE("[Files] Absolute paths and parent directories on disk") // #1351
{
    TempDir tempDir { "sfizz_paths" };
    const fs::path& dir = tempDir.path;
    const std::string root = dir.generic_u8string();
    const std::vector<float> samples(100, 0.5f);
    for (const char* name : { "Programs", "Samples", "Includes" })
        fs::create_directories(dir / name);

    REQUIRE(writeMonoFloatWav(dir / "Samples" / "a.wav", samples, 44100));
    fs::ofstream(dir / "Includes" / "map.sfzh") << "<region> sample=a.wav\n";
    sfz::Synth synth;

    SECTION("An absolute default_path and include")
    {
        REQUIRE(synth.loadSfzString(dir / "Programs" / "main.sfz",
            "#define $ROOT " + root + "\n<control> default_path=$ROOT/Samples/\n#include \"$ROOT/Includes/map.sfzh\"\n"));
    }

    SECTION("Parents with backslashes")
    {
        REQUIRE(synth.loadSfzString(dir / "Programs" / "main.sfz", "<control> default_path=..\\Samples\\\n"
            "#include \"..\\Includes\\map.sfzh\"\n"));
    }

    REQUIRE(synth.getMissingFiles().empty());
    REQUIRE(synth.getNumRegions() == 1);
    REQUIRE(synth.getNumPreloadedSamples() == 1);
}

TEST_CASE("[Files] FileDataHolder move assignment releases previous file")
{
    FilePool pool;
    FileLoader loader { pool, testFilesDir(), 512, false };
    FileDataPtr first = loader.loadFile(FileId("kick.wav"), 0);
    FileDataPtr second = loader.loadFile(FileId("snare.wav"), 0);
    REQUIRE(first);
    REQUIRE(second);

    {
        FileDataHolder holderA { first.get() };
        FileDataHolder holderB { second.get() };
        REQUIRE(first->readerCount.load() == 1);
        REQUIRE(second->readerCount.load() == 1);

        holderA = std::move(holderB);
        REQUIRE(first->readerCount.load() == 0);
        REQUIRE(second->readerCount.load() == 1);
        REQUIRE(&*holderA == second.get());
        REQUIRE(!holderB);
    }

    REQUIRE(first->readerCount.load() == 0);
    REQUIRE(second->readerCount.load() == 0);
}

TEST_CASE("[Files] Waiting for background loading includes files not yet dispatched")
{
    if (!sfz::config::useThreads)
        SKIP("Nothing streams without threads");

    // A file promise queues the file for the background dispatching thread.
    // When freewheeling, `waitForBackgroundLoading` must wait for that file
    // even if the dispatching thread has not picked it up yet; otherwise
    // offline renders (e.g. many sfizz_render processes running at once)
    // play only the preloaded part of the sample.
    const FileId fileId { "looped_flute.wav" };
    for (int i = 0; i < 50; ++i) {
        FilePool pool;
        FileLoader loader { pool, testFilesDir(), config::preloadSize, false };
        FileDataPtr data = loader.loadFile(fileId, 0);
        REQUIRE(data);
        auto promise = pool.getFilePromise(data);
        REQUIRE(promise);
        const auto numFrames = static_cast<size_t>(promise->information.end) + 1;
        REQUIRE(promise->preloadedData.getNumFrames() < numFrames);
        pool.waitForBackgroundLoading();
        REQUIRE(promise->status.load() == FileData::Status::Done);
        REQUIRE(promise->getData().getNumFrames() == numFrames);
    }
}

TEST_CASE("[Files] Files loaded when freewheeling are collected once live again")
{
    if (!sfz::config::useThreads)
        SKIP("Nothing streams without threads");

    sfz::Synth synth;
    synth.setPreloadSize(1024);
    REQUIRE(synth.loadSfzString(testFile("freewheel_collection.sfz"),
        "<region> sample=looped_flute.wav loop_mode=no_loop"));
    FilePool& pool = synth.getResources().getFilePool();
    const FileDataPtr data = synth.getRegionView(0)->sampleData;
    REQUIRE(data);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };

    synth.enableFreeWheeling();
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    REQUIRE(data->status.load() == FileData::Status::Done);
    REQUIRE(data->availableFrames.load() == static_cast<size_t>(data->information.end) + 1);

    synth.allSoundOff();
    synth.renderBlock(buffer);
    REQUIRE(synth.getNumActiveVoices() == 0);

    // Make the file look idle for long enough to be collected.
    const auto oldNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count()
        - static_cast<int64_t>(10 * config::fileClearingPeriod) * 1000000000LL;
    data->lastViewerLeftNs.store(oldNs, std::memory_order_release);

    // Nothing is collected while freewheeling...
    pool.collectGarbage();
    REQUIRE(data->status.load() == FileData::Status::Done);

    // ...and the background garbage thread collects it promptly once live again.
    synth.disableFreeWheeling();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (data->status.load() != FileData::Status::Preloaded
        && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    REQUIRE(data->status.load() == FileData::Status::Preloaded);
    REQUIRE(data->availableFrames.load() == 0);
}

TEST_CASE("[Files] FileLoader reuses cached FileData until the file changes")
{
    TempDir tempDir { "sfizz_header_once" };
    const fs::path& dir = tempDir.path;
    REQUIRE(writeMonoFloatWav(dir / "a.wav", std::vector<float>(1000, 0.5f), 44100));

    const FileId fileId { "a.wav" };
    FilePool pool;
    {
        FileLoader loader { pool, dir, config::preloadSize, false };
        FileDataPtr data = loader.loadFile(fileId);
        REQUIRE(data);
        REQUIRE(data->information.end == 999);

        // Unchanged file on disk returns the exact same cached FileData.
        FileDataPtr data2 = loader.loadFile(fileId);
        REQUIRE(data2.get() == data.get());

        // Overwriting the file with a new size misses the cache.
        REQUIRE(writeMonoFloatWav(dir / "a.wav", std::vector<float>(2000, 0.5f), 44100));
        FileDataPtr updated = loader.loadFile(fileId);
        REQUIRE(updated);
        REQUIRE(updated->information.end == 1999);
        REQUIRE(updated.get() != data.get());
    }

    REQUIRE(writeMonoFloatWav(dir / "a.wav", std::vector<float>(3000, 0.5f), 44100));
    {
        FileLoader loader { pool, dir, config::preloadSize, false };
        FileDataPtr data = loader.loadFile(fileId);
        REQUIRE(data);
        REQUIRE(data->information.end == 2999);
    }
}

TEST_CASE("[Files] Many promises for one file in a burst all get the file")
{
    // A chord that plays the same file in many voices asks for its promise
    // many times in one block. A voice must not be refused because the queue
    // is full, least of all for a file that is already queued or streaming.
    const FileId fileId { "looped_flute.wav" };
    FilePool pool;
    FileLoader loader { pool, testFilesDir(), config::preloadSize, false };
    FileDataPtr data = loader.loadFile(fileId, 0);
    REQUIRE(data);

    constexpr int numPromises = 4 * config::maxVoices;
    std::vector<FileDataHolder> promises;
    promises.reserve(numPromises);
    for (int i = 0; i < numPromises; ++i)
        promises.push_back(pool.getFilePromise(data));

    const auto refused = std::count_if(promises.begin(), promises.end(),
        [](const FileDataHolder& promise) { return !promise; });
    CAPTURE(refused);
    REQUIRE(refused == 0);

    promises.clear();
    pool.waitForBackgroundLoading();
}

TEST_CASE("[Files] A voice reads only the frames streamed so far")
{
    if (!sfz::config::useThreads)
        SKIP("Nothing streams without threads");

    // While a file streams, the frames past those published are being
    // written by the loader. Make them NaN, publish only a part of the file,
    // and play it fast so the voice catches up with the "loader": no tap of
    // the interpolator may read the NaNs.
    const int quality = GENERATE(1, 2, 3, 10);
    CAPTURE(quality);

    sfz::Synth synth;
    synth.setPreloadSize(1024);
    synth.loadSfzString(testFile("streaming_taps.sfz"),
        "<region> sample=looped_flute.wav loop_mode=no_loop pitch_keycenter=60 transpose=24 sample_quality="
        + std::to_string(quality));

    FilePool& pool = synth.getResources().getFilePool();
    const FileDataPtr data = synth.getRegionView(0)->sampleData;
    REQUIRE(data);
    {
        auto promise = pool.getFilePromise(data);
        REQUIRE(promise);
        pool.waitForBackgroundLoading();
        REQUIRE(promise->status.load() == FileData::Status::Done);

        const size_t published = promise->preloadedData.getNumFrames() + 256;
        REQUIRE(published < promise->fileData.getNumFrames());
        for (size_t c = 0; c < promise->fileData.getNumChannels(); ++c) {
            auto channel = promise->fileData.getSpan(c);
            std::fill(channel.begin() + published, channel.end(), std::numeric_limits<float>::quiet_NaN());
        }
        promise->availableFrames.store(published, std::memory_order_release);
        promise->status.store(FileData::Status::Streaming, std::memory_order_release);
    }

    synth.noteOn(0, 60, 100);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    bool finite = true;
    for (int block = 0; block < 8; ++block) {
        synth.renderBlock(buffer);
        for (size_t c = 0; c < 2; ++c) {
            for (float x : buffer.getConstSpan(c))
                finite = finite && std::isfinite(x);
        }
    }
    REQUIRE(finite);
}

TEST_CASE("[Files] Two loaders sharing a FilePool reuse identical FileData")
{
    FilePool pool;
    FileLoader first { pool, testFilesDir(), 512, false };
    FileLoader second { pool, testFilesDir(), 512, false };

    FileDataPtr a = first.loadFile(FileId("kick.wav"), 0);
    FileDataPtr b = second.loadFile(FileId("kick.wav"), 0);
    REQUIRE(a);
    REQUIRE(b);
    REQUIRE(a.get() == b.get());
    REQUIRE(pool.getNumCachedFiles() == 1);
}

TEST_CASE("[Files] Loaders with different root directories do not collide")
{
    TempDir dirA { "sfizz_dir_a" };
    TempDir dirB { "sfizz_dir_b" };
    REQUIRE(writeMonoFloatWav(dirA.path / "kick.wav", std::vector<float>(1000, 0.25f), 44100));
    REQUIRE(writeMonoFloatWav(dirB.path / "kick.wav", std::vector<float>(1000, -0.75f), 44100));

    FilePool pool;
    FileLoader loaderA { pool, dirA.path, 512, false };
    FileLoader loaderB { pool, dirB.path, 512, false };

    FileDataPtr a = loaderA.loadFile(FileId("kick.wav"), 0);
    FileDataPtr b = loaderB.loadFile(FileId("kick.wav"), 0);
    REQUIRE(a);
    REQUIRE(b);
    REQUIRE(a.get() != b.get());
    REQUIRE(a->preloadedData.getConstSpan(0)[0] == Approx(0.25f));
    REQUIRE(b->preloadedData.getConstSpan(0)[0] == Approx(-0.75f));
    REQUIRE(pool.getNumCachedFiles() == 2);
}

TEST_CASE("[Files] Longer preload or RAM loading never mutates existing FileData")
{
    if (!sfz::config::useThreads)
        SKIP("Nothing streams without threads");

    FilePool pool;
    FileLoader shortLoader { pool, testFilesDir(), 256, false };
    FileDataPtr shortData = shortLoader.loadFile(FileId("looped_flute.wav"), 0);
    REQUIRE(shortData);
    const size_t initialFrames = shortData->preloadedData.getNumFrames();
    REQUIRE(!shortData->fullyLoaded);

    FileLoader longerLoader { pool, testFilesDir(), 256, false };
    FileDataPtr longerData = longerLoader.loadFile(FileId("looped_flute.wav"), 1024);
    REQUIRE(longerData);
    REQUIRE(longerData.get() != shortData.get());
    REQUIRE(longerData->preloadedData.getNumFrames() > initialFrames);
    REQUIRE(shortData->preloadedData.getNumFrames() == initialFrames);

    FileLoader ramLoader { pool, testFilesDir(), 256, true };
    FileDataPtr ramData = ramLoader.loadFile(FileId("looped_flute.wav"), 0);
    REQUIRE(ramData);
    REQUIRE(ramData->fullyLoaded);
    REQUIRE(ramData.get() != shortData.get());
    REQUIRE(ramData.get() != longerData.get());
    REQUIRE(shortData->preloadedData.getNumFrames() == initialFrames);
}

TEST_CASE("[Files] Editing a sample file on disk misses the cache without mutating old FileData")
{
    TempDir tempDir { "sfizz_cache_mtime" };
    const fs::path wavPath = tempDir.path / "sample.wav";
    REQUIRE(writeMonoFloatWav(wavPath, std::vector<float>(1000, 0.2f), 44100));

    FilePool pool;
    FileLoader first { pool, tempDir.path, 256, false };
    FileDataPtr data1 = first.loadFile(FileId("sample.wav"), 0);
    REQUIRE(data1);
    REQUIRE(data1->preloadedData.getConstSpan(0)[0] == Approx(0.2f));

    // Same file size, different content and explicitly bumped mtime.
    REQUIRE(writeMonoFloatWav(wavPath, std::vector<float>(1000, 0.8f), 44100));
    std::error_code ec;
    const auto oldTime = fs::last_write_time(wavPath, ec);
    REQUIRE(!ec);
    fs::last_write_time(wavPath, oldTime + std::chrono::seconds(2), ec);
    REQUIRE(!ec);

    FileLoader second { pool, tempDir.path, 256, false };
    FileDataPtr data2 = second.loadFile(FileId("sample.wav"), 0);
    REQUIRE(data2);
    REQUIRE(data2.get() != data1.get());
    REQUIRE(data1->preloadedData.getConstSpan(0)[0] == Approx(0.2f));
    REQUIRE(data2->preloadedData.getConstSpan(0)[0] == Approx(0.8f));
}

TEST_CASE("[Files] Dropping all FileDataPtrs and collecting garbage prunes the cache")
{
    FilePool pool;
    {
        FileLoader loader { pool, testFilesDir(), 512, false };
        FileDataPtr data = loader.loadFile(FileId("kick.wav"), 0);
        REQUIRE(data);
        REQUIRE(pool.getNumCachedFiles() == 1);
    }

    pool.collectGarbage();
    REQUIRE(pool.getNumCachedFiles() == 0);
}

TEST_CASE("[Files] A pool without threads loads the samples in full")
{
    TempDir tempDir { "sfizz_no_threads" };
    std::vector<float> frames(20000);
    for (size_t i = 0; i < frames.size(); ++i)
        frames[i] = static_cast<float>(i) / frames.size();

    REQUIRE(writeMonoFloatWav(tempDir.path / "ramp.wav", frames, 44100));

    FilePool pool { false };
    REQUIRE_FALSE(pool.usesThreads());
    FileLoader loader { pool, tempDir.path, 512, false };
    FileDataPtr data = loader.loadFile(FileId("ramp.wav"), 0);
    REQUIRE(data);
    REQUIRE(data->fullyLoaded);
    // Another preload size has nothing to change
    FileLoader smaller { pool, tempDir.path, 256, false };
    REQUIRE(smaller.loadFile(FileId("ramp.wav"), 0, false, true) == data);

    // The whole sample is there at once, and there is nothing to wait for
    FileDataHolder holder = pool.getFilePromise(data);
    REQUIRE(holder);
    const AudioSpan<const float> span = holder->getData();
    REQUIRE(span.getNumFrames() == frames.size());
    REQUIRE(span.getConstSpan(0)[frames.size() - 1] == Approx(frames.back()));
    pool.beginFreeWheeling();
    pool.waitForBackgroundLoading();
    pool.endFreeWheeling();
}

TEST_CASE("[Files] A pool without threads collects its garbage at the next load")
{
    FilePool pool { false };
    std::weak_ptr<FileData> weak;
    FileDataHolder holder;
    {
        FileLoader loader { pool, testFilesDir(), 512, false };
        FileDataPtr data = loader.loadFile(FileId("kick.wav"), 0);
        REQUIRE(data);
        weak = data;
        holder = pool.getFilePromise(data);
        pool.releaseWhenUnused(std::move(data));
    }

    // A voice still reads the data
    FileLoader { pool, testFilesDir(), 512, false };
    REQUIRE_FALSE(weak.expired());

    holder.reset();
    FileLoader { pool, testFilesDir(), 512, false };
    REQUIRE(weak.expired());
}

TEST_CASE("[Files] Reloading an SFZ reuses unchanged samples, drops removed ones, and reloads edited ones")
{
    TempDir tempDir { "sfizz_reload_reuse" };
    const fs::path keepWav = tempDir.path / "keep.wav";
    const fs::path dropWav = tempDir.path / "drop.wav";
    const fs::path editWav = tempDir.path / "edit.wav";
    REQUIRE(writeMonoFloatWav(keepWav, std::vector<float>(1000, 0.1f), 44100));
    REQUIRE(writeMonoFloatWav(dropWav, std::vector<float>(1000, 0.2f), 44100));
    REQUIRE(writeMonoFloatWav(editWav, std::vector<float>(1000, 0.3f), 44100));

    sfz::Synth synth;
    const fs::path sfzPath = tempDir.path / "kit.sfz";
    REQUIRE(synth.loadSfzString(sfzPath, R"(
        <region> key=60 sample=keep.wav
        <region> key=61 sample=drop.wav
        <region> key=62 sample=edit.wav
    )"));
    REQUIRE(synth.getNumPreloadedSamples() == 3);
    const FileData* keepPtrBefore = synth.getRegionView(0)->sampleData.get();
    const FileData* editPtrBefore = synth.getRegionView(2)->sampleData.get();
    REQUIRE(keepPtrBefore != nullptr);
    REQUIRE(editPtrBefore != nullptr);

    // Edit edit.wav with a bumped mtime so cache detects the change.
    REQUIRE(writeMonoFloatWav(editWav, std::vector<float>(1000, 0.9f), 44100));
    std::error_code ec;
    const auto oldTime = fs::last_write_time(editWav, ec);
    REQUIRE(!ec);
    fs::last_write_time(editWav, oldTime + std::chrono::seconds(2), ec);
    REQUIRE(!ec);

    // Reload same path without drop.wav.
    REQUIRE(synth.loadSfzString(sfzPath, R"(
        <region> key=60 sample=keep.wav
        <region> key=62 sample=edit.wav
    )"));
    REQUIRE(synth.getNumPreloadedSamples() == 2);
    REQUIRE(synth.getRegionView(0)->sampleData.get() == keepPtrBefore);
    REQUIRE(synth.getRegionView(1)->sampleData.get() != editPtrBefore);
    REQUIRE(synth.getRegionView(1)->sampleData->preloadedData.getConstSpan(0)[0] == Approx(0.9f));

    // The audio thread switches to the new instrument and hands back the
    // previous one, which the next load frees
    renderOneBlock(synth);
    REQUIRE(synth.loadSfzString(sfzPath, R"(
        <region> key=60 sample=keep.wav
        <region> key=62 sample=edit.wav
    )"));
    synth.getResources().getFilePool().collectGarbage();
    REQUIRE(synth.getResources().getFilePool().getNumCachedFiles() == 2);
}

TEST_CASE("[Files] WavetablePool::createFileWave does not pin raw PCM in FilePool")
{
    FilePool pool;
    WavetablePool wavePool;
    {
        FileLoader loader { pool, testFilesDir(), 512, false };
        REQUIRE(wavePool.createFileWave(loader, "ramp_wave.wav"));
        REQUIRE(wavePool.getFileWave("ramp_wave.wav") != nullptr);
    }

    pool.collectGarbage();
    REQUIRE(pool.getNumCachedFiles() == 0);
}

TEST_CASE("[Files] Synth::setPreloadSize reloads already-loaded regions when growing or shrinking")
{
    if (!sfz::config::useThreads)
        SKIP("Nothing streams without threads");

    sfz::Synth synth;
    synth.setPreloadSize(512);
    REQUIRE(synth.loadSfzString(testFile("preload_reload.sfz"), R"(
        <region> key=60 sample=looped_flute.wav offset=100
        <region> key=62 sample=looped_flute.wav
    )"));
    REQUIRE(synth.getNumPreloadedSamples() == 1);
    REQUIRE(synth.getRegionView(0)->sampleData->preloadedData.getNumFrames() == 512 + 100);
    REQUIRE(synth.getRegionView(0)->sampleData.get() == synth.getRegionView(1)->sampleData.get());

    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    const std::weak_ptr<FileData> firstData = synth.getRegionView(0)->sampleData;

    synth.setPreloadSize(2048);
    synth.renderBlock(buffer);
    const std::weak_ptr<FileData> secondData = synth.getRegionView(0)->sampleData;
    REQUIRE(synth.getNumPreloadedSamples() == 1);
    REQUIRE(synth.getRegionView(0)->sampleData->preloadedData.getNumFrames() == 2048 + 100);
    REQUIRE(synth.getRegionView(0)->sampleData.get() == synth.getRegionView(1)->sampleData.get());

    synth.setPreloadSize(256);
    synth.renderBlock(buffer);
    REQUIRE(synth.getNumPreloadedSamples() == 1);
    REQUIRE(synth.getRegionView(0)->sampleData->preloadedData.getNumFrames() == 256 + 100);
    REQUIRE(synth.getRegionView(0)->sampleData.get() == synth.getRegionView(1)->sampleData.get());

    // The note still reads the first data, which goes once the note has ended
    FilePool& filePool = synth.getResources().getFilePool();
    filePool.waitForBackgroundLoading();
    filePool.collectGarbage();
    REQUIRE(synth.getNumActiveVoices() == 1);
    REQUIRE(!firstData.expired());
    REQUIRE(secondData.expired());
    synth.allSoundOff();
    filePool.collectGarbage();
    REQUIRE(firstData.expired());
    REQUIRE(synth.getResources().getFilePool().getNumCachedFiles() == 1);
}

TEST_CASE("[Files] File wavetables are stored and shared on Region::waveData")
{
    sfz::Synth synth;
    REQUIRE(synth.loadSfzString(testFile("shared_wave.sfz"), R"(
        <region> key=60 sample=ramp_wave.wav oscillator=on
        <region> key=62 sample=ramp_wave.wav oscillator=on
    )"));

    const auto* r0 = synth.getRegionView(0);
    const auto* r1 = synth.getRegionView(1);
    REQUIRE(r0 != nullptr);
    REQUIRE(r1 != nullptr);
    REQUIRE(r0->waveData != nullptr);
    REQUIRE(r0->waveData.get() == r1->waveData.get());

    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.noteOn(0, 60, 100);
    synth.renderBlock(buffer);
    float peak = 0.0f;
    for (float s : buffer.getConstSpan(0))
        peak = std::max(peak, std::abs(s));

    REQUIRE(peak > 0.01f);
}
