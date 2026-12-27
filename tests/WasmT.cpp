// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Smoke tests of the WebAssembly build, which run under Node. They only use the
// public API, and the files are in the in-memory file system of Emscripten.

#include "Catch.h"
#include <sfizz.h>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr int sampleRate { 48000 };
constexpr int blockSize { 256 };
constexpr uint32_t sampleFrames { 2 * sampleRate };

struct SynthDeleter {
    void operator()(sfizz_synth_t* synth) const { sfizz_free(synth); }
};
using SynthPtr = std::unique_ptr<sfizz_synth_t, SynthDeleter>;

void writeFile(const std::string& path, const std::string& content)
{
    std::ofstream stream { path, std::ios::binary };
    stream << content;
    REQUIRE(stream.flush().good());
}

// A mono 16-bit WAV file with a constant level, so that any gap can be seen in the output
std::string makeConstantWav()
{
    std::string wav;
    const auto append = [&wav](uint32_t value, int numBytes) {
        for (int i = 0; i < numBytes; ++i)
            wav.push_back(static_cast<char>((value >> (8 * i)) & 0xff));
    };
    const uint32_t dataSize = 2 * sampleFrames;
    wav += "RIFF";
    append(36 + dataSize, 4);
    wav += "WAVEfmt ";
    append(16, 4); // Size of the format chunk
    append(1, 2); // PCM
    append(1, 2); // Channels
    append(sampleRate, 4);
    append(2 * sampleRate, 4); // Bytes per second
    append(2, 2); // Bytes per frame
    append(16, 2); // Bits per sample
    wav += "data";
    append(dataSize, 4);
    for (uint32_t i = 0; i < sampleFrames; ++i)
        append(16384, 2);

    return wav;
}

SynthPtr makeSynth()
{
    SynthPtr synth { sfizz_create_synth() };
    REQUIRE(synth);
    sfizz_set_sample_rate(synth.get(), sampleRate);
    sfizz_set_samples_per_block(synth.get(), blockSize);
    return synth;
}

// Loads an SFZ file whose region is in an include, with a sample longer than the preload
void loadInstrument(sfizz_synth_t* synth)
{
    writeFile("constant.wav", makeConstantWav());
    writeFile("region.sfzh", "<region> sample=constant.wav key=60 pitch_keycenter=60\n");
    writeFile("main.sfz", "#include \"region.sfzh\"\n");

    REQUIRE(sfizz_load_file(synth, "main.sfz"));
    sfizz_value_t value {};
    REQUIRE(sfizz_query_instrument(synth, "/num_regions", &value));
    REQUIRE(value.h == 1);
    REQUIRE(sfizz_query_instrument(synth, "/num_samples", &value));
    REQUIRE(value.h == 1);
    REQUIRE(sfizz_get_option(synth, "/preload_size", &value));
    REQUIRE(value.type == 'h');
    REQUIRE(value.h < static_cast<int64_t>(sampleFrames / 2));
}

// The lowest level of the left channel over some blocks
float renderMinimum(sfizz_synth_t* synth, int numBlocks)
{
    std::vector<float> left(blockSize);
    std::vector<float> right(blockSize);
    float* channels[] = { left.data(), right.data() };
    float minimum = 1.0f;
    for (int i = 0; i < numBlocks; ++i) {
        sfizz_render_block(synth, channels, 2, blockSize);
        minimum = std::min(minimum, *std::min_element(left.begin(), left.end()));
    }
    return minimum;
}

constexpr int firstBlocks { 4 }; // Contains the attack
// The rest of the sample, with a margin so that the rendering stops before its end
constexpr int steadyBlocks { static_cast<int>(sampleFrames) / blockSize - 2 * firstBlocks };

}

TEST_CASE("[Wasm] Plays a whole sample when freewheeling")
{
    SynthPtr synth = makeSynth();
    loadInstrument(synth.get());
    sfizz_enable_freewheeling(synth.get());
    sfizz_send_note_on(synth.get(), 0, 60, 127);
    renderMinimum(synth.get(), firstBlocks);
    REQUIRE(renderMinimum(synth.get(), steadyBlocks) > 0.1f);
}

#if defined(__EMSCRIPTEN_PTHREADS__)
TEST_CASE("[Wasm] Streams a sample from the background threads")
{
    SynthPtr synth = makeSynth();
    loadInstrument(synth.get());
    sfizz_send_note_on(synth.get(), 0, 60, 127);
    renderMinimum(synth.get(), firstBlocks);
    // The rendering below is faster than real time, so let the loading threads finish first
    std::this_thread::sleep_for(std::chrono::seconds(2));
    REQUIRE(renderMinimum(synth.get(), steadyBlocks) > 0.1f);
}

#else
TEST_CASE("[Wasm] Plays a whole sample without threads")
{
    SynthPtr synth = makeSynth();
    loadInstrument(synth.get());
    sfizz_send_note_on(synth.get(), 0, 60, 127);
    renderMinimum(synth.get(), firstBlocks);
    REQUIRE(renderMinimum(synth.get(), steadyBlocks) > 0.1f);
}

TEST_CASE("[Wasm] Keeps the samples whole after a preload size change and a reload")
{
    SynthPtr synth = makeSynth();
    loadInstrument(synth.get());
    sfizz_set_preload_size(synth.get(), 1024);
    sfizz_send_note_on(synth.get(), 0, 60, 127);
    renderMinimum(synth.get(), firstBlocks);
    REQUIRE(renderMinimum(synth.get(), steadyBlocks) > 0.1f);

    loadInstrument(synth.get());
    sfizz_send_note_on(synth.get(), 0, 60, 127);
    renderMinimum(synth.get(), firstBlocks);
    REQUIRE(renderMinimum(synth.get(), steadyBlocks) > 0.1f);
}
#endif

TEST_CASE("[Wasm] Plays a whole sample from files in memory")
{
    SynthPtr synth = makeSynth();
    sfizz_file_source_t* source = sfizz_create_memory_file_source();
    const std::string wav = makeConstantWav();
    const std::string sfz { "<region> sample=../Samples/constant.wav key=60 pitch_keycenter=60" };
    REQUIRE(sfizz_add_memory_file(source, "Memory/main.sfz", sfz.data(), sfz.size()));
    REQUIRE(sfizz_add_memory_file(source, "Samples/constant.wav", wav.data(), wav.size()));
    const bool loaded = sfizz_load_file_from_source(synth.get(), "Memory/main.sfz", source);
    sfizz_free_file_source(source);
    REQUIRE(loaded);
    sfizz_value_t numRegions {};
    REQUIRE(sfizz_query_instrument(synth.get(), "/num_regions", &numRegions));
    REQUIRE(numRegions.h == 1);

    sfizz_enable_freewheeling(synth.get());
    sfizz_send_note_on(synth.get(), 0, 60, 127);
    renderMinimum(synth.get(), firstBlocks);
    REQUIRE(renderMinimum(synth.get(), steadyBlocks) > 0.1f);
}

TEST_CASE("[Wasm] Reports an invalid tuning instead of aborting")
{
    SynthPtr synth = makeSynth();
    REQUIRE_FALSE(sfizz_load_scala_string(synth.get(), "not a scale"));
}
