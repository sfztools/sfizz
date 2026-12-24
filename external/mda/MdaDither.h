// SPDX-License-Identifier: MIT
//
// MDA Dither DSP processor.
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaDither.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.
//
// The original uses the C library rand() for dither noise; this port uses a
// per-instance xorshift PRNG so instances don't share global state. The
// noise is stochastic by nature, so the exact sequence is not significant.

#pragma once

#include <cmath>
#include <cstdint>

namespace mda {

class Dither {
public:
    Dither()
    {
        _param[0] = 0.50f; // bits
        _param[1] = 0.88f; // dither mode (off, rect, tri, hp-tri, hp-tri-2ndOrderShaped)
        _param[2] = 0.50f; // dither level
        _param[3] = 0.50f; // dc trim
        _param[4] = 0.00f; // zoom (8 bit dither and fade audio out)
        updateDerived();
        clear();
    }

    void setSampleRate(float sampleRate)
    {
        _sampleRate = sampleRate;
    }

    void clear()
    {
        _sh1 = _sh2 = _sh3 = _sh4 = 0.0f;
        _rnd1 = _rnd3 = 0;
        _rngState = 0x12345678u;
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
        const float sl = _shap;
        float s1 = _sh1, s2 = _sh2, s3 = _sh3, s4 = _sh4;
        const float dl = _dith;
        const float o = _offs, w = _wlen, wi = 1.0f / w;
        const float g = _gain;
        int32_t r1 = _rnd1, r2, r3 = _rnd3, r4;
        int m = 1;
        if (static_cast<int>(_param[1] * 3.9f) == 1)
            m = 0;

        for (int i = 0; i < sampleFrames; ++i) {
            float a = in1[i];
            float b = in2[i];

            r2 = r1;
            r4 = r3; // HP-TRI dither (also used when noise shaping)
            if (m == 0) { r4 = nextRand15(); r2 = (r4 & 0x7F) << 8; } // TRI dither
            r1 = nextRand15();
            r3 = (r1 & 0x7F) << 8;

            a = g * a + sl * (s1 + s1 - s2); // target level + error feedback
            float aa = a + o + dl * static_cast<float>(r1 - r2); // + offset + dither
            if (aa < 0.0f)
                aa -= wi; // (int) truncates towards zero!
            aa = wi * static_cast<float>(static_cast<int32_t>(w * aa)); // truncate
            s2 = s1;
            s1 = a - aa; // error feedback: 2nd order noise shaping

            b = g * b + sl * (s3 + s3 - s4);
            float bb = b + o + dl * static_cast<float>(r3 - r4);
            if (bb < 0.0f)
                bb -= wi;
            bb = wi * static_cast<float>(static_cast<int32_t>(w * bb));
            s4 = s3;
            s3 = b - bb;

            out1[i] = aa;
            out2[i] = bb;
        }

        _sh1 = s1;
        _sh2 = s2;
        _sh3 = s3;
        _sh4 = s4;
        _rnd1 = r1;
        _rnd3 = r3;
    }

private:
    int32_t nextRand15()
    {
        // xorshift32, masked to 15 bits to mimic rand() & 0x7FFF
        uint32_t x = _rngState;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        _rngState = x;
        return static_cast<int32_t>(x & 0x7FFFu);
    }

    void updateDerived()
    {
        _gain = 1.0f;
        const float bits = 8.0f + 2.0f * std::floor(8.9f * _param[0]);

        if (_param[4] > 0.1f) { // zoom to 6 bit & fade out audio
            _wlen = 32.0f;
            _gain = 1.0f - _param[4];
            _gain *= _gain;
        } else {
            _wlen = std::pow(2.0f, bits - 1.0f); // word length in quanta
        }

        _offs = (4.0f * _param[3] - 1.5f) / _wlen; // DC offset
        _dith = 2.0f * _param[2] / (_wlen * 32767.0f);
        _shap = 0.0f;

        switch (static_cast<int>(_param[1] * 3.9f)) { // dither mode
        case 0: _dith = 0.0f; break; // off
        case 3: _shap = 0.5f; break; // noise shaping
        default: break; // tri, hp-tri
        }
    }

    float _sampleRate { 44100.0f };
    float _param[5] {};
    float _dith { 0.0f };
    int32_t _rnd1 { 0 }, _rnd3 { 0 };
    float _shap { 0.0f }, _sh1 { 0.0f }, _sh2 { 0.0f }, _sh3 { 0.0f }, _sh4 { 0.0f };
    float _offs { 0.0f }, _wlen { 1.0f }, _gain { 1.0f };
    uint32_t _rngState { 0x12345678u };
};

} // namespace mda
