// SPDX-License-Identifier: MIT
//
// MDA Overdrive DSP processor.
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaOverdrive.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.

#pragma once

#include <cmath>

namespace mda {

class Overdrive {
public:
    Overdrive()
    {
        clear();
        setParameter(0, 0.0f);  // drive
        setParameter(1, 0.0f);  // muffle (tone)
        setParameter(2, 0.5f);  // output
    }

    void setSampleRate(float sampleRate)
    {
        _sampleRate = sampleRate;
    }

    void clear()
    {
        _filt1 = 0.0f;
        _filt2 = 0.0f;
    }

    void setParameter(int index, float value)
    {
        switch (index) {
        case 0: _param1 = value; break;
        case 1: _param2 = value; break;
        case 2: _param3 = value; break;
        default: return;
        }
        _filt = std::pow(10.0f, -1.6f * _param2);
        _gain = std::pow(10.0f, 2.0f * _param3 - 1.0f);
    }

    float getParameter(int index) const
    {
        switch (index) {
        case 0: return _param1;
        case 1: return _param2;
        case 2: return _param3;
        default: return 0.0f;
        }
    }

    int getNumParameters() const { return 3; }

    void processReplacing(const float* in1, const float* in2, float* out1, float* out2, int sampleFrames)
    {
        const float i = _param1;
        const float g = _gain;
        const float f = _filt;
        float fa = _filt1;
        float fb = _filt2;

        for (int s = 0; s < sampleFrames; ++s) {
            const float a = in1[s];
            const float b = in2[s];

            const float aa = (a > 0.0f) ? std::sqrt(a) : -std::sqrt(-a);
            const float bb = (b > 0.0f) ? std::sqrt(b) : -std::sqrt(-b);

            fa = fa + f * (i * (aa - a) + a - fa);
            fb = fb + f * (i * (bb - b) + b - fb);

            out1[s] = fa * g;
            out2[s] = fb * g;
        }
        _filt1 = (std::fabs(fa) > 1.0e-10f) ? fa : 0.0f;
        _filt2 = (std::fabs(fb) > 1.0e-10f) ? fb : 0.0f;
    }

private:
    float _sampleRate { 44100.0f };
    float _param1 { 0.0f };  // drive
    float _param2 { 0.0f };  // muffle
    float _param3 { 0.5f };  // output
    float _filt1 { 0.0f };
    float _filt2 { 0.0f };
    float _filt { 1.0f };
    float _gain { 1.0f };
};

} // namespace mda
