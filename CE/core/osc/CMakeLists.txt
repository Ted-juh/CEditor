# co: Open Sound Control for ce.osc: the codec, our own UDP and TCP sockets and the service, with no framework.
# A project of its own, as CE/core/value is:
#
#   cmake -S CE/core/osc -B build/osc -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/osc && ctest --test-dir build/osc --output-on-failure

cmake_minimum_required (VERSION 3.22)
project (coOsc VERSION 0.1.0 LANGUAGES CXX)

if (PROJECT_IS_TOP_LEVEL)
    set (CMAKE_CXX_STANDARD 20)
    set (CMAKE_CXX_STANDARD_REQUIRED ON)
    set (CMAKE_CXX_EXTENSIONS OFF)
endif()

option (CO_OSC_TESTS "Build the OSC library's tests" ${PROJECT_IS_TOP_LEVEL})

if (NOT TARGET cv_value)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../value" "${CMAKE_CURRENT_BINARY_DIR}/value")
endif()
if (NOT TARGET cb_base)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../base" "${CMAKE_CURRENT_BINARY_DIR}/base")
endif()
find_package (Threads REQUIRED)

add_library (co_osc STATIC src/OscCodec.cpp src/Udp.cpp src/Tcp.cpp src/OscService.cpp)
target_include_directories (co_osc PUBLIC include)
target_compile_features (co_osc PUBLIC cxx_std_20)
target_link_libraries (co_osc PUBLIC cv_value cb_base PRIVATE Threads::Threads)
if (WIN32)
    target_link_libraries (co_osc PRIVATE ws2_32)
endif()
if (MSVC)
    target_compile_options (co_osc PRIVATE /utf-8 /permissive- /W4 /EHsc)
else()
    target_compile_options (co_osc PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()

if (CO_OSC_TESTS)
    enable_testing()
    add_executable (coOscTests tests/OscTests.cpp)
    target_link_libraries (coOscTests PRIVATE co_osc)
    if (MSVC)
        target_compile_options (coOscTests PRIVATE /utf-8)
    endif()
    add_test (NAME coOsc COMMAND coOscTests)
    add_test (NAME coOscHasNoJuce
              COMMAND "${CMAKE_COMMAND}" "-DSOURCES=${CMAKE_CURRENT_SOURCE_DIR}"
                      "-DPROGRAM=$<TARGET_FILE:coOscTests>" "-DCACHE=${CMAKE_BINARY_DIR}/CMakeCache.txt"
                      -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckNoJuce.cmake")
endif()
