// Copyright (c) 2019, Paul Ferrand
// All rights reserved.

// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:

// 1. Redistributions of source code must retain the above copyright notice, this
//    list of conditions and the following disclaimer.
// 2. Redistributions in binary form must reproduce the above copyright notice,
//    this list of conditions and the following disclaimer in the documentation
//    and/or other materials provided with the distribution.

// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
// ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
// WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
// DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR
// ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
// (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
// LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
// ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
// (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
// SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

#include "SynthHandles.h"
#include "sfizz/Config.h"
#include "sfizz/import/sfizz_import.h"
#include "MidiHelpers.h"
#include <absl/flags/parse.h>
#include <absl/flags/flag.h>
#include <absl/strings/str_format.h>
#include <absl/types/span.h>
#include <SpinMutex.h>
#include <atomic>
#include <cstddef>
#include <ios>
#include <iostream>
#include <jack/jack.h>
#include <jack/midiport.h>
#include <jack/types.h>
#include <ostream>
#include <signal.h>
#include <string_view>
#include <chrono>
#include <thread>
#include <mutex>
#include <algorithm>
#include <array>
#include <vector>
#ifdef _WIN32
#include <io.h>
#include <cstdio>
#else
#include <unistd.h>
#endif

static constexpr uint32_t maxChannels = static_cast<uint32_t>(sfz::config::maxChannels);
static constexpr uint32_t maxStereoOutputs = maxChannels / 2;

static const SynthPtr synth { sfizz_create_synth() };

static jack_port_t* midiInputPort;
static std::array<jack_port_t*, maxChannels> outputPort {};
static jack_client_t* client;
// Held by the changes that need the rendering to stop; it outputs silence
static SpinMutex processMutex;
// Held by everything that changes the synth outside of the rendering: the
// command line and the JACK callbacks run on different threads
static std::mutex controlMutex;
static uint32_t numOutputs { 0 };

// Opt-in synth logging: the receive callback runs on the RT thread, so it only
// updates atomic counters here; the buffered text logs are printed from the
// main loop.
static std::atomic<uint64_t> numVoiceEvents { 0 };
static std::atomic<int> lastVoiceId { -1 };
static std::atomic<int> lastNote { -1 };

static void onSynthMessage(void* /*data*/, int /*delay*/, const char* path, const char* sig, const sfizz_arg_t* args)
{
    // The arguments are the voice, the region, the note, the velocity and the trigger
    if (std::string_view(path) == SFIZZ_PATH_TRACE_VOICE_STARTED && std::string_view(sig) == "iiifi") {
        lastVoiceId.store(args[0].i, std::memory_order_relaxed);
        lastNote.store(args[2].i, std::memory_order_relaxed);
    }
    numVoiceEvents.fetch_add(1, std::memory_order_relaxed);
}

static void printLogRecord(void* /*data*/, const sfizz_log_record_t* record)
{
    static const char* levelNames[] = { "DEBUG", "INFO", "WARN", "ERROR" };
    const char* level = (record->level >= SFIZZ_LOG_DEBUG && record->level <= SFIZZ_LOG_ERROR)
        ? levelNames[record->level] : "?";
    std::cerr << "[sfizz " << level << "] " << std::string_view(record->text, record->length) << '\n';
}

int process(jack_nframes_t numFrames, void* arg)
{
    auto* synth = static_cast<sfizz_synth_t*>(arg);

    auto* buffer = jack_port_get_buffer(midiInputPort, numFrames);
    assert(buffer);

    std::array<float*, maxChannels> output;
    for (uint32_t i = 0; i < numOutputs; ++i) {
        output[i] = reinterpret_cast<float*>(jack_port_get_buffer(outputPort[i], numFrames));
    }

    std::unique_lock<SpinMutex> lock { processMutex, std::try_to_lock };
    if (!lock.owns_lock()) {
        for (uint32_t i = 0; i < numOutputs; ++i) {
            std::fill_n(output[i], numFrames, 0.0f);
        }
        return 0;
    }

    auto numMidiEvents = jack_midi_get_event_count(buffer);
    jack_midi_event_t event;

    // Midi dispatching
    for (uint32_t i = 0; i < numMidiEvents; ++i) {
        if (jack_midi_event_get(&event, buffer, i) != 0)
            continue;

        if (event.size == 0)
            continue;

        switch (midi::status(event.buffer[0])) {
        case midi::noteOff: noteoff:
            sfizz_send_note_off(synth, event.time, event.buffer[1], event.buffer[2]);
            break;
        case midi::noteOn:
            if (event.buffer[2] == 0)
                goto noteoff;
            sfizz_send_note_on(synth, event.time, event.buffer[1], event.buffer[2]);
            break;
        case midi::polyphonicPressure:
            sfizz_send_poly_aftertouch(synth, event.time, event.buffer[1], event.buffer[2]);
            break;
        case midi::controlChange:
            sfizz_send_cc(synth, event.time, event.buffer[1], event.buffer[2]);
            break;
        case midi::programChange:
            // Not implemented
            break;
        case midi::channelPressure:
            sfizz_send_channel_aftertouch(synth, event.time, event.buffer[1]);
            break;
        case midi::pitchBend:
            sfizz_send_pitch_wheel(synth, event.time, midi::buildAndCenterPitch(event.buffer[1], event.buffer[2]));
            break;
        case midi::systemMessage:
            // Not implemented
            break;
        }
    }

    sfizz_render_block(synth, output.data(), static_cast<int>(numOutputs), static_cast<int>(numFrames));

    return 0;
}

int sampleBlockChanged(jack_nframes_t nframes, void* arg)
{
    if (arg == nullptr)
        return 0;

    auto* synth = static_cast<sfizz_synth_t*>(arg);
    // DBG("Sample per block changed to " << nframes);
    std::lock_guard<std::mutex> controlLock { controlMutex };
    std::lock_guard<SpinMutex> lock { processMutex };
    sfizz_set_samples_per_block(synth, static_cast<int>(nframes));
    return 0;
}

int sampleRateChanged(jack_nframes_t nframes, void* arg)
{
    if (arg == nullptr)
        return 0;

    auto* synth = static_cast<sfizz_synth_t*>(arg);
    // DBG("Sample rate changed to " << nframes);
    std::lock_guard<std::mutex> controlLock { controlMutex };
    std::lock_guard<SpinMutex> lock { processMutex };
    sfizz_set_sample_rate(synth, static_cast<float>(nframes));
    return 0;
}

static volatile sig_atomic_t shouldClose { false };

static void done(int sig)
{
    std::cout << "Signal received" << '\n';
    shouldClose = true;
    (void)sig;
    // if (client != nullptr)

    // exit(0);
}

bool loadInstrument(const char* fpath)
{
    const char* importFormat = nullptr;
    if (!sfizz_load_or_import_file(synth.get(), fpath, &importFormat)) {
        std::cout << "Could not load the instrument file: " << fpath << '\n';
        return false;
    }

    std::cout << "Instrument loaded: " << fpath << '\n';
    std::cout << "===========================" << '\n';
    std::cout << "Total:" << '\n';
    std::cout << "\tMasters: " << queryInstrumentCount(synth.get(), "/num_masters") << '\n';
    std::cout << "\tGroups: " << queryInstrumentCount(synth.get(), "/num_groups") << '\n';
    std::cout << "\tRegions: " << queryInstrumentCount(synth.get(), "/num_regions") << '\n';
    std::cout << "\tCurves: " << queryInstrumentCount(synth.get(), "/num_curves") << '\n';
    std::cout << "\tPreloadedSamples: " << queryInstrumentCount(synth.get(), "/num_samples") << '\n';
    std::cout << "===========================" << '\n';
    std::cout << "Unknown opcodes:";
    const int numUnknownOpcodes = queryInstrumentCount(synth.get(), "/num_unknown_opcodes");
    for (int i = 0; i < numUnknownOpcodes; ++i) {
        sfizz_value_t opcode {};
        const std::string path = absl::StrFormat("/unknown_opcode%d", i);
        if (sfizz_query_instrument(synth.get(), path.c_str(), &opcode) && opcode.type == 's')
            std::cout << (i > 0 ? "," : "") << opcode.s;
    }
    std::cout << '\n';
    if (importFormat) {
        std::cout << "===========================" << '\n';
        std::cout << "Import format: " << importFormat << '\n';
    }
    // std::cout << std::flush;

    return true;
}

std::vector<std::string> stringTokenize(const std::string& str)
{
    std::vector<std::string> tokens;
    std::string part = "";
    for (size_t i = 0; i < str.length(); i++) {
        char c = str[i];
        if (c == ' ' && part != "") {
            tokens.push_back(part);
            part = "";
        } else if (c == '\"') {
            i++;
            while (str[i] != '\"') {
                part += str[i];
                i++;
            }
            tokens.push_back(part);
            part = "";
        } else {
            part += c;
        }
    }
    if (part != "") {
        tokens.push_back(part);
    }
    return tokens;
}

static bool isStdinTty()
{
#ifdef _WIN32
    return _isatty(_fileno(stdin)) != 0;
#else
    return isatty(STDIN_FILENO) != 0;
#endif
}

void cliThreadProc()
{
    const std::string whitespace = " \t";
    const bool isInteractive = isStdinTty();
    while (!shouldClose) {
        if (isInteractive)
            std::cout << "\n> " << std::flush;

        std::string command;
        if (!std::getline(std::cin, command)) {
            if (isInteractive)
                shouldClose = true;
            break;
        }
        std::size_t start = command.length()? command.find_first_not_of(whitespace): 0;
        std::size_t pos = command.find_first_of(whitespace, start);
        std::string kw = command.substr(start, pos - start);
        std::string args = command.substr(pos + 1);
        std::vector<std::string> tokens = stringTokenize(args);

        if (kw == "load_instrument") {
            try {
                std::lock_guard<std::mutex> lock { controlMutex };
                loadInstrument(tokens[0].c_str());
            } catch (...) {
                std::cout << "ERROR: Can't load instrument!\n";
            }
        } else if (kw == "set_preload_size") {
            try {
                std::lock_guard<std::mutex> lock { controlMutex };
                sfizz_set_preload_size(synth.get(), stoi(args));
            } catch (...) {
                std::cout << "ERROR: Can't set preload size!\n";
            }
        } else if (kw == "set_voices") {
            try {
                std::lock_guard<std::mutex> lock { controlMutex };
                sfizz_set_num_voices(synth.get(), stoi(args));
            } catch (...) {
                std::cout << "ERROR: Can't set num of voices!\n";
            }
        } else if (kw == "quit") {
            shouldClose = true;
        } else if (kw.size() > 0) {
            std::cout << "ERROR: Unknown command '" << kw << "'!\n";
        }
    }
}

ABSL_FLAG(std::string, client_name, "sfizz", "Jack client name");
ABSL_FLAG(uint32_t, preload_size, 8192, "Preloaded size");
ABSL_FLAG(uint32_t, num_voices, 32, "Num of voices");
ABSL_FLAG(uint32_t, num_outputs, 1, "Num of stereo outputs");
ABSL_FLAG(bool, jack_autoconnect, false, "Autoconnect audio output");
ABSL_FLAG(bool, state, false, "Output the synth state in the jack loop");

int main(int argc, char** argv)
{
    auto arguments = absl::ParseCommandLine(argc, argv);

    auto filesToParse = absl::MakeConstSpan(arguments).subspan(1);
    const std::string clientName = absl::GetFlag(FLAGS_client_name);
    const uint32_t preload_size = absl::GetFlag(FLAGS_preload_size);
    const uint32_t num_voices = absl::GetFlag(FLAGS_num_voices);
    const uint32_t num_outputs = absl::GetFlag(FLAGS_num_outputs);
    const bool jack_autoconnect = absl::GetFlag(FLAGS_jack_autoconnect);
    const bool verboseState = absl::GetFlag(FLAGS_state);

    if (num_outputs == 0 || num_outputs > maxStereoOutputs) {
        std::cerr << "Invalid number of stereo outputs: " << num_outputs
                  << " (must be between 1 and " << maxStereoOutputs << ")\n";
        return 1;
    }

    std::cout << "Flags" << '\n';
    std::cout << "- Client name: " << clientName << '\n';
    std::cout << "- Preloaded size: " << preload_size << '\n';
    std::cout << "- Num of voices: " << num_voices << '\n';
    std::cout << "- Num of stereo outputs: " << num_outputs << '\n';
    std::cout << "- Audio Autoconnect: " << jack_autoconnect << '\n';
    std::cout << "- Verbose State: " << verboseState << '\n';

    std::cout << "Positional arguments:";
    for (auto& file : filesToParse)
        std::cout << " " << file << ',';
    std::cout << '\n';


    sfizz_set_preload_size(synth.get(), preload_size);
    sfizz_set_num_voices(synth.get(), static_cast<int>(num_voices));

    // Opt-in logging: subscribe to voice trace events only when verbose state
    // output is requested, and buffer text log messages for the main loop.
    struct VoiceTraceSubscription {
        ClientPtr client;
        ~VoiceTraceSubscription()
        {
            if (client)
                sfizz_unsubscribe(synth.get(), "/trace/voice/*");
        }
    } voiceTrace;
    if (verboseState) {
        voiceTrace.client.reset(sfizz_create_client(nullptr));
        sfizz_set_receive_callback(voiceTrace.client.get(), &onSynthMessage);
        sfizz_subscribe(synth.get(), "/trace/voice/*", voiceTrace.client.get());
    }
    sfizz_set_log_buffering_enabled(synth.get(), true);

    numOutputs = num_outputs * 2;

    jack_status_t status;
    client = jack_client_open(clientName.c_str(), JackNullOption, &status);
    if (client == nullptr) {
        std::cerr << "Could not open JACK client" << '\n';
        // if (status & JackFailure)
        //     std::cerr << "JackFailure: Overall operation failed" << '\n';
        return 1;
    }

    if (status & JackNameNotUnique) {
        std::cout << "Name was taken: assigned " << jack_get_client_name(client) << "instead" << '\n';
    }
    if (status & JackServerStarted) {
        std::cout << "Connected to JACK" << '\n';
    }

    sfizz_set_samples_per_block(synth.get(), static_cast<int>(jack_get_buffer_size(client)));
    sfizz_set_sample_rate(synth.get(), static_cast<float>(jack_get_sample_rate(client)));

    jack_set_sample_rate_callback(client, sampleRateChanged, synth.get());
    jack_set_buffer_size_callback(client, sampleBlockChanged, synth.get());
    jack_set_process_callback(client, process, synth.get());

    midiInputPort = jack_port_register(client, "input", JACK_DEFAULT_MIDI_TYPE, JackPortIsInput, 0);
    if (midiInputPort == nullptr) {
        std::cerr << "Could not open MIDI input port" << '\n';
        return 1;
    }

    for (uint32_t i = 0; i < numOutputs; ++i) {
        std::string name = absl::StrFormat("output_%d", i + 1);
        outputPort[i] = jack_port_register(client, name.c_str(), JACK_DEFAULT_AUDIO_TYPE, JackPortIsOutput, 0);
        if (outputPort[i] == nullptr) {
            std::cerr << "Could not open output port " << name << '\n';
            return 1;
        }
    }

    if (jack_activate(client) != 0) {
        std::cerr << "Could not activate client" << '\n';
        return 1;
    }

    if (jack_autoconnect) {
        auto systemPorts = jack_get_ports(client, nullptr, nullptr, JackPortIsPhysical | JackPortIsInput);
        if (systemPorts == nullptr) {
            std::cerr << "No physical output ports found" << '\n';
            return 1;
        }

        for (uint32_t i = 0; (i < numOutputs) && (systemPorts[i] != nullptr); ++i) {
            if (jack_connect(client, jack_port_name(outputPort[i]), systemPorts[i])) {
                std::cerr << "Cannot connect to physical output ports (" << i << ")" << '\n';
            }
        }

        jack_free(systemPorts);
    }

    if (!filesToParse.empty() && filesToParse[0]) {
        loadInstrument(filesToParse[0]);
    }

    std::thread cli_thread(cliThreadProc);

    signal(SIGHUP, done);
    signal(SIGINT, done);
    signal(SIGTERM, done);
    signal(SIGQUIT, done);

    while (!shouldClose) {
        sfizz_pump_log(synth.get(), &printLogRecord, nullptr);
        if (verboseState) {
            std::cout << "Active voices: " << sfizz_get_num_active_voices(synth.get()) << '\n';
            std::cout << "Voice events: " << numVoiceEvents.load()
                      << " (last: voice " << lastVoiceId.load() << ", note " << lastNote.load() << ")\n";
        }
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }

    std::cout << "Closing..." << '\n';
    jack_client_close(client);
    cli_thread.join();
    return 0;
}
