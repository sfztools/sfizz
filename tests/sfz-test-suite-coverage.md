# SFZ Test Suite Coverage

This document tracks which parts of the [sfz/tests](https://github.com/sfz/tests)
regression suite (529 `.sfz` files) are covered by automated tests in sfizz,
which are intentionally skipped, and what could be implemented in the future.

Enable with `-DSFIZZ_TEST_SFZ_SUITE=ON` (requires `-DSFIZZ_TESTS=ON`).

## Tier 1 — Smoke Tests (all 529 files)

| Test | Description |
|------|-------------|
| Suite directory available | Verifies the CPM-downloaded suite is present |
| All files parse without errors | Every `.sfz` parses with zero errors via `Parser` |
| All files load into Synth | Every file loads; intentionally-empty files (0 regions) are allowed |

**Result:** 529/529 parse cleanly, 528/529 load (1 intentionally empty: `20 - nothing.sfz`).

## Tier 2 — Behavioral Tests (16 test cases)

These tests load the original `.sfz` files and assert on rendered audio,
voice counts, and sample routing — capturing the *spirit* of the original
manual listening tests.

### Covered categories

| Category | Test file(s) | What's verified |
|----------|-------------|-----------------|
| **Amp EG delay** | `13/00 - amp eg delay.sfz` | `ampeg_delay=1` silences first second |
| **Amp EG attack** | `13/01 - amp eg attack.sfz` | `ampeg_attack=1` ramps amplitude over 1s |
| **Amp EG release** | `13/04 - amp eg release.sfz` | `ampeg_release=1` fades over 1s after note off |
| **Polyphony groups** | `04/01 - polyphony.sfz` | Group polyphony limits (≤7, ≤1) |
| **One-shot** | `16/12 - one shot.sfz` | `loop_mode=one_shot` ignores note off |
| **Loop continuous** | `16/00 - loop points from mono wav.sfz` | Embedded WAV loops sustain past sample end |
| **Region select (keyboard)** | `02/00 - region select on keyboard.sfz` | `lokey`/`hikey` route to correct samples |
| **Region select (MIDI CC)** | `02/02 - region select on midi cc.sfz` | `loccN`/`hiccN` must all match |
| **Release trigger** | `03/07 - release trigger simple test.sfz` | `trigger=release_key` fires on note off |
| **Crossfade fade in** | `14/00 - fade in on cc1.sfz` | `xfin_locc1`/`xfin_hicc1` CC-controlled fade in |
| **Crossfade fade out** | `14/01 - fade out on cc1.sfz` | `xfout_locc1`/`xfout_hicc1` CC-controlled fade out |
| **Pitch keycenter** | `05/00 - pitch keycenter.sfz` | FFT verifies ~440Hz at keycenter, ~523Hz at +3 semitones |
| **Amp velocity tracking** | `12/03 - amp velo tracking.sfz` | `amp_veltrack=0` vs `=100` velocity response |
| **Amp key tracking** | `12/05 - amp key tracking.sfz` | `amp_keytrack=1` increases volume with key |
| **Exclusive groups** | `04/04 - exclusive regions bi.sfz` | `off_by` cuts voices in target group |
| **Filter cutoff (LPF)** | `08/20 - filter lpf_1p noise mono.sfz` | `cutoff_oncc1` increases RMS (more HF passes) |
| **Filter cutoff (HPF)** | `08/22 - filter hpf_1p noise mono.sfz` | `cutoff_oncc1` decreases RMS (more LF blocked) |

## Gaps — Unsupported Opcodes

These test files use opcodes that sfizz does not implement. The opcodes are
silently ignored during parsing (logged as warnings), so behavioral tests
would not meaningfully verify anything.

| Category | Files | Missing opcodes |
|----------|-------|----------------|
| **Phase** | `12/08,09,10` | `phase=normal/invert` (ARIA/Dimension Pro extension) |
| **Glide** | `19/*` (6 files) | `glide_*` opcodes (ARIA extension) |
| **Envelope follower** | `20/*` (2 files) | `egN_*` follower routing (ARIA extension) |

## Gaps — Complex Analysis Required

These categories could be tested but require sophisticated audio analysis
beyond simple RMS/FFT peak detection.

| Category | Files | Challenge |
|----------|-------|-----------|
| **LFO** (17) | 51 | Time-series modulation detection; need to verify periodic variation in pitch/filter/amp over time |
| **Flex EG** (18) | 48 | Envelope shape analysis; need to verify attack/decay/sustain/release segments of flexible EGs |
| **Filter types** (08) | ~65 remaining | Spectral analysis to distinguish lpf/hpf/bpf/brf/apf/peak/notch/comb at various pole counts; current tests only cover basic cutoff response |
| **EQ** (10) | 6 | Frequency-specific gain verification; need band-energy comparison |
| **Drive** (09) | 8 | Harmonic distortion measurement (THD); need harmonic analysis |
| **Compressor/Gate** (11) | 7 | Dynamics processing verification; need envelope tracking |
| **Effects** (15) | 3 | Requires host effect chain ( Dimension Pro specific) |
| **Decim/Bitred** (06) | 4 | Sample-rate reduction and bit-crush artifacts; need spectral analysis |
| **Noise** (07) | 10 | Noise generator characterization; need spectral flatness verification |
| **Pitch bend** (05) | ~20 remaining | Pitch wheel response; need continuous frequency tracking |

## Gaps — sfz1 Tests

The `sfz1 basic tests/` directory (145 files) covers SFZ v1 opcodes. Many
overlap with sfz2 tests already covered. The `Unsorted/` subdirectory (~100
files) is a mix of everything and would need individual triage.

## Future Implementation Ideas

### High priority
- **LFO tests**: Render time-series output, use FFT windows to detect periodic
  modulation of pitch/amplitude/filter cutoff. The `estimateDominantFrequency`
  helper can be extended to track frequency over time.
- **Filter type identification**: Render filtered noise, compute full spectrum
  via KissFFT, compare energy in low/mid/high bands to identify filter type.
- **Flex EG shape**: Render output envelope, detect segment boundaries
  (attack peak, decay knee, sustain level, release tail).

### Medium priority
- **EQ band isolation**: Render with EQ boost/cut at specific frequencies,
  compare band energy vs flat response.
- **Pitch bend range**: Send pitch wheel messages, track frequency deviation.
- **More crossfade curves**: Equal-gain vs equal-power crossfade verification.

### Low priority
- **Drive/THD**: Requires harmonic distortion analysis infrastructure.
- **Compressor/gate**: Requires envelope follower and gain computer modeling.
- **sfz1 Unsorted triage**: Manual review of ~100 files to categorize.

## Implementation Notes

- `loadSuiteFile()` injects `<control> hint_ram_based=1` to avoid disk
  streaming during fast rendering (default preload is only 8192 samples).
- `estimateDominantFrequency()` uses KissFFT with Hann windowing for
  spectral peak detection.
- `hasActiveSampleContaining()` inspects active voices' region sample
  filenames for routing verification.
- `offedOrFree()` distinguishes playing voices from those in fast release
  (needed for `off_by` exclusive group tests).
