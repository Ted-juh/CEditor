# Native app layout shared by the suite and the individual projects.
# INFOrmant and the standalone player already embed their web resources.
function(ce_mac_bundle target identifier)
    set(version "${PROJECT_VERSION}")
    if(NOT version)
        set(version "0.2.0")
    endif()
    set_target_properties(${target} PROPERTIES MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_GUI_IDENTIFIER "${identifier}"
        MACOSX_BUNDLE_BUNDLE_NAME "${target}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${version}"
        MACOSX_BUNDLE_BUNDLE_VERSION "1"
        MACOSX_BUNDLE_INFO_STRING "${target}"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/MacInfo.plist.in")
    target_link_libraries(${target} PRIVATE "-framework AppKit" "-framework WebKit" "-framework CoreServices")
    foreach(relative IN LISTS ARGN)
        set(source "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../${relative}")
        file(GLOB_RECURSE assets CONFIGURE_DEPENDS LIST_DIRECTORIES false "${source}/*")
        if(NOT assets)
            message(FATAL_ERROR "Missing CE/${relative}. Build the web pages first (docs/mac-checklist.md).")
        endif()
        foreach(asset IN LISTS assets)
            file(RELATIVE_PATH path "${source}" "${asset}")
            get_filename_component(folder "Resources/${relative}/${path}" DIRECTORY)
            set_source_files_properties("${asset}" PROPERTIES
                MACOSX_PACKAGE_LOCATION "${folder}")
        endforeach()
        target_sources(${target} PRIVATE ${assets})
    endforeach()
endfunction()
