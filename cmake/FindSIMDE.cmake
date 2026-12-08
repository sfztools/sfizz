find_path(SIMDE_INCLUDE_DIR "simde/simde-features.h")

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(SIMDE REQUIRED_VARS SIMDE_INCLUDE_DIR)

if(SIMDE_FOUND AND NOT TARGET SIMDE::SIMDE)
    add_library(SIMDE::SIMDE INTERFACE IMPORTED GLOBAL)
    set_target_properties(SIMDE::SIMDE PROPERTIES
        INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${SIMDE_INCLUDE_DIR}"
        INTERFACE_INCLUDE_DIRECTORIES "${SIMDE_INCLUDE_DIR}"
    )
endif()
