// SPDX-License-Identifier: MIT
//
// MDA Tracker DSP processor (pitch tracker).
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaTracker.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.

#pragma once

#include <cmath>

namespace mda {

class Tracker {
public:
    Tracker()
    {
        _param[0] = 0.00f; // mode
        _param[1] = 1.00f; // dynamics
        _param[2] = 1.00f; // mix
        _param[3] = 0.97f; // tracking
        _param[4] = 0.50f; // transpose
        _param[5] = 0.80f; // maximum Hz
        _param[6] = 0.50f; // trigger dB
        _param[7] = 0.50f; // output
        _dphi = 100.0f / _sampleRate; // initial pitch
        _min = static_cast<int>(_sampleRate / 30.0f); // lower limit
        _res1 = std::cos(0.01f);
        _res2 = std::sin(0.01f);
        updateDerived();
        clear();
    }

    void setSampleRate(float sampleRate)
    {
        _sampleRate = sampleRate;
        _min = static_cast<int>(_sampleRate / 30.0f);
        updateDerived();
    }

    void clear()
    {
        _phi = 0.0f;
        _buf1 = _buf2 = _buf3 = _buf4 = 0.0f;
        _dn = 0.0f;
        _bold = 0.0f;
        _env = 0.0f;
        _saw = 0.0f;
        _dsaw = 0.0f;
        _num = 0;
        _sig = 0;
    }

    void setParameter(int index, float value)
    {
        if (index < 0 || index >= 8)
            return;
        _param[index] = value;
        updateDerived();
    }

    float getParameter(int index) const
    {
        if (index < 0 || index >= 8)
            return 0.0f;
        return _param[index];
    }

    int getNumParameters() const { return 8; }

    void processReplacing(const float* in1, const float* in2, float* out1, float* out2, int sampleFrames)
    {
        const float t = _thr;
        float p = _phi, dp = _dphi;
        const float ddp = _ddphi;
        const float o = _fo, i = _fi;
        float b1 = _buf1, b2 = _buf2;
        const float twopi = 6.2831853f;
        const float we = _wet, dr = _dry;
        float bo = _bold;
        float r1 = _res1, r2 = _res2;
        float b3 = _buf3, b4 = _buf4;
        float sw = _saw, dsw = _dsaw;
        const float dy = _dyn;
        float e = _env;
        const float re = _rel;
        const int m = _max, mn = _min, mo = _mode;
        int n = _num, s = _sig;
        float dn = _dn;

        for (int idx = 0; idx < sampleFrames; ++idx) {
            const float a = in1[idx];
            const float b = in2[idx];
            float x = a;

            float tmp = (x > 0.0f) ? x : -x; // dynamics envelope
            e = (tmp > e) ? 0.5f * (tmp + e) : e * re;

            b1 = o * b1 + i * x;
            b2 = o * b2 + b1; // low-pass filter

            if (b2 > t) { // if > thresh
                if (s < 1) { // and was < thresh
                    if (n < mn) { // not long ago
                        const float tmp2 = b2 / (b2 - bo); // update period
                        tmp = _trans * twopi / (n + dn - tmp2);
                        dp = dp + ddp * (tmp - dp);
                        dn = tmp2;
                        dsw = 0.3183098f * dp;
                        if (mo == 4) {
                            r1 = std::cos(4.0f * dp); // resonator
                            r2 = std::sin(4.0f * dp);
                        }
                    }
                    n = 0; // restart period measurement
                }
                s = 1;
            } else {
                if (n > m)
                    s = 0; // now < thresh
            }
            n++;
            bo = b2;

            p = std::fmod(p + dp, twopi);
            switch (mo) {
            case 0: x = std::sin(p); break; // sine
            case 1: x = (std::sin(p) > 0.0f) ? 0.5f : -0.5f; break; // square
            case 2: sw = std::fmod(sw + dsw, 2.0f); x = sw - 1.0f; break; // saw
            case 3: x *= std::sin(p); break; // ring
            case 4: // filt
                x += (b3 * r1) - (b4 * r2);
                b4 = 0.996f * ((b3 * r2) + (b4 * r1));
                b3 = 0.996f * x;
                break;
            default: break;
            }
            x *= (we + dy * e);
            out1[idx] = a;
            out2[idx] = dr * b + x;
        }
        if (std::fabs(b1) < 1.0e-10f) {
            _buf1 = 0.0f; _buf2 = 0.0f; _buf3 = 0.0f; _buf4 = 0.0f;
        } else {
            _buf1 = b1; _buf2 = b2; _buf3 = b3; _buf4 = b4;
        }
        _phi = p;
        _dphi = dp;
        _sig = s;
        _bold = bo;
        _num = (n > 100000) ? 100000 : n;
        _dn = dn;
        _env = e;
        _saw = sw;
        _dsaw = dsw;
        _res1 = r1;
        _res2 = r2;
    }

private:
    float filterFreq(float hz) const
    {
        const float r = 0.999f;
        const float j = r * r - 1.0f;
        const float k = 2.0f - 2.0f * r * r * std::cos(0.647f * hz / _sampleRate);
        return (std::sqrt(k * k - 4.0f * j * j) - k) / (2.0f * j);
    }

    void updateDerived()
    {
        _mode = static_cast<int>(_param[0] * 4.9f);
        _fo = filterFreq(50.0f);
        _fi = (1.0f - _fo) * (1.0f - _fo);
        _ddphi = _param[3] * _param[3];
        _thr = std::pow(10.0f, 3.0f * _param[6] - 3.8f);
        _max = static_cast<int>(_sampleRate / std::pow(10.0f, 1.6f + 2.2f * _param[5]));
        _trans = std::pow(1.0594631f, static_cast<int>(72.0f * _param[4] - 36.0f));
        _wet = std::pow(10.0f, 2.0f * _param[7] - 1.0f);
        if (_mode < 4) {
            _dyn = _wet * 0.6f * _param[2] * _param[1];
            _dry = _wet * std::sqrt(1.0f - _param[2]);
            _wet = _wet * 0.3f * _param[2] * (1.0f - _param[1]);
        } else {
            _dry = _wet * (1.0f - _param[2]);
            _wet *= (0.02f * _param[2] - 0.004f);
            _dyn = 0.0f;
        }
        _rel = std::pow(10.0f, -10.0f / _sampleRate);
    }

    float _sampleRate { 44100.0f };
    float _param[8] {};
    float _fi { 1.0f }, _fo { 0.0f }, _thr { 0.0f }, _phi { 0.0f }, _dphi { 0.0f }, _ddphi { 0.0f }, _trans { 1.0f };
    float _buf1 { 0.0f }, _buf2 { 0.0f }, _dn { 0.0f }, _bold { 0.0f }, _wet { 1.0f }, _dry { 0.0f };
    float _dyn { 0.0f }, _env { 0.0f }, _rel { 1.0f }, _saw { 0.0f }, _dsaw { 0.0f };
    float _res1 { 1.0f }, _res2 { 0.0f }, _buf3 { 0.0f }, _buf4 { 0.0f };
    int _max { 100 }, _min { 100 }, _num { 0 }, _sig { 0 }, _mode { 0 };
};

} // namespace mda
