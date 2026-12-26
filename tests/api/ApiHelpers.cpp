// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "ApiHelpers.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <ostream>
#include <tuple>

namespace api {

bool Voice::operator==(const Voice& other) const
{
    return trigger == other.trigger && number == other.number && velocity == other.velocity;
}

std::ostream& operator<<(std::ostream& os, const Voice& voice)
{
    return os << voice.trigger << ' ' << voice.number << " at " << voice.velocity;
}

Synth::Synth()
    : files_ { sfizz_create_memory_file_source() }
    , synth_ { sfizz_create_synth() }
    , client_ { sfizz_create_client(this) }
{
    sfizz_set_sample_rate(get(), sampleRate);
    sfizz_set_samples_per_block(get(), blockSize);
    // The tests render faster than the files stream, so load the first seconds whole
    sfizz_set_preload_size(get(), 10 * sampleRate);
    sfizz_set_receive_callback(client_.get(), &Synth::receive);
}

Synth::Synth(const std::string& sfz)
    : Synth()
{
    load(sfz);
}

void Synth::addConstantSample(const std::string& path, float seconds, float level)
{
    std::string wav;
    const auto append = [&wav](uint32_t value, int numBytes) {
        for (int i = 0; i < numBytes; ++i)
            wav.push_back(static_cast<char>((value >> (8 * i)) & 0xff));
    };
    const auto numFrames = static_cast<uint32_t>(seconds * sampleRate);
    const auto value = static_cast<int16_t>(std::lround(level * 32767.0f));
    const uint32_t dataSize = 2 * numFrames;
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
    for (uint32_t i = 0; i < numFrames; ++i)
        append(static_cast<uint16_t>(value), 2);

    REQUIRE( sfizz_add_memory_file(files_.get(), path.c_str(), wav.data(), wav.size()) );
}

void Synth::load(const std::string& sfz)
{
    REQUIRE( sfizz_load_string_from_source(get(), "test.sfz", sfz.c_str(), files_.get()) );
    REQUIRE( sfizz_get_num_missing_files(get()) == 0 );
}

std::vector<float> Synth::render(int numBlocks)
{
    std::vector<float> left(static_cast<size_t>(numBlocks) * blockSize);
    std::vector<float> right(blockSize);
    for (int i = 0; i < numBlocks; ++i) {
        float* channels[] { left.data() + i * blockSize, right.data() };
        sfizz_render_block(get(), channels, 2, blockSize);
    }

    return left;
}

void Synth::renderSeconds(float seconds)
{
    render(static_cast<int>(std::ceil(seconds * sampleRate / blockSize)));
}

std::vector<Voice> Synth::voices()
{
    const int numSlots = sfizz_get_num_active_voices(get()) > 0 ? ask("/num_voices").arg.i : 0;
    std::vector<Voice> voices;
    for (int i = 0; i < numSlots; ++i) {
        const std::string prefix = "/voice" + std::to_string(i);
        if (ask(prefix + "/trigger_type").signature != "s")
            continue; // This voice is free

        Voice voice;
        voice.trigger = answer_.text;
        voice.number = ask(prefix + "/trigger_number").arg.i;
        voice.velocity = static_cast<int>(std::lround(127.0f * ask(prefix + "/trigger_value").arg.f));
        voices.push_back(voice);
    }

    // The messages only reach as many voices as the polyphony, and only those of
    // the current instrument
    REQUIRE( static_cast<int>(voices.size()) == numVoices() );
    std::sort(voices.begin(), voices.end(), [](const Voice& a, const Voice& b) {
        return std::tie(a.number, a.velocity, a.trigger) < std::tie(b.number, b.velocity, b.trigger);
    });
    return voices;
}

std::vector<int> Synth::keys()
{
    std::vector<int> keys;
    for (const Voice& voice : voices())
        keys.push_back(voice.number);

    return keys;
}

std::vector<int> Synth::velocities()
{
    std::vector<int> velocities;
    for (const Voice& voice : voices())
        velocities.push_back(voice.velocity);

    return velocities;
}

int Synth::numVoices()
{
    return sfizz_get_num_active_voices(get());
}

void Synth::receive(void* data, int, const char*, const char* sig, const sfizz_arg_t* args)
{
    Answer& answer = static_cast<Synth*>(data)->answer_;
    answer.signature = sig;
    if (answer.signature == "s")
        answer.text = args[0].s;
    else if (!answer.signature.empty())
        answer.arg = args[0];
}

const Synth::Answer& Synth::ask(const std::string& path)
{
    answer_ = {};
    sfizz_send_message(get(), client_.get(), 0, path.c_str(), "", nullptr);
    return answer_;
}

bool allFinite(const std::vector<float>& signal)
{
    return std::all_of(signal.begin(), signal.end(), [](float x) { return std::isfinite(x); });
}

double rms(const std::vector<float>& signal)
{
    double sum = 0.0;
    for (float x : signal)
        sum += static_cast<double>(x) * x;

    return std::sqrt(sum / static_cast<double>(signal.size()));
}

float maxDifference(const std::vector<float>& a, const std::vector<float>& b)
{
    REQUIRE( a.size() == b.size() );
    float difference = 0.0f;
    for (size_t i = 0; i < a.size(); ++i)
        difference = std::max(difference, std::abs(a[i] - b[i]));

    return difference;
}

} // namespace api
