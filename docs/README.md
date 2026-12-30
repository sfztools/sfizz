# Developer notes

How parts of the engine work, and what was measured on the other SFZ players to match them.
When a change makes one of these pages wrong, update it in the same pull request.

- [Curves](curves.md): the predefined curves, and the numbers of the others
- [Effects](effects.md): the formulas of the effects of ARIA
- [Effect routing](effect-routing.md): what reaches the output, by the opcodes of the buses
- [Filters](filters.md): their design, how their code is generated, and how to compare them
- [Resampling](resampling.md): the interpolators, by `sample_quality`

See also [BUILDING.md](../BUILDING.md), [CONTRIBUTING.md](../CONTRIBUTING.md) and [RELEASING.md](../RELEASING.md).
The website describes [how the engine is organized](https://sfztools.github.io/sfizz/engine_description/).
