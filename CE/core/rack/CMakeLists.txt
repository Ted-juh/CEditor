# cr: HoSTage's rack engine, with no framework and no audio library: the parts, their MIDI zones
# and layers, inserts, sends, returns, buses, the master and the output pairs, rendered by our own
# routing plans; and the rack's document (RackModel), read and written as the session JSON.
# A project of its own, as CE/core/value is:
#
#   cmake -S CE/core/rack -B build/rack -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/rack && ctest --test-dir build/rack --output-on-failure

cmake_minimum_required (VERSION 3.22)
project (crRack VERSION 0.1.0 LANGUAGES CXX)

if (PROJECT_IS_TOP_LEVEL)
    set (CMAKE_CXX_STANDARD 20)
    set (CMAKE_CXX_STANDARD_REQUIRED ON)
    set (CMAKE_CXX_EXTENSIONS OFF)
endif()

option (CR_RACK_TESTS "Build the rack engine's test" ${PROJECT_IS_TOP_LEVEL})

if (NOT TARGET cv_value)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../value" "${CMAKE_CURRENT_BINARY_DIR}/value")
endif()
if (NOT TARGET cb_base)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../base" "${CMAKE_CURRENT_BINARY_DIR}/base")
endif()
if (NOT TARGET co_osc)
    set (CO_OSC_TESTS OFF CACHE BOOL "" FORCE)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../osc" "${CMAKE_CURRENT_BINARY_DIR}/osc")
endif()

add_library (cr_rack STATIC src/RackModel.cpp src/PatternModel.cpp src/Settings.cpp src/RackHost.cpp)
target_include_directories (cr_rack PUBLIC include)
target_compile_features (cr_rack PUBLIC cxx_std_20)
target_link_libraries (cr_rack PUBLIC cv_value cb_base PRIVATE co_osc)
if (MSVC)
    target_compile_options (cr_rack PRIVATE /utf-8 /permissive- /W4 /EHsc)
else()
    target_compile_options (cr_rack PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()

if (CR_RACK_TESTS)
    enable_testing()
    add_executable (crRackTests tests/RackTest.cpp)
    target_link_libraries (crRackTests PRIVATE cr_rack)
    add_test (NAME crRack COMMAND crRackTests)
    add_test (NAME crRackHasNoJuce
              COMMAND "${CMAKE_COMMAND}" "-DSOURCES=${CMAKE_CURRENT_SOURCE_DIR}"
                      "-DPROGRAM=$<TARGET_FILE:crRackTests>" "-DCACHE=${CMAKE_BINARY_DIR}/CMakeCache.txt"
                      -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckNoJuce.cmake")
endif()
