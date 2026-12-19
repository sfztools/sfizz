// SPDX-License-Identifier: MIT
//
// MDA DubDelay DSP processor (dub feedback delay).
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaDubDelay.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.

#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace mda {

class DubDelay {
public:
    DubDelay()
    {
        _param[0] = 0.30f; // delay
        _param[1] = 0.70f; // feedback
        _param[2] = 0.40f; // tone
        _param[3] = 0.00f; // lfo depth
        _param[4] = 0.50f; // lfo speed
        _param[5] = 0.33f; // wet mix
        _param[6] = 0.50f; // output
        setSampleRate(44100.0f);
        clear();
    }

    void setSampleRate(float sampleRate)
    {
        _sampleRate = sampleRate;
        // Reference-engine buffer scaling: floor(32766 * rate / 44100), so the
        // maximum delay time tracks the host rate. Resized only here (init or
        // sample-rate change), never in the audio callback.
        const int newSize = sizeForRate(sampleRate);
        if (newSize != _size) {
            _size = newSize;
            _buffer.assign(static_cast<size_t>(_size) + 2, 0.0f);
            _ipos = 0;
        }
        updateDerived();
    }

    void clear()
    {
        std::fill(_buffer.begin(), _buffer.end(), 0.0f);
        _ipos = 0;
        _fil0 = 0.0f;
        _env = 0.0f;
        _phi = 0.0f;
        _dlbuf = 0.0f;
    }

    void setParameter(int index, float value)
    {
        if (index < 0 || index >= 7)
            return;
        _param[index] = value;
        updateDerived();
    }

    float getParameter(int index) const
    {
        if (index < 0 || index >= 7)
            return 0.0f;
        return _param[index];
    }

    int getNumParameters() const { return 7; }

    void processReplacing(const float* in1, const float* in2, float* out1, float* out2, int sampleFrames)
    {
        const float w = _wet, y = _dry, fb = _fbk;
        float dl = _dlbuf, db = _dlbuf, ddl = 0.0f;
        const float lx = _lmix, hx = _hmix, f = _fil;
        float f0 = _fil0;
        float e = _env;
        const float r = _rel;
        const float twopi = 6.2831853f;
        float phi = _phi;
        int i = _ipos;
        const int s = _size;
        int k = 0;

        for (int n = 0; n < sampleFrames; ++n) {
            const float a = in1[n];
            const float b = in2[n];

            if (k == 0) { // update delay length at slower rate
                db += 0.01f * (_del - db - _mod - _mod * std::sin(phi)); // smoothed delay+lfo
                ddl = 0.01f * (db - dl); // linear step
                phi += _dphi;
                if (phi > twopi)
                    phi -= twopi;
                k = 100;
            }
            k--;
            dl += ddl; // lin interp between points

            i--; if (i < 0) i = s; // delay positions

            int l = static_cast<int>(dl);
            const float tmp = dl - static_cast<float>(l); // remainder
            l += i; if (l > s) l -= (s + 1);

            float ol = _buffer[l]; // delay output

            l++; if (l > s) l = 0;
            ol += tmp * (_buffer[l] - ol); // lin interp

            float tmp2 = a + fb * ol; // mix input (left only!) & feedback

            f0 = f * (f0 - tmp2) + tmp2; // low-pass filter
            tmp2 = lx * f0 + hx * tmp2;

            float g = (tmp2 < 0.0f) ? -tmp2 : tmp2; // simple limiter
            e *= r;
            if (g > e)
                e = g;
            if (e > 1.0f)
                tmp2 /= e;

            _buffer[i] = tmp2; // delay input

            ol *= w; // wet

            out1[n] = y * a + ol; // dry
            out2[n] = y * b + ol;
        }
        _ipos = i;
        _dlbuf = dl;
        _phi = phi;
        if (std::fabs(f0) < 1.0e-10f) {
            _fil0 = 0.0f;
            _env = 0.0f;
        } else {
            _fil0 = f0;
            _env = e;
        }
    }

private:
    static int sizeForRate(float sampleRate)
    {
        return static_cast<int>(32766.0 * static_cast<double>(sampleRate) / 44100.0);
    }

    void updateDerived()
    {
        float fs = _sampleRate;
        if (fs < 8000.0f)
            fs = 44100.0f;

        _del = _param[0] * _param[0] * static_cast<float>(_size);
        _mod = 0.049f * _param[3] * _del;

        float fil = _param[2];
        if (_param[2] > 0.5f) { // simultaneously change crossover frequency & high/low mix
            fil = 0.5f * fil - 0.25f;
            _lmix = -2.0f * fil;
            _hmix = 1.0f;
        } else {
            _hmix = 2.0f * fil;
            _lmix = 1.0f - _hmix;
        }
        _fil = std::exp(-6.2831853f * std::pow(10.0f, 2.2f + 4.5f * fil) / fs);

        _fbk = std::fabs(2.2f * _param[1] - 1.1f);
        _rel = (_param[1] > 0.5f) ? 0.9997f : 0.8f; // limit or clip

        _wet = 1.0f - _param[5];
        _wet = _param[6] * (1.0f - _wet * _wet); // -3dB at 50% mix
        _dry = _param[6] * 2.0f * (1.0f - _param[5] * _param[5]);

        _dphi = 628.31853f * std::pow(10.0f, 3.0f * _param[4] - 2.0f) / fs; // 100-sample steps
    }

    float _sampleRate { 44100.0f };
    float _param[7] {};
    std::vector<float> _buffer;
    int _size { 0 };
    int _ipos { 0 };
    float _wet { 0.0f }, _dry { 1.0f }, _fbk { 0.0f };
    float _lmix { 1.0f }, _hmix { 0.0f }, _fil { 0.0f }, _fil0 { 0.0f };
    float _env { 0.0f }, _rel { 0.8f };
    float _del { 0.0f }, _mod { 0.0f }, _phi { 0.0f }, _dphi { 0.0f };
    float _dlbuf { 0.0f };
};

} // namespace mda
