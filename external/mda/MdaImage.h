// SPDX-License-Identifier: MIT
//
// MDA Image DSP processor (stereo image / MS matrix).
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaImage.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.

#pragma once

#include <cmath>

namespace mda {

class Image {
public:
    Image()
    {
        _param[0] = 0.6f;  // mode
        _param[1] = 0.75f; // width
        _param[2] = 0.5f;  // skew
        _param[3] = 0.75f; // centre
        _param[4] = 0.5f;  // balance
        _param[5] = 0.5f;  // output
        updateDerived();
    }

    void setSampleRate(float sampleRate) { _sampleRate = sampleRate; }
    void clear() {}

    void setParameter(int index, float value)
    {
        if (index < 0 || index >= 6)
            return;
        _param[index] = value;
        updateDerived();
    }

    float getParameter(int index) const
    {
        if (index < 0 || index >= 6)
            return 0.0f;
        return _param[index];
    }

    int getNumParameters() const { return 6; }

    void processReplacing(const float* in1, const float* in2, float* out1, float* out2, int sampleFrames)
    {
        const float ll = _l2l, lr = _l2r, rl = _r2l, rr = _r2r;
        for (int i = 0; i < sampleFrames; ++i) {
            const float a = in1[i];
            const float b = in2[i];
            out1[i] = ll * a + rl * b;
            out2[i] = rr * b + lr * a;
        }
    }

private:
    void updateDerived()
    {
        const float w = 4.0f * _param[1] - 2.0f; // width
        const float k = 2.0f * _param[2];        // balance
        const float c = 4.0f * _param[3] - 2.0f; // depth
        const float b = 2.0f * _param[4];        // pan
        float g = std::pow(10.0f, 2.0f * _param[5] - 1.0f);

        switch (static_cast<int>(_param[0] * 3.9f)) {
        case 0: // SM->LR
            _r2l = g * c * (2.0f - b);
            _l2l = g * w * (2.0f - k);
            _r2r = g * c * b;
            _l2r = -g * w * k;
            break;
        case 1: // MS->LR
            _l2l = g * c * (2.0f - b);
            _r2l = g * w * (2.0f - k);
            _l2r = g * c * b;
            _r2r = -g * w * k;
            break;
        case 2: // LR->LR
            g *= 0.5f;
            _l2l = g * (c * (2.0f - b) + w * (2.0f - k));
            _r2l = g * (c * (2.0f - b) - w * (2.0f - k));
            _l2r = g * (c * b - w * k);
            _r2r = g * (c * b + w * k);
            break;
        case 3: // LR->MS
        default:
            g *= 0.5f;
            _l2l = g * (2.0f - b) * (2.0f - k);
            _r2l = g * (2.0f - b) * k;
            _l2r = -g * b * (2.0f - k);
            _r2r = g * b * k;
            break;
        }
    }

    float _sampleRate { 44100.0f };
    float _param[6] {};
    float _l2l { 1.0f }, _l2r { 0.0f }, _r2l { 0.0f }, _r2r { 1.0f };
};

} // namespace mda
