find_package(WavPack CONFIG QUIET)

if(WavPack_FOUND AND TARGET WavPack::wavpack)
    get_target_property(_wp_incs WavPack::wavpack INTERFACE_INCLUDE_DIRECTORIES)
    if(_wp_incs)
        foreach(_inc IN LISTS _wp_incs)
            if(EXISTS "${_inc}/wavpack/wavpack.h")
                set_property(TARGET WavPack::wavpack APPEND PROPERTY INTERFACE_INCLUDE_DIRECTORIES "${_inc}/wavpack")
                set_property(TARGET WavPack::wavpack APPEND PROPERTY INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${_inc}/wavpack")
            endif()
        endforeach()
    endif()
    unset(_wp_incs)
    include(FindPackageHandleStandardArgs)
    find_package_handle_standard_args(WavPack CONFIG_MODE)
    return()
endif()

find_package(PkgConfig QUIET)
if(PKG_CONFIG_FOUND)
    pkg_check_modules(PC_WAVPACK QUIET wavpack)
endif()

find_path(WAVPACK_INCLUDE_DIR
    NAMES wavpack/wavpack.h wavpack.h
    HINTS ${PC_WAVPACK_INCLUDE_DIRS}
)
find_library(WAVPACK_LIBRARY
    NAMES wavpack
    HINTS ${PC_WAVPACK_LIBRARY_DIRS}
)

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(WavPack
    REQUIRED_VARS WAVPACK_LIBRARY WAVPACK_INCLUDE_DIR
    VERSION_VAR PC_WAVPACK_VERSION
)

if(WavPack_FOUND AND NOT TARGET WavPack::wavpack)
    add_library(WavPack::wavpack UNKNOWN IMPORTED GLOBAL)
    set(_wavpack_inc "${WAVPACK_INCLUDE_DIR}")
    if(EXISTS "${WAVPACK_INCLUDE_DIR}/wavpack/wavpack.h")
        list(APPEND _wavpack_inc "${WAVPACK_INCLUDE_DIR}/wavpack")
    endif()
    set_target_properties(WavPack::wavpack PROPERTIES
        IMPORTED_LOCATION "${WAVPACK_LIBRARY}"
        INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${_wavpack_inc}"
        INTERFACE_INCLUDE_DIRECTORIES "${_wavpack_inc}"
    )
    unset(_wavpack_inc)
endif()
