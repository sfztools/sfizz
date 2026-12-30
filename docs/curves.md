# Curves

The code is in `src/sfizz/Curve.cpp`.

## Predefined curves

In the formulas, `x` is the value of the controller from 0 to 1, or `CCval/127`.

**0. linear, from 0 to 1**

`f(x)=x`

**1. bipolar, from -1 to 1 (useful for things such as tuning and panning, used by CC10 panning by default)**

`f(x)=2*x-1`

**2. linear inverted, from 1 to 0**

`f(x)=1-x`

**3. bipolar inverted, from 1 to -1**

`f(x)=1-2*x`

**4. concave (used for CC7 volume tracking and amp_veltrack)**

`f(x)=x*x`

**5. Xfin power curve**

`f(x)=pow(x, 0.5)`, as ARIA.

It is a formula for crossfades, like a typical pan formula for the right channel.
`sin(0.5*pi*x)` would be another candidate.

**6. Xfout power curve**

`f(x)=pow(1-x, 0.5)`, the opposite of the previous one.

## Curve numbers

A `<curve>` without `curve_index` takes the next index. The indices 0 to 6 are those of the
predefined curves, so that the first curve of a file has the index 7.

```
<curve> v000=0 v064=0.1 v127=1.0 // the curve at index 7
<curve> v000=0 v064=0.1 v127=0.2 // the curve at index 8
```

The opcode `curve_index` of ARIA gives the index, below 256 in sfizz.
ARIA doesn't seem to mix curves with and without it, and drops those of the other kind.
In sfizz, a `<curve>` without `curve_index` is ignored after one which has it.

## Interpolation and bounds

ARIA and Cakewalk interpolate linearly between the given values, and so does sfizz.
Without `v000` and `v127`, a curve goes from 0 to 1.

The values are not bounded in ARIA and sfizz. Cakewalk clamps them to [-1, 1].
