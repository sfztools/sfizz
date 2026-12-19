// SPDX-License-Identifier: MIT
//
// MDA Delay DSP processor.
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaDelay.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.

#pragma once

#include <cmath>
#include <vector>

namespace mda {

class Delay {
public:
    static constexpr int kSize = 32766; // max delay time at max sample rate

    Delay()
        : _buffer(kSize + 2, 0.0f)
    {
        _param[0] = 0.50f; // left delay
        _param[1] = 0.27f; // right ratio
        _param[2] = 0.70f; // feedback
        _param[3] = 0.50f; // tone
        _param[4] = 0.33f; // wet mix
        _param[5] = 0.50f; // output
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
        std::fill(_buffer.begin(), _buffer.end(), 0.0f);
        _ipos = 0;
        _fil0 = 0.0f;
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
        const float w = _wet, y = _dry, fb = _fbk;
        const float lx = _lmix, hx = _hmix, f = _fil;
        float f0 = _fil0;
        int i = _ipos;
        const int s = kSize;

        int l = (i + _ldel) % (s + 1);
        int r = (i + _rdel) % (s + 1);

        for (int n = 0; n < sampleFrames; ++n) {
            const float a = in1[n];
            const float b = in2[n];

            const float ol = _buffer[l]; // delay outputs
            const float or_ = _buffer[r];

            const float tmp = w * (a + b) + fb * (ol + or_); // mix input & feedback
            f0 = f * (f0 - tmp) + tmp; // low-pass filter
            _buffer[i] = lx * f0 + hx * tmp; // delay input

            i--; if (i < 0) i = s;
            l--; if (l < 0) l = s;
            r--; if (r < 0) r = s;

            out1[n] = y * a + ol; // mix wet & dry
            out2[n] = y * b + or_;
        }
        _ipos = i;
        _fil0 = (std::fabs(f0) < 1.0e-10f) ? 0.0f : f0; // trap denormals
    }

private:
    void updateDerived()
    {
        _ldel = static_cast<int>(kSize * _param[0] * _param[0]);
        if (_ldel < 4)
            _ldel = 4;

        float tmp;
        switch (static_cast<int>(_param[1] * 17.9f)) { // fixed left/right ratios
        case 17: tmp = 0.5000f; break;
        case 16: tmp = 0.6667f; break;
        case 15: tmp = 0.7500f; break;
        case 14: tmp = 0.8333f; break;
        case 13: tmp = 1.0000f; break;
        case 12: tmp = 1.2000f; break;
        case 11: tmp = 1.3333f; break;
        case 10: tmp = 1.5000f; break;
        case 9: tmp = 2.0000f; break;
        default: tmp = 4.0f * _param[1]; break; // variable ratio
        }
        _rdel = static_cast<int>(kSize * _param[0] * _param[0] * tmp);
        if (_rdel > kSize)
            _rdel = kSize;
        if (_rdel < 4)
            _rdel = 4;

        float fil = _param[3];
        if (_param[3] > 0.5f) { // simultaneously change crossover frequency & high/low mix
            fil = 0.5f * fil - 0.25f;
            _lmix = -2.0f * fil;
            _hmix = 1.0f;
        } else {
            _hmix = 2.0f * fil;
            _lmix = 1.0f - _hmix;
        }
        _fil = std::exp(-6.2831853f * std::pow(10.0f, 2.2f + 4.5f * fil) / _sampleRate);

        _fbk = 0.495f * _param[2];
        _wet = 1.0f - _param[4];
        _wet = _param[5] * (1.0f - _wet * _wet); // -3dB at 50% mix
        _dry = _param[5] * 2.0f * (1.0f - _param[4] * _param[4]);
    }

    float _sampleRate { 44100.0f };
    float _param[6] {};
    std::vector<float> _buffer;
    int _ipos { 0 }, _ldel { 4 }, _rdel { 4 };
    float _wet { 0.0f }, _dry { 1.0f }, _fbk { 0.0f };
    float _lmix { 1.0f }, _hmix { 0.0f }, _fil { 0.0f }, _fil0 { 0.0f };
};

} // namespace mda
