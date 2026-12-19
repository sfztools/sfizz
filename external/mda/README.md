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

These are the 14 MDA effects bundled in the ARIA engine (per
[sfzformat.com](https://sfzformat.com/opcodes/type/)), each registered under
its `com.mda.<Name>` class ID:

| File | ARIA class ID | Description | Parameters |
|------|--------------|-------------|------------|
| `MdaAmbience.h` | `com.mda.Ambience` | Small space ambience reverb | 4 |
| `MdaBandisto.h` | `com.mda.Bandisto` | Multi-band distortion | 10 |
| `MdaCombo.h` | `com.mda.Combo` | Amp & speaker simulator | 7 |
| `MdaDegrade.h` | `com.mda.Degrade` | Sample rate / bit depth reduction | 6 |
| `MdaDelay.h` | `com.mda.Delay` | Stereo delay | 6 |
| `MdaDetune.h` | `com.mda.Detune` | Stereo detune / chorus | 4 |
| `MdaDither.h` | `com.mda.Dither` | Dither & noise shaping | 5 |
| `MdaDubDelay.h` | `com.mda.DubDelay` | Dub feedback delay | 7 |
| `MdaLeslie.h` | `com.mda.Leslie` | Leslie speaker simulator | 9 |
| `MdaLimiter.h` | `com.mda.Limiter` | Look-ahead peak limiter | 5 |
| `MdaOverdrive.h` | `com.mda.Overdrive` | Soft overdrive/distortion | 3 |
| `MdaRezFilter.h` | `com.mda.RezFilter` | Resonant filter | 10 |
| `MdaRingMod.h` | `com.mda.RingMod` | Ring modulator | 3 |
| `MdaSubSynth.h` | `com.mda.SubSynth` | Sub bass synthesizer | 6 |

## Porting notes

- **Per-instance PRNG**: `MdaDither` and `MdaRezFilter` used the C library
  `rand()` in the original (global state shared across instances). These ports
  use a per-instance xorshift32 PRNG instead. The noise is stochastic, so the
  exact sequence is not significant.
- **Combo stereo path**: the original VST code has a typo in the stereo
  processing loop (it updates the member `bufpos` instead of the local `bp`,
  so the delay buffer position never advances). This port decrements `bp`
  like the mono paths do, which is the obviously intended behavior.
- **Leslie programs**: the original has 3 programs (default/Slow/Fast). SFZ
  has no effect-program selection opcode, so only the default program's
  parameter values are used. The original's permuted VST parameter index
  mapping is preserved.
- **Buffer allocation**: all delay/buffer memory is allocated at construction
  time (load time), never in the processing loop, preserving real-time
  safety. Large delay buffers (`MdaDelay`, `MdaDubDelay`) use `std::vector`;
  small fixed buffers use `std::array`.
