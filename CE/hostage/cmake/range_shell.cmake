# HoSTage's own window (src/Main.cpp): choc's window and web view, and the page bridge and dialogs
# CONspire uses (CE/conspire/src/Bridge.cpp, Platform.cpp). Built as objects until the service's
# eight parts are in; then it becomes the HoSTage program.
set (HOSTAGE_THIRDPARTY "${CMAKE_CURRENT_LIST_DIR}/../../thirdparty")
set (HOSTAGE_CONSPIRE_SRC "${CMAKE_CURRENT_LIST_DIR}/../../conspire/src")

add_library (hostage_choc INTERFACE)
target_include_directories (hostage_choc SYSTEM INTERFACE "${HOSTAGE_THIRDPARTY}/choc")
if (WIN32)
    target_link_libraries (hostage_choc INTERFACE ole32 oleaut32 shell32 user32 gdi32 uuid advapi32 version dwmapi)
elseif (APPLE)
    target_link_libraries (hostage_choc INTERFACE "-framework WebKit" "-framework CoreServices")
else()
    find_package (PkgConfig REQUIRED)
    find_package (Threads REQUIRED)
    pkg_check_modules (hostage_gtk3 REQUIRED IMPORTED_TARGET gtk+-3.0)
    pkg_check_modules (hostage_webkit2 REQUIRED IMPORTED_TARGET webkit2gtk-4.1)
    # X11 itself too: the editor windows size the worker's X11 frame inside them (src/EditorWindows.cpp).
    find_package (X11 REQUIRED)
    target_link_libraries (hostage_choc INTERFACE PkgConfig::hostage_gtk3 PkgConfig::hostage_webkit2 Threads::Threads
                                                  ${X11_LIBRARIES})
endif()

include ("${HOSTAGE_CONSPIRE_SRC}/../cmake/MacDialogs.cmake")
add_library (hostage_shell OBJECT src/Main.cpp src/EditorWindows.cpp "${HOSTAGE_CONSPIRE_SRC}/Bridge.cpp" "${HOSTAGE_CONSPIRE_SRC}/Platform.cpp")
conspire_mac_dialogs (hostage_shell)
target_include_directories (hostage_shell PRIVATE "${HOSTAGE_CONSPIRE_SRC}")
target_link_libraries (hostage_shell PRIVATE hostage_core hostage_choc)
