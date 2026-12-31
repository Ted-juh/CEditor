# The two disposable programs that run third-party plug-ins for HoSTage (Modus Operandi plan,
# step 14): HoSTagePluginWorker, one live plug-in for IsolatedPluginProxy, and
# HoSTagePluginScanner, which reads a module for PluginScannerCoordinator and auditions presets.
# Included by CE/hostage/CMakeLists.txt's glob, after hostage_core is defined.
#
# The plug-in formats are hosted on their own interface headers and nothing else: Steinberg's
# pluginterfaces (CE/thirdparty/vst3sdk, MIT), CLAP's headers (CE/thirdparty/clap, MIT) and LV2's
# (CE/thirdparty/lv2, ISC). No source of any SDK is compiled in; the hosting is ours (worker/), and
# so is the Turtle reader LV2's bundles are read with (worker/Turtle.cpp). On macOS, Audio Units are
# hosted on Apple's own system frameworks (below, if APPLE).

set (HOSTAGE_WORKER_DIR "${CMAKE_CURRENT_LIST_DIR}/../worker")
set (HOSTAGE_THIRDPARTY "${CMAKE_CURRENT_LIST_DIR}/../../thirdparty")

add_library (hostage_plugin_hosting STATIC
    "${HOSTAGE_WORKER_DIR}/MessageLoop.cpp"
    "${HOSTAGE_WORKER_DIR}/Vst3Host.cpp"
    "${HOSTAGE_WORKER_DIR}/ClapHost.cpp"
    "${HOSTAGE_WORKER_DIR}/Turtle.cpp"
    "${HOSTAGE_WORKER_DIR}/Lv2World.cpp"
    "${HOSTAGE_WORKER_DIR}/Lv2Host.cpp"
    "${HOSTAGE_WORKER_DIR}/NativeView.cpp"
    "${HOSTAGE_WORKER_DIR}/Description.cpp"
    "${HOSTAGE_WORKER_DIR}/VendorPresetApply.cpp")
target_include_directories (hostage_plugin_hosting PUBLIC
    "${HOSTAGE_WORKER_DIR}"
    "${HOSTAGE_THIRDPARTY}/vst3sdk"
    "${HOSTAGE_THIRDPARTY}/clap/include"
    "${HOSTAGE_THIRDPARTY}/lv2/include")
# Their headers are built in, so their notices go with HoSTage (CE/cmake/ThirdPartyNotices.cmake).
set_property (TARGET hostage_plugin_hosting APPEND PROPERTY CONSPIRE_NOTICES vst3sdk clap lv2)
target_link_libraries (hostage_plugin_hosting PUBLIC hostage_core Threads::Threads ${CMAKE_DL_LIBS})
if (CMAKE_BUILD_TYPE STREQUAL "Debug")
    target_compile_definitions (hostage_plugin_hosting PUBLIC DEVELOPMENT=1)
else()
    target_compile_definitions (hostage_plugin_hosting PUBLIC RELEASE=1)
endif()

if (UNIX AND NOT APPLE)
    # The editor's window and the plug-ins' run loop are on X11.
    find_package (X11 REQUIRED)
    target_include_directories (hostage_plugin_hosting PUBLIC ${X11_INCLUDE_DIR})
    target_link_libraries (hostage_plugin_hosting PUBLIC ${X11_LIBRARIES})
elseif (WIN32)
    target_link_libraries (hostage_plugin_hosting PUBLIC user32 ole32)
elseif (APPLE)
    # Audio Units (version 2), hosted on Apple's own frameworks and nothing else: AudioToolbox's C
    # interface for the unit (worker/AuHost.cpp), Cocoa for its view (worker/AuEditor.mm, the unit's
    # own or CoreAudioKit's generic one) and for the worker's message loop (MessageLoopMac.mm).
    # Objective-C++ with ARC. Only here: the Linux and Windows builds are as they were.
    enable_language (OBJCXX)
    set (CMAKE_OBJCXX_STANDARD 20)
    set (CMAKE_OBJCXX_STANDARD_REQUIRED ON)
    target_sources (hostage_plugin_hosting PRIVATE
        "${HOSTAGE_WORKER_DIR}/AuHost.cpp"
        "${HOSTAGE_WORKER_DIR}/AuEditor.mm"
        "${HOSTAGE_WORKER_DIR}/MessageLoopMac.mm"
        "${HOSTAGE_WORKER_DIR}/NativeViewMac.mm")
    set_source_files_properties ("${HOSTAGE_WORKER_DIR}/AuEditor.mm" "${HOSTAGE_WORKER_DIR}/MessageLoopMac.mm"
                                 "${HOSTAGE_WORKER_DIR}/NativeViewMac.mm"
                                 PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries (hostage_plugin_hosting PUBLIC
        "-framework AudioToolbox" "-framework AudioUnit" "-framework CoreAudio" "-framework CoreAudioKit"
        "-framework CoreFoundation" "-framework CoreMIDI" "-framework AppKit" "-framework Foundation")
endif()

add_executable (HoSTagePluginWorker
    "${HOSTAGE_WORKER_DIR}/PluginWorkerMain.cpp"
    "${HOSTAGE_WORKER_DIR}/PluginWorkerCrashReporter.cpp"
    "${HOSTAGE_WORKER_DIR}/EditorFrame.cpp")
target_link_libraries (HoSTagePluginWorker PRIVATE hostage_plugin_hosting)
if (APPLE)
    # The editor's window: a Cocoa window of the worker's own (no process's view can hold another's).
    target_sources (HoSTagePluginWorker PRIVATE "${HOSTAGE_WORKER_DIR}/EditorFrameMac.mm")
    set_source_files_properties ("${HOSTAGE_WORKER_DIR}/EditorFrameMac.mm" PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endif()
if (WIN32)
    # The live worker's minidumps; Hostage itself never links DbgHelp.
    target_link_libraries (HoSTagePluginWorker PRIVATE dbghelp)
endif()

add_executable (HoSTagePluginScanner "${HOSTAGE_WORKER_DIR}/ScannerWorkerMain.cpp")
target_link_libraries (HoSTagePluginScanner PRIVATE hostage_plugin_hosting)

if (HOSTAGE_TESTS)
    # The one check that they work: a real plug-in scanned, loaded, played and its state read.
    # Name one with HOSTAGE_TEST_PLUGIN (a .vst3, .clap or .lv2; on macOS AudioUnit:system, given
    # as :STRING so it is not made a path) when configuring. Without it, the root build runs the
    # Panel Probe's CLAP it makes itself (--probe, below); HoSTage built alone has no plug-in, and
    # the test returns 77, which CTest shows as skipped and not as passed.
    # HOSTAGE_TEST_PLUGIN_CLASS picks a class of a module that holds several (its name or id; an LV2
    # URI; an Audio Unit's ceId, "AU-aumu-dls -appl"). An effect is fed a tone; an instrument is
    # played a note.
    add_executable (HoSTageWorkerProgramsTests "${CMAKE_CURRENT_LIST_DIR}/../tests/WorkerProgramsWork.cpp")
    target_link_libraries (HoSTageWorkerProgramsTests PRIVATE hostage_core)
    add_dependencies (HoSTageWorkerProgramsTests HoSTagePluginWorker HoSTagePluginScanner)
    set (HOSTAGE_TEST_PLUGIN "" CACHE FILEPATH "A .vst3, .clap or .lv2 the worker programs' check runs")
    set (HOSTAGE_TEST_PLUGIN_CLASS "" CACHE STRING "Which class of HOSTAGE_TEST_PLUGIN to run (name or id); empty: the first")
    add_test (NAME HoSTageWorkerPrograms
              COMMAND HoSTageWorkerProgramsTests "$<TARGET_FILE:HoSTagePluginScanner>"
                      "$<TARGET_FILE:HoSTagePluginWorker>" "${HOSTAGE_TEST_PLUGIN}" "${HOSTAGE_TEST_PLUGIN_CLASS}"
                      "--probe=$<TARGET_GENEX_EVAL:HoSTageWorkerProgramsTests,$<TARGET_PROPERTY:HoSTageWorkerProgramsTests,HOSTAGE_OWN_PROBE>>")
    set_tests_properties (HoSTageWorkerPrograms PROPERTIES SKIP_RETURN_CODE 77)

    # The Panel Probe's CLAP, where this build makes one: named to the test, and built before it,
    # so the test does not run a plug-in left from an earlier build. The root CMakeLists adds
    # CE/plugin-probe after this folder, so it is looked for when the whole tree has been read.
    # (HOSTAGE_OWN_PROBE is a property of our own; unset, the test gets "--probe=" and looks for
    # the plug-in itself.)
    function (hostage_worker_programs_own_probe)
        if (NOT TARGET PanelProbe_clap OR NOT TARGET HoSTageWorkerProgramsTests)
            return()
        endif()
        add_dependencies (HoSTageWorkerProgramsTests PanelProbe_clap)
        # On macOS the module is the binary inside a bundle folder put together by hand
        # (plugins/<name>.clap/Contents/MacOS), and it is the folder a host opens: the test is
        # left to find that itself.
        if (NOT APPLE)
            set_property (TARGET HoSTageWorkerProgramsTests PROPERTY HOSTAGE_OWN_PROBE "$<TARGET_FILE:PanelProbe_clap>")
        endif()
    endfunction()
    cmake_language (DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL hostage_worker_programs_own_probe)

    # The editor frame hears the sizes it is given and not the ones it sets itself (X11).
    if (UNIX AND NOT APPLE)
        add_executable (HoSTageEditorFrameTests "${CMAKE_CURRENT_LIST_DIR}/../tests/EditorFrameWorks.cpp"
                                                "${HOSTAGE_WORKER_DIR}/EditorFrame.cpp")
        target_link_libraries (HoSTageEditorFrameTests PRIVATE hostage_plugin_hosting)
        add_test (NAME HoSTageEditorFrame COMMAND HoSTageEditorFrameTests)
    endif()

    # The Turtle reader LV2 bundles are read with.
    add_executable (HoSTageTurtleTests "${CMAKE_CURRENT_LIST_DIR}/../tests/TurtleWorks.cpp")
    target_link_libraries (HoSTageTurtleTests PRIVATE hostage_plugin_hosting)
    add_test (NAME HoSTageTurtle COMMAND HoSTageTurtleTests)

    foreach (program IN ITEMS HoSTagePluginWorker HoSTagePluginScanner)
        add_test (NAME ${program}HasNoJuce
                  COMMAND "${CMAKE_COMMAND}" "-DSOURCES=${CMAKE_CURRENT_LIST_DIR}/.."
                          "-DPROGRAM=$<TARGET_FILE:${program}>" "-DCACHE=${CMAKE_BINARY_DIR}/CMakeCache.txt"
                          -P "${CMAKE_CURRENT_LIST_DIR}/CheckNoJuce.cmake")
    endforeach()
endif()

if (MINGW)
    foreach (program IN ITEMS HoSTagePluginScanner HoSTagePluginWorker HoSTageWorkerProgramsTests)
        if (TARGET ${program})
            target_link_options (${program} PRIVATE -municode)   # wmain
        endif()
    endforeach()
endif()
