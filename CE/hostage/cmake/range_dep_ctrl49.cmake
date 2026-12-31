# The CTRL49 as HoSTage's front panel (CE/src/ControlSurface, ported): the surface broker the shell
# builds and ticks, the session that starts the keyboard's display, the reducer that reads its
# controls, the stage and chain pages, and the transports that find and open the keyboard on each
# system (ALSA on Linux, WinMM and the driver's private input on Windows, CoreMIDI on the Mac).
# The display page and its graphics are embedded by our own script (cmake/EmbedCtrl49Assets.cmake).

set (HOSTAGE_CTRL49_ASSETS
    "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/ctrl49/Hostage_MultiKnob.lua"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/ctrl49/knob_strip.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/ctrl49/live_knobs.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/ctrl49/live_neon.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/ctrl49/hostage_logo.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/installer/hostage.svg")
set (HOSTAGE_CTRL49_ASSETS_CPP "${CMAKE_CURRENT_BINARY_DIR}/generated/Ctrl49EmbeddedAssets.cpp")
add_custom_command (
    OUTPUT "${HOSTAGE_CTRL49_ASSETS_CPP}"
    COMMAND "${CMAKE_COMMAND}" "-DROOT=${CMAKE_CURRENT_SOURCE_DIR}/../.." "-DOUT=${HOSTAGE_CTRL49_ASSETS_CPP}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedCtrl49Assets.cmake"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedCtrl49Assets.cmake" ${HOSTAGE_CTRL49_ASSETS}
    COMMENT "Embedding HoSTage's CTRL49 page and graphics"
    VERBATIM)

target_sources (hostage_core PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Ctrl49SurfaceBroker.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Ctrl49Session.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Ctrl49Reducer.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Ctrl49StagePages.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Ctrl49EffectPage.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Ctrl49LinuxEndpoints.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Ctrl49WindowsEndpoints.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Ctrl49MacEndpoints.cpp"
    "${HOSTAGE_CTRL49_ASSETS_CPP}")

# Each transport is behind its own system's #if; only one of them has a body on a given system.
if (WIN32)
    target_sources (hostage_core PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src/Ctrl49WinMmOutput.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/Ctrl49PrivateInput.cpp")
    target_link_libraries (hostage_core PUBLIC winmm setupapi)

    # The keyboard's settings probe: a console tool that reads what the keyboard says about its
    # own settings over the same two transports. Windows only, as it always was.
    add_executable (Ctrl49SettingsProbe
        "${CMAKE_CURRENT_SOURCE_DIR}/src/Ctrl49SettingsProbe.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/Ctrl49Protocol.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/Ctrl49WinMmOutput.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/Ctrl49PrivateInput.cpp")
    target_link_libraries (Ctrl49SettingsProbe PRIVATE winmm)
    if (MINGW)
        target_link_options (Ctrl49SettingsProbe PRIVATE -municode)   # its entry point is wmain
    endif()
elseif (APPLE)
    target_link_libraries (hostage_core PUBLIC "-framework CoreMIDI" "-framework CoreFoundation")
elseif (UNIX)
    # ALSA: the sequencer for the controls and the Mackie lights, the raw cable for the display.
    find_package (ALSA REQUIRED)
    target_link_libraries (hostage_core PUBLIC ALSA::ALSA)
endif()

if (HOSTAGE_TESTS)
    # The embedded assets are whole, and a broker whose discovery finds no keyboard idles in
    # `searching`. The broker half needs the whole service to link, so it is built once every part
    # of the service is here (PORTING.md, "The ranges").
    set (hostageServiceWhole ON)
    foreach (part RANGE 1 8)
        if (NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/HostService_${part}.cpp")
            set (hostageServiceWhole OFF)
        endif()
    endforeach()
    add_executable (HoSTageCtrl49Tests "${CMAKE_CURRENT_SOURCE_DIR}/tests/Ctrl49Works.cpp")
    target_link_libraries (HoSTageCtrl49Tests PRIVATE hostage_core)
    if (hostageServiceWhole)
        target_compile_definitions (HoSTageCtrl49Tests PRIVATE HOSTAGE_CTRL49_BROKER_TEST=1)
    endif()
    target_compile_definitions (HoSTageCtrl49Tests PRIVATE
        "HOSTAGE_CTRL49_ASSET_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/../../tools\"")
    add_test (NAME HoSTageCtrl49 COMMAND HoSTageCtrl49Tests)
endif()
