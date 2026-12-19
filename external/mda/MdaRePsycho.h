// SPDX-License-Identifier: MIT
//
// MDA RePsycho DSP processor (frequency shifter / "Re-PsYcHo!").
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaRePsycho!.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.
//
// The original's permuted setParameter/getParameter index mapping
// (VST index -> internal param) is preserved, since ARIA maps CCs to VST
// parameter indices.

#pragma once

#include <cmath>
#include <vector>

namespace mda {

class RePsycho {
public:
    static constexpr int kSize = 22050;

    RePsycho()
        : _buffer(kSize, 0.0f), _buffer2(kSize, 0.0f)
    {
        _fParam1 = 0.6f;  // thresh
        _fParam2 = 0.5f;  // env
        _fParam3 = 1.0f;  // tune
        _fParam4 = 1.0f;  // mix
        _fParam5 = 0.45f; // minimum chunk length
        _fParam6 = 1.0f;  // fine tune
        _fParam7 = 0.4f;  // quality
        updateDerived();
        clear();
    }

    void setSampleRate(float sampleRate) { _sampleRate = sampleRate; }

    void clear()
    {
        std::fill(_buffer.begin(), _buffer.end(), 0.0f);
        std::fill(_buffer2.begin(), _buffer2.end(), 0.0f);
        _buf = 0.0f;
        _buf2 = 0.0f;
        _tim = kSize + 1;
        _gai = 0.0f;
    }

    void setParameter(int index, float value)
    {
        // Preserve the original's permuted VST-index -> internal-param mapping.
        switch (index) {
        case 0: _fParam3 = value; break;
        case 1: _fParam6 = value; break;
        case 2: _fParam2 = value; break;
        case 3: _fParam1 = value; break;
        case 4: _fParam5 = value; break;
        case 5: _fParam4 = value; break;
        case 6: _fParam7 = value; break;
        default: return;
        }
        updateDerived();
    }

    float getParameter(int index) const
    {
        switch (index) {
        case 0: return _fParam3;
        case 1: return _fParam6;
        case 2: return _fParam2;
        case 3: return _fParam1;
        case 4: return _fParam5;
        case 5: return _fParam4;
        case 6: return _fParam7;
        default: return 0.0f;
        }
    }

    int getNumParameters() const { return 7; }

    void processReplacing(const float* in1, const float* in2, float* out1, float* out2, int sampleFrames)
    {
        float we = _wet, dr = _dry;
        const float tu = _tun, en = _env;
        float ga = _gai;
        float x = 0.0f, x2 = 0.0f, xx = _buf, xx2 = _buf2;
        int ti = _tim;
        const int dti = _dtim;
        const float thr = _thr;

        if (_fParam7 > 0.5f) { // high quality (stereo)
            we = we * 2.0f;
            for (int i = 0; i < sampleFrames; ++i) {
                const float a = in1[i];
                const float b = in2[i];

                if ((a + b > thr) && (ti > dti)) { // trigger
                    ga = 1.0f;
                    ti = 0;
                }

                if (ti < 22050) { // play out
                    if (ti < 80) { // fade in
                        if (ti == 0) { xx = x; xx2 = x2; }

                        _buffer[ti] = a;
                        _buffer2[ti] = b;
                        x = _buffer[static_cast<int>(ti * tu)];
                        x2 = _buffer2[static_cast<int>(ti * tu)];

                        x = xx * (1.0f - (0.0125f * ti)) + (x * 0.0125f * ti);
                        x2 = xx2 * (1.0f - (0.0125f * ti)) + (x2 * 0.0125f * ti);
                    } else {
                        _buffer[ti] = a;
                        _buffer2[ti] = b;

                        const float it1 = ti * tu; // interpolation
                        const int of1 = static_cast<int>(it1);
                        const int of2 = of1 + 1;
                        const float frac = it1 - of1;
                        const float ifrac = 1.0f - frac;

                        x = (ifrac * _buffer[of1]) + (frac * _buffer[of2]);
                        x2 = (ifrac * _buffer2[of1]) + (frac * _buffer2[of2]);
                    }

                    ti++;
                    ga *= en;
                } else { // mute
                    ga = 0.0f;
                }

                out1[i] = (a * dr) + (x * ga * we);
                out2[i] = (b * dr) + (x2 * ga * we);
            }
        } else { // low quality (mono)
            for (int i = 0; i < sampleFrames; ++i) {
                const float a = in1[i];
                const float b = in2[i];

                if ((a + b > thr) && (ti > dti)) { // trigger
                    ga = 1.0f;
                    ti = 0;
                }

                if (ti < 22050) { // play out
                    if (ti < 80) { // fade in
                        if (ti == 0)
                            xx = x;

                        _buffer[ti] = a + b;
                        x = _buffer[static_cast<int>(ti * tu)];

                        x = xx * (1.0f - (0.0125f * ti)) + (x * 0.0125f * ti);
                    } else {
                        _buffer[ti] = a + b;
                        x = _buffer[static_cast<int>(ti * tu)];
                    }

                    ti++;
                    ga *= en;
                } else { // mute
                    ga = 0.0f;
                }

                out1[i] = (a * dr) + (x * ga * we);
                out2[i] = (b * dr) + (x * ga * we);
            }
        }
        _tim = ti;
        _gai = ga;
        _buf = xx;
        _buf2 = xx2;
    }

private:
    void updateDerived()
    {
        _dtim = 441 + static_cast<int>(0.5f * kSize * _fParam5);
        _thr = std::pow(10.0f, (1.5f * _fParam1) - 1.5f);

        if (_fParam2 > 0.5f) {
            _env = static_cast<float>(1.0 + 0.003 * std::pow(_fParam2 - 0.5, 5.0));
        } else {
            _env = static_cast<float>(1.0 + 0.025 * std::pow(_fParam2 - 0.5, 5.0));
        }

        float tun = ((static_cast<int>(_fParam3 * 24.0f) - 24.0f) + (_fParam6 - 1.0f)) / 24.0f;
        _tun = std::pow(10.0f, 0.60206f * tun);
        _wet = 0.5f * std::sqrt(_fParam4);
        _dry = std::sqrt(1.0f - _fParam4);
    }

    float _sampleRate { 44100.0f };
    float _fParam1 { 0.6f }, _fParam2 { 0.5f }, _fParam3 { 1.0f }, _fParam4 { 1.0f };
    float _fParam5 { 0.45f }, _fParam6 { 1.0f }, _fParam7 { 0.4f };
    float _thr { 0.0f }, _env { 1.0f }, _gai { 0.0f }, _tun { 1.0f }, _wet { 0.0f }, _dry { 1.0f };
    float _buf { 0.0f }, _buf2 { 0.0f };
    int _tim { kSize + 1 }, _dtim { 441 };
    std::vector<float> _buffer;
    std::vector<float> _buffer2;
};

} // namespace mda
