###############################
# Developer tools

if(TARGET sfizz::sndfile AND TARGET sfizz::jack AND TARGET Qt5::Widgets)
    add_executable(sfizz_capture_eg CaptureEG.h CaptureEG.cpp)
    target_include_directories(sfizz_capture_eg PRIVATE .)
    target_link_libraries(sfizz_capture_eg PRIVATE sfizz::sndfile Qt5::Widgets sfizz::jack)
    set_target_properties(sfizz_capture_eg PROPERTIES AUTOUIC ON)
endif()

add_executable(sfizz_preprocessor Preprocessor.cpp)
target_link_libraries(sfizz_preprocessor PRIVATE sfizz::parser pugixml::pugixml cxxopts::cxxopts)

add_executable(sfizz_importer Importer.cpp)
target_link_libraries(sfizz_importer PRIVATE sfizz::import)

if(SFIZZ_INSTALL)
    install(TARGETS sfizz_preprocessor sfizz_importer
        DESTINATION ${CMAKE_INSTALL_BINDIR}
        COMPONENT "devtools" OPTIONAL
    )
endif()

add_executable(sfizz_hiir_designer HIIRDesigner.cpp)
target_link_libraries(sfizz_hiir_designer PRIVATE sfizz::hiir_polyphase_iir2designer)
