# The two disposable programs that run third-party plug-ins for HoSTage (Modus Operandi plan,
# step 14): HoSTagePluginWorker, one live plug-in for IsolatedPluginProxy, and
# HoSTagePluginScanner, which reads a module for PluginScannerCoordinator and auditions presets.
# Included by CE/hostage/CMakeLists.txt's glob, after hostage_core is defined.
#
# The plug-in formats are hosted on their own interface headers and nothing else: Steinberg's
# pluginterfaces (CE/thirdparty/vst3sdk, MIT) and CLAP's headers (CE/thirdparty/clap, MIT). No
# source of either SDK is compiled in; the hosting is ours (worker/).

set (HOSTAGE_WORKER_DIR "${CMAKE_CURRENT_LIST_DIR}/../worker")
set (HOSTAGE_THIRDPARTY "${CMAKE_CURRENT_LIST_DIR}/../../thirdparty")

add_library (hostage_plugin_hosting STATIC
    "${HOSTAGE_WORKER_DIR}/MessageLoop.cpp"
    "${HOSTAGE_WORKER_DIR}/Vst3Host.cpp"
    "${HOSTAGE_WORKER_DIR}/ClapHost.cpp"
    "${HOSTAGE_WORKER_DIR}/Description.cpp"
    "${HOSTAGE_WORKER_DIR}/VendorPresetApply.cpp")
target_include_directories (hostage_plugin_hosting PUBLIC
    "${HOSTAGE_WORKER_DIR}"
    "${HOSTAGE_THIRDPARTY}/vst3sdk"
    "${HOSTAGE_THIRDPARTY}/clap/include")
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
endif()

add_executable (HoSTagePluginWorker
    "${HOSTAGE_WORKER_DIR}/PluginWorkerMain.cpp"
    "${HOSTAGE_WORKER_DIR}/PluginWorkerCrashReporter.cpp"
    "${HOSTAGE_WORKER_DIR}/EditorFrame.cpp")
target_link_libraries (HoSTagePluginWorker PRIVATE hostage_plugin_hosting)
if (WIN32)
    # The live worker's minidumps; Hostage itself never links DbgHelp.
    target_link_libraries (HoSTagePluginWorker PRIVATE dbghelp)
endif()

add_executable (HoSTagePluginScanner "${HOSTAGE_WORKER_DIR}/ScannerWorkerMain.cpp")
target_link_libraries (HoSTagePluginScanner PRIVATE hostage_plugin_hosting)

if (HOSTAGE_TESTS)
    # The one check that they work: a real plug-in scanned, loaded, played and its state read.
    # Name one with HOSTAGE_TEST_PLUGIN (a .vst3 or .clap) when configuring; without it, it skips.
    add_executable (HoSTageWorkerProgramsTests "${CMAKE_CURRENT_LIST_DIR}/../tests/WorkerProgramsWork.cpp")
    target_link_libraries (HoSTageWorkerProgramsTests PRIVATE hostage_core)
    add_dependencies (HoSTageWorkerProgramsTests HoSTagePluginWorker HoSTagePluginScanner)
    set (HOSTAGE_TEST_PLUGIN "" CACHE FILEPATH "A .vst3 or .clap the worker programs' check runs")
    add_test (NAME HoSTageWorkerPrograms
              COMMAND HoSTageWorkerProgramsTests "$<TARGET_FILE:HoSTagePluginScanner>"
                      "$<TARGET_FILE:HoSTagePluginWorker>" "${HOSTAGE_TEST_PLUGIN}")

    foreach (program IN ITEMS HoSTagePluginWorker HoSTagePluginScanner)
        add_test (NAME ${program}HasNoJuce
                  COMMAND "${CMAKE_COMMAND}" "-DSOURCES=${CMAKE_CURRENT_LIST_DIR}/.."
                          "-DPROGRAM=$<TARGET_FILE:${program}>" "-DCACHE=${CMAKE_BINARY_DIR}/CMakeCache.txt"
                          -P "${CMAKE_CURRENT_LIST_DIR}/CheckNoJuce.cmake")
    endforeach()
endif()
