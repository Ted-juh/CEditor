# CheckNoChocGui.cmake — fails when a program's sources use choc's window, web view or message loop,
# which CE/core/window replaced (Modus Operandi plan, step 17).
#
#   cmake "-DSOURCES=<folder>;<folder>..." -P CheckNoChocGui.cmake
#
# Looks in the C++ and Objective-C++ sources and the CMake files under each folder, leaving out
# vendored code (thirdparty) and this file, which has to name what it looks for.

cmake_policy (VERSION 3.22)

set (pattern "choc/gui/|choc::ui::|choc::messageloop|choc_WebView|choc_DesktopWindow|choc_MessageLoop")
set (found "")
foreach (folder IN LISTS SOURCES)
    file (GLOB_RECURSE files LIST_DIRECTORIES false
          "${folder}/*.h" "${folder}/*.hpp" "${folder}/*.cpp" "${folder}/*.mm" "${folder}/*.txt" "${folder}/*.cmake")
    foreach (file IN LISTS files)
        if (file MATCHES "/thirdparty/|CheckNoChocGui\\.cmake$")
            continue()
        endif()
        file (STRINGS "${file}" lines REGEX "${pattern}")
        foreach (line IN LISTS lines)
            string (APPEND found "  ${file}: ${line}\n")
        endforeach()
    endforeach()
endforeach()

if (found)
    message (FATAL_ERROR "These use choc's window, web view or message loop; use CE/core/window (cw::) instead:\n${found}")
endif()
message (STATUS "No choc window, web view or message loop in the programs")
