# HoSTage on our own code (Modus Operandi plan, step 13). A project of its own, as CONspire is, so
# the old framework is never even found:
#
#   cmake -S CE/hostage -B build/hostage -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/hostage
#   ctest --test-dir build/hostage --output-on-failure
#
# What is here so far: the service's header (src/HostService.h), the small headers it needs that
# are ported, and a test that the header compiles on its own. PORTING.md says how the rest is
# ported and who ports which part; the .cpp files join hostage_core as they land.

cmake_minimum_required (VERSION 3.22)
project (HoSTage VERSION 0.1.0 LANGUAGES C CXX)

set (CMAKE_CXX_STANDARD 20)
set (CMAKE_CXX_STANDARD_REQUIRED ON)
set (CMAKE_CXX_EXTENSIONS OFF)

option (HOSTAGE_TESTS "Build HoSTage's tests" ON)

if (MSVC)
    set (CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/value" cv_value)
add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/base" cb_base)
add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/osc" co_osc)
add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/midi" cm_midi)
add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/licensing" cl_licensing)

# Everything but main(), so the tests use the same code. HostService_<n>.cpp join it as they are
# ported (PORTING.md, "The ranges").
add_library (hostage_core STATIC src/Ctrl49Protocol.cpp src/Ctrl49RackDisplay.cpp
            src/Ctrl49PerformanceDisplay.cpp src/SurfaceBrowse.cpp src/SurfaceProfile.cpp src/PlatformMatrix.cpp
            src/SupportBundle.cpp src/ZipWriter.cpp)
target_include_directories (hostage_core PUBLIC src)
target_link_libraries (hostage_core PUBLIC cv_value cb_base co_osc cm_midi cl_licensing)
if (WIN32)
    # PlatformMatrix.cpp's Windows readiness rows: the notification state and Windows Update's COM.
    target_link_libraries (hostage_core PRIVATE ole32 shell32)
endif()
if (MSVC)
    target_compile_options (hostage_core PUBLIC /utf-8 /permissive- /W4 /EHsc /bigobj)
else()
    target_compile_options (hostage_core PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()

if (HOSTAGE_TESTS)
    enable_testing()

    # The header compiles in a file of its own, with what is not ported yet only declared.
    add_executable (HoSTageHeaderTests tests/HeaderCompiles.cpp)
    target_link_libraries (HoSTageHeaderTests PRIVATE hostage_core)
    if (NOT MSVC)
        target_compile_options (HoSTageHeaderTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test (NAME HoSTageHeader COMMAND HoSTageHeaderTests)

    # The network and support pieces: tablet remote and band follower over loopback, the support
    # bundle's zip, the CTRL49 profile's conformance, the platform matrix.
    add_executable (HoSTageNetAndSupportTests tests/NetAndSupportTests.cpp)
    target_link_libraries (HoSTageNetAndSupportTests PRIVATE hostage_core)
    add_test (NAME HoSTageNetAndSupport COMMAND HoSTageNetAndSupportTests)

    add_test (NAME HoSTageHasNoJuce
              COMMAND "${CMAKE_COMMAND}" "-DSOURCES=${CMAKE_CURRENT_SOURCE_DIR}"
                      "-DPROGRAM=$<TARGET_FILE:HoSTageHeaderTests>" "-DCACHE=${CMAKE_BINARY_DIR}/CMakeCache.txt"
                      -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckNoJuce.cmake")
endif()
