include(CMakeDependentOption)
include(CheckCCompilerFlag)
include(CheckCXXCompilerFlag)
include(GNUInstallDirs)

# Require at least C++17 while respecting higher standards set by a parent project
if(NOT DEFINED CMAKE_CXX_STANDARD OR CMAKE_CXX_STANDARD LESS 17)
    set(CMAKE_CXX_STANDARD 17)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT DEFINED CMAKE_CXX_EXTENSIONS)
    set(CMAKE_CXX_EXTENSIONS OFF)
endif()
if(NOT DEFINED CMAKE_C_STANDARD)
    set(CMAKE_C_STANDARD 99)
endif()

set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

if(PROJECT_IS_TOP_LEVEL)
    set(PROJECT_IS_MAIN TRUE)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
    set(CMAKE_SKIP_INSTALL_ALL_DEPENDENCY TRUE)
else()
    set(PROJECT_IS_MAIN FALSE)
endif()

if(MSVC AND SFIZZ_MSVC_STATIC_RUNTIME)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    # Abseil ignores the variable above, and has its own option
    set(ABSL_MSVC_STATIC_RUNTIME ON CACHE BOOL "" FORCE)
endif()

if(SFIZZ_ASAN AND SFIZZ_TSAN)
    message(FATAL_ERROR "SFIZZ_ASAN and SFIZZ_TSAN cannot be enabled at the same time")
endif()

# Instrument in-tree dependencies as well when ASan or TSan is explicitly enabled
if(SFIZZ_ASAN)
    add_compile_options(
        "$<$<COMPILE_LANGUAGE:C,CXX>:-fsanitize=address>"
        "$<$<COMPILE_LANGUAGE:C,CXX>:-fno-omit-frame-pointer>"
    )
    add_link_options(
        "$<$<LINK_LANGUAGE:C,CXX>:-fsanitize=address>"
        "$<$<LINK_LANGUAGE:C,CXX>:-fno-omit-frame-pointer>"
    )
endif()

if(SFIZZ_TSAN)
    add_compile_options(
        "$<$<COMPILE_LANGUAGE:C,CXX>:-fsanitize=thread>"
        "$<$<COMPILE_LANGUAGE:C,CXX>:-fno-omit-frame-pointer>"
    )
    add_link_options(
        "$<$<LINK_LANGUAGE:C,CXX>:-fsanitize=thread>"
        "$<$<LINK_LANGUAGE:C,CXX>:-fno-omit-frame-pointer>"
    )
endif()

# WebAssembly: the threads, the exceptions and the SIMD flags must be the same in
# all the objects, dependencies included. The hash tables of Abseil, for instance,
# are not the same with and without SSE2.
if(EMSCRIPTEN)
    add_compile_options(-fwasm-exceptions -msimd128 -msse2)
    add_link_options(-fwasm-exceptions)
    if(SFIZZ_THREADS)
        add_compile_options(-pthread)
        add_link_options(-pthread)
    endif()
endif()

# Optional libc++ switch on non-Apple/non-Android Clang builds
cmake_dependent_option(USE_LIBCPP "Use libc++ with clang" "${APPLE}"
    "CMAKE_CXX_COMPILER_ID MATCHES Clang;NOT ANDROID" OFF)
if(USE_LIBCPP AND NOT APPLE AND NOT ANDROID)
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-stdlib=libc++>)
    add_link_options(-stdlib=libc++)
endif()

# Determine descriptive target architecture string
if(MSVC AND MSVC_CXX_ARCHITECTURE_ID)
    set(PROJECT_SYSTEM_PROCESSOR "${MSVC_CXX_ARCHITECTURE_ID}")
elseif(APPLE AND CMAKE_OSX_ARCHITECTURES)
    string(JOIN ";" PROJECT_SYSTEM_PROCESSOR ${CMAKE_OSX_ARCHITECTURES})
else()
    set(PROJECT_SYSTEM_PROCESSOR "${CMAKE_SYSTEM_PROCESSOR}")
endif()

# Scoped compile options target applied only to sfizz targets (never leaked to CPM third-party deps)
add_library(sfizz_compile_options INTERFACE)
add_library(sfizz::compile_options ALIAS sfizz_compile_options)

target_compile_definitions(sfizz_compile_options INTERFACE
    "SFIZZ_MIDI_CC_COUNT=${MIDI_CC_COUNT}"
    "SFIZZ_THREADS=$<BOOL:${SFIZZ_THREADS}>"
)

if(SFIZZ_PROFILE_BUILD)
    check_c_compiler_flag("-ftime-trace" SFIZZ_HAVE_CFLAG_FTIME_TRACE)
    check_cxx_compiler_flag("-ftime-trace" SFIZZ_HAVE_CXXFLAG_FTIME_TRACE)
    if(SFIZZ_HAVE_CFLAG_FTIME_TRACE)
        target_compile_options(sfizz_compile_options INTERFACE "$<$<COMPILE_LANGUAGE:C>:-ftime-trace>")
    endif()
    if(SFIZZ_HAVE_CXXFLAG_FTIME_TRACE)
        target_compile_options(sfizz_compile_options INTERFACE "$<$<COMPILE_LANGUAGE:CXX>:-ftime-trace>")
    endif()
endif()

if(MSVC)
    target_compile_options(sfizz_compile_options INTERFACE
        $<$<COMPILE_LANGUAGE:C,CXX>:/utf-8;/Zc:__cplusplus>
    )
endif()

if(WIN32)
    target_compile_definitions(sfizz_compile_options INTERFACE
        _USE_MATH_DEFINES
        NOMINMAX
    )
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    foreach(_flag -Wall -Wextra -Wno-multichar -Werror=return-type)
        string(MAKE_C_IDENTIFIER "SFIZZ_HAVE_WARN${_flag}" _flag_var)
        check_cxx_compiler_flag("${_flag}" "${_flag_var}")
        if(${_flag_var})
            target_compile_options(sfizz_compile_options INTERFACE
                "$<$<COMPILE_LANGUAGE:C,CXX>:${_flag}>"
            )
        endif()
    endforeach()
    unset(_flag)
    unset(_flag_var)

    # 32-bit x86 needs explicit SSE2; 32-bit ARMv7 needs explicit NEON (never pass on 64-bit arm64/aarch64 or Apple universal builds)
    if(NOT APPLE)
        if(PROJECT_SYSTEM_PROCESSOR MATCHES "^(i.86|x86|X86)$")
            target_compile_options(sfizz_compile_options INTERFACE -msse2)
        elseif(PROJECT_SYSTEM_PROCESSOR MATCHES "^(armv7|arm)" AND NOT PROJECT_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64)")
            target_compile_options(sfizz_compile_options INTERFACE -mfpu=neon)
            if(NOT ANDROID)
                target_compile_options(sfizz_compile_options INTERFACE -mfloat-abi=hard)
            endif()
        endif()
    endif()
endif()

function(sfizz_enable_fast_math NAME)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options("${NAME}" PRIVATE "-ffast-math" "-fno-finite-math-only")
    elseif(MSVC)
        target_compile_options("${NAME}" PRIVATE "/fp:fast")
    endif()
endfunction()

function(sfizz_enable_release_asserts NAME)
    if(SFIZZ_RELEASE_ASSERTS)
        target_compile_definitions("${NAME}" PUBLIC
            "SFIZZ_ENABLE_RELEASE_ASSERT=1"
            "SFIZZ_ENABLE_RELEASE_DBG=1"
        )
    endif()
endfunction()

function(show_build_info_if_needed)
    if(PROJECT_IS_TOP_LEVEL)
        message(STATUS "
Project name:                  ${PROJECT_NAME}
Target system:                 ${CMAKE_SYSTEM_NAME}
C++ standard version:          ${CMAKE_CXX_STANDARD}
Build type:                    ${CMAKE_BUILD_TYPE}
Build processor:               ${PROJECT_SYSTEM_PROCESSOR}
Build using LTO:               ${ENABLE_LTO}
Build shared library:          ${SFIZZ_SHARED}
Build static library:          ${SFIZZ_STATIC} (bundled: ${SFIZZ_BUNDLED_STATIC})
Install targets enabled:       ${SFIZZ_INSTALL}
Build JACK stand-alone client: ${SFIZZ_JACK}
Build render client:           ${SFIZZ_RENDER}
Build benchmarks:              ${SFIZZ_BENCHMARKS}
Build tests:                   ${SFIZZ_TESTS}
Build demos:                   ${SFIZZ_DEMOS}
Build devtools:                ${SFIZZ_DEVTOOLS}

Use threads:                   ${SFIZZ_THREADS}
Use sndfile:                   ${SFIZZ_USE_SNDFILE} (static: ${SFIZZ_SNDFILE_STATIC})
Use ASAN:                      ${SFIZZ_ASAN}
Use TSAN:                      ${SFIZZ_TSAN}
Prefer system dependencies:    ${SFIZZ_USE_SYSTEM_DEPS} (CPM_USE_LOCAL_PACKAGES=${CPM_USE_LOCAL_PACKAGES})
Use system abseil-cpp:         ${SFIZZ_USE_SYSTEM_ABSEIL}
Use system catch2:             ${SFIZZ_USE_SYSTEM_CATCH}
Use system cxxopts:            ${SFIZZ_USE_SYSTEM_CXXOPTS}
Use system kiss-fft:           ${SFIZZ_USE_SYSTEM_KISS_FFT}
Use system pugixml:            ${SFIZZ_USE_SYSTEM_PUGIXML}
Use system simde:              ${SFIZZ_USE_SYSTEM_SIMDE}
Use system wavpack:            ${SFIZZ_USE_SYSTEM_WAVPACK}
Install prefix:                ${CMAKE_INSTALL_PREFIX}
")
    endif()
endfunction()
