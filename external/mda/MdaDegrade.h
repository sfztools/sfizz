// SPDX-License-Identifier: MIT
//
// MDA Degrade DSP processor.
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaDegrade.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.

#pragma once

#include <cmath>

namespace mda {

class Degrade {
public:
    Degrade()
    {
        _param[0] = 0.8f;  // clip
        _param[1] = 0.50f; // bits
        _param[2] = 0.65f; // rate
        _param[3] = 0.9f;  // postfilt
        _param[4] = 0.58f; // non-lin
        _param[5] = 0.5f;  // level
        updateDerived();
        clear();
    }

    // The post-filter coefficient is computed at a fixed 44100 Hz for
    // reference-engine compatibility, so the host sample rate does not
    // reconfigure it.
    void setSampleRate(float) {}

    void clear()
    {
        _deg.init();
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

    // Older mono-sum path: a single quantizer/filter state processes the mono
    // sum (left + right) and the same result is duplicated to both outputs.
    void processReplacing(const float* in1, const float* in2, float* out1, float* out2, int sampleFrames)
    {
        _deg.process(in1, in2, out1, sampleFrames);
        for (int i = 0; i < sampleFrames; ++i)
            out2[i] = out1[i];
    }

private:
    struct Degrader {
        float fi2 { 0.0f }, fo2 { 0.0f }, clp { 0.0f }, lin { 1.0f }, lin2 { 1.0f };
        float g1 { 0.0f }, g2 { 0.0f }, g3 { 1.0f }, mode { 0.0f };
        float buf0 { 0.0f }, buf1 { 0.0f }, buf2 { 0.0f }, buf3 { 0.0f }, buf4 { 0.0f };
        float buf5 { 0.0f }, buf6 { 0.0f }, buf7 { 0.0f }, buf8 { 0.0f }, buf9 { 0.0f };
        int tn { 1 }, tcount { 1 };

        void init()
        {
            buf0 = buf1 = buf2 = buf3 = buf4 = 0.0f;
            buf5 = buf6 = buf7 = buf8 = buf9 = 0.0f;
            tcount = 1;
        }

        void update(const float* p, float sampleRate)
        {
            float f;
            if (p[2] > 0.5f) { f = p[2] - 0.5f; mode = 1.0f; }
            else { f = 0.5f - p[2]; mode = 0.0f; }

            tn = static_cast<int>(std::exp(18.0f * f));
            if (tn < 1)
                tn = 1;

            tcount = 1;
            clp = std::pow(10.0f, -1.5f + 1.5f * p[0]);

            const float hz = std::pow(10.0f, 2.30104f + 2.0f * p[3]);
            const float r = 0.999f;
            const float j = r * r - 1.0f;
            const float k = 2.0f - 2.0f * r * r * std::cos(0.647f * hz / sampleRate);
            fo2 = (std::sqrt(k * k - 4.0f * j * j) - k) / (2.0f * j);

            fi2 = 1.0f - fo2;
            fi2 = fi2 * fi2;
            fi2 = fi2 * fi2;
            const float g1base = std::pow(2.0f, 2.0f + static_cast<float>(static_cast<int>(p[1] * 12.0f)));
            g2 = 1.0f / (2.0f * g1base);
            if (p[2] > 0.5f)
                g1 = -g1base / static_cast<float>(tn);
            else
                g1 = -g1base;
            g3 = std::pow(10.0f, 2.0f * p[5] - 1.0f);
            if (p[4] > 0.5f) {
                lin = std::pow(10.0f, 0.3f * (0.5f - p[4]));
                lin2 = lin;
            } else {
                lin = std::pow(10.0f, 0.3f * (p[4] - 0.5f));
                lin2 = 1.0f;
            }
        }

        void process(const float* in1, const float* in2, float* out, int sampleFrames)
        {
            float b0 = buf0, l = lin, l2 = lin2;
            const float cl = clp, i2 = fi2, o2 = fo2;
            float b1 = buf1, b2 = buf2, b3 = buf3, b4 = buf4, b5 = buf5;
            float b6 = buf6, b7 = buf7, b8 = buf8, b9 = buf9;
            const float gi = g1, go = g2, ga = g3, m = mode;
            const int n = tn;
            int t = tcount;

            for (int i = 0; i < sampleFrames; ++i) {
                b0 = (in1[i] + in2[i]) + m * b0;

                if (t == n) {
                    t = 0;
                    b5 = go * static_cast<float>(static_cast<int>(b0 * gi));
                    if (b5 > 0.0f) {
                        b5 = std::pow(b5, l2);
                        if (b5 > cl) b5 = cl;
                    } else {
                        b5 = -std::pow(-b5, l);
                        if (b5 < -cl) b5 = -cl;
                    }
                    b0 = 0.0f;
                }
                t = t + 1;

                b1 = i2 * (b5 * ga) + o2 * b1;
                b2 = b1 + o2 * b2;
                b3 = b2 + o2 * b3;
                b4 = b3 + o2 * b4;
                b6 = i2 * b4 + o2 * b6;
                b7 = b6 + o2 * b7;
                b8 = b7 + o2 * b8;
                b9 = b8 + o2 * b9;

                out[i] = b9;
            }
            if (std::fabs(b1) < 1.0e-10f) {
                buf1 = 0.0f; buf2 = 0.0f; buf3 = 0.0f; buf4 = 0.0f; buf6 = 0.0f; buf7 = 0.0f;
                buf8 = 0.0f; buf9 = 0.0f; buf0 = 0.0f; buf5 = 0.0f;
            } else {
                buf1 = b1; buf2 = b2; buf3 = b3; buf4 = b4; buf6 = b6; buf7 = b7;
                buf8 = b8; buf9 = b9; buf0 = b0; buf5 = b5; tcount = t;
            }
        }
    };

    void updateDerived()
    {
        _deg.update(_param, kDerivedRate);
    }

    static constexpr float kDerivedRate = 44100.0f;
    float _param[6] {};
    Degrader _deg;
};

} // namespace mda
