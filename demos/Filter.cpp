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
    float cutoff { 50.0f };
    float resonance { 1.0f };
    std::string filterType { };

    options.add_options()
        ("g,gain", "Gain", cxxopts::value(gain))
        ("c,cutoff", "Cutoff", cxxopts::value(cutoff))
        ("r,resonance", "Resonance", cxxopts::value(resonance))
        ("q", "Q factor", cxxopts::value(resonance))
        ("t,type", "Filter type", cxxopts::value(filterType))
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
    std::cout << "Cutoff: " << cutoff << '\n';
    std::cout << "Filter type: " << filterType << '\n';
    std::cout << "Resonance: " << resonance << '\n';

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
    sfz::Filter filter;
    filter.init(sampleRate);

    switch(hash(filterType)) {
        case hash("Apf1p"): filter.setType(sfz::FilterType::kFilterApf1p); break;
        case hash("Bpf1p"): filter.setType(sfz::FilterType::kFilterBpf1p); break;
        case hash("Bpf2p"): filter.setType(sfz::FilterType::kFilterBpf2p); break;
        case hash("Bpf4p"): filter.setType(sfz::FilterType::kFilterBpf4p); break;
        case hash("Bpf6p"): filter.setType(sfz::FilterType::kFilterBpf6p); break;
        case hash("Brf1p"): filter.setType(sfz::FilterType::kFilterBrf1p); break;
        case hash("Brf2p"): filter.setType(sfz::FilterType::kFilterBrf2p); break;
        case hash("Hpf1p"): filter.setType(sfz::FilterType::kFilterHpf1p); break;
        case hash("Hpf2p"): filter.setType(sfz::FilterType::kFilterHpf2p); break;
        case hash("Hpf4p"): filter.setType(sfz::FilterType::kFilterHpf4p); break;
        case hash("Hpf6p"): filter.setType(sfz::FilterType::kFilterHpf6p); break;
        case hash("Lpf1p"): filter.setType(sfz::FilterType::kFilterLpf1p); break;
        case hash("Lpf2p"): filter.setType(sfz::FilterType::kFilterLpf2p); break;
        case hash("Lpf4p"): filter.setType(sfz::FilterType::kFilterLpf4p); break;
        case hash("Lpf6p"): filter.setType(sfz::FilterType::kFilterLpf6p); break;
        case hash("Pink"): filter.setType(sfz::FilterType::kFilterPink); break;
        case hash("Lpf2pSv"): filter.setType(sfz::FilterType::kFilterLpf2pSv); break;
        case hash("Hpf2pSv"): filter.setType(sfz::FilterType::kFilterHpf2pSv); break;
        case hash("Bpf2pSv"): filter.setType(sfz::FilterType::kFilterBpf2pSv); break;
        case hash("Brf2pSv"): filter.setType(sfz::FilterType::kFilterBrf2pSv); break;
        case hash("Lsh"): filter.setType(sfz::FilterType::kFilterLsh); break;
        case hash("Hsh"): filter.setType(sfz::FilterType::kFilterHsh); break;
        case hash("Peq"): filter.setType(sfz::FilterType::kFilterPeq); break;
        default:
            std::cout << "Unknown filter type" << '\n';
            return -1;
    }

    float* in [1] = { left.data() };
    float* out [1] = { output.data() };
    filter.process(in, out, cutoff, resonance, gain, numFrames);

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
