// SPDX-License-Identifier: MIT
//
// MDA RoundPan DSP processor (auto-panner).
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaRoundPan.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.

#pragma once

#include <cmath>

namespace mda {

class RoundPan {
public:
    RoundPan()
    {
        _param[0] = 0.5f; // pan
        _param[1] = 0.8f; // auto
        updateDerived();
        clear();
    }

    void setSampleRate(float sampleRate)
    {
        _sampleRate = sampleRate;
        updateDerived();
    }

    void clear() { _phi = 0.0f; }

    void setParameter(int index, float value)
    {
        if (index < 0 || index >= 2)
            return;
        _param[index] = value;
        if (index == 0)
            _phi = static_cast<float>(6.2831853 * (_param[0] - 0.5));
        updateDerived();
    }

    float getParameter(int index) const
    {
        if (index < 0 || index >= 2)
            return 0.0f;
        return _param[index];
    }

    int getNumParameters() const { return 2; }

    void processReplacing(const float* in1, const float* in2, float* out1, float* out2, int sampleFrames)
    {
        const float x = 0.5f, y = 0.7854f;
        const float fourpi = 12.566371f;
        float ph = _phi;
        const float dph = _dphi;

        for (int i = 0; i < sampleFrames; ++i) {
            const float a = x * (in1[i] + in2[i]);
            out1[i] = a * -std::sin((x * ph) - y);
            out2[i] = a * std::sin((x * ph) + y);
            ph += dph;
        }
        if (ph < 0.0f)
            ph += fourpi;
        else if (ph > fourpi)
            ph -= fourpi;
        _phi = ph;
    }

private:
    void updateDerived()
    {
        if (_param[1] > 0.55f) {
            _dphi = static_cast<float>(20.0 * (_param[1] - 0.55) / _sampleRate);
        } else if (_param[1] < 0.45f) {
            _dphi = static_cast<float>(-20.0 * (0.45 - _param[1]) / _sampleRate);
        } else {
            _dphi = 0.0f;
        }
    }

    float _sampleRate { 44100.0f };
    float _param[2] {};
    float _phi { 0.0f }, _dphi { 0.0f };
};

} // namespace mda
