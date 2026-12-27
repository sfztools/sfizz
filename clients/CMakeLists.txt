string(TIMESTAMP MAN_TODAY "%Y-%m-%d")

if(SFIZZ_JACK)
    add_executable(sfizz_jack MidiHelpers.h jack_client.cpp)
    target_link_libraries(sfizz_jack PRIVATE
        absl::flags_parse
        sfizz::import
        sfizz::jack
        sfizz::sfizz
        sfizz::spin_mutex
        sfizz_compile_options
    )
    sfizz_enable_lto_if_needed(sfizz_jack)
    configure_file(sfizz_jack.man.in sfizz_jack.man @ONLY)
    if(SFIZZ_INSTALL)
        install(TARGETS sfizz_jack
            DESTINATION ${CMAKE_INSTALL_BINDIR}
            COMPONENT "jack" OPTIONAL
        )
        install(FILES ${PROJECT_BINARY_DIR}/clients/sfizz_jack.man
            RENAME sfizz_jack.1
            DESTINATION ${CMAKE_INSTALL_MANDIR}/man1
            COMPONENT "jack" OPTIONAL
        )
    endif()
endif()

if(SFIZZ_RENDER)
    add_executable(sfizz_render MidiHelpers.h sfizz_render.cpp)
    target_link_libraries(sfizz_render PRIVATE
        cxxopts::cxxopts
        sfizz::filesystem
        sfizz::fmidi
        sfizz::sfizz
        st_audiofile_formats
        sfizz_compile_options
    )
    sfizz_enable_lto_if_needed(sfizz_render)
    configure_file(sfizz_render.man.in sfizz_render.man @ONLY)
    if(SFIZZ_INSTALL)
        install(TARGETS sfizz_render
            DESTINATION ${CMAKE_INSTALL_BINDIR}
            COMPONENT "render" OPTIONAL
        )
        install(FILES ${PROJECT_BINARY_DIR}/clients/sfizz_render.man
            RENAME sfizz_render.1
            DESTINATION ${CMAKE_INSTALL_MANDIR}/man1
            COMPONENT "render" OPTIONAL
        )
    endif()
endif()

if(SFIZZ_UNRANDOMIZE)
    add_executable(sfizz_unrandomize sfizz_unrandomize.cpp)
    target_link_libraries(sfizz_unrandomize PRIVATE
        cxxopts::cxxopts
        sfizz::parser
        sfizz_compile_options
    )
    sfizz_enable_lto_if_needed(sfizz_unrandomize)
    configure_file(sfizz_unrandomize.man.in sfizz_unrandomize.man @ONLY)
    if(SFIZZ_INSTALL)
        install(TARGETS sfizz_unrandomize
            DESTINATION ${CMAKE_INSTALL_BINDIR}
            COMPONENT "unrandomize" OPTIONAL
        )
        install(FILES ${PROJECT_BINARY_DIR}/clients/sfizz_unrandomize.man
            RENAME sfizz_unrandomize.1
            DESTINATION ${CMAKE_INSTALL_MANDIR}/man1
            COMPONENT "unrandomize" OPTIONAL
        )
    endif()
endif()

if(SFIZZ_DEBUG_UI)
    add_subdirectory(ui)
endif()
