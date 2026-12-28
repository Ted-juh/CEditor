# ca: the audio device layer our programs share (HoSTage first). ca/AudioSystem.h is the interface;
# WASAPI (Windows), ALSA (Linux), CoreAudio (macOS) and a test system of our own fill it.
#
# A project of its own, as CE/core/value is:
#
#   cmake -S CE/core/audio -B build/audio -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/audio
#   ctest --test-dir build/audio --output-on-failure
#
# Other projects take it in with add_subdirectory and link ca_audio. On Linux it needs alsa-lib's
# headers (libasound2-dev); on macOS the CoreAudio and CoreFoundation frameworks, which every Mac has.

cmake_minimum_required (VERSION 3.22)
project (caAudio VERSION 0.1.0 LANGUAGES CXX)

if (PROJECT_IS_TOP_LEVEL)
    set (CMAKE_CXX_STANDARD 20)
    set (CMAKE_CXX_STANDARD_REQUIRED ON)
    set (CMAKE_CXX_EXTENSIONS OFF)
endif()

option (CA_AUDIO_TESTS "Build the audio layer's tests" ${PROJECT_IS_TOP_LEVEL})

if (NOT TARGET cv_value)
    set (CV_VALUE_TESTS OFF CACHE BOOL "" FORCE)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../value" value EXCLUDE_FROM_ALL)
endif()

find_package (Threads REQUIRED)

add_library (ca_audio STATIC src/AudioSystem.cpp src/TestAudioSystem.cpp)
target_include_directories (ca_audio PUBLIC include)
target_compile_features (ca_audio PUBLIC cxx_std_20)
target_link_libraries (ca_audio PUBLIC cv_value PRIVATE Threads::Threads)

if (WIN32)
    target_sources (ca_audio PRIVATE src/WasapiAudioSystem.cpp)
    target_link_libraries (ca_audio PRIVATE ole32 avrt)
elseif (APPLE)
    target_sources (ca_audio PRIVATE src/CoreAudioSystem.cpp)
    target_link_libraries (ca_audio PRIVATE "-framework CoreAudio" "-framework CoreFoundation")
elseif (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package (ALSA REQUIRED)
    target_sources (ca_audio PRIVATE src/AlsaAudioSystem.cpp)
    target_link_libraries (ca_audio PRIVATE ALSA::ALSA)
endif()

if (MSVC)
    target_compile_options (ca_audio PRIVATE /utf-8 /permissive- /W4 /EHsc)
else()
    target_compile_options (ca_audio PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()

if (CA_AUDIO_TESTS)
    enable_testing()
    add_executable (caAudioTests tests/AudioTests.cpp)
    target_link_libraries (caAudioTests PRIVATE ca_audio)
    add_test (NAME caAudio COMMAND caAudioTests)

    # Plan 7.1: a test that fails when this target includes, links or mentions the old framework.
    add_test (NAME caAudioHasNoJuce
              COMMAND "${CMAKE_COMMAND}"
                      "-DSOURCES=${CMAKE_CURRENT_SOURCE_DIR}"
                      "-DPROGRAM=$<TARGET_FILE:caAudioTests>"
                      "-DCACHE=${CMAKE_BINARY_DIR}/CMakeCache.txt"
                      -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckNoJuce.cmake")
endif()
