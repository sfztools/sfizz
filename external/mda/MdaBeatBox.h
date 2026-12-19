// SPDX-License-Identifier: MIT
//
// MDA BeatBox DSP processor (drum replacer).
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaBeatBox.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.
//
// The original uses the C library rand() when synthesizing the drum samples;
// this port uses a per-instance xorshift PRNG so instances don't share global
// state. Buffer sizes depend on the sample rate in the original (doubled above
// 49 kHz); this port resizes the buffers in setSampleRate(), which runs at
// load time and never in the processing loop.

#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

namespace mda {

class BeatBox {
public:
    BeatBox()
    {
        _param[0] = 0.30f; // hat thresh
        _param[1] = 0.45f; // hat rate
        _param[2] = 0.50f; // hat mix
        _param[3] = 0.46f; // kick thresh
        _param[4] = 0.15f; // kick key
        _param[5] = 0.50f; // kick mix
        _param[6] = 0.50f; // snare thresh
        _param[7] = 0.70f; // snare key
        _param[8] = 0.50f; // snare mix
        _param[9] = 0.00f; // dynamics
        _param[10] = 0.00f; // record
        _param[11] = 0.00f; // thru mix
        allocateBuffers();
        synth();
        updateDerived();
        clear();
    }

    void setSampleRate(float sampleRate)
    {
        _sampleRate = sampleRate;
        allocateBuffers();
        synth();
        updateDerived();
    }

    void clear()
    {
        _hbufpos = _kbufpos = _sbufpos = 0;
        _hfil = 0.0f;
        _sb1 = _sb2 = 0.0f;
        _ksb1 = _ksb2 = 0.0f;
        _dyne = 0.0f;
        _sfx = _ksfx = 0;
        _recpos = 0;
    }

    void setParameter(int index, float value)
    {
        if (index < 0 || index >= 12)
            return;
        _param[index] = value;
        updateDerived();
    }

    float getParameter(int index) const
    {
        if (index < 0 || index >= 12)
            return 0.0f;
        return _param[index];
    }

    int getNumParameters() const { return 12; }

    void processReplacing(const float* in1, const float* in2, float* out1, float* out2, int sampleFrames)
    {
        float hf = _hfil;
        const float ht = _hthr;
        float mx3 = 0.0f;
        float mx1 = _mix;
        int hp = _hbufpos;
        const int hl = _hbuflen - 2;
        const int hd = _hdel;
        const float kt = _kthr;
        int kp = _kbufpos;
        const int kl = _kbuflen - 2;
        const int kd = _kdel;
        const float st = _sthr;
        float f1 = _sb1, f2 = _sb2;
        float b1 = _sf1, b2 = _sf2;
        const float b3 = _sf3;
        float kf1 = _ksb1, kf2 = _ksb2;
        float kb1 = _ksf1, kb2 = _ksf2;
        float hlv = _hlev, klv = _klev, slv = _slev;
        int sp = _sbufpos;
        const int sl = _sbuflen - 2;
        const int sd = _sdel;
        const float ya = _dyna, yr = _dynr;
        float ye = _dyne;
        const float ym = _dynm;

        if (_sfx > 0) { mx3 = 0.08f; slv = 0.0f; klv = 0.0f; hlv = 0.0f; mx1 = 0.0f; _sfx -= sampleFrames; } // key listen (snare)
        if (_ksfx > 0) { // key listen (kick)
            mx3 = 0.03f; slv = 0.0f; klv = 0.0f; hlv = 0.0f; mx1 = 0.0f; _ksfx -= sampleFrames;
            b1 = _ksf1; b2 = _ksf2;
        }

        if (_rec == 0) {
            for (int i = 0; i < sampleFrames; ++i) {
                const float a = in1[i];
                const float b = in2[i];
                const float e = a + b;

                ye = (e < ye) ? ye * yr : e - ya * (e - ye); // dynamics envelope

                hf = e - hf; // high filter
                if ((hp > hd) && (hf > ht)) hp = 0;
                else { hp++; if (hp > hl) hp = hl; }
                float o = hlv * _hbuf[hp]; // hat

                const float k = e + (kf1 * kb1) - (kf2 * kb2); // low filter
                kf2 = b3 * ((kf1 * kb2) + (kf2 * kb1));
                kf1 = b3 * k;
                if ((kp > kd) && (k > kt)) kp = 0;
                else { kp++; if (kp > kl) kp = kl; }
                o += klv * _kbuf[kp]; // kick

                const float s = hf + (0.3f * e) + (f1 * b1) - (f2 * b2); // mid filter
                f2 = b3 * ((f1 * b2) + (f2 * b1));
                f1 = b3 * s;

                if ((sp > sd) && (s > st)) sp = 0;
                else { sp++; if (sp > sl) sp = sl; }

                const float mx4 = 1.0f + ym * (ye + ye - 1.0f); // dynamics

                out1[i] = mx1 * a + mx3 * s + mx4 * (o + slv * _sbuf[sp]);
                out2[i] = mx1 * a + mx3 * s + mx4 * (o + slv * _sbuf2[sp]);

                hf = e;
            }
        } else { // record
            for (int i = 0; i < sampleFrames; ++i) {
                const float a = in1[i];
                const float b = in2[i];
                float e = 0.5f * (a + b);

                if ((_recpos == 0) && (std::fabs(e) < 0.004f)) {
                    e = 0.0f;
                } else {
                    switch (_rec) {
                    case 1: break; // echo
                    case 2:
                        if (_recpos < hl) _hbuf[_recpos++] = e;
                        else e = 0.0f;
                        break;
                    case 3:
                        if (_recpos < kl) _kbuf[_recpos++] = e;
                        else e = 0.0f;
                        break;
                    case 4:
                        if (_recpos < sl) {
                            _sbuf[_recpos] = a;
                            _sbuf2[_recpos] = b;
                            _recpos++;
                        } else {
                            e = 0.0f;
                        }
                        break;
                    default: break;
                    }
                }
                out1[i] = e;
                out2[i] = e;
            }
        }

        _hfil = hf;
        _hbufpos = hp;
        _kbufpos = kp;
        _sbufpos = sp;
        _sb1 = f1;
        _sb2 = f2;
        _ksb1 = kf1;
        _ksb2 = kf2;
        _dyne = ye;
    }

private:
    int nextRand2000()
    {
        uint32_t x = _rngState;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        _rngState = x;
        return static_cast<int>(x % 2000u);
    }

    void allocateBuffers()
    {
        _hbuflen = 20000;
        _kbuflen = 20000;
        _sbuflen = 60000;
        if (_sampleRate > 49000.0f) {
            _hbuflen *= 2;
            _kbuflen *= 2;
            _sbuflen *= 2;
        }
        _hbuf.assign(_hbuflen, 0.0f);
        _kbuf.assign(_kbuflen, 0.0f);
        _sbuf.assign(_sbuflen, 0.0f);
        _sbuf2.assign(_sbuflen, 0.0f);
        _hdel = static_cast<int>((0.04 + 0.20 * _param[1]) * _sampleRate);
        _sdel = static_cast<int>(0.12 * _sampleRate);
        _kdel = static_cast<int>(0.10 * _sampleRate);
    }

    void synth()
    {
        float e = 0.00012f, de, o, o1 = 0.0f, o2 = 0.0f, p = 0.2f, dp;

        std::fill(_hbuf.begin(), _hbuf.end(), 0.0f); // generate hi-hat
        de = std::pow(10.0f, -36.0f / _sampleRate);
        for (int t = 0; t < 5000 && t < _hbuflen; ++t) {
            o = static_cast<float>(nextRand2000() - 1000);
            _hbuf[t] = e * (2.0f * o1 - o2 - o);
            e *= de;
            o2 = o1;
            o1 = o;
        }

        std::fill(_kbuf.begin(), _kbuf.end(), 0.0f); // generate kick
        de = std::pow(10.0f, -3.8f / _sampleRate);
        e = 0.5f;
        dp = 1588.0f / _sampleRate;
        for (int t = 0; t < 14000 && t < _kbuflen; ++t) {
            _kbuf[t] = e * std::sin(p);
            e *= de;
            p = std::fmod(p + dp * e, 6.2831853f);
        }

        std::fill(_sbuf.begin(), _sbuf.end(), 0.0f); // generate snare
        std::fill(_sbuf2.begin(), _sbuf2.end(), 0.0f);
        de = std::pow(10.0f, -15.0f / _sampleRate);
        e = 0.38f;
        dp = 1103.0f / _sampleRate;
        o = 0.0f;
        for (int t = 0; t < 7000 && t < _sbuflen; ++t) {
            o = (0.3f * o) + static_cast<float>(nextRand2000() - 1000);
            _sbuf[t] = e * (std::sin(p) + 0.0004f * o);
            _sbuf2[t] = _sbuf[t];
            e *= de;
            p = std::fmod(p + 0.025f, 6.2831853f);
        }
    }

    void updateDerived()
    {
        _hthr = std::pow(10.0f, 2.0f * _param[0] - 2.0f);
        _hdel = static_cast<int>((0.04f + 0.20f * _param[1]) * _sampleRate);
        _sthr = 40.0f * std::pow(10.0f, 2.0f * _param[6] - 2.0f);
        _kthr = 220.0f * std::pow(10.0f, 2.0f * _param[3] - 2.0f);

        _hlev = 0.0001f + _param[2] * _param[2] * 4.0f;
        _klev = 0.0001f + _param[5] * _param[5] * 4.0f;
        _slev = 0.0001f + _param[8] * _param[8] * 4.0f;

        const float wwx = _ww;
        _ww = std::pow(10.0f, -3.0f + 2.2f * _param[7]);
        _sf1 = std::cos(3.1415927f * _ww);
        _sf2 = std::sin(3.1415927f * _ww);

        const float kwwx = _kww;
        _kww = std::pow(10.0f, -3.0f + 2.2f * _param[4]);
        _ksf1 = std::cos(3.1415927f * _kww);
        _ksf2 = std::sin(3.1415927f * _kww);

        if (wwx != _ww)
            _sfx = static_cast<int>(2.0f * _sampleRate);
        if (kwwx != _kww)
            _ksfx = static_cast<int>(2.0f * _sampleRate);

        const int recx = _rec;
        _rec = static_cast<int>(4.9f * _param[10]);
        if ((_rec != recx) && (_recpos > 0)) { // finish sample
            switch (_rec) {
            case 2:
                while (_recpos < _hbuflen) _hbuf[_recpos++] = 0.0f;
                break;
            case 3:
                while (_recpos < _kbuflen) _kbuf[_recpos++] = 0.0f;
                break;
            case 4:
                while (_recpos < _sbuflen) {
                    _sbuf[_recpos] = 0.0f;
                    _sbuf2[_recpos] = 0.0f;
                    _recpos++;
                }
                break;
            default: break;
            }
        }
        _recpos = 0;
        _mix = _param[11];
        _dynm = _param[9];
        _dyna = std::pow(10.0f, -1000.0f / _sampleRate);
        _dynr = std::pow(10.0f, -6.0f / _sampleRate);
    }

    float _sampleRate { 44100.0f };
    float _param[12] {};
    float _hthr { 0.0f }, _hfil { 0.0f }, _sthr { 0.0f }, _kthr { 0.0f }, _mix { 0.0f };
    float _klev { 0.0f }, _hlev { 0.0f }, _slev { 0.0f };
    float _ww { 0.0f }, _sb1 { 0.0f }, _sb2 { 0.0f }, _sf1 { 1.0f }, _sf2 { 0.0f }, _sf3 { 0.991f };
    float _kww { 0.0f }, _ksb1 { 0.0f }, _ksb2 { 0.0f }, _ksf1 { 1.0f }, _ksf2 { 0.0f };
    float _dyne { 0.0f }, _dyna { 0.0f }, _dynr { 0.0f }, _dynm { 0.0f };

    std::vector<float> _hbuf;
    std::vector<float> _kbuf;
    std::vector<float> _sbuf, _sbuf2;
    int _hbuflen { 20000 }, _hbufpos { 0 }, _hdel { 0 };
    int _sbuflen { 60000 }, _sbufpos { 0 }, _sdel { 0 }, _sfx { 0 };
    int _kbuflen { 20000 }, _kbufpos { 0 }, _kdel { 0 }, _ksfx { 0 };
    int _rec { 0 }, _recpos { 0 };
    uint32_t _rngState { 0x2545F491u };
};

} // namespace mda
