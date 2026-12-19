// SPDX-License-Identifier: MIT
//
// MDA ThruZero DSP processor (thru-zero flanger).
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaThruZero.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.
//
// The original has 4 programs; SFZ has no effect-program selection opcode,
// so only the default program's parameter values are used.

#pragma once

#include <array>
#include <cmath>

namespace mda {

class ThruZero {
public:
    static constexpr int kBufMax = 2048;

    ThruZero()
    {
        // Default program ("Thru-Zero Flanger")
        _param[0] = 0.30f; // rate
        _param[1] = 0.43f; // depth
        _param[2] = 0.47f; // mix
        _param[3] = 0.30f; // feedback
        _param[4] = 1.00f; // minimum delay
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
        _buffer.fill(0.0f);
        _buffer2.fill(0.0f);
        _bufpos = 0;
        _phi = _fb1 = _fb2 = _deps = 0.0f;
    }

    void setParameter(int index, float value)
    {
        if (index < 0 || index >= 5)
            return;
        _param[index] = value;
        updateDerived();
    }

    float getParameter(int index) const
    {
        if (index < 0 || index >= 5)
            return 0.0f;
        return _param[index];
    }

    int getNumParameters() const { return 5; }

    void processReplacing(const float* in1, const float* in2, float* out1, float* out2, int sampleFrames)
    {
        const float f = _fb;
        float f1 = _fb1, f2 = _fb2, ph = _phi;
        const float ra = _rat, de = _dep, we = _wet, dr = _dry, dm = _dem;
        int bp = _bufpos;

        for (int i = 0; i < sampleFrames; ++i) {
            float a = in1[i];
            float b = in2[i];

            ph += ra;
            if (ph > 1.0f)
                ph -= 2.0f;

            bp--;
            bp &= 0x7FF;
            _buffer[bp] = a + f * f1;
            _buffer2[bp] = b + f * f2;

            const float dpt = dm + de * (1.0f - ph * ph); // delay mod shape
            float tmpf = dpt;
            int tmp = static_cast<int>(tmpf);
            tmpf -= tmp;
            tmp = (tmp + bp) & 0x7FF;
            const int tmpi = (tmp + 1) & 0x7FF;

            f1 = _buffer[tmp];
            f2 = _buffer2[tmp];
            f1 = tmpf * (_buffer[tmpi] - f1) + f1; // linear interpolation
            f2 = tmpf * (_buffer2[tmpi] - f2) + f2;

            a = a * dr - f1 * we;
            b = b * dr - f2 * we;

            out1[i] = a;
            out2[i] = b;
        }
        if (std::fabs(f1) > 1.0e-10f) {
            _fb1 = f1;
            _fb2 = f2;
        } else {
            _fb1 = _fb2 = 0.0f; // catch denormals
        }
        _phi = ph;
        _bufpos = bp;
    }

private:
    void updateDerived()
    {
        _rat = static_cast<float>(std::pow(10.0f, 3.0f * _param[0] - 2.0f) * 2.0f / _sampleRate);
        _dep = 2000.0f * _param[1] * _param[1];
        _dem = _dep - _dep * _param[4];
        _dep -= _dem;

        _wet = _param[2];
        _dry = 1.0f - _wet;
        if (_param[0] < 0.01f) {
            _rat = 0.0f;
            _phi = 0.0f;
        }
        _fb = 1.9f * _param[3] - 0.95f;
    }

    float _sampleRate { 44100.0f };
    float _param[5] {};
    float _rat { 0.0f }, _dep { 0.0f }, _wet { 0.0f }, _dry { 1.0f }, _fb { 0.0f }, _dem { 0.0f };
    float _phi { 0.0f }, _fb1 { 0.0f }, _fb2 { 0.0f }, _deps { 0.0f };
    std::array<float, kBufMax> _buffer {};
    std::array<float, kBufMax> _buffer2 {};
    int _bufpos { 0 };
};

} // namespace mda
