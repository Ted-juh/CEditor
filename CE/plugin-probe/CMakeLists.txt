cmake_minimum_required(VERSION 3.25)
project(PanelProbe VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty" CACHE PATH "Directory with clap, clap-wrapper and vst3sdk")
set(CLAP_SDK_ROOT "${SDK_DIR}/clap" CACHE PATH "CLAP SDK")
set(VST3_SDK_ROOT "${SDK_DIR}/vst3sdk" CACHE PATH "VST3 3.8.0 build 66")
foreach(file IN ITEMS "${CLAP_SDK_ROOT}/include/clap/clap.h" "${VST3_SDK_ROOT}/pluginterfaces/base/funknown.h"
                      "${VST3_SDK_ROOT}/public.sdk/source/vst/vstcomponent.cpp" "${SDK_DIR}/clap-wrapper/CMakeLists.txt")
    if(NOT EXISTS "${file}")
        message(FATAL_ERROR "Missing ${file}. Set SDK_DIR as described in README.md.")
    endif()
endforeach()
add_subdirectory("${SDK_DIR}/clap-wrapper" wrapper)
add_library(probe-core STATIC src/Plugin.cpp)
target_include_directories(probe-core PUBLIC src)
target_link_libraries(probe-core PUBLIC clap)
set(CE_VST_PANEL_PATH "" CACHE FILEPATH "Baked export-form .conspire document")
set(PANEL_NAME "Panel Probe" CACHE STRING "Product name")
set(PANEL_ID "org.tedjuh.panel-probe" CACHE STRING "Permanent plug-in identifier")
if(CE_VST_PANEL_PATH)
    find_program(NODE node REQUIRED)
    add_subdirectory(../core/value value)
    target_link_libraries(probe-core PRIVATE cv_value)
    set(PANEL_CORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../core" CACHE PATH "Shared player engines")
    if(EXISTS "${PANEL_CORE_DIR}/scripting/CMakeLists.txt" AND EXISTS "${PANEL_CORE_DIR}/deviceprofile/CMakeLists.txt")
        add_subdirectory("${PANEL_CORE_DIR}/scripting" scripting)
        add_subdirectory("${PANEL_CORE_DIR}/deviceprofile" deviceprofile)
        target_link_libraries(probe-core PRIVATE conspire_scripting conspire_device_profile)
        target_sources(probe-core PRIVATE src/PanelEngines.cpp)
        target_compile_definitions(probe-core PRIVATE PANEL_ENGINES=1)
    else()
        message(WARNING "Shared engines absent, only direct MIDI bindings will run")
    endif()
    set(PANEL_PROFILE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../profiles/test" CACHE PATH "Device profiles for this export")
    file(GLOB profile_files CONFIGURE_DEPENDS "${PANEL_PROFILE_DIR}/*.mo-device.json")
    add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/PanelData.cpp"
        COMMAND "${NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.mjs"
                "${CE_VST_PANEL_PATH}" "${CMAKE_CURRENT_BINARY_DIR}/PanelData.cpp" "${PANEL_ID}" "${PANEL_NAME}" "${PANEL_PROFILE_DIR}"
        DEPENDS "${CE_VST_PANEL_PATH}" ${profile_files} cmake/embed.mjs VERBATIM)
    target_sources(probe-core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/PanelData.cpp")
    target_compile_definitions(probe-core PRIVATE BAKED_PANEL=1)
endif()
make_clapfirst_plugins(
    TARGET_NAME PanelProbe
    IMPL_TARGET probe-core
    OUTPUT_NAME "${PANEL_NAME}"
    ENTRY_SOURCE "src/Entry.cpp"
    BUNDLE_IDENTIFIER "${PANEL_ID}"
    BUNDLE_VERSION ${PROJECT_VERSION}
    COPY_AFTER_BUILD FALSE
    WINDOWS_FOLDER_VST3 TRUE
    PLUGIN_FORMATS CLAP VST3
    ASSET_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins")

if(MINGW)
    # The module inside a Windows bundle has the bundle's name, without MinGW's lib prefix.
    set_target_properties(PanelProbe_vst3 PROPERTIES PREFIX "")
endif()

if(WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
    if(CE_VST_PANEL_PATH)
        set(PANEL_WEB_DIST "${CMAKE_CURRENT_SOURCE_DIR}/../web/dist" CACHE PATH "Built player web files")
        file(GLOB_RECURSE player_files CONFIGURE_DEPENDS "${PANEL_WEB_DIST}/*")
        add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/PlayerWeb.cpp"
            COMMAND "${NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/player-web.mjs"
                    "${PANEL_WEB_DIST}" "${CMAKE_CURRENT_BINARY_DIR}/PlayerWeb.cpp"
            DEPENDS ${player_files} cmake/player-web.mjs web/player-bridge.js ../web/scripts/embed-web.mjs VERBATIM)
        target_sources(probe-core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/PlayerWeb.cpp")
        if(MSVC)
            target_compile_options(probe-core PRIVATE /utf-8 /bigobj)
        endif()
    else()
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS web/index.html)
        file(READ web/index.html HTML)
        configure_file(cmake/Page.h.in Page.h @ONLY)
    endif()
    target_sources(probe-core PRIVATE src/Editor.cpp)
    target_compile_definitions(probe-core PRIVATE PROBE_EDITOR=1)
    target_include_directories(probe-core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_include_directories(probe-core SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/choc")
    if(WIN32)
        target_link_libraries(probe-core PRIVATE ole32 oleaut32 shell32 user32 gdi32 uuid advapi32 version)
    else()
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(WebKit REQUIRED IMPORTED_TARGET gtk+-x11-3.0 webkit2gtk-4.1)
        target_link_libraries(probe-core PRIVATE PkgConfig::WebKit)
    endif()
endif()

if(CE_VST_PANEL_PATH)
    if(TARGET conspire_device_profile AND (WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "Linux"))
        add_subdirectory("${PANEL_CORE_DIR}/midi" midi)
        add_executable(PanelPlayer WIN32 src/Standalone.cpp)
        set_target_properties(PanelPlayer PROPERTIES OUTPUT_NAME "${PANEL_NAME}"
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins")
        target_include_directories(PanelPlayer SYSTEM PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../thirdparty/choc")
        target_link_libraries(PanelPlayer PRIVATE probe-core conspire_device_profile cm_midi)
        if(WIN32)
            target_link_libraries(PanelPlayer PRIVATE ole32 oleaut32 shell32 user32 gdi32 uuid advapi32 version)
        else()
            target_link_libraries(PanelPlayer PRIVATE PkgConfig::WebKit)
        endif()
    endif()
    return()
endif()
enable_testing()
add_executable(knob-test tests/KnobTest.cpp)
target_include_directories(knob-test PRIVATE src)
add_test(NAME Knob COMMAND knob-test)
add_executable(plugin-test tests/PluginTest.cpp)
if(WIN32)
    target_include_directories(plugin-test PRIVATE src)
    target_link_libraries(plugin-test PRIVATE clap)
    add_dependencies(plugin-test PanelProbe_clap)
    add_test(NAME Plugin COMMAND plugin-test WORKING_DIRECTORY "$<TARGET_FILE_DIR:PanelProbe_clap>")

    add_executable(vst3-test tests/Vst3Test.cpp)
    target_include_directories(vst3-test PRIVATE "${VST3_SDK_ROOT}")
    add_dependencies(vst3-test PanelProbe_vst3)
    add_test(NAME VST3Factory COMMAND vst3-test WORKING_DIRECTORY "$<TARGET_FILE_DIR:PanelProbe_vst3>")
else()
    target_sources(plugin-test PRIVATE src/Entry.cpp)
    target_link_libraries(plugin-test PRIVATE probe-core)
    add_test(NAME Plugin COMMAND plugin-test)
endif()
add_test(NAME Dependencies COMMAND "${CMAKE_COMMAND}"
    "-DROOT=${CMAKE_CURRENT_SOURCE_DIR}" "-DCACHE_FILE=${CMAKE_BINARY_DIR}/CMakeCache.txt"
    "-DCLAP_FILE=$<TARGET_FILE:PanelProbe_clap>" "-DVST3_FILE=$<TARGET_FILE:PanelProbe_vst3>"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckNoJuce.cmake")
configure_file(THIRD_PARTY_NOTICES.txt plugins/THIRD_PARTY_NOTICES.txt COPYONLY)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND WebKit_webkit2gtk-4.1_VERSION VERSION_GREATER_EQUAL 2.40)
    add_executable(window-test tests/WindowTest.cpp src/Entry.cpp)
    target_link_libraries(window-test PRIVATE probe-core PkgConfig::WebKit)
    add_test(NAME Window COMMAND window-test)
    set_tests_properties(Window PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 30)
endif()
