# CheckNoJuce.cmake — fails when a program of the shell includes, links or mentions JUCE (Modus
# Operandi plan, 7.1).
#
#   cmake "-DNAME=INFOrmant" "-DSOURCES=<CE/informant>;<CE/shell>" "-DPAGE=<page files and globs>"
#         -DPROGRAM=<built program> -DCACHE=<CMakeCache.txt> -P CheckNoJuce.cmake
#
# Three places it could come in:
#   1. The program's own sources, the shared ones (CE/shell), their CMake files and the page's
#      sources: the word, in any case.
#   2. The build's cache: a JUCE package, module or path found while configuring.
#   3. The built program: JUCE's names in its symbols or strings (a static library pulled in
#      by accident leaves them there even when no source of ours mentions it).
# This file itself is left out of 1, since it has to name what it looks for, and so is the check's
# own name where a CMakeLists.txt calls it ("NoJuce").

cmake_policy (VERSION 3.22)

set (pattern "[Jj][Uu][Cc][Ee]")
set (found "")

set (globs ${PAGE})
foreach (dir IN LISTS SOURCES)
    list (APPEND globs "${dir}/*.h" "${dir}/*.hpp" "${dir}/*.cpp" "${dir}/*.txt" "${dir}/*.cmake" "${dir}/*.cmd")
endforeach()
file (GLOB_RECURSE own LIST_DIRECTORIES false ${globs})
if (NOT own)
    message (FATAL_ERROR "The check found no files to read; SOURCES or PAGE is wrong")
endif()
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
    message (FATAL_ERROR "${NAME} must not include, link or mention JUCE, and it does:\n${found}")
endif()
message (STATUS "No JUCE in ${NAME}'s sources, build or program")
