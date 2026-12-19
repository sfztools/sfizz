// SPDX-License-Identifier: MIT
//
// MDA SubSynth DSP processor (sub bass synthesizer).
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaSubSynth.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.

#pragma once

#include <cmath>

namespace mda {

class SubSynth {
public:
    SubSynth()
    {
        _param[0] = 0.0f; // type
        _param[1] = 0.3f; // level
        _param[2] = 0.6f; // tune
        _param[3] = 1.0f; // dry mix
        _param[4] = 0.6f; // thresh
        _param[5] = 0.65f; // release
        updateDerived();
        clear();
    }

    void setSampleRate(float sampleRate)
    {
        _sampleRate = sampleRate;
    }

    void clear()
    {
        _phi = _env = 0.0f;
        _filt1 = _filt2 = _filt3 = _filt4 = 0.0f;
        _dvd = 1.0f;
        _phs = 1.0f;
        _osc = 0.0f;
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
        const float dph = _dphi;
        const float rl = _rls;
        float phii = _phi;
        float en = _env;
        const float th = _thr;
        float dv = _dvd;
        float ph = _phs;
        const float we = _wet;
        const float dr = _dry;
        float f1 = _filt1, f2 = _filt2, f3 = _filt3, f4 = _filt4;
        const float fi = _filti;
        const float fo = _filto;
        const int typ = _typ;

        for (int n = 0; n < sampleFrames; ++n) {
            const float a = in1[n];
            const float b = in2[n];

            f1 = (fo * f1) + (fi * (a + b));
            f2 = (fo * f2) + (fi * f1);

            float sub = f2;
            if (sub > th) {
                sub = 1.0f;
            } else {
                if (sub < -th) {
                    sub = -1.0f;
                } else {
                    sub = 0.0f;
                }
            }

            if ((sub * dv) < 0.0f) { // octave divider
                dv = -dv;
                if (dv < 0.0f)
                    ph = -ph;
            }

            if (typ == 1) { // divide
                sub = ph * sub;
            }
            if (typ == 2) { // invert
                sub = ph * f2 * 2.0f;
            }
            if (typ == 3) { // osc
                if (f2 > th) {
                    en = 1.0f;
                } else {
                    en = en * rl;
                }
                sub = en * std::sin(phii);
                phii = std::fmod(phii + dph, 6.283185f);
            }

            f3 = (fo * f3) + (fi * sub);
            f4 = (fo * f4) + (fi * f3);

            out1[n] = (a * dr) + (f4 * we);
            out2[n] = (b * dr) + (f4 * we);
        }
        _filt1 = (std::fabs(f1) < 1.0e-10f) ? 0.0f : f1;
        _filt2 = (std::fabs(f2) < 1.0e-10f) ? 0.0f : f2;
        _filt3 = (std::fabs(f3) < 1.0e-10f) ? 0.0f : f3;
        _filt4 = (std::fabs(f4) < 1.0e-10f) ? 0.0f : f4;
        _dvd = dv;
        _phs = ph;
        _phi = phii;
        _env = en;
    }

private:
    void updateDerived()
    {
        _dvd = 1.0f;
        _phs = 1.0f;
        _osc = 0.0f;
        _typ = static_cast<int>(3.5f * _param[0]);
        _filti = (_typ == 3) ? 0.018f : std::pow(10.0f, -3.0f + (2.0f * _param[2]));
        _filto = 1.0f - _filti;
        _wet = _param[1];
        _dry = _param[3];
        _thr = std::pow(10.0f, -3.0f + (3.0f * _param[4]));
        _rls = 1.0f - std::pow(10.0f, -2.0f - (3.0f * _param[5]));
        _dphi = static_cast<float>(0.456159 * std::pow(10.0, -2.5 + (1.5 * _param[2])));
    }

    float _sampleRate { 44100.0f };
    float _param[6] {};
    float _filt1 { 0.0f }, _filt2 { 0.0f }, _filt3 { 0.0f }, _filt4 { 0.0f };
    float _filti { 0.0f }, _filto { 1.0f };
    float _thr { 0.0f }, _rls { 0.0f }, _dry { 1.0f }, _wet { 0.0f };
    float _dvd { 1.0f }, _phs { 1.0f }, _osc { 0.0f }, _env { 0.0f }, _phi { 0.0f }, _dphi { 0.0f };
    int _typ { 0 };
};

} // namespace mda
