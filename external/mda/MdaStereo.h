// SPDX-License-Identifier: MIT
//
// MDA Stereo DSP processor (stereo simulator / Haas).
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaStereo.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.

#pragma once

#include <array>
#include <cmath>

namespace mda {

class Stereo {
public:
    Stereo()
    {
        _param[0] = 0.78f; // Haas/Comb width
        _param[1] = 0.43f; // delay
        _param[2] = 0.50f; // balance
        _param[3] = 0.00f; // mod
        _param[4] = 0.50f; // rate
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
        _buffer.fill(0.0f);
        _bufpos = 0;
        _phi = 0.0f;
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
        const float li = _fli, ld = _fld, ri = _fri, rd = _frd, del = _fdel;
        float ph = _phi;
        const float dph = _dphi, mo = _mod;
        int bp = _bufpos;

        if (mo > 0.0f) { // modulated delay
            for (int i = 0; i < sampleFrames; ++i) {
                const float a = in1[i] + in2[i]; // sum to mono

                _buffer[bp] = a; // write
                const int tmp = (bp + static_cast<int>(del + std::fabs(mo * std::sin(ph)))) % 4410;
                const float b = _buffer[tmp];

                out1[i] = (a * li) - (b * ld);
                out2[i] = (a * ri) - (b * rd);

                bp = bp - 1;
                if (bp < 0)
                    bp = 4410;
                ph += dph;
            }
        } else {
            for (int i = 0; i < sampleFrames; ++i) {
                const float a = in1[i] + in2[i]; // sum to mono

                _buffer[bp] = a; // write
                const int tmp = (bp + static_cast<int>(del)) % 4410;
                const float b = _buffer[tmp];

                out1[i] = (a * li) - (b * ld);
                out2[i] = (a * ri) - (b * rd);

                bp = bp - 1;
                if (bp < 0)
                    bp = 4410;
            }
        }
        _bufpos = bp;
        _phi = std::fmod(ph, 6.2831853f);
    }

private:
    void updateDerived()
    {
        _dphi = static_cast<float>(3.141 * std::pow(10.0, -2.0 + 3.0 * _param[4]) / _sampleRate);
        _mod = static_cast<float>(2100.0 * std::pow(_param[3], 2.0));

        if (_param[0] < 0.5f) {
            _fli = static_cast<float>(0.25 + (1.5 * _param[0]));
            _fld = 0.0f;
            _fri = static_cast<float>(2.0 * _param[0]);
            _frd = static_cast<float>(1.0 - _fri);
        } else {
            _fli = static_cast<float>(1.5 - _param[0]);
            _fld = static_cast<float>(_param[0] - 0.5);
            _fri = _fli;
            _frd = -_fld;
        }
        _fdel = static_cast<float>(20.0 + 2080.0 * std::pow(_param[1], 2.0));
        if (_param[2] > 0.5f) {
            _fli *= static_cast<float>((1.0 - _param[2]) * 2.0);
            _fld *= static_cast<float>((1.0 - _param[2]) * 2.0);
        } else {
            _fri *= (2.0f * _param[2]);
            _frd *= (2.0f * _param[2]);
        }
        const float widthScale = 0.5f + std::fabs(_param[0] - 0.5f);
        _fri *= widthScale;
        _frd *= widthScale;
        _fli *= widthScale;
        _fld *= widthScale;
    }

    float _sampleRate { 44100.0f };
    float _param[5] {};
    float _fli { 1.0f }, _fld { 0.0f }, _fri { 1.0f }, _frd { 0.0f }, _fdel { 0.0f };
    float _phi { 0.0f }, _dphi { 0.0f }, _mod { 0.0f };
    std::array<float, 4800> _buffer {};
    int _bufpos { 0 };
};

} // namespace mda
