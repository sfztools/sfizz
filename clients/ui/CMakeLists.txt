# ImGui-based debug UI client (sfizz_ui)

# Dear ImGui ships no upstream CMake build; compile the core and the
# GLFW/OpenGL3 backends into a small static library here.
add_library(sfizz_ui_imgui STATIC
    "${imgui_SOURCE_DIR}/imgui.cpp"
    "${imgui_SOURCE_DIR}/imgui_draw.cpp"
    "${imgui_SOURCE_DIR}/imgui_tables.cpp"
    "${imgui_SOURCE_DIR}/imgui_widgets.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp"
    "${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp"
)
target_include_directories(sfizz_ui_imgui PUBLIC
    "${imgui_SOURCE_DIR}"
    "${imgui_SOURCE_DIR}/backends"
)
target_link_libraries(sfizz_ui_imgui PUBLIC glfw sfizz_compile_options)

# miniaudio is a single-header library; compile its implementation once here.
add_library(sfizz_ui_miniaudio STATIC miniaudio_impl.cpp)
target_include_directories(sfizz_ui_miniaudio PUBLIC "${miniaudio_SOURCE_DIR}")
target_link_libraries(sfizz_ui_miniaudio PRIVATE sfizz_compile_options)
if(WIN32)
    # miniaudio pulls in its Windows dependencies via #pragma comment in the header
elseif(APPLE)
    target_link_libraries(sfizz_ui_miniaudio PUBLIC
        "-framework CoreAudio"
        "-framework CoreFoundation"
        "-framework AudioUnit"
        "-framework AudioToolbox"
    )
else()
    find_package(Threads REQUIRED)
    target_link_libraries(sfizz_ui_miniaudio PUBLIC Threads::Threads ${CMAKE_DL_LIBS} m)
endif()

add_executable(sfizz_ui
    main.cpp
    App.cpp
    AudioDevice.cpp
    FileBrowser.cpp
    LogView.cpp
    PianoWidget.cpp
    Scope.cpp
    StructureView.cpp
    VoiceWaterfall.cpp
)
target_include_directories(sfizz_ui PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(sfizz_ui PRIVATE
    sfizz::internal # the structure view uses the SFZ parser
    sfizz::spin_mutex
    sfizz_ui_imgui
    sfizz_ui_miniaudio
    glfw
    sfizz_compile_options
)
if(WIN32)
    target_link_libraries(sfizz_ui PRIVATE opengl32)
elseif(APPLE)
    target_link_libraries(sfizz_ui PRIVATE
        "-framework OpenGL" "-framework Cocoa" "-framework IOKit" "-framework CoreVideo"
    )
else()
    find_package(OpenGL REQUIRED)
    target_link_libraries(sfizz_ui PRIVATE OpenGL::GL)
endif()
sfizz_enable_lto_if_needed(sfizz_ui)

if(SFIZZ_INSTALL)
    install(TARGETS sfizz_ui
        DESTINATION ${CMAKE_INSTALL_BINDIR}
        COMPONENT "debug-ui" OPTIONAL
    )
endif()
