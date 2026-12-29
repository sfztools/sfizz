# Building and Integrating `sfizz`

This document describes all supported ways to build, package, cross-compile, and embed `libsfizz`, along with the requirements and invariants each path relies on.

---

## 1. Baseline Requirements & Platform Floors

| Requirement | Minimum Supported | Notes |
| :--- | :--- | :--- |
| **CMake** | **3.19+** (`3.21+` for `CMakePresets.json`) | Kept at `3.19` for embedded Buildroot environments (e.g. `mod-plugin-builder`) and older LTS build hosts. |
| **C++ Standard** | **C++17** | GCC 9+, Clang 10+, Apple Clang 12+, MSVC 2019 (16.x)+. Uses standard `std::filesystem`, `std::invoke`, and C++17 aligned `new`. |
| **Linux** | glibc / musl with C++17 toolchain | Optional `jack` (for `sfizz_jack`) and `libsndfile` (when `SFIZZ_USE_SNDFILE=ON`). |
| **macOS** | **10.15 (Catalina)+** | Supports native and single-pass Universal Binaries (`arm64;x86_64`). |
| **iOS** | **13.0+** | Static library target by default (`sfizz::static`); CLI clients disabled automatically. |
| **Android** | **API 24+ / NDK r22+** | Unversioned `SONAME` (`libsfizz.so`) for JNI/`System.loadLibrary`, plus bundled static `libsfizz.a`. |
| **WebAssembly** | **Emscripten 7.0.5** (the version of the CI) | Static library with SIMD and WebAssembly exceptions, with or without threads. |
| **Windows** | **Windows 10+ (MSVC x64 & x86)** | Defaults to dynamic CRT (`/MD`, `/MDd`); static CRT (`/MT`) is opt-in via `SFIZZ_MSVC_STATIC_RUNTIME=ON`. |

### Dependency Management (`CPM.cmake`)

External dependencies not vendored in `external/` (`abseil-cpp`, `SIMDE`, `pugixml`, `WavPack`, `dr_libs`, `sfztools/libaiff`, plus optional `cxxopts`, `Catch2` v3, `benchmark`, and — only when `SFIZZ_DEBUG_UI=ON` — `imgui`, `glfw`, `miniaudio`) are managed through [`cmake/CPM.cmake`](cmake/CPM.cmake). No Git submodules are required.

Set `CPM_SOURCE_CACHE` in your environment so dependencies are downloaded once and shared across all build directories:

```bash
export CPM_SOURCE_CACHE="${HOME}/.cache/CPM"
```

---

## 2. Standard Desktop Development & Tests (`CMakePresets.json`)

Presets use `Ninja Multi-Config`, allowing `Release`, `Debug`, and `RelWithDebInfo` builds to coexist in a single build directory with per-config Catch2 v3 test discovery.

### Linux
```bash
cmake --preset linux-test -DSFIZZ_JACK=ON
cmake --build --preset linux-test-release -j
ctest --preset linux-test-release -j

# Build & run Debug tests in the same tree
cmake --build --preset linux-test-debug -j --target sfizz_tests
ctest --preset linux-test-debug -j
```

### macOS (Native or Universal Binary `arm64;x86_64`)
```bash
# Universal Binary + tests
cmake --preset macos-test
cmake --build --preset macos-test-release -j
ctest --preset macos-test-release -j

# Host-arch only
cmake --preset macos
cmake --build --preset macos-release -j
```

### Windows (MSVC + Ninja, x64 or x86)
Run from a Visual Studio Developer Prompt (or after `vcvarsall.bat` / `scripts/setup-msvc.ps1` in GitHub Actions, or directly inside Visual Studio / VS Code CMake Tools):
```powershell
cmake --preset windows-x64-test
cmake --build --preset windows-x64-test-release --parallel
ctest --preset windows-x64-test-release
```
*(Use `windows-x86` / `windows-x86-test` for 32-bit `Win32` builds.)*

### Portable Programs (`linux-portable`, `macos-portable`, `windows-x64-portable`, `windows-x86-portable`)
These presets build `sfizz_render`, `sfizz_ui`, `sfizz_unrandomize`, `sfizz_importer` and `sfizz_preprocessor` so that they run without installing anything else: the C++ runtime (Visual C++ or `libstdc++`) and the dependencies are linked statically.
```bash
cmake --preset linux-portable
cmake --build --preset linux-portable-release -j
for component in render unrandomize debug-ui devtools; do
  cmake --install build/linux-portable --config Release --component $component --prefix /tmp/sfizz-programs
done
scripts/check-dependencies.sh /tmp/sfizz-programs/bin # only the libraries of the system
scripts/check-programs.sh /tmp/sfizz-programs/bin     # runs them, with the UI if CHECK_UI=1
```
On Linux, the programs need the glibc of the build machine or later. The CI builds them on AlmaLinux 8 with GCC 14, for glibc 2.28, see [`programs.yml`](.github/workflows/programs.yml). `sfizz_ui` loads the libraries for the display (X11 or Wayland), OpenGL and the audio (PulseAudio, ALSA or JACK) when it runs. `sfizz_jack` is not included, since it needs the JACK library of the system.

The CI publishes them as `sfizz-programs-<version>-<system>`:
- **Nightly builds:** each night, [`nightly.yml`](.github/workflows/nightly.yml) publishes a prerelease with a tag of its own, such as `nightly-2026-12-26-a67ec12`, if `main` changed, and deletes the previous one. It can also be started by hand, and the tag then ends with the number of the run.
- **Releases:** pushing a tag such as `1.3.0` publishes a release, with the library and the source code too. A tag with a `-`, such as `1.3.0-rc1`, publishes a prerelease. The tag must be on `main`, and match the version of `CMakeLists.txt` up to the `-`.

---

## 3. Consuming `sfizz` in Another CMake Project

Downstream CMake projects (such as `sfizz-plugins`, LV2/VST3/CLAP plugins like `prelude.lv2`, Cycling '74 Max `sfizz~`, JUCE plugins, or mobile host apps) can consume `sfizz` either directly from source (`CPM.cmake`, `FetchContent`, or `add_subdirectory()`) or from an installed package (`find_package(sfizz CONFIG)`, see [Section 7](#7-installing--consuming-libsfizz-find_package--pkg-config)).

### Choosing a Link Target (`sfizz::static` vs `sfizz::shared` vs `sfizz::sfizz`)

Public headers (`sfizz.h`, `sfizz_message.h`) have **zero** third-party header dependencies, and all CMake integration paths expose consistent `sfizz::` targets:

| Target | Linkage | When Available |
| :--- | :--- | :--- |
| **`sfizz::static`** | Always static (`libsfizz.a` / `sfizz_static.lib`) | Always (both in-tree and installed when `SFIZZ_STATIC=ON`, the default). |
| **`sfizz::shared`** | Always shared (`libsfizz.so` / `.dylib` / `sfizz.dll`) | Installed packages (default) or in-tree when `-DSFIZZ_SHARED=ON`. |
| **`sfizz::sfizz`** | **Static** in-tree; **shared** via `find_package` (falls back to static if only static is installed) | Always. |

> **Recommendation for self-contained plugins (LV2, VST3, AU, CLAP):** Link **`sfizz::static`** explicitly. That guarantees static linkage whether `sfizz` is built from source or resolved from an installed SDK, with no runtime `libsfizz.so` dependency. `sfizz` compiles all objects with `-fPIC` (`CMAKE_POSITION_INDEPENDENT_CODE=ON`) and hidden C/C++ symbol visibility (`CMAKE_C_VISIBILITY_PRESET=hidden`, `CMAKE_CXX_VISIBILITY_PRESET=hidden`, `CMAKE_VISIBILITY_INLINES_HIDDEN=ON`), so `sfizz::static` can be linked directly into plugin `MODULE`/`SHARED` libraries.

### A. Via `CPM.cmake` (`CPMAddPackage`) — Recommended without Submodules

```cmake
cmake_minimum_required(VERSION 3.19)
project(my_plugin LANGUAGES C CXX) # Enable CXX even if your plugin sources are C-only

include(cmake/CPM.cmake)

CPMAddPackage(
    NAME sfizz
    VERSION 1.2.3
    GITHUB_REPOSITORY sfztools/sfizz
    GIT_TAG 1.2.3 # or a commit SHA / branch
    FIND_PACKAGE_ARGUMENTS "CONFIG"
    EXCLUDE_FROM_ALL YES
)

add_library(my_plugin MODULE my_plugin.c)
target_link_libraries(my_plugin PRIVATE sfizz::static)
```

- **No Git submodules required:** `sfizz` reuses your project's `CPM.cmake` and `CPM_SOURCE_CACHE`.
- **Distro-friendly override:** Including `FIND_PACKAGE_ARGUMENTS "CONFIG"` lets packagers or SDK users pass `-DCPM_USE_LOCAL_PACKAGES=ON` (and optionally `-DCMAKE_PREFIX_PATH=/path/to/sfizz-sdk`) to link an already-installed `sfizz` package with zero downloads.
- **Local engine development:** Override with `-DCPM_sfizz_SOURCE=/path/to/local/sfizz` to test changes against a local checkout.
- **Customizing engine options:** Pass `OPTIONS "SFIZZ_USE_SNDFILE ON"` (etc.) inside `CPMAddPackage(...)`.

### B. Via CMake `FetchContent` (No `CPM.cmake` in the Parent Project)

```cmake
cmake_minimum_required(VERSION 3.19)
project(my_plugin LANGUAGES C CXX)

include(FetchContent)
FetchContent_Declare(
    sfizz
    GIT_REPOSITORY https://github.com/sfztools/sfizz.git
    GIT_TAG 1.2.3
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(sfizz)

add_library(my_plugin MODULE my_plugin.c)
target_link_libraries(my_plugin PRIVATE sfizz::static)
```

`sfizz` still manages its own dependencies through its bundled [`cmake/CPM.cmake`](cmake/CPM.cmake) and honors `CPM_SOURCE_CACHE`, `SFIZZ_USE_SYSTEM_DEPS=ON`, and `FETCHCONTENT_FULLY_DISCONNECTED=ON`.

### C. Via Git Submodule or Vendored Directory (`add_subdirectory()`)

```cmake
add_subdirectory(external/sfizz EXCLUDE_FROM_ALL)
target_link_libraries(my_plugin PRIVATE sfizz::static) # or sfizz::sfizz
```

Because `sfizz` itself has **no Git submodules**, a consumer using `sfizz` as a submodule only needs a shallow/non-recursive submodule for `sfizz`; its third-party dependencies come from `CPM_SOURCE_CACHE`, an unpacked release tarball's `external/cpm-cache/`, or `-DSFIZZ_USE_SYSTEM_DEPS=ON`. To override `sfizz` options, set them as cache variables before calling `add_subdirectory()`.

### Subproject Invariants (`PROJECT_IS_TOP_LEVEL == FALSE`)

Whenever `sfizz` is included via `add_subdirectory()`, `CPMAddPackage()`, or `FetchContent`:
- `SFIZZ_INSTALL`, `SFIZZ_SHARED`, `SFIZZ_JACK`, and `SFIZZ_RENDER` automatically default to `OFF` (no stray CLI executables or `install()` rules leaked into the parent project).
- `CMAKE_ARCHIVE_OUTPUT_DIRECTORY`, `CMAKE_LIBRARY_OUTPUT_DIRECTORY`, `CMAKE_RUNTIME_OUTPUT_DIRECTORY`, and `CMAKE_MSVC_RUNTIME_LIBRARY` are **not** overridden.
- Warning and target flags are scoped to `sfizz_compile_options` and never pollute sibling or parent targets.
- Transitive static dependencies (`absl`, `pugixml`, `st_audiofile_formats`, `wavpack`, `Threads::Threads`) are tracked natively by CMake, so `SFIZZ_BUNDLED_STATIC=ON` is **not** needed for in-tree CMake consumers.

### Static Linking Notes for C-Only Projects & Audio Plugins

1. **Enable `CXX` in `project(...)`:** Even if your project only compiles `.c` files against `<sfizz.h>`, `libsfizz` is a C++17 library. Always declare `project(... LANGUAGES C CXX)` (especially with `find_package(sfizz CONFIG)`) so CMake uses the C++ linker driver and links the C++ standard library (`libstdc++` / `libc++`). On Linux, linking a `MODULE` `.so` with a C-only linker can silently leave undefined `std::` symbols until `dlopen` fails in the host.
2. **Restrict exported symbols in plugin modules:** `sfizz` hides its C and C++ symbols (`CMAKE_C_VISIBILITY_PRESET=hidden`, `CMAKE_CXX_VISIBILITY_PRESET=hidden`), but weak C++ standard-library template instantiations and hand-written assembly routines (such as WavPack's x64 asm) can still appear in a static archive. When linking `sfizz::static` into a plugin binary, restrict exports to your plugin entry points so symbols cannot collide with the host or other plugins:
   - **Linux / ELF:** `target_link_options(my_plugin PRIVATE -Wl,--exclude-libs,ALL)` (or a linker version script exporting only e.g. `lv2_descriptor`).
   - **macOS:** `target_link_options(my_plugin PRIVATE -Wl,-exported_symbol,_lv2_descriptor)` (or `-Wl,-exported_symbols_list,...`).
   - **Windows (MSVC):** Export only the plugin entry point via `__declspec(dllexport)` or a `.def` file.

---

## 4. Cross-Compilation (Android, iOS & WebAssembly)

### Android (NDK / Gradle `externalNativeBuild`)
- CLI clients (`SFIZZ_RENDER`, `SFIZZ_JACK`) default to `OFF`.
- `sfizz_shared` omits `VERSION`/`SOVERSION` on Android so `DT_SONAME` is `libsfizz.so` (required by Android's Bionic linker and APK packaging).
- No files are generated inside `${PROJECT_SOURCE_DIR}`, making concurrent multi-ABI configures (`arm64-v8a`, `armeabi-v7a`, `x86_64`, `x86`) race-free.

```bash
cmake --preset android-arm64 \
  -DCMAKE_TOOLCHAIN_FILE="${ANDROID_NDK_HOME}/build/cmake/android.toolchain.cmake"
cmake --build --preset android-arm64-release -j
```

[`tests/android`](tests/android) is a small application which loads an instrument from its assets and from a documents provider. Its tests run on an emulator, that Gradle downloads the first time (API 34). They need the Android SDK, and hardware virtualization (KVM on Linux):

```bash
cd tests/android
./gradlew emulatorDebugAndroidTest
```

### iOS (`arm64` Device / Simulator)
- Uses `CMAKE_SYSTEM_NAME=iOS`, `CMAKE_OSX_DEPLOYMENT_TARGET=13.0`, and `CMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY` (avoiding code-signing errors during CMake `try_compile` checks).
- Builds a self-contained bundled static archive (`libsfizz.a`) without macOS host `/usr/local` library leakage or `.app` bundle executables.

```bash
cmake --preset ios
cmake --build --preset ios-release -j
```

### WebAssembly (Emscripten)
- Builds a self-contained bundled static archive (`libsfizz.a`). The shared library and the CLI clients default to `OFF`.
- All the objects use `-pthread -fwasm-exceptions -msimd128 -msse2`, dependencies included. The library uses threads to stream the samples, and catches exceptions when it reads tuning files.
- `sfizz::static` passes `-pthread` and `-fwasm-exceptions` to the program. Without CMake, add them yourself.
- Files are read from the [file system of Emscripten](https://emscripten.org/docs/porting/files/index.html).
- In a browser, [the page must be cross-origin isolated](https://emscripten.org/docs/porting/pthreads.html) to use threads. The CI only runs the library under Node.
- Do not block the main thread while sfizz starts its threads. The smoke tests use `-sPROXY_TO_PTHREAD` for this, see [`tests/CMakeLists.txt`](tests/CMakeLists.txt).
- The `wasm-nothreads` presets set `SFIZZ_THREADS=OFF`, for pages which cannot be isolated. Nothing uses `-pthread` then, and every sample is loaded in full as 32-bit floats: twice the size of 16-bit WAV files, and more for compressed ones. A load blocks the thread that calls it, and with it the audio if both run on the same thread. A program with threads cannot link this library.

```bash
source /path/to/emsdk/emsdk_env.sh
emcmake cmake --preset wasm
cmake --build --preset wasm-release -j

# With the smoke tests, which run under Node
emcmake cmake --preset wasm-test
cmake --build --preset wasm-test-release -j
ctest --preset wasm-test-release

# Without threads
emcmake cmake --preset wasm-nothreads-test
cmake --build --preset wasm-nothreads-test-release -j
ctest --preset wasm-nothreads-test-release
```

---

## 5. Distribution Packaging & Offline / Buildroot Builds

Distro build environments (Debian `sbuild`, Fedora `mock`, Arch `chroot`, Nix, Flatpak) and embedded builders (`mod-plugin-builder` Buildroot `$(eval $(cmake-package))`) build **without network access**. Two offline workflows are supported:

### A. Building from Official Release Source Tarballs (`sfizz-x.y.z.tar.gz`)
Release source tarballs ship a pre-populated `external/cpm-cache/` directory generated via `SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY=ON`. CMake auto-detects `${PROJECT_SOURCE_DIR}/external/cpm-cache` when `CPM_SOURCE_CACHE` is unset, allowing completely offline builds:

```bash
# How release tarballs pre-populate the cache:
cmake -S . -B build-deps \
  -DSFIZZ_DOWNLOAD_DEPENDENCIES_ONLY=ON \
  -DCPM_SOURCE_CACHE="$PWD/external/cpm-cache"

# Offline build from unpacked release tarball:
cmake -S . -B build -G Ninja -DFETCHCONTENT_FULLY_DISCONNECTED=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

### B. Building Against System Packages (`linux-system-deps` / Distro Recipes)
- `-DSFIZZ_USE_SYSTEM_DEPS=ON` sets `CPM_USE_LOCAL_PACKAGES=ON`, preferring system-installed packages via `find_package` / `pkg-config` and falling back to `CPM_SOURCE_CACHE` only for unpackaged dependencies (`dr_libs`, `sfztools/libaiff`).
- Individual `-DSFIZZ_USE_SYSTEM_<PKG>=ON` flags (`ABSEIL`, `PUGIXML`, `SIMDE`, `CXXOPTS`, `WAVPACK`, `CATCH`, `KISS_FFT`) enforce `REQUIRED` system lookup and fail loudly if a system package is missing.
- If building from a raw `git archive` tag without `external/cpm-cache` and with `SFIZZ_USE_SNDFILE=OFF`, distro recipes can supply secondary sources via `-DCPM_dr_libs_SOURCE=/path/to/dr_libs -DCPM_libaiff_SOURCE=/path/to/libaiff` (or build with `-DSFIZZ_USE_SNDFILE=ON -DSFIZZ_RENDER=OFF`, which requires neither).

```bash
cmake --preset linux-system-deps -DFETCHCONTENT_FULLY_DISCONNECTED=ON
cmake --build --preset linux-system-deps-release -j
ctest --preset linux-system-deps-release -j
```

Reference distro environments are maintained in [`docker/arch.dockerfile`](docker/arch.dockerfile), [`docker/fedora.dockerfile`](docker/fedora.dockerfile), and [`docker/ubuntu.dockerfile`](docker/ubuntu.dockerfile):

```bash
docker build -f docker/fedora.dockerfile --target ci -t sfizz-fedora-ci .
```

---

## 6. Alternate `libsndfile` Audio Backend

By default, `sfizz` uses `st_audiofile` with `dr_libs` (MIT-0), `sfztools/libaiff`, `stb_vorbis`, and `WavPack`. To link against `libsndfile` (LGPLv2.1) instead:

```bash
cmake -S . -B build/sndfile -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DSFIZZ_USE_SNDFILE=ON \
  -DSFIZZ_RENDER=OFF
cmake --build build/sndfile -j
```
*(Note: `sfizz_render` uses `st_audiofile_formats` to write WAV output; setting `SFIZZ_RENDER=OFF` alongside `SFIZZ_USE_SNDFILE=ON` completely skips `dr_libs`, `libaiff`, `WavPack`, and `cxxopts`.)*

---

## 7. Installing & Consuming `libsfizz` (`find_package` & `pkg-config`)

`cmake --install` works across Linux, macOS, Windows, iOS, and Android for shared, static, or dual builds:

```bash
cmake --install build/linux-test --config Release --prefix /tmp/sfizz-sdk
```

Installed layout exports (note: installed public headers `sfizz.h` and `sfizz_message.h` have zero third-party header dependencies):
- **CMake Config Package (`lib/cmake/sfizz/sfizzConfig.cmake`):**
  ```cmake
  project(my_app LANGUAGES C CXX) # Enable CXX even for C-only consumers when linking sfizz::static
  find_package(sfizz 1.2 CONFIG REQUIRED)
  target_link_libraries(my_app PRIVATE sfizz::static) # or sfizz::shared / sfizz::sfizz
  ```
  Pass `-DCMAKE_PREFIX_PATH=/tmp/sfizz-sdk` when `sfizz` is installed to a non-system prefix. See [Section 3](#3-consuming-sfizz-in-another-cmake-project) for target semantics (`sfizz::sfizz` aliases `sfizz::shared` when both shared and static are installed; link `sfizz::static` explicitly for guaranteed static linkage).
- **Bundled Static Archive (`libsfizz.a` / `sfizz_static.lib`):** Whenever `SFIZZ_INSTALL=ON` or `SFIZZ_BUNDLED_STATIC=ON`, in-tree static dependencies (`absl`, `pugixml`, `st_audiofile_formats`, `wavpack`) are merged directly into `libsfizz.a` / `sfizz_static.lib` so standalone consumers only link a single archive plus OS libraries (`-pthread`, `-lm`, C++ stdlib).
- **`pkg-config` (`lib/pkgconfig/sfizz.pc`):**
  ```bash
  pkg-config --cflags --libs sfizz          # shared linking
  pkg-config --cflags --static --libs sfizz # static linking flags (includes Libs.private)
  ```
  *(Note: When both `libsfizz.so`/`.dylib` and `libsfizz.a` are installed in the same `libdir`, linkers still prefer the shared library for `-lsfizz` unless you either install `sfizz` with `-DSFIZZ_SHARED=OFF`, wrap `-lsfizz` in `-Wl,-Bstatic -lsfizz -Wl,-Bdynamic`, or consume `sfizz::static` via `find_package(sfizz CONFIG)`.)*

---

## 8. Legacy GNU Make Consumers (`generic.mk`, `dpf.mk`, `rack.mk`)

For GNU Make-based plugin frameworks (DISTRHO Plugin Framework via [`dpf.mk`](dpf.mk), VCV Rack SDK via [`rack.mk`](rack.mk), or standalone Makefiles via [`generic.mk`](generic.mk)), thin Makefile shims delegate compilation and static-archive bundling to CMake via [`cmake/MakefileShim.mk`](cmake/MakefileShim.mk):

```bash
make -f generic.mk -j
# Produces self-contained static archive at ./generic-build/libsfizz.a
# Exports SFIZZ_TARGET, SFIZZ_C_FLAGS, SFIZZ_CXX_FLAGS, and SFIZZ_LINK_FLAGS
```

---

## 9. Sanitizers, Clang-Tidy & Benchmarks

```bash
# AddressSanitizer
cmake -S . -B build/asan -G "Ninja Multi-Config" -DSFIZZ_TESTS=ON -DSFIZZ_ASAN=ON
cmake --build build/asan --config RelWithDebInfo -j --target sfizz_tests
ctest --test-dir build/asan --build-config RelWithDebInfo --output-on-failure -j

# ThreadSanitizer
cmake -S . -B build/tsan -G "Ninja Multi-Config" -DSFIZZ_TESTS=ON -DSFIZZ_TSAN=ON
cmake --build build/tsan --config RelWithDebInfo -j --target sfizz_tests
ctest --test-dir build/tsan --build-config RelWithDebInfo --output-on-failure -j

# Clang-Tidy (uses CMake's generated compile_commands.json)
./scripts/run_clang_tidy.sh

# Micro-benchmarks (fetches/finds Google Benchmark)
cmake -S . -B build/bench -G Ninja -DCMAKE_BUILD_TYPE=Release -DSFIZZ_BENCHMARKS=ON
cmake --build build/bench -j --target sfizz_benchmarks
```

---

## 10. Key CMake Options Summary

| Option | Default | Description |
| :--- | :--- | :--- |
| `SFIZZ_SHARED` | `ON` (`OFF` on iOS, WebAssembly or subproject) | Build `libsfizz` shared library (`sfizz::shared`). |
| `SFIZZ_STATIC` | `ON` | Build `libsfizz` static library (`sfizz::static`). |
| `SFIZZ_BUNDLED_STATIC` | `OFF` (auto-enabled on `SFIZZ_INSTALL`) | Merge in-tree static dependencies into `libsfizz.a` / `sfizz_static.lib`. |
| `SFIZZ_INSTALL` | `${PROJECT_IS_TOP_LEVEL}` | Register `cmake --install` rules for libraries, headers, CMake config, and `sfizz.pc`. |
| `SFIZZ_JACK` | `ON` on top-level desktop Linux | Build `sfizz_jack` standalone JACK client. |
| `SFIZZ_RENDER` | `ON` on top-level desktop OSes | Build `sfizz_render` SMF-to-WAV CLI renderer. |
| `SFIZZ_DEBUG_UI` | `OFF` | Build `sfizz_ui`, a standalone ImGui/GLFW/miniaudio debug UI (fetches `imgui`, `glfw`, `miniaudio` via CPM). |
| `SFIZZ_DEVTOOLS` | `OFF` | Build the developer tools, such as `sfizz_importer` and `sfizz_preprocessor`. |
| `SFIZZ_TESTS` | `OFF` | Build Catch2 v3 unit test suite (`sfizz_tests`, which also builds `sfizz_api_tests` for the tests of the public API, or only the smoke tests `sfizz_wasm_tests` on WebAssembly). |
| `SFIZZ_TEST_SFZ_SUITE` | `OFF` | Download [sfz/tests](https://github.com/sfz/tests) via CPM and run parse/load smoke tests over all 529 `.sfz` files (requires `SFIZZ_TESTS`). |
| `SFIZZ_BENCHMARKS` | `OFF` | Build Google Benchmark suite (`sfizz_benchmarks`). |
| `SFIZZ_DEMOS` | `OFF` | Build feature demos (CLI demos always; GUI demos when `Qt5`/`JACK` are available). |
| `SFIZZ_THREADS` | `ON` | Stream the samples from background threads. When `OFF`, the library starts no threads and loads every sample in full. |
| `SFIZZ_USE_SNDFILE` | `OFF` | Use `libsndfile` instead of built-in `dr_libs`/`libaiff`/`WavPack` codecs. |
| `SFIZZ_USE_SYSTEM_DEPS` | `OFF` | Prefer system packages via `CPM_USE_LOCAL_PACKAGES` before falling back to CPM. |
| `SFIZZ_USE_SYSTEM_<PKG>` | `OFF` | Force system package (`REQUIRED`) for `ABSEIL`, `SIMDE`, `PUGIXML`, `CXXOPTS`, `CATCH`, `WAVPACK`, `KISS_FFT`. |
| `SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY` | `OFF` | Populate `CPM_SOURCE_CACHE` with all dependencies and exit configure early. |
| `SFIZZ_MSVC_STATIC_RUNTIME` | `OFF` | Link static MSVC runtime (`/MT`, `/MTd`) on Windows instead of default `/MD`. |
| `ENABLE_LTO` | `ON` | Enable Link-Time Optimization on Release binaries/shared libraries. |
| `SFIZZ_ASAN` | `OFF` | Instrument targets with AddressSanitizer. |
| `SFIZZ_TSAN` | `OFF` | Instrument targets with ThreadSanitizer. |
