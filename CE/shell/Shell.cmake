# Shell.cmake — what INFOrmant and Interrogator share (Modus Operandi plan, steps 3 and 9): the
# window and its web view (choc), the MIDI ports (libremidi), the settings, and the page built in.
#
# Each program is a CMake project of its own and includes this file once:
#
#   set (MOSHELL_JACK ${INFORMANT_JACK})      # optional: also offer JACK MIDI
#   include ("${CMAKE_CURRENT_SOURCE_DIR}/../shell/Shell.cmake")
#   moshell_embed_web (INFOrmant "${INFORMANT_WEB_DIR}" "npm run build:informant" webCpp)
#   add_executable (INFOrmant ... "${webCpp}")
#   target_link_libraries (INFOrmant PRIVATE moshell_core)
#   moshell_add_no_juce_test (INFOrmantHasNoJuce INFOrmant "<page globs>")
#
# The root CMakeLists.txt adds none of this: these programs share no target with CEditor.

set (CMAKE_CXX_STANDARD 20)
set (CMAKE_CXX_STANDARD_REQUIRED ON)
set (CMAKE_CXX_EXTENSIONS OFF)

set (MOSHELL_DIR "${CMAKE_CURRENT_LIST_DIR}")
set (THIRDPARTY "${MOSHELL_DIR}/../thirdparty")

if (MSVC)
    # The MSVC runtime is linked statically, so the program runs on a PC without the VC++ redistributable.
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
if (MOSHELL_JACK)
    set (LIBREMIDI_NO_JACK OFF CACHE BOOL "" FORCE)
else()
    set (LIBREMIDI_NO_JACK ON CACHE BOOL "" FORCE)
endif()
add_subdirectory ("${THIRDPARTY}/libremidi" libremidi EXCLUDE_FROM_ALL)

get_target_property (libremidiDefinitions libremidi INTERFACE_COMPILE_DEFINITIONS)
if (MOSHELL_JACK AND NOT "LIBREMIDI_JACK" IN_LIST libremidiDefinitions)
    message (FATAL_ERROR "JACK was asked for, but libremidi found no JACK. On Debian or Ubuntu: apt-get install libjack-jackd2-dev")
endif()

# ---------------------------------------------------------------------------------------------
# The window and the web view: choc, header-only.
add_library (moshell_choc INTERFACE)
target_include_directories (moshell_choc SYSTEM INTERFACE "${THIRDPARTY}/choc")

if (WIN32)
    target_link_libraries (moshell_choc INTERFACE ole32 oleaut32 shell32 user32 gdi32 uuid advapi32 version)
elseif (APPLE)
    target_link_libraries (moshell_choc INTERFACE "-framework WebKit" "-framework CoreServices")
else()
    find_package (PkgConfig REQUIRED)
    pkg_check_modules (gtk3 REQUIRED IMPORTED_TARGET gtk+-3.0)
    pkg_check_modules (webkit2 REQUIRED IMPORTED_TARGET webkit2gtk-4.1)
    find_package (Threads REQUIRED)
    target_link_libraries (moshell_choc INTERFACE PkgConfig::gtk3 PkgConfig::webkit2 Threads::Threads)
endif()

# ---------------------------------------------------------------------------------------------
# Everything but main() and program(), so the tests use the same code.
add_library (moshell_core STATIC
    "${MOSHELL_DIR}/src/MidiInputs.cpp"
    "${MOSHELL_DIR}/src/MidiOutput.cpp"
    "${MOSHELL_DIR}/src/Settings.cpp")
target_include_directories (moshell_core PUBLIC "${MOSHELL_DIR}/src")
target_link_libraries (moshell_core PUBLIC libremidi moshell_choc)

if (MSVC)
    target_compile_options (moshell_core PUBLIC /utf-8 /permissive- /W4 /EHsc /bigobj)
else()
    target_compile_options (moshell_core PRIVATE -Wall -Wextra)
endif()

# ---------------------------------------------------------------------------------------------
# The page, baked in: writes the table of its files to <outputVar>, a .cpp to add to the program.
function (moshell_embed_web name webDir buildCommand outputVar)
    file (GLOB_RECURSE files CONFIGURE_DEPENDS "${webDir}/*")
    if (NOT files)
        message (FATAL_ERROR "The ${name} page is not built: ${webDir} is empty or missing.\n"
                             "Build it first:  cd CE/web && npm ci && ${buildCommand}")
    endif()
    set (cpp "${CMAKE_CURRENT_BINARY_DIR}/${name}WebResources.cpp")
    add_custom_command (
        OUTPUT "${cpp}"
        COMMAND "${CMAKE_COMMAND}" "-DWEB_DIR=${webDir}" "-DOUTPUT=${cpp}"
                -P "${MOSHELL_DIR}/cmake/EmbedWeb.cmake"
        DEPENDS ${files} "${MOSHELL_DIR}/cmake/EmbedWeb.cmake"
        COMMENT "Embedding the ${name} page"
        VERBATIM)
    set (${outputVar} "${cpp}" PARENT_SCOPE)
endfunction()

# Plan 7.1: a test that fails when the program includes, links or mentions the old framework.
function (moshell_add_no_juce_test testName target pageGlobs)
    string (REPLACE ";" "$<SEMICOLON>" pageArgument "${pageGlobs}")
    add_test (NAME ${testName}
              COMMAND "${CMAKE_COMMAND}"
                      "-DNAME=${target}"
                      "-DSOURCES=${CMAKE_CURRENT_SOURCE_DIR}$<SEMICOLON>${MOSHELL_DIR}"
                      "-DPAGE=${pageArgument}"
                      "-DPROGRAM=$<TARGET_FILE:${target}>"
                      "-DCACHE=${CMAKE_BINARY_DIR}/CMakeCache.txt"
                      -P "${MOSHELL_DIR}/cmake/CheckNoJuce.cmake")
endfunction()
