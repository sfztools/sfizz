# MDA DSP sources (vendored)

This directory contains vendored DSP processors from Paul Kellett's **MDA**
plugin suite (Maxim Digital Audio, late-1990s freeware, open-sourced to
SourceForge in 2015).

## Source

- Upstream: [pluginguru/mda-effects](https://github.com/pluginguru/mda-effects)
  (mirror of the original SourceForge `mda-vst` package)
- Original author: Paul Kellett (Maxim Digital Audio)

## License

Dual MIT / GPLv2+ (Paul Kellett's dual grant). This project uses the **MIT**
option; see [LICENSE](LICENSE).

Only the DSP processing code is vendored here. The VST2 SDK wrapper code
(`audioeffectx.h` and friends) is **not** included due to Steinberg SDK
distribution restrictions. The DSP classes have been extracted from their VST
hosts and adapted to a standalone interface.

## Processors

| File | Registered ID | Description | Params |
|------|--------------|-------------|--------|
| `MdaAmbience.h` | `com.mda.Ambience` | Small space ambience reverb | 4 |
| `MdaBandisto.h` | `com.mda.Bandisto` | Multi-band distortion | 10 |
| `MdaBeatBox.h` | `com.mda.BeatBox` | Drum replacer | 12 |
| `MdaCombo.h` | `com.mda.Combo` | Amp & speaker simulator | 7 |
| `MdaDegrade.h` | `com.mda.Degrade` | Sample rate / bit reduction | 6 |
| `MdaDelay.h` | `com.mda.Delay` | Stereo delay | 6 |
| `MdaDeEss.h` | `com.mda.DeEss` | De-esser | 3 |
| `MdaDetune.h` | `com.mda.Detune` | Stereo detune / chorus | 4 |
| `MdaDither.h` | `com.mda.Dither` | Dither & noise shaping | 5 |
| `MdaDubDelay.h` | `com.mda.DubDelay` | Dub feedback delay | 7 |
| `MdaDynamics.h` | `com.mda.Dynamics` | Compressor / gate / limiter | 10 |
| `MdaEnvelope.h` | `com.mda.Envelope` | VCA / envelope follower | 4 |
| `MdaImage.h` | `com.mda.Image` | Stereo image / MS matrix | 6 |
| `MdaLeslie.h` | `com.mda.Leslie` | Leslie speaker simulator | 9 |
| `MdaLimiter.h` | `com.mda.Limiter` | Look-ahead peak limiter | 5 |
| `MdaLoudness.h` | `com.mda.Loudness` | Equal loudness contours | 3 |
| `MdaMultiBand.h` | `com.mda.MultiBand` | Multi-band compressor | 13 |
| `MdaOverdrive.h` | `com.mda.Overdrive` | Soft overdrive/distortion | 3 |
| `MdaRePsycho.h` | `com.mda.RePsycho` | Frequency shifter | 7 |
| `MdaRezFilter.h` | `com.mda.RezFilter` | Resonant filter | 10 |
| `MdaRingMod.h` | `com.mda.RingMod` | Ring modulator | 3 |
| `MdaRoundPan.h` | `com.mda.RoundPan` | Auto-panner | 2 |
| `MdaShepard.h` | `com.mda.Shepard` | Shepard tone generator | 3 |
| `MdaSplitter.h` | `com.mda.Splitter` | Frequency/level splitter | 7 |
| `MdaStereo.h` | `com.mda.Stereo` | Stereo simulator (Haas) | 5 |
| `MdaSubSynth.h` | `com.mda.SubSynth` | Sub bass synthesizer | 6 |
| `MdaThruZero.h` | `com.mda.ThruZero` | Thru-zero flanger | 5 |
| `MdaTracker.h` | `com.mda.Tracker` | Pitch tracker | 8 |
| `MdaTransient.h` | `com.mda.Transient` | Transient shaper | 6 |

### Not ported

- **Instruments**: `DX10`, `EPiano`, `JX10`, `Piano` (synthesizers, out of
  scope for an SFZ effect chain).
- **Vocoder family**: `Vocoder`, `TalkBox`, `VocInput` (carrier/modulator
  semantics need a sidechain input; Vocoder also has a mutex in the audio
  loop in this fork).
- **`Looplex`**: loop player built on VST `idle()` timers with RT-unsafe
  buffer reallocation.
- **`SpecMeter`**: spectrum analyzer with a hard GUI dependency.
- **`TestTone`**: signal generator that ignores its input.

## Porting notes

- **Per-instance PRNG**: `MdaDither`, `MdaRezFilter`, and `MdaBeatBox` used
  the C library `rand()` in the original (global state shared across
  instances). These ports use a per-instance xorshift32 PRNG instead. The
  noise is stochastic, so the exact sequence is not significant.
- **Combo stereo path**: the original VST code has a typo in the stereo
  processing loop (it updates the member `bufpos` instead of the local `bp`,
  so the delay buffer position never advances). This port decrements `bp`
  like the mono paths do, which is the obviously intended behavior.
- **MultiBand output mix**: the original uses the high-band gain (`tmp3`) for
  the low band as well (`a = (l * tmp3 * t1) + ...`). This port uses the
  low-band gain (`tmp1`) for the low band, matching the per-band compressor
  structure.
- **RezFilter stability**: the original allows the filter frequency
  coefficient to reach 1.3, but the integrator topology goes unstable above
  ~1.05 at high resonance (producing inf/NaN). This port caps the coefficient
  at 1.0, leaving the entire stable operating range bit-identical.
- **Programs**: `Leslie`, `Loudness`, `Splitter`, `ThruZero`, and `Detune`
  have multiple programs in the original (Detune has 3). SFZ has no
  effect-program selection opcode, so only each effect's default program
  parameter values are used. The permuted VST parameter index mappings
  (Leslie, RePsycho) are preserved, since ARIA maps CCs to VST parameter
  indices.
- **Detune defaults**: the constructor uses the reference-engine's measured
  defaults `0.40, 0.40, 0.50, 0.50`, which differ from the original VST
  program-0 values (`0.20, 0.90, 0.50, 0.50`). These are specific to Detune
  and are not generalized to other effects.
- **Reference-compatible parameter order (Limiter)**: the reference engine
  exposes the external CC order `Thresh, Output, Attack, Release, Knee`, while
  the internal VST order swaps Attack/Release (indices 2 and 3). The wrapper
  maps external to internal indices on the write path (`setCC`), so load-time
  initialization and live CC agree; `getParameter` keeps the internal order.
- **Fixed 44100 Hz derived rate**: `RezFilter` (LFO/sample-and-hold rate),
  `Combo` (`filterFreq` coefficients and `del1`/`del2` tap lengths), and
  `Degrade` (post-filter coefficient) compute their rate-dependent derived
  state at a fixed 44100 Hz regardless of the host sample rate, matching the
  reference engine. Their `setSampleRate()` therefore does not reconfigure
  derived coefficients. `DubDelay` is the exception: it keeps the actual host
  rate for its tone/LFO coefficients.
- **Degrade mono-sum path**: a single quantizer/filter state processes the mono
  sum (`left + right`) and the result is duplicated to both outputs (the older
  mono behavior), instead of two independent per-channel states.
- **DubDelay buffer scaling**: the delay buffer size is
  `floor(32766 * hostRate / 44100)` (32766 at 44.1 kHz, 35663 at 48 kHz,
  71327 at 96 kHz), matching the reference engine, instead of the original
  fixed `323766`. The delay length stays quadratic in the delay parameter.
- **Buffer allocation**: all delay/buffer memory is allocated at construction
  or in `setSampleRate()` (load time), never in the processing loop,
  preserving real-time safety. Large buffers use `std::vector`; small fixed
  buffers use `std::array`.
