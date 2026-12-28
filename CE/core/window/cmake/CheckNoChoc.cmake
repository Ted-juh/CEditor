# CheckNoChoc.cmake — fails when anything outside CE/thirdparty names choc's code: an include
# (choc/...), a namespace (choc::...) or a file or macro (choc_...). The suite's windows, web views,
# JSON, values and JavaScript are our own code now (Modus Operandi plan, step 17), and choc is no
# longer vendored. The patterns are those three spellings so that words such as "chocolate" (a CSS
# colour the scripting sources list) and "choco" (Chocolatey, in the workflows) do not count.
#
#   cmake -DROOT=<repository> -P CheckNoChoc.cmake
#
# Searches every file git tracks or would track (`git grep --untracked`, which skips ignored ones); without git (a source archive), the C++,
# Objective-C++, CMake, JavaScript and Svelte sources of the programs, CE/core and CE/web.

cmake_policy (VERSION 3.22)

set (pattern "choc/|choc::|choc_")
set (self "CE/core/window/cmake/CheckNoChoc.cmake")
set (found "")

find_program (GIT_PROGRAM git)
if (GIT_PROGRAM AND EXISTS "${ROOT}/.git")
    execute_process (COMMAND "${GIT_PROGRAM}" -C "${ROOT}" grep --untracked -n -I -E "${pattern}" -- . ":!CE/thirdparty" ":!${self}"
                     OUTPUT_VARIABLE found RESULT_VARIABLE status)
    if (NOT status EQUAL 0 AND NOT status EQUAL 1)
        message (FATAL_ERROR "git grep failed (${status}) in ${ROOT}")
    endif()
else()
    foreach (folder conspire hostage informant interrogator forger plugin-probe core web/src web/test)
        file (GLOB_RECURSE files LIST_DIRECTORIES false
              "${ROOT}/CE/${folder}/*.h" "${ROOT}/CE/${folder}/*.hpp" "${ROOT}/CE/${folder}/*.cpp"
              "${ROOT}/CE/${folder}/*.mm" "${ROOT}/CE/${folder}/CMakeLists.txt" "${ROOT}/CE/${folder}/*.cmake"
              "${ROOT}/CE/${folder}/*.js" "${ROOT}/CE/${folder}/*.mjs" "${ROOT}/CE/${folder}/*.svelte")
        foreach (file IN LISTS files)
            if (file MATCHES "/node_modules/|/thirdparty/" OR file MATCHES "CheckNoChoc\\.cmake$")
                continue()
            endif()
            file (STRINGS "${file}" lines REGEX "${pattern}")
            foreach (line IN LISTS lines)
                string (APPEND found "${file}: ${line}\n")
            endforeach()
        endforeach()
    endforeach()
endif()

if (found)
    message (FATAL_ERROR "choc is gone from the suite, and these still name it:\n${found}")
endif()
message (STATUS "Nothing outside CE/thirdparty names choc")
