// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

/**
 * @file
 * @brief Application core of the sfizz debug UI.
 */

#pragma once

#include "AudioDevice.h"
#include "FileBrowser.h"
#include "LogView.h"
#include "MidiEvent.h"
#include "PianoWidget.h"
#include "Scope.h"
#include "SpscRing.h"
#include "sfizz.hpp"
#include <SpinMutex.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

struct GLFWwindow;

/**
 * @brief Owns the synth, the audio device and the UI state.
 *
 * Threading follows the sfizz two-task contract: the miniaudio callback is
 * the RT thread (renderBlock + MIDI dispatch + messaging queries), the
 * GLFW/ImGui loop is the CT thread (file loading, settings). `mutex_`
 * serializes CT-side operations that are forbidden while the RT thread
 * renders; when the UI thread holds it, the audio callback outputs silence.
 *
 * Engine introspection (used CCs, keyswitches, ...) goes through the
 * synth messaging client: the UI enqueues query paths, the RT thread sends
 * them, and the replies are ferried back through a lock-free ring.
 */
class App {
public:
    App() = default;
    ~App() = default;

    App(const App&) = delete;
    App& operator=(const App&) = delete;

    bool init(const std::string& initialFile);
    int run();
    void shutdown();

    //! RT thread (miniaudio callback), interleaved stereo output.
    void audioCallback(float* out, uint32_t frameCount);

    //! UI thread: queue a MIDI event for dispatch on the RT thread.
    void pushMidiEvent(uint8_t status, uint8_t data1, uint8_t data2);

private:
    static constexpr uint32_t maxChunkFrames = 4096;
    static constexpr size_t numCCs = 512;
    static constexpr size_t numNotes = 128;

    struct QueryMsg {
        char path[64];
    };
    struct ReplyMsg {
        char path[64];
        char sig[9];
        double nums[4];
        char str[256];
        uint8_t blob[64];
        uint32_t blobSize;
        int nargs;
    };

    static void audioTrampoline(void* userData, float* out, uint32_t frameCount);
    static void receiveTrampoline(void* data, int delay, const char* path, const char* sig, const sfizz_arg_t* args);
    //! Engine events (/event/loaded on the control thread, /event/keyswitch on
    //! the real-time thread): only sets atomics, picked up in scheduleQueries().
    static void eventTrampoline(void* data, int delay, const char* path, const char* sig, const sfizz_arg_t* args);

    void buildUI();
    void drawFileSection();
    void drawSynthSection();
    void drawCCSection();
    void drawKeyswitchSection();
    void scheduleQueries();
    void drainReplies();
    void handleReply(const ReplyMsg& msg);
    static void vSplitter(const char* id, float& value, float minValue, float maxValue);

    void loadSfzFile(const std::string& path);
    void resetInstrumentState();
    void querySampleNames();
    void syncLogSubscriptions();
    void addRecent(const std::string& path);
    void enqueueQuery(const char* path);

    sfz::Sfizz synth_;
    sfz::Sfizz::ClientPtr client_;
    sfz::Sfizz::ClientPtr logClient_; // receives the synth log/trace events feeding the log pane
    sfz::Sfizz::ClientPtr eventClient_; // receives /event/loaded and /event/keyswitch
    static constexpr const char* voiceTracePath = "/trace/voice/*";
    bool voiceSubscribed_ = false;
    AudioDevice audio_;
    SpinMutex mutex_; // guards loadSfzFile/setNumVoices vs renderBlock
    SpscRing<MidiEvent, 2048> uiEvents_;
    SpscRing<QueryMsg, 64> queryQueue_;
    SpscRing<ReplyMsg, 256> replyQueue_;
    Scope scope_;
    LogView log_;

    GLFWwindow* window_ = nullptr;
    std::vector<float> scratchL_;
    std::vector<float> scratchR_;

    // RT-applied control state (setVolume/allSoundOff are RT-only in the API)
    std::atomic<float> pendingVolume_ { 0.0f };
    std::atomic<bool> volumeDirty_ { false };
    std::atomic<bool> allSoundOffRequested_ { false };
    static constexpr int noKeyswitchEvent = -2; // -1 is a valid "no current switch"
    std::atomic<bool> slotsDirty_ { false }; // a file was loaded: query the slots again
    std::atomic<int> keyswitchEvent_ { noKeyswitchEvent }; // latest /event/keyswitch value

    // Engine introspection state, UI thread only.
    std::array<bool, numCCs> usedCCs_ {};
    std::array<float, numCCs> ccValues_ {};
    std::array<bool, numCCs> ccLabelKnown_ {};
    std::array<bool, numNotes> playableNotes_ {}; // keys mapped by a region (/key/slots)
    std::vector<std::string> regionSamples_; // /region<N>/sample, for the voice started log
    size_t nextSampleQuery_ = 0; // next region to query, batched over frames
    std::array<bool, numNotes> keySwitchNotes_ {};
    std::array<bool, numNotes> swLabelKnown_ {};
    std::unordered_map<int, std::string> ccLabels_;
    std::unordered_map<int, std::string> swLabels_;
    int currentSwitch_ = -1;
    double queryTimer_ = 0.0;
    uint64_t lastDroppedLogCount_ = 0;

    // UI state: fixed single-window layout with draggable side splitters.
    double sampleRate_ = 0.0;
    std::string loadedSfz_;
    bool collapseFileNext_ = false;
    std::vector<std::string> recentFiles_;
    FileBrowser sfzBrowser_;
    PianoWidget piano_;
    float leftWidth_ = 300.0f;
    float rightWidth_ = 260.0f;
    float pianoHeight_ = 160.0f;
    int numVoices_ = 64;
    int pitchBend_ = 0;
};
