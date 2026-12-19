// SPDX-License-Identifier: MIT
//
// MDA Dynamics DSP processor (compressor / gate / limiter).
//
// Original code by Paul Kellett (Maxim Digital Audio), from the MDA plugin
// suite. Dual-licensed MIT / GPLv2+; used here under the MIT license.
// See LICENSE in this directory.
//
// Extracted from the VST2 host wrapper (mdaDynamics.cpp in
// pluginguru/mda-effects) to a standalone DSP class. The VST SDK wrapper
// code is not included.

#pragma once

#include <cmath>

namespace mda {

class Dynamics {
public:
    Dynamics()
    {
        _param[0] = 0.60f; // thresh
        _param[1] = 0.40f; // ratio
        _param[2] = 0.10f; // level
        _param[3] = 0.18f; // attack
        _param[4] = 0.55f; // release
        _param[5] = 1.00f; // limiter
        _param[6] = 0.00f; // gate thresh
        _param[7] = 0.10f; // gate attack
        _param[8] = 0.50f; // gate decay
        _param[9] = 1.00f; // fx mix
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
        _env = _env2 = _genv = 0.0f;
    }

    void setParameter(int index, float value)
    {
        if (index < 0 || index >= 10)
            return;
        _param[index] = value;
        updateDerived();
    }

    float getParameter(int index) const
    {
        if (index < 0 || index >= 10)
            return 0.0f;
        return _param[index];
    }

    int getNumParameters() const { return 10; }

    void processReplacing(const float* in1, const float* in2, float* out1, float* out2, int sampleFrames)
    {
        float e = _env, e2 = _env2;
        const float ra = _rat, re = 1.0f - _rel, at = _att, ga = _gatt;
        const float tr = _trim, th = _thr;
        float lth = _lthr;
        const float xth = _xthr;
        float ge = _genv;
        const float y = _dry;

        if (_mode) { // comp/gate/lim
            if (lth == 0.0f)
                lth = 1000.0f;
            for (int i = 0; i < sampleFrames; ++i) {
                const float a = in1[i];
                const float b = in2[i];

                float ii = (a < 0.0f) ? -a : a;
                const float j = (b < 0.0f) ? -b : b;
                ii = (j > ii) ? j : ii;

                e = (ii > e) ? e + at * (ii - e) : e * re;
                e2 = (ii > e) ? ii : e2 * re;

                float g = (e > th) ? tr / (1.0f + ra * ((e / th) - 1.0f)) : tr;

                if (g < 0.0f)
                    g = 0.0f;
                if (g * e2 > lth)
                    g = lth / e2; // limit

                ge = (e > xth) ? ge + ga - ga * ge : ge * _xrat; // gate

                out1[i] = a * (g * ge + y);
                out2[i] = b * (g * ge + y);
            }
        } else { // compressor only
            for (int i = 0; i < sampleFrames; ++i) {
                const float a = in1[i];
                const float b = in2[i];

                float ii = (a < 0.0f) ? -a : a;
                const float j = (b < 0.0f) ? -b : b;
                ii = (j > ii) ? j : ii; // get peak level

                e = (ii > e) ? e + at * (ii - e) : e * re; // envelope
                const float g = (e > th) ? tr / (1.0f + ra * ((e / th) - 1.0f)) : tr; // gain

                out1[i] = a * (g + y); // vca
                out2[i] = b * (g + y);
            }
        }
        _env = (e < 1.0e-10f) ? 0.0f : e;
        _env2 = (e2 < 1.0e-10f) ? 0.0f : e2;
        _genv = (ge < 1.0e-10f) ? 0.0f : ge;
    }

private:
    void updateDerived()
    {
        _mode = 0;
        _thr = std::pow(10.0f, 2.0f * _param[0] - 2.0f);
        _rat = 2.5f * _param[1] - 0.5f;
        if (_rat > 1.0f) {
            _rat = 1.0f + 16.0f * (_rat - 1.0f) * (_rat - 1.0f);
            _mode = 1;
        }
        if (_rat < 0.0f) {
            _rat = 0.6f * _rat;
            _mode = 1;
        }
        _trim = std::pow(10.0f, 2.0f * _param[2]);
        _att = std::pow(10.0f, -0.002f - 2.0f * _param[3]);
        _rel = std::pow(10.0f, -2.0f - 3.0f * _param[4]);

        if (_param[5] > 0.98f) {
            _lthr = 0.0f; // limiter
        } else {
            _lthr = 0.99f * std::pow(10.0f, static_cast<int>(30.0f * _param[5] - 20.0f) / 20.0f);
            _mode = 1;
        }

        if (_param[6] < 0.02f) {
            _xthr = 0.0f; // expander
        } else {
            _xthr = std::pow(10.0f, 3.0f * _param[6] - 3.0f);
            _mode = 1;
        }
        _xrat = 1.0f - std::pow(10.0f, -2.0f - 3.3f * _param[8]);
        _gatt = std::pow(10.0f, -0.002f - 3.0f * _param[7]);

        if (_rat < 0.0f && _thr < 0.1f)
            _rat *= _thr * 15.0f;

        _dry = 1.0f - _param[9];
        _trim *= _param[9]; // fx mix
    }

    float _sampleRate { 44100.0f };
    float _param[10] {};
    float _thr { 0.0f }, _rat { 1.0f }, _env { 0.0f }, _env2 { 0.0f }, _att { 0.0f }, _rel { 0.0f }, _trim { 1.0f };
    float _lthr { 0.0f }, _xthr { 0.0f }, _xrat { 0.0f }, _dry { 0.0f };
    float _genv { 0.0f }, _gatt { 0.0f };
    int _mode { 0 };
};

} // namespace mda
