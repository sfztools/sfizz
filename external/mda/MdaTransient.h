// SPDX-License-Identifier: MIT
//
// MDA Transient DSP processor (transient shaper).
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaTransient.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.

#pragma once

#include <cmath>

namespace mda {

class Transient {
public:
    Transient()
    {
        _param[0] = 0.50f; // attack
        _param[1] = 0.50f; // release
        _param[2] = 0.50f; // output
        _param[3] = 0.49f; // filter
        _param[4] = 0.35f; // att-rel
        _param[5] = 0.35f; // rel-att
        updateDerived();
        clear();
    }

    void setSampleRate(float sampleRate) { _sampleRate = sampleRate; }

    void clear()
    {
        _env1 = _env2 = _env3 = _env4 = 0.0f;
        _fbuf1 = _fbuf2 = 0.0f;
    }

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
        float e1 = _env1, e2 = _env2, e3 = _env3, e4 = _env4;
        const float y = _dry;
        const float a1 = _att1, a2 = _att2, r12 = _rel12, a34 = _att34, r3 = _rel3, r4 = _rel4;
        const float fi = _fili, fo = _filo, fx = _filx;
        float fb1 = _fbuf1, fb2 = _fbuf2;

        for (int i = 0; i < sampleFrames; ++i) {
            const float a = in1[i];
            const float b = in2[i];

            fb1 = fo * fb1 + fi * a;
            fb2 = fo * fb2 + fi * b;
            const float e = fb1 + fx * a;
            const float f = fb2 + fx * b;

            float ii = a + b;
            ii = (ii > 0.0f) ? ii : -ii;
            e1 = (ii > e1) ? e1 + a1 * (ii - e1) : e1 * r12;
            e2 = (ii > e2) ? e2 + a2 * (ii - e2) : e2 * r12;
            e3 = (ii > e3) ? e3 + a34 * (ii - e3) : e3 * r3;
            e4 = (ii > e4) ? e4 + a34 * (ii - e4) : e4 * r4;
            const float g = e1 - e2 + e3 - e4;

            out1[i] = y * (a + e * g);
            out2[i] = y * (b + f * g);
        }
        if (e1 < 1.0e-10f) {
            _env1 = 0.0f; _env2 = 0.0f; _env3 = 0.0f; _env4 = 0.0f; _fbuf1 = 0.0f; _fbuf2 = 0.0f;
        } else {
            _env1 = e1; _env2 = e2; _env3 = e3; _env4 = e4; _fbuf1 = fb1; _fbuf2 = fb2;
        }
    }

private:
    void updateDerived()
    {
        _dry = std::pow(10.0f, (2.0f * _param[2]) - 1.0f);
        if (_param[3] > 0.50f) {
            _fili = 0.8f - 1.6f * _param[3];
            _filo = 1.0f + _fili;
            _filx = 1.0f;
        } else {
            _fili = 0.1f + 1.8f * _param[3];
            _filo = 1.0f - _fili;
            _filx = 0.0f;
        }

        if (_param[0] > 0.5f) {
            _att1 = std::pow(10.0f, -1.5f);
            _att2 = std::pow(10.0f, 1.0f - 5.0f * _param[0]);
        } else {
            _att1 = std::pow(10.0f, -4.0f + 5.0f * _param[0]);
            _att2 = std::pow(10.0f, -1.5f);
        }
        _rel12 = 1.0f - std::pow(10.0f, -2.0f - 4.0f * _param[4]);

        if (_param[1] > 0.5f) {
            _rel3 = 1.0f - std::pow(10.0f, -4.5f);
            _rel4 = 1.0f - std::pow(10.0f, -5.85f + 2.7f * _param[1]);
        } else {
            _rel3 = 1.0f - std::pow(10.0f, -3.15f - 2.7f * _param[1]);
            _rel4 = 1.0f - std::pow(10.0f, -4.5f);
        }
        _att34 = std::pow(10.0f, -4.0f * _param[5]);
    }

    float _sampleRate { 44100.0f };
    float _param[6] {};
    float _dry { 1.0f }, _att1 { 0.0f }, _att2 { 0.0f }, _rel12 { 1.0f }, _att34 { 0.0f }, _rel3 { 1.0f }, _rel4 { 1.0f };
    float _env1 { 0.0f }, _env2 { 0.0f }, _env3 { 0.0f }, _env4 { 0.0f };
    float _fili { 0.0f }, _filo { 1.0f }, _filx { 0.0f }, _fbuf1 { 0.0f }, _fbuf2 { 0.0f };
};

} // namespace mda
