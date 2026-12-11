// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

/**
 * @file
 * @brief Thin miniaudio wrapper: stereo float playback device.
 */

#pragma once

#include "miniaudio.h"
#include <cstdint>

class AudioDevice {
public:
    //! Called on the audio (real-time) thread with an interleaved stereo buffer.
    using DataCallback = void (*)(void* userData, float* output, uint32_t frameCount);

    AudioDevice() = default;
    ~AudioDevice();

    AudioDevice(const AudioDevice&) = delete;
    AudioDevice& operator=(const AudioDevice&) = delete;

    //! Configure the device without starting it; sampleRate() is valid after this.
    bool init(void* userData, DataCallback callback);
    //! Start the audio thread. Call only once init() succeeded.
    bool start();
    void shutdown();

    bool isRunning() const noexcept { return running_; }
    uint32_t sampleRate() const noexcept { return sampleRate_; }
    uint32_t channels() const noexcept { return channels_; }

private:
    static void maDataCallback(ma_device* device, void* output, const void* input, ma_uint32 frameCount);

    ma_device device_ {};
    void* userData_ = nullptr;
    DataCallback callback_ = nullptr;
    uint32_t sampleRate_ = 0;
    uint32_t channels_ = 2;
    bool running_ = false;
};
