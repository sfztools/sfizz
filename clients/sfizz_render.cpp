
#include "sfizz/Synth.h"
#include "sfizz/MathHelpers.h"
#include "sfizz/SfzHelpers.h"
#include "sfizz/SIMDHelpers.h"
#include "sfizz/utility/U8Strings.h"
#include "MidiHelpers.h"
#include <st_audiofile_libs.h>
#define CXXOPTS_NO_REGEX
#include <cxxopts.hpp>
#include <fmidi/fmidi.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <iostream>
#include <fstream>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#define LOG_ERROR(ostream) std::cerr  << ostream << '\n'
#define LOG_INFO(ostream) if (verbose) { std::cout << ostream << '\n'; }
#define ERROR_IF(check, ostream) if ((check)) { LOG_ERROR(ostream); std::exit(-1); }

constexpr unsigned numMidiChannels { 16 };

struct CallbackData {
    const std::array<sfz::Synth*, numMidiChannels>* synths;
    unsigned delay;
    bool finished;
};

void midiCallback(const fmidi_event_t * event, void * cbdata)
{
    auto data = reinterpret_cast<CallbackData*>(cbdata);

    if (event->type != fmidi_event_type::fmidi_event_message)
        return;

    auto& synth = *data->synths->at(midi::channel(event->data[0]));

    switch (midi::status(event->data[0])) {
        case midi::noteOff:
            synth.noteOff(data->delay, event->data[1], event->data[2]);
            break;
        case midi::noteOn:
            if (event->data[2] == 0)
                synth.noteOff(data->delay, event->data[1], event->data[2]);
            else
                synth.noteOn(data->delay, event->data[1], event->data[2]);
            break;
        case midi::polyphonicPressure:
            break;
        case midi::controlChange:
            synth.cc(data->delay, event->data[1], event->data[2]);
            break;
        case midi::programChange:
            synth.programChange(data->delay, event->data[1]);
            break;
        case midi::channelPressure:
            break;
        case midi::pitchBend:
            synth.pitchWheel(data->delay, midi::buildAndCenterPitch(event->data[1], event->data[2]));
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
        ("v,verbose", "Verbose output", cxxopts::value(verbose))
        ("log", "Produce logs", cxxopts::value<std::string>())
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

    auto setupSynth = [&](sfz::Synth& synth) {
        synth.setSamplesPerBlock(blockSize);
        synth.setSampleRate(sampleRate);
        synth.setSampleQuality(sfz::Synth::ProcessMode::ProcessFreewheeling, quality);
        synth.setNumVoices(polyphony);
        synth.enableFreeWheeling();
        // Opt-in text logging: buffer the synth's log messages and pump them
        // to stderr once rendering is done (see the end of main).
        synth.setLogBufferingEnabled(true);
    };

    sfz::Synth defaultSynth;
    setupSynth(defaultSynth);

    bool logging = params.count("log") > 0;
    std::string logFilename {};
    std::ofstream callbackLogFile {};
    if (logging) {
        logFilename = params["log"].as<std::string>();
        fs::path logPath{ fs::current_path() / logFilename };
        callbackLogFile.open(logPath.string());

        if (callbackLogFile.is_open()) {
            callbackLogFile << "Dispatch,RenderMethod,Data,Amplitude,Filters,Panning,Effects,NumVoices,NumSamples" << '\n';
        } else {
            logging = false;
            LOG_INFO("Error opening log file " << logPath.string() << "; logging will be disabled");
        }
    }

    auto pumpSynthLogs = [](sfz::Synth& synth) {
        synth.pumpLog([](void*, const sfizz_log_record_t* record) {
            static const char* levelNames[] = { "DEBUG", "INFO", "WARN", "ERROR" };
            const char* level = (record->level >= SFIZZ_LOG_DEBUG && record->level <= SFIZZ_LOG_ERROR)
                ? levelNames[record->level] : "?";
            std::cerr << "[sfizz " << level << "] " << std::string_view(record->text, record->length) << '\n';
        }, nullptr);
    };

    const bool defaultLoaded = defaultSynth.loadSfzFile(sfzPath);
    pumpSynthLogs(defaultSynth);
    ERROR_IF(!defaultLoaded, "There was an error loading the SFZ file " << sfzPath.string());
    LOG_INFO(defaultSynth.getNumRegions() << " regions in the default SFZ.");

    std::array<std::unique_ptr<sfz::Synth>, numMidiChannels> channelSynths;
    std::array<sfz::Synth*, numMidiChannels> synthTable;
    synthTable.fill(&defaultSynth);

    std::vector<sfz::Synth*> activeSynths;
    size_t mappedChannels = 0;
    for (unsigned channel = 0; channel < numMidiChannels; ++channel) {
        if (!channelSfzPaths[channel])
            continue;

        const fs::path& channelPath = *channelSfzPaths[channel];
        auto synth = std::make_unique<sfz::Synth>();
        setupSynth(*synth);
        const bool channelLoaded = synth->loadSfzFile(channelPath);
        pumpSynthLogs(*synth);
        ERROR_IF(!channelLoaded,
            "There was an error loading the SFZ file " << channelPath.string()
            << " for MIDI channel " << (channel + 1));
        LOG_INFO(synth->getNumRegions() << " regions in the SFZ for MIDI channel " << (channel + 1)
                << " (" << channelPath.string() << ")");
        synthTable[channel] = synth.get();
        activeSynths.push_back(synth.get());
        channelSynths[channel] = std::move(synth);
        ++mappedChannels;
    }

    if (mappedChannels < numMidiChannels)
        activeSynths.push_back(&defaultSynth);

    auto writeLogLine = [&] {
        if (!logging)
            return;

        sfz::Synth::CallbackBreakdown breakdown {};
        int numVoices = 0;
        for (auto* synth : activeSynths) {
            const auto& part = synth->getCallbackBreakdown();
            breakdown.dispatch += part.dispatch;
            breakdown.renderMethod += part.renderMethod;
            breakdown.data += part.data;
            breakdown.amplitude += part.amplitude;
            breakdown.filters += part.filters;
            breakdown.panning += part.panning;
            breakdown.effects += part.effects;
            numVoices += synth->getNumActiveVoices();
        }
        callbackLogFile << breakdown.dispatch << ','
                        << breakdown.renderMethod << ','
                        << breakdown.data << ','
                        << breakdown.amplitude << ','
                        << breakdown.filters << ','
                        << breakdown.panning << ','
                        << breakdown.effects << ','
                        << numVoices << ','
                        << blockSize << '\n';
    };

    fmidi_smf_u midiFile { fmidi_smf_file_read(u8EncodedString(midiPath).c_str()) };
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
    sfz::AudioBuffer<float> audioBuffer { 2, blockSize };
    sfz::Buffer<float> interleavedBuffer { 2 * blockSize };
    sfz::Buffer<int16_t> interleavedPcm { 2 * blockSize };

    sfz::AudioBuffer<float> scratchBuffer { 2, blockSize };
    auto renderMixedBlock = [&] {
        bool first = true;
        for (auto* synth : activeSynths) {
            if (first) {
                synth->renderBlock(audioBuffer);
                first = false;
            } else {
                synth->renderBlock(scratchBuffer);
                for (size_t channel = 0; channel < 2; ++channel)
                    sfz::add<float>(scratchBuffer.getConstSpan(channel), audioBuffer.getSpan(channel));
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
        sfz::writeInterleaved(audioBuffer.getConstSpan(0), audioBuffer.getConstSpan(1), absl::MakeSpan(interleavedBuffer));
        const void* outputSamples = interleavedBuffer.data();
        if (!useFloat) {
            floatToS16(interleavedPcm.data(), interleavedBuffer.data(), 2 * blockSize);
            outputSamples = interleavedPcm.data();
        }

        numFramesWritten += drwav_write_pcm_frames(&outputFile, blockSize, outputSamples);
        writeLogLine();
    }

    if (!useEOT) {
        auto averagePower = sfz::meanSquared<float>(interleavedBuffer);
        while (averagePower > 1e-12f) {
            renderMixedBlock();
            sfz::writeInterleaved(audioBuffer.getConstSpan(0), audioBuffer.getConstSpan(1), absl::MakeSpan(interleavedBuffer));
            const void* outputSamples = interleavedBuffer.data();
            if (!useFloat) {
                floatToS16(interleavedPcm.data(), interleavedBuffer.data(), 2 * blockSize);
                outputSamples = interleavedPcm.data();
            }

            numFramesWritten += drwav_write_pcm_frames(&outputFile, blockSize, outputSamples);
            writeLogLine();
            averagePower = sfz::meanSquared<float>(interleavedBuffer);
        }
    }

    drwav_uninit(&outputFile);
    LOG_INFO("Wrote " << numFramesWritten << " frames of sound data in" << outputPath.string());

    // Pump the buffered text log messages of all synths (offline render: this
    // thread is the control thread here, so writing to stderr is safe).
    for (auto* synth : activeSynths)
        pumpSynthLogs(*synth);

    return 0;
}
