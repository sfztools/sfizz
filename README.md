# sfizz

[![build actions]](https://github.com/sfztools/sfizz/actions)
[![Discord Badge Image]](https://discord.gg/3ArE9Mw)

[![SFZv1 Status Image]](https://sfztools.github.io/sfizz/development/status/opcodes/?v=1)
[![SFZv2 Status Image]](https://sfztools.github.io/sfizz/development/status/opcodes/?v=2)
[![ARIA Status Image]](https://sfztools.github.io/sfizz/development/status/opcodes/?v=aria)

SFZ parser and synth library with a C API, a JACK client and command line programs.
Please check [our website] for more details, or the [developer notes] on filters, curves, effects and resampling.

The plugins (CLAP, VST3, AU, LV2 and Pure Data) and the standalone application are in
the [sfizz-plugins] repository, which downloads this one when it is configured.

## Using sfizz

sfizz can be integrated as a library in your own program, through its C [API].
Our [releases] have the library for Windows and Mac.
The [nightly build] has the programs, such as `sfizz_render` and the debug UI, from
the development version for Linux, Windows and Mac.
On any operating system, you might prefer to build from source: see [BUILDING.md](BUILDING.md).

With [`CPM.cmake`](cmake/CPM.cmake), a CMake project can use it this way:

```cmake
project(my_plugin LANGUAGES C CXX) # Enable CXX even if your sources are C-only

include(cmake/CPM.cmake)
CPMAddPackage(
    NAME sfizz
    VERSION 1.2.3
    GITHUB_REPOSITORY sfztools/sfizz
    GIT_TAG 1.2.3 # or a commit SHA / branch
    FIND_PACKAGE_ARGUMENTS "CONFIG"
    EXCLUDE_FROM_ALL YES
)

target_link_libraries(my_plugin PRIVATE sfizz::static)
```

[BUILDING.md](BUILDING.md#3-consuming-sfizz-in-another-cmake-project) has the requirements, the other
ways to use the library (`FetchContent`, `add_subdirectory()`, `find_package` and `pkg-config`),
and advice for audio plugins.

## Contributing to sfizz

There are many things anyone can do, programming-related or music-related.
Please check out the [CONTRIBUTING] document for information about filing bug reports or feature requests,
and helping the development of sfizz.

## Donating to sfizz

sfizz is made by hobbyists in their free time, and you are never required to pay for it.
If it is useful to you and you can afford it, you can donate through our [Open Collective].
The [GOVERNANCE] file tells how the organization is governed and how donations are handled.

## Dependencies and licenses

The sfizz library has the option to be compiled against either the `dr_libs`
audio libraries, which is now the default option, or `libsndfile`.

- [dr_libs] is licensed under the MIT No Attribution license
- [libsndfile] is licensed under the GNU Lesser General Public License v2.1

With `dr_libs`, it also uses for the other formats:

- [stb_vorbis] by Sean Barrett, in the public domain or licensed under the MIT license
- [libaiff] by Marco Trillo, licensed under the MIT license
- [WavPack] by David Bryant, licensed under the BSD 3-Clause license

The sfizz library makes primary use of:

- [Abseil], licensed under the Apache License 2.0
- [SIMDe], licensed under the MIT license
- [atomic_queue] by Maxim Egorushkin, licensed under the MIT license
- [hiir] by Laurent de Soras, licensed under the WTFPL v2 license
- [KISS FFT] by Mark Borgerding, licensed under the BSD 3-Clause license
- [Surge tuning] by Paul Walker, licensed under the MIT license
- [pugixml] by Arseny Kapoulkine, licensed under the MIT license
- [cephes] by Stephen Moshier, licensed under the BSD 3-Clause license
- [cpuid] by Steinwurf ApS, licensed under the BSD 3-Clause license
- [MDA] effects by Paul Kellett, licensed under the MIT license
- [faust-libraries] by GRAME, Julius O. Smith III and Eric Tarr,
  licensed under the STK-4.3 license and a permissive variant of the LGPL license

The sfizz library also uses in some subprojects:

- [Catch2], licensed under the Boost Software License 1.0
- [benchmark], licensed under the Apache License 2.0
- [JACK], licensed under the GNU Lesser General Public License v2.1
- [cxxopts] by Jarryd Beck, licensed under the MIT license
- [fmidi] by Jean Pierre Cimalando, licensed under the Boost Software License 1.0
- [libsamplerate], licensed under the BSD 2-Clause license
- [Dear ImGui] by Omar Cornut, licensed under the MIT license
- [GLFW], licensed under the zlib license
- [miniaudio] by David Reid, in the public domain or licensed under the MIT No Attribution license


[CONTRIBUTING]:          CONTRIBUTING.md
[GOVERNANCE]:            GOVERNANCE.md
[Abseil]:                https://abseil.io/
[atomic_queue]:          https://github.com/max0x7ba/atomic_queue/
[benchmark]:             https://github.com/google/benchmark/
[Catch2]:                https://github.com/catchorg/Catch2/
[Surge tuning]:          https://surge-synth-team.org/tuning-library/
[pugixml]:               https://pugixml.org/
[cephes]:                https://www.netlib.org/cephes/
[cpuid]:                 https://github.com/steinwurf/cpuid/
[dr_libs]:               https://github.com/mackron/dr_libs/
[faust-libraries]:       https://github.com/grame-cncm/faustlibraries/
[hiir]:                  http://ldesoras.free.fr/prod.html#src_hiir
[KISS FFT]:              http://kissfft.sourceforge.net/
[JACK]:                  https://github.com/jackaudio/jack2/
[cxxopts]:               https://github.com/jarro2783/cxxopts/
[fmidi]:                 https://github.com/jpcima/fmidi/
[libsamplerate]:         http://www.mega-nerd.com/SRC/
[stb_vorbis]:            https://github.com/nothings/stb/
[libaiff]:               https://github.com/sfztools/libaiff/
[WavPack]:               https://www.wavpack.com/
[SIMDe]:                 https://github.com/simd-everywhere/simde/
[MDA]:                   https://github.com/pluginguru/mda-effects/
[sfizz-plugins]:         https://github.com/sfztools/sfizz-plugins/
[Dear ImGui]:            https://github.com/ocornut/imgui/
[GLFW]:                  https://www.glfw.org/
[miniaudio]:             https://github.com/mackron/miniaudio/
[libsndfile]:            http://www.mega-nerd.com/libsndfile/
[our website]:           https://sfztools.github.io/sfizz/
[developer notes]:       https://sfztools.github.io/sfizz-wiki/
[nightly build]:         https://github.com/sfztools/sfizz/releases?q=nightly
[releases]:              https://github.com/sfztools/sfizz/releases/
[API]:                   https://sfztools.github.io/sfizz/api/
[Open Collective]:       https://opencollective.com/sfztools
[Discord Badge Image]:   https://img.shields.io/discord/587748534321807416?label=discord&logo=discord
[build actions]:         https://github.com/sfztools/sfizz/actions/workflows/build.yml/badge.svg?branch=main
[SFZv1 Status Image]:    https://sfztools.github.io/assets/img/sfizz/badge_sfzv1.svg
[SFZv2 Status Image]:    https://sfztools.github.io/assets/img/sfizz/badge_sfzv2.svg
[ARIA Status Image]:     https://sfztools.github.io/assets/img/sfizz/badge_aria.svg
