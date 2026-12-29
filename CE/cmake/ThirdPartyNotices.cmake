# THIRD-PARTY-NOTICES.txt for every program and plug-in we ship.
#
# Most third-party licences we use (MIT, ISC, BSD, Boost, the GPL of Ableton Link) ask that their
# notice travels with every copy, a built program included. So each shipped program gets one text
# file with the notice of every component built into it, beside the binary or inside its bundle.
#
#   conspire_third_party_notices (NAME <name> [TITLE <words>] TARGETS <t>... [ALSO <t>...]
#                                 [COMPONENTS <c>...] [DESTINATIONS <dir>...])
#
# NAME names the text (build/notices/<name>.txt). The components are found from the link graph of
# TARGETS and ALSO (programs that ship beside them, like HoSTage's worker, and copy nothing
# themselves) (CE/thirdparty/notices/Components.cmake maps library targets to components), plus any a
# target declared with conspire_notices_use (headers only: nothing to link), plus COMPONENTS.
# DESTINATIONS (generator expressions allowed) default to each target's own folder, or Resources in
# a macOS bundle. The text is written at the end of the configure, when every target exists, and
# copied by a POST_BUILD step of each target in TARGETS.
#
#   conspire_notices_use (<target> <component>...)   a target that only includes a component's headers

include_guard (GLOBAL)

function (conspire_notices_use target)
    set_property (TARGET ${target} APPEND PROPERTY CONSPIRE_NOTICES ${ARGN})
endfunction()

function (conspire_third_party_notices)
    cmake_parse_arguments (arg "" "NAME;TITLE" "TARGETS;ALSO;COMPONENTS;DESTINATIONS" ${ARGN})
    if (NOT arg_NAME OR NOT arg_TARGETS)
        message (FATAL_ERROR "conspire_third_party_notices: NAME and TARGETS are required")
    endif()
    set (text "${CMAKE_BINARY_DIR}/notices/${arg_NAME}.txt")
    # The same NAME may be given again for more targets (one text, several places): it is written once.
    set_property (GLOBAL APPEND PROPERTY CONSPIRE_NOTICES_${arg_NAME}_TARGETS ${arg_TARGETS} ${arg_ALSO})
    set_property (GLOBAL APPEND PROPERTY CONSPIRE_NOTICES_${arg_NAME}_COMPONENTS ${arg_COMPONENTS})
    if (arg_TITLE)
        set_property (GLOBAL PROPERTY CONSPIRE_NOTICES_${arg_NAME}_TITLE "${arg_TITLE}")
    endif()
    get_property (scheduled GLOBAL PROPERTY CONSPIRE_NOTICES_${arg_NAME}_SCHEDULED)
    if (NOT scheduled)
        set_property (GLOBAL PROPERTY CONSPIRE_NOTICES_${arg_NAME}_SCHEDULED ON)
        # A deferred call reads its variables when it runs, so the name goes in as written text.
        cmake_language (EVAL CODE
            "cmake_language (DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]] CALL _conspire_write_notices [[${arg_NAME}]])")
    endif()

    foreach (target IN LISTS arg_TARGETS)
        set (destinations ${arg_DESTINATIONS})
        if (NOT destinations)
            get_target_property (bundle ${target} MACOSX_BUNDLE)
            if (APPLE AND bundle)
                set (destinations "$<TARGET_BUNDLE_CONTENT_DIR:${target}>/Resources")
            else()
                set (destinations "$<TARGET_FILE_DIR:${target}>")
            endif()
        endif()
        foreach (dir IN LISTS destinations)
            add_custom_command (TARGET ${target} POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E make_directory "${dir}"
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${text}" "${dir}/THIRD-PARTY-NOTICES.txt"
                VERBATIM)
        endforeach()
    endforeach()
endfunction()

# Every component a set of targets carries, walking what they link, and what that links.
function (conspire_notice_components out)
    set (queue ${ARGN})
    set (seen)
    set (found)
    while (queue)
        list (POP_FRONT queue item)
        if (item IN_LIST seen)
            continue()
        endif()
        list (APPEND seen "${item}")
        foreach (pair IN LISTS CONSPIRE_NOTICE_TARGET_MAP)
            string (REPLACE "=" ";" pair "${pair}")
            list (GET pair 0 name)
            list (GET pair 1 component)
            if (item STREQUAL name)
                list (APPEND found ${component})
            endif()
        endforeach()
        if (NOT TARGET "${item}")
            continue()
        endif()
        get_target_property (aliased "${item}" ALIASED_TARGET)
        if (aliased)
            list (APPEND queue "${aliased}")
        endif()
        get_target_property (declared "${item}" CONSPIRE_NOTICES)
        if (declared)
            list (APPEND found ${declared})
        endif()
        foreach (property IN ITEMS LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
            get_target_property (libraries "${item}" ${property})
            if (NOT libraries)
                continue()
            endif()
            foreach (library IN LISTS libraries)
                # $<LINK_ONLY:x> is how CMake records a static library's private dependency.
                if (library MATCHES "^\\$<LINK_ONLY:([^>]+)>$")
                    set (library "${CMAKE_MATCH_1}")
                elseif (library MATCHES "^\\$<")
                    continue()
                endif()
                list (APPEND queue "${library}")
            endforeach()
        endforeach()
    endwhile()
    list (REMOVE_DUPLICATES found)
    set (${out} ${found} PARENT_SCOPE)
endfunction()

function (_conspire_python_licence out)
    set (${out} "" PARENT_SCOPE)
    set (candidates)
    if (Python3_STDLIB)
        list (APPEND candidates "${Python3_STDLIB}/LICENSE.txt" "${Python3_STDLIB}/../LICENSE.txt")
    endif()
    if (Python3_EXECUTABLE)
        get_filename_component (home "${Python3_EXECUTABLE}" DIRECTORY)
        list (APPEND candidates "${home}/LICENSE.txt" "${home}/../LICENSE.txt")
    endif()
    foreach (file IN LISTS candidates)
        if (EXISTS "${file}")
            set (${out} "${file}" PARENT_SCOPE)
            return()
        endif()
    endforeach()
endfunction()

function (_conspire_write_notices name)
    # Runs at the end of the top folder, where an include from a subfolder left no variables.
    include ("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../thirdparty/notices/Components.cmake")
    get_property (targets GLOBAL PROPERTY CONSPIRE_NOTICES_${name}_TARGETS)
    get_property (extra GLOBAL PROPERTY CONSPIRE_NOTICES_${name}_COMPONENTS)
    get_property (title GLOBAL PROPERTY CONSPIRE_NOTICES_${name}_TITLE)
    if (NOT title)
        set (title "${name}")
    endif()
    conspire_notice_components (found ${targets})
    list (APPEND found ${extra})

    set (body "")
    set (index "")
    foreach (component IN LISTS CONSPIRE_NOTICE_COMPONENTS)   # always in the registry's order
        if (NOT component IN_LIST found)
            continue()
        endif()
        set (files ${CONSPIRE_NOTICE_${component}_FILES})
        if (component STREQUAL "python")
            _conspire_python_licence (files)
        endif()
        string (APPEND index "  - ${CONSPIRE_NOTICE_${component}_TITLE} (${CONSPIRE_NOTICE_${component}_LICENCE})\n")
        string (APPEND body "\n==============================================================================\n"
                            "${CONSPIRE_NOTICE_${component}_TITLE}\n"
                            "Licence: ${CONSPIRE_NOTICE_${component}_LICENCE}\n"
                            "Source:  ${CONSPIRE_NOTICE_${component}_SOURCE}\n"
                            "==============================================================================\n\n")
        if (NOT files AND component STREQUAL "python")
            # The full text must ship with an embedded CPython; a link to it is not enough.
            message (FATAL_ERROR "${name} embeds CPython, but its LICENSE.txt was not found beside "
                                 "Python (Python3_STDLIB: ${Python3_STDLIB}). Install a Python that has it.")
        endif()
        foreach (file IN LISTS files)
            if (NOT EXISTS "${file}")
                message (FATAL_ERROR "Third-party notice for ${component} is missing: ${file}")
            endif()
            file (READ "${file}" licence)
            string (APPEND body "${licence}\n")
        endforeach()
    endforeach()

    # This file covers the native code: what is compiled and linked into the program. The web page a
    # program shows carries its own notices.
    set (scope "This file covers the code compiled into the program. The web page it shows has notices of its own.\n")
    if (index)
        string (CONCAT text "THIRD-PARTY NOTICES\n\nThird-party code compiled into ${title}, each used under its "
                            "own licence, given in full below:\n\n${index}\n${scope}${body}")
    else()
        set (text "THIRD-PARTY NOTICES\n\nNo third-party code is compiled into ${title}.\n${scope}")
    endif()
    set (path "${CMAKE_BINARY_DIR}/notices/${name}.txt")
    file (WRITE "${path}.new" "${text}")
    file (COPY_FILE "${path}.new" "${path}" ONLY_IF_DIFFERENT)
    file (REMOVE "${path}.new")
endfunction()
