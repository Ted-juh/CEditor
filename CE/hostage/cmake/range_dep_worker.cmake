# The plug-in catalogue, the scanner's coordinator, the auditioner's child process, the editor's
# picture and the host's side of the live plug-in worker (Modus Operandi plan, step 13). Included
# by CE/hostage/CMakeLists.txt's glob, after hostage_core and the test switch are defined.
#
# Child processes, shared memory and the control pipe are our own code (ChildProcess.cpp,
# PluginWorkerSharedMemory.cpp, NamedPipe.cpp), on Win32 and POSIX.

target_sources (hostage_core PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../src/PluginCatalog.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../src/PluginScannerCoordinator.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../src/SonicAnalysisWorker.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../src/ChildProcess.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../src/EditorSnapshot.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../src/NamedPipe.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../src/PluginWorkerSharedMemory.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/../src/IsolatedPluginProxy.cpp")

if (WIN32)
    # The editor picture's GDI capture, the worker's job object and its events.
    target_link_libraries (hostage_core PUBLIC user32 gdi32 advapi32)
elseif (UNIX AND NOT APPLE)
    # shm_open lives in librt on older glibc; on newer ones the library is empty and harmless.
    find_library (HOSTAGE_RT_LIBRARY rt)
    if (HOSTAGE_RT_LIBRARY)
        target_link_libraries (hostage_core PUBLIC "${HOSTAGE_RT_LIBRARY}")
    endif()

    # The X11 editor capture, only when xcb is there to build it with.
    find_path (HOSTAGE_XCB_INCLUDE xcb/xcb.h)
    find_library (HOSTAGE_XCB_LIBRARY xcb)
    if (HOSTAGE_XCB_INCLUDE AND HOSTAGE_XCB_LIBRARY)
        target_compile_definitions (hostage_core PRIVATE HOSTAGE_HAVE_XCB=1)
        target_include_directories (hostage_core PRIVATE "${HOSTAGE_XCB_INCLUDE}")
        target_link_libraries (hostage_core PUBLIC "${HOSTAGE_XCB_LIBRARY}")
    endif()
endif()
target_link_libraries (hostage_core PUBLIC Threads::Threads)

if (HOSTAGE_TESTS)
    # The catalogue saves and reads back; one message crosses the control pipe and one block's
    # signal crosses the shared mapping, with a thread as the worker.
    add_executable (HoSTageWorkerTests "${CMAKE_CURRENT_LIST_DIR}/../tests/WorkerWorks.cpp")
    target_link_libraries (HoSTageWorkerTests PRIVATE hostage_core)
    add_test (NAME HoSTageWorker COMMAND HoSTageWorkerTests)
endif()
