// SPDX-License-Identifier: MIT
//
// MDA Leslie DSP processor (Leslie speaker simulator).
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaLeslie.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.
//
// The original has 3 programs (default, Slow, Fast); SFZ has no program
// selection opcode for effects, so only the default program's parameters
// are used. The original's permuted setParameter/getParameter index mapping
// (VST index -> internal param slot) is preserved, since ARIA maps CCs to
// VST parameter indices.

#pragma once

#include <array>
#include <cmath>

namespace mda {

class Leslie {
public:
    Leslie()
    {
        // Default program ("Leslie Simulator") internal parameter slots.
        _param[0] = 0.66f;
        _param[1] = 0.50f;
        _param[2] = 0.48f;
        _param[3] = 0.70f;
        _param[4] = 0.60f;
        _param[5] = 0.70f;
        _param[6] = 0.50f;
        _param[7] = 0.50f;
        _param[8] = 0.60f;
        _twopi = 6.2831853f;
        _lphi = 0.0f;
        _hphi = 1.6f;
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
        _hbuf.fill(0.0f);
        _hpos = 0;
        _fbuf1 = _fbuf2 = 0.0f;
        _chp = _dchp = _clp = _dclp = _shp = _dshp = _slp = _dslp = 0.0f;
        _lspd = 0.0f;
        _hspd = 0.0f;
        _lphi = 0.0f;
        _hphi = 1.6f;
    }

    void setParameter(int index, float value)
    {
        // Preserve the original's permuted VST-index -> internal-slot mapping.
        switch (index) {
        case 0: _param[0] = value; break;
        case 1: _param[6] = value; break;
        case 2: _param[8] = value; break;
        case 3: _param[3] = value; break;
        case 4: _param[4] = value; break;
        case 5: _param[5] = value; break;
        case 6: _param[2] = value; break;
        case 7: _param[1] = value; break;
        case 8: _param[7] = value; break;
        default: return;
        }
        updateDerived();
    }

    float getParameter(int index) const
    {
        switch (index) {
        case 0: return _param[0];
        case 1: return _param[6];
        case 2: return _param[8];
        case 3: return _param[3];
        case 4: return _param[4];
        case 5: return _param[5];
        case 6: return _param[2];
        case 7: return _param[1];
        case 8: return _param[7];
        default: return 0.0f;
        }
    }

    int getNumParameters() const { return 9; }

    void processReplacing(const float* in1, const float* in2, float* out1, float* out2, int sampleFrames)
    {
        const float g = _gain;
        const float fo = _filo;
        float fb1 = _fbuf1, fb2 = _fbuf2;
        const float hl = _hlev, hm = _hmom, hw = _hwid, hd = _hdep;
        float hs = _hspd, hp = _hphi;
        const float ll = _llev, lm = _lmom, lw = _lwid;
        float ls = _lspd, lp = _lphi;
        const float k0 = 0.03125f, k1 = 32.0f; // k0 = 1/k1
        int hps = _hpos;
        int k = 0;

        float chp = _chp, dchp = _dchp, clp = _clp, dclp = _dclp;
        float shp = _shp, dshp = _dshp, slp = _slp, dslp = _dslp;

        const float ht = _hset * (1.0f - hm); // target speeds
        const float lt = _lset * (1.0f - lm);

        chp = std::cos(hp);
        chp *= chp * chp; // set LFO values
        clp = std::cos(lp);
        shp = std::sin(hp);
        slp = std::sin(lp);

        for (int n = 0; n < sampleFrames; ++n) {
            float a = in1[n] + in2[n]; // mono input

            if (k) {
                k--;
            } else { // linear piecewise approx to LFO waveforms
                ls = (lm * ls) + lt; // tend to required speed
                hs = (hm * hs) + ht;
                lp += k1 * ls;
                hp += k1 * hs;

                dchp = std::cos(hp + k1 * hs);
                dchp = k0 * (dchp * dchp * dchp - chp); // sin^3 level mod
                dclp = k0 * (std::cos(lp + k1 * ls) - clp);
                dshp = k0 * (std::sin(hp + k1 * hs) - shp);
                dslp = k0 * (std::sin(lp + k1 * ls) - slp);

                k = static_cast<int>(k1);
            }

            fb1 = fo * (fb1 - a) + a; // crossover
            fb2 = fo * (fb2 - fb1) + fb1;
            float h = (g - hl * chp) * (a - fb2); // volume
            float l = (g - ll * clp) * fb2;

            if (hps > 0) hps--; else hps = 200; // delay input pos
            float hint = hps + hd * (1.0f + chp); // delay output pos
            int hdd = static_cast<int>(hint);
            hint = hint - hdd; // linear interpolation
            int hdd2 = hdd + 1;
            if (hdd > 199) {
                if (hdd > 200) hdd -= 201;
                hdd2 -= 201;
            }

            _hbuf[hps] = h; // delay input
            a = _hbuf[hdd];
            h += a + hint * (_hbuf[hdd2] - a); // delay output

            float c = l + h;
            float d = l + h;
            h *= hw * shp;
            l *= lw * slp;
            d += l - h;
            c += h - l;

            out1[n] = c;
            out2[n] = d;

            chp += dchp;
            clp += dclp;
            shp += dshp;
            slp += dslp;
        }
        _lspd = ls;
        _hspd = hs;
        _hpos = hps;
        _lphi = std::fmod(lp + (k1 - k) * ls, _twopi);
        _hphi = std::fmod(hp + (k1 - k) * hs, _twopi);
        _chp = chp; _dchp = dchp; _clp = clp; _dclp = dclp;
        _shp = shp; _dshp = dshp; _slp = slp; _dslp = dslp;
        _fbuf1 = (std::fabs(fb1) > 1.0e-10f) ? fb1 : 0.0f; // catch denormals
        _fbuf2 = (std::fabs(fb2) > 1.0e-10f) ? fb2 : 0.0f;
    }

private:
    void updateDerived()
    {
        const float ifs = 1.0f / _sampleRate;
        const float spd = _twopi * ifs * 2.0f * _param[7];

        _filo = 1.0f - std::pow(10.0f, _param[2] * (2.27f - 0.54f * _param[2]) - 1.92f);

        float lset, hset, lmom, hmom;
        if (_param[0] < 0.50f) {
            if (_param[0] < 0.1f) { // stop
                lset = 0.00f; hset = 0.00f;
                lmom = 0.12f; hmom = 0.10f;
            } else { // low speed
                lset = 0.49f; hset = 0.66f;
                lmom = 0.27f; hmom = 0.18f;
            }
        } else { // high speed
            lset = 5.31f; hset = 6.40f;
            lmom = 0.14f; hmom = 0.09f;
        }
        hmom = std::pow(10.0f, -ifs / hmom);
        lmom = std::pow(10.0f, -ifs / lmom);
        _hmom = hmom;
        _lmom = lmom;
        _hset = hset * spd;
        _lset = lset * spd;

        _gain = 0.4f * std::pow(10.0f, 2.0f * _param[1] - 1.0f);
        _lwid = _param[6] * _param[6];
        _llev = _gain * 0.9f * _param[8] * _param[8];
        _hwid = _param[3] * _param[3];
        _hdep = _param[4] * _param[4] * _sampleRate / 760.0f;
        _hlev = _gain * 0.9f * _param[5] * _param[5];
    }

    float _sampleRate { 44100.0f };
    float _param[9] {};
    float _filo { 0.0f }; // crossover filter coeff
    float _fbuf1 { 0.0f }, _fbuf2 { 0.0f }; // filter buffers
    float _twopi { 6.2831853f };
    float _hspd { 0.0f }, _hset { 0.0f }, _hmom { 0.0f }, _hphi { 1.6f }, _hwid { 0.0f }, _hlev { 0.0f }, _hdep { 0.0f };
    float _lspd { 0.0f }, _lset { 0.0f }, _lmom { 0.0f }, _lphi { 0.0f }, _lwid { 0.0f }, _llev { 0.0f }, _gain { 1.0f };
    std::array<float, 256> _hbuf {}; // HF delay buffer
    int _hpos { 0 };
    float _chp { 0.0f }, _dchp { 0.0f }, _clp { 0.0f }, _dclp { 0.0f };
    float _shp { 0.0f }, _dshp { 0.0f }, _slp { 0.0f }, _dslp { 0.0f };
};

} // namespace mda
