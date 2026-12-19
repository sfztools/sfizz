include(CheckCXXCompilerFlag)
include(CheckCXXSourceCompiles)

# Automatically pick up bundled offline CPM cache in release tarballs if present
if(NOT CPM_SOURCE_CACHE AND NOT DEFINED ENV{CPM_SOURCE_CACHE})
    if(EXISTS "${PROJECT_SOURCE_DIR}/external/cpm-cache")
        set(CPM_SOURCE_CACHE "${PROJECT_SOURCE_DIR}/external/cpm-cache" CACHE PATH "Bundled CPM source cache")
        message(STATUS "Using bundled CPM source cache: ${CPM_SOURCE_CACHE}")
    endif()
endif()

include(CPM)

if(SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY)
    if(NOT CPM_SOURCE_CACHE AND NOT DEFINED ENV{CPM_SOURCE_CACHE})
        message(WARNING "SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY is ON, but CPM_SOURCE_CACHE is not set.")
    endif()
    set(CPM_USE_LOCAL_PACKAGES OFF)
    set(CPM_LOCAL_PACKAGES_ONLY OFF)
elseif(SFIZZ_USE_SYSTEM_DEPS)
    set(CPM_USE_LOCAL_PACKAGES ON)
endif()

if(SFIZZ_USE_SYSTEM_GHC_FS)
    message(STATUS "SFIZZ_USE_SYSTEM_GHC_FS is deprecated and ignored (using C++17 std::filesystem).")
endif()

set(_sfizz_need_cli_deps FALSE)
if(SFIZZ_RENDER OR SFIZZ_UNRANDOMIZE OR SFIZZ_DEMOS OR SFIZZ_DEVTOOLS)
    set(_sfizz_need_cli_deps TRUE)
endif()

# CMake 3.24+ supports find_package(... GLOBAL); on 3.19-3.23 promote imported targets manually
set(_sfizz_fp_global "")
set(_sfizz_fp_config_global "CONFIG")
if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.24")
    set(_sfizz_fp_global "GLOBAL")
    set(_sfizz_fp_config_global "CONFIG GLOBAL")
endif()

function(_sfizz_promote_imported_global)
    if(CMAKE_VERSION VERSION_LESS "3.24")
        foreach(_tgt IN LISTS ARGN)
            if(TARGET "${_tgt}")
                get_target_property(_imp "${_tgt}" IMPORTED)
                if(_imp)
                    set_target_properties("${_tgt}" PROPERTIES IMPORTED_GLOBAL TRUE)
                endif()
            endif()
        endforeach()
    endif()
endfunction()

# 1. Abseil
if(NOT SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY AND SFIZZ_USE_SYSTEM_ABSEIL)
    find_package(absl CONFIG REQUIRED ${_sfizz_fp_global})
    message(STATUS "Found system Abseil libraries, version ${absl_VERSION}")
else()
    CPMAddPackage(
        NAME absl
        VERSION ""
        GITHUB_REPOSITORY abseil/abseil-cpp
        GIT_TAG 20260817.0
        FIND_PACKAGE_ARGUMENTS "${_sfizz_fp_config_global}"
        EXCLUDE_FROM_ALL YES
        SYSTEM YES
        DOWNLOAD_ONLY ${SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY}
        OPTIONS
            "BUILD_SHARED_LIBS OFF"
            "ABSL_PROPAGATE_CXX_STD ON"
            "ABSL_ENABLE_INSTALL OFF"
    )
endif()
if(NOT SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY)
    _sfizz_promote_imported_global(
        absl::algorithm
        absl::container_common
        absl::flags_parse
        absl::flat_hash_map
        absl::flat_hash_set
        absl::memory
        absl::optional
        absl::span
        absl::strings
    )
endif()

# 2. cxxopts (only needed for CLI tools/demos/devtools)
if(SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY OR _sfizz_need_cli_deps)
    if(NOT SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY AND SFIZZ_USE_SYSTEM_CXXOPTS)
        find_package(cxxopts REQUIRED)
    else()
        CPMAddPackage(
            NAME cxxopts
            VERSION ""
            GITHUB_REPOSITORY jarro2783/cxxopts
            GIT_TAG v3.3.1
            EXCLUDE_FROM_ALL YES
            SYSTEM YES
            DOWNLOAD_ONLY ${SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY}
            OPTIONS
                "CXXOPTS_BUILD_EXAMPLES OFF"
                "CXXOPTS_BUILD_TESTS OFF"
                "CXXOPTS_ENABLE_INSTALL OFF"
        )
    endif()
endif()

# 3. SIMDe
if(NOT SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY AND SFIZZ_USE_SYSTEM_SIMDE)
    find_package(SIMDE REQUIRED)
else()
    CPMAddPackage(
        NAME SIMDE
        VERSION ""
        GITHUB_REPOSITORY simd-everywhere/simde
        GIT_TAG v0.8.2
        GIT_SUBMODULES ""
        DOWNLOAD_ONLY YES
    )
    if(NOT SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY AND NOT TARGET SIMDE::SIMDE)
        add_library(SIMDE::SIMDE INTERFACE IMPORTED GLOBAL)
        set_target_properties(SIMDE::SIMDE PROPERTIES
            INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${SIMDE_SOURCE_DIR}"
            INTERFACE_INCLUDE_DIRECTORIES "${SIMDE_SOURCE_DIR}"
        )
    endif()
endif()

# 4. pugixml
if(NOT SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY AND SFIZZ_USE_SYSTEM_PUGIXML)
    find_package(pugixml QUIET ${_sfizz_fp_global})
    if(NOT TARGET pugixml::pugixml)
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(PUGIXML REQUIRED IMPORTED_TARGET GLOBAL pugixml)
        add_library(pugixml::pugixml ALIAS PkgConfig::PUGIXML)
    endif()
else()
    CPMAddPackage(
        NAME pugixml
        VERSION ""
        GITHUB_REPOSITORY zeux/pugixml
        GIT_TAG v1.15
        FIND_PACKAGE_ARGUMENTS "${_sfizz_fp_global}"
        EXCLUDE_FROM_ALL YES
        SYSTEM YES
        DOWNLOAD_ONLY ${SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY}
        OPTIONS
            "PUGIXML_BUILD_SHARED_LIBS OFF"
            "PUGIXML_INSTALL OFF"
    )
endif()
if(NOT SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY)
    _sfizz_promote_imported_global(pugixml::pugixml)
endif()

# 5. Catch2 v3 (only needed when tests are enabled)
if(SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY OR SFIZZ_TESTS)
    if(NOT SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY AND SFIZZ_USE_SYSTEM_CATCH)
        find_package(Catch2 3 REQUIRED ${_sfizz_fp_global})
    else()
        CPMAddPackage(
            NAME Catch2
            VERSION 3.0.0
            GITHUB_REPOSITORY catchorg/Catch2
            GIT_TAG v3.8.0
            FIND_PACKAGE_ARGUMENTS "${_sfizz_fp_global}"
            EXCLUDE_FROM_ALL YES
            SYSTEM YES
            DOWNLOAD_ONLY ${SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY}
            OPTIONS
                "CATCH_INSTALL_DOCS OFF"
                "CATCH_INSTALL_EXTRAS OFF"
                "CATCH_BUILD_TESTING OFF"
        )
    endif()
    if(NOT SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY)
        if(Catch2_SOURCE_DIR)
            list(APPEND CMAKE_MODULE_PATH "${Catch2_SOURCE_DIR}/extras")
        elseif(Catch2_DIR)
            list(APPEND CMAKE_MODULE_PATH "${Catch2_DIR}")
        endif()
        _sfizz_promote_imported_global(Catch2::Catch2 Catch2::Catch2WithMain)
    endif()
endif()

# 5b. sfz/tests regression suite (only needed when tests + suite are enabled)
if(SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY OR (SFIZZ_TESTS AND SFIZZ_TEST_SFZ_SUITE))
    CPMAddPackage(
        NAME sfz_tests
        VERSION ""
        GITHUB_REPOSITORY sfz/tests
        GIT_TAG master
        DOWNLOAD_ONLY YES
    )
endif()

# 6. Google Benchmark (only needed when benchmarks are enabled)
if(SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY OR SFIZZ_BENCHMARKS)
    CPMAddPackage(
        NAME benchmark
        VERSION ""
        GITHUB_REPOSITORY google/benchmark
        GIT_TAG v1.9.5
        FIND_PACKAGE_ARGUMENTS "${_sfizz_fp_global}"
        EXCLUDE_FROM_ALL YES
        SYSTEM YES
        DOWNLOAD_ONLY ${SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY}
        OPTIONS
            "BENCHMARK_ENABLE_TESTING OFF"
            "BENCHMARK_ENABLE_INSTALL OFF"
            "BENCHMARK_ENABLE_GTEST_TESTS OFF"
    )
    if(NOT SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY)
        _sfizz_promote_imported_global(benchmark::benchmark benchmark::benchmark_main)
    endif()
endif()

# 7. libsndfile (optional)
if(NOT SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY AND SFIZZ_USE_SNDFILE)
    add_library(sfizz_sndfile INTERFACE)
    add_library(sfizz::sndfile ALIAS sfizz_sndfile)
    if(MSVC)
        find_package(SndFile CONFIG REQUIRED)
        find_path(SNDFILE_INCLUDE_DIR "sndfile.hh")
        if(SNDFILE_INCLUDE_DIR)
            target_include_directories(sfizz_sndfile SYSTEM INTERFACE "${SNDFILE_INCLUDE_DIR}")
        endif()
        target_link_libraries(sfizz_sndfile INTERFACE SndFile::sndfile)
    else()
        find_package(PkgConfig REQUIRED)
        if(SFIZZ_SNDFILE_STATIC)
            pkg_check_modules(SNDFILE REQUIRED IMPORTED_TARGET GLOBAL sndfile)
            target_include_directories(sfizz_sndfile SYSTEM INTERFACE ${SNDFILE_STATIC_INCLUDE_DIRS})
            target_link_libraries(sfizz_sndfile INTERFACE ${SNDFILE_STATIC_LDFLAGS})
        else()
            pkg_check_modules(SNDFILE REQUIRED IMPORTED_TARGET GLOBAL sndfile)
            target_link_libraries(sfizz_sndfile INTERFACE PkgConfig::SNDFILE)
        endif()
    endif()
endif()

# 8. st_audiofile
if(SFIZZ_USE_SNDFILE)
    set(ST_AUDIO_FILE_USE_SNDFILE ON CACHE BOOL "" FORCE)
    set(ST_AUDIO_FILE_EXTERNAL_SNDFILE "sfizz::sndfile" CACHE STRING "" FORCE)
else()
    set(ST_AUDIO_FILE_USE_SNDFILE OFF CACHE BOOL "" FORCE)
    set(ST_AUDIO_FILE_EXTERNAL_SNDFILE "" CACHE STRING "" FORCE)
endif()
if(NOT SFIZZ_USE_SNDFILE OR SFIZZ_RENDER)
    set(ST_AUDIO_FILE_NEED_FORMATS ON CACHE BOOL "" FORCE)
else()
    set(ST_AUDIO_FILE_NEED_FORMATS OFF CACHE BOOL "" FORCE)
endif()
set(ST_AUDIO_FILE_USE_SYSTEM_WAVPACK "${SFIZZ_USE_SYSTEM_WAVPACK}" CACHE BOOL "" FORCE)
add_subdirectory("external/st_audiofile" EXCLUDE_FROM_ALL)

# Debug UI client dependencies (only needed for sfizz_ui). Kept before the
# download-only early return so SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY covers them.
if(SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY OR SFIZZ_DEBUG_UI)
    # Dear ImGui, docking branch; no upstream CMake build, the sources are
    # compiled directly by clients/ui
    CPMAddPackage(
        NAME imgui
        VERSION 1.93.1
        GITHUB_REPOSITORY ocornut/imgui
        GIT_TAG v1.93.1-docking
        DOWNLOAD_ONLY YES
    )
    # miniaudio, single-header audio I/O; the implementation TU is compiled by clients/ui
    CPMAddPackage(
        NAME miniaudio
        VERSION 0.11.26
        GITHUB_REPOSITORY mackron/miniaudio
        GIT_TAG 0.11.26
        DOWNLOAD_ONLY YES
    )
    # GLFW, windowing/input/GL context for the debug UI
    CPMAddPackage(
        NAME glfw
        VERSION 3.4
        GITHUB_REPOSITORY glfw/glfw
        GIT_TAG 3.4
        FIND_PACKAGE_ARGUMENTS "CONFIG"
        EXCLUDE_FROM_ALL YES
        SYSTEM YES
        DOWNLOAD_ONLY ${SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY}
        OPTIONS
            "GLFW_BUILD_EXAMPLES OFF"
            "GLFW_BUILD_TESTS OFF"
            "GLFW_BUILD_DOCS OFF"
            "GLFW_INSTALL OFF"
    )
endif()

if(SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY)
    return()
endif()

# System threads
find_package(Threads REQUIRED)

# SIMDe + optional OpenMP SIMD pragma support (without linking libomp/libgomp runtime)
add_library(sfizz_simde INTERFACE)
add_library(sfizz::simde ALIAS sfizz_simde)
target_link_libraries(sfizz_simde INTERFACE SIMDE::SIMDE)

if(SFIZZ_OPENMP_SIMD AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    check_cxx_compiler_flag("-fopenmp-simd" SFIZZ_HAVE_OPENMP_SIMD)
    if(SFIZZ_HAVE_OPENMP_SIMD)
        target_compile_options(sfizz_simde INTERFACE
            $<$<COMPILE_LANGUAGE:C,CXX>:-fopenmp-simd>
        )
    endif()
endif()

# Internal object-library list archived directly into sfizz_static and sfizz_shared
set(SFIZZ_INTERNAL_OBJECT_TARGETS st_audiofile)

# jsl utility library
add_library(sfizz_jsl INTERFACE)
add_library(sfizz::jsl ALIAS sfizz_jsl)
target_include_directories(sfizz_jsl SYSTEM INTERFACE "${PROJECT_SOURCE_DIR}/external/jsl/include")

# spline library
add_library(sfizz_spline OBJECT "${PROJECT_SOURCE_DIR}/external/spline/spline/spline.cpp")
add_library(sfizz::spline ALIAS sfizz_spline)
target_include_directories(sfizz_spline SYSTEM PUBLIC "${PROJECT_SOURCE_DIR}/external/spline")
list(APPEND SFIZZ_INTERNAL_OBJECT_TARGETS sfizz_spline)

# tunings library
add_library(sfizz_tunings OBJECT "${PROJECT_SOURCE_DIR}/external/tunings/src/Tunings.cpp")
add_library(sfizz::tunings ALIAS sfizz_tunings)
target_include_directories(sfizz_tunings SYSTEM PUBLIC "${PROJECT_SOURCE_DIR}/external/tunings/include")
list(APPEND SFIZZ_INTERNAL_OBJECT_TARGETS sfizz_tunings)

# hiir library
add_library(sfizz_hiir INTERFACE)
add_library(sfizz::hiir ALIAS sfizz_hiir)
target_include_directories(sfizz_hiir SYSTEM INTERFACE "${PROJECT_SOURCE_DIR}/external/hiir")

if(SFIZZ_DEVTOOLS)
    add_library(sfizz_hiir_polyphase_iir2designer STATIC EXCLUDE_FROM_ALL
        "${PROJECT_SOURCE_DIR}/external/hiir/hiir/PolyphaseIir2Designer.cpp"
    )
    add_library(sfizz::hiir_polyphase_iir2designer ALIAS sfizz_hiir_polyphase_iir2designer)
    target_link_libraries(sfizz_hiir_polyphase_iir2designer PUBLIC sfizz::hiir)
endif()

# kissfft library
if(SFIZZ_USE_SYSTEM_KISS_FFT)
    find_path(KISSFFT_INCLUDE_DIR "kiss_fft.h" PATH_SUFFIXES "kissfft")
    find_path(KISSFFTR_INCLUDE_DIR "kiss_fftr.h" PATH_SUFFIXES "kissfft")
    find_library(KISSFFT_FFTR_LIBRARY NAMES "kiss_fftr_float" "kissfft-float")
    find_library(KISSFFT_FFT_LIBRARY NAMES "kiss_fft_float" "kissfft-float")
    if(NOT KISSFFT_FFT_LIBRARY OR NOT KISSFFT_INCLUDE_DIR)
        message(FATAL_ERROR "Cannot find system kissfft")
    endif()
    add_library(sfizz_kissfft INTERFACE)
    target_include_directories(sfizz_kissfft SYSTEM INTERFACE "${KISSFFTR_INCLUDE_DIR}" "${KISSFFT_INCLUDE_DIR}")
    target_link_libraries(sfizz_kissfft INTERFACE "${KISSFFT_FFT_LIBRARY}")
    if(KISSFFT_FFTR_LIBRARY AND NOT KISSFFT_FFTR_LIBRARY STREQUAL KISSFFT_FFT_LIBRARY)
        target_link_libraries(sfizz_kissfft INTERFACE "${KISSFFT_FFTR_LIBRARY}")
    endif()
else()
    add_library(sfizz_kissfft OBJECT
        "${PROJECT_SOURCE_DIR}/external/kiss_fft/kiss_fft.c"
        "${PROJECT_SOURCE_DIR}/external/kiss_fft/kiss_fftr.c"
    )
    target_include_directories(sfizz_kissfft SYSTEM PUBLIC "${PROJECT_SOURCE_DIR}/external/kiss_fft")
    list(APPEND SFIZZ_INTERNAL_OBJECT_TARGETS sfizz_kissfft)
endif()
add_library(sfizz::kissfft ALIAS sfizz_kissfft)

# cephes library
add_library(sfizz_cephes OBJECT
    "${PROJECT_SOURCE_DIR}/external/cephes/src/chbevl.c"
    "${PROJECT_SOURCE_DIR}/external/cephes/src/i0.c"
)
add_library(sfizz::cephes ALIAS sfizz_cephes)
list(APPEND SFIZZ_INTERNAL_OBJECT_TARGETS sfizz_cephes)

# cpuid library
add_library(sfizz_cpuid OBJECT
    "${PROJECT_SOURCE_DIR}/external/cpuid/src/cpuid/cpuinfo.cpp"
    "${PROJECT_SOURCE_DIR}/external/cpuid/src/cpuid/version.cpp"
)
add_library(sfizz::cpuid ALIAS sfizz_cpuid)
target_include_directories(sfizz_cpuid
    SYSTEM PUBLIC "${PROJECT_SOURCE_DIR}/external/cpuid/src"
    PRIVATE "${PROJECT_SOURCE_DIR}/external/cpuid/platform/src"
)
list(APPEND SFIZZ_INTERNAL_OBJECT_TARGETS sfizz_cpuid)

# threadpool library
add_library(sfizz_threadpool INTERFACE)
add_library(sfizz::threadpool ALIAS sfizz_threadpool)
target_include_directories(sfizz_threadpool SYSTEM INTERFACE "${PROJECT_SOURCE_DIR}/external/threadpool")

# atomic_queue library
add_library(sfizz_atomic_queue INTERFACE)
add_library(sfizz::atomic_queue ALIAS sfizz_atomic_queue)
target_include_directories(sfizz_atomic_queue SYSTEM INTERFACE "${PROJECT_SOURCE_DIR}/external/atomic_queue/include")

# C++17 std::filesystem wrapper (only GCC < 9 needs -lstdc++fs)
add_library(sfizz_filesystem INTERFACE)
add_library(sfizz::filesystem ALIAS sfizz_filesystem)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 9.0)
    target_link_libraries(sfizz_filesystem INTERFACE stdc++fs)
endif()

# libatomic (only link -latomic on non-Apple/non-Android UNIX when 64-bit atomics require it)
add_library(sfizz_atomic INTERFACE)
add_library(sfizz::atomic ALIAS sfizz_atomic)
if(UNIX AND NOT APPLE AND NOT ANDROID)
    set(_atomic_test_src "
        #include <atomic>
        #include <cstdint>
        int main() {
            std::atomic<std::uint64_t> a{0};
            std::atomic<double> b{0.0};
            return static_cast<int>(a.load() + static_cast<std::uint64_t>(b.load()));
        }
    ")
    check_cxx_source_compiles("${_atomic_test_src}" SFIZZ_ATOMICS_WITHOUT_LIBATOMIC)
    if(NOT SFIZZ_ATOMICS_WITHOUT_LIBATOMIC)
        target_link_libraries(sfizz_atomic INTERFACE atomic)
    endif()
    unset(_atomic_test_src)
endif()

# JACK (only checked when needed)
if(SFIZZ_JACK)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(JACK REQUIRED IMPORTED_TARGET GLOBAL jack)
elseif(SFIZZ_DEMOS OR SFIZZ_DEVTOOLS)
    find_package(PkgConfig QUIET)
    if(PKG_CONFIG_FOUND)
        pkg_check_modules(JACK QUIET IMPORTED_TARGET GLOBAL jack)
    endif()
endif()
if(TARGET PkgConfig::JACK)
    add_library(sfizz_jacklib INTERFACE)
    add_library(sfizz::jack ALIAS sfizz_jacklib)
    target_link_libraries(sfizz_jacklib INTERFACE PkgConfig::JACK)
endif()

# Qt5 (optional, only for CaptureEG devtool & GUI demos)
if(SFIZZ_DEVTOOLS OR SFIZZ_DEMOS)
    find_package(Qt5 COMPONENTS Widgets QUIET)
endif()

# fmidi (only needed for sfizz_render)
if(SFIZZ_RENDER)
    add_library(sfizz_fmidi STATIC EXCLUDE_FROM_ALL
        "${PROJECT_SOURCE_DIR}/external/fmidi/sources/fmidi/fmidi.h"
        "${PROJECT_SOURCE_DIR}/external/fmidi/sources/fmidi/fmidi_mini.cpp"
    )
    add_library(sfizz::fmidi ALIAS sfizz_fmidi)
    target_include_directories(sfizz_fmidi SYSTEM PUBLIC "${PROJECT_SOURCE_DIR}/external/fmidi/sources")
    target_compile_definitions(sfizz_fmidi PUBLIC "FMIDI_STATIC=1" "FMIDI_DISABLE_DESCRIBE_API=1")
endif()

# libsamplerate (optional, only used by benchmarks)
if(SFIZZ_BENCHMARKS)
    find_package(PkgConfig QUIET)
    if(PKG_CONFIG_FOUND)
        pkg_check_modules(SAMPLERATE QUIET IMPORTED_TARGET GLOBAL samplerate)
    endif()
    if(TARGET PkgConfig::SAMPLERATE)
        add_library(sfizz_samplerate INTERFACE)
        add_library(sfizz::samplerate ALIAS sfizz_samplerate)
        target_link_libraries(sfizz_samplerate INTERFACE PkgConfig::SAMPLERATE)
    else()
        find_library(SAMPLERATE_LIBRARY "samplerate")
        find_path(SAMPLERATE_INCLUDE_DIR "samplerate.h")
        if(SAMPLERATE_LIBRARY AND SAMPLERATE_INCLUDE_DIR)
            add_library(sfizz_samplerate INTERFACE)
            add_library(sfizz::samplerate ALIAS sfizz_samplerate)
            target_include_directories(sfizz_samplerate SYSTEM INTERFACE "${SAMPLERATE_INCLUDE_DIR}")
            target_link_libraries(sfizz_samplerate INTERFACE "${SAMPLERATE_LIBRARY}")
        endif()
    endif()
endif()
