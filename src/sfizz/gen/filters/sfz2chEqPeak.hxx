#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif
/* ------------------------------------------------------------
author: "Jean Pierre Cimalando"
license: "BSD-2-Clause"
name: "sfz_filters"
Code generated with Faust 2.79.3 (https://faust.grame.fr)
Compilation options: -lang cpp -inpl -ct 1 -cn faust2chEqPeak -scn sfzFilterDsp -pn sfz2chEqPeak -es 1 -mcd 16 -mdd 1024 -mdy 33 -double -ftz 0
------------------------------------------------------------ */

#ifndef  __faust2chEqPeak_H__
#define  __faust2chEqPeak_H__

#ifndef FAUSTFLOAT
#define FAUSTFLOAT float
#endif 

/* link with : "" */
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <math.h>

#ifndef FAUSTCLASS 
#define FAUSTCLASS faust2chEqPeak
#endif

#ifdef __APPLE__ 
#define exp10f __exp10f
#define exp10 __exp10
#endif

#if defined(_WIN32)
#define RESTRICT __restrict
#else
#define RESTRICT __restrict__
#endif



//[Before:class]
class faust2chEqPeak : public sfzFilterDsp {
	//[Begin:class]

	
 private:
	
	int fSampleRate;
	double fConst0;
	double fConst1;
	FAUSTFLOAT fVslider0;
	double fConst2;
	double fConst3;
	FAUSTFLOAT fHslider0;
	double fConst4;
	FAUSTFLOAT fVslider1;
	double fConst5;
	double fRec2[2];
	double fRec3[2];
	double fRec4[2];
	double fVec0[2];
	double fVec1[2];
	double fRec5[2];
	double fVec2[2];
	double fRec1[2];
	double fRec0[2];
	double fVec3[2];
	double fVec4[2];
	double fVec5[2];
	double fRec7[2];
	double fRec6[2];
	
 public:
	faust2chEqPeak() {
	}
	

	static constexpr int getNumInputs() {
		return 2;
	}
	static constexpr int getNumOutputs() {
		return 2;
	}
	
	static void classInit(int sample_rate) {
		//[Begin:classInit]
		//[End:classInit]
	}
	
	void instanceConstants(int sample_rate) {
		//[Begin:instanceConstants]
		fSampleRate = sample_rate;
		fConst0 = double(fSampleRate);
		fConst1 = std::exp(-(1e+03 / fConst0));
		fConst2 = 0.39 * fConst0;
		fConst3 = 0.45 * fConst0;
		fConst4 = 6.283185307179586 / fConst0;
		fConst5 = 2.177586090303602 / fConst0;
		//[End:instanceConstants]
	}
	
	void instanceResetUserInterface() {
		//[Begin:instanceResetUserInterface]
		fVslider0 = FAUSTFLOAT(0.0);
		fHslider0 = FAUSTFLOAT(4.4e+02);
		fVslider1 = FAUSTFLOAT(1.0);
		//[End:instanceResetUserInterface]
	}
	
	void instanceClear() {
		//[Begin:instanceClear]
		for (int l0 = 0; l0 < 2; l0 = l0 + 1) {
			fRec2[l0] = 0.0;
		}
		for (int l1 = 0; l1 < 2; l1 = l1 + 1) {
			fRec3[l1] = 0.0;
		}
		for (int l2 = 0; l2 < 2; l2 = l2 + 1) {
			fRec4[l2] = 0.0;
		}
		for (int l3 = 0; l3 < 2; l3 = l3 + 1) {
			fVec0[l3] = 0.0;
		}
		for (int l4 = 0; l4 < 2; l4 = l4 + 1) {
			fVec1[l4] = 0.0;
		}
		for (int l5 = 0; l5 < 2; l5 = l5 + 1) {
			fRec5[l5] = 0.0;
		}
		for (int l6 = 0; l6 < 2; l6 = l6 + 1) {
			fVec2[l6] = 0.0;
		}
		for (int l7 = 0; l7 < 2; l7 = l7 + 1) {
			fRec1[l7] = 0.0;
		}
		for (int l8 = 0; l8 < 2; l8 = l8 + 1) {
			fRec0[l8] = 0.0;
		}
		for (int l9 = 0; l9 < 2; l9 = l9 + 1) {
			fVec3[l9] = 0.0;
		}
		for (int l10 = 0; l10 < 2; l10 = l10 + 1) {
			fVec4[l10] = 0.0;
		}
		for (int l11 = 0; l11 < 2; l11 = l11 + 1) {
			fVec5[l11] = 0.0;
		}
		for (int l12 = 0; l12 < 2; l12 = l12 + 1) {
			fRec7[l12] = 0.0;
		}
		for (int l13 = 0; l13 < 2; l13 = l13 + 1) {
			fRec6[l13] = 0.0;
		}
		//[End:instanceClear]
	}
	
	void init(int sample_rate) {
		//[Begin:init]
		classInit(sample_rate);
		instanceInit(sample_rate);
		//[End:init]
	}
	
	void instanceInit(int sample_rate) {
		//[Begin:instanceInit]
		instanceConstants(sample_rate);
		instanceResetUserInterface();
		instanceClear();
		//[End:instanceInit]
	}
	
	
	int getSampleRate() {
		return fSampleRate;
	}
	
	
	void compute(int count, FAUSTFLOAT const* const* inputs, FAUSTFLOAT* const* outputs) {
		//[Begin:compute]
		FAUSTFLOAT const* input0 = inputs[0];
		FAUSTFLOAT const* input1 = inputs[1];
		FAUSTFLOAT* output0 = outputs[0];
		FAUSTFLOAT* output1 = outputs[1];
		double fSlow0 = ((fSmoothEnable) ? fConst1 : 0.0);
		double fSlow1 = 1.0 - fSlow0;
		double fSlow2 = std::pow(1e+01, 0.025 * std::min<double>(6e+01, std::max<double>(-1.2e+02, double(fVslider0))));
		double fSlow3 = std::min<double>(fConst2, std::min<double>(fConst3, std::max<double>(1.0, double(fHslider0))));
		double fSlow4 = fConst4 * fSlow3;
		double fSlow5 = std::sin(fSlow4);
		double fSlow6 = fSlow5 * sinh(fConst5 * (std::min<double>(12.0, std::max<double>(0.01, double(fVslider1))) * fSlow3 / fSlow5));
		double fSlow7 = fSlow6 / fSlow2;
		double fSlow8 = fSlow7 + 1.0;
		double fSlow9 = 2.0 * (std::cos(fSlow4) / fSlow8) * fSlow1;
		double fSlow10 = (1.0 - fSlow7) / fSlow8 * fSlow1;
		double fSlow11 = fSlow6 * fSlow2;
		double fSlow12 = (1.0 - fSlow11) / fSlow8 * fSlow1;
		double fSlow13 = (fSlow11 + 1.0) / fSlow8 * fSlow1;
		for (int i0 = 0; i0 < count; i0 = i0 + 1) {
			double fTemp0 = double(input0[i0]);
			double fTemp1 = double(input1[i0]);
			fRec2[0] = fSlow0 * fRec2[1] - fSlow9;
			fRec3[0] = fSlow10 + fSlow0 * fRec3[1];
			fRec4[0] = fSlow12 + fSlow0 * fRec4[1];
			fVec0[0] = fTemp0 * fRec4[0];
			fVec1[0] = fVec0[1] - fRec3[0] * fRec0[1];
			fRec5[0] = fSlow13 + fSlow0 * fRec5[1];
			fVec2[0] = fTemp0 * fRec2[0];
			fRec1[0] = fVec2[1] + fTemp0 * fRec5[0] + fVec1[1] - fRec2[0] * fRec1[1];
			fRec0[0] = fRec1[0];
			output0[i0] = FAUSTFLOAT(fRec0[0]);
			fVec3[0] = fTemp1 * fRec4[0];
			fVec4[0] = fVec3[1] - fRec3[0] * fRec6[1];
			fVec5[0] = fTemp1 * fRec2[0];
			fRec7[0] = fVec5[1] + fTemp1 * fRec5[0] + fVec4[1] - fRec2[0] * fRec7[1];
			fRec6[0] = fRec7[0];
			output1[i0] = FAUSTFLOAT(fRec6[0]);
			fRec2[1] = fRec2[0];
			fRec3[1] = fRec3[0];
			fRec4[1] = fRec4[0];
			fVec0[1] = fVec0[0];
			fVec1[1] = fVec1[0];
			fRec5[1] = fRec5[0];
			fVec2[1] = fVec2[0];
			fRec1[1] = fRec1[0];
			fRec0[1] = fRec0[0];
			fVec3[1] = fVec3[0];
			fVec4[1] = fVec4[0];
			fVec5[1] = fVec5[0];
			fRec7[1] = fRec7[0];
			fRec6[1] = fRec6[0];
		}
		//[End:compute]
	}


    FAUSTFLOAT getCutoff() const { return fHslider0; }
    void setCutoff(FAUSTFLOAT value) { fHslider0 = value; }

    FAUSTFLOAT getPeakShelfGain() const { return fVslider0; }
    void setPeakShelfGain(FAUSTFLOAT value) { fVslider0 = value; }

    FAUSTFLOAT getBandwidth() const { return fVslider1; }
    void setBandwidth(FAUSTFLOAT value) { fVslider1 = value; }

	//[End:class]
};
//[After:class]


#endif
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#undef FAUSTFLOAT
#undef FAUSTCLASS
