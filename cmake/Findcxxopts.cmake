find_package(cxxopts CONFIG QUIET)

if(cxxopts_FOUND AND TARGET cxxopts::cxxopts)
    include(FindPackageHandleStandardArgs)
    find_package_handle_standard_args(cxxopts CONFIG_MODE)
    return()
endif()

find_path(CXXOPTS_INCLUDE_DIR "cxxopts.hpp")

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(cxxopts REQUIRED_VARS CXXOPTS_INCLUDE_DIR)

if(cxxopts_FOUND AND NOT TARGET cxxopts::cxxopts)
    add_library(cxxopts::cxxopts INTERFACE IMPORTED GLOBAL)
    set_target_properties(cxxopts::cxxopts PROPERTIES
        INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${CXXOPTS_INCLUDE_DIR}"
        INTERFACE_INCLUDE_DIRECTORIES "${CXXOPTS_INCLUDE_DIR}"
    )
endif()
