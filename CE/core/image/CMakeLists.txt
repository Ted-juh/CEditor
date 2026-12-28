# ci: reads PNG, JPEG and GIF pictures into RGBA pixels, for the programs of the Modus Operandi
# plan, with no framework and no outside decoder. A project of its own, as CE/core/base is:
#
#   cmake -S CE/core/image -B build/image -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/image && ctest --test-dir build/image --output-on-failure

cmake_minimum_required (VERSION 3.22)
project (ciImage VERSION 0.1.0 LANGUAGES CXX)

if (PROJECT_IS_TOP_LEVEL)
    set (CMAKE_CXX_STANDARD 20)
    set (CMAKE_CXX_STANDARD_REQUIRED ON)
    set (CMAKE_CXX_EXTENSIONS OFF)
endif()

option (CE_IMAGE_TESTS "Build the picture reader's tests" ${PROJECT_IS_TOP_LEVEL})

add_library (ce_image STATIC src/Image.cpp src/Inflate.cpp src/Png.cpp src/Jpeg.cpp src/Gif.cpp)
target_include_directories (ce_image PUBLIC include)
target_compile_features (ce_image PUBLIC cxx_std_20)
if (MSVC)
    target_compile_options (ce_image PRIVATE /utf-8 /permissive- /W4 /EHsc)
else()
    target_compile_options (ce_image PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
endif()

if (CE_IMAGE_TESTS)
    enable_testing()
    add_executable (ciImageTests tests/ImageTests.cpp)
    target_link_libraries (ciImageTests PRIVATE ce_image)
    target_compile_definitions (ciImageTests PRIVATE "CI_PICTURES_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/tests/pictures\"")
    add_test (NAME ciImage COMMAND ciImageTests)
    add_test (NAME ciImageHasNoJuce
              COMMAND "${CMAKE_COMMAND}" "-DSOURCES=${CMAKE_CURRENT_SOURCE_DIR}"
                      "-DPROGRAM=$<TARGET_FILE:ciImageTests>" "-DCACHE=${CMAKE_BINARY_DIR}/CMakeCache.txt"
                      -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckNoJuce.cmake")
endif()
