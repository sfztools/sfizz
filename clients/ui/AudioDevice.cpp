// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have received a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

#include "AudioDevice.h"
#include <cstring>

AudioDevice::~AudioDevice()
{
    shutdown();
}

bool AudioDevice::init(void* userData, DataCallback callback)
{
    userData_ = userData;
    callback_ = callback;

    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    config.playback.format = ma_format_f32;
    config.playback.channels = 2;
    config.sampleRate = 0; // use the default device sample rate
    config.periodSizeInFrames = 256;
    config.periods = 4;
    config.dataCallback = &AudioDevice::maDataCallback;

    if (ma_device_init(nullptr, &config, &device_) != MA_SUCCESS)
        return false;

    device_.pUserData = this;
    sampleRate_ = device_.sampleRate;
    channels_ = device_.playback.channels;
    return true;
}

bool AudioDevice::start()
{
    if (ma_device_start(&device_) != MA_SUCCESS)
        return false;

    running_ = true;
    return true;
}

void AudioDevice::shutdown()
{
    if (running_) {
        ma_device_stop(&device_);
        running_ = false;
    }
    ma_device_uninit(&device_);
}

void AudioDevice::maDataCallback(ma_device* device, void* output, const void* /*input*/, ma_uint32 frameCount)
{
    auto* self = static_cast<AudioDevice*>(device->pUserData);
    float* out = static_cast<float*>(output);
    if (self != nullptr && self->callback_ != nullptr)
        self->callback_(self->userData_, out, frameCount);
    else
        std::memset(out, 0, static_cast<size_t>(frameCount) * device->playback.channels * sizeof(float));
}
