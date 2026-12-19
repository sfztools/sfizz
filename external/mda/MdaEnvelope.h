// SPDX-License-Identifier: MIT
//
// MDA Envelope DSP processor (VCA / envelope follower).
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaEnvelope.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.

#pragma once

#include <cmath>

namespace mda {

class Envelope {
public:
    Envelope()
    {
        _param[0] = 0.00f; // mode
        _param[1] = 0.25f; // attack
        _param[2] = 0.40f; // release
        _param[3] = 0.50f; // output
        updateDerived();
        clear();
    }

    void setSampleRate(float sampleRate) { _sampleRate = sampleRate; }

    void clear()
    {
        _env = 0.0f;
        _drel = 0.0f;
    }

    void setParameter(int index, float value)
    {
        if (index < 0 || index >= 4)
            return;
        _param[index] = value;
        updateDerived();
    }

    float getParameter(int index) const
    {
        if (index < 0 || index >= 4)
            return 0.0f;
        return _param[index];
    }

    int getNumParameters() const { return 4; }

    void processReplacing(const float* in1, const float* in2, float* out1, float* out2, int sampleFrames)
    {
        float e = _env;
        const float at = _att, re = _rel;
        float dre = _drel;
        const float db = _out;
        const int flat = (_mode == 2) ? 1 : 0;

        if (dre > (1.0f - re))
            dre = 1.0f - re; // can be unstable if re edited

        if (_mode) { // Envelope follower mode
            for (int i = 0; i < sampleFrames; ++i) {
                const float b = in1[i] + in2[i];
                float x = (b < 0.0f) ? -b : b; // rectify

                if (x > e) {
                    e += at * (x - e); // attack + reset rate
                    dre = 1.0f - re;
                } else {
                    e *= (re + dre); // release
                    dre *= 0.9999f;  // increase release rate
                }

                x = db * b; // VCA
                if (flat) {
                    if (e < 0.01f)
                        x *= 100.0f;
                    else
                        x /= e; // flatten audio signal
                }

                out2[i] = 0.5f * e; // envelope out
                out1[i] = x;        // audio out
            }
        } else { // VCA mode
            for (int i = 0; i < sampleFrames; ++i) {
                const float a = in1[i];
                const float b = in2[i];
                float x = (b < 0.0f) ? -b : b; // rectify

                if (x > e) {
                    e += at * (x - e);
                    dre = 1.0f - re;
                } else {
                    e *= (re + dre);
                    dre *= 0.9999f;
                }

                x = db * a * e; // VCA

                out1[i] = x;
                out2[i] = x;
            }
        }
        _env = (std::fabs(e) > 1.0e-10f) ? e : 0.0f;
        _drel = (std::fabs(dre) > 1.0e-10f) ? dre : 0.0f;
    }

private:
    void updateDerived()
    {
        _mode = static_cast<int>(_param[0] * 2.9f);
        _att = std::pow(10.0f, -0.002f - 4.0f * _param[1]);
        _rel = 1.0f - std::pow(10.0f, -2.0f - 3.0f * _param[2]);
        _out = std::pow(10.0f, 2.0f * _param[3] - 1.0f);
        if (_mode)
            _out *= 0.5f;
        else
            _out *= 2.0f; // constant gain across modes
    }

    float _sampleRate { 44100.0f };
    float _param[4] {};
    int _mode { 0 };
    float _env { 0.0f }, _att { 0.0f }, _rel { 1.0f }, _drel { 0.0f }, _out { 1.0f };
};

} // namespace mda
