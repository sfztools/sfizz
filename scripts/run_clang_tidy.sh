#!/bin/sh
set -eu

BUILD_DIR="${1:-build/clang-tidy}"

if [ ! -f "${BUILD_DIR}/compile_commands.json" ]; then
    cmake -S . -B "${BUILD_DIR}" \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
        -DSFIZZ_JACK=OFF \
        -DSFIZZ_RENDER=OFF \
        -DSFIZZ_TESTS=OFF \
        -DSFIZZ_SHARED=OFF
fi

clang-tidy -p "${BUILD_DIR}" \
    src/sfizz/ADSREnvelope.cpp \
    src/sfizz/Curve.cpp \
    src/sfizz/Effects.cpp \
    src/sfizz/EQPool.cpp \
    src/sfizz/FilePool.cpp \
    src/sfizz/FilterPool.cpp \
    src/sfizz/MidiState.cpp \
    src/sfizz/Opcode.cpp \
    src/sfizz/Oversampler.cpp \
    src/sfizz/Panning.cpp \
    src/sfizz/sfizz.cpp \
    src/sfizz/Region.cpp \
    src/sfizz/RegionStateful.cpp \
    src/sfizz/SIMDHelpers.cpp \
    src/sfizz/simd/HelpersSSE.cpp \
    src/sfizz/simd/HelpersAVX.cpp \
    src/sfizz/Synth.cpp \
    src/sfizz/Voice.cpp \
    src/sfizz/effects/Eq.cpp \
    src/sfizz/effects/Filter.cpp \
    src/sfizz/effects/Lofi.cpp \
    src/sfizz/effects/Nothing.cpp
