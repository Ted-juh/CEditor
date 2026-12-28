# CheckNoClapWrapper.cmake — fails when anything outside CE/thirdparty names the CLAP-to-VST3 wrapper
# library the player used to be built with. The VST3 is our own adapter now (src/vst3, Modus
# Operandi plan step 17) on Steinberg's interface headers, and that library is no longer vendored.
#
#   cmake -DROOT=<repository> -P CheckNoClapWrapper.cmake
#
# Searches every file git tracks or would track (`git grep --untracked`, which skips ignored ones);
# without git (a source archive), the sources, CMake files, scripts and documents under CE, tools
# and docs.

cmake_policy (VERSION 3.22)

set (pattern "clap-wrapper|clap_wrapper|make_clapfirst")
set (self "CE/plugin-probe/cmake/CheckNoClapWrapper.cmake")
set (found "")

find_program (GIT_PROGRAM git)
if (GIT_PROGRAM AND EXISTS "${ROOT}/.git")
    execute_process (COMMAND "${GIT_PROGRAM}" -C "${ROOT}" grep --untracked -n -I -i -E "${pattern}" -- . ":!CE/thirdparty" ":!${self}"
                     OUTPUT_VARIABLE found RESULT_VARIABLE status)
    if (NOT status EQUAL 0 AND NOT status EQUAL 1)
        message (FATAL_ERROR "git grep failed (${status}) in ${ROOT}")
    endif()
else()
    file (GLOB_RECURSE files LIST_DIRECTORIES false
          "${ROOT}/CE/*.h" "${ROOT}/CE/*.cpp" "${ROOT}/CE/*.mm" "${ROOT}/CE/*CMakeLists.txt" "${ROOT}/CE/*.cmake"
          "${ROOT}/CE/*.js" "${ROOT}/CE/*.mjs" "${ROOT}/CE/*.md" "${ROOT}/CE/*.txt"
          "${ROOT}/tools/*.mjs" "${ROOT}/tools/*.ps1" "${ROOT}/tools/*.cmake" "${ROOT}/docs/*.md" "${ROOT}/*.md")
    foreach (file IN LISTS files)
        if (file MATCHES "/node_modules/|/thirdparty/|/dist[^/]*/" OR file MATCHES "CheckNoClapWrapper\\.cmake$")
            continue()
        endif()
        file (STRINGS "${file}" lines REGEX "[Cc][Ll][Aa][Pp][-_][Ww][Rr][Aa][Pp][Pp][Ee][Rr]|make_clapfirst")
        foreach (line IN LISTS lines)
            string (APPEND found "${file}: ${line}\n")
        endforeach()
    endforeach()
endif()

if (found)
    message (FATAL_ERROR "The VST3 is our own adapter, and these still name the old wrapper library:\n${found}")
endif()
message (STATUS "Nothing outside CE/thirdparty names the old wrapper library")
