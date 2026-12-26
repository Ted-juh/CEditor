# INFOrmant — a MIDI monitor, and the first program of the Modus Operandi plan (step 3), on choc and libremidi alone.
#
# A project of its own, configured on its own, so that the old framework is never even found:
#
#   cmake -S CE/informant -B build/informant -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/informant
#   ctest --test-dir build/informant --output-on-failure
#
# (On Windows, build-informant.cmd at the repository root does all three.) The root CMakeLists.txt
# does not add this folder: INFOrmant shares no target with CEditor, and keeping it out of the root
# build is the first half of the proof that it needs nothing from CEditor's backend. The second half
# is the test below (CE/shell/cmake/CheckNoJuce.cmake), which searches the sources, the build and the program.
#
# What it shares with Interrogator (the window and web view, the MIDI ports, the settings) is in
# CE/shell, which Shell.cmake builds.
#
# The page is built first, by `npm run build:informant` in CE/web, into CE/web/dist-informant/,
# and cmake/EmbedWeb.cmake bakes those files into the program.

cmake_minimum_required (VERSION 3.22)
project (INFOrmant VERSION 0.1.0 LANGUAGES C CXX)

option (INFORMANT_JACK "Also offer JACK MIDI (links libjack; the end-to-end test uses it)" OFF)
option (INFORMANT_TESTS "Build INFOrmant's tests" ON)
set (INFORMANT_WEB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../web/dist-informant" CACHE PATH
     "The built page: CE/web/dist-informant, from `npm run build:informant`")

set (MOSHELL_JACK ${INFORMANT_JACK})
include ("${CMAKE_CURRENT_SOURCE_DIR}/../shell/Shell.cmake")

moshell_embed_web (INFOrmant "${INFORMANT_WEB_DIR}" "npm run build:informant" INFORMANT_WEB_CPP)

add_executable (INFOrmant WIN32 MACOSX_BUNDLE src/Main.cpp "${INFORMANT_WEB_CPP}")
target_link_libraries (INFOrmant PRIVATE moshell_core)
target_compile_definitions (INFOrmant PRIVATE INFORMANT_VERSION="${PROJECT_VERSION}")
if (MSVC)
    # main(), not WinMain(), in a program without a console window.
    target_link_options (INFOrmant PRIVATE /ENTRY:mainCRTStartup)
endif()

# ---------------------------------------------------------------------------------------------
if (INFORMANT_TESTS)
    enable_testing()

    add_executable (INFOrmantTests tests/InformantTests.cpp)
    target_link_libraries (INFOrmantTests PRIVATE moshell_core)
    add_test (NAME INFOrmantUnit COMMAND INFOrmantTests)

    moshell_add_no_juce_test (INFOrmantHasNoJuce INFOrmant
        "${CMAKE_CURRENT_SOURCE_DIR}/../web/src/Informant/*;${CMAKE_CURRENT_SOURCE_DIR}/../web/informant.html;${CMAKE_CURRENT_SOURCE_DIR}/../web/vite.informant.config.js")

    if (INFORMANT_JACK)
        # MIDI through a real MIDI system: a dummy JACK server, a port that sends, the shared
        # MidiInputs and MessageQueue receiving. Needs jackd on PATH; skipped (return code 77) without.
        add_executable (INFOrmantJackLoop tests/JackLoopTest.cpp)
        target_link_libraries (INFOrmantJackLoop PRIVATE moshell_core)
        add_test (NAME INFOrmantJackLoop COMMAND INFOrmantJackLoop)
        set_tests_properties (INFOrmantJackLoop PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)
    endif()
endif()
