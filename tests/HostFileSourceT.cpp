// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// The files that a host gives through the public API

#include "Catch.h"
#include "TestHelpers.h"
#include "sfizz.h"
#include "sfizz/Config.h"
#include "sfizz/HostFileSource.h"
#include <catch2/generators/catch_generators.hpp>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr int sampleRate { 48000 };
constexpr int blockSize { 256 };
constexpr uint32_t sampleFrames { sampleRate };

struct SynthDeleter {
    void operator()(sfizz_synth_t* synth) const { sfizz_free(synth); }
};
using SynthPtr = std::unique_ptr<sfizz_synth_t, SynthDeleter>;

struct SourceDeleter {
    void operator()(sfizz_file_source_t* source) const { sfizz_free_file_source(source); }
};
using SourcePtr = std::unique_ptr<sfizz_file_source_t, SourceDeleter>;

// A 16-bit WAV file with a constant level, so that any gap can be seen in the output
std::string makeConstantWav(int16_t level, uint32_t numFrames = sampleFrames, uint32_t numChannels = 1)
{
    std::string wav;
    const auto append = [&wav](uint32_t value, int numBytes) {
        for (int i = 0; i < numBytes; ++i)
            wav.push_back(static_cast<char>((value >> (8 * i)) & 0xff));
    };
    const uint32_t dataSize = 2 * numChannels * numFrames;
    wav += "RIFF";
    append(36 + dataSize, 4);
    wav += "WAVEfmt ";
    append(16, 4); // Size of the format chunk
    append(1, 2); // PCM
    append(numChannels, 2); // Channels
    append(sampleRate, 4);
    append(2 * numChannels * sampleRate, 4); // Bytes per second
    append(2 * numChannels, 2); // Bytes per frame
    append(16, 2); // Bits per sample
    wav += "data";
    append(dataSize, 4);
    for (uint32_t i = 0; i < numChannels * numFrames; ++i)
        append(static_cast<uint16_t>(level), 2);

    return wav;
}

/**
 * @brief What an Android application could do: the files are found by path, and
 * opened by an identifier which is not one.
 */
struct TestHost {
    struct Handle {
        const std::string* contents;
    };

    std::map<std::string, std::string> files; // by path
    std::string lastId;
    int64_t version { 1 };

    std::mutex mutex;
    std::set<std::string> found;
    std::set<std::string> missing;
    std::map<std::string, int> numOpened; // by path
    std::atomic<int> openFiles { 0 };
    std::atomic<int> numReleased { 0 };

    static constexpr const char* scheme { "content://documents/tree/42/" };

    static bool resolve(void* data, const char* path, const char** id, int64_t* version)
    {
        auto& host = *static_cast<TestHost*>(data);
        std::lock_guard<std::mutex> lock { host.mutex };
        if (host.files.count(path) == 0) {
            host.missing.insert(path);
            return false;
        }

        host.found.insert(path);
        host.lastId = std::string(scheme) + path;
        *id = host.lastId.c_str();
        *version = host.version;
        return true;
    }

    static void* open(void* data, const char* id)
    {
        auto& host = *static_cast<TestHost*>(data);
        const std::string prefix { scheme };
        const std::string text { id };
        if (text.compare(0, prefix.size(), prefix) != 0)
            return nullptr;

        std::lock_guard<std::mutex> lock { host.mutex };
        const auto it = host.files.find(text.substr(prefix.size()));
        if (it == host.files.end())
            return nullptr;

        ++host.numOpened[it->first];
        ++host.openFiles;
        return new Handle { &it->second };
    }

    static int64_t read(void*, void* file, uint64_t offset, void* buffer, size_t count)
    {
        const std::string& contents = *static_cast<Handle*>(file)->contents;
        if (offset >= contents.size())
            return 0;

        // Give less than asked for, as a host may do
        count = std::min({ count, contents.size() - static_cast<size_t>(offset), size_t { 1000 } });
        std::memcpy(buffer, contents.data() + offset, count);
        return static_cast<int64_t>(count);
    }

    static int64_t size(void*, void* file)
    {
        return static_cast<int64_t>(static_cast<Handle*>(file)->contents->size());
    }

    static void close(void* data, void* file)
    {
        delete static_cast<Handle*>(file);
        --static_cast<TestHost*>(data)->openFiles;
    }

    static void release(void* data) { ++static_cast<TestHost*>(data)->numReleased; }

    SourcePtr makeSource()
    {
        const sfizz_file_callbacks_t callbacks { resolve, open, read, size, close, release };
        return SourcePtr { sfizz_create_file_source(&callbacks, this) };
    }

    int getNumOpened(const std::string& path)
    {
        std::lock_guard<std::mutex> lock { mutex };
        return numOpened[path];
    }
};

SynthPtr makeSynth()
{
    SynthPtr synth { sfizz_create_synth() };
    sfizz_set_sample_rate(synth.get(), sampleRate);
    sfizz_set_samples_per_block(synth.get(), blockSize);
    return synth;
}

struct Levels {
    float minimum;
    float maximum;
};

Levels render(sfizz_synth_t* synth, int numBlocks)
{
    std::vector<float> left(blockSize);
    std::vector<float> right(blockSize);
    float* channels[] = { left.data(), right.data() };
    Levels levels { 100.0f, -100.0f };
    for (int i = 0; i < numBlocks; ++i) {
        sfizz_render_block(synth, channels, 2, blockSize);
        const auto range = std::minmax_element(left.begin(), left.end());
        levels.minimum = std::min(levels.minimum, *range.first);
        levels.maximum = std::max(levels.maximum, *range.second);
    }
    return levels;
}

constexpr int firstBlocks { 4 }; // Contains the attack
// The rest of the sample, with a margin so that the rendering stops before its end
constexpr int steadyBlocks { static_cast<int>(sampleFrames) / blockSize - 2 * firstBlocks };

int64_t queryCount(sfizz_synth_t* synth, const char* path)
{
    sfizz_value_t value {};
    REQUIRE( sfizz_query_instrument(synth, path, &value) );
    if (value.type == 'i')
        return value.i;

    REQUIRE( value.type == 'h' );
    return value.h;
}

std::vector<std::string> queryMissingFiles(sfizz_synth_t* synth)
{
    std::vector<std::string> missing;
    const int64_t count = queryCount(synth, "/num_missing_files");
    for (int64_t i = 0; i < count; ++i) {
        sfizz_value_t value {};
        const std::string path = "/missing_file" + std::to_string(i);
        REQUIRE( sfizz_query_instrument(synth, path.c_str(), &value) );
        REQUIRE( value.type == 's' );
        missing.emplace_back(value.s);
    }
    return missing;
}

void requireWholeSample(sfizz_synth_t* synth)
{
    sfizz_value_t preloadSize {};
    REQUIRE( sfizz_get_option(synth, "/preload_size", &preloadSize) );
    REQUIRE( preloadSize.type == 'h' );
    REQUIRE( preloadSize.h < static_cast<int64_t>(sampleFrames / 2) );
    sfizz_enable_freewheeling(synth);
    sfizz_send_note_on(synth, 0, 60, 127);
    render(synth, firstBlocks);
    REQUIRE( render(synth, steadyBlocks).minimum > 0.1f );
    sfizz_all_sound_off(synth);
    sfizz_disable_freewheeling(synth);
}

void add(sfizz_file_source_t* source, const std::string& path, const std::string& contents)
{
    REQUIRE( sfizz_add_memory_file(source, path.c_str(), contents.data(), contents.size()) );
}

const std::string region { "<region> key=60 pitch_keycenter=60 sample=" };

} // namespace

TEST_CASE("[HostFileSource] Loads and plays an instrument through the functions of the host")
{
    TestHost host;
    host.files["Piano/main.sfz"] = "#include \"parts/region.sfzh\"\n" + region + "missing.wav\n";
    host.files["Piano/parts/region.sfzh"] = region + "..\\Samples\\long.wav\n";
    host.files["Samples/long.wav"] = makeConstantWav(16384);

    SynthPtr synth = makeSynth();
    {
        const SourcePtr source = host.makeSource();
        REQUIRE( source );
        REQUIRE( sfizz_load_file_from_source(synth.get(), "Piano/main.sfz", source.get()) );
    }
    REQUIRE( queryCount(synth.get(), "/num_regions") == 2 );
    REQUIRE( queryCount(synth.get(), "/num_samples") == 1 );
    REQUIRE( host.found == std::set<std::string> { "Piano/main.sfz", "Piano/parts/region.sfzh", "Samples/long.wav" } );
    REQUIRE( host.missing == std::set<std::string> { "Piano/missing.wav" } );
    REQUIRE( host.numReleased == 0 );
    REQUIRE_FALSE( sfizz_should_reload_file(synth.get()) );

    // The source works without its handle, to stream and to change the preload size
    requireWholeSample(synth.get());
    const int numOpened = host.getNumOpened("Samples/long.wav");
    REQUIRE( numOpened == (sfz::config::useThreads ? 2 : 1) );
    sfizz_set_preload_size(synth.get(), 1024);
    REQUIRE( host.getNumOpened("Samples/long.wav") == (sfz::config::useThreads ? numOpened + 1 : numOpened) );
    requireWholeSample(synth.get());

    synth.reset();
    REQUIRE( host.numReleased == 1 );
    REQUIRE( host.openFiles == 0 );
}

TEST_CASE("[HostFileSource] Streams from the host in the background")
{
    if (!sfz::config::useThreads)
        SKIP("Nothing streams without threads");

    TestHost host;
    host.files["long.wav"] = makeConstantWav(16384);
    SynthPtr synth = makeSynth();
    REQUIRE( sfizz_load_string_from_source(synth.get(), "main.sfz", (region + "long.wav").c_str(), host.makeSource().get()) );
    REQUIRE( host.found == std::set<std::string> { "long.wav" } );

    sfizz_send_note_on(synth.get(), 0, 60, 127);
    render(synth.get(), firstBlocks);
    // The rendering below is faster than real time, so let the loading threads finish first
    for (int i = 0; i < 500 && (host.getNumOpened("long.wav") < 2 || host.openFiles > 0); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    REQUIRE( render(synth.get(), steadyBlocks).minimum > 0.1f );
}

TEST_CASE("[HostFileSource] A replaced instrument plays out from its own source")
{
    // The same paths, with other files
    TestHost loud;
    loud.files["main.sfz"] = region + "a.wav";
    loud.files["a.wav"] = makeConstantWav(16384);
    TestHost negative;
    negative.files["main.sfz"] = region + "a.wav";
    negative.files["a.wav"] = makeConstantWav(-16384);

    SynthPtr synth = makeSynth();
    sfizz_enable_freewheeling(synth.get());
    REQUIRE( sfizz_load_file_from_source(synth.get(), "main.sfz", loud.makeSource().get()) );
    sfizz_send_note_on(synth.get(), 0, 60, 127);

    // Its sample starts to stream after the load
    REQUIRE( sfizz_load_file_from_source(synth.get(), "main.sfz", negative.makeSource().get()) );
    render(synth.get(), firstBlocks);
    REQUIRE( render(synth.get(), steadyBlocks).minimum > 0.1f );
    REQUIRE( loud.numReleased == 0 );
    render(synth.get(), 4 * firstBlocks);

    sfizz_send_note_on(synth.get(), 0, 60, 127);
    render(synth.get(), firstBlocks);
    REQUIRE( render(synth.get(), steadyBlocks).maximum < -0.1f );

    synth.reset();
    REQUIRE( loud.numReleased == 1 );
    REQUIRE( negative.numReleased == 1 );
}

TEST_CASE("[HostFileSource] The same path in another source is another file")
{
    TestHost host;
    host.files["main.sfz"] = "<control> set_cc20=10 <region> sample=*sine locc21=1";
    TestHost other;
    other.files = host.files;
    const SourcePtr source = host.makeSource();
    const SourcePtr otherSource = other.makeSource();

    const SynthPtr synth = makeSynth();
    sfizz_synth_t* handle = synth.get();
    const auto getCC20 = [handle] {
        render(handle, 1);
        float value = -1.0f;
        sfizz_client_t* client = sfizz_create_client(&value);
        sfizz_set_receive_callback(client, [](void* data, int, const char*, const char* sig, const sfizz_arg_t* args) {
            if (sig[0] == 'f')
                *static_cast<float*>(data) = args[0].f;
        });
        sfizz_send_message(handle, client, 0, "/cc20/value", "", nullptr);
        sfizz_delete_client(client);
        return value;
    };

    REQUIRE( sfizz_load_file_from_source(handle, "main.sfz", source.get()) );
    render(handle, 1);
    sfizz_send_cc(handle, 0, 20, 127);
    REQUIRE( getCC20() == 1.0f );
    REQUIRE( sfizz_load_file_from_source(handle, "main.sfz", source.get()) );
    REQUIRE( getCC20() == 1.0f );
    REQUIRE( sfizz_load_file_from_source(handle, "main.sfz", otherSource.get()) );
    REQUIRE( getCC20() < 0.1f );
}

TEST_CASE("[HostFileSource] Reloading shares the samples which did not change")
{
    TestHost host;
    host.files["main.sfz"] = region + "a.wav";
    host.files["a.wav"] = makeConstantWav(16384);
    const SourcePtr source = host.makeSource();
    SynthPtr synth = makeSynth();
    REQUIRE( sfizz_load_file_from_source(synth.get(), "main.sfz", source.get()) );
    REQUIRE( sfizz_load_file_from_source(synth.get(), "main.sfz", source.get()) );
    REQUIRE( host.getNumOpened("main.sfz") == 2 );
    REQUIRE( host.getNumOpened("a.wav") == 1 );

    host.version = 2;
    REQUIRE( sfizz_load_file_from_source(synth.get(), "main.sfz", source.get()) );
    REQUIRE( host.getNumOpened("a.wav") == 2 );
}

TEST_CASE("[HostFileSource] A host downloads what a load did not find")
{
    TestHost server;
    server.files["Kit/main.sfz"] = "#include \"regions.sfzh\"";
    server.files["Kit/regions.sfzh"] = "<control> default_path=../Samples/ <global> sample=a.wav\n"
        "<region> key=60 <region> key=61 <group> sample=b.wav <region> key=62";
    server.files["Samples/a.wav"] = makeConstantWav(16384, 1000);
    server.files["Samples/b.wav"] = makeConstantWav(16384, 1000);

    TestHost host;
    const SourcePtr source = host.makeSource();
    SynthPtr synth = makeSynth();
    int numLoads = 0;
    bool loaded = false;
    do {
        host.missing.clear();
        loaded = sfizz_load_file_from_source(synth.get(), "Kit/main.sfz", source.get());
        ++numLoads;
        for (const std::string& path : host.missing)
            host.files[path] = server.files.at(path);
    } while (!host.missing.empty() && numLoads < 10);

    REQUIRE( loaded );
    // The SFZ file, its include, its samples, and then everything
    REQUIRE( numLoads == 4 );
    REQUIRE( host.files == server.files );
    REQUIRE( queryCount(synth.get(), "/num_regions") == 3 );
}

TEST_CASE("[HostFileSource] The missing files have the paths of the source")
{
    TestHost host;
    const SourcePtr source = host.makeSource();
    SynthPtr synth = makeSynth();
    const std::string sfz = "#include \"parts/../other.sfzh\"\n#include \"other.sfzh\"\n"
        + region + "../Samples/a.wav\n" + region + "..\\Kit/../Samples/a.wav\n" + region + "b.wav";
    sfizz_load_string_from_source(synth.get(), "Kit/main.sfz", sfz.c_str(), source.get());

    const std::vector<std::string> missing = queryMissingFiles(synth.get());
    REQUIRE( missing == std::vector<std::string> { "Kit/other.sfzh", "Samples/a.wav", "Kit/b.wav" } );
    REQUIRE( host.missing == std::set<std::string>(missing.begin(), missing.end()) );

    // Files added under these paths are found
    const SourcePtr memory { sfizz_create_memory_file_source() };
    for (const std::string& path : missing)
        add(memory.get(), path, path == "Kit/other.sfzh" ? "" : makeConstantWav(16384, 1000));

    REQUIRE( sfizz_load_string_from_source(synth.get(), "Kit/main.sfz", sfz.c_str(), memory.get()) );
    REQUIRE( queryCount(synth.get(), "/num_missing_files") == 0 );
    REQUIRE( queryCount(synth.get(), "/num_regions") == 3 );
}

TEST_CASE("[HostFileSource] A host which fails")
{
    TestHost host;
    host.files["main.sfz"] = region + "a.wav";
    host.files["a.wav"] = makeConstantWav(16384);
    SynthPtr synth = makeSynth();

    SECTION("Required functions")
    {
        REQUIRE( sfizz_create_file_source(nullptr, &host) == nullptr );
        const sfizz_file_callbacks_t complete { TestHost::resolve, TestHost::open, TestHost::read, TestHost::size, TestHost::close, nullptr };
        REQUIRE( SourcePtr { sfizz_create_file_source(&complete, &host) } );
        sfizz_file_callbacks_t callbacks = complete;
        callbacks.resolve = nullptr;
        REQUIRE( sfizz_create_file_source(&callbacks, &host) == nullptr );
        callbacks = complete;
        callbacks.close = nullptr;
        REQUIRE( sfizz_create_file_source(&callbacks, &host) == nullptr );
    }

    SECTION("Reading")
    {
        sfizz_file_callbacks_t callbacks { TestHost::resolve, TestHost::open, TestHost::read, TestHost::size, TestHost::close, TestHost::release };
        SECTION("Errors")
        {
            callbacks.read = [](void*, void*, uint64_t, void*, size_t) -> int64_t { return -1; };
        }
        SECTION("More than what was asked for")
        {
            callbacks.read = [](void*, void*, uint64_t, void*, size_t count) -> int64_t { return static_cast<int64_t>(count) + 1; };
        }
        const SourcePtr source { sfizz_create_file_source(&callbacks, &host) };
        REQUIRE_FALSE( sfizz_load_file_from_source(synth.get(), "main.sfz", source.get()) );
        sfizz_load_string_from_source(synth.get(), "main.sfz", host.files["main.sfz"].c_str(), source.get());
        REQUIRE( queryCount(synth.get(), "/num_samples") == 0 );
        REQUIRE( host.openFiles == 0 );
    }

    SECTION("Null arguments")
    {
        const SourcePtr source = host.makeSource();
        REQUIRE_FALSE( sfizz_load_file_from_source(synth.get(), "main.sfz", nullptr) );
        REQUIRE_FALSE( sfizz_load_file_from_source(synth.get(), nullptr, source.get()) );
        REQUIRE_FALSE( sfizz_load_string_from_source(synth.get(), "main.sfz", nullptr, source.get()) );
        REQUIRE_FALSE( sfizz_add_memory_file(source.get(), "a.wav", "", 0) );
        REQUIRE_FALSE( sfizz_remove_memory_file(source.get(), "a.wav") );
        sfizz_free_file_source(nullptr);
    }
}

TEST_CASE("[HostFileSource] Files in memory")
{
    const SourcePtr source { sfizz_create_memory_file_source() };
    add(source.get(), "Piano/main.sfz", "#include \"REGION.sfzh\"");
    add(source.get(), "Piano/region.sfzh", region + "../samples/LONG.wav");
    add(source.get(), "./Piano/../Samples/long.wav", makeConstantWav(16384));

    SynthPtr synth = makeSynth();
    REQUIRE_FALSE( sfizz_load_file_from_source(synth.get(), "main.sfz", source.get()) );
    REQUIRE( sfizz_load_file_from_source(synth.get(), "Piano/main.sfz", source.get()) );
    REQUIRE( queryCount(synth.get(), "/num_regions") == 1 );
    requireWholeSample(synth.get());

    // The next load reads the new file
    add(source.get(), "Samples/long.wav", makeConstantWav(-16384));
    REQUIRE( sfizz_load_file_from_source(synth.get(), "Piano/main.sfz", source.get()) );
    sfizz_enable_freewheeling(synth.get());
    sfizz_send_note_on(synth.get(), 0, 60, 127);
    render(synth.get(), firstBlocks);
    REQUIRE( render(synth.get(), steadyBlocks).maximum < -0.1f );

    REQUIRE_FALSE( sfizz_remove_memory_file(source.get(), "long.wav") );
    REQUIRE( sfizz_remove_memory_file(source.get(), "Samples/long.wav") );
    sfizz_load_file_from_source(synth.get(), "Piano/main.sfz", source.get());
    REQUIRE( queryCount(synth.get(), "/num_samples") == 0 );
}

TEST_CASE("[HostFileSource] A sample replaced by one with other channels does not stream")
{
    const uint32_t channels = GENERATE(1, 2);
    const uint32_t newChannels = GENERATE(1, 2, 3);
    CAPTURE( channels, newChannels );

    const SourcePtr source { sfizz_create_memory_file_source() };
    add(source.get(), "main.sfz", region + "long.wav");
    add(source.get(), "long.wav", makeConstantWav(16384, sampleFrames, channels));
    SynthPtr synth = makeSynth();
    REQUIRE( sfizz_load_file_from_source(synth.get(), "main.sfz", source.get()) );

    // Without loading the instrument again
    add(source.get(), "long.wav", makeConstantWav(16384, sampleFrames, newChannels));
    sfizz_enable_freewheeling(synth.get());
    sfizz_send_note_on(synth.get(), 0, 60, 127);
    REQUIRE( render(synth.get(), firstBlocks).maximum > 0.1f );
    const Levels levels = render(synth.get(), steadyBlocks);
    if (channels == newChannels || !sfz::config::useThreads)
        REQUIRE( levels.minimum > 0.1f );
    else
        REQUIRE( levels.minimum == 0.0f ); // Only the preloaded data plays
}

TEST_CASE("[HostFileSource] Empty files in memory")
{
    sfz::MemoryFileSource source;
    source.addFile("empty.wav", nullptr, 0);
    const auto file = source.open("empty.wav");
    REQUIRE( file );
    REQUIRE( file->size() == 0 );
    REQUIRE( file->read(0, nullptr, 0) == 0 );
}

TEST_CASE("[HostFileSource] A region without a sample opcode misses no file")
{
    TestHost host;
    host.files["Kit/a.wav"] = makeConstantWav(16384, 1000);
    SynthPtr synth = makeSynth();
    const std::string sfz = "<region> key=62\n" + region + "a.wav";
    REQUIRE( sfizz_load_string_from_source(synth.get(), "Kit/main.sfz", sfz.c_str(), host.makeSource().get()) );
    REQUIRE( queryCount(synth.get(), "/num_regions") == 2 );
    REQUIRE( queryCount(synth.get(), "/num_missing_files") == 0 );
}

TEST_CASE("[HostFileSource] Files in memory which only differ by their casing")
{
    sfz::MemoryFileSource source;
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

TEST_CASE("[HostFileSource] Paths from the root, and names in UTF-8")
{
    const SourcePtr source { sfizz_create_memory_file_source() };
    add(source.get(), "/Kits/\xC3\xA9t\xC3\xA9/main.sfz", region + "\xE9\x9F\xB3.wav\n" + region + "/shared.wav");
    add(source.get(), "/Kits/\xC3\xA9t\xC3\xA9/\xE9\x9F\xB3.wav", makeConstantWav(16384));
    add(source.get(), "/shared.wav", makeConstantWav(16384));
    SynthPtr synth = makeSynth();
    REQUIRE( sfizz_load_file_from_source(synth.get(), "/Kits/\xC3\xA9t\xC3\xA9/main.sfz", source.get()) );
    REQUIRE( queryCount(synth.get(), "/num_regions") == 2 );
}

TEST_CASE("[HostFileSource] Text and exports use the paths of the source")
{
    const SourcePtr source { sfizz_create_memory_file_source() };
    const std::string sfz = region + "../Samples/long.wav";
    add(source.get(), "Piano/main.sfz", sfz);
    add(source.get(), "Samples/long.wav", makeConstantWav(16384));

    const SynthPtr synth = makeSynth();
    const auto exportText = [&synth](const char* path) {
        char* text = sfizz_export_string(synth.get(), path, SFIZZ_EXPORT_GROUPS_ONLY);
        const std::string copy = text ? text : "";
        sfizz_free_memory(text);
        return copy;
    };
    REQUIRE( sfizz_load_file_from_source(synth.get(), "Piano/main.sfz", source.get()) );
    REQUIRE( queryCount(synth.get(), "/num_regions") == 1 );
    REQUIRE( sfizz_load_string_from_source(synth.get(), "Piano/other.sfz", (sfz + "\n" + sfz).c_str(), source.get()) );
    REQUIRE( queryCount(synth.get(), "/num_regions") == 2 );
    REQUIRE_FALSE( sfizz_load_file_from_source(synth.get(), "Piano/main.sfz", nullptr) );
    REQUIRE_FALSE( sfizz_load_string_from_source(synth.get(), "Piano/main.sfz", sfz.c_str(), nullptr) );

    // The paths of the exported text are those of the source too
    const std::string moved = exportText("main.sfz");
    REQUIRE( moved.find("sample=Samples/long.wav") != std::string::npos );
    REQUIRE( sfizz_load_string_from_source(synth.get(), "main.sfz", moved.c_str(), source.get()) );
    REQUIRE( queryCount(synth.get(), "/num_regions") == 2 );
    REQUIRE( exportText("Other/main.sfz").find("sample=../Samples/long.wav") != std::string::npos );

    // The files of the system are still there
    REQUIRE( sfizz_load_file(synth.get(), testFile("labels.sfz").string().c_str()) );
}

TEST_CASE("[HostFileSource] A relative path does not depend on the previous load")
{
    TestHost host;
    host.files["Kit/a.wav"] = makeConstantWav(16384, 1000);
    const SourcePtr source = host.makeSource();
    SynthPtr synth = makeSynth();
    for (int i = 0; i < 2; ++i) {
        REQUIRE( sfizz_load_string_from_source(synth.get(), "Kit/main.sfz", (region + "a.wav").c_str(), source.get()) );
        REQUIRE( queryCount(synth.get(), "/num_regions") == 1 );
    }
}
