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
# The oldest macOS the programs run on, the one CE/cmake/MacInfo.plist.in states. Without it the
# compiler takes the SDK's own version. 26.0 because CE/core/value/src/Json.cpp reads numbers
# with std::from_chars for double, which Apple's libc++ has from macOS 26.0 on; an older target
# does not compile until that is replaced.
if (CMAKE_HOST_APPLE)
    set (CMAKE_OSX_DEPLOYMENT_TARGET "26.0" CACHE STRING "Oldest macOS the programs run on")
endif()
project (HoSTage VERSION 0.1.0 LANGUAGES C CXX)

set (CMAKE_CXX_STANDARD 20)
set (CMAKE_CXX_STANDARD_REQUIRED ON)
set (CMAKE_CXX_EXTENSIONS OFF)

option (HOSTAGE_TESTS "Build HoSTage's tests" ON)

if (MSVC)
    set (CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
# The VST 3 SDK's headers pack their structures on purpose, and Clang warns at every one of them.
if (CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    add_compile_options (-Wno-pragma-pack)
endif()

if (NOT TARGET cv_value)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/value" cv_value)
endif()
if (NOT TARGET cb_base)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/base" cb_base)
endif()
if (NOT TARGET co_osc)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/osc" co_osc)
endif()
if (NOT TARGET cm_midi)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/midi" cm_midi)
endif()
if (NOT TARGET cl_licensing)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/licensing" cl_licensing)
endif()
if (NOT TARGET conspire_device_profile)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/deviceprofile" device_profile)
endif()
if (NOT TARGET cr_rack)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/rack" cr_rack)
endif()
if (NOT TARGET ca_audio)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/audio" ca_audio)
endif()

# SQLite: the sound library's database (LibraryStore). Vendored, public domain, not the old
# framework's; CE/thirdparty/sqlite/VENDORED.md says where it came from. The same options as the
# root CMakeLists.txt builds it with: sqlite.org's recommended set, plus SQLITE_OMIT_LOAD_EXTENSION
# (nothing loads extensions, and leaving it in would need libdl on Linux). Warnings off: upstream
# code nobody here edits.
find_package (Threads REQUIRED)
add_library (hostage_sqlite STATIC "${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/sqlite/sqlite3.c")
target_include_directories (hostage_sqlite SYSTEM PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/sqlite")
target_compile_definitions (hostage_sqlite PRIVATE
    SQLITE_DQS=0
    SQLITE_DEFAULT_MEMSTATUS=0
    SQLITE_DEFAULT_WAL_SYNCHRONOUS=1
    SQLITE_LIKE_DOESNT_MATCH_BLOBS
    SQLITE_MAX_EXPR_DEPTH=0
    SQLITE_OMIT_DEPRECATED
    SQLITE_OMIT_LOAD_EXTENSION
    SQLITE_OMIT_SHARED_CACHE
    SQLITE_USE_ALLOCA)
target_compile_options (hostage_sqlite PRIVATE $<IF:$<C_COMPILER_ID:MSVC>,/w,-w>)
target_link_libraries (hostage_sqlite PUBLIC Threads::Threads)

# Everything but main(), so the tests use the same code. HostService_<n>.cpp join it as they are
# ported (PORTING.md, "The ranges").
add_library (hostage_core STATIC
    src/Ctrl49Protocol.cpp
    src/Ctrl49RackDisplay.cpp
    src/Ctrl49PerformanceDisplay.cpp
    src/SurfaceBrowse.cpp
    src/SurfaceProfile.cpp
    src/PlatformMatrix.cpp
    src/SupportBundle.cpp
    src/ZipWriter.cpp
    src/Library.cpp
    src/LibraryStore.cpp
    src/SonicAnalysisJob.cpp
    src/SonicProbe.cpp
    src/SpecialFolders.cpp)
target_include_directories (hostage_core PUBLIC src)
target_link_libraries (hostage_core PUBLIC cv_value cb_base co_osc cm_midi cl_licensing hostage_sqlite
                                           conspire_device_profile cr_rack ca_audio)
if (WIN32)
    # PlatformMatrix.cpp's readiness rows (notification state, Windows Update's COM) and
    # SpecialFolders.cpp's known folders and registry.
    target_link_libraries (hostage_core PUBLIC shell32 ole32 advapi32)
endif()
if (MSVC)
    target_compile_options (hostage_core PUBLIC /utf-8 /permissive- /W4 /EHsc /bigobj)
else()
    target_compile_options (hostage_core PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()

if (HOSTAGE_TESTS)
    enable_testing()

    add_executable (HoSTageWorkerBurstTests tests/WorkerBurst.cpp)
    target_include_directories (HoSTageWorkerBurstTests PRIVATE src ../core/perf/include)
    target_link_libraries (HoSTageWorkerBurstTests PRIVATE cr_rack)
    add_test (NAME HoSTageWorkerBurst COMMAND HoSTageWorkerBurstTests)

    # The header compiles in a file of its own, with what is not ported yet only declared.
    add_executable (HoSTageHeaderTests tests/HeaderCompiles.cpp)
    target_link_libraries (HoSTageHeaderTests PRIVATE hostage_core)
    if (NOT MSVC)
        target_compile_options (HoSTageHeaderTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test (NAME HoSTageHeader COMMAND HoSTageHeaderTests)

    # Tempo sync, our own (src/sync): its messages against the captures the clean-room description
    # was written from, and two peers in one process keeping time together.
    add_executable (HoSTageTempoWireTests tests/TempoWireTests.cpp src/sync/TempoWire.cpp)
    target_include_directories (HoSTageTempoWireTests PRIVATE src)
    add_test (NAME HoSTageTempoWire COMMAND HoSTageTempoWireTests "${CMAKE_CURRENT_SOURCE_DIR}/tests/tempo")
    add_executable (HoSTageTempoSyncTests tests/TempoSyncTests.cpp)
    target_link_libraries (HoSTageTempoSyncTests PRIVATE hostage_tempo_sync cp_perf)
    add_test (NAME HoSTageTempoSync COMMAND HoSTageTempoSyncTests)
    set_tests_properties (HoSTageTempoSync PROPERTIES SKIP_RETURN_CODE 77)

    # The network and support pieces: tablet remote and band follower over loopback, the support
    # bundle's zip, the CTRL49 profile's conformance, the platform matrix.
    add_executable (HoSTageNetAndSupportTests tests/NetAndSupportTests.cpp)
    target_link_libraries (HoSTageNetAndSupportTests PRIVATE hostage_core)
    add_test (NAME HoSTageNetAndSupport COMMAND HoSTageNetAndSupportTests)

    # The sound library and the helpers ported with it (LibraryWorks.cpp says what each check is).
    add_executable (HoSTageLibraryTests tests/LibraryWorks.cpp)
    target_link_libraries (HoSTageLibraryTests PRIVATE hostage_core)
    target_compile_definitions (HoSTageLibraryTests PRIVATE
        "HOSTAGE_PROFILES_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/../profiles/test\"")
    add_test (NAME HoSTageLibrary COMMAND HoSTageLibraryTests)

    add_executable (HoSTageScanRootsTests tests/ScanRoots.cpp)
    target_link_libraries (HoSTageScanRootsTests PRIVATE hostage_core)
    add_test (NAME HoSTageScanRoots COMMAND HoSTageScanRootsTests)

    add_test (NAME HoSTageHasNoJuce
              COMMAND "${CMAKE_COMMAND}" "-DSOURCES=${CMAKE_CURRENT_SOURCE_DIR}"
                      "-DPROGRAM=$<TARGET_FILE:HoSTageHeaderTests>" "-DCACHE=${CMAKE_BINARY_DIR}/CMakeCache.txt"
                      -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckNoJuce.cmake")
endif()

# The service's eight parts (HostService_<n>.cpp, PORTING.md has the line ranges) are ported side
# by side; each brings a cmake/range_<n>.cmake of its own, so none of them edits this file.
file (GLOB HOSTAGE_RANGE_CMAKE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/range_*.cmake")
foreach (rangeFile IN LISTS HOSTAGE_RANGE_CMAKE)
    include ("${rangeFile}")
endforeach()

if (APPLE)
    include ("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/MacBundle.cmake")
    ce_mac_bundle (HoSTage org.conspire.hostage web/dist)
endif ()
