cmake_minimum_required(VERSION 3.19)
project(st_audiofile LANGUAGES C)

option(ST_AUDIO_FILE_USE_SNDFILE "Use sndfile" OFF)
option(ST_AUDIO_FILE_NEED_FORMATS "Build built-in format codecs (dr_libs, libaiff, wavpack)" ON)
option(ST_AUDIO_FILE_USE_SYSTEM_WAVPACK "Use system WavPack library" OFF)
option(ST_AUDIO_FILE_BUILD_TOOLS "Build st_info command-line tool" OFF)
set(ST_AUDIO_FILE_EXTERNAL_SNDFILE "" CACHE STRING "Name of external sndfile target")

if(DEFINED SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY AND SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY)
    set(_st_download_only TRUE)
else()
    set(_st_download_only FALSE)
endif()

if(_st_download_only OR NOT ST_AUDIO_FILE_USE_SNDFILE OR ST_AUDIO_FILE_NEED_FORMATS)
    CPMAddPackage(
        NAME dr_libs
        GITHUB_REPOSITORY mackron/dr_libs
        GIT_TAG e4a7765e598e9e54dc0f520b7e4416359bee80cc
        GIT_SUBMODULES ""
        DOWNLOAD_ONLY YES
    )

    CPMAddPackage(
        NAME libaiff
        GITHUB_REPOSITORY sfztools/libaiff
        GIT_TAG 78864a4a2e769e426be8cfd78ae7f5f72e236c33
        DOWNLOAD_ONLY YES
    )

    if(NOT _st_download_only AND ST_AUDIO_FILE_USE_SYSTEM_WAVPACK)
        find_package(WavPack REQUIRED)
    else()
        set(_st_wavpack_options
            "BUILD_SHARED_LIBS OFF"
            "WAVPACK_BUILD_COOLEDIT_PLUGIN OFF"
            "WAVPACK_BUILD_PROGRAMS OFF"
            "WAVPACK_BUILD_WINAMP_PLUGIN OFF"
            "WAVPACK_ENABLE_LIBCRYPTO OFF"
            "WAVPACK_INSTALL_CMAKE_MODULE OFF"
            "WAVPACK_INSTALL_DOCS OFF"
            "WAVPACK_INSTALL_PKGCONFIG_MODULE OFF"
        )
        if((APPLE AND CMAKE_OSX_ARCHITECTURES MATCHES "arm") OR CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm|aarch64|ARM)")
            list(APPEND _st_wavpack_options "WAVPACK_ENABLE_ASM OFF")
        endif()
        CPMAddPackage(
            NAME WavPack
            VERSION ""
            GITHUB_REPOSITORY dbry/WavPack
            GIT_TAG 5.9.0
            EXCLUDE_FROM_ALL YES
            SYSTEM YES
            DOWNLOAD_ONLY ${_st_download_only}
            OPTIONS ${_st_wavpack_options}
        )
        if(NOT _st_download_only)
            if(NOT TARGET WavPack::wavpack AND TARGET wavpack)
                add_library(WavPack::wavpack ALIAS wavpack)
            endif()
            if(TARGET WavPack::wavpack)
                # Ensure wavpack.h is directly includable when found via system package
                get_target_property(_wp_incs WavPack::wavpack INTERFACE_INCLUDE_DIRECTORIES)
                if(_wp_incs)
                    foreach(_inc IN LISTS _wp_incs)
                        if(EXISTS "${_inc}/wavpack/wavpack.h")
                            set_property(TARGET WavPack::wavpack APPEND PROPERTY INTERFACE_INCLUDE_DIRECTORIES "${_inc}/wavpack")
                        endif()
                    endforeach()
                endif()
            endif()
        endif()
    endif()
endif()

if(_st_download_only)
    return()
endif()

add_library(st_audiofile OBJECT
    "src/st_audiofile.c"
    "src/st_audiofile_common.c"
    "src/st_audiofile_sndfile.c"
)
target_include_directories(st_audiofile PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")

if(NOT ST_AUDIO_FILE_USE_SNDFILE OR ST_AUDIO_FILE_NEED_FORMATS)
    add_library(st_audiofile_formats STATIC EXCLUDE_FROM_ALL
        "src/st_audiofile_libs.c"
        "src/st_audiofile_aiff.c"
        "src/st_audiofile_vorbis.c"
        "src/st_stream.c"
    )
    target_include_directories(st_audiofile_formats
        PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src"
        PUBLIC "${dr_libs_SOURCE_DIR}"
        PUBLIC "${libaiff_SOURCE_DIR}"
        PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/stb_vorbis"
    )
    target_link_libraries(st_audiofile_formats PUBLIC WavPack::wavpack)
    # libaiff breaks the strict aliasing rules when it converts the sample rate.
    # From -O2, GCC drops the writes and the sample rate ends up as 0.
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(st_audiofile_formats PRIVATE -fno-strict-aliasing)
    endif()
endif()

if(NOT ST_AUDIO_FILE_USE_SNDFILE)
    target_link_libraries(st_audiofile PUBLIC st_audiofile_formats)
else()
    target_compile_definitions(st_audiofile PUBLIC "ST_AUDIO_FILE_USE_SNDFILE=1")
    if(ST_AUDIO_FILE_EXTERNAL_SNDFILE)
        target_link_libraries(st_audiofile PUBLIC "${ST_AUDIO_FILE_EXTERNAL_SNDFILE}")
    else()
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(Sndfile REQUIRED IMPORTED_TARGET sndfile)
        target_link_libraries(st_audiofile PUBLIC PkgConfig::Sndfile)
    endif()
endif()

if(ST_AUDIO_FILE_BUILD_TOOLS)
    add_executable(st_info EXCLUDE_FROM_ALL "src/st_info.c")
    target_link_libraries(st_info PRIVATE st_audiofile)
endif()
