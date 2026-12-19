// SPDX-License-Identifier: MIT
//
// MDA Detune DSP processor.
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaDetune.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.

#pragma once

#include <cmath>
#include <cstring>

namespace mda {

class Detune {
public:
    static constexpr int kBufMax = 4096;
    static constexpr int kNumParams = 4;

    Detune()
    {
        setSampleRate(44100.0f);
        // Reference engine's unset-SFZ parameter target (confirmed by render
        // comparison), not a universal MDA default: the published MDA programs
        // use 0.20/0.90, 0.20/0.90, and 0.80/0.70 (none uses 0.40/0.40), so
        // this reflects how the reference initializes an unset effect.
        _param[0] = 0.40f; // fine (detune amount)
        _param[1] = 0.40f; // mix
        _param[2] = 0.50f; // output
        _param[3] = 0.50f; // chunk size (latency)
        updateDerived();
        clear();
    }

    void setSampleRate(float sampleRate)
    {
        _sampleRate = sampleRate;
        _bufres = 1000.0f * static_cast<float>(_buflen) / _sampleRate;
    }

    void clear()
    {
        std::memset(_buf, 0, sizeof(_buf));
        std::memset(_win, 0, sizeof(_win));
        _pos0 = 0;
        _pos1 = 0.0f;
        _pos2 = 0.0f;
        recalculateWindow();
    }

    void setParameter(int index, float value)
    {
        if (index < 0 || index >= kNumParams)
            return;
        _param[index] = value;

        switch (index) {
        case 0:
            _semi = 3.0f * _param[0] * _param[0] * _param[0];
            _dpos2 = std::pow(1.0594631f, _semi);
            _dpos1 = 1.0f / _dpos2;
            break;
        case 1:
        case 2:
            _wet = std::pow(10.0f, 2.0f * _param[2] - 1.0f);
            _dry = _wet - _wet * _param[1] * _param[1];
            _wet = (_wet + _wet - _wet * _param[1]) * _param[1];
            break;
        case 3: {
            const int tmp = 1 << (8 + static_cast<int>(4.9f * _param[3]));
            if (tmp != _buflen) {
                _buflen = tmp;
                if (_buflen > kBufMax)
                    _buflen = kBufMax;
                _bufres = 1000.0f * static_cast<float>(_buflen) / _sampleRate;
                recalculateWindow();
            }
            break;
        }
        default:
            break;
        }
    }

    float getParameter(int index) const
    {
        if (index < 0 || index >= kNumParams)
            return 0.0f;
        return _param[index];
    }

    int getNumParameters() const { return kNumParams; }

    int getLatency() const { return _buflen >> 1; }

    void processReplacing(const float* in1, const float* in2, float* out1, float* out2, int sampleFrames)
    {
        float a, b;
        float x, w = _wet, y = _dry, p1 = _pos1, p1f, d1 = _dpos1;
        float p2 = _pos2, d2 = _dpos2;
        int p0 = _pos0, p1i, p2i;
        const int l = _buflen - 1, lh = _buflen >> 1;
        const float lf = static_cast<float>(_buflen);

        for (int s = 0; s < sampleFrames; ++s) {
            a = in1[s];
            b = in2[s];

            float c = y * a;
            float d = y * b;

            --p0 &= l;
            _buf[p0] = w * (a + b);

            p1 -= d1;
            if (p1 < 0.0f) p1 += lf;
            p1i = static_cast<int>(p1);
            p1f = p1 - static_cast<float>(p1i);
            a = _buf[p1i];
            ++p1i &= l;
            a += p1f * (_buf[p1i] - a);

            p2i = (p1i + lh) & l;
            b = _buf[p2i];
            ++p2i &= l;
            b += p1f * (_buf[p2i] - b);

            p2i = (p1i - p0) & l;
            x = _win[p2i];
            c += b + x * (a - b);

            p2 -= d2;
            if (p2 < 0.0f) p2 += lf;
            p1i = static_cast<int>(p2);
            p1f = p2 - static_cast<float>(p1i);
            a = _buf[p1i];
            ++p1i &= l;
            a += p1f * (_buf[p1i] - a);

            p2i = (p1i + lh) & l;
            b = _buf[p2i];
            ++p2i &= l;
            b += p1f * (_buf[p2i] - b);

            p2i = (p1i - p0) & l;
            x = _win[p2i];
            d += b + x * (a - b);

            out1[s] = c;
            out2[s] = d;
        }
        _pos0 = p0;
        _pos1 = p1;
        _pos2 = p2;
    }

private:
    void updateDerived()
    {
        _semi = 3.0f * _param[0] * _param[0] * _param[0];
        _dpos2 = std::pow(1.0594631f, _semi);
        _dpos1 = 1.0f / _dpos2;
        _wet = std::pow(10.0f, 2.0f * _param[2] - 1.0f);
        _dry = _wet - _wet * _param[1] * _param[1];
        _wet = (_wet + _wet - _wet * _param[1]) * _param[1];
        _buflen = 1 << (8 + static_cast<int>(4.9f * _param[3]));
        if (_buflen > kBufMax)
            _buflen = kBufMax;
    }

    void recalculateWindow()
    {
        double p = 0.0;
        const double dp = 6.28318530718 / _buflen;
        for (int i = 0; i < _buflen; ++i) {
            _win[i] = static_cast<float>(0.5 - 0.5 * std::cos(p));
            p += dp;
        }
    }

    float _sampleRate { 44100.0f };
    float _param[kNumParams] {};
    float _buf[kBufMax] {};
    float _win[kBufMax] {};
    int _buflen { 1024 };
    float _bufres { 0.0f };
    float _semi { 0.0f };
    int _pos0 { 0 };
    float _pos1 { 0.0f };
    float _dpos1 { 1.0f };
    float _pos2 { 0.0f };
    float _dpos2 { 1.0f };
    float _wet { 1.0f };
    float _dry { 0.0f };
};

} // namespace mda
