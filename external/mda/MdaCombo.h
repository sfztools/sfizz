// SPDX-License-Identifier: MIT
//
// MDA Combo DSP processor (amp & speaker simulator).
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaCombo.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.

#pragma once

#include <array>
#include <cmath>

namespace mda {

class Combo {
public:
    Combo()
    {
        _param[0] = 1.00f; // select
        _param[1] = 0.50f; // drive
        _param[2] = 0.50f; // bias
        _param[3] = 0.50f; // output
        _param[4] = 0.40f; // stereo
        _param[5] = 0.00f; // hpf freq
        _param[6] = 0.50f; // hpf reso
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
        _buffe2.fill(0.0f);
        _bufpos = 0;
        _ff1 = _ff2 = _ff3 = _ff4 = _ff5 = 0.0f;
        _ff6 = _ff7 = _ff8 = _ff9 = _ff10 = 0.0f;
        _hh0 = _hh1 = 0.0f;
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
        const float m1 = _mix1, m2 = _mix2, clp = _clip;
        const float o = _lpf, i = 1.0f - _lpf, o2 = _hpf, bi = _bias, drv = _drive;
        float f1 = _ff1, f2 = _ff2, f3 = _ff3, f4 = _ff4, f5 = _ff5;
        float f6 = _ff6, f7 = _ff7, f8 = _ff8, f9 = _ff9, f10 = _ff10;
        const float hf = _hhf, hq = _hhq;
        float h0 = _hh0, h1 = _hh1;
        const int d1 = _del1, d2 = _del2;
        int bp = _bufpos;

        const float trm = _trim * i * i * i * i;

        if (_ster) { // stereo
            for (int n = 0; n < sampleFrames; ++n) {
                const float a = drv * (in1[n] + bi);
                const float a2 = drv * (in2[n] + bi);
                float b, b2;

                if (_mode) {
                    b = (a > 0.0f) ? a : -a;
                    b2 = (a2 > 0.0f) ? a2 : -a2;
                    b = a / (1.0f + b);
                    b2 = a2 / (1.0f + b2);
                } else {
                    b = (a > clp) ? clp : a;
                    b2 = (a2 > clp) ? clp : a2;
                    b = (a < -clp) ? -clp : b;
                    b2 = (a2 < -clp) ? -clp : b2;
                }

                _buffer[bp] = b;
                _buffe2[bp] = b2;
                b += (m1 * _buffer[(bp + d1) % 1000]) + (m2 * _buffer[(bp + d2) % 1000]);
                b2 += (m1 * _buffe2[(bp + d1) % 1000]) + (m2 * _buffe2[(bp + d2) % 1000]);

                f1 = o * f1 + trm * b;
                f6 = o * f6 + trm * b2;
                f2 = o * f2 + f1;
                f7 = o * f7 + f6;
                f3 = o * f3 + f2;
                f8 = o * f8 + f7;
                f4 = o * f4 + f3;
                f9 = o * f9 + f8; // -24dB/oct filter

                f5 = o2 * (f5 - f4) + f4;
                f10 = o2 * (f10 - f9) + f9; // high pass
                b = f4 - f5;
                b2 = f9 - f10;

                bp = (bp == 0) ? 999 : bp - 1;

                out1[n] = b;
                out2[n] = b2;
            }
        } else if (_mode) { // mono soft clip
            for (int n = 0; n < sampleFrames; ++n) {
                float a = drv * (in1[n] + in2[n] + bi);

                h0 += hf * (h1 + a); // resonant highpass (Chamberlin SVF)
                h1 -= hf * (h0 + hq * h1);
                a += h1;

                float b = (a > 0.0f) ? a : -a;
                b = a / (1.0f + b);

                _buffer[bp] = b;
                b += (m1 * _buffer[(bp + d1) % 1000]) + (m2 * _buffer[(bp + d2) % 1000]);

                f1 = o * f1 + trm * b;
                f2 = o * f2 + f1;
                f3 = o * f3 + f2;
                f4 = o * f4 + f3; // -24dB/oct filter

                f5 = o2 * (f5 - f4) + f4; // high pass
                b = f4 - f5;

                bp = (bp == 0) ? 999 : bp - 1;

                out1[n] = b;
                out2[n] = b;
            }
        } else { // mono hard clip
            for (int n = 0; n < sampleFrames; ++n) {
                float a = drv * (in1[n] + in2[n] + bi);

                h0 += hf * (h1 + a); // resonant highpass (Chamberlin SVF)
                h1 -= hf * (h0 + hq * h1);
                a += h1;

                float b = (a > clp) ? clp : a; // distort
                b = (a < -clp) ? -clp : b;

                _buffer[bp] = b;
                b += (m1 * _buffer[(bp + d1) % 1000]) + (m2 * _buffer[(bp + d2) % 1000]);

                f1 = o * f1 + trm * b;
                f2 = o * f2 + f1;
                f3 = o * f3 + f2;
                f4 = o * f4 + f3; // -24dB/oct filter

                f5 = o2 * (f5 - f4) + f4; // high pass
                b = f4 - f5;

                bp = (bp == 0) ? 999 : bp - 1;

                out1[n] = b;
                out2[n] = b;
            }
        }
        _bufpos = bp;
        if (std::fabs(f1) < 1.0e-10f) { _ff1 = 0.0f; _ff2 = 0.0f; _ff3 = 0.0f; _ff4 = 0.0f; _ff5 = 0.0f; }
        else { _ff1 = f1; _ff2 = f2; _ff3 = f3; _ff4 = f4; _ff5 = f5; }
        if (std::fabs(f6) < 1.0e-10f) { _ff6 = 0.0f; _ff7 = 0.0f; _ff8 = 0.0f; _ff9 = 0.0f; _ff10 = 0.0f; }
        else { _ff6 = f6; _ff7 = f7; _ff8 = f8; _ff9 = f9; _ff10 = f10; }
        if (std::fabs(h0) < 1.0e-10f) { _hh0 = 0.0f; _hh1 = 0.0f; }
        else { _hh0 = h0; _hh1 = h1; }
    }

private:
    float filterFreq(float hz) const
    {
        const float r = 0.999f;
        const float j = r * r - 1.0f;
        const float k = 2.0f - 2.0f * r * r * std::cos(0.647f * hz / _sampleRate);
        const float disc = k * k - 4.0f * j * j;
        // Clamp to >= 0: at low hz/sampleRate the discriminant is ~0 and
        // rounding can make it negative, which would otherwise produce NaN.
        return (std::sqrt(disc > 0.0f ? disc : 0.0f) - k) / (2.0f * j);
    }

    void updateDerived()
    {
        _ster = (_param[4] > 0.5f) ? 1 : 0;
        _hpf = filterFreq(25.0f);
        switch (static_cast<int>(_param[0] * 6.9f)) {
        case 0: // DI
            _trim = 0.5f; _lpf = 0.0f;
            _mix1 = 0.0f; _mix2 = 0.0f;
            _del1 = 0; _del2 = 0;
            break;
        case 1: // speaker sim
            _trim = 0.53f; _lpf = filterFreq(2700.0f);
            _mix1 = 0.0f; _mix2 = 0.0f;
            _del1 = 0; _del2 = 0;
            _hpf = filterFreq(382.0f);
            break;
        case 2: // radio
            _trim = 1.10f; _lpf = filterFreq(1685.0f);
            _mix1 = -1.70f; _mix2 = 0.82f;
            _del1 = static_cast<int>(_sampleRate / 6546.0f);
            _del2 = static_cast<int>(_sampleRate / 4315.0f);
            break;
        case 3: // mesa boogie 1"
            _trim = 0.98f; _lpf = filterFreq(1385.0f);
            _mix1 = -0.53f; _mix2 = 0.21f;
            _del1 = static_cast<int>(_sampleRate / 7345.0f);
            _del2 = static_cast<int>(_sampleRate / 1193.0f);
            break;
        case 4: // mesa boogie 8"
            _trim = 0.96f; _lpf = filterFreq(1685.0f);
            _mix1 = -0.85f; _mix2 = 0.41f;
            _del1 = static_cast<int>(_sampleRate / 6546.0f);
            _del2 = static_cast<int>(_sampleRate / 3315.0f);
            break;
        case 5: // Marshall 4x12" celestion
            _trim = 0.59f; _lpf = filterFreq(2795.0f);
            _mix1 = -0.29f; _mix2 = 0.38f;
            _del1 = static_cast<int>(_sampleRate / 982.0f);
            _del2 = static_cast<int>(_sampleRate / 2402.0f);
            _hpf = filterFreq(459.0f);
            break;
        case 6: // scooped-out metal
        default:
            _trim = 0.30f; _lpf = filterFreq(1744.0f);
            _mix1 = -0.96f; _mix2 = 1.6f;
            _del1 = static_cast<int>(_sampleRate / 356.0f);
            _del2 = static_cast<int>(_sampleRate / 1263.0f);
            _hpf = filterFreq(382.0f);
            break;
        }

        _mode = (_param[1] < 0.5f) ? 1 : 0;
        if (_mode) { // soft clipping
            _drive = std::pow(10.0f, 2.0f - 6.0f * _param[1]);
            _trim *= 0.55f + 150.0f * std::pow(_param[1], 4.0f);
        } else { // hard clipping
            _drive = 1.0f;
            _clip = 11.7f - 16.0f * _param[1];
            if (_param[1] > 0.7f) {
                _drive = std::pow(10.0f, 7.0f * _param[1] - 4.9f);
                _clip = 0.5f;
            }
        }
        _bias = 1.2f * _param[2] - 0.6f;
        if (_param[1] > 0.5f)
            _bias /= 1.0f + 3.0f * (_param[1] - 0.5f);
        else
            _bias /= 1.0f + 3.0f * (0.5f - _param[1]);
        _trim *= std::pow(10.0f, 2.0f * _param[3] - 1.0f);
        if (_ster)
            _trim *= 2.0f;

        _hhf = _param[5];
        _hhq = 1.1f - _param[6];
        if (_param[5] > 0.05f)
            _drive = _drive * (1.0f + 0.1f * _drive);
    }

    float _sampleRate { 44100.0f };
    float _param[7] {};
    float _clip { 0.0f }, _drive { 1.0f }, _trim { 1.0f }, _lpf { 0.0f }, _hpf { 0.0f }, _mix1 { 0.0f }, _mix2 { 0.0f };
    float _ff1 { 0.0f }, _ff2 { 0.0f }, _ff3 { 0.0f }, _ff4 { 0.0f }, _ff5 { 0.0f }, _bias { 0.0f };
    float _ff6 { 0.0f }, _ff7 { 0.0f }, _ff8 { 0.0f }, _ff9 { 0.0f }, _ff10 { 0.0f };
    float _hhf { 0.0f }, _hhq { 1.0f }, _hh0 { 0.0f }, _hh1 { 0.0f };
    std::array<float, 1024> _buffer {};
    std::array<float, 1024> _buffe2 {};
    int _bufpos { 0 }, _del1 { 0 }, _del2 { 0 };
    int _mode { 0 }, _ster { 0 };
};

} // namespace mda
