include(CTest)
include(Catch)

# The other tests need the files of the source tree, so WebAssembly has its own
if(EMSCRIPTEN)
    add_executable(sfizz_wasm_tests WasmT.cpp Catch.h)
    target_link_libraries(sfizz_wasm_tests PRIVATE
        Catch2::Catch2WithMain
        sfizz::static
        sfizz_compile_options
    )
    # main() runs in a worker, so that it can block while the threads start
    if(SFIZZ_THREADS)
        target_link_options(sfizz_wasm_tests PRIVATE -sPROXY_TO_PTHREAD -sENVIRONMENT=node,worker)
    else()
        target_link_options(sfizz_wasm_tests PRIVATE -sENVIRONMENT=node)
    endif()
    target_link_options(sfizz_wasm_tests PRIVATE
        -sEXIT_RUNTIME
        -sINITIAL_MEMORY=256MB
        -sSTACK_SIZE=1MB
    )
    catch_discover_tests(sfizz_wasm_tests PROPERTIES TIMEOUT 60)
    return()
endif()

set(SFIZZ_TEST_SOURCES
    RegionWriteT.cpp
    SfzExportInternalT.cpp
    RoundTripHelpers.cpp
    TestHelpers.h
    TestHelpers.cpp
    ParsingT.cpp
    BindingsT.cpp
    HelpersT.cpp
    AudioBufferT.cpp
    ADSREnvelopeT.cpp
    EGDescriptionT.cpp
    RangeT.cpp
    OpcodeT.cpp
    BufferT.cpp
    SIMDHelpersT.cpp
    ScopedFTZT.cpp
    FilesInternalT.cpp
    FileSourceT.cpp
    FilterT.cpp
    FiltersT.cpp
    MidiStateT.cpp
    InterpolatorsT.cpp
    LoopSeamInternalT.cpp
    SmoothersT.cpp
    PolyphonyInternalT.cpp
    ActivationsT.cpp
    RegionActivationInternalT.cpp
    SfzHelpersT.cpp
    FlexEGInternalT.cpp
    EventEnvelopesT.cpp
    MainT.cpp
    SynthInternalT.cpp
    LiveSettingsInternalT.cpp
    CurveT.cpp
    RegionTriggersInternalT.cpp
    FloatHelpersT.cpp
    RandomHelpersT.cpp
    WavetablesT.cpp
    SemaphoreT.cpp
    SwapAndPopT.cpp
    HandoffT.cpp
    TuningT.cpp
    ConcurrencyInternalT.cpp
    ModulationsInternalT.cpp
    LFOT.cpp
    MessagingT.cpp
    LoggingInternalT.cpp
    OversamplerT.cpp
    MemoryT.cpp
    AudioFilesInternalT.cpp
    MdaEffectsT.cpp
    StringsT.cpp
    DataHelpers.h
    DataHelpers.cpp
    Catch.h
)

add_executable(sfizz_tests ${SFIZZ_TEST_SOURCES})
if(TARGET sfizz_render)
    target_sources(sfizz_tests PRIVATE SfizzRenderT.cpp)
    target_compile_definitions(sfizz_tests PRIVATE
        "SFIZZ_RENDER_BIN=\"$<TARGET_FILE:sfizz_render>\""
    )
    target_link_libraries(sfizz_tests PRIVATE sfizz::fmidi)
    add_dependencies(sfizz_tests sfizz_render)
endif()
if(TARGET sfizz_unrandomize)
    target_sources(sfizz_tests PRIVATE SfizzUnrandomizeT.cpp)
    target_compile_definitions(sfizz_tests PRIVATE
        "SFIZZ_UNRANDOMIZE_BIN=\"$<TARGET_FILE:sfizz_unrandomize>\""
    )
    add_dependencies(sfizz_tests sfizz_unrandomize)
endif()
if(SFIZZ_TEST_SFZ_SUITE AND sfz_tests_SOURCE_DIR)
    target_sources(sfizz_tests PRIVATE SfzTestSuiteT.cpp)
    target_compile_definitions(sfizz_tests PRIVATE
        "SFIZZ_SFZ_TEST_SUITE_DIR=\"${sfz_tests_SOURCE_DIR}\""
    )
    target_include_directories(sfizz_tests PRIVATE "${PROJECT_SOURCE_DIR}/external/kiss_fft")
endif()
target_compile_definitions(sfizz_tests PRIVATE
    "SFIZZ_TEST_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}\""
    "SFIZZ_TEST_FILES=\"${CMAKE_CURRENT_SOURCE_DIR}/TestFiles\""
)
target_link_libraries(sfizz_tests PRIVATE
    Catch2::Catch2
    sfizz::internal
    sfizz::static
    sfizz::kissfft
    sfizz::spin_mutex
    sfizz::cpuid
    sfizz::jsl
    sfizz::filesystem
    st_audiofile
    sfizz_compile_options
)
sfizz_enable_lto_if_needed(sfizz_tests)
sfizz_enable_fast_math(sfizz_tests)
catch_discover_tests(sfizz_tests)

# The tests which only use the public API, without the internal headers
add_executable(sfizz_api_tests
    api/ApiHelpers.h
    api/ApiHelpers.cpp
    api/AudioFilesT.cpp
    api/ChokingT.cpp
    api/ConcurrencyT.cpp
    api/ControllersT.cpp
    api/CurvesAndTuningT.cpp
    api/EffectsT.cpp
    api/EnvelopesAndDelayT.cpp
    api/ExtendedCCsT.cpp
    api/FilesT.cpp
    api/FilterEqT.cpp
    api/FlexEGT.cpp
    api/HostFileSourceT.cpp
    api/InstrumentSwitchT.cpp
    api/LiveSettingsT.cpp
    api/LoggingT.cpp
    api/LoopSeamT.cpp
    api/MinSampleRateT.cpp
    api/ModConstantT.cpp
    api/ModulationsT.cpp
    api/OptionsT.cpp
    api/PerNoteT.cpp
    api/PolyphonyT.cpp
    api/RandomT.cpp
    api/RegionActivationT.cpp
    api/RegionGainsT.cpp
    api/RegionTriggersT.cpp
    api/RegionUpdateT.cpp
    api/RegionValuesSetT.cpp
    api/RegionValuesT.cpp
    api/ReloadT.cpp
    api/SamplePlaybackT.cpp
    api/SegmentWalkerT.cpp
    api/SfzExportT.cpp
    api/SustainAndReleaseT.cpp
    api/SynthT.cpp
    api/TransportT.cpp
    api/VoiceGainStageT.cpp
    api/VoiceMessagesT.cpp
    api/VoiceStartT.cpp
    Catch.h
)
target_link_libraries(sfizz_api_tests PRIVATE
    Catch2::Catch2WithMain
    sfizz::static
    sfizz_compile_options
)
target_compile_definitions(sfizz_api_tests PRIVATE
    "SFIZZ_TEST_FILES=\"${CMAKE_CURRENT_SOURCE_DIR}/TestFiles\""
    $<$<BOOL:${SFIZZ_USE_SNDFILE}>:SFIZZ_USE_SNDFILE=1>
)
sfizz_enable_lto_if_needed(sfizz_api_tests)
add_dependencies(sfizz_tests sfizz_api_tests)
catch_discover_tests(sfizz_api_tests)

if(NOT SFIZZ_ASAN AND NOT SFIZZ_TSAN)
    add_executable(sfizz_rt_tests
        MainT.cpp
        RTSafetyT.cpp
        TestHelpers.h
        TestHelpers.cpp
        DataHelpers.h
        DataHelpers.cpp
        Catch.h
    )
    target_compile_definitions(sfizz_rt_tests PRIVATE
        "SFIZZ_TEST_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}\""
        "SFIZZ_TEST_FILES=\"${CMAKE_CURRENT_SOURCE_DIR}/TestFiles\""
    )
    target_link_libraries(sfizz_rt_tests PRIVATE
        Catch2::Catch2
        sfizz::internal
        sfizz::static
        sfizz::spin_mutex
        sfizz::jsl
        sfizz::filesystem
        st_audiofile
        sfizz_compile_options
        ${CMAKE_DL_LIBS}
    )
    sfizz_enable_fast_math(sfizz_rt_tests)
    if(UNIX AND NOT APPLE)
        set_target_properties(sfizz_rt_tests PROPERTIES ENABLE_EXPORTS ON)
    endif()
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(sfizz_rt_tests PRIVATE
            -fno-builtin-malloc
            -fno-builtin-calloc
            -fno-builtin-realloc
            -fno-builtin-free
        )
    endif()
    add_dependencies(sfizz_tests sfizz_rt_tests)
    catch_discover_tests(sfizz_rt_tests)
endif()
