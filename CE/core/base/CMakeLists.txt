# cb: paths, files, base64, times, text, loose value reads and a lock between processes, for the
# programs of the Modus Operandi plan, with no framework. A project of its own, as CE/core/value is:
#
#   cmake -S CE/core/base -B build/base -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/base && ctest --test-dir build/base --output-on-failure

cmake_minimum_required (VERSION 3.22)
project (cbBase VERSION 0.1.0 LANGUAGES CXX)

if (PROJECT_IS_TOP_LEVEL)
    set (CMAKE_CXX_STANDARD 20)
    set (CMAKE_CXX_STANDARD_REQUIRED ON)
    set (CMAKE_CXX_EXTENSIONS OFF)
endif()

option (CB_BASE_TESTS "Build the base library's tests" ${PROJECT_IS_TOP_LEVEL})

add_library (cb_base STATIC src/Files.cpp src/ProcessLock.cpp src/Process.cpp)
target_include_directories (cb_base PUBLIC include)
target_compile_features (cb_base PUBLIC cxx_std_20)
if (WIN32)
    target_link_libraries (cb_base PUBLIC shell32 ole32)
endif()
if (MSVC)
    target_compile_options (cb_base PRIVATE /utf-8 /permissive- /W4 /EHsc)
else()
    target_compile_options (cb_base PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
endif()

if (CB_BASE_TESTS)
    enable_testing()
    add_executable (cbBaseTests tests/BaseTests.cpp)
    target_link_libraries (cbBaseTests PRIVATE cb_base)
    add_test (NAME cbBase COMMAND cbBaseTests)
    add_test (NAME cbBaseHasNoJuce
              COMMAND "${CMAKE_COMMAND}" "-DSOURCES=${CMAKE_CURRENT_SOURCE_DIR}"
                      "-DPROGRAM=$<TARGET_FILE:cbBaseTests>" "-DCACHE=${CMAKE_BINARY_DIR}/CMakeCache.txt"
                      -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckNoJuce.cmake")
endif()
