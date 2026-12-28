
#include "SynthHandles.h"
#include "MidiHelpers.h"
#include <st_audiofile_libs.h>
#define CXXOPTS_NO_REGEX
#include <cxxopts.hpp>
#include <fmidi/fmidi.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

#define LOG_ERROR(ostream) std::cerr  << ostream << '\n'
#define LOG_INFO(ostream) if (verbose) { std::cout << ostream << '\n'; }
#define ERROR_IF(check, ostream) if ((check)) { LOG_ERROR(ostream); std::exit(-1); }

constexpr unsigned numMidiChannels { 16 };
constexpr int maxSeed { std::numeric_limits<int32_t>::max() }; // Of /random_seed

struct CallbackData {
    const std::array<sfizz_synth_t*, numMidiChannels>* synths;
    unsigned delay;
    bool finished;
};

void midiCallback(const fmidi_event_t * event, void * cbdata)
{
    auto data = reinterpret_cast<CallbackData*>(cbdata);

    if (event->type != fmidi_event_type::fmidi_event_message)
        return;

    auto* synth = data->synths->at(midi::channel(event->data[0]));

    switch (midi::status(event->data[0])) {
        case midi::noteOff:
            sfizz_send_note_off(synth, data->delay, event->data[1], event->data[2]);
            break;
        case midi::noteOn:
            if (event->data[2] == 0)
                sfizz_send_note_off(synth, data->delay, event->data[1], event->data[2]);
            else
                sfizz_send_note_on(synth, data->delay, event->data[1], event->data[2]);
            break;
        case midi::polyphonicPressure:
            break;
        case midi::controlChange:
            sfizz_send_cc(synth, data->delay, event->data[1], event->data[2]);
            break;
        case midi::programChange:
            sfizz_send_program_change(synth, data->delay, event->data[1]);
            break;
        case midi::channelPressure:
            break;
        case midi::pitchBend:
            sfizz_send_pitch_wheel(synth, data->delay, midi::buildAndCenterPitch(event->data[1], event->data[2]));
            break;
        case midi::systemMessage:
            break;
        }
}

void finishedCallback(void * cbdata)
{
    auto data = reinterpret_cast<CallbackData*>(cbdata);
    data->finished = true;
}

void floatToS16(int16_t* output, const float* input, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        const float clamped = std::clamp(input[i], -1.0f, 1.0f);
        output[i] = static_cast<int16_t>(std::clamp(lrintf(clamped * 32768.0f), -32768L, 32767L));
    }
}

//! The C API takes its paths in UTF-8
std::string utf8String(const fs::path& path)
{
    // A std::u8string from C++20
    const auto text = path.u8string();
    return { text.begin(), text.end() };
}

void writeInterleaved(float* const* input, std::vector<float>& output)
{
    for (size_t i = 0; i < output.size() / 2; ++i) {
        output[2 * i] = input[0][i];
        output[2 * i + 1] = input[1][i];
    }
}

float meanSquared(const std::vector<float>& samples)
{
    float sum = 0.0f;
    for (float x : samples)
        sum += x * x;
    return sum / samples.size();
}

int main(int argc, char** argv)
{
    cxxopts::Options options("sfizz-render", "Render a midi file through an SFZ file using the sfizz library.");

    unsigned blockSize { 1024 };
    int sampleRate { 48000 };
    bool verbose { false };
    bool help { false };
    bool useEOT { false };
    bool useFloat { false };
    int quality { 2 };
    int polyphony { 64 };
    int seed { 0 };

    options.add_options()
        ("sfz", "SFZ file used for all MIDI channels without a specific mapping", cxxopts::value<std::string>())
        ("channel-sfz", "SFZ file for one MIDI channel, as CHANNEL=FILE with CHANNEL in 1-16; can be repeated", cxxopts::value<std::vector<std::string>>())
        ("percussion-sfz", "SFZ file for MIDI channel 10 (percussion)", cxxopts::value<std::string>())
        ("midi", "Input midi file", cxxopts::value<std::string>())
        ("wav", "Output wav file", cxxopts::value<std::string>())
        ("b,blocksize", "Block size for the sfizz callbacks", cxxopts::value(blockSize))
        ("s,samplerate", "Output sample rate", cxxopts::value(sampleRate))
        ("q,quality", "Resampling quality", cxxopts::value(quality))
        ("p,polyphony", "Polyphony max", cxxopts::value(polyphony))
        ("seed", "Seed of the random values, from 0 to 2147483647; the same one gives the same output", cxxopts::value(seed)->default_value("0"))
        ("v,verbose", "Verbose output", cxxopts::value(verbose))
        ("use-eot", "End the rendering at the last End of Track Midi message", cxxopts::value(useEOT))
        ("float", "Write 32-bit float WAV instead of 16-bit PCM", cxxopts::value(useFloat))
        ("h,help", "Show help", cxxopts::value(help))
    ;
    auto params = [&]() {
        try { return options.parse(argc, argv); }
        catch (std::exception& e) {
            LOG_ERROR(e.what());
            std::exit(-1);
        }
    }();

    if (help) {
        std::cout << options.help();
        std::exit(0);
    }

    ERROR_IF(params.count("sfz") != 1, "Please specify a single SFZ file using --sfz");
    ERROR_IF(params.count("wav") != 1, "Please specify a single WAV file using --wav");
    ERROR_IF(params.count("midi") != 1, "Please specify a single MIDI file using --midi");

    ERROR_IF(seed < 0, "The seed must be from 0 to " << maxSeed);

    fs::path sfzPath  = fs::current_path() / params["sfz"].as<std::string>();
    fs::path outputPath  = fs::current_path() / params["wav"].as<std::string>();
    fs::path midiPath  = fs::current_path() / params["midi"].as<std::string>();

    ERROR_IF(!fs::exists(sfzPath) || !fs::is_regular_file(sfzPath),
                    "SFZ file " << sfzPath.string() << " does not exist or is not a regular file");
    ERROR_IF(!fs::exists(midiPath) || !fs::is_regular_file(midiPath),
            "MIDI file " << midiPath.string() << " does not exist or is not a regular file");

    std::array<std::optional<fs::path>, numMidiChannels> channelSfzPaths;

    auto parseChannelNumber = [](const std::string& text, unsigned& channel) {
        if (text.empty() || text.length() > 2)
            return false;

        for (char c : text) {
            if (!std::isdigit(static_cast<unsigned char>(c)))
                return false;
        }
        channel = std::stoi(text);
        return channel >= 1 && channel <= numMidiChannels;
    };

    auto mapChannel = [&](unsigned channel, const fs::path& path, const std::string& optionName) {
        const auto index = channel - 1;
        ERROR_IF(channelSfzPaths[index].has_value(), "MIDI channel " << channel << " is mapped more than once (" << optionName << ")");
        channelSfzPaths[index] = path;
    };

    if (params.count("channel-sfz") > 0) {
        for (const auto& entry : params["channel-sfz"].as<std::vector<std::string>>()) {
            const auto separator = entry.find('=');
            ERROR_IF(separator == std::string::npos, "Invalid --channel-sfz entry '" << entry << "', expected CHANNEL=FILE");
            unsigned channel;
            ERROR_IF(!parseChannelNumber(entry.substr(0, separator), channel),
                    "Invalid MIDI channel in --channel-sfz entry '" << entry << "', expected a number in 1-16");
            fs::path channelPath = fs::current_path() / entry.substr(separator + 1);
            ERROR_IF(!fs::exists(channelPath) || !fs::is_regular_file(channelPath),
                    "SFZ file " << channelPath.string() << " from --channel-sfz does not exist or is not a regular file");
            mapChannel(channel, channelPath, "--channel-sfz");
        }
    }

    if (params.count("percussion-sfz") > 0) {
        fs::path percussionPath = fs::current_path() / params["percussion-sfz"].as<std::string>();
        ERROR_IF(!fs::exists(percussionPath) || !fs::is_regular_file(percussionPath),
                "SFZ file " << percussionPath.string() << " from --percussion-sfz does not exist or is not a regular file");
        mapChannel(10, percussionPath, "--percussion-sfz");
    }

    if (fs::exists(outputPath)) {
        LOG_INFO("Output file " << outputPath.string() << " already exists and will be erased.");
    }

    LOG_INFO("SFZ file:    " << sfzPath.string());
    LOG_INFO("MIDI file:   " << midiPath.string());
    LOG_INFO("Output file: " << outputPath.string());
    LOG_INFO("Block size: " << blockSize);
    LOG_INFO("Sample rate: " << sampleRate);
    LOG_INFO("Polyphony Max: " << polyphony);

    // The default synth has the index 0, and the one of a channel its number
    auto setupSynth = [&](sfizz_synth_t* synth, int index) {
        sfizz_set_samples_per_block(synth, blockSize);
        sfizz_set_sample_rate(synth, sampleRate);
        sfizz_set_option(synth, "/freewheeling_sample_quality", sfizz_value_int(quality));
        // Other values for each synth, or two channels would play the same noise
        sfizz_set_option(synth, "/random_seed", sfizz_value_int(seed <= maxSeed - index ? seed + index : seed - (maxSeed - index) - 1));
        sfizz_set_num_voices(synth, polyphony);
        sfizz_enable_freewheeling(synth);
        // Opt-in text logging: buffer the synth's log messages and pump them
        // to stderr once rendering is done (see the end of main).
        sfizz_set_log_buffering_enabled(synth, true);
    };

    const SynthPtr defaultSynth { sfizz_create_synth() };
    setupSynth(defaultSynth.get(), 0);

    auto pumpSynthLogs = [](sfizz_synth_t* synth) {
        sfizz_pump_log(synth, [](void*, const sfizz_log_record_t* record) {
            static const char* levelNames[] = { "DEBUG", "INFO", "WARN", "ERROR" };
            const char* level = (record->level >= SFIZZ_LOG_DEBUG && record->level <= SFIZZ_LOG_ERROR)
                ? levelNames[record->level] : "?";
            std::cerr << "[sfizz " << level << "] " << std::string_view(record->text, record->length) << '\n';
        }, nullptr);
    };

    const bool defaultLoaded = sfizz_load_file(defaultSynth.get(), utf8String(sfzPath).c_str());
    pumpSynthLogs(defaultSynth.get());
    ERROR_IF(!defaultLoaded, "There was an error loading the SFZ file " << sfzPath.string());
    LOG_INFO(queryInstrumentCount(defaultSynth.get(), "/num_regions") << " regions in the default SFZ.");

    std::array<SynthPtr, numMidiChannels> channelSynths;
    std::array<sfizz_synth_t*, numMidiChannels> synthTable;
    synthTable.fill(defaultSynth.get());

    std::vector<sfizz_synth_t*> activeSynths;
    size_t mappedChannels = 0;
    for (unsigned channel = 0; channel < numMidiChannels; ++channel) {
        if (!channelSfzPaths[channel])
            continue;

        const fs::path& channelPath = *channelSfzPaths[channel];
        SynthPtr synth { sfizz_create_synth() };
        setupSynth(synth.get(), static_cast<int>(channel) + 1);
        const bool channelLoaded = sfizz_load_file(synth.get(), utf8String(channelPath).c_str());
        pumpSynthLogs(synth.get());
        ERROR_IF(!channelLoaded,
            "There was an error loading the SFZ file " << channelPath.string()
            << " for MIDI channel " << (channel + 1));
        LOG_INFO(queryInstrumentCount(synth.get(), "/num_regions") << " regions in the SFZ for MIDI channel " << (channel + 1)
                << " (" << channelPath.string() << ")");
        synthTable[channel] = synth.get();
        activeSynths.push_back(synth.get());
        channelSynths[channel] = std::move(synth);
        ++mappedChannels;
    }

    if (mappedChannels < numMidiChannels)
        activeSynths.push_back(defaultSynth.get());

    fmidi_smf_u midiFile { fmidi_smf_file_read(utf8String(midiPath).c_str()) };
    ERROR_IF(!midiFile, "Can't read " << midiPath);

    const auto* midiInfo = fmidi_smf_get_info(midiFile.get());
    ERROR_IF(!midiInfo, "Can't get info on the midi file");

    LOG_INFO( midiInfo->track_count << " tracks in the SMF.");

    if (useEOT) {
        LOG_INFO("-- Cutting the rendering at the last MIDI End of Track message");
    }

    drwav outputFile;
    drwav_data_format outputFormat {};
    outputFormat.container = drwav_container_riff;
    outputFormat.format = useFloat ? DR_WAVE_FORMAT_IEEE_FLOAT : DR_WAVE_FORMAT_PCM;
    outputFormat.channels = 2;
    outputFormat.sampleRate = sampleRate;
    outputFormat.bitsPerSample = useFloat ? 32 : 16;

#if !defined(_WIN32)
    drwav_bool32 outputFileOk = drwav_init_file_write(&outputFile, outputPath.c_str(), &outputFormat, nullptr);
#else
    drwav_bool32 outputFileOk = drwav_init_file_write_w(&outputFile, outputPath.c_str(), &outputFormat, nullptr);
#endif
    ERROR_IF(!outputFileOk, "Error opening the wav file for writing");

    auto sampleRateDouble = static_cast<double>(sampleRate);
    const double increment { 1.0 / sampleRateDouble };
    uint64_t numFramesWritten { 0 };
    std::vector<float> audioBuffer(2 * blockSize);
    float* audio[] { audioBuffer.data(), audioBuffer.data() + blockSize };
    std::vector<float> interleavedBuffer(2 * blockSize);
    std::vector<int16_t> interleavedPcm(2 * blockSize);

    std::vector<float> scratchBuffer(2 * blockSize);
    float* scratch[] { scratchBuffer.data(), scratchBuffer.data() + blockSize };
    auto renderMixedBlock = [&] {
        bool first = true;
        for (auto* synth : activeSynths) {
            if (first) {
                sfizz_render_block(synth, audio, 2, blockSize);
                first = false;
            } else {
                sfizz_render_block(synth, scratch, 2, blockSize);
                for (size_t i = 0; i < audioBuffer.size(); ++i)
                    audioBuffer[i] += scratchBuffer[i];
            }
        }
    };

    fmidi_player_u midiPlayer { fmidi_player_new(midiFile.get()) };
    CallbackData callbackData { &synthTable, 0, false };
    fmidi_player_event_callback(midiPlayer.get(), &midiCallback, &callbackData);
    fmidi_player_finish_callback(midiPlayer.get(), &finishedCallback, &callbackData);

    fmidi_player_start(midiPlayer.get());
    while (!callbackData.finished) {
        for (callbackData.delay = 0; callbackData.delay < blockSize && !callbackData.finished; callbackData.delay++)
            fmidi_player_tick(midiPlayer.get(), increment);
        renderMixedBlock();
        writeInterleaved(audio, interleavedBuffer);
        const void* outputSamples = interleavedBuffer.data();
        if (!useFloat) {
            floatToS16(interleavedPcm.data(), interleavedBuffer.data(), 2 * blockSize);
            outputSamples = interleavedPcm.data();
        }

        numFramesWritten += drwav_write_pcm_frames(&outputFile, blockSize, outputSamples);
    }

    if (!useEOT) {
        auto averagePower = meanSquared(interleavedBuffer);
        while (averagePower > 1e-12f) {
            renderMixedBlock();
            writeInterleaved(audio, interleavedBuffer);
            const void* outputSamples = interleavedBuffer.data();
            if (!useFloat) {
                floatToS16(interleavedPcm.data(), interleavedBuffer.data(), 2 * blockSize);
                outputSamples = interleavedPcm.data();
            }

            numFramesWritten += drwav_write_pcm_frames(&outputFile, blockSize, outputSamples);
            averagePower = meanSquared(interleavedBuffer);
        }
    }

    drwav_uninit(&outputFile);
    LOG_INFO("Wrote " << numFramesWritten << " frames of sound data in" << outputPath.string());

    // Pump the buffered text log messages of all synths (offline render: this
    // thread is the control thread here, so writing to stderr is safe).
    for (auto* synth : activeSynths)
        pumpSynthLogs(synth);

    return 0;
}
