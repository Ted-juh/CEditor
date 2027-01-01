# cw: the message loop, desktop windows and web views of the programs of the Modus Operandi plan
# (step 17), on each system's own toolkit: GTK 3 and WebKitGTK 4.1 on Linux, Win32 and WebView2 on
# Windows, AppKit and WKWebView on macOS. A project of its own, as CE/core/value is:
#
#   cmake -S CE/core/window -B build/window -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/window && ctest --test-dir build/window --output-on-failure
#
# Other projects take it in with add_subdirectory and link ce_window. It needs cv_value, which it
# adds from CE/core/value when no one has.

cmake_minimum_required (VERSION 3.22)
project (ceWindow VERSION 0.1.0 LANGUAGES CXX)

if (PROJECT_IS_TOP_LEVEL)
    set (CMAKE_CXX_STANDARD 20)
    set (CMAKE_CXX_STANDARD_REQUIRED ON)
    set (CMAKE_CXX_EXTENSIONS OFF)
    set (CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

option (CE_WINDOW_TESTS "Build the window library's tests" ${PROJECT_IS_TOP_LEVEL})

if (NOT TARGET cv_value)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../value" value)
endif()

add_library (ce_window STATIC src/WebView.cpp src/PagePath.cpp)
target_include_directories (ce_window PUBLIC include)
target_compile_features (ce_window PUBLIC cxx_std_20)
target_link_libraries (ce_window PUBLIC cv_value)
if (WIN32)
    # The WebView2 loader is linked or built in (below): its notice goes with every program on it
    # (CE/cmake/ThirdPartyNotices.cmake).
    set_property (TARGET ce_window APPEND PROPERTY CONSPIRE_NOTICES webview2)
endif()
# Plug-ins link it into shared modules.
set_target_properties (ce_window PROPERTIES POSITION_INDEPENDENT_CODE ON)

if (WIN32)
    # WebView2: Microsoft's SDK, vendored in CE/thirdparty/webview2. MSVC links its static loader in;
    # other compilers (MinGW) carry WebView2Loader.dll's bytes inside the program.
    set (CE_WINDOW_WEBVIEW2 "${CMAKE_CURRENT_SOURCE_DIR}/../../thirdparty/webview2/build/native"
         CACHE PATH "The WebView2 SDK's build/native folder")
    target_sources (ce_window PRIVATE src/windows/MessageLoopWin32.cpp src/windows/AppWindowWin32.cpp
                                      src/windows/WebViewWin32.cpp src/windows/EmbeddedViewWin32.cpp)
    target_include_directories (ce_window SYSTEM PRIVATE "${CE_WINDOW_WEBVIEW2}/include")
    target_compile_definitions (ce_window PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
    if (CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|arm64|aarch64)$")
        set (webview2Arch arm64)
    elseif (CMAKE_SIZEOF_VOID_P EQUAL 4)
        set (webview2Arch x86)
    else()
        set (webview2Arch x64)
    endif()
    if (MSVC)
        target_compile_definitions (ce_window PRIVATE CW_WEBVIEW2_STATIC=1)
        target_link_libraries (ce_window PUBLIC "${CE_WINDOW_WEBVIEW2}/${webview2Arch}/WebView2LoaderStatic.lib")
    else()
        # The loader's bytes go inside the program, which writes them out once and loads them
        # (WebViewWin32.cpp says why): a program or plug-in stays one file.
        set (loaderDll "${CE_WINDOW_WEBVIEW2}/${webview2Arch}/WebView2Loader.dll")
        set (loaderData "${CMAKE_CURRENT_BINARY_DIR}/WebView2LoaderData.cpp")
        set_property (DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${loaderDll}")
        file (READ "${loaderDll}" bytes HEX)
        file (SIZE "${loaderDll}" size)
        string (REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${bytes}")
        string (REGEX REPLACE "((0x..,){32})" "\\1\n" bytes "${bytes}")
        file (WRITE "${loaderData}.new"
              "// Made by CE/core/window/CMakeLists.txt from ${webview2Arch}/WebView2Loader.dll. Do not edit.\n"
              "extern \"C\" const unsigned long long cwWebView2LoaderSize = ${size};\n"
              "extern \"C\" const unsigned char cwWebView2Loader[] = {\n${bytes}\n};\n")
        file (COPY_FILE "${loaderData}.new" "${loaderData}" ONLY_IF_DIFFERENT)
        target_sources (ce_window PRIVATE "${loaderData}")
    endif()
    target_link_libraries (ce_window PUBLIC ole32 oleaut32 shell32 user32 gdi32 uuid advapi32 version shlwapi)
elseif (APPLE)
    enable_language (OBJCXX)
    set (macSources src/mac/MessageLoopMac.mm src/mac/AppWindowMac.mm src/mac/WebViewMac.mm src/mac/EmbeddedViewMac.mm)
    target_sources (ce_window PRIVATE ${macSources})
    set_source_files_properties (${macSources} PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries (ce_window PUBLIC "-framework AppKit" "-framework WebKit" "-framework Foundation")
else()
    find_package (PkgConfig REQUIRED)
    pkg_check_modules (ce_window_gtk REQUIRED IMPORTED_TARGET gtk+-3.0 webkit2gtk-4.1)
    find_package (X11 REQUIRED)   # a window inside another program's (AppWindowGtk.cpp)
    find_package (Threads REQUIRED)
    target_sources (ce_window PRIVATE src/linux/MessageLoopGtk.cpp src/linux/AppWindowGtk.cpp src/linux/WebViewGtk.cpp
                                      src/linux/EmbeddedViewGtk.cpp)
    target_link_libraries (ce_window PUBLIC PkgConfig::ce_window_gtk ${X11_LIBRARIES} Threads::Threads)
endif()

if (MSVC)
    target_compile_options (ce_window PRIVATE /utf-8 /permissive- /W4 /EHsc)
else()
    target_compile_options (ce_window PRIVATE -Wall -Wextra)
endif()

if (CE_WINDOW_TESTS)
    enable_testing()
    add_executable (ceWindowTests tests/WindowTests.cpp)
    target_link_libraries (ceWindowTests PRIVATE ce_window)
    if (WIN32)
        add_executable (ceWindowHostTests tests/WindowsHost.cpp)
        target_link_libraries (ceWindowHostTests PRIVATE ce_window)
        add_test (NAME ceWindowHost COMMAND ceWindowHostTests)
        target_link_libraries (ceWindowTests PRIVATE comctl32)   # SetWindowSubclass for focus diagnostics
        add_executable (ceNativeChildTests tests/NativeChildWin32.cpp)
        target_link_libraries (ceNativeChildTests PRIVATE ce_window)
        add_test (NAME ceNativeChild COMMAND ceNativeChildTests)
        set_tests_properties (ceNativeChild PROPERTIES TIMEOUT 30)
    endif()
    if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_link_libraries (ceWindowTests PRIVATE X11)   # a host's plain window, on its own connection
    endif()
    add_test (NAME ceWindow COMMAND ceWindowTests)
    # 77: no display to open a window on.
    set_tests_properties (ceWindow PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
    add_test (NAME ceWindowHasNoJuce
              COMMAND "${CMAKE_COMMAND}" "-DSOURCES=${CMAKE_CURRENT_SOURCE_DIR}"
                      "-DPROGRAM=$<TARGET_FILE:ceWindowTests>" "-DCACHE=${CMAKE_BINARY_DIR}/CMakeCache.txt"
                      -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckNoJuce.cmake")
endif()
