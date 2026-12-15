// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

/**
 * @file
 * @brief Scrolling history of the voices, one vertical lane per voice.
 */

#pragma once

#include "SpscRing.h"
#include "sfizz_message.h"
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <string>
#include <vector>

struct ImVec2;

/**
 * @brief Voice lifecycle recorder + ImGui rendering.
 *
 * Time flows down, the present is at the bottom. Times are in audio frames,
 * counted by the real-time thread, so the events are placed with their delay
 * within the block (the engine reports the end of a voice without one, hence
 * at the start of the block).
 *
 * Recording is meant to follow the visibility of the view: the clock only runs
 * while recording, hence the history has no holes but a mark at each restart.
 *
 * The events reach the UI thread through a lock-free queue. Its producer is
 * the real-time thread, or the UI thread while it holds the lock which keeps
 * the real-time thread out of the synth (loading a file ends voices).
 */
class VoiceWaterfall {
public:
    static constexpr size_t maxLanes = 256; // the engine never has more voices
    static constexpr size_t maxSpans = 100000;

    //! sfizz_receive_t-compatible trampoline, for a client subscribed to the
    //! "/trace/voice/*" events. Real-time safe.
    static void receiveTrampoline(void* data, int delay, const char* path, const char* sig, const sfizz_arg_t* args);

    //! Real-time thread: count frames sent to the audio device.
    void advanceClock(uint32_t frames) noexcept
    {
        if (recording_.load(std::memory_order_relaxed))
            clock_.fetch_add(frames, std::memory_order_relaxed);
    }

    //! UI thread: call before subscribing the client. The voices which already
    //! sound are unknown.
    void startRecording();

    //! UI thread: call after unsubscribing the client.
    void stopRecording();

    bool recording() const noexcept { return recording_.load(std::memory_order_relaxed); }

    //! With the synth locked: every voice was cut without an event, by a change
    //! of the number of voices, or of instrument if `newInstrument`.
    void pushVoicesReset(bool newInstrument) noexcept;

    //! UI thread, once per frame even when hidden: record the pending events.
    void update(double deltaTime, double sampleRate);

    //! ImGui rendering of the controls and lanes (no window of its own).
    //! `numVoices` is the polyphony: the engine has extra voices which hold the
    //! releases of the stolen ones, their lanes appear once they are used.
    void drawContents(int numVoices, const std::vector<std::string>& regionSamples);

private:
    static constexpr int64_t never = std::numeric_limits<int64_t>::max();

    enum class EventType : uint8_t {
        Started,
        Ended,
        Released,
        ReleaseCancelled,
        Stolen,
        Params,
        VoicesReset,
        InstrumentReset,
    };
    //! As sent with the voice started event.
    enum class Trigger : uint8_t {
        NoteOn,
        NoteOff,
        CC,
    };
    struct Event {
        int64_t time;
        int32_t voice;
        int32_t region;
        int32_t note;
        float velocity;
        float gain; //!< in dB
        float pitchRatio;
        float baseFrequency; //!< in Hz
        EventType type;
        Trigger trigger;
    };
    //! One life of a voice. The spans of a lane are ordered and do not overlap.
    struct Span {
        int64_t start;
        int64_t end; //!< `never` while the voice is alive
        int64_t released; //!< `never` if the voice did not enter its release
        int64_t stolen; //!< `never` if the voice was not stolen
        int32_t region;
        int32_t note;
        float velocity;
        uint32_t instrument; //!< the region index is only valid for this one
        Trigger trigger;
        uint32_t group; //!< shared by the voices of a note-on and of its release, 0 if none
        bool cut; //!< still alive at the end, when the recording stopped
        bool hasParams;
        float gain;
        float pitchRatio;
        float baseFrequency;
    };
    using Lane = std::deque<Span>;

    //! Latest note-on of a key, to link its release voices.
    struct Attack {
        int64_t time;
        uint32_t group;
    };

    void pushEvent(const Event& event) noexcept;
    void handleEvent(const Event& event);
    void drainEvents();
    uint32_t findGroup(const Event& event);
    void forgetAttacks() { attacks_.fill({ 0, 0 }); }
    void endAllSpans(int64_t time, bool cut);
    void evictOldest();
    void clear();
    size_t numLanesToDraw(size_t numVoices) const;
    void drawLanes(size_t numVoices, const std::vector<std::string>& regionSamples);
    void drawTooltip(size_t voice, const Span& span, const std::vector<size_t>& attackVoices,
        const std::vector<size_t>& releaseVoices, const std::vector<std::string>& regionSamples) const;
    //! First span of the lane which is not over at this time.
    static Lane::const_iterator firstSpanFrom(const Lane& lane, double time);

    std::atomic<int64_t> clock_ { 0 };
    std::atomic<bool> recording_ { false };
    std::atomic<uint32_t> dropped_ { 0 };
    SpscRing<Event, 4096> queue_;

    // UI thread only.
    std::array<Lane, maxLanes> lanes_;
    std::vector<int64_t> restarts_; // times at which the recording resumed
    std::array<Attack, 128> attacks_ {};
    uint32_t lastGroup_ = 0;
    size_t numSpans_ = 0;
    uint32_t instrument_ = 0;
    int64_t historyStart_ = 0; // the history is incomplete before
    double sampleRate_ = 48000.0;
    double now_ = 0.0; // clock_, smoothed: it advances by whole audio blocks
    double viewEnd_ = 0.0; // time at the bottom of the view
    float pixelsPerSecond_ = 100.0f;
    bool follow_ = true;
};
