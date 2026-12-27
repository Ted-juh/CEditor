# INFOrmant — a MIDI monitor, and the first program of the Modus Operandi plan (step 3), on choc and libremidi alone.
#
# A project of its own, configured on its own, so that the old framework is never even found:
#
#   cmake -S CE/informant -B build/informant -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/informant
#   ctest --test-dir build/informant --output-on-failure
#
# (On Windows, build-informant.cmd at the repository root does all three.) The root CMakeLists.txt
# does not add this folder: INFOrmant shares no target with CONspire, and keeping it out of the root
# build is the first half of the proof that it needs nothing from CONspire's backend. The second half
# is the test below (cmake/CheckNoJuce.cmake), which searches the sources, the build and the program.
#
# The page is built first, by `npm run build:informant` in CE/web, into CE/web/dist-informant/,
# and cmake/EmbedWeb.cmake bakes those files into the program.

cmake_minimum_required (VERSION 3.22)
project (INFOrmant VERSION 0.1.0 LANGUAGES C CXX)

set (CMAKE_CXX_STANDARD 20)
set (CMAKE_CXX_STANDARD_REQUIRED ON)
set (CMAKE_CXX_EXTENSIONS OFF)

option (INFORMANT_JACK "Also offer JACK MIDI (links libjack; the end-to-end test uses it)" OFF)
option (INFORMANT_TESTS "Build INFOrmant's tests" ON)
set (INFORMANT_WEB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../web/dist-informant" CACHE PATH
     "The built page: CE/web/dist-informant, from `npm run build:informant`")

set (THIRDPARTY "${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty")

if (MSVC)
    # The MSVC runtime is linked statically, so INFOrmant.exe runs on a PC without the VC++ redistributable.
    set (CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# ---------------------------------------------------------------------------------------------
# libremidi (CE/thirdparty/libremidi/VENDORED.md says why each option is set)
set (BUILD_SHARED_LIBS OFF)
set (LIBREMIDI_NO_BOOST ON CACHE BOOL "" FORCE)
set (LIBREMIDI_NO_NETWORK ON CACHE BOOL "" FORCE)
set (LIBREMIDI_NO_KEYBOARD ON CACHE BOOL "" FORCE)
set (LIBREMIDI_NO_UDEV ON CACHE BOOL "" FORCE)
set (LIBREMIDI_NO_PIPEWIRE ON CACHE BOOL "" FORCE)
set (LIBREMIDI_NO_WINUWP ON CACHE BOOL "" FORCE)
set (LIBREMIDI_NO_WINMIDI ON CACHE BOOL "" FORCE)
set (LIBREMIDI_DOWNLOAD_CPPWINRT OFF CACHE BOOL "" FORCE)
set (LIBREMIDI_EXAMPLES OFF CACHE BOOL "" FORCE)
set (LIBREMIDI_TESTS OFF CACHE BOOL "" FORCE)
if (INFORMANT_JACK)
    set (LIBREMIDI_NO_JACK OFF CACHE BOOL "" FORCE)
else()
    set (LIBREMIDI_NO_JACK ON CACHE BOOL "" FORCE)
endif()
add_subdirectory ("${THIRDPARTY}/libremidi" libremidi EXCLUDE_FROM_ALL)

get_target_property (libremidiDefinitions libremidi INTERFACE_COMPILE_DEFINITIONS)
if (INFORMANT_JACK AND NOT "LIBREMIDI_JACK" IN_LIST libremidiDefinitions)
    message (FATAL_ERROR "INFORMANT_JACK is ON, but libremidi found no JACK. On Debian or Ubuntu: apt-get install libjack-jackd2-dev")
endif()

# ---------------------------------------------------------------------------------------------
# The window and the web view: choc, header-only.
add_library (informant_choc INTERFACE)
target_include_directories (informant_choc SYSTEM INTERFACE "${THIRDPARTY}/choc")

if (WIN32)
    target_link_libraries (informant_choc INTERFACE ole32 oleaut32 shell32 user32 gdi32 uuid advapi32 version)
elseif (APPLE)
    target_link_libraries (informant_choc INTERFACE "-framework WebKit" "-framework CoreServices")
else()
    find_package (PkgConfig REQUIRED)
    pkg_check_modules (gtk3 REQUIRED IMPORTED_TARGET gtk+-3.0)
    pkg_check_modules (webkit2 REQUIRED IMPORTED_TARGET webkit2gtk-4.1)
    find_package (Threads REQUIRED)
    target_link_libraries (informant_choc INTERFACE PkgConfig::gtk3 PkgConfig::webkit2 Threads::Threads)
endif()

# ---------------------------------------------------------------------------------------------
# The page, baked in.
file (GLOB_RECURSE INFORMANT_WEB_FILES CONFIGURE_DEPENDS "${INFORMANT_WEB_DIR}/*")
if (NOT INFORMANT_WEB_FILES)
    message (FATAL_ERROR "The INFOrmant page is not built: ${INFORMANT_WEB_DIR} is empty or missing.\n"
                         "Build it first:  cd CE/web && npm ci && npm run build:informant")
endif()
set (INFORMANT_WEB_CPP "${CMAKE_CURRENT_BINARY_DIR}/InformantWebResources.cpp")
add_custom_command (
    OUTPUT "${INFORMANT_WEB_CPP}"
    COMMAND "${CMAKE_COMMAND}" "-DWEB_DIR=${INFORMANT_WEB_DIR}" "-DOUTPUT=${INFORMANT_WEB_CPP}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedWeb.cmake"
    DEPENDS ${INFORMANT_WEB_FILES} "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedWeb.cmake"
    COMMENT "Embedding the INFOrmant page"
    VERBATIM)

# ---------------------------------------------------------------------------------------------
# Everything but main(), so the tests use the same code.
add_library (informant_core STATIC
    src/MidiInputs.cpp
    src/Settings.cpp)
target_include_directories (informant_core PUBLIC src)
target_link_libraries (informant_core PUBLIC libremidi informant_choc)

if (MSVC)
    target_compile_options (informant_core PUBLIC /utf-8 /permissive- /W4 /EHsc /bigobj)
else()
    target_compile_options (informant_core PRIVATE -Wall -Wextra)
endif()

add_executable (INFOrmant WIN32 MACOSX_BUNDLE src/Main.cpp "${INFORMANT_WEB_CPP}")
target_link_libraries (INFOrmant PRIVATE informant_core)
target_compile_definitions (INFOrmant PRIVATE INFORMANT_VERSION="${PROJECT_VERSION}")
if (MSVC)
    # main(), not WinMain(), in a program without a console window.
    target_link_options (INFOrmant PRIVATE /ENTRY:mainCRTStartup)
endif()

# ---------------------------------------------------------------------------------------------
# Packaging: the icon, and where the program goes when installed.
#   Windows: tools/scripts/package-informant.ps1 builds tools/installer/INFOrmant.iss.
#   Linux:   cmake --install build/informant [--prefix ~/.local] puts the program in bin/, a menu
#            entry in share/applications and the icon in share/icons.
set (INFORMANT_PACKAGING_DIR "${CMAKE_CURRENT_SOURCE_DIR}/packaging")
if (WIN32)
    configure_file (packaging/informant.rc.in "${CMAKE_CURRENT_BINARY_DIR}/informant.rc" @ONLY)
    set_source_files_properties ("${CMAKE_CURRENT_BINARY_DIR}/informant.rc" PROPERTIES
                                 OBJECT_DEPENDS "${INFORMANT_PACKAGING_DIR}/informant.ico")
    target_sources (INFOrmant PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/informant.rc")
endif()

include (GNUInstallDirs)
install (TARGETS INFOrmant
         RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
         BUNDLE DESTINATION .)
install (FILES "${THIRDPARTY}/choc/LICENSE.md" DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/informant" RENAME choc.txt)
install (FILES "${THIRDPARTY}/libremidi/LICENSE.md" DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/informant" RENAME libremidi.txt)
if (UNIX AND NOT APPLE)
    install (FILES packaging/informant.desktop DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
    install (FILES packaging/informant.svg DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps")
endif()

# ---------------------------------------------------------------------------------------------
if (INFORMANT_TESTS)
    enable_testing()

    add_executable (INFOrmantTests tests/InformantTests.cpp)
    target_link_libraries (INFOrmantTests PRIVATE informant_core)
    add_test (NAME INFOrmantUnit COMMAND INFOrmantTests)

    # Plan 7.1: a test that fails when this target includes, links or mentions the old framework.
    add_test (NAME INFOrmantHasNoJuce
              COMMAND "${CMAKE_COMMAND}"
                      "-DSOURCES=${CMAKE_CURRENT_SOURCE_DIR}"
                      "-DPROGRAM=$<TARGET_FILE:INFOrmant>"
                      "-DCACHE=${CMAKE_BINARY_DIR}/CMakeCache.txt"
                      -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckNoJuce.cmake")

    if (INFORMANT_JACK)
        # MIDI through a real MIDI system: a dummy JACK server, a port that sends, INFOrmant's
        # MidiInputs and MessageQueue receiving. Needs jackd on PATH; skipped (return code 77) without.
        add_executable (INFOrmantJackLoop tests/JackLoopTest.cpp)
        target_link_libraries (INFOrmantJackLoop PRIVATE informant_core)
        add_test (NAME INFOrmantJackLoop COMMAND INFOrmantJackLoop)
        set_tests_properties (INFOrmantJackLoop PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)
    endif()
endif()
