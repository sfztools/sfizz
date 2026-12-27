// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "sfizz/AudioReader.h"
#include "sfizz/FileMetadata.h"
#include "sfizz/FilePool.h"
#include "sfizz/FileSource.h"
#include "sfizz/HostFileSource.h"
#include "sfizz/Region.h"
#include "sfizz/Synth.h"
#include "sfizz/parser/Parser.h"
#include "sfizz/parser/ParserListener.h"
#include "TestHelpers.h"
#include "Catch.h"
#include <absl/strings/escaping.h>
#include <absl/strings/match.h>
#include <absl/strings/str_cat.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#if !defined(_WIN32)
#include <sys/stat.h>
#endif
using namespace sfz;

namespace {

using FileContents = std::shared_ptr<const std::string>;

// With its namespace, since Windows has an OpenFile function
class MemoryFile : public sfz::OpenFile {
public:
    explicit MemoryFile(FileContents contents)
        : contents_(std::move(contents))
    {
    }

    int64_t read(uint64_t offset, void* buffer, size_t count) override
    {
        if (offset >= contents_->size())
            return 0;

        // Give less than asked for, as a source may do
        count = std::min({ count, contents_->size() - static_cast<size_t>(offset), size_t { 1000 } });
        std::memcpy(buffer, contents_->data() + offset, count);
        return static_cast<int64_t>(count);
    }

    int64_t size() override { return static_cast<int64_t>(contents_->size()); }

private:
    FileContents contents_;
};

/**
 * @brief Files in memory, in directories which do not exist on the disk.
 */
class MemorySource : public FileSource {
public:
    void add(const std::string& path, std::string contents)
    {
        files_[path] = std::make_shared<const std::string>(std::move(contents));
    }

    bool findName(const fs::path& directory, std::string& name, std::string& error) const override
    {
        const std::string wanted = (directory / name).generic_string();
        if (files_.count(wanted) > 0)
            return true;

        for (const auto& file : files_) {
            if (absl::EqualsIgnoreCase(file.first, wanted)) {
                name = file.first.substr(file.first.size() - name.size());
                return true;
            }
        }

        error = "No such file: " + name;
        return false;
    }

    absl::optional<ResolvedFile> resolve(const fs::path& directory, const std::string& name) const override
    {
        const fs::path path = directory / name;
        const auto it = files_.find(path.generic_string());
        if (it == files_.end())
            return {};

        ResolvedFile file;
        file.path = path;
        file.size = it->second->size();
        return file;
    }

    std::unique_ptr<sfz::OpenFile> open(const fs::path& path) const override
    {
        const auto it = files_.find(path.generic_string());
        if (it == files_.end())
            return {};

        ++numOpened;
        return std::make_unique<MemoryFile>(it->second);
    }

    mutable std::atomic<int> numOpened { 0 };

private:
    std::map<std::string, FileContents> files_;
};

// The parser completes the other paths with the current directory. On Windows,
// it adds the current drive to those which start with a slash.
#if defined(_WIN32)
const std::string absoluteDir { "C:/nowhere" };
#else
const std::string absoluteDir { "/nowhere" };
#endif

std::string readTestFile(const std::string& name)
{
    std::ifstream stream { testFile(name), std::ios::binary };
    return { std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>() };
}

struct OpcodeCollector : ParserListener {
    std::vector<std::string> samples;
    void onParseFullBlock(const std::string&, const std::vector<Opcode>& opcodes) override
    {
        for (const Opcode& opcode : opcodes) {
            if (opcode.name == "sample")
                samples.push_back(opcode.value);
        }
    }
};

std::vector<float> readAll(AudioReader& reader)
{
    std::vector<float> data(static_cast<size_t>(reader.frames()) * reader.channels());
    const size_t frames = reader.readNextBlock(data.data(), static_cast<size_t>(reader.frames()));
    data.resize(frames * reader.channels());
    return data;
}

/// A mono 16-bit AIFF file at 44.1 kHz
std::string makeAiff(const std::vector<int16_t>& samples)
{
    std::string file;
    auto put = [&file](uint32_t value, int bytes) {
        while (bytes-- > 0)
            file.push_back(static_cast<char>((value >> (8 * bytes)) & 0xff));
    };

    const auto numFrames = static_cast<uint32_t>(samples.size());
    file += "FORM";
    put(4 + 26 + 16 + 2 * numFrames, 4);
    file += "AIFFCOMM";
    put(18, 4);
    put(1, 2);
    put(numFrames, 4);
    put(16, 2);
    // 44100 as an 80-bit float
    put(0x400e, 2);
    put(0xac440000, 4);
    put(0, 4);
    file += "SSND";
    put(8 + 2 * numFrames, 4);
    put(0, 4);
    put(0, 4);
    for (int16_t sample : samples)
        put(static_cast<uint16_t>(sample), 2);

    return file;
}

} // namespace

TEST_CASE("[FileSource] The parser reads the files and their includes from its source")
{
    auto source = std::make_shared<MemorySource>();
    source->add(absoluteDir + "/main.sfz", "<region> sample=a.wav\n#include \"sub/other.sfz\"\n");
    source->add(absoluteDir + "/sub/other.sfz", "<region> sample=b.wav\n#include \"sub/missing.sfz\"\n");

    OpcodeCollector collector;
    Parser parser;
    parser.setListener(&collector);
    parser.setFileSource(source);
    parser.parseFile(absoluteDir + "/main.sfz");
    REQUIRE( collector.samples == std::vector<std::string> { "a.wav", "b.wav" } );
    REQUIRE( parser.getIncludedFiles().size() == 2 );
    REQUIRE( parser.getErrorCount() == 1 );
}

TEST_CASE("[FileSource] An SFZ file longer than one read")
{
    auto source = std::make_shared<MemorySource>();
    source->add(absoluteDir + "/main.sfz",
        "<region> sample=a.wav\n//" + std::string(200000, 'x') + "\n<region> sample=b.wav");

    OpcodeCollector collector;
    Parser parser;
    parser.setListener(&collector);
    parser.setFileSource(source);
    parser.parseFile(absoluteDir + "/main.sfz");
    REQUIRE( collector.samples == std::vector<std::string> { "a.wav", "b.wav" } );
}

TEST_CASE("[FileSource] Samples decode the same from the file system and from another source")
{
    auto source = std::make_shared<MemorySource>();

    std::vector<std::string> names {
        "kick.wav", "kick.flac", "stereo_sample.wav", "looped_flute.wav", "root_key_38.flac",
    };
#if !defined(SFIZZ_USE_SNDFILE)
    names.push_back("kick.wv");
#endif
    for (const std::string& name : names) {
        source->add("/nowhere/" + name, readTestFile(name));
        for (bool reverse : { false, true }) {
            INFO(name << (reverse ? " reversed" : ""));
            std::error_code ec;
            AudioReaderPtr expected = createAudioReader(testFile(name), reverse, &ec);
            REQUIRE( !ec );
            AudioReaderPtr reader = createAudioReader(*source, "/nowhere/" + name, reverse, &ec);
            REQUIRE( !ec );
            REQUIRE( reader->channels() == expected->channels() );
            REQUIRE( reader->sampleRate() == expected->sampleRate() );
            REQUIRE( reader->frames() > 0 );

            // The metadata can be read between two blocks of audio
            InstrumentInfo expectedInfo {};
            InstrumentInfo info {};
            const bool hasInfo = expected->getInstrumentInfo(expectedInfo);
            REQUIRE( reader->getInstrumentInfo(info) == hasInfo );
            REQUIRE( info.basenote == expectedInfo.basenote );
            REQUIRE( info.loop_count == expectedInfo.loop_count );
            REQUIRE( info.loops[0].start == expectedInfo.loops[0].start );
            REQUIRE( info.loops[0].end == expectedInfo.loops[0].end );

            REQUIRE( readAll(*reader) == readAll(*expected) );
        }
    }

    std::error_code ec;
    createAudioReader(*source, "/nowhere/missing.wav", false, &ec);
    REQUIRE( ec );
}

TEST_CASE("[FileSource] Samples decode the same from the file system and from memory")
{
    std::vector<std::string> names { "kick.wav", "kick.flac", "stereo_sample.wav", "looped_flute.wav" };
#if !defined(SFIZZ_USE_SNDFILE)
    names.push_back("kick.wv");
#endif
    for (const std::string& name : names) {
        const std::string contents = readTestFile(name);
        // The name helps to find the format, but does not have to
        for (const std::string& memoryName : { name, std::string {} }) {
            for (bool reverse : { false, true }) {
                INFO(name << " as \"" << memoryName << "\"" << (reverse ? " reversed" : ""));
                std::error_code ec;
                AudioReaderPtr expected = createAudioReader(testFile(name), reverse, &ec);
                REQUIRE( !ec );
                AudioReaderPtr reader = createAudioReaderFromMemory(contents.data(), contents.size(), memoryName, reverse, &ec);
                REQUIRE( !ec );
                REQUIRE( reader->channels() == expected->channels() );
                REQUIRE( reader->sampleRate() == expected->sampleRate() );
                REQUIRE( reader->frames() == expected->frames() );

                InstrumentInfo expectedInfo {};
                InstrumentInfo info {};
                const bool hasInfo = expected->getInstrumentInfo(expectedInfo);
                REQUIRE( reader->getInstrumentInfo(info) == hasInfo );
                REQUIRE( info.loop_count == expectedInfo.loop_count );
                REQUIRE( info.loops[0].end == expectedInfo.loops[0].end );

                const std::vector<float> samples = readAll(*reader);
                REQUIRE( !samples.empty() );
                REQUIRE( samples == readAll(*expected) );
            }
        }
    }

    const std::string garbage(100, 'x');
    for (size_t size : { size_t { 0 }, garbage.size() }) {
        std::error_code ec;
        createAudioReaderFromMemory(garbage.data(), size, "garbage.wav", false, &ec);
        REQUIRE( ec );
    }
}

TEST_CASE("[FileSource] Embedded samples of every format")
{
    std::vector<int16_t> ramp;
    for (int i = 0; i < 5000; ++i)
        ramp.push_back(static_cast<int16_t>(i * 7919));

    struct Sample {
        std::string name;
        std::string contents;
        size_t frames;
        double sampleRate;
    };
    std::vector<Sample> samples {
        { "a.wav", readTestFile("kick.wav"), 44012, 44100 },
        { "a.flac", readTestFile("kick.flac"), 44012, 44100 },
        { "a.aiff", makeAiff(ramp), ramp.size(), 44100 },
    };
#if !defined(SFIZZ_USE_SNDFILE)
    samples.push_back({ "a.wv", readTestFile("kick.wv"), 44012, 44100 });
    samples.push_back({ "a_00011030.audio", std::string(2000, '\x40'), 1000, 48000 });
#endif

    for (const Sample& sample : samples) {
        INFO(sample.name);
        Synth synth;
        REQUIRE( synth.loadSfzString(absoluteDir + "/main.sfz",
            absl::StrCat("<region> key=60 sample=", sample.name, "\n<sample> name=", sample.name,
                " base64data=", absl::Base64Escape(sample.contents))) );
        REQUIRE( synth.getNumRegions() == 1 );

        const FileDataPtr data = synth.getRegionView(0)->sampleData;
        REQUIRE( data );
        REQUIRE( data->fullyLoaded );
        REQUIRE( data->information.numChannels == 1 );
        REQUIRE( data->information.sampleRate == sample.sampleRate );
        REQUIRE( data->preloadedData.getNumFrames() == sample.frames );
        const auto left = data->preloadedData.getConstSpan(0);
        REQUIRE( std::any_of(left.begin(), left.end(), [](float value) { return value != 0.0f; }) );
    }
}

#if !defined(SFIZZ_USE_SNDFILE)
TEST_CASE("[FileSource] AIFF and raw PCM decode from a source")
{
    std::vector<int16_t> samples;
    for (int i = 0; i < 5000; ++i)
        samples.push_back(static_cast<int16_t>(i * 7919));

    std::string raw;
    for (int16_t sample : samples) {
        raw.push_back(static_cast<char>(sample & 0xff));
        raw.push_back(static_cast<char>((sample >> 8) & 0xff));
    }

    MemorySource source;
    source.add("/nowhere/a.aiff", makeAiff(samples));
    source.add("/nowhere/a_0001102C.audio", raw);

    for (const char* path : { "/nowhere/a.aiff", "/nowhere/a_0001102C.audio" }) {
        INFO(path);
        std::error_code ec;
        AudioReaderPtr reader = createAudioReader(source, path, false, &ec);
        REQUIRE( !ec );
        REQUIRE( reader->channels() == 1 );
        const std::vector<float> data = readAll(*reader);
        REQUIRE( data.size() == samples.size() );
        for (size_t i = 0; i < data.size(); ++i)
            REQUIRE( data[i] == samples[i] / 32768.0f );
    }
}
#endif

TEST_CASE("[FileSource] The loader finds, loads and streams from its source")
{
    if (!sfz::config::useThreads)
        SKIP("Nothing streams without threads");

    FilePool pool;
    auto source = std::make_shared<MemorySource>();
    source->add("/nowhere/samples/Kick.wav", readTestFile("kick.wav"));
    const std::weak_ptr<MemorySource> weakSource = source;

    FileDataPtr data;
    {
        FileLoader loader { pool, "/nowhere", 256, false, {}, nullptr, source };
        FileId missing { "samples/snare.wav" };
        REQUIRE( !loader.checkSampleId(missing) );

        FileId id { "samples/kick.WAV" };
        REQUIRE( loader.checkSampleId(id) );
        REQUIRE( id.filename() == "samples/Kick.wav" );
        data = loader.loadFile(id);
    }
    REQUIRE( data );
    REQUIRE( !data->fullyLoaded );
    REQUIRE( data->preloadedData.getNumFrames() == 256 );

    // The sample data keeps the source to stream from it
    source.reset();
    REQUIRE( !weakSource.expired() );
    {
        FileDataHolder holder = pool.getFilePromise(data);
        pool.waitForBackgroundLoading();
        REQUIRE( data->status == FileData::Status::Done );
        REQUIRE( holder->getData().getNumFrames() == static_cast<size_t>(data->information.end) + 1 );
    }
    REQUIRE( weakSource.lock()->numOpened == 2 );

    data.reset();
    pool.collectGarbage();
    REQUIRE( weakSource.expired() );
}

TEST_CASE("[FileSource] Two sources do not share the samples of the same name")
{
    FilePool pool;
    auto kick = std::make_shared<MemorySource>();
    kick->add("/nowhere/a.wav", readTestFile("kick.wav"));
    auto sameKick = std::make_shared<MemorySource>();
    sameKick->add("/nowhere/a.wav", readTestFile("kick.wav"));

    FileLoader first { pool, "/nowhere", 256, false, {}, nullptr, kick };
    FileLoader second { pool, "/nowhere", 256, false, {}, nullptr, sameKick };
    const FileId id { "a.wav" };
    const FileDataPtr data = first.loadFile(id);
    REQUIRE( data );
    REQUIRE( first.loadFile(id) == data );
    const FileDataPtr otherData = second.loadFile(id);
    REQUIRE( otherData );
    REQUIRE( otherData != data );
}

TEST_CASE("[FileSource] The cache does not keep a source without its samples")
{
    auto source = std::make_shared<MemorySource>();
    source->add(absoluteDir + "/kick.wav", readTestFile("kick.wav"));
    const std::weak_ptr<MemorySource> watched = source;

    FilePool pool;
    FileDataPtr data = FileLoader { pool, absoluteDir, 256, false, {}, nullptr, source }.loadFile(FileId("kick.wav"), 0);
    source.reset();
    REQUIRE( data );
    REQUIRE( !watched.expired() );

    // Before the garbage collection, which does not run when freewheeling
    pool.beginFreeWheeling();
    data.reset();
    REQUIRE( watched.expired() );
    pool.endFreeWheeling();
}

TEST_CASE("[FileSource] File system reader")
{
    const FileSource& source = *FileSource::fileSystem();
    REQUIRE( !source.open(testFile("no_such_file.wav")) );

    const std::string expected = readTestFile("kick.wav");
    const auto file = source.open(testFile("kick.wav"));
    REQUIRE( file );

    char bytes[4] {};
    REQUIRE( file->read(8, bytes, 4) == 4 );
    REQUIRE( std::string(bytes, 4) == "WAVE" );
    REQUIRE( file->size() == static_cast<int64_t>(expected.size()) );
    REQUIRE( file->read(0, bytes, 4) == 4 );
    REQUIRE( std::string(bytes, 4) == "RIFF" );
    REQUIRE( file->read(expected.size() - 2, bytes, 4) == 2 );
    REQUIRE( file->read(expected.size(), bytes, 4) == 0 );
    REQUIRE( file->read(expected.size() + 100, bytes, 4) == 0 );
}

TEST_CASE("[FileSource] Files in memory which only differ by their casing")
{
    MemoryFileSource source;
    for (const char* path : { "Kit/B.wav", "Kit/a.wav", "Kit/A.wav", "Kit/ab.wav" })
        source.addFile(path, path, std::strlen(path));

    const auto resolve = [&source](const std::string& path) {
        std::string id;
        int64_t version = 0;
        return source.resolvePath(path, id, version) ? id : std::string {};
    };
    REQUIRE( resolve("Kit/a.wav") == "Kit/a.wav" );
    REQUIRE( resolve("Kit/A.wav") == "Kit/A.wav" );
    REQUIRE( resolve("kit/b.WAV") == "Kit/B.wav" );
    REQUIRE( resolve("KIT/AB.wav") == "Kit/ab.wav" );
    REQUIRE( resolve("Kit/c.wav").empty() );
    REQUIRE( resolve("Kit/a.wa").empty() );

    REQUIRE( source.removeFile("Kit/A.wav") );
    REQUIRE( resolve("Kit/A.wav") == "Kit/a.wav" );
    REQUIRE_FALSE( source.removeFile("Kit/A.wav") );
}

TEST_CASE("[FileSource] Empty files in memory")
{
    MemoryFileSource source;
    source.addFile("empty.wav", nullptr, 0);
    const auto file = source.open("empty.wav");
    REQUIRE( file );
    REQUIRE( file->size() == 0 );
    REQUIRE( file->read(0, nullptr, 0) == 0 );
}

#if !defined(_WIN32)
TEST_CASE("[FileSource] A pipe reads in sequence, even after asking for its size")
{
    const TempDir dir;
    const fs::path path = dir.path / "pipe";
    REQUIRE( mkfifo(path.c_str(), 0600) == 0 );
    std::thread writer([&path] { std::ofstream(path, std::ios::binary) << "RIFFWAVE"; });
    const auto file = FileSource::fileSystem()->open(path);
    writer.join();
    REQUIRE( file );

    char bytes[4] {};
    REQUIRE( file->read(0, bytes, 4) == 4 );
    REQUIRE( file->size() == -1 );
    REQUIRE( file->read(4, bytes, 4) == 4 );
    REQUIRE( std::string(bytes, 4) == "WAVE" );
    REQUIRE( file->read(8, bytes, 4) == 0 );
}
#endif
