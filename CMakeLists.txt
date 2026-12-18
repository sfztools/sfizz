cmake_minimum_required(VERSION 3.19)

# Set default Apple deployment targets before project() if not overridden by user/toolchain
if(NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET AND NOT DEFINED ENV{MACOSX_DEPLOYMENT_TARGET})
    if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
        set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Minimum iOS deployment version")
    elseif(NOT CMAKE_SYSTEM_NAME OR CMAKE_SYSTEM_NAME STREQUAL "Darwin")
        if(CMAKE_HOST_APPLE)
            set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Minimum macOS deployment version")
        endif()
    endif()
endif()

project(libsfizz
    LANGUAGES CXX C
    VERSION 1.2.3
)
if(NOT DEFINED PROJECT_IS_TOP_LEVEL)
    string(COMPARE EQUAL "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}" PROJECT_IS_TOP_LEVEL)
endif()
set(PROJECT_DESCRIPTION "A library to load SFZ description files and use them to render music.")
set(PROJECT_REPOSITORY https://github.com/sfztools/sfizz)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(BuildType)
include(OptionEx)

set(BUILD_TESTING OFF CACHE BOOL "Disable third-party tests [default: OFF]")

set(_sfizz_default_jack OFF)
if(PROJECT_IS_TOP_LEVEL AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT ANDROID)
    set(_sfizz_default_jack ON)
endif()

set(_sfizz_default_render OFF)
if(PROJECT_IS_TOP_LEVEL AND NOT IOS AND NOT ANDROID)
    set(_sfizz_default_render ON)
endif()

set(_sfizz_default_shared ON)
if(IOS OR NOT PROJECT_IS_TOP_LEVEL)
    set(_sfizz_default_shared OFF)
endif()

option_ex(ENABLE_LTO                       "Enable Link Time Optimization" ON)
option_ex(SFIZZ_JACK                       "Enable JACK stand-alone build" _sfizz_default_jack)
option_ex(SFIZZ_RENDER                     "Enable renderer of SMF files" _sfizz_default_render)
option_ex(SFIZZ_UNRANDOMIZE                "Enable the SFZ unrandomize tool" _sfizz_default_render)
option_ex(SFIZZ_BENCHMARKS                 "Enable benchmarks build" OFF)
option_ex(SFIZZ_TESTS                      "Enable tests build" OFF)
option_ex(SFIZZ_DEMOS                      "Enable feature demos build" OFF)
option_ex(SFIZZ_DEVTOOLS                   "Enable developer tools build" OFF)
option_ex(SFIZZ_DEBUG_UI                   "Enable the ImGui-based debug UI client" OFF)
option_ex(SFIZZ_SHARED                     "Enable shared library build" _sfizz_default_shared)
option_ex(SFIZZ_STATIC                     "Enable static library build" ON)
option_ex(SFIZZ_BUNDLED_STATIC             "Bundle static third-party dependencies into sfizz static archive" OFF)
option_ex(SFIZZ_INSTALL                    "Generate installation targets" PROJECT_IS_TOP_LEVEL)
option_ex(SFIZZ_MSVC_STATIC_RUNTIME        "Use static MSVC runtime (/MT) on Windows" OFF)
option_ex(SFIZZ_OPENMP_SIMD                "Enable OpenMP SIMD pragma vectorization" ON)
option_ex(SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY "Only download dependencies into CPM cache if needed" OFF)
option_ex(SFIZZ_USE_SNDFILE                "Enable use of the sndfile library" OFF)
option_ex(SFIZZ_SNDFILE_STATIC             "Link the sndfile library statically" OFF)
option_ex(SFIZZ_USE_SYSTEM_DEPS            "Prefer system packages for CPM dependencies" OFF)
option_ex(SFIZZ_USE_SYSTEM_ABSEIL          "Use Abseil libraries preinstalled on system" OFF)
option_ex(SFIZZ_USE_SYSTEM_SIMDE           "Use SIMDe libraries preinstalled on system" OFF)
option_ex(SFIZZ_USE_SYSTEM_KISS_FFT        "Use KISS FFT libraries preinstalled on system" OFF)
option_ex(SFIZZ_USE_SYSTEM_PUGIXML         "Use pugixml libraries preinstalled on system" OFF)
option_ex(SFIZZ_USE_SYSTEM_CXXOPTS         "Use CXXOPTS libraries preinstalled on system" OFF)
option_ex(SFIZZ_USE_SYSTEM_CATCH           "Use Catch2 v3 libraries preinstalled on system" OFF)
option_ex(SFIZZ_USE_SYSTEM_WAVPACK         "Use WavPack libraries preinstalled on system" OFF)
option_ex(SFIZZ_USE_SYSTEM_GHC_FS          "Deprecated (no-op; using C++17 std::filesystem)" OFF)
option_ex(SFIZZ_RELEASE_ASSERTS            "Forced assertions in release builds" OFF)
option_ex(SFIZZ_PROFILE_BUILD              "Profile the build time" OFF)
option_ex(SFIZZ_ASAN                       "Use address sanitizer on all sfizz targets" OFF)

# Continuous Controller count (0 to 511)
set(MIDI_CC_COUNT 512 CACHE STRING "Maximum number of managed Control Change messages")

include(SfizzConfig)
include(SfizzDeps)
if(SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY)
    message(STATUS "Dependencies downloaded; stopping because SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY is ON")
    return()
endif()
include(SfizzFaust)
include(CheckIPO)

add_subdirectory(src)
add_subdirectory(clients)

if(SFIZZ_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()

if(SFIZZ_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(SFIZZ_DEMOS)
    add_subdirectory(demos)
endif()

if(SFIZZ_DEVTOOLS)
    add_subdirectory(devtools)
endif()

show_build_info_if_needed()
