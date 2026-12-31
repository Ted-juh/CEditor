# CONspire on our own code (Modus Operandi plan, step 10). A project of its own, as
# INFOrmant is, so the old framework is never even found:
#
#   (cd CE/web && npm ci && npm run build)
#   cmake -S CE/conspire -B build/conspire -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/conspire
#   ctest --test-dir build/conspire --output-on-failure
#
# The program shows CE/web/dist from disk (src/Main.cpp says how it finds it).

cmake_minimum_required (VERSION 3.22)
project (CONspire VERSION 0.2.0 LANGUAGES C CXX)

set (CMAKE_CXX_STANDARD 20)
set (CMAKE_CXX_STANDARD_REQUIRED ON)
set (CMAKE_CXX_EXTENSIONS OFF)

option (CONSPIRE_TESTS "Build CONspire's tests" ON)

if (MSVC)
    set (CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

set (THIRDPARTY "${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty")
if (NOT TARGET cv_value)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/value" cv_value)
endif()
if (NOT TARGET cb_base)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/base" cb_base)
endif()
if (NOT TARGET co_osc)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/osc" co_osc)
endif()
if (NOT TARGET cm_midi)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/midi" cm_midi)
endif()
if (NOT TARGET conspire_device_profile)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/deviceprofile" conspire_device_profile)
endif()

if (NOT TARGET cl_licensing)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/licensing" cl_licensing)
endif()

if (NOT TARGET ce_window)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/window" ce_window)
endif()

# Everything but main(), so the tests use the same code.
add_library (conspire_core STATIC src/Bridge.cpp src/FileAccess.cpp src/Session.cpp src/ScriptFiles.cpp src/Exports.cpp src/ComponentLibrary.cpp src/Licence.cpp)
target_include_directories (conspire_core PUBLIC src)
target_link_libraries (conspire_core PUBLIC cv_value cb_base co_osc cm_midi conspire_device_profile cl_licensing)
if (MSVC)
    target_compile_options (conspire_core PUBLIC /utf-8 /permissive- /W4 /EHsc /bigobj)
else()
    target_compile_options (conspire_core PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()

include ("${CMAKE_CURRENT_SOURCE_DIR}/cmake/MacDialogs.cmake")
add_executable (CONspire WIN32 MACOSX_BUNDLE src/Main.cpp src/Platform.cpp)
target_link_libraries (CONspire PRIVATE conspire_core ce_window)
include ("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/ProgramIcon.cmake")
ce_program_icon (CONspire conspire)
# A release names the public key its licence codes are checked against (a PEM, or the text of one).
# Without it, CONspire checks no licence and counts as Pro (src/Licence.h).
set (CONSPIRE_LICENCE_PUBLIC_KEY "" CACHE STRING "The public key CONspire's licence codes are checked against")
if (CONSPIRE_LICENCE_PUBLIC_KEY)
    string (REPLACE "\n" "\\n" _conspire_key "${CONSPIRE_LICENCE_PUBLIC_KEY}")
    string (REPLACE "\"" "\\\"" _conspire_key "${_conspire_key}")
    # A key of both kinds has a ';' in it, which CMake would split into two definitions.
    string (REPLACE ";" "\\;" _conspire_key "${_conspire_key}")
    target_compile_definitions (CONspire PRIVATE "CONSPIRE_LICENCE_PUBLIC_KEY=\"${_conspire_key}\"")
endif()
conspire_mac_dialogs (CONspire)
if (MSVC)
    target_link_options (CONspire PRIVATE /ENTRY:mainCRTStartup)
endif()
if (WIN32)
    target_link_libraries (CONspire PRIVATE dwmapi)
endif()

if (CONSPIRE_TESTS)
    enable_testing()
    add_executable (CONspireBridgeTests tests/BridgeTests.cpp)
    target_link_libraries (CONspireBridgeTests PRIVATE conspire_core)
    add_test (NAME CONspireBridge COMMAND CONspireBridgeTests)
    add_executable (CONspireMidiCiTests tests/MidiCiTests.cpp)
    target_link_libraries (CONspireMidiCiTests PRIVATE conspire_core)
    add_test (NAME CONspireMidiCi COMMAND CONspireMidiCiTests)

    add_test (NAME CONspireHasNoJuce
              COMMAND "${CMAKE_COMMAND}" "-DSOURCES=${CMAKE_CURRENT_SOURCE_DIR}"
                      "-DPROGRAM=$<TARGET_FILE:CONspire>" "-DCACHE=${CMAKE_BINARY_DIR}/CMakeCache.txt"
                      -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckNoJuce.cmake")
endif()

if (APPLE)
    include ("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/MacBundle.cmake")
    ce_mac_bundle (CONspire org.conspire.conspire web/dist profiles)
endif ()

# The third-party notices that go with the program (CE/cmake/ThirdPartyNotices.cmake).
include ("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/ThirdPartyNotices.cmake")
conspire_third_party_notices (NAME CONspire TARGETS CONspire)
