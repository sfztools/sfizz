// -*- mode: faust; -*-

declare author "Jean Pierre Cimalando";
declare license "BSD-2-Clause";

import("stdfaust.lib");
fm = library("filters_modulable.dsp");
sk = library("sallenkey_modulable.dsp");

//==============================================================================
// Generators

// the SFZ *noise generator
sfzNoise = no.noise : *(0.25);

//==============================================================================
// Filters
// To generate a specific filter from this file, use:
//      faust2jack -double -pn sfzPeq src/sfizz/dsp/filters/sfz_filters.dsp
// and replace sfzPeq by the filter you want

// the SFZ lowpass 1-pole filter
sfzLpf1p = fm.lp1Smooth(smoothCoefs,cutoff);

// the SFZ lowpass 2-pole filter
sfzLpf2p = fm.rbjLpfSmooth(smoothCoefs,cutoffRbj,0.,QRbj);

// the SFZ lowpass 4-pole filter
sfzLpf4p = sfzLpf2p : sfzLpf2p;

// the SFZ lowpass 6-pole filter
sfzLpf6p = sfzLpf2p : sfzLpf2p : sfzLpf2p;

// the SFZ highpass 1-pole filter
sfzHpf1p = fm.hp1Smooth(smoothCoefs,cutoff);

// the SFZ highpass 2-pole filter
sfzHpf2p = fm.rbjHpfSmooth(smoothCoefs,cutoffRbj,0.,QRbj);

// the SFZ highpass 4-pole filter
sfzHpf4p = sfzHpf2p : sfzHpf2p;

// the SFZ highpass 6-pole filter
sfzHpf6p = sfzHpf2p : sfzHpf2p : sfzHpf2p;

// the SFZ bandpass 1-pole filter
sfzBpf1p = sfzLpf1p : sfzHpf1p;

// the SFZ bandpass 2-pole filter
sfzBpf2p = fm.rbjBpfSmooth(smoothCoefs,cutoffRbj,0.,QRbj);

// the SFZ bandpass 4-pole filter
//   Note: bpf_4p not in specification but here anyway
sfzBpf4p = sfzBpf2p : sfzBpf2p;

// the SFZ bandpass 6-pole filter
//   Note: bpf_6p not in specification but here anyway
sfzBpf6p = sfzBpf2p : sfzBpf2p : sfzBpf2p;

// the SFZ allpass 1-pole filter
//   Note: the 1-pole allpass coefficient a = -1 + 2*PI*f/SR requires |a| < 1
//         for stability, i.e. f < SR/PI (~0.318*SR). Clamp to 0.3*SR for margin.
sfzApf1p = fm.ap1Smooth(smoothCoefs, cutoff : min(ma.SR * 0.3));

// the SFZ notch 1-pole filter
//   Note: this thing is my invention, may not be correct.
//         in Sforzando, 1p seems implemented the same as 2p.
sfzBrf1p = _ <: (_, (sfzApf1p : sfzApf1p)) :> +;

// the SFZ notch 2-pole filter
sfzBrf2p = fm.rbjNotchSmooth(smoothCoefs,cutoffRbj,0.,QRbj);

// the SFZ pink filter
sfzPink = no.pink_filter;

// the SFZ 2-pole state-variable lowpass filter
//   Note: the Sallen-Key topology uses tan(PI*f/SR) which diverges near
//         Nyquist. Clamp to 0.45*SR to keep the coefficient bounded.
sfzLpf2pSv = sk.sallenKey2ndOrderLPF(smoothCoefs, cutoff : min(ma.SR * 0.45), Q);

// the SFZ 2-pole state-variable highpass filter
sfzHpf2pSv = sk.sallenKey2ndOrderHPF(smoothCoefs, cutoff : min(ma.SR * 0.45), Q);

// the SFZ 2-pole state-variable bandpass filter
sfzBpf2pSv = sk.sallenKey2ndOrderBPF(smoothCoefs, cutoff : min(ma.SR * 0.45), Q);

// the SFZ 2-pole state-variable notch filter
sfzBrf2pSv = _ <: (sfzLpf2pSv, sfzHpf2pSv) :> +;

// the SFZ low-shelf filter
sfzLsh = fm.smoothBiquadTf2(smoothCoefs, b0, b1, b2, a1, a2) with {
  w0 = 2*ma.PI*cutoffRbj/ma.SR;
  sinW0 = sin(w0);
  cosW0 = cos(w0);
  A = 10^(pkShGain/40);
  alpha = sinW0/2 * sqrt(max(shelfFloor, (A+1/A)*(1/shelfSlope-1)+2));
  sqrtA = sqrt(A);
  a0 = (A+1) + (A-1)*cosW0 + 2*sqrtA*alpha;
  b0 = A*((A+1) - (A-1)*cosW0 + 2*sqrtA*alpha) / a0;
  b1 = 2*A*((A-1) - (A+1)*cosW0) / a0;
  b2 = A*((A+1) - (A-1)*cosW0 - 2*sqrtA*alpha) / a0;
  a1 = -2*((A-1) + (A+1)*cosW0) / a0;
  a2 = ((A+1) + (A-1)*cosW0 - 2*sqrtA*alpha) / a0;
};

// the SFZ high-shelf filter
sfzHsh = fm.smoothBiquadTf2(smoothCoefs, b0, b1, b2, a1, a2) with {
  w0 = 2*ma.PI*cutoffRbj/ma.SR;
  sinW0 = sin(w0);
  cosW0 = cos(w0);
  A = 10^(pkShGain/40);
  alpha = sinW0/2 * sqrt(max(shelfFloor, (A+1/A)*(1/shelfSlope-1)+2));
  sqrtA = sqrt(A);
  a0 = (A+1) - (A-1)*cosW0 + 2*sqrtA*alpha;
  b0 = A*((A+1) + (A-1)*cosW0 + 2*sqrtA*alpha) / a0;
  b1 = -2*A*((A-1) + (A+1)*cosW0) / a0;
  b2 = A*((A+1) + (A-1)*cosW0 - 2*sqrtA*alpha) / a0;
  a1 = 2*((A-1) - (A+1)*cosW0) / a0;
  a2 = ((A+1) - (A-1)*cosW0 - 2*sqrtA*alpha) / a0;
};

// the SFZ peaking EQ filter
// Without a positive bandwidth, the filter leaves the sound as it is. It does so
// with a gain of 0 dB and not with a bypass, so that the smoothing of the
// coefficients also covers a bandwidth that is modulated down to 0.
sfzPeq = fm.smoothBiquadTf2(smoothCoefs, b0, b1, b2, a1, a2) with {
  w0 = 2*ma.PI*cutoffRbj/ma.SR;
  sinW0 = sin(w0);
  cosW0 = cos(w0);
  A = 10^(select2(resonance <= 0, pkShGain, 0)/40);
  alpha = sinW0 * ma.sinh(0.5*log(2)*peakBandwidth*w0/sinW0);
  denom = 1 + alpha/A;
  b0 = (1 + alpha*A)/denom;
  b1 = -2*cosW0/denom;
  b2 = (1 - alpha*A)/denom;
  a1 = -2*cosW0/denom;
  a2 = (1 - alpha/A)/denom;
};

// the SFZ equalizer band
// Coefficients are inlined (instead of using fm.rbjPeakingEqSmooth) so that
// sin(w0) and cos(w0) are each computed once and shared between the
// bandwidth-to-alpha conversion and the RBJ coefficient formulas. The faust
// compiler does not perform common subexpression elimination across the
// library function boundary, which would otherwise duplicate the sin(w0)
// call in the generated code.
sfzEqPeak = fm.smoothBiquadTf2(smoothCoefs, b0, b1, b2, a1, a2) with {
  w0 = 2*ma.PI*cutoffRbj/ma.SR;
  sinW0 = sin(w0);
  cosW0 = cos(w0);
  alpha = sinW0 * ma.sinh(0.5*log(2)*bandwidth*w0/sinW0);
  A = 10^(pkShGain/40);
  denom = 1 + alpha/A;
  b0 = (1 + alpha*A)/denom;
  b1 = -2*cosW0/denom;
  b2 = (1 - alpha*A)/denom;
  a1 = -2*cosW0/denom;
  a2 = (1 - alpha/A)/denom;
};

// the SFZ low-shelf with EQ controls
sfzEqLshelf = fm.smoothBiquadTf2(smoothCoefs, b0, b1, b2, a1, a2) with {
  w0 = 2*ma.PI*cutoffRbj/ma.SR;
  sinW0 = sin(w0);
  cosW0 = cos(w0);
  alpha = sinW0 * ma.sinh(0.5*log(2)*bandwidth*w0/sinW0);
  A = 10^(pkShGain/40);
  sqrtA = sqrt(A);
  a0 = (A+1) + (A-1)*cosW0 + 2*sqrtA*alpha;
  b0 = A*((A+1) - (A-1)*cosW0 + 2*sqrtA*alpha) / a0;
  b1 = 2*A*((A-1) - (A+1)*cosW0) / a0;
  b2 = A*((A+1) - (A-1)*cosW0 - 2*sqrtA*alpha) / a0;
  a1 = -2*((A-1) + (A+1)*cosW0) / a0;
  a2 = ((A+1) + (A-1)*cosW0 - 2*sqrtA*alpha) / a0;
};

// the SFZ high-shelf with EQ controls
sfzEqHshelf = fm.smoothBiquadTf2(smoothCoefs, b0, b1, b2, a1, a2) with {
  w0 = 2*ma.PI*cutoffRbj/ma.SR;
  sinW0 = sin(w0);
  cosW0 = cos(w0);
  alpha = sinW0 * ma.sinh(0.5*log(2)*bandwidth*w0/sinW0);
  A = 10^(pkShGain/40);
  sqrtA = sqrt(A);
  a0 = (A+1) - (A-1)*cosW0 + 2*sqrtA*alpha;
  b0 = A*((A+1) + (A-1)*cosW0 + 2*sqrtA*alpha) / a0;
  b1 = -2*A*((A-1) + (A+1)*cosW0) / a0;
  b2 = A*((A+1) + (A-1)*cosW0 - 2*sqrtA*alpha) / a0;
  a1 = 2*((A-1) - (A+1)*cosW0) / a0;
  a2 = ((A+1) - (A-1)*cosW0 - 2*sqrtA*alpha) / a0;
};

//==============================================================================
// Utility

// a common function that computes the EQ shelf parameter
sfzGetQFromSlope(slope) = 1.0/sqrt((A+1.0/A)*(1.0/S-1.0)+2.0) with {
  // note(jpc) slope is a 0-1 control that is reduced into a domain of validity,
  //   and clamped to avoid the extremes at both sides.
  S = (slope*root) : max(1e-2) : min(root-1e-2);
  A = 10^(pkShGain/40);
  root = (A*A+1)/((A-1)*(A-1)); // the root of the expression under sqrt()
};

//==============================================================================
// Filters (stereo)

sfz2chLpf1p = par(i,2,sfzLpf1p);
sfz2chLpf2p = par(i,2,sfzLpf2p);
sfz2chLpf4p = par(i,2,sfzLpf4p);
sfz2chLpf6p = par(i,2,sfzLpf6p);
sfz2chHpf1p = par(i,2,sfzHpf1p);
sfz2chHpf2p = par(i,2,sfzHpf2p);
sfz2chHpf4p = par(i,2,sfzHpf4p);
sfz2chHpf6p = par(i,2,sfzHpf6p);
sfz2chBpf1p = par(i,2,sfzBpf1p);
sfz2chBpf2p = par(i,2,sfzBpf2p);
sfz2chBpf4p = par(i,2,sfzBpf4p);
sfz2chBpf6p = par(i,2,sfzBpf6p);
sfz2chApf1p = par(i,2,sfzApf1p);
sfz2chBrf1p = par(i,2,sfzBrf1p);
sfz2chBrf2p = par(i,2,sfzBrf2p);
sfz2chPink = par(i,2,sfzPink);
sfz2chLpf2pSv = par(i,2,sfzLpf2pSv);
sfz2chHpf2pSv = par(i,2,sfzHpf2pSv);
sfz2chBpf2pSv = par(i,2,sfzBpf2pSv);
sfz2chBrf2pSv = par(i,2,sfzBrf2pSv);
sfz2chLsh = par(i,2,sfzLsh);
sfz2chHsh = par(i,2,sfzHsh);
sfz2chPeq = par(i,2,sfzPeq);
sfz2chEqPeak = par(i,2,sfzEqPeak);
sfz2chEqLshelf = par(i,2,sfzEqLshelf);
sfz2chEqHshelf = par(i,2,sfzEqHshelf);

//==============================================================================
// Filter parameters

cutoff = hslider("[01] Cutoff [unit:Hz] [scale:log]", 440.0, 50.0, 10000.0, 1.0) : max(1.0) : min(ma.SR * 0.45);
resonance = vslider("[02] Resonance [unit:dB]", 0.0, 0.0, 40.0, 0.1) : max(-60.0) : min(60.0);
Q = resonance : ba.db2linear;
shelfSlope = resonance : max(0.001);
// The slope has an upper limit that depends on the gain, over which the shelf has
// no real solution. This floor limits the Q of the shelf to 10 near and over it.
shelfFloor = 0.01;
peakBandwidth = resonance : max(0.01) : min(24.0);

// Cutoff and Q of the 2-pole low-pass, high-pass, band-pass and notch, and of
// their cascades. The reference engine sets their resonance as a bandwidth of
// sqrt(2)/Q octaves, with the correction for the bilinear transform of the RBJ
// cookbook. This damps the filter as the cutoff rises. The resonance is at
// least 0.5 dB, and the cutoff at most 0.39*SR.
cutoffRbj = cutoff : min(ma.SR * 0.39);
QRbj = 1./(2.*ma.sinh(0.5*log(2)*bw*w0/sin(w0))) with {
  w0 = 2*ma.PI*max(0,cutoffRbj)/ma.SR; // as in rbj_filters.dsp, to share sin(w0)
  bw = sqrt(2)/max(ba.db2linear(0.5),Q);
};

pkShGain = vslider("[03] Peak/shelf gain [unit:dB]", 0.0, 0.0, 40.0, 0.1) : max(-120.0) : min(60.0);
bandwidthOrSlope = vslider("[04] Bandwidth [unit:octave]", 1.0, 0.1, 10.0, 0.01);
bandwidth = bandwidthOrSlope : max(1e-2) : min(12.0);
slope = bandwidthOrSlope; // limited further down in code

// smoothing function to prevent fast changes of filter coefficients
// The basic si.smoo is a bit longish and creates strange modulation sounds
// The smoothing coefficients seem to start at 0, and thus there's a small
// time where the coefficients go e.g. from 0 to cutoff.
// smoothCoefs = si.smoo;

// The below line uses no smoothing at all. This could require smoothing in code
// done on the filter parameters rather than directly on the biquad's coefficients.
// smoothCoefs = _ ; // No smoothing applied at all

// This applies a quicker smoothing but which may render the filter unstable
smoothCoefs = si.smooth(ba.if(smoothEnable, pole, 0.0)) with {
  timeConstant = 1e-3; // time constant = 1ms
  pole = ba.tau2pole(timeConstant);
  smoothEnable = fvariable(int fSmoothEnable, <math.h>);
};
