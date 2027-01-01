# Filters

The filter design of sfizz is made after the models listed in SFZ specification.
This design is compared against other established sampler software for verification.

Filter reference:

- <https://sfzformat.com/opcodes/fil_type>
- <https://sfzformat.com/opcodes/fil2_type>

## Comparison protocol

For comparison, one can implement a SFZ using a `*noise` generator input, and observe the spectrum of the output.

For an equivalence to this noise generator, one can compile a white noise generator of 1/4 amplitude in
[Faust](https://faust.grame.fr), `sfzNoise` in `sfz_filters.dsp`:

```faust
import("stdfaust.lib");
process = no.noise : *(0.25);
```

SFZ example:

```
<region>
sample=*noise
lokey=0
hikey=127
cutoff=1000.0
fil_type=lpf_2p
fil_gain=0.0
resonance=10.0
```

## The biquad

The filters of 2, 4 or 6 poles kind are provided as biquad filters. A biquad is an IIR filter of the second order. 4-pole and 6-pole are obtained by cascading.
The other kinds are the 1-pole filters in `filters_modulable.dsp`, the pink filter, and the `_sv` types, which are state-variable
filters with the Sallen-Key topology in `sallenkey_modulable.dsp`.

The transfer function of the generic biquad is:

`H(z) = (b0 + b1*z^-1 + b2 * z^-2) / (a0 + a1 * z^-1 + a2 * z^-2)`

From this formula, the response is computed by substituting `z` for `exp(2*pi*j*f/fs)`.
The polar form of the result are the filter's amplitude and phase response.

When `H(z)` is substituted with `Y(z) / X(z)`, and then this identity applied to pass from z-domain to time domain:
`(A*X(z)*z^-N)` → `(A*x[n-N])`

It's the Direct Form I equation:

`y[n] = (1/a0) * (b0*x[n] + b1*x[n-1] + b2*x[n-2] - a1*y[n-1] - a2*y[n-2])`

Then, `a0` is factored into the equation to save an instruction in the computation:

`y[n] = (b0/a0)*x[n] + (b1/a0)*x[n-1] + (b2/a0)*x[n-2] - (a1/a0)*y[n-1] - (a2/a0)*y[n-2]`

It's the normalized form, whose 5 coefficients the Faust functions take. The filters use the transposed
Direct Form II (`fi.tf22t`), which has the same response.

### The RBJ biquad

The most frequently used biquad kind is [RBJ](https://webaudio.github.io/Audio-EQ-Cookbook/audio-eq-cookbook.html), named after initials of the author.

It has a set of formulas for calculating coefficient for various kinds of responses.

The 2-pole low-pass, high-pass, band-pass and notch, the shelves, and the equalizers use these formulas.

They are available in Faust in `maxmsp.lib`. Its version with a permissive license is copied in our source tree,
as `rbj_filters.dsp`.

The first comparisons are in [#30](https://github.com/sfztools/sfizz/issues/30).

### From the opcodes to the coefficients

The meaning of `resonance` depends on the type of filter. It is 1 by default.

| Types | `resonance` |
| ----- | ----------- |
| `lpf`, `hpf`, `bpf` and `brf` with 2, 4 or 6 poles, `brf_1p` | A gain in dB, which sets a bandwidth |
| `_sv` types | A gain in dB, which is the Q of the filter once it is linear |
| `lsh`, `hsh` | The slope of the shelf |
| `peq` | The bandwidth in octaves |
| Other 1-pole types, `pink` | Not used |

For the first ones, the reference engine doesn't take `resonance` as the Q of the RBJ formulas. It sets a bandwidth of
`sqrt(2)/Q` octaves, where `Q` is `resonance` as a linear gain, of at least 0.5 dB. The Q of the biquad comes from this bandwidth
with the correction of the cookbook for the bilinear transform, which damps the filter as the cutoff rises.
See `QRbj` in `sfz_filters.dsp`.

`peq` and the equalizers (`eqN_bw`) use the same correction for their bandwidth.
`peq` leaves the sound as it is if `resonance` is not positive.

Over some slope, which depends on the gain, a shelf has no real solution. The Q of the shelves is limited to 10 near and over it.

The cutoff has a limit relative to the sample rate: 0.39 for the biquads and the 1-pole low-pass and high-pass, 0.3 for the 1-pole
all-pass, and 0.45 for the `_sv` types.

### 1-pole filters

The low-pass and the high-pass have their pole at `p = (1 - 2*f/fs)^2`, as the reference engine:

- low-pass: `y[n] = (1-p)*x[n] + p*y[n-1]`
- high-pass: `y[n] = p*(x[n] - x[n-1]) + p*y[n-1]`

`bpf_1p` is one after the other. `brf_1p` is the same as `brf_2p`, because Sforzando does this.

### Cakewalk peak filters

In Cakewalk, this type of filter is `fil_type=bpk_2p`, and not `pkf_2p`.
Its peak gain is controlled by `resonance`, not by `fil_gain` which only exists in ARIA.
The peak is highest at `resonance=0` and attenuates for higher values. How they are related was not studied.

sfizz takes both names as `peq`, with the opcodes of ARIA.

## Implementation

The implementation of the filters is subject to the following prerequisites:

- have controls which map to the documented opcodes
- have ability to modulate frequency and resonance at a fast rate
- have stability, particularly in presence of important modulation

The sources are in the Faust language, in `src/sfizz/dsp/filters`. Their entry point is `sfz_filters.dsp`.

Faust is a specialized programming language which is able to generate optimized DSP code.

For instance, Faust is aware of some notions of variability, and adapt code generation and optimization accordingly.
It can be defined like this:

- constant: a value which never varies
- a-rate: a value which updates at the audio rate, once per frame
- k-rate: a value which updates at the control rate, once per call to the generated `compute`

When you have a filter which can modulate dynamically its response, there is potentially expensive computation involved.
For instance, formulas of RBJ biquads involve trigonometry.

To make modulation efficient as much as possible, this computation must be avoided at a-rate, but rather be made at k-rate.

For this reason, we define our filter controls as parameters, as in the sliders of a hypothetical UI, and not signals.
It's how to implement k-rate update. (even if there is no UI, Faust calls it "sliders")

```faust
cutoff = hslider("[01] Cutoff [unit:Hz] [scale:log]", 440.0, 50.0, 10000.0, 1.0) : max(1.0) : min(ma.SR * 0.45);
resonance = vslider("[02] Resonance [unit:dB]", 0.0, 0.0, 40.0, 0.1) : max(-60.0) : min(60.0);
```

Our filter corresponding to each type has a naming convention starting with "sfz".
As an example, the 2-pole lowpass is the function `sfzLpf2p`. It is 1-in, 1-out. `sfz2chLpf2p` is the same for two channels.

## Generation

The C++ code of the filters is generated from the Faust sources, and committed in `src/sfizz/gen/filters`, so that
Faust is not needed to build sfizz. After a change of a `.dsp` file, generate it again:

```bash
cmake --preset linux-test -DSFIZZ_RECOMPILE_FAUST=ON
cmake --build --preset linux-test-release
```

It needs `faust` and `rdmd`, the script runner of the D language. `cmake/SfizzFaust.cmake` calls
`scripts/faustwrap.d` for each filter in the list of `src/CMakeLists.txt`, with these options:

- `DOUBLE`: compute in double precision, which is necessary for numeric stability
- `IN_PLACE`: allow to process the buffers in place
- `PROCESS_NAME`: the function to generate from `sfz_filters.dsp`, such as `sfzLpf2p`
- `CLASS_NAME` and `SUPERCLASS_NAME`: the C++ class and its base

The first lines of a generated file give the version of Faust and its options. Use the same version,
so that the other filters don't change.

The files have the extension `.hxx`. They are not in the CMake sources: `SfzFilterImpls.hpp` includes all of them,
which permits also to inline them into their caller.

## Smoothing

When the filter is modulated, we need a form of smoothing to apply, such that a modulation never applies a too brutal change which produces a discontinuity, destabilizing the filter.

The smoothing function is a single-pole lowpass filter. Defined in `sfz_filters.dsp`, it's the function `smoothCoefs`.

There is one special consideration:

- if smoothing is applied to parameters Fc and Q, they will be varying at a-rate, and also the filter computation will also become a-rate, regardless that Fc and Q controls are k-rate, killing efficiency.
- the solution is to apply smoothing to the individual coefficients `bN` and `aN`; since biquads are normalized, hence eliminates coefficient `a0`, there is generally need for 5 smooth filters (`b0`, `b1`, `b2`, `a1`, `a2`).
In some RBJ filter types, there are some coefficients which are constant or equal to another, in this case faust will be able to eliminate and simplify as needed, so it needs less smooth filters than general case.

In Faust, the smoothing starts from 0 for all the coefficients, and as such it can cause a strange transient effect at the beginning of the filter.
To handle this in the least hacky way, there is a boolean value in the Faust filters that deactivate the smoothing.
The idea is to deactivate the smoothing, process a single empty sample with the proper parameter values, and then reactivate the smoothing.
The parameters are now set to their initial values and processing can continue with the original smoothing function.
In the wrapper, the `prepare` function call does this.

Technically, the smoothing is a 1-pole IIR filter with a time constant `tau` set at 1 ms.

Relevant discussions: [#64](https://github.com/sfztools/sfizz/pull/64) and [#70](https://github.com/sfztools/sfizz/pull/70).

## Filter wrapper

The class `sfz::Filter` in `SfzFilter.h` has all the types of filters. `FilterEq` is the same for the equalizers.

This is what is special regarding this wrapper:

- the type of filter is selected through a choice of enumerated constants;
- it holds a single filter, of the current type and number of channels, in a union which has room for any of them;
- when there is a change of type, the new filter starts with a memory of zeros, to avoid any glitches; theoretically a type change may cause discontinuity, but not in SFZ, since filter type is always fixed.
- when the filter is not subject to modulations, the function call `process` is optimal;
- when it is modulated, invoke `processModulated`. In this case, the filter updates will occur at a fixed interval of frames, `config::filterControlInterval`, to limit the frequency of updates. It's a latency-performance compromise.

## Relation of controls to SFZ opcodes

- `cutoff`: it's the opcode `cutoffN` (Hz)
- `q`: it's the opcode `resonanceN`, see [the table above](#from-the-opcodes-to-the-coefficients)
- `pksh`: it's the opcode `filN_gain` (dB), for `peq`, `lsh` and `hsh`

For `FilterEq`, they are `eqN_freq` (Hz), `eqN_bw` (octaves) and `eqN_gain` (dB).
