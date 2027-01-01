# The whole repository in one build: CONspire, HoSTage, INFOrmant, Interrogator, Forger, the
# exported plug-in's probe and the shared libraries under CE/core. None of them uses the old
# framework; each has a CheckNoJuce test that fails if it ever comes back.
#
#   (cd CE/web && npm ci && npm run build && npm run build:informant)
#   cmake -S . -B build/native -G Ninja -DCMAKE_BUILD_TYPE=Release     (or: cmake --preset native)
#   cmake --build build/native
#   ctest --test-dir build/native --output-on-failure
#
# Each program is still a project of its own; its CMakeLists.txt says how to build it alone. Here
# the shared libraries are added once, first, and each program skips adding them again
# (the "if (NOT TARGET ...)" around each add_subdirectory of CE/core).
#
# The template player the installer ships (CE/plugin-probe with CONSPIRE_TEMPLATE_PLAYER=ON) and
# a plug-in with a panel baked in (CE_VST_PANEL_PATH) are built in a build folder of their own:
# tools/scripts/package-installer.ps1 and tools/scripts/export-panel-template.mjs do that.

cmake_minimum_required (VERSION 3.25)
# The oldest macOS the programs run on, the one CE/cmake/MacInfo.plist.in states. Without it the
# compiler takes the SDK's own version. 26.0 because CE/core/value/src/Json.cpp reads numbers
# with std::from_chars for double, which Apple's libc++ has from macOS 26.0 on; an older target
# does not compile until that is replaced.
if (CMAKE_HOST_APPLE)
    set (CMAKE_OSX_DEPLOYMENT_TARGET "26.0" CACHE STRING "Oldest macOS the programs run on")
endif()
project (CONspireSuite LANGUAGES C CXX)

set (CMAKE_CXX_STANDARD 20)
set (CMAKE_CXX_STANDARD_REQUIRED ON)
set (CMAKE_CXX_EXTENSIONS OFF)
# The plug-ins are shared modules and link the shared libraries, so everything is built as PIC.
set (CMAKE_POSITION_INDEPENDENT_CODE ON)
if (MSVC)
    set (CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option (CONSPIRE_SUITE_SCRIPTING "Build the scripting runtime and its tests (the first configure fetches Lua and sol2)" ON)
option (CONSPIRE_SUITE_PROBE "Build the plug-in probe (CE/plugin-probe) and its tests" ON)

enable_testing()

# The shared libraries, once, with their own tests.
set (CV_VALUE_TESTS ON)
set (CB_BASE_TESTS ON)
set (CO_OSC_TESTS ON)
set (CL_LICENSING_TESTS ON)
set (CR_RACK_TESTS ON)
set (CA_AUDIO_TESTS ON)
set (CP_PERF_TESTS ON)
set (CONSPIRE_SCRIPTING_TESTS ON)
set (DEVICE_PROFILE_TESTS ON)
set (CE_WINDOW_TESTS ON)
add_subdirectory (CE/core/value)
add_subdirectory (CE/core/base)
add_subdirectory (CE/core/window)
add_subdirectory (CE/core/osc)
add_subdirectory (CE/core/midi)
add_subdirectory (CE/core/deviceprofile)
add_subdirectory (CE/core/licensing)
add_subdirectory (CE/core/rack)
add_subdirectory (CE/core/audio)
add_subdirectory (CE/core/perf)
add_subdirectory (CE/core/image)
if (CONSPIRE_SUITE_SCRIPTING)
    add_subdirectory (CE/core/scripting)
endif()

# The programs.
add_subdirectory (CE/conspire)
add_subdirectory (CE/hostage)
# A worker minidump is only useful while the worker's exact PDB exists, so the Release build keeps
# one in symbols/Release (tools/scripts/build-host-product.mjs archives it; it never ships).
# /Z7 and /DEBUG:FULL keep the optimisation; PDBALTPATH keeps the build path out of the program.
if (MSVC AND TARGET HoSTagePluginWorker)
    target_compile_options (HoSTagePluginWorker PRIVATE "$<$<CONFIG:Release>:/Z7>")
    target_link_options (HoSTagePluginWorker PRIVATE
        "$<$<CONFIG:Release>:/DEBUG:FULL>" "$<$<CONFIG:Release>:/OPT:REF>" "$<$<CONFIG:Release>:/OPT:ICF>"
        "$<$<CONFIG:Release>:/PDBALTPATH:$<TARGET_PDB_FILE_NAME:HoSTagePluginWorker>>")
    set_target_properties (HoSTagePluginWorker PROPERTIES
        PDB_NAME_RELEASE HoSTagePluginWorker
        PDB_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/symbols/Release")
endif()
add_subdirectory (CE/informant)
add_subdirectory (CE/interrogator)
add_subdirectory (CE/forger)
if (APPLE)
    include (CE/plugin-probe/cmake/MacPlayer.cmake)
endif()
if (CONSPIRE_SUITE_PROBE)
    add_subdirectory (CE/plugin-probe)
endif()

# choc is gone: nothing outside CE/thirdparty may name it again (CE/core/window, CE/core/value and
# QuickJS-ng took its places).
add_test (NAME suiteHasNoChoc
          COMMAND "${CMAKE_COMMAND}" "-DROOT=${CMAKE_CURRENT_SOURCE_DIR}"
                  -P "${CMAKE_CURRENT_SOURCE_DIR}/CE/core/window/cmake/CheckNoChoc.cmake")

# Installing CONspire (tools/scripts/package-installer.ps1 runs `cmake --install --component
# CONspire`): the program, its page and the files it opens. The layout is the one
# tools/installer/CONspire.iss packs; the export templates and tools/ are staged by the script.
set (CE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/CE")
install (TARGETS CONspire
         BUNDLE DESTINATION "." COMPONENT CONspire
         RUNTIME DESTINATION "." COMPONENT CONspire)
if (NOT APPLE)   # the macOS bundle carries its own, in Resources
    install (FILES "${CMAKE_BINARY_DIR}/notices/CONspire.txt" DESTINATION "." RENAME "THIRD-PARTY-NOTICES.txt"
             COMPONENT CONspire)
endif()
install (DIRECTORY "${CE_ROOT}/profiles/" DESTINATION "CE/profiles" COMPONENT CONspire
         FILES_MATCHING PATTERN "*.json")
install (DIRECTORY "${CE_ROOT}/sets/" DESTINATION "CE/sets" COMPONENT CONspire
         FILES_MATCHING PATTERN "*.json")
install (DIRECTORY "${CE_ROOT}/panels/Control set starters/" DESTINATION "CE/panels/Control set starters"
         COMPONENT CONspire FILES_MATCHING PATTERN "*.conspire")
# The Animation Designer's showcases, opened from File > Open like the starters.
# CE/web/test/showcaseInstall.test.js holds this list, the installer's and the collections together.
foreach (showcase IN ITEMS "Film Festival" "Song Book" "Mechanisms" "Gallery" "Animated Synths" "Showpieces" "Components")
    install(DIRECTORY "${CE_ROOT}/panels/${showcase}/"
        DESTINATION "CE/panels/${showcase}" COMPONENT CONspire FILES_MATCHING PATTERN "*.conspire")
endforeach()
if (EXISTS "${CE_ROOT}/web/dist")
    install (DIRECTORY "${CE_ROOT}/web/dist/" DESTINATION "web/dist" COMPONENT CONspire)
else()
    message (WARNING "CE/web/dist was not found. Run `npm run build` in CE/web before `cmake --install`.")
endif()
