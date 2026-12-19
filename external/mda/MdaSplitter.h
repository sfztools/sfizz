// SPDX-License-Identifier: MIT
//
// MDA Splitter DSP processor (frequency/level splitter).
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaSplitter.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.
//
// The original has 3 programs; SFZ has no effect-program selection opcode,
// so only the default program's parameter values are used.

#pragma once

#include <cmath>

namespace mda {

class Splitter {
public:
    Splitter()
    {
        // Default program ("Frequency/Level Splitter")
        _param[0] = 0.10f; // mode
        _param[1] = 0.50f; // freq
        _param[2] = 0.25f; // freq mode
        _param[3] = 0.50f; // level
        _param[4] = 0.50f; // level mode
        _param[5] = 0.50f; // envelope
        _param[6] = 0.50f; // gain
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
        _env = _buf0 = _buf1 = _buf2 = _buf3 = 0.0f;
    }

    void setParameter(int index, float value)
    {
        if (index < 0 || index >= 7)
            return;
        _param[index] = value;
        updateDerived();
    }

    float getParameter(int index) const
    {
        if (index < 0 || index >= 7)
            return 0.0f;
        return _param[index];
    }

    int getNumParameters() const { return 7; }

    void processReplacing(const float* in1, const float* in2, float* out1, float* out2, int sampleFrames)
    {
        float a0 = _buf0, a1 = _buf1, b0 = _buf2, b1 = _buf3;
        const float f = _freq, fx = _ff;
        float e = _env;
        const float at = _att, re = _rel, l = _level, lx = _ll, px = _pp;
        const float il = _i2l, ir = _i2r, ol = _o2l, or_ = _o2r;

        for (int i = 0; i < sampleFrames; ++i) {
            float a = in1[i];
            float b = in2[i];

            a0 += f * (a - a0 - a1); // frequency split
            a1 += f * a0;
            const float aa = a1 + fx * a;

            b0 += f * (b - b0 - b1);
            b1 += f * b0;
            const float bb = b1 + fx * b;

            float ee = aa + bb;
            if (ee < 0.0f)
                ee = -ee;
            if (ee > l)
                e += at * (px - e); // level split
            e *= re;

            a = il * a + ol * aa * (e + lx);
            b = ir * b + or_ * bb * (e + lx);

            out1[i] = a;
            out2[i] = b;
        }
        _env = e;
        if (std::fabs(e) < 1.0e-10f)
            _env = 0.0f;
        _buf0 = a0; _buf1 = a1; _buf2 = b0; _buf3 = b1;
        if (std::fabs(a0) < 1.0e-10f) { _buf0 = _buf1 = _buf2 = _buf3 = 0.0f; } // catch denormals
    }

private:
    void updateDerived()
    {
        _freq = _param[1];
        const float fdisp = std::pow(10.0f, 2.0f + 2.0f * _freq); // frequency
        _freq = 5.5f * fdisp / _sampleRate;
        if (_freq > 1.0f)
            _freq = 1.0f;

        _ff = -1.0f; // above
        int tmp = static_cast<int>(2.9f * _param[2]); // frequency switching
        if (tmp == 0)
            _ff = 0.0f; // below
        if (tmp == 1)
            _freq = 0.001f; // all

        const float ldisp = 40.0f * _param[3] - 40.0f; // level
        _level = std::pow(10.0f, 0.05f * ldisp + 0.3f);

        _ll = 0.0f; // above
        tmp = static_cast<int>(2.9f * _param[4]); // level switching
        if (tmp == 0)
            _ll = -1.0f; // below
        if (tmp == 1)
            _level = 0.0f; // all

        _pp = -1.0f; // phase correction
        if (_ff == _ll)
            _pp = 1.0f;
        if (_ff == 0.0f && _ll == -1.0f)
            _ll *= -1.0f;

        _att = 0.05f - 0.05f * _param[5];
        _rel = 1.0f - std::exp(-6.0f - 4.0f * _param[5]); // envelope
        if (_att > 0.02f)
            _att = 0.02f;
        if (_rel < 0.9995f)
            _rel = 0.9995f;

        _i2l = _i2r = _o2l = _o2r = std::pow(10.0f, 2.0f * _param[6] - 1.0f); // gain

        _mode = static_cast<int>(3.9f * _param[0]); // output routing
        switch (_mode) {
        case 0: _i2l = 0.0f; _i2r = 0.0f; break;
        case 1: _o2l *= -1.0f; _o2r *= -1.0f; break;
        case 2: _i2l = 0.0f; _o2r *= -1.0f; break;
        default: _o2l *= -1.0f; _i2r = 0.0f; break;
        }
    }

    float _sampleRate { 44100.0f };
    float _param[7] {};
    float _freq { 0.0f }, _buf0 { 0.0f }, _buf1 { 0.0f }, _buf2 { 0.0f }, _buf3 { 0.0f };
    float _level { 1.0f }, _env { 0.0f }, _att { 0.0f }, _rel { 1.0f };
    float _ff { -1.0f }, _ll { 0.0f }, _pp { -1.0f }, _i2l { 1.0f }, _i2r { 1.0f }, _o2l { 1.0f }, _o2r { 1.0f };
    int _mode { 0 };
};

} // namespace mda
