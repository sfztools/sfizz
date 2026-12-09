#include "sfizz/SfzFilter.h"
#include "sfizz/AudioReader.h"
#include "sfizz/Buffer.h"
#include "sfizz/SIMDHelpers.h"
#include "sfizz/utility/StringViewHelpers.h"
#if defined(SFIZZ_USE_SNDFILE)
#ifdef _WIN32
#define ENABLE_SNDFILE_WINDOWS_PROTOTYPES 1
#endif
#include <sndfile.hh>
#else
#include <st_audiofile_libs.h>
#endif
#include <cxxopts.hpp>
#include "sfizz/Filesystem.h"
#include <string>
#include <iostream>

int main(int argc, char** argv)
{
    (void)argc;

    cxxopts::Options options("test", "A brief description");

    float gain { 0.0f };
    float frequency { 50.0f };
    float bandwidth { 1.0f };

    options.add_options()
        ("g,gain", "Gain", cxxopts::value(gain))
        ("f,frequency", "Frequency", cxxopts::value(frequency))
        ("b,bandwidth", "Bandwidth", cxxopts::value(bandwidth))
        ("h,help", "Print usage")
    ;

    options.allow_unrecognised_options();
    auto result = options.parse(argc, argv);

    if (result.count("help"))
    {
        std::cout << options.help() << std::endl;
        return 0;
    }

    const auto& unmatched = result.unmatched();
    if (unmatched.empty()) {
        std::cout << "Need a file name" << '\n';
        return -1;
    }

    std::cout << "File: " << unmatched[0] << '\n';
    std::cout << "Gain: " << gain << '\n';
    std::cout << "Frequency: " << frequency << '\n';
    std::cout << "Bandwidth: " << bandwidth << '\n';

    auto path = fs::current_path() / unmatched[0];
    if (!fs::exists(path)) {
        std::cout << "Can't find " << unmatched[0] << '\n';
        return -1;
    }

    std::cout << "Opening " << path.string() << '\n';
    std::error_code ec;
    auto reader = sfz::createAudioReader(path, false, &ec);
    if (ec || !reader) {
        std::cout << "Input file error: " << ec.message() << '\n';
        return -1;
    }

    auto numFrames = static_cast<size_t>(reader->frames());
    const unsigned sampleRate = reader->sampleRate();

    sfz::Buffer<float> left { numFrames };

    if (reader->channels() == 2) {
        sfz::Buffer<float> buffer { numFrames * 2 };
        sfz::Buffer<float> right { numFrames };
        reader->readNextBlock(buffer.data(), numFrames);
        sfz::readInterleaved(buffer, absl::MakeSpan(left), absl::MakeSpan(right));
    } else if (reader->channels() == 1) {
        reader->readNextBlock(left.data(), numFrames);
    } else {
        std::cout << "Unhandled number of channels: " << reader->channels() << '\n';
        return -1;
    }

    sfz::Buffer<float> output { numFrames };
    sfz::FilterEq eq;
    eq.init(sampleRate);
    float* in [1] = { left.data() };
    float* out [1] = { output.data() };
    eq.process(in, out, frequency, bandwidth, gain, numFrames);

    fs::path outputName = path.stem();
    outputName += "_processed.wav";
    auto outputFile = fs::current_path() / outputName;
    std::cout << "Writing to " << outputFile.string() << '\n';
#if defined(SFIZZ_USE_SNDFILE)
#ifndef _WIN32
    SndfileHandle outSndfile { outputFile.c_str(), SFM_WRITE, SF_FORMAT_WAV | SF_FORMAT_FLOAT, 1, static_cast<int>(sampleRate) };
#else
    SndfileHandle outSndfile { outputFile.wstring().c_str(), SFM_WRITE, SF_FORMAT_WAV | SF_FORMAT_FLOAT, 1, static_cast<int>(sampleRate) };
#endif
    if (outSndfile.error() != 0 && outSndfile.error() != 2) {
        std::cout << "Output file error: " << outSndfile.error() << '\n';
        std::cout << outSndfile.strError() << '\n';
        return -1;
    }
    outSndfile.writef(output.data(), output.size());
#else
    drwav outWav;
    drwav_data_format format {};
    format.container = drwav_container_riff;
    format.format = DR_WAVE_FORMAT_IEEE_FLOAT;
    format.channels = 1;
    format.sampleRate = sampleRate;
    format.bitsPerSample = 32;
#ifndef _WIN32
    drwav_bool32 ok = drwav_init_file_write(&outWav, outputFile.c_str(), &format, nullptr);
#else
    drwav_bool32 ok = drwav_init_file_write_w(&outWav, outputFile.wstring().c_str(), &format, nullptr);
#endif
    if (!ok) {
        std::cout << "Output file error: cannot open " << outputFile.string() << " for writing\n";
        return -1;
    }
    drwav_write_pcm_frames(&outWav, output.size(), output.data());
    drwav_uninit(&outWav);
#endif

    return 0;
}
