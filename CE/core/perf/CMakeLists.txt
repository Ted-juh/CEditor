# cp: HoSTage's performance system, with no framework: the transport, the pattern scheduler
# (PerformanceEngine), the compiler that turns the rack's pattern model into what it plays, the
# per-part MIDI event chain (arp, note modules, MPE, articulations, the insert rack), MIDI backing,
# the capture journal, the clock output, and practice mode's score reader and session.
#
# The pattern model, microtuning and quantize are the rack's (cr_rack, in conspire::perf too);
# this library plugs into the rack through cr::PerformanceHook and cr::PartMidiStage
# (cp/RackStages.h). A project of its own, as CE/core/rack is:
#
#   cmake -S CE/core/perf -B build/perf -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/perf && ctest --test-dir build/perf --output-on-failure

cmake_minimum_required (VERSION 3.22)
project (cpPerf VERSION 0.1.0 LANGUAGES CXX)

if (PROJECT_IS_TOP_LEVEL)
    set (CMAKE_CXX_STANDARD 20)
    set (CMAKE_CXX_STANDARD_REQUIRED ON)
    set (CMAKE_CXX_EXTENSIONS OFF)
endif()

option (CP_PERF_TESTS "Build the performance system's test" ${PROJECT_IS_TOP_LEVEL})

if (NOT TARGET cr_rack)
    set (CR_RACK_TESTS OFF CACHE BOOL "" FORCE)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../rack" "${CMAKE_CURRENT_BINARY_DIR}/rack")
endif()

add_library (cp_perf STATIC
    src/PerformanceEngine.cpp
    src/PatternCompiler.cpp
    src/MidiInsertRack.cpp
    src/MidiFile.cpp
    src/ScoreFiles.cpp
    src/PracticeScore.cpp
    src/PracticeSession.cpp
    src/RackStages.cpp)
target_include_directories (cp_perf PUBLIC include)
target_compile_features (cp_perf PUBLIC cxx_std_20)
target_link_libraries (cp_perf PUBLIC cr_rack cv_value cb_base)
if (MSVC)
    target_compile_options (cp_perf PRIVATE /utf-8 /permissive- /W4 /EHsc /bigobj)
else()
    target_compile_options (cp_perf PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()

if (CP_PERF_TESTS)
    enable_testing()
    add_executable (cpPerfTests tests/PerfTest.cpp)
    target_link_libraries (cpPerfTests PRIVATE cp_perf)
    add_test (NAME cpPerf COMMAND cpPerfTests)
    add_test (NAME cpPerfHasNoJuce
              COMMAND "${CMAKE_COMMAND}" "-DSOURCES=${CMAKE_CURRENT_SOURCE_DIR}"
                      "-DPROGRAM=$<TARGET_FILE:cpPerfTests>" "-DCACHE=${CMAKE_BINARY_DIR}/CMakeCache.txt"
                      -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckNoJuce.cmake")
endif()
