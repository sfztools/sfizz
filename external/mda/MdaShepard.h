// SPDX-License-Identifier: MIT
//
// MDA Shepard DSP processor (Shepard tone generator).
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaShepard.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.

#pragma once

#include <array>
#include <cmath>

namespace mda {

class Shepard {
public:
    static constexpr int kTableSize = 512;

    Shepard()
    {
        _param[0] = 0.20f; // mode
        _param[1] = 0.70f; // rate
        _param[2] = 0.50f; // level

        // Generate wavetables (512 entries, index 511 is the wrap point)
        const double twopi = 6.2831853;
        for (int m = 0; m < 511; ++m) {
            double pos = twopi * m / 511.0;
            double x = 0.0;
            double a = 1.0;
            _buf2[m] = static_cast<float>(std::sin(pos));
            for (int i = 0; i < 8; ++i) {
                x += a * std::sin(std::fmod(pos, twopi));
                a *= 0.5;
                pos *= 2.0;
            }
            _buf1[m] = static_cast<float>(x);
        }
        _buf1[511] = 0.0f;
        _buf2[511] = 0.0f; // wrap end for interpolation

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
        _pos = 0.0f;
        _rate = 1.0f;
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
        float r = _rate;
        const float dr = _drate, o = _out;
        float p = _pos;
        const int x = 511; // table wrap point
        const int m = _mode;

        for (int i = 0; i < sampleFrames; ++i) {
            const float a = in1[i] + in2[i];

            r *= dr;
            if (r > 2.0f) {
                r *= 0.5f;
                p *= 0.5f;
            } else if (r < 1.0f) {
                r *= 2.0f;
                p *= 2.0f;
                if (p > x)
                    p -= x;
            }

            p += r;
            if (p > x)
                p -= x;

            const int i1 = static_cast<int>(p); // interpolate position
            const int i2 = i1 + 1;
            const float di = static_cast<float>(i2) - p;

            float b = di * (_buf1[i1] + (r - 2.0f) * _buf2[i1]);
            b += (1.0f - di) * (_buf1[i2] + (r - 2.0f) * _buf2[i2]);
            b *= o / r;

            if (m > 0) {
                if (m == 2)
                    b += 0.5f * a; // add
                else
                    b *= a; // ring mod
            }

            out1[i] = b;
            out2[i] = b;
        }
        _pos = p;
        _rate = r;
    }

private:
    void updateDerived()
    {
        _mode = static_cast<int>(2.95f * _param[0]);
        _drate = 1.0f + 10.0f * std::pow(_param[1] - 0.5f, 3.0f) / _sampleRate;
        _out = 0.4842f * std::pow(10.0f, 2.0f * _param[2] - 1.0f);
    }

    float _sampleRate { 44100.0f };
    float _param[3] {};
    float _pos { 0.0f }, _rate { 1.0f }, _drate { 1.0f }, _out { 1.0f };
    int _mode { 0 };
    std::array<float, kTableSize> _buf1 {};
    std::array<float, kTableSize> _buf2 {};
};

} // namespace mda
