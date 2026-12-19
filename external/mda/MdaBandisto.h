// SPDX-License-Identifier: MIT
//
// MDA Bandisto DSP processor (multi-band distortion).
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaBandisto.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.

#pragma once

#include <cmath>

namespace mda {

class Bandisto {
public:
    Bandisto()
    {
        _param[0] = 1.00f; // listen: L/M/H/out
        _param[1] = 0.40f; // xover1
        _param[2] = 0.50f; // xover2
        _param[3] = 0.50f; // L drive
        _param[4] = 0.50f; // M drive
        _param[5] = 0.50f; // H drive
        _param[6] = 0.50f; // L trim
        _param[7] = 0.50f; // M trim
        _param[8] = 0.50f; // H trim
        _param[9] = 0.4f;  // transistor/valve
        updateDerived();
        clear();
    }

    void setSampleRate(float sampleRate)
    {
        _sampleRate = sampleRate;
    }

    void clear()
    {
        _fb1 = _fb2 = _fb3 = 0.0f;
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
        float l = _fb3;
        const float sl = _slev;
        const float f1i = _fi1, f1o = _fo1, f2i = _fi2, f2o = _fo2;
        float b1 = _fb1, b2 = _fb2;
        const float d1 = _driv1, t1 = _trim1;
        const float d2 = _driv2, t2 = _trim2;
        const float d3 = _driv3, t3 = _trim3;
        const int v = _valve;

        for (int i = 0; i < sampleFrames; ++i) {
            float a = in1[i];
            const float b = in2[i];

            const float s = (a - b) * sl; // keep stereo component for later
            a += b + 0.00002f; // dope filter at low level
            b2 = (f2i * a) + (f2o * b2); // crossovers
            b1 = (f1i * b2) + (f1o * b1);
            l = (f1i * b1) + (f1o * l);
            const float m = b2 - l;
            const float h = a - b2;

            float g = (l > 0.0f) ? l : -l;
            g = 1.0f / (1.0f + d1 * g); // distort
            float g1 = g;

            g = (m > 0.0f) ? m : -m;
            g = 1.0f / (1.0f + d2 * g);
            float g2 = g;

            g = (h > 0.0f) ? h : -h;
            g = 1.0f / (1.0f + d3 * g);
            float g3 = g;

            if (v) {
                if (l > 0.0f) g1 = 1.0f;
                if (m > 0.0f) g2 = 1.0f;
                if (h > 0.0f) g3 = 1.0f;
            }

            a = (l * g1 * t1) + (m * g2 * t2) + (h * g3 * t3);
            out1[i] = a + s;
            out2[i] = a - s;
        }
        _fb1 = b1;
        _fb2 = b2;
        _fb3 = l;
    }

private:
    void updateDerived()
    {
        _driv1 = std::pow(10.0f, (6.0f * _param[3] * _param[3]) - 1.0f);
        _driv2 = std::pow(10.0f, (6.0f * _param[4] * _param[4]) - 1.0f);
        _driv3 = std::pow(10.0f, (6.0f * _param[5] * _param[5]) - 1.0f);

        _valve = static_cast<int>(1.99f * _param[9]);
        if (_valve) {
            _trim1 = 0.5f;
            _trim2 = 0.5f;
            _trim3 = 0.5f;
        } else {
            _trim1 = 0.3f * std::pow(10.0f, 4.0f * std::pow(_param[3], 3.0f));
            _trim2 = 0.3f * std::pow(10.0f, 4.0f * std::pow(_param[4], 3.0f));
            _trim3 = 0.3f * std::pow(10.0f, 4.0f * std::pow(_param[5], 3.0f));
        }
        _trim1 *= std::pow(10.0f, 2.0f * _param[6] - 1.0f);
        _trim2 *= std::pow(10.0f, 2.0f * _param[7] - 1.0f);
        _trim3 *= std::pow(10.0f, 2.0f * _param[8] - 1.0f);

        switch (static_cast<int>(_param[0] * 5.0f)) {
        case 0: _trim2 = 0.0f; _trim3 = 0.0f; _slev = 0.0f; break;
        case 1: _trim1 = 0.0f; _trim3 = 0.0f; _slev = 0.0f; break;
        case 2: _trim1 = 0.0f; _trim2 = 0.0f; _slev = 0.0f; break;
        default: _slev = 0.5f; break;
        }
        _fi1 = std::pow(10.0f, _param[1] - 1.70f);
        _fo1 = 1.0f - _fi1;
        _fi2 = std::pow(10.0f, _param[2] - 1.05f);
        _fo2 = 1.0f - _fi2;
    }

    float _sampleRate { 44100.0f };
    float _param[10] {};
    float _driv1 { 1.0f }, _trim1 { 0.5f };
    float _driv2 { 1.0f }, _trim2 { 0.5f };
    float _driv3 { 1.0f }, _trim3 { 0.5f };
    float _fi1 { 0.0f }, _fb1 { 0.0f }, _fo1 { 1.0f };
    float _fi2 { 0.0f }, _fb2 { 0.0f }, _fo2 { 1.0f }, _fb3 { 0.0f }, _slev { 0.5f };
    int _valve { 0 };
};

} // namespace mda
