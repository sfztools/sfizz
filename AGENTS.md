# Agent Guidelines for `sfizz`

## Build & Integration Contracts

Before modifying CMake scripts, dependencies, compiler flags, targets, Makefiles, Dockerfiles, or CI workflows, **read [`BUILDING.md`](BUILDING.md)**.

- Respect all build, packaging, cross-compilation, and embedding avenues—as well as the minimum tool/OS floors and subproject invariants—documented in [`BUILDING.md`](BUILDING.md).
- If a change requires altering, restricting, or dropping any documented avenue or requirement, **stop and ask the user to confirm first**, and update [`BUILDING.md`](BUILDING.md) once confirmed.
- After modifying build scripts or dependencies, verify the affected paths locally using the commands in [`BUILDING.md`](BUILDING.md) (reusing `CPM_SOURCE_CACHE` and `-DFETCHCONTENT_FULLY_DISCONNECTED=ON` where applicable).
- Preserve the downstream consumption contract documented in [`BUILDING.md`](BUILDING.md#3-consuming-sfizz-in-another-cmake-project): `sfizz::static` (PIC, hidden C/C++ visibility, bundled on install), `sfizz::shared`, and `sfizz::sfizz` targets must remain usable via `CPMAddPackage` (with `FIND_PACKAGE_ARGUMENTS "CONFIG"`), `FetchContent`, `add_subdirectory()`, and `find_package(sfizz CONFIG)`.

## Coding & Real-Time Audio Rules

Follow the C++17 coding style (`.clang-format`, `.editorconfig`) and real-time audio guidelines in [`CONTRIBUTING.md`](CONTRIBUTING.md)—in particular, never allocate heap memory, throw exceptions, perform I/O, or block on locks on the real-time audio thread (`Synth::renderBlock` and MIDI event callbacks), and keep public headers (`src/sfizz.h`, `src/sfizz_message.h`) free of third-party header dependencies.

- Add a blank line after unbraced single-statement `if`, `for`, or `while` statements before any following statement (unless immediately followed by a closing `}`).
- When adding or changing a region opcode in `Region::parseOpcode()`, also update `Region::generateOpcodes()` so that the region writes it back. The round-trip test in `tests/RegionWriteT.cpp` checks this for every field that has an OSC getter.

## Tests

Read [`tests/README.md`](tests/README.md) before adding or moving a test: it maps each subject to its files. Tests of what sfizz does go through the C API, in `tests/api/`.

## Commits & Pull Requests

Do not put links to agent sessions (such as `https://claude.ai/code/session_…` or a `Claude-Session` trailer) in commit messages, pull requests or comments.
