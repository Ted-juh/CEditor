# Forger: the one-component designer of the Modus Operandi plan (step 11), on choc and our own code.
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

add_library (forger_choc INTERFACE)
target_include_directories (forger_choc SYSTEM INTERFACE "${THIRDPARTY}/choc")
if (WIN32)
    target_link_libraries (forger_choc INTERFACE ole32 oleaut32 shell32 user32 gdi32 uuid advapi32 version dwmapi)
elseif (APPLE)
    target_link_libraries (forger_choc INTERFACE "-framework WebKit" "-framework CoreServices")
else()
    find_package (PkgConfig REQUIRED)
    pkg_check_modules (gtk3 REQUIRED IMPORTED_TARGET gtk+-3.0)
    pkg_check_modules (webkit2 REQUIRED IMPORTED_TARGET webkit2gtk-4.1)
    find_package (Threads REQUIRED)
    target_link_libraries (forger_choc INTERFACE PkgConfig::gtk3 PkgConfig::webkit2 Threads::Threads)
endif()

add_executable (Forger WIN32 MACOSX_BUNDLE
    src/Main.cpp
    "${CONSPIRE_SRC}/Bridge.cpp"
    "${CONSPIRE_SRC}/FileAccess.cpp"
    "${CONSPIRE_SRC}/ComponentLibrary.cpp"
    "${CONSPIRE_SRC}/Platform.cpp")
conspire_mac_dialogs (Forger)
target_include_directories (Forger PRIVATE "${CONSPIRE_SRC}")
target_link_libraries (Forger PRIVATE cv_value cb_base forger_choc)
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
