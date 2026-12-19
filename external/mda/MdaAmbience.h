// SPDX-License-Identifier: MIT
//
// MDA Ambience DSP processor (small space ambience reverb).
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaAmbience.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.

#pragma once

#include <array>
#include <cmath>
#include <cstring>

namespace mda {

class Ambience {
public:
    Ambience()
    {
        _param[0] = 0.7f; // size
        _param[1] = 0.7f; // hf
        _param[2] = 0.9f; // mix
        _param[3] = 0.5f; // output
        updateDerived();
        clear();
    }

    void setSampleRate(float sampleRate)
    {
        _sampleRate = sampleRate;
    }

    void clear()
    {
        _buf1.fill(0.0f);
        _buf2.fill(0.0f);
        _buf3.fill(0.0f);
        _buf4.fill(0.0f);
        _fil = 0.0f;
        _pos = 0;
        _rdy = 1;
    }

    void setParameter(int index, float value)
    {
        if (index < 0 || index >= 4)
            return;
        _param[index] = value;
        updateDerived();
    }

    float getParameter(int index) const
    {
        if (index < 0 || index >= 4)
            return 0.0f;
        return _param[index];
    }

    int getNumParameters() const { return 4; }

    void processReplacing(const float* in1, const float* in2, float* out1, float* out2, int sampleFrames)
    {
        float f = _fil;
        const float fb = _fbak, dmp = _damp, y = _dry, w = _wet;
        int p = _pos;

        if (_rdy == 0)
            clear();

        int d1 = (p + static_cast<int>(107 * _size)) & 1023;
        int d2 = (p + static_cast<int>(142 * _size)) & 1023;
        int d3 = (p + static_cast<int>(277 * _size)) & 1023;
        int d4 = (p + static_cast<int>(379 * _size)) & 1023;

        for (int i = 0; i < sampleFrames; ++i) {
            float a = in1[i];
            float b = in2[i];
            float r, t;

            f += dmp * (w * (a + b) - f); // HF damping
            r = f;

            t = _buf1[p];
            r -= fb * t;
            _buf1[d1] = r; // allpass
            r += t;

            t = _buf2[p];
            r -= fb * t;
            _buf2[d2] = r; // allpass
            r += t;

            t = _buf3[p];
            r -= fb * t;
            _buf3[d3] = r; // allpass
            r += t;
            a = y * a + r - f; // left output

            t = _buf4[p];
            r -= fb * t;
            _buf4[d4] = r; // allpass
            r += t;
            b = y * b + r - f; // right output

            ++p &= 1023;
            ++d1 &= 1023;
            ++d2 &= 1023;
            ++d3 &= 1023;
            ++d4 &= 1023;

            out1[i] = a;
            out2[i] = b;
        }
        _fil = f;
        _pos = p;
    }

private:
    void updateDerived()
    {
        _fbak = 0.8f;
        _damp = 0.05f + 0.9f * _param[1];
        const float tmp = std::pow(10.0f, 2.0f * _param[3] - 1.0f);
        _dry = tmp - _param[2] * _param[2] * tmp;
        _wet = 0.8f * _param[2] * tmp;

        const float newSize = 0.025f + 2.665f * _param[0];
        if (_size != newSize)
            _rdy = 0; // need to flush buffer
        _size = newSize;
    }

    float _sampleRate { 44100.0f };
    float _param[4] {};
    std::array<float, 1024> _buf1 {};
    std::array<float, 1024> _buf2 {};
    std::array<float, 1024> _buf3 {};
    std::array<float, 1024> _buf4 {};
    float _fil { 0.0f }, _fbak { 0.8f }, _damp { 0.0f }, _wet { 0.0f }, _dry { 1.0f }, _size { 0.0f };
    int _pos { 0 }, _rdy { 0 };
};

} // namespace mda
