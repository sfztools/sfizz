// SPDX-License-Identifier: MIT
//
// MDA DeEss DSP processor (de-esser).
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaDeEss.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.

#pragma once

#include <cmath>

namespace mda {

class DeEss {
public:
    DeEss()
    {
        _param[0] = 0.15f; // thresh
        _param[1] = 0.60f; // f
        _param[2] = 0.50f; // drive
        updateDerived();
        clear();
    }

    void setSampleRate(float sampleRate) { _sampleRate = sampleRate; }

    void clear()
    {
        _env = 0.0f;
        _fbuf1 = _fbuf2 = 0.0f;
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
        float f1 = _fbuf1, f2 = _fbuf2;
        const float fi = _fil, fo = 1.0f - _fil;
        const float at = _att, re = _rel;
        float en = _env;
        const float th = _thr, gg = _gai;

        for (int i = 0; i < sampleFrames; ++i) {
            const float a = in1[i];
            const float b = in2[i];

            float tmp = 0.5f * (a + b); // 2nd order crossover
            f1 = fo * f1 + fi * tmp;
            tmp -= f1;
            f2 = fo * f2 + fi * tmp;
            tmp = gg * (tmp - f2); // extra HF gain

            en = (tmp > en) ? en + at * (tmp - en) : en * re; // envelope
            float g;
            if (en > th)
                g = f1 + f2 + tmp * (th / en); // limit
            else
                g = f1 + f2 + tmp;

            out1[i] = g;
            out2[i] = g;
        }
        _fbuf1 = f1;
        _fbuf2 = f2;
        _env = en;
    }

private:
    void updateDerived()
    {
        _thr = std::pow(10.0f, 3.0f * _param[0] - 3.0f);
        _att = 0.01f;
        _rel = 0.992f;
        _fil = 0.05f + 0.94f * _param[1] * _param[1];
        _gai = std::pow(10.0f, 2.0f * _param[2] - 1.0f);
    }

    float _sampleRate { 44100.0f };
    float _param[3] {};
    float _fbuf1 { 0.0f }, _fbuf2 { 0.0f }, _gai { 1.0f };
    float _thr { 0.0f }, _att { 0.01f }, _rel { 0.992f }, _env { 0.0f }, _fil { 0.5f };
};

} // namespace mda
