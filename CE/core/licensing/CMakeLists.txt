# cl: the licence check and the licence tool for the programs of the Modus Operandi plan, with no
# framework and no library: RSA, SHA-256 and the big numbers under them are written here.
#
#   cmake -S CE/core/licensing -B build/licensing -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/licensing && ctest --test-dir build/licensing --output-on-failure
#
# Other projects take it in with add_subdirectory and link cl_licensing. The tool is LicenceTool.

cmake_minimum_required (VERSION 3.22)
project (clLicensing VERSION 0.1.0 LANGUAGES CXX)

if (PROJECT_IS_TOP_LEVEL)
    set (CMAKE_CXX_STANDARD 20)
    set (CMAKE_CXX_STANDARD_REQUIRED ON)
    set (CMAKE_CXX_EXTENSIONS OFF)
endif()

option (CL_LICENSING_TESTS "Build the licensing tests" ${PROJECT_IS_TOP_LEVEL})

# The base library (files, base64) and the value type (JSON), unless the project taking this in
# has them already.
if (NOT TARGET cb_base)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../base" "${CMAKE_CURRENT_BINARY_DIR}/base")
endif()
if (NOT TARGET cv_value)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../value" "${CMAKE_CURRENT_BINARY_DIR}/value")
endif()

add_library (cl_licensing STATIC
    src/BigInt.cpp
    src/Sha256.cpp
    src/Sha512.cpp
    src/Ed25519.cpp
    src/Rsa.cpp
    src/Licence.cpp
    src/Entitlements.cpp
    src/LicenceStore.cpp)
target_include_directories (cl_licensing PUBLIC include)
target_compile_features (cl_licensing PUBLIC cxx_std_20)
target_link_libraries (cl_licensing PUBLIC cb_base cv_value)

# The day this build is released, as an ISO date (2027-01-15). A licence includes the builds
# released up to its own date, and a later build runs as the free edition with it. Set when a
# release is configured; a build without it is included in every licence.
set (CONSPIRE_RELEASE_DATE "" CACHE STRING "Release day of this build (YYYY-MM-DD); empty: included in every licence")
if (CONSPIRE_RELEASE_DATE)
    if (NOT CONSPIRE_RELEASE_DATE MATCHES "^[0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]$")
        message (FATAL_ERROR "CONSPIRE_RELEASE_DATE must be YYYY-MM-DD, not '${CONSPIRE_RELEASE_DATE}'")
    endif()
    target_compile_definitions (cl_licensing PRIVATE "CONSPIRE_RELEASE_DATE=\"${CONSPIRE_RELEASE_DATE}\"")
endif()
if (WIN32)
    target_link_libraries (cl_licensing PUBLIC bcrypt advapi32)
endif()
if (MSVC)
    target_compile_options (cl_licensing PRIVATE /utf-8 /permissive- /W4 /EHsc)
else()
    target_compile_options (cl_licensing PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
endif()

add_executable (LicenceTool tools/LicenceTool.cpp)
target_link_libraries (LicenceTool PRIVATE cl_licensing)

if (CL_LICENSING_TESTS)
    enable_testing()
    add_executable (clLicensingTests tests/LicensingTests.cpp)
    target_link_libraries (clLicensingTests PRIVATE cl_licensing)
    add_test (NAME clLicensing COMMAND clLicensingTests)
    add_test (NAME clLicensingHasNoJuce
              COMMAND "${CMAKE_COMMAND}" "-DSOURCES=${CMAKE_CURRENT_SOURCE_DIR}"
                      "-DPROGRAM=$<TARGET_FILE:clLicensingTests>" "-DCACHE=${CMAKE_BINARY_DIR}/CMakeCache.txt"
                      -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckNoJuce.cmake")
    add_test (NAME clLicenceToolHasNoJuce
              COMMAND "${CMAKE_COMMAND}" "-DSOURCES=${CMAKE_CURRENT_SOURCE_DIR}"
                      "-DPROGRAM=$<TARGET_FILE:LicenceTool>"
                      -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckNoJuce.cmake")
endif()
