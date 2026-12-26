// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "TestHelpers.h"
#include "sfizz/AudioBuffer.h"
#include <absl/strings/str_cat.h>
#include <cstdlib>
#include <cstring>

void simpleMessageReceiver(void* data, int delay, const char* path, const char* sig, const sfizz_arg_t* args)
{
    (void)delay;
    auto& messageList = *reinterpret_cast<std::vector<std::string>*>(data);

    std::string newMessage = absl::StrCat(path, ",", sig, " : { ");
    for (unsigned i = 0, n = strlen(sig); i < n; ++i) {
        switch(sig[i]){
        case 'i':
            absl::StrAppend(&newMessage, args[i].i);
            break;
        case 'f':
            absl::StrAppend(&newMessage, args[i].f);
            break;
        case 'd':
            absl::StrAppend(&newMessage, args[i].d);
            break;
        case 'h':
            absl::StrAppend(&newMessage, args[i].h);
            break;
        case 's':
            absl::StrAppend(&newMessage, args[i].s);
            break;
        }

        if (i == (n - 1))
            absl::StrAppend(&newMessage, " }");
        else
            absl::StrAppend(&newMessage, ", ");
    }

    messageList.push_back(std::move(newMessage));
}

fs::path testDir()
{
    if (const char* envDir = std::getenv("SFIZZ_TEST_DIR")) {
        if (envDir[0] != '\0')
            return fs::u8path(envDir);
    }
    return fs::u8path(SFIZZ_TEST_DIR);
}

fs::path testDir(absl::string_view relativePath)
{
    return testDir() / fs::u8path(std::string(relativePath));
}

fs::path testFilesDir()
{
    if (const char* envFiles = std::getenv("SFIZZ_TEST_FILES")) {
        if (envFiles[0] != '\0')
            return fs::u8path(envFiles);
    }
    if (const char* envDir = std::getenv("SFIZZ_TEST_DIR")) {
        if (envDir[0] != '\0')
            return fs::u8path(envDir) / "TestFiles";
    }
    return fs::u8path(SFIZZ_TEST_FILES);
}

fs::path testFile(absl::string_view relativePath)
{
    return testFilesDir() / fs::u8path(std::string(relativePath));
}

bool writeMonoFloatWav(const fs::path& path, const std::vector<float>& frames, int sampleRate)
{
    std::string bytes;
    const auto put32 = [&bytes](uint32_t value) {
        for (int i = 0; i < 4; ++i)
            bytes.push_back(static_cast<char>((value >> (8 * i)) & 0xff));
    };
    const auto put16 = [&bytes](uint16_t value) {
        bytes.push_back(static_cast<char>(value & 0xff));
        bytes.push_back(static_cast<char>(value >> 8));
    };

    const auto numFrames = static_cast<uint32_t>(frames.size());
    const uint32_t dataSize = numFrames * 4;
    bytes += "RIFF";
    put32(4 + (8 + 16) + (8 + 4) + (8 + dataSize));
    bytes += "WAVE";
    bytes += "fmt ";
    put32(16);
    put16(3); // IEEE float
    put16(1); // channels
    put32(static_cast<uint32_t>(sampleRate));
    put32(static_cast<uint32_t>(sampleRate) * 4); // bytes per second
    put16(4); // bytes per frame
    put16(32); // bits per sample
    bytes += "fact";
    put32(4);
    put32(numFrames);
    bytes += "data";
    put32(dataSize);
    for (float frame : frames) {
        uint32_t value;
        std::memcpy(&value, &frame, 4);
        put32(value);
    }

    fs::ofstream stream(path, std::ios::binary);
    stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return stream.good();
}

std::vector<float> renderLeftChannel(sfz::Synth& synth, int numFrames)
{
    std::vector<float> output;
    output.reserve(numFrames);
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    while (static_cast<int>(output.size()) < numFrames) {
        synth.renderBlock(buffer);
        const auto left = buffer.getConstSpan(0);
        output.insert(output.end(), left.begin(), left.end());
    }
    output.resize(numFrames);
    return output;
}

void renderOneBlock(sfz::Synth& synth)
{
    sfz::AudioBuffer<float> buffer { 2, static_cast<unsigned>(synth.getSamplesPerBlock()) };
    synth.renderBlock(buffer);
}
