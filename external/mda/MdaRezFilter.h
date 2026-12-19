// SPDX-License-Identifier: MIT
//
// MDA RezFilter DSP processor (resonant filter).
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaRezFilter.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.
//
// The original uses the C library rand() for the sample-and-hold LFO mode;
// this port uses a per-instance xorshift PRNG so instances don't share
// global state.
//
// Stability note: the original allows the filter frequency coefficient to
// reach fmax = 1.3 * maxfreq (up to 1.3). Above ~1.05 the integrator
// topology goes unstable at high resonance, producing inf/NaN. This port
// caps the coefficient at 1.0, which leaves the entire stable operating
// range (fmax <= 0.975 at default settings) bit-identical and only
// prevents the blowup region.

#pragma once

#include <cmath>
#include <cstdint>

namespace mda {

class RezFilter {
public:
    RezFilter()
    {
        _param[0] = 0.33f; // f
        _param[1] = 0.70f; // q
        _param[2] = 0.50f; // a
        _param[3] = 0.85f; // fenv
        _param[4] = 0.00f; // att
        _param[5] = 0.50f; // rel
        _param[6] = 0.70f; // lfo
        _param[7] = 0.40f; // rate
        _param[8] = 0.00f; // trigger
        _param[9] = 0.75f; // max freq
        updateDerived();
        clear();
    }

    // Derived coefficients (LFO/S&H rate) are computed at a fixed 44100 Hz
    // for reference-engine compatibility, so the host sample rate does not
    // reconfigure them.
    void setSampleRate(float) {}

    void clear()
    {
        _buf0 = _buf1 = _buf2 = 0.0f;
        _env = _env2 = _bufl = 0.0f;
        _phi = 0.0f;
        _ttrig = _tatt = 0;
        _rngState = 0x9E3779B9u;
    }

    void setParameter(int index, float value)
    {
        if (index < 0 || index >= 10)
            return;
        _param[index] = value;
        updateDerived();
    }

    float getParameter(int index) const
    {
        if (index < 0 || index >= 10)
            return 0.0f;
        return _param[index];
    }

    int getNumParameters() const { return 10; }

    void processReplacing(const float* in1, const float* in2, float* out1, float* out2, int sampleFrames)
    {
        const float ff = _fff, fe = _fenv, q = _fq, g = _fg;
        float e = _env;
        float b0 = _buf0, b1 = _buf1;
        const float at = _att, re = _rel, fm = _fmax;
        const float fl = _flfo, dph = _dphi;
        float ph = _phi, bl = _bufl;
        const float th = _tthr;
        float e2 = _env2;
        const int lm = _lfomode;
        int ta = _tatt, tt = _ttrig;

        if (th == 0.0f) {
            for (int n = 0; n < sampleFrames; ++n) {
                const float a = in1[n] + in2[n];

                float i = (a > 0.0f) ? a : -a; // envelope
                e = (i > e) ? e + at * (i - e) : e * re;

                if (lm == 0) {
                    bl = fl * std::sin(ph); // lfo
                } else if (ph > 1.0f) {
                    bl = fl * static_cast<float>(nextRand2000() - 1000);
                    ph = 0.0f;
                }
                ph += dph;

                const float f = ff + fe * e + bl; // freq
                if (f < 0.0f) i = 0.0f;
                else i = (f > fm) ? fm : f;

                const float tmp = q + q * (1.0f + i * (1.0f + 1.1f * i));
                b0 += i * (g * a - b0 + tmp * (b0 - b1));
                b1 += i * (b0 - b1);

                out1[n] = b1;
                out2[n] = b1;
            }
        } else {
            for (int n = 0; n < sampleFrames; ++n) {
                const float a = in1[n] + in2[n];

                float i = (a > 0.0f) ? a : -a; // envelope
                e = (i > e) ? i : e * re;
                if (e > th) {
                    if (tt == 0) {
                        ta = 1;
                        if (lm == 1)
                            ph = 2.0f;
                    }
                    tt = 1;
                } else {
                    tt = 0;
                }
                if (ta == 1) {
                    e2 += at * (1.0f - e2);
                    if (e2 > 0.999f)
                        ta = 0;
                } else {
                    e2 *= re;
                }

                if (lm == 0) {
                    bl = fl * std::sin(ph); // lfo
                } else if (ph > 1.0f) {
                    bl = fl * static_cast<float>(nextRand2000() - 1000);
                    ph = 0.0f;
                }
                ph += dph;

                const float f = ff + fe * e + bl; // freq
                if (f < 0.0f) i = 0.0f;
                else i = (f > fm) ? fm : f;

                const float tmp = q + q * (1.0f + i * (1.0f + 1.1f * i));
                b0 += i * (g * a - b0 + tmp * (b0 - b1));
                b1 += i * (b0 - b1);

                out1[n] = b1;
                out2[n] = b1;
            }
        }
        if (std::fabs(b0) < 1.0e-10f) {
            _buf0 = 0.0f; _buf1 = 0.0f; _buf2 = 0.0f;
        } else {
            _buf0 = b0; _buf1 = b1;
        }
        _env = e;
        _env2 = e2;
        _bufl = bl;
        _tatt = ta;
        _ttrig = tt;
        _phi = std::fmod(ph, 6.2831853f);
    }

private:
    int nextRand2000()
    {
        // xorshift32, mapped to [0, 2000) to mimic rand() % 2000
        uint32_t x = _rngState;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        _rngState = x;
        return static_cast<int>(x % 2000u);
    }

    void updateDerived()
    {
        _fff = 1.5f * _param[0] * _param[0] - 0.15f;
        _fq = 0.99f * std::pow(_param[1], 0.3f);
        _fg = 0.5f * std::pow(10.0f, 2.0f * _param[2] - 1.0f);

        _fmax = 0.99f + 0.3f * _param[1];
        if (_fmax > 1.3f * _param[9])
            _fmax = 1.3f * _param[9];
        if (_fmax > 1.0f)
            _fmax = 1.0f; // stability cap: integrator is unstable above ~1.05

        _fenv = 2.0f * (0.5f - _param[3]) * (0.5f - _param[3]);
        _fenv = (_param[3] > 0.5f) ? _fenv : -_fenv;
        _att = std::pow(10.0f, -0.01f - 4.0f * _param[4]);
        _rel = 1.0f - std::pow(10.0f, -2.00f - 4.0f * _param[5]);

        _lfomode = 0;
        _flfo = 2.0f * (_param[6] - 0.5f) * (_param[6] - 0.5f);
        _dphi = 6.2832f * std::pow(10.0f, 3.0f * _param[7] - 1.5f) / kDerivedRate;
        if (_param[6] < 0.5f) { // S&H
            _lfomode = 1;
            _dphi *= 0.15915f;
            _flfo *= 0.001f;
        }

        _tthr = (_param[8] < 0.1f) ? 0.0f : 3.0f * _param[8] * _param[8];
    }

    static constexpr float kDerivedRate = 44100.0f;
    float _param[10] {};
    float _fff { 0.0f }, _fq { 0.0f }, _fg { 0.0f }, _fmax { 1.0f };
    float _env { 0.0f }, _fenv { 0.0f }, _att { 0.0f }, _rel { 1.0f };
    float _flfo { 0.0f }, _phi { 0.0f }, _dphi { 0.0f }, _bufl { 0.0f };
    float _buf0 { 0.0f }, _buf1 { 0.0f }, _buf2 { 0.0f }, _tthr { 0.0f }, _env2 { 0.0f };
    int _lfomode { 0 }, _ttrig { 0 }, _tatt { 0 };
    uint32_t _rngState { 0x9E3779B9u };
};

} // namespace mda
