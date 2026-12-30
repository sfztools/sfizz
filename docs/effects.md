# Effects

What was measured of the effects of ARIA, and the models of them in [Faust](https://faust.grame.fr).
The code is in `src/sfizz/effects`.

## Disto

`disto_tone` 0-100 is the cutoff of a low pass filter, with the same formula as `reverb_tone` below.

## Reverb

- `reverb_tone` 0-100 is the cutoff of a low pass filter

The cutoff is analyzed by playing a sound in 2 instances, one with reverb_tone=100 and varying the tone of the other.
Compute Y(z)/X(z) of the two spectrums and identify the -3dB point of the magnitude.

The result is approximately `21+(0.01*reverb_tone)*108`, as a MIDI note number.

## Automatic panner

The depth control is not exactly the one of the reference, see the comments.

```faust
/**
   Auto-panner

   Frequency: same as `apan_freq`
   Phase offset: same as `apan_phase`

   Other:
     - `apan_waveform`: LFO wave number (cf. `lfoN_wave`)
     - `apan_depth`:
          0 to disable, >0 to enable (reference)
          jpc: in this implementation, depth is allowed 0-100% granularity
               to make it more meaningful

   Note:
     Reference uses a linear pan function.
     Below, logarithmic is provided but it's commented.
 */

import("stdfaust.lib");

f = hslider("[1] Frequency [unit:Hz]", 5.0, 0.01, 5.0, 0.01);
o = hslider("[2] Phase offset [unit:deg]", 180.0, 0.0, 360.0, 1.0) : *(1.0/360.0);
d = hslider("[3] Depth [unit:%]", 50, 0, 100, 1) : *(0.01);

autopan = *(panL(lfo01)), *(panR(lfo01))
with {
  // any chosen waveform with output in domain [0:1]
  calcLfo = triangle;

  // output of the overall LFO, which modulates left and right exactly opposite
  // it's the difference of 2 sub-LFO with a phase offset between them
  lfoDD = d*(calcLfo(phase1)-calcLfo(phase2)); // outputs [-d:+d]
  lfo01 = 0.5*(lfoDD+1.0); // outputs [0:1]

  // running phase of 2 synced LFO with fixed offset
  phase1 = os.lf_sawpos(f);
  phase2 = wrap(phase1+o);

  // ordinary stereo pan function (+3dB)
  //panL(x) = cos(x*(ma.PI/2.0))*sqrt(2.0);
  //panR(x) = sin(x*(ma.PI/2.0))*sqrt(2.0);

  // linear stereo pan function
  panL(x) = 2.*(1.-x);
  panR(x) = 2.*(x);

  triangle(p) = 1.-abs(2.*p-1.);
  wrap(x) = x-int(x);
};

/* Test */
process = autopan;
// process = os.osci(110.0) : *(g) <: (_, _) : autopan with {
//   g = hslider("[4] Gain adjust", 0.4, 0.1, 1.0, 0.01);
// };
```

## Bit reduction

`bitred` 0-100 sets the number of quantization steps: `steps = (1 + (100 - bitred)) * 0.75`,
and `y = round(x * steps) / steps`.

The output is computed at twice the sample rate, with the middle of the jump between two steps,
then goes through a half-band filter. It reduces the aliasing.
The reference seems to use a transition function between the steps for it, like
[PolyBLEP](http://www.martin-finke.de/blog/articles/audio-plugins-018-polyblep-oscillator/).

Figure: `bitred=99` in the reference on a sine wave of 110 Hz (green), and an early implementation with the
oversampling (red). The tiny peak between steps suggests a transition function.

![Bit reduction of the reference and with oversampling](https://user-images.githubusercontent.com/17614485/75026113-aea67f80-549c-11ea-9262-b9570ad45430.png)

## Decimation

`decim` 0-100 sets the time during which a frame is held, by an exponential fit of the reference:
`c * (pow(a, b * decim) - 1)` seconds, with `a = 1.289079`, `b = 0.1384141` and `c = 1.313298e-4`.

The aliasing is reduced as for the bit reduction.

## Phaser

sfizz doesn't have this effect. The analysis is not complete: it only has the range of the frequencies.
The filter was not matched, and the feedback not analyzed. See the comments.

```faust
/*
Dual-notch Phaser, with linear cutoff control by LFO

Note:
  `phaser_stages`: number of stages. Cascade this function as many times as
                   needed to produce the effect.
  `phaser_waveform`: wave number (same as LFO)
  `phaser_freq`: frequency of LFO which modulates the notches
  `phaser_depth`: manipulates the 2 ranges of cutoff for the notches
  `phaser_feedback`: TODO, implemented in model below but not measured
  `phaser_phase[_oncc]`: TODO, assumed to be the phase 0-1 of LFO?
*/

import("stdfaust.lib");

phaser = (+:notch1:notch2) ~ *(feedback) with {
  depth = hslider("[1] Depth [unit:%]", 50, 0, 100, 1);
  lfoFreq = hslider("[2] LFO frequency [unit:Hz]", 1.0, 0.0, 10.0, 0.01);

  feedback = 0.0; // TODO determine `phaser_feedback` in the domain 0-100

  lfo = os.lf_triangle(lfoFreq); // set any LFO waveform `phaser_waveform`

  cutoffDepth1 = 31*depth;
  cutoffMax1 = 3100.0;
  cutoffCenter1 = 1600.0;

  cutoffDepth2 = 155*depth;
  cutoffMax2 = 13400.0;
  cutoffCenter2 = 8300.0;

  //widthAdjust = hslider("[3] Width adjust", 0.5, 0.1, 10.0, 0.01);
  widthAdjust = 0.5; // arbitrary pick, not checked

  notchWidth1 = widthAdjust*cutoffDepth1;
  notchWidth2 = widthAdjust*cutoffDepth2;

  notchFreq1 = max(0,min(cutoffMax1,cutoffCenter1+lfo*cutoffDepth1));
  notchFreq2 = max(0,min(cutoffMax2,cutoffCenter2+lfo*cutoffDepth2));

  // filter pick arbitrary, could use also 1-pole allpass
  notch1 = fi.notchw(notchWidth1, notchFreq1);
  notch2 = fi.notchw(notchWidth2, notchFreq2);
};

/* Test */
process = no.noise : *(0.15) : phaser;
// process = phaser, phaser;
```
