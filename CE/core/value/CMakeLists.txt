# cv: the value type of the Modus Operandi plan, step 7 (CE/core/value/README.md).
#
# A project of its own, with no framework, as INFOrmant is:
#
#   cmake -S CE/core/value -B build/value -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/value
#   ctest --test-dir build/value --output-on-failure
#
# Other projects take it in with add_subdirectory and link cv_value.

cmake_minimum_required (VERSION 3.22)
project (cvValue VERSION 0.1.0 LANGUAGES CXX)

if (PROJECT_IS_TOP_LEVEL)
    set (CMAKE_CXX_STANDARD 20)
    set (CMAKE_CXX_STANDARD_REQUIRED ON)
    set (CMAKE_CXX_EXTENSIONS OFF)
endif()

option (CV_VALUE_TESTS "Build the value type's tests" ${PROJECT_IS_TOP_LEVEL})

add_library (cv_value STATIC src/Value.cpp src/Json.cpp)
target_include_directories (cv_value PUBLIC include
                                     PRIVATE ../base/include)   # cb/Number.h, a header of its own
target_compile_features (cv_value PUBLIC cxx_std_20)
if (MSVC)
    target_compile_options (cv_value PRIVATE /utf-8 /permissive- /W4 /EHsc)
else()
    target_compile_options (cv_value PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
endif()

if (CV_VALUE_TESTS)
    enable_testing()
    add_executable (cvValueTests tests/ValueTests.cpp)
    target_link_libraries (cvValueTests PRIVATE cv_value)
    add_test (NAME cvValue COMMAND cvValueTests)

    add_executable (cvRoundTrip tests/RoundTrip.cpp)
    target_link_libraries (cvRoundTrip PRIVATE cv_value)

    # Plan 7.1: a test that fails when this target includes, links or mentions the old framework.
    add_test (NAME cvValueHasNoJuce
              COMMAND "${CMAKE_COMMAND}"
                      "-DSOURCES=${CMAKE_CURRENT_SOURCE_DIR}"
                      "-DPROGRAM=$<TARGET_FILE:cvValueTests>"
                      "-DCACHE=${CMAKE_BINARY_DIR}/CMakeCache.txt"
                      -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckNoJuce.cmake")
endif()
