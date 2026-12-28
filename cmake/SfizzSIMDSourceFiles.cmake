macro(sfizz_add_simd_sources SOURCES_VAR PREFIX)
    # Needs a macro so source file properties take effect in the caller's directory scope.
    set(_sfizz_avx_sources
        "${PREFIX}/sfizz/effects/impl/ResonantStringAVX.cpp"
        "${PREFIX}/sfizz/effects/impl/ResonantArrayAVX.cpp"
        "${PREFIX}/sfizz/simd/HelpersAVX.cpp"
    )

    list(APPEND ${SOURCES_VAR}
        "${PREFIX}/sfizz/SIMDHelpers.cpp"
        "${PREFIX}/sfizz/simd/HelpersNEON.cpp"
        "${PREFIX}/sfizz/simd/HelpersSSE.cpp"
        ${_sfizz_avx_sources}
    )

    # Enable AVX ISA only on AVX-dispatched translation units, safely supporting Apple Universal Binaries and Xcode
    if(APPLE AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        set_source_files_properties(${_sfizz_avx_sources}
            PROPERTIES COMPILE_OPTIONS "-Xarch_x86_64;-mavx;-Wno-unused-command-line-argument"
        )
    elseif(NOT EMSCRIPTEN AND PROJECT_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64|x64|X64|i.86|x86|X86)$")
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
            set_source_files_properties(${_sfizz_avx_sources}
                PROPERTIES COMPILE_OPTIONS "-mavx"
            )
        elseif(MSVC)
            set_source_files_properties(${_sfizz_avx_sources}
                PROPERTIES COMPILE_OPTIONS "/arch:AVX"
            )
        endif()
    endif()

    unset(_sfizz_avx_sources)
endmacro()
