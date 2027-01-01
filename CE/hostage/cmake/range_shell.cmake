# HoSTage's own window (src/Main.cpp): the window and web view of CE/core/window, and the page bridge and dialogs
# CONspire uses (CE/conspire/src/Bridge.cpp, Platform.cpp). Built as objects until the service's
# eight parts are in; then it becomes the HoSTage program.
set (HOSTAGE_THIRDPARTY "${CMAKE_CURRENT_LIST_DIR}/../../thirdparty")
set (HOSTAGE_CONSPIRE_SRC "${CMAKE_CURRENT_LIST_DIR}/../../conspire/src")

if (NOT TARGET ce_window)
    add_subdirectory ("${CMAKE_CURRENT_LIST_DIR}/../../core/window" ce_window)
endif()
add_library (hostage_window INTERFACE)
target_link_libraries (hostage_window INTERFACE ce_window)
if (WIN32)
    target_link_libraries (hostage_window INTERFACE dwmapi)
elseif (NOT APPLE)
    # X11 itself too: the editor windows size the worker's X11 frame inside them (src/EditorWindows.cpp).
    find_package (X11 REQUIRED)
    target_link_libraries (hostage_window INTERFACE ${X11_LIBRARIES})
endif()

include ("${HOSTAGE_CONSPIRE_SRC}/../cmake/MacDialogs.cmake")
add_library (hostage_shell OBJECT src/Main.cpp src/DawLink.cpp src/EditorWindows.cpp src/EditorDock.cpp "${HOSTAGE_CONSPIRE_SRC}/Bridge.cpp" "${HOSTAGE_CONSPIRE_SRC}/Platform.cpp")
conspire_mac_dialogs (hostage_shell)
target_include_directories (hostage_shell PRIVATE "${HOSTAGE_CONSPIRE_SRC}")
target_link_libraries (hostage_shell PRIVATE hostage_core hostage_window)
