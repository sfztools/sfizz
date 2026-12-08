# Recursively collect all non-imported STATIC_LIBRARY targets reachable from a list of root targets
function(_sfizz_collect_in_tree_static_libs OUT_VAR)
    set(_queue ${ARGN})
    set(_visited)
    set(_static_targets)

    while(_queue)
        list(POP_FRONT _queue _cur)
        if(NOT TARGET "${_cur}")
            continue()
        endif()
        # Resolve ALIAS targets to their real target name
        get_target_property(_aliased "${_cur}" ALIASED_TARGET)
        if(_aliased)
            set(_cur "${_aliased}")
        endif()

        if(_cur IN_LIST _visited)
            continue()
        endif()
        list(APPEND _visited "${_cur}")

        get_target_property(_imported "${_cur}" IMPORTED)
        get_target_property(_type "${_cur}" TYPE)

        if(NOT _imported AND _type STREQUAL "STATIC_LIBRARY")
            list(APPEND _static_targets "${_cur}")
        endif()

        foreach(_prop LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
            if(_type STREQUAL "INTERFACE_LIBRARY" AND _prop STREQUAL "LINK_LIBRARIES")
                continue()
            endif()
            get_target_property(_deps "${_cur}" "${_prop}")
            if(_deps)
                foreach(_dep IN LISTS _deps)
                    # Strip simple generator expressions if present
                    string(REGEX REPLACE "^\\$<LINK_ONLY:(.+)>$" "\\1" _dep "${_dep}")
                    string(REGEX REPLACE "^\\$<BUILD_INTERFACE:(.+)>$" "\\1" _dep "${_dep}")
                    if(TARGET "${_dep}")
                        list(APPEND _queue "${_dep}")
                    endif()
                endforeach()
            endif()
        endforeach()
    endwhile()

    list(REMOVE_DUPLICATES _static_targets)
    set(${OUT_VAR} "${_static_targets}" PARENT_SCOPE)
endfunction()

function(sfizz_bundle_static_library TARGET_NAME)
    _sfizz_collect_in_tree_static_libs(_dep_targets ${ARGN})
    list(REMOVE_ITEM _dep_targets "${TARGET_NAME}")
    if(NOT _dep_targets)
        return()
    endif()

    set(_dep_files)
    foreach(_t IN LISTS _dep_targets)
        list(APPEND _dep_files "$<TARGET_FILE:${_t}>")
    endforeach()
    add_dependencies("${TARGET_NAME}" ${_dep_targets})

    set(_libs_list_file "${CMAKE_CURRENT_BINARY_DIR}/${TARGET_NAME}_bundled_libs_$<CONFIG>.txt")
    string(JOIN "\n" _dep_files_content ${_dep_files})
    file(GENERATE OUTPUT "${_libs_list_file}" CONTENT "${_dep_files_content}\n")

    if(APPLE)
        find_program(_sfizz_libtool libtool HINTS /usr/bin REQUIRED)
        set(_mode "APPLE")
        set(_ar_tool "")
    elseif(MSVC)
        set(_mode "MSVC")
        set(_sfizz_libtool "")
        if(CMAKE_AR)
            set(_ar_tool "${CMAKE_AR}")
        else()
            find_program(_ar_tool lib REQUIRED)
        endif()
    else()
        set(_mode "AR")
        set(_sfizz_libtool "")
        set(_ar_tool "${CMAKE_AR}")
    endif()

    add_custom_command(TARGET "${TARGET_NAME}" POST_BUILD
        COMMAND "${CMAKE_COMMAND}"
            "-DTARGET_FILE=$<TARGET_FILE:${TARGET_NAME}>"
            "-DLIBS_FILE=${_libs_list_file}"
            "-DAR_TOOL=${_ar_tool}"
            "-DRANLIB_TOOL=${CMAKE_RANLIB}"
            "-DLIBTOOL_TOOL=${_sfizz_libtool}"
            "-DMODE=${_mode}"
            -P "${PROJECT_SOURCE_DIR}/cmake/MergeStaticLibs.cmake"
        COMMENT "Bundling static dependencies into $<TARGET_FILE_NAME:${TARGET_NAME}>"
        VERBATIM
    )
endfunction()
