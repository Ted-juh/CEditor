# ce_program_icon (<target> <name>): on Windows, puts tools/installer/<name>.ico in the program as
# resource 1: the icon Explorer, the Start menu, the taskbar and the window show
# (AppWindowWin32.cpp loads it from there). Elsewhere it does nothing: the Linux packages install
# tools/installer/<name>.svg, which the .ico files are drawn from.
get_filename_component (CE_PROGRAM_ICONS "${CMAKE_CURRENT_LIST_DIR}/../../tools/installer" ABSOLUTE)

function (ce_program_icon target name)
    if (NOT WIN32)
        return()
    endif()
    set (icon "${CE_PROGRAM_ICONS}/${name}.ico")
    set (script "${CMAKE_CURRENT_BINARY_DIR}/${name}-icon.rc")
    file (CONFIGURE OUTPUT "${script}" CONTENT "1 ICON \"@icon@\"\n" @ONLY)
    set_source_files_properties ("${script}" PROPERTIES OBJECT_DEPENDS "${icon}")
    target_sources (${target} PRIVATE "${script}")
endfunction()
