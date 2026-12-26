include(CMakePackageConfigHelpers)
include(BundleStaticLibrary)

set(FAUST_FILES
    sfizz/dsp/filters/filters_modulable.dsp
    sfizz/dsp/filters/rbj_filters.dsp
    sfizz/dsp/filters/sallenkey_modulable.dsp
    sfizz/dsp/filters/sfz_filters.dsp
    sfizz/effects/dsp/limiter.dsp
    sfizz/effects/dsp/resonant_string.dsp
    sfizz/effects/dsp/compressor.dsp
    sfizz/effects/dsp/gate.dsp
    sfizz/effects/dsp/disto_stage.dsp
    sfizz/effects/dsp/fverb.dsp)
source_group("Faust Files" FILES ${FAUST_FILES})

set(SFIZZ_HEADERS
    sfizz/ADSREnvelope.h
    sfizz/AudioBuffer.h
    sfizz/AudioReader.h
    sfizz/AudioSpan.h
    sfizz/BeatClock.h
    sfizz/Buffer.h
    sfizz/BufferPool.h
    sfizz/CCMap.h
    sfizz/Config.h
    sfizz/Curve.h
    sfizz/Filesystem.h
    sfizz/utility/Debug.h
    sfizz/utility/FileWatch.h
    sfizz/utility/Handoff.h
    sfizz/utility/LeakDetector.h
    sfizz/utility/Macros.h
    sfizz/utility/MemoryHelpers.h
    sfizz/utility/NumericId.h
    sfizz/utility/StringViewHelpers.h
    sfizz/utility/SwapAndPop.h
    sfizz/utility/Timing.h
    sfizz/modulations/ModId.h
    sfizz/modulations/ModKey.h
    sfizz/modulations/ModKeyHash.h
    sfizz/modulations/ModMatrix.h
    sfizz/modulations/ModGenerator.h
    sfizz/modulations/sources/ADSREnvelope.h
    sfizz/modulations/sources/ChannelAftertouch.h
    sfizz/modulations/sources/PolyAftertouch.h
    sfizz/modulations/sources/Controller.h
    sfizz/modulations/sources/FlexEnvelope.h
    sfizz/modulations/sources/LFO.h
    sfizz/effects/impl/ResonantArray.h
    sfizz/effects/impl/ResonantArrayAVX.h
    sfizz/effects/impl/ResonantArraySSE.h
    sfizz/effects/impl/ResonantString.h
    sfizz/effects/impl/ResonantStringAVX.h
    sfizz/effects/impl/ResonantStringSSE.h
    sfizz/effects/Apan.h
    sfizz/effects/Compressor.h
    sfizz/effects/Disto.h
    sfizz/effects/Eq.h
    sfizz/effects/Filter.h
    sfizz/effects/Fverb.h
    sfizz/effects/Gain.h
    sfizz/effects/Gate.h
    sfizz/effects/Limiter.h
    sfizz/effects/Lofi.h
    sfizz/effects/MdaEffect.h
    sfizz/effects/Nothing.h
    sfizz/effects/Rectify.h
    sfizz/effects/Strings.h
    sfizz/effects/Width.h
    sfizz/Effects.h
    sfizz/EGDescription.h
    sfizz/EQDescription.h
    sfizz/EQPool.h
    sfizz/FileId.h
    sfizz/FileMetadata.h
    sfizz/FilePool.h
    sfizz/FilterDescription.h
    sfizz/FilterPool.h
    sfizz/FlexEGDescription.h
    sfizz/FlexEnvelope.h
    sfizz/HistoricalBuffer.h
    sfizz/Interpolators.h
    sfizz/Interpolators.hpp
    sfizz/Layer.h
    sfizz/LFO.h
    sfizz/LFOCommon.h
    sfizz/LFOCommon.hpp
    sfizz/LFODescription.h
    sfizz/Logger.h
    sfizz/LoggerMixin.h
    sfizz/MathHelpers.h
    sfizz/Metronome.h
    sfizz/MidiState.h
    sfizz/ModifierHelpers.h
    sfizz/OnePoleFilter.h
    sfizz/Panning.h
    sfizz/PolyphonyGroup.h
    sfizz/PowerFollower.h
    sfizz/railsback/2-1.h
    sfizz/railsback/4-1.h
    sfizz/railsback/4-2.h
    sfizz/Region.h
    sfizz/RegionStateful.h
    sfizz/RegionSet.h
    sfizz/Resources.h
    sfizz/RTSemaphore.h
    sfizz/ScopedFTZ.h
    sfizz/SfzFilter.h
    sfizz/SfzFilterImpls.hpp
    sfizz/simd/Common.h
    sfizz/simd/HelpersAVX.h
    sfizz/simd/HelpersScalar.h
    sfizz/simd/HelpersSSE.h
    sfizz/SIMDConfig.h
    sfizz/SIMDHelpers.h
    sfizz/SisterVoiceRing.h
    sfizz/Smoothers.h
    sfizz/Synth.h
    sfizz/SynthConfig.h
    sfizz/Activations.h
    sfizz/Instrument.h
    sfizz/InstrumentLoader.h
    sfizz/LabelTable.h
    sfizz/Tuning.h
    sfizz/Voice.h
    sfizz/VoiceManager.h
    sfizz/VoiceStealing.h
    sfizz/Wavetables.h
    sfizz/WindowedSinc.h
    sfizz/WindowedSinc.hpp
    sfizz.h
    sfizz.hpp)

set(SFIZZ_SOURCES
    sfizz/Synth.cpp
    sfizz/SynthExport.cpp
    sfizz/Activations.cpp
    sfizz/Instrument.cpp
    sfizz/InstrumentLoader.cpp
    sfizz/FileId.cpp
    sfizz/FilePool.cpp
    sfizz/FileMetadata.cpp
    sfizz/AudioReader.cpp
    sfizz/FilterPool.cpp
    sfizz/EQPool.cpp
    sfizz/RegionStateful.cpp
    sfizz/Region.cpp
    sfizz/Voice.cpp
    sfizz/ScopedFTZ.cpp
    sfizz/MidiState.cpp
    sfizz/ADSREnvelope.cpp
    sfizz/SfzFilter.cpp
    sfizz/Curve.cpp
    sfizz/Smoothers.cpp
    sfizz/Wavetables.cpp
    sfizz/Tuning.cpp
    sfizz/RegionSet.cpp
    sfizz/PolyphonyGroup.cpp
    sfizz/VoiceManager.cpp
    sfizz/VoiceStealing.cpp
    sfizz/RTSemaphore.cpp
    sfizz/Panning.cpp
    sfizz/Effects.cpp
    sfizz/LFO.cpp
    sfizz/LFODescription.cpp
    sfizz/PowerFollower.cpp
    sfizz/FlexEGDescription.cpp
    sfizz/FlexEnvelope.cpp
    sfizz/BeatClock.cpp
    sfizz/Metronome.cpp
    sfizz/SynthMessaging.cpp
    sfizz/WindowedSinc.cpp
    sfizz/Interpolators.cpp
    sfizz/Layer.cpp
    sfizz/Logger.cpp
    sfizz/Resources.cpp
    sfizz/modulations/ModId.cpp
    sfizz/modulations/ModKey.cpp
    sfizz/modulations/ModKeyHash.cpp
    sfizz/modulations/ModMatrix.cpp
    sfizz/modulations/sources/ADSREnvelope.cpp
    sfizz/modulations/sources/ChannelAftertouch.cpp
    sfizz/modulations/sources/PolyAftertouch.cpp
    sfizz/modulations/sources/Controller.cpp
    sfizz/modulations/sources/FlexEnvelope.cpp
    sfizz/modulations/sources/LFO.cpp
    sfizz/effects/Nothing.cpp
    sfizz/effects/Filter.cpp
    sfizz/effects/Eq.cpp
    sfizz/effects/Apan.cpp
    sfizz/effects/Lofi.cpp
    sfizz/effects/Limiter.cpp
    sfizz/effects/Compressor.cpp
    sfizz/effects/Gate.cpp
    sfizz/effects/Disto.cpp
    sfizz/effects/Strings.cpp
    sfizz/effects/Fverb.cpp
    sfizz/effects/Rectify.cpp
    sfizz/effects/Gain.cpp
    sfizz/effects/Width.cpp
    sfizz/effects/impl/ResonantString.cpp
    sfizz/effects/impl/ResonantStringSSE.cpp
    sfizz/effects/impl/ResonantStringAVX.cpp
    sfizz/effects/impl/ResonantArray.cpp
    sfizz/effects/impl/ResonantArraySSE.cpp
    sfizz/effects/impl/ResonantArrayAVX.cpp)

include(SfizzSIMDSourceFiles)
sfizz_add_simd_sources(SFIZZ_SOURCES ".")

# Parser core object library
set(SFIZZ_PARSER_HEADERS
    sfizz/Defaults.h
    sfizz/Range.h
    sfizz/Opcode.h
    sfizz/FileSource.h
    sfizz/parser/Parser.h
    sfizz/parser/ParserListener.h
    sfizz/parser/ParserPrivate.h
    sfizz/SfzHelpers.h)

set(SFIZZ_PARSER_SOURCES
    sfizz/Opcode.cpp
    sfizz/FileSource.cpp
    sfizz/Defaults.cpp
    sfizz/OpcodeCleanup.cpp
    sfizz/parser/Parser.cpp
    sfizz/parser/ParserPrivate.cpp)

set(SFIZZ_PARSER_OTHER sfizz/OpcodeCleanup.re)
source_group("Other Files" FILES ${SFIZZ_PARSER_OTHER})

add_library(sfizz_parser OBJECT
    ${SFIZZ_PARSER_HEADERS} ${SFIZZ_PARSER_SOURCES} ${SFIZZ_PARSER_OTHER})
add_library(sfizz::parser ALIAS sfizz_parser)
target_include_directories(sfizz_parser PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/sfizz")
target_link_libraries(sfizz_parser
    PUBLIC sfizz::filesystem sfizz::simde absl::strings
    PRIVATE absl::flat_hash_map sfizz_compile_options)
sfizz_enable_release_asserts(sfizz_parser)

# OSC messaging object library
set(SFIZZ_MESSAGING_HEADERS
    sfizz/Messaging.h
    sfizz/Messaging.hpp
    sfizz_message.h)

set(SFIZZ_MESSAGING_SOURCES
    sfizz/Messaging.cpp)

add_library(sfizz_messaging OBJECT
    ${SFIZZ_MESSAGING_HEADERS} ${SFIZZ_MESSAGING_SOURCES})
add_library(sfizz::messaging ALIAS sfizz_messaging)
target_include_directories(sfizz_messaging PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(sfizz_messaging
    PUBLIC absl::strings
    PRIVATE sfizz_compile_options)
sfizz_enable_release_asserts(sfizz_messaging)

# Sfizz spinlock mutex object library
add_library(sfizz_spin_mutex OBJECT
    sfizz/utility/spin_mutex/spin_mutex.h
    sfizz/utility/spin_mutex/spin_mutex.cpp
    sfizz/utility/spin_mutex/SpinMutex.h
    sfizz/utility/spin_mutex/SpinMutex.cpp)
target_include_directories(sfizz_spin_mutex PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/sfizz/utility/spin_mutex")
target_link_libraries(sfizz_spin_mutex PRIVATE sfizz::atomic_queue sfizz_compile_options)
add_library(sfizz::spin_mutex ALIAS sfizz_spin_mutex)

# Sfizz bit array
add_library(sfizz_bit_array INTERFACE)
target_include_directories(sfizz_bit_array INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/sfizz/utility/bit_array")
add_library(sfizz::bit_array ALIAS sfizz_bit_array)

# Shared interface headers required by sfizz_core_objects, sfizz_static, and sfizz_shared
add_library(sfizz_core_includes INTERFACE)
target_include_directories(sfizz_core_includes INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/sfizz"
    "${CMAKE_CURRENT_SOURCE_DIR}/sfizz/utility/spin_mutex"
    "${PROJECT_SOURCE_DIR}/external"
)
target_link_libraries(sfizz_core_includes INTERFACE
    absl::memory
    absl::strings
    absl::span
    sfizz::filesystem
    sfizz::atomic_queue
    sfizz::bit_array
    sfizz::simde
    sfizz::hiir
    sfizz::jsl
)

# Core synth implementation object library (compiled once, reused across static & shared)
add_library(sfizz_core_objects OBJECT
    ${SFIZZ_HEADERS} ${SFIZZ_SOURCES} ${FAUST_FILES})
target_link_libraries(sfizz_core_objects
    PUBLIC
        sfizz_core_includes
    PRIVATE
        sfizz_parser
        sfizz_messaging
        sfizz_spin_mutex
        absl::flat_hash_map
        Threads::Threads
        st_audiofile
        sfizz::spline
        sfizz::tunings
        sfizz::kissfft
        sfizz::cephes
        sfizz::cpuid
        sfizz::threadpool
        sfizz::atomic
        sfizz_compile_options)
if(SFIZZ_USE_SNDFILE)
    target_compile_definitions(sfizz_core_objects PUBLIC "SFIZZ_USE_SNDFILE=1")
endif()
sfizz_enable_release_asserts(sfizz_core_objects)
sfizz_enable_fast_math(sfizz_core_objects)

# Preserve generated files (Faust)
set_directory_properties(PROPERTIES CLEAN_NO_CUSTOM TRUE)

# Faust filters
foreach(filter_type
        Lpf1p Lpf2p Lpf4p Lpf6p Hpf1p Hpf2p Hpf4p Hpf6p
        Bpf1p Bpf2p Bpf4p Bpf6p Apf1p Brf1p Brf2p
        Pink Lpf2pSv Hpf2pSv Bpf2pSv Brf2pSv
        Lsh Hsh Peq EqPeak EqLshelf EqHshelf)
    add_faust_command(
        "sfizz/dsp/filters/sfz_filters.dsp"
        "sfizz/gen/filters/sfz${filter_type}.hxx"
        DOUBLE IN_PLACE
        PROCESS_NAME "sfz${filter_type}"
        CLASS_NAME "faust${filter_type}"
        SUPERCLASS_NAME "sfzFilterDsp"
        IMPORT_DIRS "sfizz/dsp")
    add_faust_command(
        "sfizz/dsp/filters/sfz_filters.dsp"
        "sfizz/gen/filters/sfz2ch${filter_type}.hxx"
        DOUBLE IN_PLACE
        PROCESS_NAME "sfz2ch${filter_type}"
        CLASS_NAME "faust2ch${filter_type}"
        SUPERCLASS_NAME "sfzFilterDsp"
        IMPORT_DIRS "sfizz/dsp")
    target_sources(sfizz_core_objects PRIVATE
        "sfizz/gen/filters/sfz${filter_type}.hxx"
        "sfizz/gen/filters/sfz2ch${filter_type}.hxx")
endforeach()

# Faust effects
add_faust_command(
    "sfizz/effects/dsp/compressor.dsp"
    "sfizz/effects/gen/compressor.hxx"
    IN_PLACE
    CLASS_NAME "faustCompressor"
    IMPORT_DIRS "sfizz/dsp")
add_faust_command(
    "sfizz/effects/dsp/disto_stage.dsp"
    "sfizz/effects/gen/disto_stage.hxx"
    IN_PLACE
    CLASS_NAME "faustDisto"
    IMPORT_DIRS "sfizz/dsp")
add_faust_command(
    "sfizz/effects/dsp/fverb.dsp"
    "sfizz/effects/gen/fverb.hxx"
    IN_PLACE
    CLASS_NAME "faustFverb"
    IMPORT_DIRS "sfizz/dsp")
add_faust_command(
    "sfizz/effects/dsp/gate.dsp"
    "sfizz/effects/gen/gate.hxx"
    IN_PLACE
    CLASS_NAME "faustGate"
    IMPORT_DIRS "sfizz/dsp")
add_faust_command(
    "sfizz/effects/dsp/limiter.dsp"
    "sfizz/effects/gen/limiter.hxx"
    IN_PLACE
    CLASS_NAME "faustLimiter"
    IMPORT_DIRS "sfizz/dsp")
target_sources(sfizz_core_objects PRIVATE
    "sfizz/effects/gen/compressor.hxx"
    "sfizz/effects/gen/disto_stage.hxx"
    "sfizz/effects/gen/fverb.hxx"
    "sfizz/effects/gen/gate.hxx"
    "sfizz/effects/gen/limiter.hxx")

# Collect all object targets to archive directly into sfizz_static and sfizz_shared
set(_sfizz_all_object_targets
    sfizz_core_objects
    sfizz_parser
    sfizz_messaging
    sfizz_spin_mutex
    ${SFIZZ_INTERNAL_OBJECT_TARGETS}
)
set(_sfizz_all_object_exprs)
foreach(_obj_tgt IN LISTS _sfizz_all_object_targets)
    list(APPEND _sfizz_all_object_exprs "$<TARGET_OBJECTS:${_obj_tgt}>")
endforeach()

# Determine external/link dependencies of sfizz core
set(_sfizz_third_party_deps
    absl::strings
    absl::span
    absl::flat_hash_map
)
if(NOT SFIZZ_USE_SNDFILE)
    list(APPEND _sfizz_third_party_deps st_audiofile_formats)
endif()
if(SFIZZ_USE_SYSTEM_KISS_FFT)
    list(APPEND _sfizz_third_party_deps sfizz_kissfft)
endif()

# System / OS link dependencies safe for install(EXPORT)
set(_sfizz_system_link_deps Threads::Threads)
if(UNIX AND NOT APPLE AND NOT ANDROID AND NOT SFIZZ_ATOMICS_WITHOUT_LIBATOMIC)
    list(APPEND _sfizz_system_link_deps atomic)
endif()
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 9.0)
    list(APPEND _sfizz_system_link_deps stdc++fs)
endif()
if(SFIZZ_USE_SNDFILE)
    if(MSVC)
        list(APPEND _sfizz_system_link_deps SndFile::sndfile)
    elseif(SFIZZ_SNDFILE_STATIC)
        list(APPEND _sfizz_system_link_deps ${SNDFILE_STATIC_LDFLAGS})
    else()
        list(APPEND _sfizz_system_link_deps PkgConfig::SNDFILE)
    endif()
endif()

# Decide whether to bundle in-tree non-imported static libraries into sfizz_static
set(_sfizz_do_bundle_static FALSE)
if(SFIZZ_BUNDLED_STATIC OR (SFIZZ_INSTALL AND SFIZZ_STATIC))
    set(_sfizz_do_bundle_static TRUE)
endif()

# Separate third-party deps into IMPORTED (system) vs in-tree (CPM) targets for clean install(EXPORT)
set(_sfizz_imported_third_party_deps)
set(_sfizz_intree_third_party_deps)
foreach(_dep IN LISTS _sfizz_third_party_deps)
    set(_real_dep "${_dep}")
    if(TARGET "${_dep}")
        get_target_property(_aliased "${_dep}" ALIASED_TARGET)
        if(_aliased)
            set(_real_dep "${_aliased}")
        endif()
        get_target_property(_is_imp "${_real_dep}" IMPORTED)
        if(_is_imp)
            list(APPEND _sfizz_imported_third_party_deps "${_dep}")
        else()
            list(APPEND _sfizz_intree_third_party_deps "${_dep}")
        endif()
    endif()
endforeach()

# Sfizz static library (always defined so internal targets/tests can link it; EXCLUDE_FROM_ALL if SFIZZ_STATIC=OFF)
set(_sfizz_static_exclude)
if(NOT SFIZZ_STATIC)
    set(_sfizz_static_exclude EXCLUDE_FROM_ALL)
endif()

add_library(sfizz_static STATIC ${_sfizz_static_exclude}
    sfizz/sfizz_wrapper.cpp
    sfizz/sfizz.cpp
    sfizz/HostFileSource.cpp
    sfizz/HostFileSource.h
    sfizz/sfizz_private.hpp
    ${_sfizz_all_object_exprs}
)
add_library(sfizz::static ALIAS sfizz_static)
target_include_directories(sfizz_static PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
)
target_include_directories(sfizz_static PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/sfizz")
target_link_libraries(sfizz_static PRIVATE
    $<BUILD_INTERFACE:sfizz_compile_options>
    $<BUILD_INTERFACE:sfizz_core_includes>
    ${_sfizz_system_link_deps}
    ${_sfizz_imported_third_party_deps}
)
if(_sfizz_do_bundle_static)
    foreach(_intree_dep IN LISTS _sfizz_intree_third_party_deps)
        target_link_libraries(sfizz_static PRIVATE "$<BUILD_INTERFACE:${_intree_dep}>")
    endforeach()
    sfizz_bundle_static_library(sfizz_static ${_sfizz_intree_third_party_deps})
else()
    target_link_libraries(sfizz_static PRIVATE ${_sfizz_intree_third_party_deps})
endif()

# Programs which link the library need the same threads and exceptions
if(EMSCRIPTEN)
    target_compile_options(sfizz_static INTERFACE -fwasm-exceptions)
    target_link_options(sfizz_static INTERFACE -fwasm-exceptions)
    if(SFIZZ_THREADS)
        target_compile_options(sfizz_static INTERFACE -pthread)
        target_link_options(sfizz_static INTERFACE -pthread)
    endif()
endif()

set_target_properties(sfizz_static PROPERTIES
    EXPORT_NAME static
    PUBLIC_HEADER "sfizz.h;sfizz.hpp;sfizz_message.h"
)
if(MSVC)
    set_target_properties(sfizz_static PROPERTIES OUTPUT_NAME "sfizz_static")
else()
    set_target_properties(sfizz_static PROPERTIES OUTPUT_NAME "sfizz")
endif()

# Sfizz internals interface target (for tests, benchmarks, demos, sfizz_render, sfizz_import)
add_library(sfizz_internal INTERFACE)
add_library(sfizz::internal ALIAS sfizz_internal)
target_include_directories(sfizz_internal INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/sfizz"
    "${CMAKE_CURRENT_SOURCE_DIR}/sfizz/utility/spin_mutex"
    "${PROJECT_SOURCE_DIR}/external"
)
target_link_libraries(sfizz_internal INTERFACE
    sfizz_static
    absl::strings
    absl::span
    absl::flat_hash_map
    sfizz::filesystem
    sfizz::atomic_queue
    sfizz::bit_array
    sfizz::simde
    sfizz::hiir
    sfizz::jsl
)
if(SFIZZ_USE_SNDFILE)
    target_compile_definitions(sfizz_internal INTERFACE "SFIZZ_USE_SNDFILE=1")
    target_link_libraries(sfizz_internal INTERFACE sfizz::sndfile)
endif()
if(NOT SFIZZ_USE_SNDFILE OR SFIZZ_RENDER)
    target_include_directories(sfizz_internal INTERFACE "${PROJECT_SOURCE_DIR}/external/st_audiofile/src")
elseif(SFIZZ_USE_SNDFILE)
    target_include_directories(sfizz_internal INTERFACE "${PROJECT_SOURCE_DIR}/external/st_audiofile/src")
endif()

# Import library (used by sfizz_jack & sfizz_importer devtool)
set(SFIZZ_IMPORT_HEADERS
    sfizz/import/sfizz_import.h
    sfizz/import/ForeignInstrument.h
    sfizz/import/foreign_instruments/AudioFile.h
    sfizz/import/foreign_instruments/DecentSampler.h)

set(SFIZZ_IMPORT_SOURCES
    sfizz/import/sfizz_import.cpp
    sfizz/import/ForeignInstrument.cpp
    sfizz/import/foreign_instruments/AudioFile.cpp
    sfizz/import/foreign_instruments/DecentSampler.cpp)

add_library(sfizz_import STATIC EXCLUDE_FROM_ALL
    ${SFIZZ_IMPORT_HEADERS} ${SFIZZ_IMPORT_SOURCES})
add_library(sfizz::import ALIAS sfizz_import)
target_include_directories(sfizz_import PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(sfizz_import
    PUBLIC absl::strings absl::memory sfizz::filesystem
    PRIVATE sfizz::internal pugixml::pugixml sfizz_compile_options)

# Shared library
if(SFIZZ_SHARED)
    add_library(sfizz_shared SHARED
        sfizz/sfizz_wrapper.cpp
        sfizz/sfizz.cpp
        sfizz/HostFileSource.cpp
        sfizz/HostFileSource.h
        ${_sfizz_all_object_exprs}
    )
    add_library(sfizz::shared ALIAS sfizz_shared)
    target_include_directories(sfizz_shared PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>"
        "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
    )
    target_include_directories(sfizz_shared PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/sfizz")
    target_link_libraries(sfizz_shared PRIVATE
        sfizz_compile_options
        sfizz_core_includes
        ${_sfizz_system_link_deps}
        ${_sfizz_third_party_deps}
    )
    target_compile_definitions(sfizz_shared PRIVATE SFIZZ_EXPORT_SYMBOLS)
    set_target_properties(sfizz_shared PROPERTIES
        EXPORT_NAME shared
        OUTPUT_NAME "sfizz"
        PUBLIC_HEADER "sfizz.h;sfizz.hpp;sfizz_message.h"
    )
    if(NOT ANDROID)
        set_target_properties(sfizz_shared PROPERTIES
            VERSION "${PROJECT_VERSION}"
            SOVERSION "${PROJECT_VERSION_MAJOR}"
        )
    endif()
    sfizz_enable_lto_if_needed(sfizz_shared)
endif()

# Default in-tree alias (historically points to static library for clients/tests/subprojects)
add_library(sfizz::sfizz ALIAS sfizz_static)

# Installation & package export (CMake Config + pkg-config)
if(SFIZZ_INSTALL AND (SFIZZ_SHARED OR SFIZZ_STATIC))
    set(_sfizz_install_targets)
    if(SFIZZ_SHARED)
        list(APPEND _sfizz_install_targets sfizz_shared)
    endif()
    if(SFIZZ_STATIC)
        list(APPEND _sfizz_install_targets sfizz_static)
    endif()

    install(TARGETS ${_sfizz_install_targets}
        EXPORT sfizzTargets
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT "runtime"
        LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT "runtime"
        ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT "development"
        PUBLIC_HEADER DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}" COMPONENT "development"
    )

    set(_sfizz_cmake_config_dir "${CMAKE_INSTALL_LIBDIR}/cmake/sfizz")
    install(EXPORT sfizzTargets
        FILE sfizzTargets.cmake
        NAMESPACE sfizz::
        DESTINATION "${_sfizz_cmake_config_dir}"
        COMPONENT "development"
    )

    if(SFIZZ_USE_SNDFILE AND SFIZZ_STATIC)
        set(SFIZZ_CONFIG_NEED_SNDFILE TRUE)
    else()
        set(SFIZZ_CONFIG_NEED_SNDFILE FALSE)
    endif()

    if(SFIZZ_STATIC AND _sfizz_imported_third_party_deps)
        set(SFIZZ_CONFIG_NEED_SYSTEM_STATIC_DEPS TRUE)
    else()
        set(SFIZZ_CONFIG_NEED_SYSTEM_STATIC_DEPS FALSE)
    endif()

    configure_package_config_file(
        "${PROJECT_SOURCE_DIR}/cmake/sfizzConfig.cmake.in"
        "${PROJECT_BINARY_DIR}/sfizzConfig.cmake"
        INSTALL_DESTINATION "${_sfizz_cmake_config_dir}"
    )
    write_basic_package_version_file(
        "${PROJECT_BINARY_DIR}/sfizzConfigVersion.cmake"
        VERSION "${PROJECT_VERSION}"
        COMPATIBILITY SameMajorVersion
    )
    install(FILES
        "${PROJECT_BINARY_DIR}/sfizzConfig.cmake"
        "${PROJECT_BINARY_DIR}/sfizzConfigVersion.cmake"
        DESTINATION "${_sfizz_cmake_config_dir}"
        COMPONENT "development"
    )

    # pkg-config file
    if(IS_ABSOLUTE "${CMAKE_INSTALL_LIBDIR}")
        set(SFIZZ_PC_LIBDIR "${CMAKE_INSTALL_LIBDIR}")
    else()
        set(SFIZZ_PC_LIBDIR "\${prefix}/${CMAKE_INSTALL_LIBDIR}")
    endif()
    if(IS_ABSOLUTE "${CMAKE_INSTALL_INCLUDEDIR}")
        set(SFIZZ_PC_INCLUDEDIR "${CMAKE_INSTALL_INCLUDEDIR}")
    else()
        set(SFIZZ_PC_INCLUDEDIR "\${prefix}/${CMAKE_INSTALL_INCLUDEDIR}")
    endif()

    set(SFIZZ_PC_REQUIRES "")
    if(SFIZZ_USE_SNDFILE)
        string(APPEND SFIZZ_PC_REQUIRES " sndfile")
    endif()

    set(SFIZZ_PC_LIBS_PRIVATE "")
    if(CMAKE_USE_PTHREADS_INIT)
        string(APPEND SFIZZ_PC_LIBS_PRIVATE " -pthread")
    elseif(CMAKE_THREAD_LIBS_INIT)
        string(APPEND SFIZZ_PC_LIBS_PRIVATE " ${CMAKE_THREAD_LIBS_INIT}")
    endif()
    if(UNIX AND NOT APPLE)
        string(APPEND SFIZZ_PC_LIBS_PRIVATE " -lm")
    endif()
    if(UNIX AND NOT APPLE AND NOT ANDROID AND NOT SFIZZ_ATOMICS_WITHOUT_LIBATOMIC)
        string(APPEND SFIZZ_PC_LIBS_PRIVATE " -latomic")
    endif()
    if(APPLE)
        string(APPEND SFIZZ_PC_LIBS_PRIVATE " -lc++")
    elseif(UNIX)
        string(APPEND SFIZZ_PC_LIBS_PRIVATE " -lstdc++")
    endif()

    configure_file(
        "${PROJECT_SOURCE_DIR}/scripts/sfizz.pc.in"
        "${PROJECT_BINARY_DIR}/sfizz.pc"
        @ONLY
    )
    install(FILES "${PROJECT_BINARY_DIR}/sfizz.pc"
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/pkgconfig"
        COMPONENT "development"
    )
endif()

# Git build identifier
add_custom_target(sfizz-generate-git-build-id
    COMMAND "${CMAKE_COMMAND}"
            "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
            "-DOUTPUT_FILE=${PROJECT_BINARY_DIR}/git-build-id/GitBuildId.c"
            "-P" "${PROJECT_SOURCE_DIR}/cmake/GitBuildID.cmake"
    BYPRODUCTS "${PROJECT_BINARY_DIR}/git-build-id/GitBuildId.c")
add_library(sfizz-git-build-id STATIC EXCLUDE_FROM_ALL
    "sfizz/git-build-id/GitBuildId.h"
    "${PROJECT_BINARY_DIR}/git-build-id/GitBuildId.c")
target_include_directories(sfizz-git-build-id PUBLIC "sfizz/git-build-id")
add_dependencies(sfizz-git-build-id sfizz-generate-git-build-id)

# Doxygen (generated in binary dir, never polluting source tree)
configure_file(
    "${PROJECT_SOURCE_DIR}/scripts/doxygen/Doxyfile.in"
    "${PROJECT_BINARY_DIR}/Doxyfile"
    @ONLY
)
