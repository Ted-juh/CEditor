# CheckNoJuce.cmake — fails when Forger includes, links or mentions JUCE (Modus Operandi plan, 7.1).
#
#   cmake -DSOURCES=<CE/forger> -DPROGRAM=<built program> -DCACHE=<CMakeCache.txt> -P CheckNoJuce.cmake
#
# As INFOrmant's check (CE/informant/cmake/CheckNoJuce.cmake), over three places:
#   1. Forger's own sources and CMake files, the CONspire sources it compiles in, and its page's
#      own sources (src/Forger, forger.html, vite.forger.config.js): the word, in any case.
#   2. The build's cache: a JUCE package, module or path found while configuring.
#   3. The built program: JUCE's names in its symbols or strings.
# This file is left out of 1, since it has to name what it looks for, and so is the check's own
# name where CMakeLists.txt calls it ("NoJuce").

cmake_policy (VERSION 3.22)

set (pattern "[Jj][Uu][Cc][Ee]")
set (found "")

set (conspire "${SOURCES}/../conspire/src")
file (GLOB_RECURSE own LIST_DIRECTORIES false
      "${SOURCES}/*.h" "${SOURCES}/*.cpp" "${SOURCES}/*.mm" "${SOURCES}/*.txt" "${SOURCES}/*.cmake"
      "${conspire}/Bridge.*" "${conspire}/FileAccess.*" "${conspire}/ComponentLibrary.*" "${conspire}/Platform.*"
      "${SOURCES}/../web/src/Forger/*" "${SOURCES}/../web/forger.html" "${SOURCES}/../web/vite.forger.config.js")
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
    # Case-sensitive here: a run of random bytes in a binary matches four letters in any case too easily.
    file (STRINGS "${PROGRAM}" lines REGEX "juce::|juce_|JUCE_|JUCE |Juce")
    foreach (line IN LISTS lines)
        string (APPEND found "  program: ${line}\n")
    endforeach()
endif()

if (found)
    message (FATAL_ERROR "Forger must not include, link or mention JUCE, and it does:\n${found}")
endif()
message (STATUS "No JUCE in Forger's sources, build or program")
