# CheckNoJuce.cmake — fails when Interrogator includes, links or mentions JUCE (Modus Operandi plan, 7.1).
#
#   cmake -DSOURCES=<CE/interrogator> -DPROGRAM=<built program> -DCACHE=<CMakeCache.txt> -P CheckNoJuce.cmake
#
# Three places it could come in:
#   1. Interrogator's own sources, CMake files and the page's sources: the word, in any case.
#   2. The build's cache: a JUCE package, module or path found while configuring.
#   3. The built program: JUCE's names in its symbols or strings (a static library pulled in
#      by accident leaves them there even when no source of ours mentions it).
# This file itself is left out of 1, since it has to name what it looks for, and so is the check's
# own name where CMakeLists.txt calls it ("NoJuce").

cmake_policy (VERSION 3.22)

set (pattern "[Jj][Uu][Cc][Ee]")
set (found "")

file (GLOB_RECURSE own LIST_DIRECTORIES false
      "${SOURCES}/*.h" "${SOURCES}/*.hpp" "${SOURCES}/*.cpp" "${SOURCES}/*.mm" "${SOURCES}/*.txt" "${SOURCES}/*.cmake" "${SOURCES}/*.cmd"
      "${SOURCES}/*.in" "${SOURCES}/*.desktop" "${SOURCES}/*.svg"
      "${SOURCES}/../web/src/Interrogator/*" "${SOURCES}/../web/interrogator.html" "${SOURCES}/../web/vite.interrogator.config.js")
foreach (file IN LISTS own)
    if (file MATCHES "CheckNoJuce\\.cmake$")
        continue()
    endif()
    file (STRINGS "${file}" lines REGEX "${pattern}")
    foreach (line IN LISTS lines)
        string (REPLACE "NoJuce" "" rest "${line}")
        if (rest MATCHES "${pattern}")
            string (APPEND found "  source ${file}: ${line}\n")
        endif()
    endforeach()
endforeach()

if (CACHE AND EXISTS "${CACHE}")
    file (STRINGS "${CACHE}" lines REGEX "${pattern}")
    foreach (line IN LISTS lines)
        string (APPEND found "  build cache: ${line}\n")
    endforeach()
endif()

if (PROGRAM)
    if (NOT EXISTS "${PROGRAM}")
        message (FATAL_ERROR "The program to check is not built: ${PROGRAM}")
    endif()
    # Case-sensitive here: the namespace and the macros are spelled juce:: and JUCE_, and a run of
    # random bytes in a binary matches four letters in any case far too easily.
    file (STRINGS "${PROGRAM}" lines REGEX "juce::|juce_|JUCE_|JUCE |Juce")
    foreach (line IN LISTS lines)
        string (APPEND found "  program: ${line}\n")
    endforeach()
endif()

if (found)
    message (FATAL_ERROR "Interrogator must not include, link or mention JUCE, and it does:\n${found}")
endif()
message (STATUS "No JUCE in Interrogator's sources, build or program")
