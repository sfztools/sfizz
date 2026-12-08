# Merge multiple static library archives into TARGET_FILE in-place.
# Expected -D variables:
#   TARGET_FILE  - path to destination static library (.a / .lib)
#   LIBS_FILE    - path to file containing newline- or semicolon-separated list of static libraries to merge
#   AR_TOOL      - path to archiver (ar / llvm-ar / lib.exe)
#   RANLIB_TOOL  - optional path to ranlib
#   LIBTOOL_TOOL - optional path to Apple /usr/bin/libtool
#   MODE         - APPLE | MSVC | AR

if(NOT EXISTS "${TARGET_FILE}")
    message(FATAL_ERROR "Target archive does not exist: ${TARGET_FILE}")
endif()

file(READ "${LIBS_FILE}" _raw_libs)
string(REPLACE "\n" ";" _libs "${_raw_libs}")

set(_valid_libs)
foreach(_lib IN LISTS _libs)
    string(STRIP "${_lib}" _lib)
    if(_lib AND EXISTS "${_lib}" AND NOT _lib STREQUAL "${TARGET_FILE}")
        list(APPEND _valid_libs "${_lib}")
    endif()
endforeach()
list(REMOVE_DUPLICATES _valid_libs)

if(NOT _valid_libs)
    return()
endif()

set(_merged "${TARGET_FILE}.merged")
file(REMOVE "${_merged}")

if(MODE STREQUAL "APPLE")
    execute_process(
        COMMAND "${LIBTOOL_TOOL}" -static -no_warning_for_no_symbols -o "${_merged}" "${TARGET_FILE}" ${_valid_libs}
        RESULT_VARIABLE _res
    )
    if(NOT _res EQUAL 0)
        # Fallback without -no_warning_for_no_symbols for older cctools
        execute_process(
            COMMAND "${LIBTOOL_TOOL}" -static -o "${_merged}" "${TARGET_FILE}" ${_valid_libs}
            RESULT_VARIABLE _res
            COMMAND_ERROR_IS_FATAL ANY
        )
    endif()
elseif(MODE STREQUAL "MSVC")
    execute_process(
        COMMAND "${AR_TOOL}" /NOLOGO "/OUT:${_merged}" "${TARGET_FILE}" ${_valid_libs}
        COMMAND_ERROR_IS_FATAL ANY
    )
else()
    set(_mri_file "${TARGET_FILE}.mri")
    set(_mri_content "CREATE \"${_merged}\"\nADDLIB \"${TARGET_FILE}\"\n")
    foreach(_lib IN LISTS _valid_libs)
        string(APPEND _mri_content "ADDLIB \"${_lib}\"\n")
    endforeach()
    string(APPEND _mri_content "SAVE\nEND\n")
    file(WRITE "${_mri_file}" "${_mri_content}")

    execute_process(
        COMMAND "${AR_TOOL}" -M
        INPUT_FILE "${_mri_file}"
        OUTPUT_QUIET
        COMMAND_ERROR_IS_FATAL ANY
    )
    file(REMOVE "${_mri_file}")
    if(RANLIB_TOOL AND EXISTS "${RANLIB_TOOL}")
        execute_process(
            COMMAND "${RANLIB_TOOL}" "${_merged}"
            COMMAND_ERROR_IS_FATAL ANY
        )
    endif()
endif()

file(RENAME "${_merged}" "${TARGET_FILE}")
