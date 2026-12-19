// SPDX-License-Identifier: MIT
//
// MDA Limiter DSP processor.
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaLimiter.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.

#pragma once

#include <cmath>

namespace mda {

class Limiter {
public:
    Limiter()
    {
        setSampleRate(44100.0f);
        clear();
        setParameter(0, 0.60f); // thresh
        setParameter(1, 0.60f); // trim
        setParameter(2, 0.50f); // release
        setParameter(3, 0.15f); // attack
        setParameter(4, 0.40f); // knee
    }

    void setSampleRate(float sampleRate)
    {
        _sampleRate = sampleRate;
    }

    void clear()
    {
        _gain = 1.0f;
    }

    void setParameter(int index, float value)
    {
        switch (index) {
        case 0: _param1 = value; break;
        case 1: _param2 = value; break;
        case 2: _param4 = value; break;
        case 3: _param3 = value; break;
        case 4: _param5 = value; break;
        default: return;
        }
        updateDerived();
    }

    float getParameter(int index) const
    {
        switch (index) {
        case 0: return _param1;
        case 1: return _param2;
        case 2: return _param4;
        case 3: return _param3;
        case 4: return _param5;
        default: return 0.0f;
        }
    }

    int getNumParameters() const { return 5; }

    // External CC index -> internal DSP index. The reference engine exposes
    // Attack at external index 2 and Release at external index 3, while the
    // internal VST order has them reversed (index 2 = release, 3 = attack).
    // Only the write path (setParameter via the wrapper) uses this mapping;
    // getParameter keeps reporting the internal VST order.
    int externalToDspIndex(int index) const
    {
        switch (index) {
        case 2: return 3; // external Attack -> DSP attack (index 3)
        case 3: return 2; // external Release -> DSP release (index 2)
        default: return index;
        }
    }

    void processReplacing(const float* in1, const float* in2, float* out1, float* out2, int sampleFrames)
    {
        const float th = _thresh;
        float g = _gain;
        const float at = _att;
        const float re = _rel;
        const float tr = _trim;

        if (_param5 > 0.5f) { // soft knee
            for (int i = 0; i < sampleFrames; ++i) {
                const float ol = in1[i];
                const float or_ = in2[i];

                const float lev = 1.0f / (1.0f + th * std::fabs(ol + or_));
                if (g > lev) { g = g - at * (g - lev); }
                else { g = g + re * (lev - g); }

                out1[i] = ol * tr * g;
                out2[i] = or_ * tr * g;
            }
        } else { // hard knee
            for (int i = 0; i < sampleFrames; ++i) {
                const float ol = in1[i];
                const float or_ = in2[i];

                const float lev = 0.5f * g * std::fabs(ol + or_);

                if (lev > th) {
                    g = g - (at * (lev - th));
                } else {
                    g = g + re * (1.0f - g);
                }

                out1[i] = ol * tr * g;
                out2[i] = or_ * tr * g;
            }
        }
        _gain = g;
    }

private:
    void updateDerived()
    {
        if (_param5 > 0.5f) { // soft knee
            _thresh = std::pow(10.0f, 1.0f - (2.0f * _param1));
        } else { // hard knee
            _thresh = std::pow(10.0f, (2.0f * _param1) - 2.0f);
        }
        _trim = std::pow(10.0f, (2.0f * _param2) - 1.0f);
        _att = std::pow(10.0f, -2.0f * _param3);
        _rel = std::pow(10.0f, -2.0f - (3.0f * _param4));
    }

    float _sampleRate { 44100.0f };
    float _param1 { 0.60f }; // thresh
    float _param2 { 0.60f }; // trim (output level)
    float _param3 { 0.15f }; // attack
    float _param4 { 0.50f }; // release
    float _param5 { 0.40f }; // knee
    float _thresh { 1.0f };
    float _gain { 1.0f };
    float _att { 0.0f };
    float _rel { 0.0f };
    float _trim { 1.0f };
};

} // namespace mda
