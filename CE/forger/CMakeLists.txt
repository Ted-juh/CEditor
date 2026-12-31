# Forger: the one-component designer of the Modus Operandi plan (step 11), on our own code.
# A project of its own, as INFOrmant and CONspire are, so the old framework is never even found:
#
#   (cd CE/web && npm ci && npm run build:forger)
#   cmake -S CE/forger -B build/forger -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/forger
#   ctest --test-dir build/forger --output-on-failure
#
# The program shows CE/web/dist-forger from disk (src/Main.cpp says how it finds it, and which
# variables change that). It shares CONspire's bridge, file dialogs, file grants and component
# library folder (CE/conspire/src), compiled in here: Forger links nothing of CONspire's program.

cmake_minimum_required (VERSION 3.22)
project (Forger VERSION 0.1.0 LANGUAGES C CXX)

set (CMAKE_CXX_STANDARD 20)
set (CMAKE_CXX_STANDARD_REQUIRED ON)
set (CMAKE_CXX_EXTENSIONS OFF)

option (FORGER_TESTS "Build Forger's checks" ON)

if (MSVC)
    set (CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

set (THIRDPARTY "${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty")
set (CONSPIRE_SRC "${CMAKE_CURRENT_SOURCE_DIR}/../conspire/src")
include ("${CONSPIRE_SRC}/../cmake/MacDialogs.cmake")   # the dialogs' macOS half
if (NOT TARGET cv_value)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/value" cv_value)
endif()
if (NOT TARGET cb_base)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/base" cb_base)
endif()

if (NOT TARGET ce_window)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/window" ce_window)
endif()

add_executable (Forger WIN32 MACOSX_BUNDLE
    src/Main.cpp
    "${CONSPIRE_SRC}/Bridge.cpp"
    "${CONSPIRE_SRC}/FileAccess.cpp"
    "${CONSPIRE_SRC}/ComponentLibrary.cpp"
    "${CONSPIRE_SRC}/Platform.cpp")
include ("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/ProgramIcon.cmake")
ce_program_icon (Forger forger)
conspire_mac_dialogs (Forger)
target_include_directories (Forger PRIVATE "${CONSPIRE_SRC}")
target_link_libraries (Forger PRIVATE cv_value cb_base ce_window)
if (WIN32)
    target_link_libraries (Forger PRIVATE dwmapi)
endif()
if (MSVC)
    target_compile_options (Forger PRIVATE /utf-8 /permissive- /W4 /EHsc /bigobj)
    target_link_options (Forger PRIVATE /ENTRY:mainCRTStartup)
else()
    target_compile_options (Forger PRIVATE -Wall -Wextra)
endif()

if (FORGER_TESTS)
    enable_testing()
    # Plan 7.1: fails when Forger includes, links or mentions the old framework.
    add_test (NAME ForgerHasNoJuce
              COMMAND "${CMAKE_COMMAND}" "-DSOURCES=${CMAKE_CURRENT_SOURCE_DIR}"
                      "-DPROGRAM=$<TARGET_FILE:Forger>" "-DCACHE=${CMAKE_BINARY_DIR}/CMakeCache.txt"
                      -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckNoJuce.cmake")
endif()

if (APPLE)
    include ("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/MacBundle.cmake")
    ce_mac_bundle (Forger org.conspire.forger web/dist-forger)
endif ()

# The third-party notices that go with the program (CE/cmake/ThirdPartyNotices.cmake).
include ("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/ThirdPartyNotices.cmake")
conspire_third_party_notices (NAME Forger TARGETS Forger)
