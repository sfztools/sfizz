// SPDX-License-Identifier: MIT
//
// MDA Loudness DSP processor (equal loudness contours).
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaLoudness.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.
//
// The original has 8 programs; SFZ has no effect-program selection opcode,
// so only the default program's parameter values are used.

#pragma once

#include <cmath>

namespace mda {

class Loudness {
public:
    Loudness()
    {
        _param[0] = 0.70f; // loudness
        _param[1] = 0.50f; // output
        _param[2] = 0.35f; // link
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
        _z0 = _z1 = _z2 = _z3 = 0.0f;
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
        float z0 = _z0, z1 = _z1, z2 = _z2, z3 = _z3;
        const float a0 = _a0, a1 = _a1, a2 = _a2, g = _gain;

        if (_mode == 0) { // cut
            for (int i = 0; i < sampleFrames; ++i) {
                float a = in1[i];
                float b = in2[i];

                z0 += a0 * (a - z0 + 0.3f * z1); a -= z0;
                z1 += a0 * (a - z1);             a -= z1;
                a -= z0 * a1;
                z2 += a0 * (b - z2 + 0.3f * z1); b -= z2;
                z3 += a0 * (b - z3);             b -= z3;
                b -= z2 * a1;

                out1[i] = a * g;
                out2[i] = b * g;
            }
        } else { // boost
            for (int i = 0; i < sampleFrames; ++i) {
                float a = in1[i];
                float b = in2[i];

                z0 += a0 * (a - z0);
                z1 += a0 * (z0 - z1);
                a += a1 * (z1 - a2 * z0);

                z2 += a0 * (b - z2);
                z3 += a0 * (z2 - z3);
                b += a1 * (z3 - a2 * z2);

                out1[i] = g * a;
                out2[i] = g * b;
            }
        }
        if (std::fabs(z1) < 1.0e-10f || std::fabs(z1) > 100.0f) { _z0 = 0.0f; _z1 = 0.0f; }
        else { _z0 = z0; _z1 = z1; } // catch denormals
        if (std::fabs(z3) < 1.0e-10f || std::fabs(z3) > 100.0f) { _z2 = 0.0f; _z3 = 0.0f; }
        else { _z2 = z2; _z3 = z3; }
    }

private:
    // Equal-loudness contour coefficients (re. Stevens-Davis @ 100dB)
    static constexpr float kLoudness[14][3] = {
        { 402.0f,  0.0025f, 0.00f }, // -60dB
        { 334.0f,  0.0121f, 0.00f },
        { 256.0f,  0.0353f, 0.00f },
        { 192.0f,  0.0900f, 0.00f },
        { 150.0f,  0.2116f, 0.00f },
        { 150.0f,  0.5185f, 0.00f },
        {   1.0f,  0.0f,    0.00f }, // 0dB
        {  33.7f,  5.5f,    1.00f },
        {  92.0f,  8.7f,    0.62f },
        {  63.7f, 18.4f,    0.44f },
        {  42.9f, 48.2f,    0.30f },
        {  37.6f,116.2f,    0.18f },
        {  22.9f,428.7f,    0.09f }, // +60dB
        {   0.0f,  0.0f,    0.00f },
    };

    void updateDerived()
    {
        float tmp = _param[0] + _param[0] - 1.0f;
        _igain = 60.0f * tmp * tmp;
        if (tmp < 0.0f)
            _igain *= -1.0f;

        tmp = _param[1] + _param[1] - 1.0f;
        _ogain = 60.0f * tmp * tmp;
        if (tmp < 0.0f)
            _ogain *= -1.0f;

        float f = 0.1f * _igain + 6.0f; // coefficient index + fractional part
        int i = static_cast<int>(f);
        if (i < 0) i = 0;
        if (i > 12) i = 12;
        f -= static_cast<float>(i);

        float t0 = kLoudness[i][0];
        _a0 = t0 + f * (kLoudness[i + 1][0] - t0);
        float t1 = kLoudness[i][1];
        _a1 = t1 + f * (kLoudness[i + 1][1] - t1);
        float t2 = kLoudness[i][2];
        _a2 = t2 + f * (kLoudness[i + 1][2] - t2);

        _a0 = 1.0f - std::exp(-6.283153f * _a0 / _sampleRate);

        _mode = (_igain > 0.0f) ? 1 : 0;

        tmp = _ogain;
        if (_param[2] > 0.5f) { // linked gain
            tmp -= _igain;
            if (tmp > 0.0f)
                tmp = 0.0f; // limit max gain
        }
        _gain = std::pow(10.0f, 0.05f * tmp);
    }

    float _sampleRate { 44100.0f };
    float _param[3] {};
    float _z0 { 0.0f }, _z1 { 0.0f }, _z2 { 0.0f }, _z3 { 0.0f };
    float _a0 { 0.0f }, _a1 { 0.0f }, _a2 { 0.0f }, _gain { 1.0f };
    float _igain { 0.0f }, _ogain { 0.0f };
    int _mode { 0 };
};

} // namespace mda
