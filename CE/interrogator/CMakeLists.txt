# Interrogator — makes device profiles (Modus Operandi plan, step 9), on choc and our own code.
# A project of its own, as INFOrmant and CONspire are, so the old framework is never even found:
#
#   (cd CE/web && npm ci && npm run build:interrogator)
#   cmake -S CE/interrogator -B build/interrogator -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/interrogator
#   ctest --test-dir build/interrogator --output-on-failure
#
# It shares its backend with CONspire rather than copying it: the bridge to the page and the system
# dialogs (CE/conspire/src/Bridge.cpp, Platform.cpp) and the device service (CE/core/deviceprofile).
# The page is CE/web/dist-interrogator, shown from disk (src/Main.cpp says how it is found).

cmake_minimum_required (VERSION 3.22)
project (Interrogator VERSION 0.1.0 LANGUAGES C CXX)

set (CMAKE_CXX_STANDARD 20)
set (CMAKE_CXX_STANDARD_REQUIRED ON)
set (CMAKE_CXX_EXTENSIONS OFF)

option (INTERROGATOR_TESTS "Build Interrogator's tests" ON)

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
if (NOT TARGET cm_midi)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/midi" cm_midi)
endif()
if (NOT TARGET conspire_device_profile)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/deviceprofile" conspire_device_profile)
endif()

add_library (interrogator_choc INTERFACE)
target_include_directories (interrogator_choc SYSTEM INTERFACE "${THIRDPARTY}/choc")
if (WIN32)
    target_link_libraries (interrogator_choc INTERFACE ole32 oleaut32 shell32 user32 gdi32 uuid advapi32 version dwmapi)
elseif (APPLE)
    target_link_libraries (interrogator_choc INTERFACE "-framework WebKit" "-framework CoreServices")
else()
    find_package (PkgConfig REQUIRED)
    pkg_check_modules (gtk3 REQUIRED IMPORTED_TARGET gtk+-3.0)
    pkg_check_modules (webkit2 REQUIRED IMPORTED_TARGET webkit2gtk-4.1)
    find_package (Threads REQUIRED)
    target_link_libraries (interrogator_choc INTERFACE PkgConfig::gtk3 PkgConfig::webkit2 Threads::Threads)
endif()

# What Interrogator shares with CONspire's program: the page's bridge and the system's dialogs.
add_library (interrogator_shell STATIC "${CONSPIRE_SRC}/Bridge.cpp" "${CONSPIRE_SRC}/Platform.cpp")
conspire_mac_dialogs (interrogator_shell)
target_include_directories (interrogator_shell PUBLIC "${CONSPIRE_SRC}")
target_link_libraries (interrogator_shell PUBLIC cv_value cb_base interrogator_choc)

add_executable (Interrogator WIN32 MACOSX_BUNDLE src/Main.cpp)
target_link_libraries (Interrogator PRIVATE interrogator_shell cm_midi conspire_device_profile)
if (MSVC)
    target_compile_options (Interrogator PRIVATE /utf-8 /permissive- /W4 /EHsc /bigobj)
    target_link_options (Interrogator PRIVATE /ENTRY:mainCRTStartup)
else()
    target_compile_options (Interrogator PRIVATE -Wall -Wextra)
endif()

if (INTERROGATOR_TESTS)
    enable_testing()

    # A profile saved where Interrogator saves opens in the device service CONspire uses, and the
    # simulated synth answers for it: tests/OpenProfile.cpp, given a saved .mo-device.json.
    add_executable (InterrogatorOpenProfile tests/OpenProfile.cpp)
    target_link_libraries (InterrogatorOpenProfile PRIVATE conspire_device_profile cm_midi)
    add_test (NAME InterrogatorProfileOpens
              COMMAND InterrogatorOpenProfile "${CMAKE_CURRENT_SOURCE_DIR}/../profiles/test/roland-gaia-sh01.mo-device.json")

    add_test (NAME InterrogatorHasNoJuce
              COMMAND "${CMAKE_COMMAND}"
                      "-DSOURCES=${CMAKE_CURRENT_SOURCE_DIR}"
                      "-DPROGRAM=$<TARGET_FILE:Interrogator>"
                      "-DCACHE=${CMAKE_BINARY_DIR}/CMakeCache.txt"
                      -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckNoJuce.cmake")
endif()

if (APPLE)
    include ("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/MacBundle.cmake")
    ce_mac_bundle (Interrogator org.conspire.interrogator web/dist-interrogator profiles)
endif ()
