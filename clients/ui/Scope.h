// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

/**
 * @file
 * @brief Lock-free stereo sample ring for the streaming waveform view.
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

class Scope {
public:
    Scope() = default;

    //! Set the ring size to `seconds` of audio at `sampleRate`. Call on the UI
    //! thread before the audio device is started (the buffer is then written
    //! from the RT thread).
    void setWindow(double sampleRate, double seconds);

    //! Real-time thread: append `frames` stereo frames from two channel buffers.
    void push(const float* left, const float* right, uint32_t frames) noexcept;

    //! UI thread: copy up to `maxFrames` of the most recent frames (interleaved
    //! L/R) into `out`; returns the frame count and the peak of the copied range.
    size_t readLatest(float* out, size_t maxFrames, float& peak) noexcept;

    //! ImGui rendering of the controls + waveform + peak meters (no window of
    //! its own; the caller provides the surrounding child window).
    void drawContents();

    bool enabled() const noexcept { return enabled_.load(); }
    void setEnabled(bool enabled) noexcept { enabled_.store(enabled); }

    size_t capacityFrames() const noexcept { return capacityFrames_; }

private:
    size_t capacityFrames_ = 1 << 15;
    std::vector<float> buffer_; // capacityFrames_ * 2, interleaved L/R
    std::vector<float> drawBuffer_; // UI-side scratch, interleaved L/R
    std::atomic<size_t> head_ { 0 }; // total frames written (monotonic)
    std::atomic<bool> enabled_ { true };
    bool normalize_ = true; // UI thread only
    float gain_ = 1.0f; // smoothed normalization gain, UI thread only
};
