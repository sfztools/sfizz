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

| File | ARIA class ID | Description |
|------|--------------|-------------|
| `MdaLimiter.h/.cpp` | `com.mda.Limiter` | Look-ahead peak limiter |
| `MdaOverdrive.h/.cpp` | `com.mda.Overdrive` | Soft overdrive/distortion |
| `MdaDetune.h/.cpp` | `com.mda.Detune` | Stereo detune / chorus |
