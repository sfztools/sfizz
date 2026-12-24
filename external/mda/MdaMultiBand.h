// SPDX-License-Identifier: MIT
//
// MDA MultiBand DSP processor (multi-band compressor).
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaMultiBand.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.
//
// Porting note: the original output mix uses the high-band gain (tmp3) for
// the low band as well -- `a = (l * tmp3 * t1) + ...`. This is an apparent
// typo; this port uses the low-band gain (tmp1) for the low band, matching
// the per-band compressor structure.

#pragma once

#include <cmath>

namespace mda {

class MultiBand {
public:
    MultiBand()
    {
        _param[0] = 1.00f;  // listen: L/M/H/out
        _param[1] = 0.103f; // xover1
        _param[2] = 0.878f; // xover2
        _param[3] = 0.54f;  // L drive
        _param[4] = 0.00f;  // M drive
        _param[5] = 0.60f;  // H drive
        _param[6] = 0.45f;  // L trim
        _param[7] = 0.50f;  // M trim
        _param[8] = 0.50f;  // H trim
        _param[9] = 0.22f;  // attack
        _param[10] = 0.602f; // release
        _param[11] = 0.55f; // width
        _param[12] = 0.40f; // MS swap
        updateDerived();
        clear();
    }

    void setSampleRate(float sampleRate) { _sampleRate = sampleRate; }

    void clear()
    {
        _gain1 = _gain2 = _gain3 = 1.0f;
        _fb1 = _fb2 = _fb3 = 0.0f;
    }

    void setParameter(int index, float value)
    {
        if (index < 0 || index >= 13)
            return;
        _param[index] = value;
        updateDerived();
    }

    float getParameter(int index) const
    {
        if (index < 0 || index >= 13)
            return 0.0f;
        return _param[index];
    }

    int getNumParameters() const { return 13; }

    void processReplacing(const float* in1, const float* in2, float* out1, float* out2, int sampleFrames)
    {
        float l = _fb3;
        const float sl = _slev;
        const float f1i = _fi1, f1o = _fo1, f2i = _fi2, f2o = _fo2;
        float b1 = _fb1, b2 = _fb2;
        float g1 = _gain1, g2 = _gain2, g3 = _gain3;
        const float d1 = _driv1, t1 = _trim1, a1 = _att1, r1 = 1.0f - _rel1;
        const float d2 = _driv2, t2 = _trim2, a2 = _att2, r2 = 1.0f - _rel2;
        const float d3 = _driv3, t3 = _trim3, a3 = _att3, r3 = 1.0f - _rel3;
        const int ms = _mswap;

        for (int i = 0; i < sampleFrames; ++i) {
            float a = in1[i];
            float b = in2[i];

            b = ms ? -b : b;

            const float s = (a - b) * sl; // keep stereo component for later
            a += b;
            b2 = (f2i * a) + (f2o * b2); // crossovers
            b1 = (f1i * b2) + (f1o * b1);
            l = (f1i * b1) + (f1o * l);
            const float m = b2 - l;
            const float h = a - b2;

            float tmp1 = (l > 0.0f) ? l : -l; // l
            g1 = (tmp1 > g1) ? g1 + a1 * (tmp1 - g1) : g1 * r1;
            tmp1 = 1.0f / (1.0f + d1 * g1);

            float tmp2 = (m > 0.0f) ? m : -m;
            g2 = (tmp2 > g2) ? g2 + a2 * (tmp2 - g2) : g2 * r2;
            tmp2 = 1.0f / (1.0f + d2 * g2);

            float tmp3 = (h > 0.0f) ? h : -h;
            g3 = (tmp3 > g3) ? g3 + a3 * (tmp3 - g3) : g3 * r3;
            tmp3 = 1.0f / (1.0f + d3 * g3);

            a = (l * tmp1 * t1) + (m * tmp2 * t2) + (h * tmp3 * t3);
            out1[i] = a + s;
            out2[i] = ms ? (s - a) : (a - s);
        }
        _gain1 = (g1 < 1.0e-10f) ? 0.0f : g1;
        _gain2 = (g2 < 1.0e-10f) ? 0.0f : g2;
        _gain3 = (g3 < 1.0e-10f) ? 0.0f : g3;
        if (std::fabs(b1) < 1.0e-10f) {
            _fb1 = 0.0f; _fb2 = 0.0f; _fb3 = 0.0f;
        } else {
            _fb1 = b1; _fb2 = b2; _fb3 = l;
        }
    }

private:
    void updateDerived()
    {
        _gain1 = 1.0f;
        _driv1 = std::pow(10.0f, (2.5f * _param[3]) - 1.0f);
        _trim1 = 0.5f + (4.0f - 2.0f * _param[9]) * (_param[3] * _param[3] * _param[3]);
        _trim1 *= std::pow(10.0f, 2.0f * _param[6] - 1.0f);
        _att1 = std::pow(10.0f, -0.05f - (2.5f * _param[9]));
        _rel1 = std::pow(10.0f, -2.0f - (3.5f * _param[10]));

        _gain2 = 1.0f;
        _driv2 = std::pow(10.0f, (2.5f * _param[4]) - 1.0f);
        _trim2 = 0.5f + (4.0f - 2.0f * _param[9]) * (_param[4] * _param[4] * _param[4]);
        _trim2 *= std::pow(10.0f, 2.0f * _param[7] - 1.0f);
        _att2 = std::pow(10.0f, -0.05f - (2.0f * _param[9]));
        _rel2 = std::pow(10.0f, -2.0f - (3.0f * _param[10]));

        _gain3 = 1.0f;
        _driv3 = std::pow(10.0f, (2.5f * _param[5]) - 1.0f);
        _trim3 = 0.5f + (4.0f - 2.0f * _param[9]) * (_param[5] * _param[5] * _param[5]);
        _trim3 *= std::pow(10.0f, 2.0f * _param[8] - 1.0f);
        _att3 = std::pow(10.0f, -0.05f - (1.5f * _param[9]));
        _rel3 = std::pow(10.0f, -2.0f - (2.5f * _param[10]));

        switch (static_cast<int>(_param[0] * 10.0f)) {
        case 0: _trim2 = 0.0f; _trim3 = 0.0f; _slev = 0.0f; break;
        case 1:
        case 2: _trim1 = 0.0f; _trim3 = 0.0f; _slev = 0.0f; break;
        case 3:
        case 4: _trim1 = 0.0f; _trim2 = 0.0f; _slev = 0.0f; break;
        default: _slev = _param[11]; break;
        }
        _fi1 = std::pow(10.0f, _param[1] - 1.70f);
        _fo1 = 1.0f - _fi1;
        _fi2 = std::pow(10.0f, _param[2] - 1.05f);
        _fo2 = 1.0f - _fi2;
        _mswap = (_param[12] > 0.5f) ? 1 : 0;
    }

    float _sampleRate { 44100.0f };
    float _param[13] {};
    float _gain1 { 1.0f }, _driv1 { 1.0f }, _att1 { 0.0f }, _rel1 { 0.0f }, _trim1 { 1.0f };
    float _gain2 { 1.0f }, _driv2 { 1.0f }, _att2 { 0.0f }, _rel2 { 0.0f }, _trim2 { 1.0f };
    float _gain3 { 1.0f }, _driv3 { 1.0f }, _att3 { 0.0f }, _rel3 { 0.0f }, _trim3 { 1.0f };
    float _fi1 { 0.0f }, _fb1 { 0.0f }, _fo1 { 1.0f }, _fi2 { 0.0f }, _fb2 { 0.0f }, _fo2 { 1.0f }, _fb3 { 0.0f }, _slev { 0.5f };
    int _mswap { 0 };
};

} // namespace mda
