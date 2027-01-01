# Resampling

## Sinc interpolation

The interpolator depends on `sample_quality`, see `Voice::Impl::interpolatorForQuality()`:

| `sample_quality` | Interpolator |
| ---------------- | ------------ |
| 0                | Nearest frame |
| 1                | Linear |
| 2 (default, 10 when freewheeling) | Cubic Hermite |
| 3 to 10          | Windowed sinc with 8, 12, 16, 24, 36, 48, 60 and 72 points |

The windowed sinc method is described [there](https://ccrma.stanford.edu/~jos/lumped/Windowed_Sinc_Interpolation.html).

In the RGC sfz software, we have a number of quality settings available from a drop-down menu.  
These sinc settings are labelled: 08 12 16 24 36 48 60 72  
One can easily guess that these designate a number of points. The numbers are multiples of 4, which makes them practical for SIMD processing.

For implementation purposes, we want to precompute the sinc function in a large table.
A window must be applied to the windowed sinc, in order to squash the edges.
A Kaiser window is most appropriate, which permits to keep aliasing ripples under a determined amplitude threshold. It has a parameter `Beta`, permitting to establish a compromise: the higher `Beta`, the lower is the alias magnitude, but the selectivity of the "brick wall" filter worsens near the cutoff point.

`Beta` goes from 6 with 8 points to 10 with 72 points. The table of each interpolator has 65536 entries,
see `SincInterpolatorDetail` in `src/sfizz/Interpolators.hpp`.

## Frequency responses

[resampling_response.py](resampling_response.py) plots the kernel of an interpolator and its frequency response,
while the number of points and `Beta` are changed. It needs NumPy, SciPy, Matplotlib and Tk.
It is based on the paper `deip.pdf`, and was first published [there](https://gist.github.com/jpcima/f446ae9862965ee77b5ffa8e80882c21).
