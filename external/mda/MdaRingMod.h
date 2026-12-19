// SPDX-License-Identifier: MIT
//
// MDA RingMod DSP processor.
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaRingMod.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.

#pragma once

#include <cmath>

namespace mda {

class RingMod {
public:
    RingMod()
    {
        _param[0] = 0.0625f; // freq (1kHz)
        _param[1] = 0.0f;    // fine
        _param[2] = 0.0f;    // feedback
        updateDerived();
        clear();
    }

    void setSampleRate(float sampleRate)
    {
        _sampleRate = sampleRate;
        updateDerived();
    }

    void clear()
    {
        _phi = 0.0f;
        _prev = 0.0f;
    }

    void setParameter(int index, float value)
    {
        if (index < 0 || index >= 3)
            return;
        _param[index] = value;
        updateDerived();
    }

    float getParameter(int index) const
    {
        if (index < 0 || index >= 3)
            return 0.0f;
        return _param[index];
    }

    int getNumParameters() const { return 3; }

    void processReplacing(const float* in1, const float* in2, float* out1, float* out2, int sampleFrames)
    {
        const float tp = 6.2831853f;
        float p = _phi;
        const float dp = _dPhi;
        const float fb = _fb;
        float fp = _prev;

        for (int i = 0; i < sampleFrames; ++i) {
            const float a = in1[i];
            const float b = in2[i];

            const float g = std::sin(p);
            p = std::fmod(p + dp, tp);

            fp = (fb * fp + a) * g;
            const float fp2 = (fb * fp + b) * g;

            out1[i] = fp;
            out2[i] = fp2;
        }
        _phi = p;
        _prev = fp;
    }

private:
    void updateDerived()
    {
        _dPhi = static_cast<float>(6.2831853 * 100.0 * (_param[1] + (160.0 * _param[0])) / _sampleRate);
        _fb = 0.95f * _param[2];
    }

    float _sampleRate { 44100.0f };
    float _param[3] {};
    float _phi { 0.0f };
    float _dPhi { 0.0f };
    float _fb { 0.0f };
    float _prev { 0.0f };
};

} // namespace mda
