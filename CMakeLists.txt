cmake_minimum_required(VERSION 3.24)
project(CEditor VERSION 0.2.0)
if(APPLE)
    enable_language(OBJC OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(APPLE)
    set(CMAKE_OBJCXX_STANDARD 23)
    set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
endif()
set(CE_ROOT "${CMAKE_SOURCE_DIR}/CE")
if(APPLE)
    set_source_files_properties(
        "${CE_ROOT}/src/InstrumentHost/PluginWorkerMain.cpp"
        "${CE_ROOT}/src/InstrumentHost/HostRuntimeShell.cpp"
        "${CE_ROOT}/src/InstrumentHost/IsolatedPluginProxy.cpp"
        PROPERTIES LANGUAGE OBJCXX)
endif()

# Embed the same performance command permissions used by the web preview.
set(HOSTAGE_STAGE_COMMAND_FILE "${CE_ROOT}/shared/stageSafeCommands.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${HOSTAGE_STAGE_COMMAND_FILE}")
file(READ "${HOSTAGE_STAGE_COMMAND_FILE}" HOSTAGE_STAGE_COMMANDS)
string(JSON HOSTAGE_COMMAND_COUNT LENGTH "${HOSTAGE_STAGE_COMMANDS}")
math(EXPR HOSTAGE_LAST_COMMAND "${HOSTAGE_COMMAND_COUNT} - 1")
set(HOSTAGE_STAGE_COMMAND_NAMES "")
foreach(index RANGE 0 ${HOSTAGE_LAST_COMMAND})
    string(JSON command GET "${HOSTAGE_STAGE_COMMANDS}" ${index})
    string(APPEND HOSTAGE_STAGE_COMMAND_NAMES "        \"${command}\",\n")
endforeach()
set(HOSTAGE_PERFORMANCE_COMMAND_FILE "${CE_ROOT}/shared/performanceCommands.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${HOSTAGE_PERFORMANCE_COMMAND_FILE}")
file(READ "${HOSTAGE_PERFORMANCE_COMMAND_FILE}" HOSTAGE_PERFORMANCE_COMMANDS)
configure_file("${CE_ROOT}/shared/HoSTagePerformanceCommands.h.in" "generated/HoSTagePerformanceCommands.h" @ONLY)
configure_file("${CE_ROOT}/shared/HoSTageStageCommands.h.in" "generated/HoSTageStageCommands.h" @ONLY)
set_property(SOURCE "${CE_ROOT}/src/InstrumentHost/InstrumentHostService.cpp"
    APPEND PROPERTY INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}/generated")

# Refuse MinGW here, where the reason still fits on a screen.
#
# JUCE does not support it and says so, but it says so from inside a header — juce_core's
# juce_TargetPlatform.h has a bare `#error "MinGW is not supported."` — which means you find out
# several hundred lines into a build, underneath the wreckage that follows from it: a
# `static_assert (sizeof (pointer_sized_int) == sizeof (void*))` reduced to `(4 == 8)` because the
# platform block that defines those types was never entered, a CRITICAL_SECTION sized `40 <= 24`,
# memset/strlen/strcmp/stricmp and __cpuid all undeclared, and a sol2 template error on top. None
# of that is a defect in this repo and none of it is worth reading.
#
# It is easy to hit by accident and the accident leaves no trace: on Windows the `native` preset
# asks for Ninja, Ninja asks CMake for a C++ compiler, and CMake takes the first one on PATH. In a
# plain PowerShell that is whatever MinGW you have installed for something else; `cl.exe` is only
# on PATH inside a Developer shell. The configure then succeeds, so the mistake surfaces as a
# compile failure in JUCE rather than as a wrong compiler.
if(MINGW)
    message(FATAL_ERROR
        "MinGW cannot build this project — JUCE rejects it outright (juce_TargetPlatform.h).\n"
        "CMake picked ${CMAKE_CXX_COMPILER}, which is the first compiler on PATH.\n"
        "\n"
        "Build with MSVC instead. Delete the cache first, because it has the compiler pinned:\n"
        "    Remove-Item -Recurse -Force build/native\n"
        "then EITHER open 'x64 Native Tools Command Prompt for VS 2022' (or run\n"
        "Launch-VsDevShell.ps1 -Arch amd64) and re-run the configure there, so cl.exe is found:\n"
        "    cmake --preset native -DCEDITOR_SCRIPTING=ON -DCEDITOR_DEV_MODE=OFF\n"
        "OR stay in a plain shell and let CMake find MSVC itself:\n"
        "    cmake -S . -B build/native -G \"Visual Studio 17 2022\" -A x64 -DCEDITOR_SCRIPTING=ON -DCEDITOR_DEV_MODE=OFF")
endif()

# Register the test executables below with CTest so `ctest --test-dir <build> -C <config>` (and CI)
# discovers and runs them all; each exe returns non-zero on failure.
enable_testing()
option(CEDITOR_DEV_MODE "Load the frontend from the Vite dev server" ON)

# The GUI app, the standalone player and the VST default to Windows-only, but the reason is
# narrower than it looks and it is worth knowing exactly where the wall is, because "it needs
# Windows" was used for a long time to avoid checking anything at all off it.
#
# What is actually Windows-only is the LINK, and one library of it: `dwmapi`. Everything else
# builds here. All thirty translation units of the CEditor target compile on Linux — Main.cpp
# included — with the real app defines (JUCE_WEB_BROWSER=1, JUCE_USE_WIN_WEBVIEW2=1), and even
# WebView2LoaderStatic.lib goes through the linker without complaint. juceaide is not a wall
# either: the vendored .exe runs under Wine and bakes BinaryData correctly, which is what
# CEDITOR_JUCE_HELPER_DIR below is for. See CLAUDE.md, "Local verification", for the recipe.
#
# So the honest split is:
#   compiles anywhere   — every CE/src file, every JUCE module, the generated binary data
#   needs Windows       — the final link (dwmapi), and MSVC's opinion of the source
#
# That second one is not a formality: the commit before this comment was written fixed a
# C3861 that GCC and Clang both accept, caused by a function sitting behind the wrong #if. A
# clean Linux compile is a strong check and not a substitute for the CI run.
#
# The TESTS need none of it, so they are always configured and the app is not.
# `cmake -B build -DCEDITOR_BUILD_APP=ON` turns the app on wherever you are.
if(WIN32)
    set(CEDITOR_BUILD_APP_DEFAULT ON)
else()
    set(CEDITOR_BUILD_APP_DEFAULT OFF)
endif()
option(CEDITOR_BUILD_APP "Build the GUI app, the standalone player and the VST (dwmapi is linked on Windows only; builds anywhere with a JUCE-supported webview)" ${CEDITOR_BUILD_APP_DEFAULT})

# A worker minidump is only actionable when its exact linker PDB still exists. Release normally
# omits debug information, so preserve optimized symbols for crash-contained helper processes in a
# private build-tree directory. /Z7 keeps compile records in the objects until the linker writes the
# final PDB; /DEBUG:FULL creates that PDB without disabling Release optimisations, and PDBALTPATH
# keeps the developer's absolute build path out of the shipped executable's debug directory.
function(ce_enable_private_release_symbols target)
    if(MSVC)
        target_compile_options(${target} PRIVATE "$<$<CONFIG:Release>:/Z7>")
        target_link_options(${target} PRIVATE
            "$<$<CONFIG:Release>:/DEBUG:FULL>"
            "$<$<CONFIG:Release>:/OPT:REF>"
            "$<$<CONFIG:Release>:/OPT:ICF>"
            "$<$<CONFIG:Release>:/PDBALTPATH:$<TARGET_PDB_FILE_NAME:${target}>>"
        )
        set_target_properties(${target} PROPERTIES
            PDB_NAME_RELEASE "${target}"
            PDB_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/symbols/Release"
        )
    endif()
endfunction()

# JUCE 8.0.7 from local install
#
# The install is vendored in three parts: headers and module sources under
# JUCE/include, the CMake package under JUCE/lib, and three helper executables
# under JUCE/bin. The third part is easy to lose — a blanket `*.exe` in
# .gitignore silently kept it out of the repository, and the only symptom was
# find_package below failing inside a generated import file with "the imported
# target references the file ... but this file does not exist", which reads
# like a corrupt JUCE install rather than a missing commit.
#
# So check first and say what is actually wrong. These files are not
# buildable from what is vendored here (the install carries no juceaide
# source), so the fix is always to copy them in from a JUCE 8.0.7 install.
set(JUCE_VENDORED_BIN "${CMAKE_SOURCE_DIR}/JUCE/bin/JUCE-8.0.7")
set(JUCE_REQUIRED_HELPERS juceaide juce_lv2_helper juce_vst3_helper)
set(CEDITOR_JUCE_HELPER_SUFFIX ".exe")
if(APPLE)
    # The Mac standalone preview needs juceaide, not the Windows format helpers.
    # Other product/export targets are not part of this preview's build presets.
    set(JUCE_REQUIRED_HELPERS juceaide)
    set(CEDITOR_JUCE_HELPER_SUFFIX "")
endif()

# Where to find the helpers, overridable so the vendored .exe files are not the only answer:
#   -DCEDITOR_JUCE_HELPER_DIR=/path/to/dir
# holding `juceaide.exe`, `juce_lv2_helper.exe`, `juce_vst3_helper.exe`. Those names keep the
# .exe suffix whatever the platform, because JUCEConfig.cmake hardcodes it (JUCE/lib/cmake/
# JUCE-8.0.7/JUCEConfig.cmake:71) — but nothing requires them to BE Windows binaries. A shell
# script that execs `wine juceaide.exe` works, and is how the app target is built off Windows.
#
# This used to compute a platform suffix and check for `juceaide` with no extension on Linux
# while the import below went on pointing at `juceaide.exe`. The two never agreed: dropping
# genuine native helpers in would satisfy the check and then fail at build time on a path that
# does not exist, and the vendored .exe files failed the check while being perfectly usable.
# One name, checked and imported in the same place, is the fix.
set(CEDITOR_JUCE_HELPER_DIR "${JUCE_VENDORED_BIN}" CACHE PATH
    "Directory holding juceaide.exe and the plugin format helpers (may be Wine wrappers)")

set(JUCE_MISSING_HELPERS "")
foreach(helper IN LISTS JUCE_REQUIRED_HELPERS)
    if(NOT EXISTS "${CEDITOR_JUCE_HELPER_DIR}/${helper}${CEDITOR_JUCE_HELPER_SUFFIX}")
        list(APPEND JUCE_MISSING_HELPERS "  ${CEDITOR_JUCE_HELPER_DIR}/${helper}${CEDITOR_JUCE_HELPER_SUFFIX}")
    endif()
endforeach()

# The helpers are needed to BUILD THE APP, and only then: juceaide is what
# juce_add_binary_data, the generated JuceHeader and the plugin bundles invoke.
# A test target is a plain add_executable linking juce_core, and never calls it.
#
# This used to be an unconditional FATAL_ERROR, which meant the whole project —
# tests included — refused to configure anywhere but Windows, because the
# vendored helpers are .exe. That was a guard written for one failure standing
# in front of a build that has nothing to do with it. The 13 test executables
# compile and pass on Linux; they had simply never been run.
if(APPLE AND JUCE_MISSING_HELPERS AND CEDITOR_BUILD_APP)
    message(FATAL_ERROR "Build native JUCE tools with bash tools/macos/bootstrap-tools.sh, then use a hostage-macos preset. See docs/hostage-macos.md.")
endif()
if(JUCE_MISSING_HELPERS AND CEDITOR_BUILD_APP)
    string(REPLACE ";" "\n" JUCE_MISSING_HELPERS_TEXT "${JUCE_MISSING_HELPERS}")
    message(FATAL_ERROR
        "The vendored JUCE 8.0.7 install is missing its helper executables:\n"
        "${JUCE_MISSING_HELPERS_TEXT}\n\n"
        "JUCE/include and JUCE/lib are committed but JUCE/bin is not, so "
        "find_package(JUCE) cannot resolve juce::juceaide and the plugin "
        "format helpers.\n\n"
        "Copy them from a JUCE 8.0.7 install (they sit in bin/JUCE-8.0.7 "
        "there too) and commit them. .gitignore has an exception for this "
        "directory; without it the blanket *.exe rule drops them again.\n\n"
        "Off Windows you do not need native ones: point "
        "-DCEDITOR_JUCE_HELPER_DIR at a directory of wrappers that exec them "
        "under Wine. See CLAUDE.md, \"Local verification\".")
endif()

list(APPEND CMAKE_PREFIX_PATH "${CMAKE_SOURCE_DIR}/JUCE/lib/cmake/JUCE-8.0.7")
find_package(JUCE CONFIG REQUIRED)

# JUCEConfig.cmake hardcodes each helper's IMPORTED_LOCATION to the vendored path, so honouring
# CEDITOR_JUCE_HELPER_DIR means re-pointing the imported targets after the fact. Only when it has
# been moved: the default path is what find_package already set, and rewriting it to the same
# value would be noise.
if(NOT CEDITOR_JUCE_HELPER_DIR STREQUAL JUCE_VENDORED_BIN)
    foreach(helper IN LISTS JUCE_REQUIRED_HELPERS)
        if(TARGET juce::${helper})
            set_target_properties(juce::${helper} PROPERTIES
                IMPORTED_LOCATION "${CEDITOR_JUCE_HELPER_DIR}/${helper}${CEDITOR_JUCE_HELPER_SUFFIX}")
        endif()
    endforeach()
    message(STATUS "CEditor: JUCE helpers from ${CEDITOR_JUCE_HELPER_DIR}")
endif()

# --- choc: the player's script-MIDI output queue ------------------------------------------------
# Header-only, ISC. Three headers of Tracktion's choc, with three local patches to the FIFO;
# CE/thirdparty/choc/VENDORED.md has the commit, the hashes and the patches. SYSTEM, like SQLite,
# because it is upstream code nobody here edits beyond those patches.
add_library(ce_choc INTERFACE)
target_include_directories(ce_choc SYSTEM INTERFACE "${CE_ROOT}/thirdparty/choc")

# --- SQLite: Hostage's sound library ------------------------------------------------------------
# Vendored, public domain; CE/thirdparty/sqlite/VENDORED.md says where it came from. Built here,
# above the app block, because the service tests use it as well as the app and the host targets.
# The options are sqlite.org's recommended set, plus SQLITE_OMIT_LOAD_EXTENSION: nothing loads
# extensions, and leaving it in would need libdl on Linux. Warnings are off because it is upstream
# code nobody here edits. It is position-independent because the host plug-in (CEHostVST3) links it
# into a shared object.
find_package(Threads REQUIRED)
add_library(ce_sqlite STATIC "${CE_ROOT}/thirdparty/sqlite/sqlite3.c")
target_include_directories(ce_sqlite SYSTEM PUBLIC "${CE_ROOT}/thirdparty/sqlite")
target_compile_definitions(ce_sqlite PRIVATE
    SQLITE_DQS=0
    SQLITE_DEFAULT_MEMSTATUS=0
    SQLITE_DEFAULT_WAL_SYNCHRONOUS=1
    SQLITE_LIKE_DOESNT_MATCH_BLOBS
    SQLITE_MAX_EXPR_DEPTH=0
    SQLITE_OMIT_DEPRECATED
    SQLITE_OMIT_LOAD_EXTENSION
    SQLITE_OMIT_SHARED_CACHE
    SQLITE_USE_ALLOCA)
target_compile_options(ce_sqlite PRIVATE $<IF:$<C_COMPILER_ID:MSVC>,/w,-w>)
set_target_properties(ce_sqlite PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(ce_sqlite PUBLIC Threads::Threads)

# ------------------------------------------------------------------ the app, the player, the VST
# Everything from here to the tests needs WebView2 and a native juceaide. See CEDITOR_BUILD_APP.

# HoSTage uses three CTRL49 assets. CEditor and its bridge also use device-specific defaults.
set(HOSTAGE_CTRL49_INPUTS
    "${CMAKE_SOURCE_DIR}/tools/ctrl49/Hostage_MultiKnob.lua"
    "${CMAKE_SOURCE_DIR}/tools/ctrl49/knob_strip.png"
    "${CMAKE_SOURCE_DIR}/tools/ctrl49/live_knobs.png"
    "${CMAKE_SOURCE_DIR}/tools/ctrl49/live_neon.png"
    "${CMAKE_SOURCE_DIR}/tools/ctrl49/hostage_logo.png"
    "${CMAKE_SOURCE_DIR}/tools/installer/hostage.svg")
set(HOSTAGE_CTRL49_EMBED_OUT "${CMAKE_BINARY_DIR}/generated/HostageCtrl49Assets.cpp")
add_custom_command(
    OUTPUT "${HOSTAGE_CTRL49_EMBED_OUT}"
    COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_SOURCE_DIR} -DOUT=${HOSTAGE_CTRL49_EMBED_OUT}
        -DHOSTAGE_ONLY=ON -P ${CMAKE_SOURCE_DIR}/tools/ctrl49/embed_assets.cmake
    DEPENDS "${CMAKE_SOURCE_DIR}/tools/ctrl49/embed_assets.cmake" ${HOSTAGE_CTRL49_INPUTS}
    COMMENT "Embedding HoSTage CTRL49 page and graphics"
    VERBATIM)
set(CTRL49_EMBED_OUT "${CMAKE_BINARY_DIR}/generated/Ctrl49EmbeddedAssets.cpp")
add_custom_command(
    OUTPUT "${CTRL49_EMBED_OUT}"
    COMMAND ${CMAKE_COMMAND}
        -DROOT=${CMAKE_SOURCE_DIR}
        -DOUT=${CTRL49_EMBED_OUT}
        -P ${CMAKE_SOURCE_DIR}/tools/ctrl49/embed_assets.cmake
    DEPENDS
        "${CMAKE_SOURCE_DIR}/tools/ctrl49/embed_assets.cmake"
        "${CMAKE_SOURCE_DIR}/tools/ctrl49/CEditor_MultiKnob.lua"
        "${CMAKE_SOURCE_DIR}/tools/ctrl49/CEditor_Bridge.lua"
        "${CMAKE_SOURCE_DIR}/tools/ctrl49/CEditor_PresetList.lua"
        ${HOSTAGE_CTRL49_INPUTS}
        "${CMAKE_SOURCE_DIR}/tools/ctrl49/bridge-default.assignment.json"
        "${CMAKE_SOURCE_DIR}/tools/ctrl49/gaia-patches.presetbank.json"
        "${CMAKE_SOURCE_DIR}/CE/profiles/test/roland-gaia.ceditor-device.json"
    COMMENT "Embedding CTRL49 bridge assets"
)

if(CEDITOR_BUILD_APP)
    # --- WebView2 SDK (from NuGet package in CE/thirdparty/) ---
    set(WEBVIEW2_DIR "${CE_ROOT}/thirdparty/webview2/build/native")
    set(WEBVIEW2_INCLUDE "${WEBVIEW2_DIR}/include")
    set(WEBVIEW2_LIB_DIR "${WEBVIEW2_DIR}/x64")

    # --- Binary resources (icon etc.) ---
    juce_add_binary_data(CEditorData
        HEADER_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/BinaryData"
        SOURCES
            "${CE_ROOT}/include/MainApplication/logo.png"
    )

    # --- Player web bundle embedded into the player/plugin (self-contained, host-path-independent) ---
    # The player and the VST3 serve player.html + assets from this BinaryData, so the WebView paints
    # regardless of where the host loads the binary from (fixes blank UI in a DAW).
    #
    # Not dist/ itself: dist-embed/, which the Vite build writes with dist/ (embedPlayerBundle in
    # CE/web/vite.config.js, scripts/embed-web.mjs) — the files player.html and host.html can reach, the only two
    # pages served from here, each gzip-compressed and inflated as the page asks for it
    # (PlayerHost.cpp, HostRuntimeShared.h). Globbing dist/ embedded the editor too: 21.6 MB of
    # every 37 MB plug-in, where these come to 6.3. A build that failed leaves no dist-embed/, and a
    # player built without it would be blank wherever its dist/ is not on disk, so that stops here.
    file(GLOB_RECURSE PLAYER_WEB_DIST CONFIGURE_DEPENDS "${CE_ROOT}/web/dist-embed/*")
    if (NOT PLAYER_WEB_DIST)
        message(FATAL_ERROR "CE/web/dist-embed is empty: run `npm run build` in CE/web first. The build writes "
                            "dist-embed/ with dist/, and the player, the plug-in and Hostage embed it.")
    endif()
    juce_add_binary_data(PlayerWebData
        HEADER_NAME PlayerWebResources.h
        NAMESPACE PlayerWebData
        HEADER_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/PlayerWebData"
        SOURCES ${PLAYER_WEB_DIST}
    )

    # --- Standalone GUI app ---
    juce_add_gui_app(CEditor
        # Off Windows the editor's page runs in the system web view (WebKitGTK on Linux), and JUCE
        # only adds that module's compile and link flags when asked. HoSTage has asked since its
        # Linux port; without it juce_gui_extra stops at <gtk/gtk.h>.
        NEEDS_WEB_BROWSER TRUE
        NEEDS_CURL TRUE
        PRODUCT_NAME "CEditor"
        COMPANY_NAME "Tedjuh-inc"
        ICON_BIG   "${CE_ROOT}/include/MainApplication/logo.png"
        ICON_SMALL "${CE_ROOT}/include/MainApplication/logo.png"
    )

    target_sources(CEditor PRIVATE
        "${CE_ROOT}/src/InstrumentHost/HardwarePanelWindow.cpp"
        "${CE_ROOT}/src/Player/PlayerHost.cpp"
        "${CE_ROOT}/src/WebViewProfileFolders.cpp"
        "${CE_ROOT}/src/Main.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileEngine.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileService.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceMidiIO.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceLoopback.cpp"
        "${CE_ROOT}/src/DeviceProfile/SimulatedDevice.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceMessages.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceRequests.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceJobs.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceMidiCi.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceVars.cpp"
        "${CE_ROOT}/src/DeviceProfile/MidiCiSession.cpp"
        "${CE_ROOT}/src/Osc/OscService.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceRuntimeBridge.cpp"
        "${CE_ROOT}/src/WebViewHost.cpp"
        "${CE_ROOT}/src/ValueTreeBridge.cpp"
        "${CE_ROOT}/src/ValueTreeBridgeHandlers.cpp"
        "${CE_ROOT}/src/ValueTreeBridgeState.cpp"
        "${CE_ROOT}/src/InstrumentHost/PluginCatalog.cpp"
        "${CE_ROOT}/src/InstrumentHost/PluginScannerCoordinator.cpp"
        "${CE_ROOT}/src/Performance/PatternModel.cpp"
        "${CE_ROOT}/src/Performance/PatternCompiler.cpp"
        "${CE_ROOT}/src/Performance/PerformanceEngine.cpp"
        "${CE_ROOT}/src/InstrumentHost/RackModel.cpp"
        "${CE_ROOT}/src/InstrumentHost/InstrumentRackHost.cpp"
        "${CE_ROOT}/src/InstrumentHost/IsolatedPluginProxy.cpp"
        "${CE_ROOT}/src/InstrumentHost/PluginWorkerSharedMemory.cpp"
        "${CE_ROOT}/src/Performance/MidiInsertRack.cpp"
        "${CE_ROOT}/src/Performance/PracticeScore.cpp"
        "${CE_ROOT}/src/Performance/PracticeSession.cpp"
        "${CE_ROOT}/src/InstrumentHost/InstrumentHostService.cpp"
        "${CE_ROOT}/src/InstrumentHost/SonicProbe.cpp"
        "${CE_ROOT}/src/InstrumentHost/SonicAnalysisJob.cpp"
        "${CE_ROOT}/src/InstrumentHost/SonicAnalysisWorker.cpp"
        "${CE_ROOT}/src/InstrumentHost/SnapshotStore.cpp"
        "${CE_ROOT}/src/ControlSurface/SurfaceBrowse.cpp"
        "${CE_ROOT}/src/InstrumentHost/PlatformMatrix.cpp"
        "${CE_ROOT}/src/InstrumentHost/SupportBundle.cpp"
        "${CE_ROOT}/src/Licensing/Licence.cpp"
        "${CE_ROOT}/src/Licensing/Entitlements.cpp"
        "${CE_ROOT}/src/Licensing/LicenceStore.cpp"
        "${CE_ROOT}/src/ControlSurface/SurfaceProfile.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49RackDisplay.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49PerformanceDisplay.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49StagePages.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Session.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Reducer.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49SurfaceBroker.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49WindowsEndpoints.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49LinuxEndpoints.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49MacEndpoints.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49WinMmOutput.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49PrivateInput.cpp"
        "${CTRL49_EMBED_OUT}"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Protocol.cpp"
        "${CE_ROOT}/src/InstrumentHost/ParameterModel.cpp"
        "${CE_ROOT}/src/InstrumentHost/Library.cpp"
        "${CE_ROOT}/src/InstrumentHost/LibraryStore.cpp"
        "${CE_ROOT}/src/InstrumentHost/PluginEditorHost.cpp"
        "${CE_ROOT}/src/InstrumentHost/FloatingEditorWindows.cpp"
        "${CE_ROOT}/src/InstrumentHost/EditorSnapshot.cpp"
    )

    target_compile_definitions(CEditor PRIVATE
        CEDITOR_SOURCE_ROOT="${CMAKE_SOURCE_DIR}"
        JUCE_WEB_BROWSER=1
        JUCE_USE_WIN_WEBVIEW2=1
        JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1
        # Hostage: the editor scans and hosts inner VST3
        # instruments. The scanner runs out-of-process (CEditorPluginScanner below); this is
        # the in-editor hosting half — catalogue resolution, instantiation, the rack.
        JUCE_PLUGINHOST_VST3=1
        # Dev mode: load from Vite dev server (http://localhost:5173)
        # Set to 0 for production builds that serve files from the installed bundle
        CEDITOR_DEV_MODE=$<IF:$<BOOL:${CEDITOR_DEV_MODE}>,1,0>
    )

    # The Creator licence (docs/design/hostage-creator-editor-player.md, step 5). The public half
    # of the key Creator licences are signed with — the public.key that `CEditorLicenceTool
    # keypair` writes — compiled into the creator. Unset, Build product asks for no licence,
    # which is every build until the owner decides to sell one. Set and unreadable, the configure
    # stops: a build asked to require a licence must not quietly ship without the check.
    set(CEDITOR_CREATOR_PUBLIC_KEY_FILE "" CACHE FILEPATH
        "public.key the Creator licences are verified against; empty = Build product needs no licence")
    if (CEDITOR_CREATOR_PUBLIC_KEY_FILE)
        if (NOT EXISTS "${CEDITOR_CREATOR_PUBLIC_KEY_FILE}")
            message(FATAL_ERROR "CEDITOR_CREATOR_PUBLIC_KEY_FILE names ${CEDITOR_CREATOR_PUBLIC_KEY_FILE}, which is not there.")
        endif()
        file(READ "${CEDITOR_CREATOR_PUBLIC_KEY_FILE}" CE_CREATOR_PUBLIC_KEY)
        string(STRIP "${CE_CREATOR_PUBLIC_KEY}" CE_CREATOR_PUBLIC_KEY)
        if (NOT CE_CREATOR_PUBLIC_KEY MATCHES "^[0-9a-fA-F]+,[0-9a-fA-F]+$")
            message(FATAL_ERROR "${CEDITOR_CREATOR_PUBLIC_KEY_FILE} is not a key CEditorLicenceTool wrote (hex,hex).")
        endif()
        target_compile_definitions(CEditor PRIVATE CEDITOR_CREATOR_PUBLIC_KEY="${CE_CREATOR_PUBLIC_KEY}")
        message(STATUS "CEditor: Build product needs a Creator licence (key from ${CEDITOR_CREATOR_PUBLIC_KEY_FILE}).")
    endif()

    target_include_directories(CEditor PRIVATE
        "${WEBVIEW2_INCLUDE}"
        # CE/src on the include path, like every other target here. It was missing, and it went
        # unnoticed for as long as it did because the .cpp files at the ROOT of CE/src resolve
        # "InstrumentHost/Foo.h" relative to themselves and never needed it. The moment a header
        # INSIDE a subdirectory reached across to another one — RackModel.h asking for
        # "Performance/PatternModel.h" — that fallback stopped applying and the app target would
        # not compile at all. Fifteen such includes exist across ControlSurface, DeviceProfile,
        # Export, InstrumentHost, Licensing, Performance and Scripting.
        "${CE_ROOT}/src"
        "${CMAKE_BINARY_DIR}/BinaryData"
    )

    target_link_libraries(CEditor PRIVATE ce_sqlite PlayerWebData
        $<$<PLATFORM_ID:Windows>:winmm>   # CTRL49 WinMM transport, see the test target's note
        juce::juce_core
        juce::juce_cryptography
        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_dsp           # the auditioner's FFT: SonicProbe's spectral centroid
        juce::juce_midi_ci
        juce::juce_data_structures
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_gui_extra
        "${WEBVIEW2_LIB_DIR}/WebView2LoaderStatic.lib"
        # DWM is the Windows title-bar API and nothing else; the calls that use it sit behind
        # JUCE_WINDOWS. Linking it unconditionally was the one line that stopped the app linking
        # on Linux, where JUCE runs the same UI in WebKitGTK. Gate the link the way the calls are.
        $<$<PLATFORM_ID:Windows>:dwmapi>
        CEditorData
    )

    # --- Standalone player (Phase B4): runs an exported panel, no editor ---
    juce_add_gui_app(CEditorPlayer
        PRODUCT_NAME "CEditor Player"
        COMPANY_NAME "Tedjuh-inc"
    )

    target_sources(CEditorPlayer PRIVATE
        "${CE_ROOT}/src/Player/PlayerMain.cpp"
        "${CE_ROOT}/src/Player/PlayerHost.cpp"
        "${CE_ROOT}/src/WebViewProfileFolders.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileEngine.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileService.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceMidiIO.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceLoopback.cpp"
        "${CE_ROOT}/src/DeviceProfile/SimulatedDevice.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceMessages.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceRequests.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceJobs.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceMidiCi.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceVars.cpp"
        "${CE_ROOT}/src/DeviceProfile/MidiCiSession.cpp"
        "${CE_ROOT}/src/Osc/OscService.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceRuntimeBridge.cpp"
    )

    target_compile_definitions(CEditorPlayer PRIVATE
        CEDITOR_SOURCE_ROOT="${CMAKE_SOURCE_DIR}"
        JUCE_WEB_BROWSER=1
        JUCE_USE_WIN_WEBVIEW2=1
        JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1
        CEDITOR_DEV_MODE=$<IF:$<BOOL:${CEDITOR_DEV_MODE}>,1,0>
    )

    target_include_directories(CEditorPlayer PRIVATE
        "${WEBVIEW2_INCLUDE}"
        "${CE_ROOT}/src"
        "${CMAKE_BINARY_DIR}/PlayerWebData"
    )

    target_link_libraries(CEditorPlayer PRIVATE
        juce::juce_core
        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_midi_ci
        juce::juce_data_structures
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_gui_extra
        "${WEBVIEW2_LIB_DIR}/WebView2LoaderStatic.lib"
        $<$<PLATFORM_ID:Windows>:dwmapi>
        PlayerWebData
    )

    # --- Player as a plugin (Phase C/D): VST3 wrapping the same PlayerHost runtime ---
    # Phase D parameterizes the per-panel identity + panel via cache vars so the generator can
    # stamp out unique-per-panel binaries (the Ctrlr fix: distinct PLUGIN_CODE/name -> distinct FUID).
    set(CE_VST_PRODUCT_NAME "CEditor Player VST" CACHE STRING "Per-panel plugin product name")
    set(CE_VST_PLUGIN_CODE  "Cep1"               CACHE STRING "Per-panel 4-char plugin code")
    # "Tedjuh", not "Tedjuh-inc": this default is what a template player bakes in as its VST3 vendor
    # string, and it must agree with the fallback the exporters use when a panel names no vendor
    # (panelIdentityInputs.js, PanelIdentitySidecar.h), or the same panel's compiled VST3, template
    # VST3 and CLAP report three different vendors. The app's and host's own COMPANY_NAME are
    # separate products and stay as they are.
    set(CE_VST_COMPANY_NAME "Tedjuh"             CACHE STRING "Plugin vendor / company name")
    set(CE_VST_MFR_CODE     "Tdjh"               CACHE STRING "4-char plugin manufacturer code")
    set(CE_VST_VERSION      "1.0.0"              CACHE STRING "Plugin version string")
    # Empty by default: the export pipeline always passes the real panel via -DCE_VST_PANEL_PATH.
    # A plugin built without it loads no panel (blank player) — worth saying so, because a manual
    # build that produces a blank plugin is otherwise baffling.
    #
    # But the installer build ALWAYS has an empty panel path, by design: it ships the generic player
    # and the per-panel plugins are produced later by the export pipeline. Warning there fired on
    # every single packaging run about a state that was entirely correct, which is how a warning
    # stops being read. So the installer passes -DCE_VST_GENERIC_PLAYER=ON to say "this one is
    # meant to be panel-less", and gets a status line instead. A hand build still gets the warning.
    set(CE_VST_PANEL_PATH   ""                   CACHE STRING "Panel document the plugin loads")
    option(CE_VST_GENERIC_PLAYER "Building the panel-less player deliberately (suppresses the no-panel warning)" OFF)

    # The compiler-free export path.
    #
    # Normally each exported panel is its own relink, because the VST3 FUID is derived from
    # PLUGIN_CODE + MANUFACTURER_CODE and those are #defines. That is what made a C++ toolchain a
    # requirement on the USER's machine, and it is the reason "export runs from a source checkout"
    # was a product limitation rather than a preference.
    #
    # A template build drops that. The binary takes both its identity and its panel from the single
    # .cepanel sitting beside it, so exporting becomes "copy a prebuilt (and signable, once)
    # binary, write the panel next to it" with no compiler anywhere. The ids it reports are
    # byte-identical to the ones the relinking path produced -- CE/tests/PanelIdentitySidecarTests
    # asserts that against JUCE's own convertJucePluginId -- so a session saved against a
    # compile-per-panel export keeps finding its plugin.
    #
    # It needs a one-line patch in vendored JUCE (JUCE/VENDORED.md; guarded by the define below and
    # pinned by CE/web/test/vendoredJucePatches.test.js). OFF by default: the per-panel build is
    # still what a developer wants, and it is the path with the mileage on it.
    option(CEDITOR_TEMPLATE_PLAYER "Build a panel-agnostic player that reads its identity and panel from a .cepanel beside the binary" OFF)
    if (CE_VST_PANEL_PATH STREQUAL "")
        if (CEDITOR_TEMPLATE_PLAYER)
            message(STATUS "CEditorPlayerVST: TEMPLATE build -- identity and panel come from the .cepanel beside the binary.")
        elseif (CE_VST_GENERIC_PLAYER)
            message(STATUS "CEditorPlayerVST: generic player build, no panel baked in (as intended).")
        else()
            message(WARNING "CE_VST_PANEL_PATH is not set — CEditorPlayerVST will build but load no panel. "
                            "Pass -DCE_VST_PANEL_PATH=<your.cepanel> for a usable plugin (the export pipeline does this automatically).")
        endif()
    endif()

    # Every JUCE format reachable without a third-party gate. The gated ones stay off on purpose:
    # AAX needs Avid's SDK + PACE signing, VST2 licensing closed in 2018, AUv3 is an App Store
    # product. AU costs nothing to declare but only produces a target on a macOS build — it lights
    # up the day a Mac port exists (auSubtype is already derived per panel, waiting).
    #
    # The LV2 URI is per-panel like the CLAP id: a freeform string, kept unique by the guid hash.
    option(CEDITOR_LV2 "Also build the player plugin as LV2" ON)
    set(CE_LV2_URI "urn:ceditor:default" CACHE STRING "Per-panel LV2 URI (the export pipeline passes the real one)")
    set(CE_PLUGIN_FORMATS VST3 Standalone)
    if (CEDITOR_LV2)
        list(APPEND CE_PLUGIN_FORMATS LV2)
    endif()
    if (APPLE)
        list(APPEND CE_PLUGIN_FORMATS AU)
    endif()

    juce_add_plugin(CEditorPlayerVST
        PRODUCT_NAME "${CE_VST_PRODUCT_NAME}"
        COMPANY_NAME "${CE_VST_COMPANY_NAME}"
        PLUGIN_MANUFACTURER_CODE "${CE_VST_MFR_CODE}"
        PLUGIN_CODE "${CE_VST_PLUGIN_CODE}"
        VERSION "${CE_VST_VERSION}"
        FORMATS ${CE_PLUGIN_FORMATS}
        LV2URI "${CE_LV2_URI}"
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT TRUE
        VST3_CATEGORIES Fx
        COPY_PLUGIN_AFTER_BUILD FALSE
    )

    target_sources(CEditorPlayerVST PRIVATE
        "${CE_ROOT}/src/Player/PluginProcessor.cpp"
        "${CE_ROOT}/src/Player/PlayerHost.cpp"
        "${CE_ROOT}/src/WebViewProfileFolders.cpp"
        "${CE_ROOT}/src/Player/PlayerStandaloneApp.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileEngine.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileService.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceMidiIO.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceLoopback.cpp"
        "${CE_ROOT}/src/DeviceProfile/SimulatedDevice.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceMessages.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceRequests.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceJobs.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceMidiCi.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceVars.cpp"
        "${CE_ROOT}/src/DeviceProfile/MidiCiSession.cpp"
        "${CE_ROOT}/src/Osc/OscService.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceRuntimeBridge.cpp"
    )

    target_compile_definitions(CEditorPlayerVST PUBLIC
        JUCE_WEB_BROWSER=1
        JUCE_USE_WIN_WEBVIEW2=1
        JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_VST3_EMULATE_MIDI_CC_WITH_PARAMETERS=0
        CEDITOR_SOURCE_ROOT="${CMAKE_SOURCE_DIR}"
        CEDITOR_DEV_MODE=$<IF:$<BOOL:${CEDITOR_DEV_MODE}>,1,0>
        CEDITOR_PLAYER_PANEL_PATH="${CE_VST_PANEL_PATH}"
        CEDITOR_SIDECAR_IDENTITY=$<IF:$<BOOL:${CEDITOR_TEMPLATE_PLAYER}>,1,0>
        # The standalone is ours (Player/PlayerStandaloneApp.cpp): JUCE's keeps one settings file per
        # product name, so every copy of a panel open at once, and every panel sharing a name, read
        # and overwrote one plug-in state. PUBLIC, because the Standalone wrapper target compiles the
        # JUCE file that reads it.
        JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1
    )

    # PUBLIC for CE_ROOT/src, not PRIVATE, and the reason is easy to trip over: juce_add_plugin puts
    # the format wrappers in their own targets that LINK this one, so a PRIVATE include never
    # reaches the translation unit that compiles juce_audio_plugin_client_VST3.cpp -- which is
    # exactly the file that needs Export/Vst3SidecarIdentity.h. The compile definitions above are
    # PUBLIC for the same reason.
    target_include_directories(CEditorPlayerVST PRIVATE
        "${WEBVIEW2_INCLUDE}"
        "${CMAKE_BINARY_DIR}/PlayerWebData"
    )

    target_include_directories(CEditorPlayerVST PUBLIC
        "${CE_ROOT}/src"
    )
    target_link_libraries(CEditorPlayerVST PUBLIC ce_choc)

    target_link_libraries(CEditorPlayerVST PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_devices
        juce::juce_core
        juce::juce_cryptography
        juce::juce_midi_ci
        juce::juce_data_structures
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_gui_extra
        "${WEBVIEW2_LIB_DIR}/WebView2LoaderStatic.lib"
        $<$<PLATFORM_ID:Windows>:dwmapi>
        PlayerWebData
    )

    # --- CLAP format (via vendored clap-juce-extensions, CE/thirdparty/clap-juce-extensions) --------
    # JUCE has no native CLAP support, so the .clap comes from the free-audio wrapper: it creates a
    # CEditorPlayerVST_CLAP target reusing the same PlayerHost/plugin code. The CLAP id is a
    # freeform reverse-DNS string, so per-panel uniqueness needs no 4-char-code hashing — the
    # export pipeline passes "com.<vendor>.<panel>.<guid-hash>" straight through CE_CLAP_ID.
    #
    # INSIDE the CEDITOR_BUILD_APP guard, deliberately. clap_juce_extensions_plugin() attaches
    # itself to the CEditorPlayerVST target, which only exists in this block — off Windows there is
    # no plugin to attach to, and add_subdirectory() would pull the wrapper's own CMake into a
    # configure that has no use for it. This is the same trap the guard was added for.
    option(CEDITOR_CLAP "Build the player plugin as a CLAP alongside VST3/Standalone" ON)
    set(CE_CLAP_ID "com.tedjuh.ceditor.default" CACHE STRING "Per-panel CLAP id (the export pipeline passes the real one)")

    if (CEDITOR_CLAP)
        add_subdirectory(CE/thirdparty/clap-juce-extensions clap-juce-extensions EXCLUDE_FROM_ALL)
        clap_juce_extensions_plugin(TARGET CEditorPlayerVST
            CLAP_ID "${CE_CLAP_ID}"
            # A MIDI controller surface, not an audio processor: "utility" is the honest category
            # and "external" marks it as controlling outboard gear (both from the CLAP taxonomy).
            # CLAP also REQUIRES one main category, and "utility" is not one — clap-validator's
            # features-categories test failed on every export without it. "audio-effect" is the
            # one that matches what the plug-in is to a host: it passes audio through untouched,
            # and the VST3 build already declares itself Fx (VST3_CATEGORIES above).
            CLAP_FEATURES audio-effect utility external)
        message(STATUS "CEditor: CLAP format ENABLED (target CEditorPlayerVST_CLAP, id ${CE_CLAP_ID}).")
    endif()

    # --- The generated Hostage product ---------------------------------------------------------
    # Two wrappers around the same InstrumentHostService the editor's preview uses: a standalone
    # (CEHostStandalone — owns the audio device, persists its session per user) and an outer VST3
    # (CEHostVST3 — the DAW owns audio and session; the rack rides in the project chunk). Both
    # serve host.html out of PlayerWebData — the bundle above embeds what player.html and host.html
    # reach (CE/web/scripts/embed-web.mjs), so the runtime page ships without any packaging change.
    #
    # Identity is stamped from cache variables because the Host Project build reuses these targets
    # per product: same shape, whatever name/code the project chose (the CEditorPlayerVST
    # pattern, applied to the host).
    # Keep the internal targets and plug-in codes stable: DAW projects, build scripts and the
    # product assembler already know CEHostStandalone / CEHostVST3. Only the produced product
    # name changes. Migrate the old default in an existing CMake cache, but never overwrite a
    # custom product name.
    set(CE_HOST_PRODUCT_NAME    "Hostage"            CACHE STRING "Generated host product name")
    if (CE_HOST_PRODUCT_NAME STREQUAL "CE Instrument Host")
        message(STATUS "Hostage: migrating the legacy default product name in this build tree.")
        set(CE_HOST_PRODUCT_NAME "Hostage" CACHE STRING "Generated host product name" FORCE)
    endif()
    set(CE_HOST_PRODUCT_VERSION "0.1.0"              CACHE STRING "Generated host product version")
    set(CE_HOST_COMPANY_NAME    "Tedjuh-inc"         CACHE STRING "Generated host vendor / company name")
    set(CE_HOST_MFR_CODE        "Tdjh"               CACHE STRING "Generated host 4-char manufacturer code")
    set(CE_HOST_PLUGIN_CODE     "CehR"               CACHE STRING "Generated host 4-char plugin code")

    set(CE_HOST_PRODUCT_MANIFEST "" CACHE FILEPATH "Optional Host Project manifest supplying the host product identity")
    if(CE_HOST_PRODUCT_MANIFEST)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CE_HOST_PRODUCT_MANIFEST}")
        file(READ "${CE_HOST_PRODUCT_MANIFEST}" host_manifest)
        string(JSON CE_HOST_PRODUCT_NAME GET "${host_manifest}" productName)
        string(JSON CE_HOST_PRODUCT_VERSION GET "${host_manifest}" version)
        string(JSON CE_HOST_COMPANY_NAME GET "${host_manifest}" publisher)
    endif()

    set(CE_HOST_PANEL_SOURCES
        "${CE_ROOT}/src/InstrumentHost/HardwarePanelWindow.cpp"
        "${CE_ROOT}/src/Player/PlayerHost.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileEngine.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileService.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceMidiIO.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceLoopback.cpp"
        "${CE_ROOT}/src/DeviceProfile/SimulatedDevice.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceMessages.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceRequests.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceJobs.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceMidiCi.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceVars.cpp"
        "${CE_ROOT}/src/DeviceProfile/MidiCiSession.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceRuntimeBridge.cpp"
    )

    set(CE_HOST_COMMON_SOURCES
        "${CE_ROOT}/src/InstrumentHost/PluginCatalog.cpp"
        "${CE_ROOT}/src/InstrumentHost/PluginScannerCoordinator.cpp"
        "${CE_ROOT}/src/Performance/PatternModel.cpp"
        "${CE_ROOT}/src/Performance/PatternCompiler.cpp"
        "${CE_ROOT}/src/Performance/PerformanceEngine.cpp"
        "${CE_ROOT}/src/InstrumentHost/RackModel.cpp"
        "${CE_ROOT}/src/InstrumentHost/InstrumentRackHost.cpp"
        "${CE_ROOT}/src/InstrumentHost/IsolatedPluginProxy.cpp"
        "${CE_ROOT}/src/InstrumentHost/PluginWorkerSharedMemory.cpp"
        "${CE_ROOT}/src/Performance/MidiInsertRack.cpp"
        "${CE_ROOT}/src/Performance/PracticeScore.cpp"
        "${CE_ROOT}/src/Performance/PracticeSession.cpp"
        "${CE_ROOT}/src/Osc/OscService.cpp"
        "${CE_ROOT}/src/InstrumentHost/InstrumentHostService.cpp"
        "${CE_ROOT}/src/InstrumentHost/SonicProbe.cpp"
        "${CE_ROOT}/src/InstrumentHost/SonicAnalysisJob.cpp"
        "${CE_ROOT}/src/InstrumentHost/SonicAnalysisWorker.cpp"
        "${CE_ROOT}/src/InstrumentHost/SnapshotStore.cpp"
        "${CE_ROOT}/src/ControlSurface/SurfaceBrowse.cpp"
        "${CE_ROOT}/src/InstrumentHost/PlatformMatrix.cpp"
        "${CE_ROOT}/src/InstrumentHost/SupportBundle.cpp"
        "${CE_ROOT}/src/Licensing/Licence.cpp"
        "${CE_ROOT}/src/Licensing/Entitlements.cpp"
        "${CE_ROOT}/src/Licensing/LicenceStore.cpp"
        "${CE_ROOT}/src/ControlSurface/SurfaceProfile.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49RackDisplay.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49PerformanceDisplay.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49StagePages.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Session.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Reducer.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49SurfaceBroker.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49WindowsEndpoints.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49LinuxEndpoints.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49MacEndpoints.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49WinMmOutput.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49PrivateInput.cpp"
        "${HOSTAGE_CTRL49_EMBED_OUT}"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Protocol.cpp"
        "${CE_ROOT}/src/InstrumentHost/ParameterModel.cpp"
        "${CE_ROOT}/src/InstrumentHost/Library.cpp"
        "${CE_ROOT}/src/InstrumentHost/LibraryStore.cpp"
        "${CE_ROOT}/src/InstrumentHost/PluginEditorHost.cpp"
        "${CE_ROOT}/src/InstrumentHost/FloatingEditorWindows.cpp"
        "${CE_ROOT}/src/InstrumentHost/EditorSnapshot.cpp"
    )

    set(host_link_archive "${CE_ROOT}/thirdparty/ableton-link/link-3.1.3-headers.tar.xz")
    set(host_link_sdk "${CMAKE_CURRENT_BINARY_DIR}/host-link-sdk")
    file(SHA256 "${host_link_archive}" host_link_hash)
    if(NOT host_link_hash STREQUAL "b11c7d356c3d0608f8731272719ff3218cb53572cb3950ac81870bc1d5f4c8c1")
        message(FATAL_ERROR "Unexpected HoSTage Ableton Link SDK archive")
    endif()
    if(NOT EXISTS "${host_link_sdk}/${host_link_hash}")
        file(ARCHIVE_EXTRACT INPUT "${host_link_archive}" DESTINATION "${host_link_sdk}")
        file(TOUCH "${host_link_sdk}/${host_link_hash}")
    endif()
    include("${host_link_sdk}/AbletonLinkConfig.cmake")
    add_library(hostage_link STATIC "${CE_ROOT}/src/Performance/LinkSession.cpp")
    target_link_libraries(hostage_link PRIVATE Ableton::Link)
    if(WIN32)
        target_link_libraries(hostage_link PRIVATE ws2_32 iphlpapi)
    endif()

    set(CE_HOST_MAC_OPTIONS)
    if(APPLE)
        list(APPEND CE_HOST_MAC_OPTIONS
            BUNDLE_ID "com.tedjuh.hostage"
            MICROPHONE_PERMISSION_ENABLED TRUE
            MICROPHONE_PERMISSION_TEXT "HoSTage uses audio input for hardware instrument returns."
            HARDENED_RUNTIME_ENABLED TRUE)
    endif()
    juce_add_gui_app(CEHostStandalone
        ${CE_HOST_MAC_OPTIONS}
        NEEDS_WEB_BROWSER TRUE
        NEEDS_CURL TRUE
        PRODUCT_NAME "${CE_HOST_PRODUCT_NAME}"
        VERSION "${CE_HOST_PRODUCT_VERSION}"
        COMPANY_NAME "${CE_HOST_COMPANY_NAME}"
    )

    if (WIN32)
        target_compile_definitions(CEHostStandalone PRIVATE JUCE_USE_WINRT_MIDI=1)
        find_path(HOSTAGE_ASIO_INCLUDE_DIR iasiodrv.h HINTS ENV ASIO_SDK_DIR PATH_SUFFIXES common)
        if (HOSTAGE_ASIO_INCLUDE_DIR)
            target_include_directories(CEHostStandalone PRIVATE "${HOSTAGE_ASIO_INCLUDE_DIR}")
            target_compile_definitions(CEHostStandalone PRIVATE JUCE_ASIO=1)
            message(STATUS "HoSTage standalone: ASIO enabled")
        else()
            message(STATUS "HoSTage standalone: ASIO SDK not found; set ASIO_SDK_DIR to enable ASIO")
        endif()
    endif()
    if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(HOSTAGE_PIPEWIRE REQUIRED IMPORTED_TARGET libpipewire-0.3)
        target_sources(CEHostStandalone PRIVATE "${CE_ROOT}/src/InstrumentHost/PipeWireListen.cpp")
        target_link_libraries(CEHostStandalone PRIVATE PkgConfig::HOSTAGE_PIPEWIRE)
        option(HOSTAGE_JACK "Build the optional JACK audio backend for standalone HoSTage" ON)
        if (HOSTAGE_JACK)
            find_path(HOSTAGE_JACK_INCLUDE_DIR jack/jack.h REQUIRED)
            target_include_directories(CEHostStandalone PRIVATE "${HOSTAGE_JACK_INCLUDE_DIR}")
            target_compile_definitions(CEHostStandalone PRIVATE JUCE_JACK=1)
        endif()
    endif()
    if(WIN32)
        # JUCE 8.0.7 reads the target metadata to generate this resource, but
        # omits that input dependency, leaving Explorer metadata stale on rebuild.
        get_target_property(host_rc_dir CEHostStandalone JUCE_GENERATED_SOURCES_DIRECTORY)
        string(TOLOWER "${CE_HOST_PRODUCT_NAME}" host_icon_product)
        if(host_icon_product STREQUAL "hostage")
            configure_file(tools/installer/hostage-icon.rc.in "${host_rc_dir}/hostage-icon.rc" @ONLY)
            set_source_files_properties("${host_rc_dir}/hostage-icon.rc" PROPERTIES
                OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tools/installer/hostage.ico")
            target_sources(CEHostStandalone PRIVATE "${host_rc_dir}/hostage-icon.rc")
        endif()
        get_target_property(host_info CEHostStandalone JUCE_INFO_FILE)
        add_custom_command(OUTPUT "${host_rc_dir}/CEHostStandalone_resources.rc"
            APPEND DEPENDS "${host_info}")
    endif()

    target_sources(CEHostStandalone PRIVATE
        "${CE_ROOT}/src/InstrumentHost/HostRuntimeMain.cpp"
        "${CE_ROOT}/src/InstrumentHost/HostRuntimeShell.cpp"
        "${CE_ROOT}/src/WebViewProfileFolders.cpp"
        ${CE_HOST_COMMON_SOURCES}
        ${CE_HOST_PANEL_SOURCES}
    )

    # Data files go beside the program, but on the Mac into Contents/Resources: codesign takes
    # everything in Contents/MacOS for code and refuses a bundle with a text file there.
    if(APPLE)
        set(CE_HOST_DATA_DIR "$<TARGET_BUNDLE_CONTENT_DIR:CEHostStandalone>/Resources")
    else()
        set(CE_HOST_DATA_DIR "$<TARGET_FILE_DIR:CEHostStandalone>")
    endif()
    add_custom_command(TARGET CEHostStandalone POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CE_HOST_DATA_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CE_ROOT}/thirdparty/ableton-link/Link-Licenses.txt"
            "${CE_HOST_DATA_DIR}/Link-Licenses.txt")

    function(stage_hostage_instrument profile panel)
        set(catalog "${CE_HOST_DATA_DIR}/Hardware instruments")
        add_custom_command(TARGET CEHostStandalone POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "${catalog}"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CE_ROOT}/profiles/test/${profile}.ceditor-device.json" "${catalog}/${profile}.ceditor-device.json"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CE_ROOT}/panels/${panel}.cepanel" "${catalog}/${profile}.cepanel"
            VERBATIM)
    endfunction()
    stage_hostage_instrument(roland-sh-201 "Roland SH-201")
    stage_hostage_instrument(roland-gaia-sh01 "Roland GAIA SH-01")
    stage_hostage_instrument(yamaha-an1x-dpd "Yamaha AN1x")

    target_compile_definitions(CEHostStandalone PRIVATE
        JUCE_WEB_BROWSER=1
        $<$<PLATFORM_ID:Windows>:JUCE_USE_WIN_WEBVIEW2=1>
        $<$<PLATFORM_ID:Windows>:JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1>
        JUCE_PLUGINHOST_VST3=1
        CEDITOR_DEV_MODE=$<IF:$<BOOL:${CEDITOR_DEV_MODE}>,1,0>
        CEHOST_PRODUCT_NAME="${CE_HOST_PRODUCT_NAME}"
        CEHOST_PRODUCT_VERSION="${CE_HOST_PRODUCT_VERSION}"
    )

    target_include_directories(CEHostStandalone PRIVATE
        "$<$<PLATFORM_ID:Windows>:${WEBVIEW2_INCLUDE}>"
        "${CE_ROOT}/src"
        "${CMAKE_BINARY_DIR}/PlayerWebData"
    )

    target_link_libraries(CEHostStandalone PRIVATE hostage_link ce_sqlite juce::juce_midi_ci
        $<$<PLATFORM_ID:Windows>:winmm>   # CTRL49 WinMM transport, see the test target's note
        juce::juce_core
        # The licence check (Licensing/*.cpp in the shared host sources above) uses RSAKey and
        # SHA256. Missed when juce_cryptography was linked into the other four targets that
        # compile those sources, and invisible from Linux: both host targets are Windows-only,
        # so the first linker to see them was the owner's. LNK2019 on RSAKey was the symptom.
        juce::juce_cryptography
        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_dsp           # the auditioner's FFT: SonicProbe's spectral centroid
        juce::juce_data_structures
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_gui_extra
        "$<$<PLATFORM_ID:Windows>:${WEBVIEW2_LIB_DIR}/WebView2LoaderStatic.lib>"
        $<$<PLATFORM_ID:Windows>:dwmapi>
        PlayerWebData
    )

    juce_add_plugin(CEHostVST3
        PRODUCT_NAME "${CE_HOST_PRODUCT_NAME}"
        COMPANY_NAME "${CE_HOST_COMPANY_NAME}"
        PLUGIN_MANUFACTURER_CODE "${CE_HOST_MFR_CODE}"
        PLUGIN_CODE "${CE_HOST_PLUGIN_CODE}"
        VERSION "${CE_HOST_PRODUCT_VERSION}"
        FORMATS VST3
        IS_SYNTH TRUE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        VST3_CATEGORIES Instrument
        COPY_PLUGIN_AFTER_BUILD FALSE
    )

    target_sources(CEHostVST3 PRIVATE
        "${CE_ROOT}/src/InstrumentHost/HostPluginProcessor.cpp"
        "${CE_ROOT}/src/WebViewProfileFolders.cpp"
        ${CE_HOST_COMMON_SOURCES}
        ${CE_HOST_PANEL_SOURCES}
    )

    target_compile_definitions(CEHostVST3 PRIVATE
        JUCE_WEB_BROWSER=1
        JUCE_USE_WIN_WEBVIEW2=1
        JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1
        JUCE_PLUGINHOST_VST3=1
        JUCE_VST3_CAN_REPLACE_VST2=0
        CEDITOR_DEV_MODE=$<IF:$<BOOL:${CEDITOR_DEV_MODE}>,1,0>
    )

    target_include_directories(CEHostVST3 PRIVATE
        "${WEBVIEW2_INCLUDE}"
        "${CE_ROOT}/src"
        "${CMAKE_BINARY_DIR}/PlayerWebData"
    )

    target_link_libraries(CEHostVST3 PRIVATE ce_sqlite juce::juce_midi_ci
        $<$<PLATFORM_ID:Windows>:winmm>   # CTRL49 WinMM transport, see the test target's note
        juce::juce_core
        # The licence check (Licensing/*.cpp in the shared host sources above) uses RSAKey and
        # SHA256. Missed when juce_cryptography was linked into the other four targets that
        # compile those sources, and invisible from Linux: both host targets are Windows-only,
        # so the first linker to see them was the owner's. LNK2019 on RSAKey was the symptom.
        juce::juce_cryptography
        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_dsp           # the auditioner's FFT: SonicProbe's spectral centroid
        juce::juce_data_structures
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_gui_extra
        "${WEBVIEW2_LIB_DIR}/WebView2LoaderStatic.lib"
        $<$<PLATFORM_ID:Windows>:dwmapi>
        PlayerWebData
    )
endif()

# ----------------------------------------------------------------------------------- the tests
# Always configured, on every platform. These are plain executables over juce_core and the CE
# sources; none of them touches WebView2, BinaryData or juceaide.
#
# WHAT A juce_core TEST NEEDS OFF. On Linux juce_core pulls <curl/curl.h> and the browser module
# wants webkit2gtk; a console test wants neither, and requiring the dev packages for them would put
# a system dependency in front of `ctest` for no reason. juce_audio_devices does genuinely need
# ALSA headers (libasound2-dev), and only CEditorDeviceProfileTests links it.
#
# Applied to every test target through a helper rather than repeated per target, so a test added
# next year does not rediscover this one platform at a time.
function(ce_configure_test target)
    target_compile_features(${target} PRIVATE cxx_std_23)
    target_compile_definitions(${target} PRIVATE
        JUCE_USE_CURL=0
        JUCE_WEB_BROWSER=0
        JUCE_STANDALONE_APPLICATION=1
    )
    # A PerformanceEngine is half a megabyte of preallocated arrays (516 KB; an InstrumentRackHost,
    # which holds one, 549 KB), and the tests build them as locals, two to a function in places.
    # Linux gives a main thread 8 MB and they passed there; MSVC links 1 MB, and PerformanceEngine
    # and RackHost died of 0xC00000FD at the first such function. Same stack on both.
    if(MSVC)
        target_link_options(${target} PRIVATE /STACK:8388608)
    endif()
endfunction()


add_executable(CEditorDeviceProfileTests
    "${CE_ROOT}/src/DeviceProfile/DeviceProfileEngine.cpp"
    "${CE_ROOT}/src/DeviceProfile/DeviceProfileService.cpp"
    "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceMidiIO.cpp"
    "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceLoopback.cpp"
    "${CE_ROOT}/src/DeviceProfile/SimulatedDevice.cpp"
    "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceMessages.cpp"
    "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceRequests.cpp"
    "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceJobs.cpp"
    "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceMidiCi.cpp"
    "${CE_ROOT}/src/DeviceProfile/DeviceProfileServiceVars.cpp"
    "${CE_ROOT}/src/DeviceProfile/MidiCiSession.cpp"
    "${CE_ROOT}/src/Osc/OscService.cpp"
    "${CE_ROOT}/tests/DeviceProfileEngineTests.cpp"
)

target_compile_definitions(CEditorDeviceProfileTests PRIVATE
    CEDITOR_SOURCE_ROOT="${CMAKE_SOURCE_DIR}"
)

target_include_directories(CEditorDeviceProfileTests PRIVATE
    "${CE_ROOT}/src"
)

target_link_libraries(CEditorDeviceProfileTests PRIVATE
    juce::juce_core
    juce::juce_audio_basics
    juce::juce_audio_devices
    juce::juce_midi_ci
)

add_test(NAME DeviceProfileEngine COMMAND CEditorDeviceProfileTests)
ce_configure_test(CEditorDeviceProfileTests)

# --- Export pipeline: compile-per-panel identity (Phase D1) ---
add_executable(CEditorExportIdentityTests
    "${CE_ROOT}/tests/PanelExportIdentityTests.cpp"
)

target_include_directories(CEditorExportIdentityTests PRIVATE
    "${CE_ROOT}/src"
)

target_link_libraries(CEditorExportIdentityTests PRIVATE
    juce::juce_core
)

add_test(NAME PanelExportIdentity COMMAND CEditorExportIdentityTests)
ce_configure_test(CEditorExportIdentityTests)

# --- Export pipeline: compiler-free identity (the template player) ---
#
# The one that decides whether a prebuilt binary can carry a per-panel identity. It links
# juce_audio_processors rather than juce_core alone, because the assertion that matters is against
# JUCE's OWN VST3ClientExtensions::convertJucePluginId -- comparing our runtime derivation to a
# reimplementation of it here would prove only that two copies of our arithmetic agree.
add_executable(CEditorIdentitySidecarTests
    "${CE_ROOT}/tests/PanelIdentitySidecarTests.cpp"
)

target_compile_features(CEditorIdentitySidecarTests PRIVATE cxx_std_23)

target_include_directories(CEditorIdentitySidecarTests PRIVATE
    "${CE_ROOT}/src"
)

target_link_libraries(CEditorIdentitySidecarTests PRIVATE
    juce::juce_audio_processors
)

add_test(NAME PanelIdentitySidecar COMMAND CEditorIdentitySidecarTests)
ce_configure_test(CEditorIdentitySidecarTests)

# --- Window-closed script runtime (M2): C++ panel value model (full mirror) ---
# Pure juce_core; verifies PanelValueModel.h resolves get/set paths identically to the WebView JS
# runtime. Build + run: cmake --build build/native --target CEditorPanelValueTests && run the exe.
add_executable(CEditorPanelValueTests
    "${CE_ROOT}/tests/PanelValueModelTests.cpp"
)

target_compile_features(CEditorPanelValueTests PRIVATE cxx_std_23)

target_include_directories(CEditorPanelValueTests PRIVATE
    "${CE_ROOT}/src"
)

target_link_libraries(CEditorPanelValueTests PRIVATE
    juce::juce_core
)

add_test(NAME PanelValueModel COMMAND CEditorPanelValueTests)
ce_configure_test(CEditorPanelValueTests)

add_executable(CEditorHostMidiInputTests "${CE_ROOT}/tests/HostMidiInputQueueTests.cpp")
target_include_directories(CEditorHostMidiInputTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorHostMidiInputTests PRIVATE juce::juce_core)
add_test(NAME HostMidiInputQueue COMMAND CEditorHostMidiInputTests)
ce_configure_test(CEditorHostMidiInputTests)

# The output direction: what the panel sends, drained in processBlock without a lock or an
# allocation. Reached otherwise only through PluginProcessor.h, which needs WebView2.
add_executable(CEditorScriptMidiOutTests "${CE_ROOT}/tests/ScriptMidiOutQueueTests.cpp")
target_include_directories(CEditorScriptMidiOutTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorScriptMidiOutTests PRIVATE juce::juce_core juce::juce_audio_basics ce_choc)
add_test(NAME ScriptMidiOutQueue COMMAND CEditorScriptMidiOutTests)
ce_configure_test(CEditorScriptMidiOutTests)

# The exported plugin's automation list. Also the only thing that COMPILES PanelParameters.h — it is
# reachable otherwise only through PluginProcessor.h, which needs WebView2 and cannot build off
# Windows, so a typo in it would surface nowhere but a Windows plugin build.
add_executable(CEditorPanelParametersTests
    "${CE_ROOT}/tests/PanelParametersTests.cpp"
)

target_include_directories(CEditorPanelParametersTests PRIVATE
    "${CE_ROOT}/src"
)

# juce_audio_processors, because that is what PanelParameters.h includes — AudioProcessorValueTreeState
# lives there and buildParameterLayout returns one. It drags in graphics and gui_basics; a console
# test never opens a window, but the symbols have to resolve.
target_link_libraries(CEditorPanelParametersTests PRIVATE
    juce::juce_core
    juce::juce_audio_processors
)

add_test(NAME PanelParameters COMMAND CEditorPanelParametersTests)
ce_configure_test(CEditorPanelParametersTests)

# --- Total Recall S2: when a restored patch may be pushed at the hardware ---
# All ordering and timing, which is the class of rule that is easy to get subtly wrong and
# impossible to test through PluginProcessor.h — that file needs WebView2 and does not build off
# Windows. RestorePolicy.h is a pure function of the situation for exactly that reason, so every
# ordering the plan warns about is driven here on any machine. juce_core only.
add_executable(CEditorRestorePolicyTests
    "${CE_ROOT}/tests/RestorePolicyTests.cpp"
)

target_include_directories(CEditorRestorePolicyTests PRIVATE
    "${CE_ROOT}/src"
)

target_link_libraries(CEditorRestorePolicyTests PRIVATE
    juce::juce_core
)

add_test(NAME RestorePolicy COMMAND CEditorRestorePolicyTests)
ce_configure_test(CEditorRestorePolicyTests)

# --- Total Recall S4: the exported plugin's program list ---
# Same reasoning as RestorePolicy above — the rules are a pure function of the baked document so
# they can be driven off Windows, and the failures they guard (a host caching getNumPrograms, asking
# for names it was never promised, refusing a plugin that claims zero programs) show up in no build.
add_executable(CEditorProgramBankTests
    "${CE_ROOT}/tests/ProgramBankTests.cpp"
)

target_include_directories(CEditorProgramBankTests PRIVATE
    "${CE_ROOT}/src"
)

target_link_libraries(CEditorProgramBankTests PRIVATE
    juce::juce_core
)

add_test(NAME ProgramBank COMMAND CEditorProgramBankTests)
ce_configure_test(CEditorProgramBankTests)

# --- Update check: is there a newer CEditor than this one? ---
# The feature is one HTTP GET and a version comparison. The GET needs Windows and a network; the
# comparison is the half that can be wrong in a way nobody notices — a build that quietly believes
# it is up to date — so it is a pure function with its own test.
add_executable(CEditorUpdateCheckTests
    "${CE_ROOT}/tests/UpdateCheckTests.cpp"
)

target_include_directories(CEditorUpdateCheckTests PRIVATE
    "${CE_ROOT}/src"
)

target_link_libraries(CEditorUpdateCheckTests PRIVATE
    juce::juce_core
)

add_test(NAME UpdateCheck COMMAND CEditorUpdateCheckTests)
ce_configure_test(CEditorUpdateCheckTests)

# --- Asking the page before quitting ---
# Closing the window used to quit at once, unsaved work and all. QuitGate.h asks the page and waits
# for its answer — but never forever, or a hung page would make the window impossible to close.
# Both halves of that are logic over two injected functions, so they are tested here.
add_executable(CEditorQuitGateTests
    "${CE_ROOT}/tests/QuitGateTests.cpp"
)

target_include_directories(CEditorQuitGateTests PRIVATE
    "${CE_ROOT}/src"
)

target_link_libraries(CEditorQuitGateTests PRIVATE
    juce::juce_core
)

add_test(NAME QuitGate COMMAND CEditorQuitGateTests)
ce_configure_test(CEditorQuitGateTests)

# --- An exported plug-in's unused keys, handed to the DAW ---
# The key message is a pure function of the key and runs anywhere; posting it is the Windows half,
# driven there with real windows in the shape a DAW gives a plug-in (HostKeyForwarding.h). It is
# reached otherwise only through PlayerHost.cpp, which needs a webview.
add_executable(CEditorHostKeyForwardingTests "${CE_ROOT}/tests/HostKeyForwardingTests.cpp")
target_include_directories(CEditorHostKeyForwardingTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorHostKeyForwardingTests PRIVATE juce::juce_core)
if(WIN32)
    target_link_libraries(CEditorHostKeyForwardingTests PRIVATE user32)
endif()
add_test(NAME HostKeyForwarding COMMAND CEditorHostKeyForwardingTests)
ce_configure_test(CEditorHostKeyForwardingTests)

# The WebView2 profile folders a player or host webview gets, and the sweep of the ones processes
# that have gone left in temp (WebViewProfileFolders.h). Plain juce_core: the folders are files and
# the sweep never makes a webview, so it runs anywhere.
add_executable(CEditorWebViewProfileFolderTests
    "${CE_ROOT}/tests/WebViewProfileFolderTests.cpp"
    "${CE_ROOT}/src/WebViewProfileFolders.cpp"
)
target_include_directories(CEditorWebViewProfileFolderTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorWebViewProfileFolderTests PRIVATE juce::juce_core)
add_test(NAME WebViewProfileFolders COMMAND CEditorWebViewProfileFolderTests)
ce_configure_test(CEditorWebViewProfileFolderTests)

add_executable(CEditorNativeFileAccessTests "${CE_ROOT}/tests/NativeFileAccessTests.cpp")
target_include_directories(CEditorNativeFileAccessTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorNativeFileAccessTests PRIVATE juce::juce_core)
add_test(NAME NativeFileAccess COMMAND CEditorNativeFileAccessTests)
ce_configure_test(CEditorNativeFileAccessTests)

# ce.file's native side (ScriptFiles.h): a file only after a dialog, ids that cannot be made up,
# only the listed types, writing only where the person agreed. The dialog is a function in the test,
# so it is plain juce_core and needs no window.
add_executable(CEditorScriptFilesTests "${CE_ROOT}/tests/ScriptFilesTests.cpp")
target_include_directories(CEditorScriptFilesTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorScriptFilesTests PRIVATE juce::juce_core)
add_test(NAME ScriptFiles COMMAND CEditorScriptFilesTests)
ce_configure_test(CEditorScriptFilesTests)

# The MIDI a device sends, decoded for the plug-in's window-shut scripts (Scripting/MidiInDecoder.h),
# against the table the panel view's midiInDecoder.js is held to as well.
add_executable(CEditorMidiInDecoderTests "${CE_ROOT}/tests/MidiInDecoderTests.cpp")
target_include_directories(CEditorMidiInDecoderTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorMidiInDecoderTests PRIVATE juce::juce_core)
add_test(NAME MidiInDecoder COMMAND CEditorMidiInDecoderTests "${CE_ROOT}/tests/fixtures/midiInCases.json")
ce_configure_test(CEditorMidiInDecoderTests)

# ce.osc's reading and writing of OSC (Osc/OscCodec.h), against the packets in the OSC 1.0
# specification and the types Max, Pure Data and DAWs send, and its transport (Osc/OscService.cpp)
# over this computer's own loopback.
add_executable(CEditorOscTests "${CE_ROOT}/tests/OscTests.cpp" "${CE_ROOT}/src/Osc/OscService.cpp")
target_include_directories(CEditorOscTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorOscTests PRIVATE juce::juce_core juce::juce_events)
add_test(NAME Osc COMMAND CEditorOscTests)
ce_configure_test(CEditorOscTests)

# --- CTRL49 control surface (Phase 1): vendor SysEx protocol library ---
# Pure std, no I/O; golden bytes from the external CTRL49 reverse-engineering handoff.
# Design record: docs/design/screen-builder-design.md.
add_executable(CEditorCtrl49ProtocolTests
    "${CE_ROOT}/src/ControlSurface/Ctrl49Protocol.cpp"
    "${CE_ROOT}/tests/Ctrl49ProtocolTests.cpp"
)

target_compile_features(CEditorCtrl49ProtocolTests PRIVATE cxx_std_23)

target_include_directories(CEditorCtrl49ProtocolTests PRIVATE
    "${CE_ROOT}/src"
)

add_test(NAME Ctrl49Protocol COMMAND CEditorCtrl49ProtocolTests)
ce_configure_test(CEditorCtrl49ProtocolTests)

# CTRL49 reducer + session-sequence tests. The reducer cases are the PowerShell unified
# demo's C# self-test ported one-for-one. Still hardware-free (no WinMM / KSPROPERTY).
add_executable(CEditorCtrl49ReducerTests
    "${CE_ROOT}/src/ControlSurface/Ctrl49Protocol.cpp"
    "${CE_ROOT}/src/ControlSurface/Ctrl49Reducer.cpp"
    "${CE_ROOT}/src/ControlSurface/Ctrl49Session.cpp"
    "${CE_ROOT}/tests/Ctrl49ReducerTests.cpp"
)

target_compile_features(CEditorCtrl49ReducerTests PRIVATE cxx_std_23)

target_include_directories(CEditorCtrl49ReducerTests PRIVATE
    "${CE_ROOT}/src"
)

add_test(NAME Ctrl49Reducer COMMAND CEditorCtrl49ReducerTests)
ce_configure_test(CEditorCtrl49ReducerTests)

# CTRL49 screen lab payloads (Ctrl49ScreenLab.h) and its preset loader (Ctrl49ScreenLabPreset.h):
# what the lab tool sends its pages, and how it loads a design, checked where no keyboard is
# needed. Header-only, pure std.
add_executable(CEditorCtrl49ScreenLabTests
    "${CE_ROOT}/tests/Ctrl49ScreenLabTests.cpp"
)

target_compile_features(CEditorCtrl49ScreenLabTests PRIVATE cxx_std_23)

target_include_directories(CEditorCtrl49ScreenLabTests PRIVATE
    "${CE_ROOT}/src"
)

# The preset loader's test reads every committed design in the screen lab.
target_compile_definitions(CEditorCtrl49ScreenLabTests PRIVATE
    CTRL49_LAB_DIR="${CMAKE_SOURCE_DIR}/tools/ctrl49/screen-lab"
)

add_test(NAME Ctrl49ScreenLab COMMAND CEditorCtrl49ScreenLabTests)
ce_configure_test(CEditorCtrl49ScreenLabTests)

# CTRL49 panel scan (Ctrl49PanelScan.h): a plug-in's sections, each control's place on its GUI,
# overlays and keyboard pages, checked where no plug-in and no window are needed. Pure std; the
# Windows tool itself runs its own self-test over a test plug-in (`Ctrl49PanelScan selftest`).
add_executable(CEditorCtrl49PanelScanTests
    "${CE_ROOT}/tests/Ctrl49PanelScanTests.cpp"
)

target_include_directories(CEditorCtrl49PanelScanTests PRIVATE
    "${CE_ROOT}/src"
)

add_test(NAME Ctrl49PanelScan COMMAND CEditorCtrl49PanelScanTests)
ce_configure_test(CEditorCtrl49PanelScanTests)

# CTRL49 stage pages (Ctrl49StagePages.h): the SOUNDCHECK and LAYERS payloads, byte for byte the
# ones ctrl49Payloads.js builds for the app's screen card. Pure std.
add_executable(CEditorCtrl49StagePagesTests
    "${CE_ROOT}/src/ControlSurface/Ctrl49StagePages.cpp"
    "${CE_ROOT}/tests/Ctrl49StagePagesTests.cpp"
)
target_include_directories(CEditorCtrl49StagePagesTests PRIVATE "${CE_ROOT}/src")
add_test(NAME Ctrl49StagePages COMMAND CEditorCtrl49StagePagesTests)
ce_configure_test(CEditorCtrl49StagePagesTests)

# CTRL49 rack surface display payloads + the reducer's normalized control events (Stage 3).
# Pure std like the protocol tests; the payload shapes follow contracts proven on hardware.
add_executable(CEditorCtrl49RackDisplayTests
    "${CE_ROOT}/src/ControlSurface/Ctrl49Protocol.cpp"
    "${CE_ROOT}/src/ControlSurface/Ctrl49Reducer.cpp"
    "${CE_ROOT}/src/ControlSurface/Ctrl49RackDisplay.cpp"
    "${CE_ROOT}/src/ControlSurface/Ctrl49PerformanceDisplay.cpp"
    "${CE_ROOT}/src/ControlSurface/Ctrl49Session.cpp"
    # The library browser's surface half rides with the other display builders: same tier
    # (pure std, no JUCE), same reason (the windowing arithmetic must be provable anywhere).
    "${CE_ROOT}/src/ControlSurface/SurfaceBrowse.cpp"
    "${CE_ROOT}/tests/Ctrl49RackDisplayTests.cpp"
)
target_compile_features(CEditorCtrl49RackDisplayTests PRIVATE cxx_std_23)
target_include_directories(CEditorCtrl49RackDisplayTests PRIVATE "${CE_ROOT}/src")
add_test(NAME Ctrl49RackDisplay COMMAND CEditorCtrl49RackDisplayTests)
ce_configure_test(CEditorCtrl49RackDisplayTests)

# CTRL49 preset selection primitive: Bank Select + Program Change bytes + browser index math.
add_executable(CEditorCtrl49PresetTests
    "${CE_ROOT}/src/ControlSurface/Ctrl49Protocol.cpp"
    "${CE_ROOT}/tests/Ctrl49PresetTests.cpp"
)
target_compile_features(CEditorCtrl49PresetTests PRIVATE cxx_std_23)
target_include_directories(CEditorCtrl49PresetTests PRIVATE "${CE_ROOT}/src")
add_test(NAME Ctrl49Preset COMMAND CEditorCtrl49PresetTests)
ce_configure_test(CEditorCtrl49PresetTests)

# CTRL49 Phase-4 seam: device-profile intent compiler turns an encoder value into the
# exact synth bytes. Loads the shipped GAIA SH-01 profile; no hardware.
add_executable(CEditorCtrl49SynthCompileTests
    "${CE_ROOT}/src/DeviceProfile/DeviceProfileEngine.cpp"
    "${CE_ROOT}/tests/Ctrl49SynthCompileTests.cpp"
)
target_compile_features(CEditorCtrl49SynthCompileTests PRIVATE cxx_std_23)
target_compile_definitions(CEditorCtrl49SynthCompileTests PRIVATE
    CEDITOR_SOURCE_ROOT="${CMAKE_SOURCE_DIR}"
)
target_include_directories(CEditorCtrl49SynthCompileTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorCtrl49SynthCompileTests PRIVATE juce::juce_core)
add_test(NAME Ctrl49SynthCompile COMMAND CEditorCtrl49SynthCompileTests)
ce_configure_test(CEditorCtrl49SynthCompileTests)

# CTRL49 Phase-5 assignment model: loads the shipped GAIA assignment and verifies every
# bound parameter on every page compiles through the named profile. No hardware.
add_executable(CEditorCtrl49AssignmentTests
    "${CE_ROOT}/src/ControlSurface/Ctrl49Assignment.cpp"
    "${CE_ROOT}/src/DeviceProfile/DeviceProfileEngine.cpp"
    "${CE_ROOT}/tests/Ctrl49AssignmentTests.cpp"
)
target_compile_features(CEditorCtrl49AssignmentTests PRIVATE cxx_std_23)
target_compile_definitions(CEditorCtrl49AssignmentTests PRIVATE
    CEDITOR_SOURCE_ROOT="${CMAKE_SOURCE_DIR}"
)
target_include_directories(CEditorCtrl49AssignmentTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorCtrl49AssignmentTests PRIVATE juce::juce_core)
add_test(NAME Ctrl49Assignment COMMAND CEditorCtrl49AssignmentTests)
ce_configure_test(CEditorCtrl49AssignmentTests)

# CTRL49 Phase-7 multi-synth: one assignment, pages targeting different synths; each page's
# params compile through its own profile to the right per-device bytes. No hardware.
add_executable(CEditorCtrl49MultiSynthTests
    "${CE_ROOT}/src/ControlSurface/Ctrl49Assignment.cpp"
    "${CE_ROOT}/src/DeviceProfile/DeviceProfileEngine.cpp"
    "${CE_ROOT}/tests/Ctrl49MultiSynthTests.cpp"
)
target_compile_features(CEditorCtrl49MultiSynthTests PRIVATE cxx_std_23)
target_compile_definitions(CEditorCtrl49MultiSynthTests PRIVATE
    CEDITOR_SOURCE_ROOT="${CMAKE_SOURCE_DIR}"
)
target_include_directories(CEditorCtrl49MultiSynthTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorCtrl49MultiSynthTests PRIVATE juce::juce_core)
add_test(NAME Ctrl49MultiSynth COMMAND CEditorCtrl49MultiSynthTests)
ce_configure_test(CEditorCtrl49MultiSynthTests)

# CTRL49 preset bank: loads the sample bank, verifies patch -> Bank Select + Program Change
# bytes across banks. No hardware.
add_executable(CEditorCtrl49PresetBankTests
    "${CE_ROOT}/src/ControlSurface/Ctrl49Protocol.cpp"
    "${CE_ROOT}/src/ControlSurface/Ctrl49PresetBank.cpp"
    "${CE_ROOT}/tests/Ctrl49PresetBankTests.cpp"
)
target_compile_features(CEditorCtrl49PresetBankTests PRIVATE cxx_std_23)
target_compile_definitions(CEditorCtrl49PresetBankTests PRIVATE
    CEDITOR_SOURCE_ROOT="${CMAKE_SOURCE_DIR}"
)
target_include_directories(CEditorCtrl49PresetBankTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorCtrl49PresetBankTests PRIVATE juce::juce_core)
add_test(NAME Ctrl49PresetBank COMMAND CEditorCtrl49PresetBankTests)
ce_configure_test(CEditorCtrl49PresetBankTests)

# CTRL49 bare bridge demonstrator (Phase 2 end state). Windows-only transports; the
# executable itself compiles everywhere (guarded), but the WinMM/KSPROPERTY backends are
# only added on Windows. Not a test — build and run against real hardware.
if(WIN32)
    # CTRL49 rack demo (Stage 3): the keyboard drives the instrument host's control pages —
    # real VST3 instruments through the Stage 2 parameter model, sharing the generated
    # standalone's per-user session by default. The one hardware demo that hosts plug-ins,
    # hence the JUCE hosting defines and the modal-loop permission (its console main loop
    # pumps the message thread itself).
    add_executable(Ctrl49RackDemo
        "${CE_ROOT}/src/ControlSurface/Ctrl49Protocol.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Reducer.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49RackDisplay.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49PerformanceDisplay.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49StagePages.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Session.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49SurfaceBroker.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49WindowsEndpoints.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49LinuxEndpoints.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49MacEndpoints.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49WinMmOutput.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49PrivateInput.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49RackDemo.cpp"
        "${CE_ROOT}/src/InstrumentHost/PluginCatalog.cpp"
        "${CE_ROOT}/src/InstrumentHost/PluginScannerCoordinator.cpp"
        "${CE_ROOT}/src/Performance/PatternModel.cpp"
        "${CE_ROOT}/src/Performance/PatternCompiler.cpp"
        "${CE_ROOT}/src/Performance/PerformanceEngine.cpp"
        "${CE_ROOT}/src/InstrumentHost/RackModel.cpp"
        "${CE_ROOT}/src/InstrumentHost/InstrumentRackHost.cpp"
        "${CE_ROOT}/src/InstrumentHost/IsolatedPluginProxy.cpp"
        "${CE_ROOT}/src/InstrumentHost/PluginWorkerSharedMemory.cpp"
        "${CE_ROOT}/src/Performance/MidiInsertRack.cpp"
        "${CE_ROOT}/src/Performance/PracticeScore.cpp"
        "${CE_ROOT}/src/Performance/PracticeSession.cpp"
        "${CE_ROOT}/src/Osc/OscService.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileEngine.cpp"
        "${CE_ROOT}/src/InstrumentHost/InstrumentHostService.cpp"
        "${CE_ROOT}/src/InstrumentHost/SonicProbe.cpp"
        "${CE_ROOT}/src/InstrumentHost/SonicAnalysisJob.cpp"
        "${CE_ROOT}/src/InstrumentHost/SonicAnalysisWorker.cpp"
        "${CE_ROOT}/src/InstrumentHost/SnapshotStore.cpp"
        "${CE_ROOT}/src/ControlSurface/SurfaceBrowse.cpp"
        "${CE_ROOT}/src/InstrumentHost/EditorSnapshot.cpp"
        "${CE_ROOT}/src/InstrumentHost/PlatformMatrix.cpp"
        "${CE_ROOT}/src/InstrumentHost/SupportBundle.cpp"
        "${CE_ROOT}/src/Licensing/Licence.cpp"
        "${CE_ROOT}/src/Licensing/Entitlements.cpp"
        "${CE_ROOT}/src/Licensing/LicenceStore.cpp"
        "${CE_ROOT}/src/ControlSurface/SurfaceProfile.cpp"
        "${CE_ROOT}/src/InstrumentHost/ParameterModel.cpp"
        "${CE_ROOT}/src/InstrumentHost/Library.cpp"
        "${CE_ROOT}/src/InstrumentHost/LibraryStore.cpp"
    )
    target_compile_features(Ctrl49RackDemo PRIVATE cxx_std_23)
    target_compile_definitions(Ctrl49RackDemo PRIVATE
        JUCE_PLUGINHOST_VST3=1
        JUCE_MODAL_LOOPS_PERMITTED=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_STANDALONE_APPLICATION=1
    )
    target_include_directories(Ctrl49RackDemo PRIVATE "${CE_ROOT}/src")
    target_link_libraries(Ctrl49RackDemo PRIVATE ce_sqlite juce::juce_cryptography winmm juce::juce_audio_utils
                                            juce::juce_dsp)

    add_executable(Ctrl49BridgeDemo
        "${CE_ROOT}/src/ControlSurface/Ctrl49Protocol.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Reducer.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Session.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49WinMmOutput.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49PrivateInput.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49BridgeDemo.cpp"
    )
    target_compile_features(Ctrl49BridgeDemo PRIVATE cxx_std_23)
    target_include_directories(Ctrl49BridgeDemo PRIVATE "${CE_ROOT}/src")
    target_link_libraries(Ctrl49BridgeDemo PRIVATE winmm)

    # CTRL49 filmstrip-knob beauty test (Phase 3): uploads a knob filmstrip + Lua page and
    # maps encoder 1 to the knob value on real hardware.
    add_executable(Ctrl49KnobTest
        "${CE_ROOT}/src/ControlSurface/Ctrl49Protocol.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Reducer.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Session.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49WinMmOutput.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49PrivateInput.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49KnobTest.cpp"
    )
    target_compile_features(Ctrl49KnobTest PRIVATE cxx_std_23)
    target_include_directories(Ctrl49KnobTest PRIVATE "${CE_ROOT}/src")
    target_link_libraries(Ctrl49KnobTest PRIVATE winmm)

    # CTRL49 settings probe: pings the keyboard and reads its device settings (04/02), with no
    # display session, then prints each change a player makes. Writes (04/01) only the settings
    # named with --set, through buildSetSetting and the refuse list.
    add_executable(Ctrl49SettingsProbe
        "${CE_ROOT}/src/ControlSurface/Ctrl49Protocol.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49WinMmOutput.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49PrivateInput.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49SettingsProbe.cpp"
    )
    target_compile_features(Ctrl49SettingsProbe PRIVATE cxx_std_23)
    target_include_directories(Ctrl49SettingsProbe PRIVATE "${CE_ROOT}/src")
    target_link_libraries(Ctrl49SettingsProbe PRIVATE winmm)

    # CTRL49 screen lab (tools/ctrl49/screen-lab): a showcase of baked-PNG pages, and a stress
    # page that raises the drawing load until the screen stutters, to measure its limits.
    add_executable(Ctrl49ScreenLab
        "${CE_ROOT}/src/ControlSurface/Ctrl49Protocol.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Reducer.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Session.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49WinMmOutput.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49PrivateInput.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49ScreenLab.cpp"
    )
    target_compile_features(Ctrl49ScreenLab PRIVATE cxx_std_23)
    target_include_directories(Ctrl49ScreenLab PRIVATE "${CE_ROOT}/src")
    target_link_libraries(Ctrl49ScreenLab PRIVATE winmm)

    # CTRL49 panel scan (docs/design/ctrl49-panel-scan.md): finds a VST3's sections and controls on
    # its own GUI and draws the keyboard pages they would make. It talks to the plug-in through the
    # VST3 SDK's interfaces, header-only (no SDK sources, only the interface IDs as constants),
    # because it needs the editor view and the edit controller that JUCE's hosting keeps private.
    # It is a lab tool and a process of its own, like the screen lab, not a shipping entry point;
    # it never touches the keyboard. Its test plug-in is built beside it, for `selftest`.
    set(CE_VST3_SDK "${CMAKE_SOURCE_DIR}/JUCE/include/JUCE-8.0.7/modules/juce_audio_processors/format_types/VST3_SDK")
    add_executable(Ctrl49PanelScan
        "${CE_ROOT}/src/ControlSurface/Ctrl49PanelScan.cpp"
    )
    target_compile_features(Ctrl49PanelScan PRIVATE cxx_std_23)
    target_include_directories(Ctrl49PanelScan PRIVATE "${CE_ROOT}/src")
    target_include_directories(Ctrl49PanelScan SYSTEM PRIVATE "${CE_VST3_SDK}")
    target_link_libraries(Ctrl49PanelScan PRIVATE ole32 gdi32 user32)

    add_library(Ctrl49PanelScanFixture MODULE
        "${CE_ROOT}/src/ControlSurface/Ctrl49PanelScanFixture.cpp"
    )
    target_compile_features(Ctrl49PanelScanFixture PRIVATE cxx_std_23)
    target_include_directories(Ctrl49PanelScanFixture PRIVATE "${CE_ROOT}/src")
    target_include_directories(Ctrl49PanelScanFixture SYSTEM PRIVATE "${CE_VST3_SDK}")
    target_link_libraries(Ctrl49PanelScanFixture PRIVATE gdi32 user32)
    # A single-file .vst3 beside the tool, where `selftest` looks for it: neither target sets an
    # output directory, so both land in the build tree's <config> folder.
    set_target_properties(Ctrl49PanelScanFixture PROPERTIES
        PREFIX ""
        SUFFIX ".vst3"
    )
    add_dependencies(Ctrl49PanelScan Ctrl49PanelScanFixture)

    # CTRL49 -> real synth first light (Phase 4): encoder 1 drives a device-profile
    # parameter (GAIA cutoff) via the DeviceProfile intent compiler. Links juce_core.
    add_executable(Ctrl49SynthTest
        "${CE_ROOT}/src/ControlSurface/Ctrl49Protocol.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Reducer.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Session.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49WinMmOutput.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49PrivateInput.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49SynthTest.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileEngine.cpp"
    )
    target_compile_features(Ctrl49SynthTest PRIVATE cxx_std_23)
    target_include_directories(Ctrl49SynthTest PRIVATE "${CE_ROOT}/src")
    target_link_libraries(Ctrl49SynthTest PRIVATE winmm juce::juce_core)

    # CTRL49 multi-knob page -> real synth (Phase 5): 8 encoders drive 8 assigned params
    # across assignment pages, via the assignment model + DeviceProfile compiler.
    add_executable(Ctrl49MultiTest
        "${CE_ROOT}/src/ControlSurface/Ctrl49Protocol.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Reducer.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Session.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49WinMmOutput.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49PrivateInput.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Assignment.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49MultiTest.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileEngine.cpp"
    )
    target_compile_features(Ctrl49MultiTest PRIVATE cxx_std_23)
    target_include_directories(Ctrl49MultiTest PRIVATE "${CE_ROOT}/src")
    target_link_libraries(Ctrl49MultiTest PRIVATE winmm juce::juce_core)

    # CTRL49 Bridge — the self-contained product exe: knobs mode (default) + --presets, all
    # assets (Lua pages, filmstrip, default assignment/bank, GAIA profile) embedded at build
    # time by tools/ctrl49/embed_assets.cmake. No files needed beside the exe.
    # (moved: the embed block now lives before the app targets, which also consume it)
    add_executable(Ctrl49Bridge
        "${CE_ROOT}/src/ControlSurface/Ctrl49Protocol.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Reducer.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Session.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49WinMmOutput.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49PrivateInput.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Assignment.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49PresetBank.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Bridge.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileEngine.cpp"
        "${CTRL49_EMBED_OUT}"
    )
    target_compile_features(Ctrl49Bridge PRIVATE cxx_std_23)
    target_include_directories(Ctrl49Bridge PRIVATE "${CE_ROOT}/src")
    target_link_libraries(Ctrl49Bridge PRIVATE winmm juce::juce_core)
    add_test(NAME Ctrl49BridgeSelfTest COMMAND Ctrl49Bridge --selftest)

    # CTRL49 preset browser (Phase 7): patch-list page + data-dial navigation + load on press.
    add_executable(Ctrl49PresetTest
        "${CE_ROOT}/src/ControlSurface/Ctrl49Protocol.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Session.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49WinMmOutput.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49PrivateInput.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49PresetBank.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49PresetTest.cpp"
    )
    target_compile_features(Ctrl49PresetTest PRIVATE cxx_std_23)
    target_include_directories(Ctrl49PresetTest PRIVATE "${CE_ROOT}/src")
    target_link_libraries(Ctrl49PresetTest PRIVATE winmm juce::juce_core)
endif()

# --- Hostage: VST3 catalogue + isolated scanner ------------------------------------------------
# The reuse rulings and the reasoning behind this block are in
# docs/design/instrument-host-integration-audit.md. The catalogue and coordinator are
# juce_core-only ON PURPOSE: their tests drive a stub worker (ScannerStubMain.cpp) through
# every hostile behaviour — hang, crash, garbage, reported error — so the whole scan loop is
# provable on any machine with no real VST3 and no juce_audio_processors. Only the worker
# executable below ever loads a third-party module, and never in the editor's process.

add_executable(CEditorPluginCatalogTests
    "${CE_ROOT}/src/InstrumentHost/PluginCatalog.cpp"
    "${CE_ROOT}/tests/PluginCatalogTests.cpp"
)
target_compile_features(CEditorPluginCatalogTests PRIVATE cxx_std_23)
target_include_directories(CEditorPluginCatalogTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorPluginCatalogTests PRIVATE juce::juce_core)
add_test(NAME PluginCatalog COMMAND CEditorPluginCatalogTests)
ce_configure_test(CEditorPluginCatalogTests)

add_executable(CEditorSharedPropertiesTests
    "${CE_ROOT}/tests/SharedPropertiesFileTests.cpp"
)
target_compile_features(CEditorSharedPropertiesTests PRIVATE cxx_std_23)
target_include_directories(CEditorSharedPropertiesTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorSharedPropertiesTests PRIVATE juce::juce_data_structures)
add_test(NAME SharedProperties COMMAND CEditorSharedPropertiesTests)
ce_configure_test(CEditorSharedPropertiesTests)

add_executable(CEditorVendorPresetTests
    "${CE_ROOT}/src/InstrumentHost/PluginCatalog.cpp"
    "${CE_ROOT}/src/InstrumentHost/Library.cpp"
    "${CE_ROOT}/tests/VendorPresetTests.cpp"
)
target_compile_features(CEditorVendorPresetTests PRIVATE cxx_std_23)
target_include_directories(CEditorVendorPresetTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorVendorPresetTests PRIVATE juce::juce_core juce::juce_cryptography)
add_test(NAME VendorPresets COMMAND CEditorVendorPresetTests)
ce_configure_test(CEditorVendorPresetTests)

# The library's read/write contract (§18.6.5). Separate from the vendor tests above because it
# proves rules about FAILURE rather than about any format: a library that could not be read is
# never written over by the empty library that failing to read it produced, and a change is never
# lost to another CEditor process. Covers the JSON form and LibraryStore (SQLite): juce_core and
# ce_sqlite are the whole surface.
add_executable(CEditorLibraryPersistenceTests
    "${CE_ROOT}/src/InstrumentHost/Library.cpp"
    "${CE_ROOT}/src/InstrumentHost/LibraryStore.cpp"
    "${CE_ROOT}/tests/LibraryPersistenceTests.cpp"
)
target_compile_features(CEditorLibraryPersistenceTests PRIVATE cxx_std_23)
target_include_directories(CEditorLibraryPersistenceTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorLibraryPersistenceTests PRIVATE ce_sqlite juce::juce_core)
add_test(NAME LibraryPersistence COMMAND CEditorLibraryPersistenceTests)
ce_configure_test(CEditorLibraryPersistenceTests)

# What the library costs to keep at the size it is designed for (12,000 presets): import, open, a
# favourite click, an audition, a capture, searches, two instances. A measurement, not a test — no
# add_test, and EXCLUDE_FROM_ALL so neither CI nor a plain build pays for it. See the source's header.
add_executable(CEditorLibraryBench EXCLUDE_FROM_ALL
    "${CE_ROOT}/src/InstrumentHost/Library.cpp"
    "${CE_ROOT}/src/InstrumentHost/LibraryStore.cpp"
    "${CE_ROOT}/tests/LibraryBench.cpp"
)
target_include_directories(CEditorLibraryBench PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorLibraryBench PRIVATE ce_sqlite juce::juce_core)
ce_configure_test(CEditorLibraryBench)

# The licence document, its signature and the edition table (§19 "Trust", §20, §26.2, §27).
# juce_cryptography is the only module beyond juce_core: RSAKey and SHA256, the two primitives
# an offline signature check needs. No network, and nothing to link that could introduce one.
add_executable(CEditorLicensingTests
    "${CE_ROOT}/src/Licensing/Licence.cpp"
    "${CE_ROOT}/src/Licensing/Entitlements.cpp"
    "${CE_ROOT}/src/Licensing/LicenceStore.cpp"
    "${CE_ROOT}/tests/LicensingTests.cpp"
)
target_compile_features(CEditorLicensingTests PRIVATE cxx_std_23)
target_include_directories(CEditorLicensingTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorLicensingTests PRIVATE juce::juce_core juce::juce_cryptography)
add_test(NAME Licensing COMMAND CEditorLicensingTests)
ce_configure_test(CEditorLicensingTests)

# The vendor's side of the licence system: generate a key pair, sign a licence, sign the sunset
# unlock, verify what came out. A licensing system with no way to issue a licence is not one.
# Not installed and not shipped — this is an operator tool, built on demand.
add_executable(CEditorLicenceTool EXCLUDE_FROM_ALL
    "${CE_ROOT}/src/Licensing/Licence.cpp"
    "${CE_ROOT}/tools/LicenceToolMain.cpp"
)
target_compile_features(CEditorLicenceTool PRIVATE cxx_std_23)
target_include_directories(CEditorLicenceTool PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorLicenceTool PRIVATE juce::juce_core juce::juce_cryptography)
ce_configure_test(CEditorLicenceTool)

# The stub is deliberately JUCE-free (pure std): it stands in for the worker in tests, and a
# stub that could itself drag in module dependencies would defeat the point of having one.
add_executable(CEditorScannerStub
    "${CE_ROOT}/tests/ScannerStubMain.cpp"
)
target_compile_features(CEditorScannerStub PRIVATE cxx_std_23)

add_executable(CEditorPluginScannerCoordinatorTests
    "${CE_ROOT}/src/InstrumentHost/PluginCatalog.cpp"
    "${CE_ROOT}/src/InstrumentHost/PluginScannerCoordinator.cpp"
    "${CE_ROOT}/tests/PluginScannerCoordinatorTests.cpp"
)
target_compile_features(CEditorPluginScannerCoordinatorTests PRIVATE cxx_std_23)
target_include_directories(CEditorPluginScannerCoordinatorTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorPluginScannerCoordinatorTests PRIVATE juce::juce_core)
add_test(NAME PluginScannerCoordinator
         COMMAND CEditorPluginScannerCoordinatorTests $<TARGET_FILE:CEditorScannerStub>)
ce_configure_test(CEditorPluginScannerCoordinatorTests)

# Live plug-in isolation, slice 1: the versioned worker control protocol. This is a pure
# juce_core test and deliberately does not claim the processor proxy/data plane is complete.
add_executable(CEditorPluginWorkerProtocolTests
    "${CE_ROOT}/tests/PluginWorkerProtocolTests.cpp"
)
target_compile_features(CEditorPluginWorkerProtocolTests PRIVATE cxx_std_23)
target_include_directories(CEditorPluginWorkerProtocolTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorPluginWorkerProtocolTests PRIVATE juce::juce_core)
add_test(NAME PluginWorkerProtocol COMMAND CEditorPluginWorkerProtocolTests)
ce_configure_test(CEditorPluginWorkerProtocolTests)

# Live plug-in isolation, slice 2: the fixed double-buffer layout and MIDI codec. This remains
# process-free, so malformed blocks and sequence fencing can be proved without a VST or worker.
add_executable(CEditorPluginWorkerDataPlaneTests
    "${CE_ROOT}/tests/PluginWorkerDataPlaneTests.cpp"
)
target_compile_features(CEditorPluginWorkerDataPlaneTests PRIVATE cxx_std_23)
target_include_directories(CEditorPluginWorkerDataPlaneTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorPluginWorkerDataPlaneTests PRIVATE
    juce::juce_core
    juce::juce_audio_basics
)
add_test(NAME PluginWorkerDataPlane COMMAND CEditorPluginWorkerDataPlaneTests)
ce_configure_test(CEditorPluginWorkerDataPlaneTests)

# The architecture reader is independent of JUCE and can be checked cheaply on Windows.
add_executable(CEditorMachOArchitecturesTests "${CE_ROOT}/tests/MachOArchitecturesTests.cpp")
target_compile_features(CEditorMachOArchitecturesTests PRIVATE cxx_std_20)
target_include_directories(CEditorMachOArchitecturesTests PRIVATE "${CE_ROOT}/src")
add_test(NAME MachOArchitectures COMMAND CEditorMachOArchitecturesTests)

if(APPLE)
    add_executable(CEditorPluginWorkerMacTransportTests
        "${CE_ROOT}/tests/PluginWorkerMacTransportTests.cpp"
        "${CE_ROOT}/src/InstrumentHost/PluginWorkerSharedMemory.cpp")
    target_compile_features(CEditorPluginWorkerMacTransportTests PRIVATE cxx_std_23)
    target_include_directories(CEditorPluginWorkerMacTransportTests PRIVATE "${CE_ROOT}/src")
    target_link_libraries(CEditorPluginWorkerMacTransportTests PRIVATE juce::juce_core juce::juce_audio_basics)
    ce_configure_test(CEditorPluginWorkerMacTransportTests)
    add_test(NAME PluginWorkerMacTransport COMMAND CEditorPluginWorkerMacTransportTests)
    set_tests_properties(PluginWorkerMacTransport PROPERTIES TIMEOUT 30)
endif()

# Live plug-in isolation, slice 3: proxy-side one-block pipelining and bounded failure policy.
add_executable(CEditorPluginWorkerBlockBridgeTests
    "${CE_ROOT}/tests/PluginWorkerBlockBridgeTests.cpp"
)
target_compile_features(CEditorPluginWorkerBlockBridgeTests PRIVATE cxx_std_23)
target_include_directories(CEditorPluginWorkerBlockBridgeTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorPluginWorkerBlockBridgeTests PRIVATE
    juce::juce_core
    juce::juce_audio_basics
)
add_test(NAME PluginWorkerBlockBridge COMMAND CEditorPluginWorkerBlockBridgeTests)
ce_configure_test(CEditorPluginWorkerBlockBridgeTests)

if (WIN32)
    # End-to-end process boundary: the stub can process, exit or hang on demand. The test drives
    # the same IsolatedPluginProxy shipped by the product and proves the host process survives.
    add_executable(CEditorPluginWorkerCrashStub
        "${CE_ROOT}/src/InstrumentHost/PluginWorkerCrashReporter.cpp"
        "${CE_ROOT}/src/InstrumentHost/PluginWorkerSharedMemory.cpp"
        "${CE_ROOT}/tests/PluginWorkerCrashStubMain.cpp"
    )
    target_compile_features(CEditorPluginWorkerCrashStub PRIVATE cxx_std_23)
    target_include_directories(CEditorPluginWorkerCrashStub PRIVATE "${CE_ROOT}/src")
    target_link_libraries(CEditorPluginWorkerCrashStub PRIVATE
        juce::juce_core
        juce::juce_audio_basics
        juce::juce_audio_processors
        $<$<PLATFORM_ID:Windows>:dbghelp>
    )
    ce_configure_test(CEditorPluginWorkerCrashStub)

    add_executable(CEditorPluginWorkerIsolationTests
        "${CE_ROOT}/src/Performance/PatternModel.cpp"
        "${CE_ROOT}/src/Performance/PatternCompiler.cpp"
        "${CE_ROOT}/src/Performance/PerformanceEngine.cpp"
        "${CE_ROOT}/src/Performance/MidiInsertRack.cpp"
        "${CE_ROOT}/src/InstrumentHost/RackModel.cpp"
        "${CE_ROOT}/src/InstrumentHost/InstrumentRackHost.cpp"
        "${CE_ROOT}/src/InstrumentHost/IsolatedPluginProxy.cpp"
        "${CE_ROOT}/src/InstrumentHost/PluginWorkerSharedMemory.cpp"
        "${CE_ROOT}/tests/PluginWorkerIsolationTests.cpp"
    )
    target_compile_features(CEditorPluginWorkerIsolationTests PRIVATE cxx_std_23)
    target_compile_definitions(CEditorPluginWorkerIsolationTests PRIVATE
        JUCE_MODAL_LOOPS_PERMITTED=1
    )
    target_include_directories(CEditorPluginWorkerIsolationTests PRIVATE "${CE_ROOT}/src")
    target_link_libraries(CEditorPluginWorkerIsolationTests PRIVATE
        juce::juce_core
        juce::juce_cryptography
        juce::juce_audio_processors
        juce::juce_audio_formats   # InstrumentRackHost's backing-file player reads audio files
        juce::juce_gui_basics
    )
    add_test(NAME PluginWorkerIsolation
             COMMAND CEditorPluginWorkerIsolationTests $<TARGET_FILE:CEditorPluginWorkerCrashStub>)
    set_tests_properties(PluginWorkerIsolation PROPERTIES TIMEOUT 60)
    ce_configure_test(CEditorPluginWorkerIsolationTests)
endif()

# The rack: document model, per-part MIDI gate, and the live graph host. Split by dependency
# so each layer is testable at the cheapest tier that can prove it: the model is juce_core,
# the filter core is juce_core + juce_audio_basics (all the ordering rules, no X11 anywhere),
# and only the host tests — which drive the REAL AudioProcessorGraph with stub instruments —
# need juce_audio_processors, with the same Linux X11/ALSA dev-package story as
# CEditorPanelParametersTests.
add_executable(CEditorRackModelTests
    "${CE_ROOT}/src/Performance/PatternModel.cpp"
    "${CE_ROOT}/src/InstrumentHost/RackModel.cpp"
    "${CE_ROOT}/tests/RackModelTests.cpp"
)
target_compile_features(CEditorRackModelTests PRIVATE cxx_std_23)
target_include_directories(CEditorRackModelTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorRackModelTests PRIVATE juce::juce_core)
add_test(NAME RackModel COMMAND CEditorRackModelTests)
ce_configure_test(CEditorRackModelTests)

add_executable(CEditorPartMidiFilterTests
    "${CE_ROOT}/tests/PartMidiFilterTests.cpp"
)
target_compile_features(CEditorPartMidiFilterTests PRIVATE cxx_std_23)
target_include_directories(CEditorPartMidiFilterTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorPartMidiFilterTests PRIVATE
    juce::juce_core
    juce::juce_audio_basics
)
add_test(NAME PartMidiFilter COMMAND CEditorPartMidiFilterTests)
ce_configure_test(CEditorPartMidiFilterTests)

# The Stage 6 performance system: one transport, one compiled event model, one scheduler —
# plus the arpeggiator and MIDI FX that are modes over it rather than clocks of their own.
# juce_audio_basics is the whole dependency, so the timing arithmetic that decides where beat
# three lands is provable on any machine rather than only on a Windows audio device.
add_executable(CEditorPerformanceEngineTests
    "${CE_ROOT}/src/Performance/PatternModel.cpp"
    "${CE_ROOT}/src/Performance/PatternCompiler.cpp"
    "${CE_ROOT}/src/Performance/PerformanceEngine.cpp"
    "${CE_ROOT}/src/Performance/MidiInsertRack.cpp"
    "${CE_ROOT}/tests/PerformanceEngineTests.cpp"
)
target_compile_features(CEditorPerformanceEngineTests PRIVATE cxx_std_23)
target_include_directories(CEditorPerformanceEngineTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorPerformanceEngineTests PRIVATE
    juce::juce_core
    juce::juce_audio_basics
)
add_test(NAME PerformanceEngine COMMAND CEditorPerformanceEngineTests)
ce_configure_test(CEditorPerformanceEngineTests)

add_executable(CEditorRackHostTests
    "${CE_ROOT}/src/Performance/PatternModel.cpp"
    "${CE_ROOT}/src/Performance/PatternCompiler.cpp"
    "${CE_ROOT}/src/Performance/PerformanceEngine.cpp"
    "${CE_ROOT}/src/InstrumentHost/RackModel.cpp"
    "${CE_ROOT}/src/InstrumentHost/InstrumentRackHost.cpp"
    "${CE_ROOT}/src/Performance/MidiInsertRack.cpp"
    "${CE_ROOT}/tests/RackHostTests.cpp"
)
target_compile_features(CEditorRackHostTests PRIVATE cxx_std_23)
target_include_directories(CEditorRackHostTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorRackHostTests PRIVATE
    juce::juce_audio_formats
    juce::juce_core
    juce::juce_audio_processors
)
add_test(NAME RackHost COMMAND CEditorRackHostTests)
ce_configure_test(CEditorRackHostTests)

# The service: the whole "instrumentHost" bridge command surface, kept out of the handlers
# file so it is provable here — command dispatch, session persistence, the load transaction
# and scan orchestration, driven with the stub instantiator and the stub scanner worker.
add_executable(CEditorInstrumentHostServiceTests
    "${CE_ROOT}/src/Performance/PatternModel.cpp"
    "${CE_ROOT}/src/Performance/PatternCompiler.cpp"
    "${CE_ROOT}/src/Performance/PerformanceEngine.cpp"
    "${CE_ROOT}/src/InstrumentHost/PluginCatalog.cpp"
    "${CE_ROOT}/src/InstrumentHost/PluginScannerCoordinator.cpp"
    "${CE_ROOT}/src/InstrumentHost/RackModel.cpp"
    "${CE_ROOT}/src/InstrumentHost/InstrumentRackHost.cpp"
    "${CE_ROOT}/src/Performance/MidiInsertRack.cpp"
    "${CE_ROOT}/src/Performance/PracticeScore.cpp"
    "${CE_ROOT}/src/Performance/PracticeSession.cpp"
    "${CE_ROOT}/src/Osc/OscService.cpp"
    "${CE_ROOT}/src/DeviceProfile/DeviceProfileEngine.cpp"
        "${CE_ROOT}/src/InstrumentHost/InstrumentHostService.cpp"
    "${CE_ROOT}/src/InstrumentHost/EditorSnapshot.cpp"
    "${CE_ROOT}/src/InstrumentHost/PlatformMatrix.cpp"
    "${CE_ROOT}/src/InstrumentHost/SupportBundle.cpp"
    "${CE_ROOT}/src/Licensing/Licence.cpp"
    "${CE_ROOT}/src/Licensing/Entitlements.cpp"
    "${CE_ROOT}/src/Licensing/LicenceStore.cpp"
    "${CE_ROOT}/src/ControlSurface/SurfaceProfile.cpp"
    "${CE_ROOT}/src/ControlSurface/Ctrl49RackDisplay.cpp"
    "${CE_ROOT}/src/ControlSurface/Ctrl49PerformanceDisplay.cpp"
    "${CE_ROOT}/src/ControlSurface/Ctrl49StagePages.cpp"
    "${CE_ROOT}/src/ControlSurface/Ctrl49Session.cpp"
    "${CE_ROOT}/src/ControlSurface/Ctrl49Reducer.cpp"
    "${CE_ROOT}/src/ControlSurface/Ctrl49SurfaceBroker.cpp"
    "${CE_ROOT}/src/ControlSurface/Ctrl49WindowsEndpoints.cpp"
    "${CE_ROOT}/src/ControlSurface/Ctrl49LinuxEndpoints.cpp"
    "${CE_ROOT}/src/ControlSurface/Ctrl49MacEndpoints.cpp"
    "${CE_ROOT}/src/ControlSurface/Ctrl49WinMmOutput.cpp"
    "${CE_ROOT}/src/ControlSurface/Ctrl49PrivateInput.cpp"
    "${CE_ROOT}/src/ControlSurface/Ctrl49Protocol.cpp"
    "${CE_ROOT}/src/InstrumentHost/ParameterModel.cpp"
    "${CE_ROOT}/src/InstrumentHost/Library.cpp"
    "${CE_ROOT}/src/InstrumentHost/LibraryStore.cpp"
    "${CE_ROOT}/src/InstrumentHost/SonicProbe.cpp"
    "${CE_ROOT}/src/InstrumentHost/SonicAnalysisJob.cpp"
    "${CE_ROOT}/src/InstrumentHost/SonicAnalysisWorker.cpp"
    "${CE_ROOT}/src/InstrumentHost/SnapshotStore.cpp"
    "${CE_ROOT}/src/ControlSurface/SurfaceBrowse.cpp"
    "${CE_ROOT}/tests/InstrumentHostServiceTests.cpp"
)
target_compile_definitions(CEditorInstrumentHostServiceTests PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)
target_compile_features(CEditorInstrumentHostServiceTests PRIVATE cxx_std_23)
target_include_directories(CEditorInstrumentHostServiceTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorInstrumentHostServiceTests PRIVATE ce_sqlite
    juce::juce_core
    juce::juce_cryptography
    juce::juce_audio_utils   # AudioProcessorPlayer for the service's preview audio engine
    juce::juce_dsp           # the auditioner's FFT: SonicProbe's spectral centroid
    # The CTRL49 Windows transports (WinMmOutput/PrivateInput) ride along with the broker's
    # endpoint factory in every target that compiles it; on Windows they need the multimedia
    # library. Found by the owner's linker: LNK2019 on Ctrl49PrivateInput — the factory's
    # real body only exists on Windows, so no Linux build could ever hit these symbols.
    $<$<PLATFORM_ID:Windows>:winmm>
)
add_test(NAME InstrumentHostService
         COMMAND CEditorInstrumentHostServiceTests $<TARGET_FILE:CEditorScannerStub>)
ce_configure_test(CEditorInstrumentHostServiceTests)

# The out-of-process auditioner's protocol and its recovery (Sound Browser Stage B2). Runs
# against the same stub worker the scan coordinator uses, so a plug-in that dies on one preset,
# hangs, never loads or prints its own noise are all reproducible on a machine with no VST3 at
# all. What a REAL plug-in sounds like is Gate S's question, not this one's.
add_executable(CEditorSonicAnalysisWorkerTests
    "${CE_ROOT}/src/InstrumentHost/SonicAnalysisWorker.cpp"
    "${CE_ROOT}/src/InstrumentHost/SonicAnalysisJob.cpp"
    "${CE_ROOT}/src/InstrumentHost/SonicProbe.cpp"
    "${CE_ROOT}/src/InstrumentHost/SnapshotStore.cpp"
    "${CE_ROOT}/src/InstrumentHost/Library.cpp"
    "${CE_ROOT}/tests/SonicAnalysisWorkerTests.cpp"
)
target_compile_features(CEditorSonicAnalysisWorkerTests PRIVATE cxx_std_23)
target_include_directories(CEditorSonicAnalysisWorkerTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(CEditorSonicAnalysisWorkerTests PRIVATE
    juce::juce_core
    juce::juce_cryptography
    juce::juce_audio_processors
    juce::juce_audio_formats
    juce::juce_dsp
)
add_test(NAME SonicAnalysisWorker
         COMMAND CEditorSonicAnalysisWorkerTests $<TARGET_FILE:CEditorScannerStub>)
ce_configure_test(CEditorSonicAnalysisWorkerTests)

# Characterise the existing JSON reader and writer without touching saved documents.
add_executable(MoValueCorpusTests "${CE_ROOT}/tests/MoValueCorpusTests.cpp")
target_link_libraries(MoValueCorpusTests PRIVATE juce::juce_core)
ce_configure_test(MoValueCorpusTests)
add_test(NAME MoValueCorpus COMMAND MoValueCorpusTests)
set_tests_properties(MoValueCorpus PROPERTIES WORKING_DIRECTORY "${CE_ROOT}")

# The Sound Browser against an actual VST3 rather than the stub. Off by default and NOT a
# ctest: CI has no plug-ins, and a check that needs one it cannot have would be a red run that
# means nothing. It is the gate somebody runs by hand — see docs/verify-end-to-end.md — and it
# is the only thing that can say whether the auditioner's numbers describe the sound or the
# probe. Needs VST3 hosting, so it carries the same defines the scanner worker does.
option(CEDITOR_REAL_PLUGIN_CHECK "Build the Sound Browser's real-VST3 verification gate" OFF)
if (CEDITOR_REAL_PLUGIN_CHECK)
    add_executable(CEditorRealPluginCheck
        "${CE_ROOT}/src/Performance/PatternModel.cpp"
        "${CE_ROOT}/src/Performance/PatternCompiler.cpp"
        "${CE_ROOT}/src/Performance/PerformanceEngine.cpp"
        "${CE_ROOT}/src/InstrumentHost/PluginCatalog.cpp"
        "${CE_ROOT}/src/InstrumentHost/PluginScannerCoordinator.cpp"
        "${CE_ROOT}/src/InstrumentHost/RackModel.cpp"
        "${CE_ROOT}/src/InstrumentHost/InstrumentRackHost.cpp"
        "${CE_ROOT}/src/Performance/MidiInsertRack.cpp"
        "${CE_ROOT}/src/Performance/PracticeScore.cpp"
        "${CE_ROOT}/src/Performance/PracticeSession.cpp"
        "${CE_ROOT}/src/Osc/OscService.cpp"
        "${CE_ROOT}/src/DeviceProfile/DeviceProfileEngine.cpp"
        "${CE_ROOT}/src/InstrumentHost/InstrumentHostService.cpp"
        "${CE_ROOT}/src/InstrumentHost/SonicProbe.cpp"
        "${CE_ROOT}/src/InstrumentHost/SonicAnalysisJob.cpp"
        "${CE_ROOT}/src/InstrumentHost/SonicAnalysisWorker.cpp"
        "${CE_ROOT}/src/InstrumentHost/SnapshotStore.cpp"
        "${CE_ROOT}/src/ControlSurface/SurfaceBrowse.cpp"
        "${CE_ROOT}/src/InstrumentHost/EditorSnapshot.cpp"
        "${CE_ROOT}/src/InstrumentHost/PlatformMatrix.cpp"
        "${CE_ROOT}/src/InstrumentHost/SupportBundle.cpp"
        "${CE_ROOT}/src/Licensing/Licence.cpp"
        "${CE_ROOT}/src/Licensing/Entitlements.cpp"
        "${CE_ROOT}/src/Licensing/LicenceStore.cpp"
        "${CE_ROOT}/src/ControlSurface/SurfaceProfile.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49RackDisplay.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49PerformanceDisplay.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49StagePages.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Session.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Reducer.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49SurfaceBroker.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49WindowsEndpoints.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49LinuxEndpoints.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49MacEndpoints.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49WinMmOutput.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49PrivateInput.cpp"
        "${CE_ROOT}/src/ControlSurface/Ctrl49Protocol.cpp"
        "${CE_ROOT}/src/InstrumentHost/ParameterModel.cpp"
        "${CE_ROOT}/src/InstrumentHost/Library.cpp"
        "${CE_ROOT}/src/InstrumentHost/LibraryStore.cpp"
        "${CE_ROOT}/tests/RealPluginCheck.cpp"
    )
    target_compile_features(CEditorRealPluginCheck PRIVATE cxx_std_23)
    target_compile_definitions(CEditorRealPluginCheck PRIVATE
        JUCE_PLUGINHOST_VST3=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_STANDALONE_APPLICATION=1
        # The real instantiator delivers on the message thread; a console program has to turn
        # the loop itself, which is what runDispatchLoopUntil needs.
        JUCE_MODAL_LOOPS_PERMITTED=1
    )
    target_include_directories(CEditorRealPluginCheck PRIVATE "${CE_ROOT}/src")
    target_link_libraries(CEditorRealPluginCheck PRIVATE ce_sqlite
        juce::juce_core
        juce::juce_cryptography
        juce::juce_audio_utils
        juce::juce_dsp
        $<$<PLATFORM_ID:Windows>:winmm>
    )
endif()

# A DAW, as far as the player's webview can tell: several copies of an exported player plug-in in
# one process, every editor opened, closed and reopened, and a second process beside them, each
# panel checked to have come up (tests/WebViewEngineProbe.cpp says how). It is what the shared
# WebView2 engine switch (CEDITOR_WEBVIEW2_SHARED, docs/webview2-profiles.md) is tried with. Not a
# ctest, for the reason the check above is not: it needs an exported plug-in, and a desktop.
option(CEDITOR_WEBVIEW_ENGINE_PROBE "Build the webview engine probe (player copies in one process)" OFF)
if (CEDITOR_WEBVIEW_ENGINE_PROBE)
    add_executable(CEditorWebViewEngineProbe
        "${CE_ROOT}/tests/WebViewEngineProbe.cpp"
        "${CE_ROOT}/src/WebViewProfileFolders.cpp"
    )
    target_compile_features(CEditorWebViewEngineProbe PRIVATE cxx_std_23)
    target_compile_definitions(CEditorWebViewEngineProbe PRIVATE
        JUCE_PLUGINHOST_VST3=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_STANDALONE_APPLICATION=1
        # A console program turning the message loop itself, as the check above does.
        JUCE_MODAL_LOOPS_PERMITTED=1
    )
    target_include_directories(CEditorWebViewEngineProbe PRIVATE "${CE_ROOT}/src")
    target_link_libraries(CEditorWebViewEngineProbe PRIVATE
        juce::juce_audio_processors
        juce::juce_gui_basics
        $<$<PLATFORM_ID:Windows>:psapi>
        $<$<PLATFORM_ID:Windows>:dbghelp>   # the stacks of a second process that does not finish
    )
endif()

# The worker. Deliberately OUTSIDE the CEDITOR_BUILD_APP block: it needs none of what that
# block exists to gate (no WebView2, no juceaide, no BinaryData) — juce_audio_processors with
# VST3 hosting is its whole dependency, and that compiles on Linux too, given the same X11/ALSA
# dev packages CEditorPanelParametersTests already needs. Default follows the app because the
# worker ships beside it; -DCEDITOR_SCANNER_WORKER=ON builds it anywhere for verification.
option(CEDITOR_SCANNER_WORKER "Build the out-of-process VST3 scanner helper (CEditorPluginScanner)" ${CEDITOR_BUILD_APP_DEFAULT})
if (CEDITOR_SCANNER_WORKER)
    # It is the audition worker as well now (Stage B2): the same argument that keeps a module's
    # SCAN out of the editor keeps its presets' PLAYBACK out of it, and one helper beside the
    # app is one thing to ship, sign and find.
    add_executable(CEditorPluginScanner
        "${CE_ROOT}/src/InstrumentHost/ScannerWorkerMain.cpp"
        "${CE_ROOT}/src/InstrumentHost/SonicAnalysisJob.cpp"
        "${CE_ROOT}/src/InstrumentHost/SonicProbe.cpp"
        "${CE_ROOT}/src/InstrumentHost/SnapshotStore.cpp"
        "${CE_ROOT}/src/InstrumentHost/Library.cpp"
    )
    target_compile_features(CEditorPluginScanner PRIVATE cxx_std_23)
    if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_sources(CEditorPluginScanner PRIVATE "${CE_ROOT}/src/InstrumentHost/ClapWorkerHost.cpp")
        target_include_directories(CEditorPluginScanner PRIVATE "${CE_ROOT}/thirdparty/clap-juce-extensions/clap-libs/clap/include")
    endif()
    target_compile_definitions(CEditorPluginScanner PRIVATE
        JUCE_PLUGINHOST_VST3=1
        $<$<PLATFORM_ID:Linux>:JUCE_PLUGINHOST_LV2=1>
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_STANDALONE_APPLICATION=1
    )
    target_include_directories(CEditorPluginScanner PRIVATE "${CE_ROOT}/src")
    target_link_libraries(CEditorPluginScanner PRIVATE
        juce::juce_audio_processors
        juce::juce_audio_formats   # the snapshot it keeps is a FLAC
        juce::juce_dsp             # the spectrum it measures is an FFT
        juce::juce_cryptography)   # library.cpp fingerprints
    message(STATUS "CEditor: VST3 scanner worker ENABLED (CEditorPluginScanner).")
endif()

# The persistent live worker uses platform shared memory and wake endpoints. Unlike the scanner
# it owns one prepared processor and stays alive for audio. The macOS path awaits native testing.
option(CEDITOR_PLUGIN_WORKER "Build the crash-isolated live VST3 worker (CEditorPluginWorker)" ${CEDITOR_BUILD_APP_DEFAULT})
if (CEDITOR_PLUGIN_WORKER AND (WIN32 OR APPLE OR CMAKE_SYSTEM_NAME STREQUAL "Linux"))
    add_executable(CEditorPluginWorker
        "${CE_ROOT}/src/InstrumentHost/PluginWorkerMain.cpp"
        "${CE_ROOT}/src/InstrumentHost/PluginWorkerCrashReporter.cpp"
        "${CE_ROOT}/src/InstrumentHost/PluginWorkerSharedMemory.cpp"
    )
    target_compile_features(CEditorPluginWorker PRIVATE cxx_std_23)
    if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_sources(CEditorPluginWorker PRIVATE "${CE_ROOT}/src/InstrumentHost/ClapWorkerHost.cpp")
        target_include_directories(CEditorPluginWorker PRIVATE "${CE_ROOT}/thirdparty/clap-juce-extensions/clap-libs/clap/include")
    endif()
    target_compile_definitions(CEditorPluginWorker PRIVATE
        JUCE_PLUGINHOST_VST3=1
        $<$<PLATFORM_ID:Linux>:JUCE_PLUGINHOST_LV2=1>
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_STANDALONE_APPLICATION=1
        JUCE_MODAL_LOOPS_PERMITTED=1
    )
    target_include_directories(CEditorPluginWorker PRIVATE "${CE_ROOT}/src")
    target_link_libraries(CEditorPluginWorker PRIVATE
        juce::juce_audio_processors
        juce::juce_gui_basics
        $<$<PLATFORM_ID:Windows>:dbghelp>
    )
    ce_enable_private_release_symbols(CEditorPluginWorker)
    foreach(host_target CEditor CEHostStandalone CEHostVST3 CEHostVST3_VST3 Ctrl49RackDemo)
        if (TARGET ${host_target})
            add_dependencies(${host_target} CEditorPluginWorker)
            add_custom_command(TARGET ${host_target} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:CEditorPluginWorker>"
                    "$<TARGET_FILE_DIR:${host_target}>/$<TARGET_FILE_NAME:CEditorPluginWorker>"
                COMMENT "Staging the live plug-in worker beside ${host_target}"
            )
        endif()
    endforeach()
    message(STATUS "CEditor: live VST3 worker ENABLED (CEditorPluginWorker).")
elseif (CEDITOR_PLUGIN_WORKER)
    message(STATUS "CEditor: live VST3 worker is unavailable on this platform.")
endif()

# A machine-dependent acceptance harness for the real scanner -> worker -> VST3 path. It is
# default-off and deliberately absent from CTest: installed plug-ins may require a licence,
# show first-run UI or be unsuitable for unattended CI. Enabling this option adds one explicit
# target and makes its build pull in the exact scanner and worker binaries it exercises.
option(CEDITOR_REAL_VST_SMOKE
    "Add the opt-in real-VST3 isolated-worker acceptance harness (never a default CTest)" OFF)
if (CEDITOR_REAL_VST_SMOKE)
    if (NOT WIN32 AND NOT APPLE AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        message(FATAL_ERROR "The isolation smoke test requires a supported live worker.")
    elseif (NOT TARGET CEditorPluginScanner OR NOT TARGET CEditorPluginWorker)
        message(FATAL_ERROR
            "CEDITOR_REAL_VST_SMOKE requires CEDITOR_SCANNER_WORKER=ON and CEDITOR_PLUGIN_WORKER=ON.")
    else()
        juce_add_plugin(PackageSmokeInstrument PRODUCT_NAME "PackageSmokeInstrument"
            COMPANY_NAME HoSTage PLUGIN_MANUFACTURER_CODE Hstg PLUGIN_CODE TstI
            VERSION 1.0.0 FORMATS VST3 IS_SYNTH TRUE NEEDS_MIDI_INPUT TRUE
            VST3_AUTO_MANIFEST FALSE COPY_PLUGIN_AFTER_BUILD FALSE)
        target_sources(PackageSmokeInstrument PRIVATE "${CE_ROOT}/tests/PackageSmokeInstrument.cpp")
        target_compile_definitions(PackageSmokeInstrument PUBLIC JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
        target_link_libraries(PackageSmokeInstrument PRIVATE juce::juce_audio_processors)
        add_executable(CEditorPluginWorkerRealVstSmoke EXCLUDE_FROM_ALL
            "${CE_ROOT}/src/InstrumentHost/PluginCatalog.cpp"
            "${CE_ROOT}/src/InstrumentHost/PluginScannerCoordinator.cpp"
            "${CE_ROOT}/src/InstrumentHost/IsolatedPluginProxy.cpp"
            "${CE_ROOT}/src/InstrumentHost/PluginWorkerSharedMemory.cpp"
            "${CE_ROOT}/tests/PluginWorkerRealVstSmokeMain.cpp"
        )
        target_compile_definitions(CEditorPluginWorkerRealVstSmoke PRIVATE
            JUCE_PLUGINHOST_VST3=0
            JUCE_MODAL_LOOPS_PERMITTED=1
        )
        target_include_directories(CEditorPluginWorkerRealVstSmoke PRIVATE "${CE_ROOT}/src")
        target_link_libraries(CEditorPluginWorkerRealVstSmoke PRIVATE
            juce::juce_core
            juce::juce_cryptography
            juce::juce_audio_processors
            juce::juce_gui_basics
        )
        add_dependencies(CEditorPluginWorkerRealVstSmoke
            CEditorPluginScanner CEditorPluginWorker)
        ce_configure_test(CEditorPluginWorkerRealVstSmoke)
        message(STATUS
            "CEditor: opt-in real-VST3 isolation smoke target ENABLED (not registered with CTest).")
    endif()
endif()

# --- Panel scripting runtime (Milestone 1): Lua (Sol3) + JavaScript (juce_javascript) ----------
# OFF by default so the existing build is unaffected. Turn on with -DCEDITOR_SCRIPTING=ON.
# After enabling, add `ceditor_scripting` to the link libraries of whichever target hosts scripts
# (CEditor for live authoring; CEditorPlayer / CEditorPlayerVST for export) and call into
# ceditor::scripting::ScriptRuntime from the bridge / player host (see CE/src/Scripting/README.md).
option(CEDITOR_SCRIPTING "Build the panel scripting runtime (Lua via Sol3 + JS via juce_javascript)" OFF)

# Optional THIRD language for the window-closed runtime: REAL embedded CPython (native, full stdlib).
# OFF by default — it links libpython and adds ~the size of a CPython runtime + stdlib to the export,
# so it's opt-in per the user's "show the MB cost" requirement. Requires CEDITOR_SCRIPTING.
# Needs a Python dev install discoverable by find_package(Python3 ... Development.Embed).
# Point at a specific interpreter with -DPython3_EXECUTABLE=... if CMake picks the wrong one.
option(CEDITOR_PYTHON "Embed native CPython (full stdlib) as a third window-closed script language" OFF)

# Optional: load COMPILE-AT-EXPORT native handler modules (C++/C#/Java). No language runtime is
# embedded — the exporter AOT-compiles each panel's handlers into a small native shared library that
# the player loads via the flat C ABI in CE/src/Scripting/NativeHandlerAbi.h. Requires CEDITOR_SCRIPTING.
# See CE/src/Scripting/native-handlers-design.md. OFF by default because it is per export: the exporter
# passes ON only for a panel with such handlers (export-panel-vst3.mjs). Not unverified: CI configures
# with it ON, so MSVC builds the loader into the tests and the GAIA plug-in it validates, and
# verify-all.mjs --require builds and runs real C++, C# and Java modules against it on Windows.
option(CEDITOR_NATIVE_HANDLERS "Load compile-at-export native handler modules (C++/C#/Java) in the player" OFF)

if (CEDITOR_SCRIPTING)
    include(FetchContent)

    # walterschell/Lua (and some deps) ship a pre-3.5 cmake_minimum_required that CMake 4+ rejects.
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5)

    # Lua 5.4 — CMake-friendly mirror (provides the `lua_static` target). Adjust tag/source as needed.
    # Its own test registration is switched off: with enable_testing() on, it would add upstream's
    # full interpreter testsuite (lua-testsuite) to OUR ctest run — not a CEditor test, and it fails
    # when run outside upstream's harness.
    set(LUA_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(lua
        GIT_REPOSITORY https://github.com/walterschell/Lua.git
        GIT_TAG        v5.4.5)
    # Its CMakeLists asks for a CMake older than 3.10, and every configure printed CMake's deprecation
    # warning for it: seven lines about a file that is not ours to change. Quiet for this one
    # dependency only, and put back after, so our own files still warn. It is the cache entry CMake
    # reads for this; a plain variable changes nothing.
    if(DEFINED CACHE{CMAKE_WARN_DEPRECATED})
        set(_ce_warn_deprecated "$CACHE{CMAKE_WARN_DEPRECATED}")
    else()
        unset(_ce_warn_deprecated)
    endif()
    set(CMAKE_WARN_DEPRECATED OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(lua)
    if(DEFINED _ce_warn_deprecated)
        set(CMAKE_WARN_DEPRECATED "${_ce_warn_deprecated}" CACHE BOOL "" FORCE)
    else()
        unset(CMAKE_WARN_DEPRECATED CACHE)
    endif()

    # Sol3 (header-only C++ <-> Lua binding).
    FetchContent_Declare(sol2
        GIT_REPOSITORY https://github.com/ThePhD/sol2.git
        GIT_TAG        v3.3.0)
    FetchContent_MakeAvailable(sol2)

    add_library(ceditor_scripting STATIC
        "${CE_ROOT}/src/Scripting/ScriptRuntime.cpp"
        "${CE_ROOT}/src/Scripting/LuaScriptEngine.cpp"
        "${CE_ROOT}/src/Scripting/JsScriptEngine.cpp"
    )
    target_compile_features(ceditor_scripting PUBLIC cxx_std_23)
    target_include_directories(ceditor_scripting PUBLIC "${CE_ROOT}/src")
    target_compile_definitions(ceditor_scripting PUBLIC CEDITOR_SCRIPTING=1 SOL_ALL_SAFETIES_ON=1)
    target_link_libraries(ceditor_scripting PUBLIC
        juce::juce_core
        juce::juce_data_structures
        juce::juce_javascript      # QuickJS-backed JS engine (JUCE 8)
        sol2::sol2
        lua_static                 # from walterschell/Lua; rename if your Lua provider differs
    )
    # Both static libraries end up inside the player PLUG-IN, which is a shared module. On Linux that
    # needs position-independent code, and neither target asks for it: the link failed with
    # "relocation R_X86_64_TPOFF32 ... recompile with -fPIC" (sol2's thread_local Lua state), and no
    # Linux .vst3, .clap or .lv2 could be built at all. Windows DLLs and macOS need nothing here and
    # CMake emits nothing for them. Found by building a plug-in to run pluginval against.
    set_target_properties(ceditor_scripting lua_static PROPERTIES POSITION_INDEPENDENT_CODE ON)

    # --- Optional: native embedded CPython (third language, full stdlib) ---
    if (CEDITOR_PYTHON)
        # Development.Embed gives the libpython needed to embed an interpreter (vs. build a C extension).
        # 3.12 or later: each instance runs in an interpreter of its own, made with
        # Py_NewInterpreterFromConfig (PythonScriptEngine.cpp says why). The exporter bundles 3.13.
        find_package(Python3 3.12 COMPONENTS Development.Embed REQUIRED)
        target_sources(ceditor_scripting PRIVATE "${CE_ROOT}/src/Scripting/PythonScriptEngine.cpp")
        target_link_libraries(ceditor_scripting PUBLIC Python3::Python)
        target_compile_definitions(ceditor_scripting PUBLIC CEDITOR_PYTHON=1)
        message(STATUS "CEditor: native CPython ENABLED (Python3 ${Python3_VERSION} @ ${Python3_EXECUTABLE}).")
        message(STATUS "CEditor: libpython = ${Python3_LIBRARIES}; stdlib = ${Python3_STDLIB}.")

        # Python smoke test: loads + dispatches a real python script through the embedded interpreter.
        add_executable(CEditorPythonScriptTests "${CE_ROOT}/tests/PythonScriptEngineTests.cpp")
        target_link_libraries(CEditorPythonScriptTests PRIVATE ceditor_scripting juce::juce_core)
        target_include_directories(CEditorPythonScriptTests PRIVATE "${CE_ROOT}/src")
        add_test(NAME PythonScriptEngine COMMAND CEditorPythonScriptTests)
ce_configure_test(CEditorPythonScriptTests)
        # The embedded interpreter needs a stdlib home. Exports stage a PythonRuntime folder next to
        # the plugin; for the bare test exe, point CEDITOR_PYTHONHOME at the dev Python found above
        # (its runtime-DLL dir is the install root on Windows). Windows only: elsewhere that dir is
        # /usr/lib/<triplet>, which is not a Python home ("Failed to import encodings module"), and the
        # dev Python's compiled-in prefix already finds its stdlib.
        if (WIN32 AND Python3_RUNTIME_LIBRARY_DIRS)
            list(GET Python3_RUNTIME_LIBRARY_DIRS 0 _ce_python_home)
            set_tests_properties(PythonScriptEngine PROPERTIES
                ENVIRONMENT "CEDITOR_PYTHONHOME=${_ce_python_home}")
        endif()
    endif()

    # --- Optional: compile-at-export native handler loader (C++/C#/Java) ---
    # Only the loader links into the player; the handler MODULES are built separately at export by
    # tools/scripts/nativeHandlers and loaded at runtime via juce::DynamicLibrary (no extra deps here).
    if (CEDITOR_NATIVE_HANDLERS)
        target_sources(ceditor_scripting PRIVATE
            "${CE_ROOT}/src/Scripting/NativeHandlerEngine.cpp"
            "${CE_ROOT}/src/Scripting/NativeHandlerCrashGuard.c"
        )
        target_compile_definitions(ceditor_scripting PUBLIC CEDITOR_NATIVE_HANDLERS=1)
        message(STATUS "CEditor: native handler loader ENABLED (C++/C#/Java compiled-at-export modules).")
    endif()

    # Smoke test: verifies the runtime actually executes Lua + JS. Run ./CEditorScriptingTests
    add_executable(CEditorScriptingTests "${CE_ROOT}/tests/ScriptRuntimeTests.cpp")
    target_link_libraries(CEditorScriptingTests PRIVATE ceditor_scripting juce::juce_core)
    target_include_directories(CEditorScriptingTests PRIVATE "${CE_ROOT}/src")
    add_test(NAME ScriptRuntime COMMAND CEditorScriptingTests)
ce_configure_test(CEditorScriptingTests)

    # Window-closed integration: panel -> gathered scripts -> runtime -> dispatch -> API callbacks.
    add_executable(CEditorPlayerScriptTests "${CE_ROOT}/tests/PlayerScriptIntegrationTests.cpp")
    target_link_libraries(CEditorPlayerScriptTests PRIVATE ceditor_scripting juce::juce_core)
    target_include_directories(CEditorPlayerScriptTests PRIVATE "${CE_ROOT}/src")
    add_test(NAME PlayerScriptIntegration COMMAND CEditorPlayerScriptTests)
ce_configure_test(CEditorPlayerScriptTests)

    # Window-closed scripts in the exported plugin: link the runtime into the VST/standalone player.
    # Gated so the default (scripting OFF) player build is unchanged; PluginProcessor.h guards its
    # integration with #if CEDITOR_SCRIPTING (the define is PUBLIC on ceditor_scripting).
    if (TARGET CEditorPlayerVST)
        target_link_libraries(CEditorPlayerVST PRIVATE ceditor_scripting)
        message(STATUS "CEditor: scripting runtime LINKED into CEditorPlayerVST (window-closed scripts).")

        # When CPython is embedded, the bundled libpython is co-located with the plugin binary (the
        # exporter copies it there). libpython is a runtime shared-lib dependency (DT_NEEDED / dylib
        # load command) recorded with the BUILD machine's path, so a clean end-user box can't resolve
        # it without a self-relative runpath. Lua/JS are static (no runtime dep) and need none.
        # UNVERIFIED until a native mac/Linux build; on mac also rewrite libpython's install-name to
        # @loader_path/<lib> (install_name_tool) where the bundler places it.
        if (CEDITOR_PYTHON)
            # Every format that can exist, not just the two that used to. `if (TARGET …)` below
            # already skips the ones this configure did not produce, so naming CLAP/LV2/AU here
            # costs nothing and stops a new format from silently missing its runpath — which would
            # only show up as a plugin that refuses to load on an end user's machine.
            foreach(_fmt VST3 Standalone CLAP LV2 AU)
                set(_t CEditorPlayerVST_${_fmt})
                if (TARGET ${_t})
                    if (APPLE)
                        set_target_properties(${_t} PROPERTIES BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "@loader_path")
                    elseif (UNIX)
                        set_target_properties(${_t} PROPERTIES BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "$ORIGIN")
                    endif()
                endif()
            endforeach()
        endif()
    endif()

    message(STATUS "CEditor: scripting runtime ENABLED (link `ceditor_scripting` into your host target).")
    message(STATUS "CEditor: build target CEditorScriptingTests and run it to verify the engine.")
endif()

# Characterise JSON precision at existing save boundaries.
add_executable(MoJsonWriterTests
    "${CE_ROOT}/src/Performance/PatternModel.cpp"
    "${CE_ROOT}/src/InstrumentHost/RackModel.cpp"
    "${CE_ROOT}/src/InstrumentHost/Library.cpp"
    "${CE_ROOT}/src/InstrumentHost/LibraryStore.cpp"
    "${CE_ROOT}/tests/MoJsonWriterTests.cpp"
)
target_compile_features(MoJsonWriterTests PRIVATE cxx_std_23)
target_include_directories(MoJsonWriterTests PRIVATE "${CE_ROOT}/src")
target_link_libraries(MoJsonWriterTests PRIVATE ce_sqlite juce::juce_core juce::juce_cryptography)
add_test(NAME MoJsonWriters COMMAND MoJsonWriterTests)
ce_configure_test(MoJsonWriterTests)

if(WIN32 AND TARGET CEHostStandalone AND TARGET CEditorPluginScanner AND TARGET CEditorPluginWorker)
    # Refresh both helpers even on an incremental build that does not relink the host.
    add_custom_target(HoSTageWindows
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:CEditorPluginScanner>"
            "$<TARGET_FILE:CEditorPluginWorker>"
            "$<TARGET_FILE_DIR:CEHostStandalone>"
        DEPENDS CEHostStandalone CEditorPluginScanner CEditorPluginWorker
        COMMENT "Staging HoSTage standalone runtime helpers"
        VERBATIM
    )
endif()

# --- Value/parameter layer (Milestone 2): host-automatable parameters + DAW state ---------------
# ON by default (verified to compile) so the normal CEditorPlayerVST build includes it with no extra
# flags. CEditorPlayerVST builds a juce::AudioProcessorValueTreeState from the panel's baked
# `exportParameters` (web .../utils/exportParameters.js), so the DAW gets automation lanes and the
# session save/restore persists every control value (works window-closed). The panel saved to
# CE_VST_PANEL_PATH must carry `exportParameters` (the editor bakes them on save). Next sub-steps
# (documented in CE/src/Player/PanelParameters.h + the M2 memory note): push APVTS changes to the
# WebView, send MIDI on parameter change window-closed, and wire ScriptRuntime get/setValue.
# Turn it off with -DCEDITOR_VALUE_LAYER=OFF if you ever need the old parameter-less plugin.
option(CEDITOR_VALUE_LAYER "Expose panel controls as host-automatable parameters + persist DAW state (M2)" ON)

if (CEDITOR_VALUE_LAYER AND TARGET CEditorPlayerVST)
    target_compile_definitions(CEditorPlayerVST PUBLIC CEDITOR_VALUE_LAYER=1)
    message(STATUS "CEditor: value/parameter layer ENABLED for CEditorPlayerVST (M2 — APVTS + state).")
endif()

# Installing means installing the APP, which only exists when it was built.
if (TARGET CEditor)
    install(DIRECTORY "${CE_ROOT}/profiles/"
        DESTINATION "CE/profiles" COMPONENT CEditor
        FILES_MATCHING PATTERN "*.json"
    )
    install(DIRECTORY "${CE_ROOT}/sets/"
        DESTINATION "CE/sets" COMPONENT CEditor FILES_MATCHING PATTERN "*.json")
    install(DIRECTORY "${CE_ROOT}/panels/Control set starters/"
        DESTINATION "CE/panels/Control set starters" COMPONENT CEditor FILES_MATCHING PATTERN "*.cepanel")
    # The Animation Designer's showcases, opened from File > Open like the starters. Generated by
    # CE/web/scripts/export-showcases.mjs; CE/web/test/showcaseInstall.test.js holds this list, the
    # installer's and the collections to one another.
    foreach (showcase IN ITEMS "Film Festival" "Song Book" "Mechanisms" "Gallery" "Animated Synths" "Showpieces" "Components")
        install(DIRECTORY "${CE_ROOT}/panels/${showcase}/"
            DESTINATION "CE/panels/${showcase}" COMPONENT CEditor FILES_MATCHING PATTERN "*.cepanel")
    endforeach()
    install(TARGETS CEditor
        BUNDLE DESTINATION "." COMPONENT CEditor
        RUNTIME DESTINATION "." COMPONENT CEditor
        RESOURCE DESTINATION "." COMPONENT CEditor
    )
    if (TARGET CEditorPluginScanner)
        install(TARGETS CEditorPluginScanner RUNTIME DESTINATION "." COMPONENT CEditor)
    endif()
    if (TARGET CEditorPluginWorker)
        install(TARGETS CEditorPluginWorker RUNTIME DESTINATION "." COMPONENT CEditor)
    endif()

    if (EXISTS "${CE_ROOT}/web/dist")
        install(DIRECTORY "${CE_ROOT}/web/dist/"
            DESTINATION "web/dist" COMPONENT CEditor
        )
    else()
        message(WARNING "CE/web/dist was not found. Run `npm run build` in CE/web before `cmake --install`.")
    endif()
endif()

# The isolated Linux editor uses the X Shape extension to clip its native
# child to the visible part of the JUCE viewport.
if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(Ctrl49PanelScan EXCLUDE_FROM_ALL
        "${CE_ROOT}/src/ControlSurface/Ctrl49PanelScanLinux.cpp"
        "${CE_ROOT}/src/InstrumentHost/EditorSnapshot.cpp")
    target_compile_definitions(Ctrl49PanelScan PRIVATE HOSTAGE_SECTION_LAB=1 JUCE_PLUGINHOST_VST3=1
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_include_directories(Ctrl49PanelScan PRIVATE "${CE_ROOT}/src")
    target_include_directories(Ctrl49PanelScan SYSTEM PRIVATE
        "${CMAKE_SOURCE_DIR}/JUCE/include/JUCE-8.0.7/modules/juce_audio_processors/format_types/VST3_SDK")
    target_link_libraries(Ctrl49PanelScan PRIVATE juce::juce_audio_processors)
    foreach(snapshot_target Ctrl49PanelScan CEditor CEHostStandalone CEHostVST3 Ctrl49RackDemo CEditorInstrumentHostServiceTests CEditorRealPluginCheck)
        if (TARGET ${snapshot_target})
            if (NOT TARGET PkgConfig::HOSTAGE_XCB)
                find_package(PkgConfig REQUIRED)
                pkg_check_modules(HOSTAGE_XCB REQUIRED IMPORTED_TARGET xcb)
            endif()
            target_link_libraries(${snapshot_target} PRIVATE PkgConfig::HOSTAGE_XCB)
        endif()
    endforeach()
    foreach(host_target CEditor CEHostStandalone CEHostVST3 Ctrl49RackDemo CEditorPluginWorkerRealVstSmoke)
        if (TARGET ${host_target})
            find_package(X11 REQUIRED COMPONENTS Xext)
            target_link_libraries(${host_target} PRIVATE X11::X11 X11::Xext)
        endif()
    endforeach()
endif()

# Standalone Mac bundle: helpers are deliberately beside the Mach-O executable,
# matching HostRuntimeShared's existing lookup. Build-time copies precede signing.
if(APPLE AND TARGET CEHostStandalone AND TARGET CEditorPluginScanner AND TARGET CEditorPluginWorker)
    add_dependencies(CEHostStandalone CEditorPluginScanner CEditorPluginWorker)
    add_custom_command(TARGET CEHostStandalone POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:CEditorPluginScanner>" "$<TARGET_FILE_DIR:CEHostStandalone>/CEditorPluginScanner"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/tools/macos/hostage.json" "$<TARGET_FILE_DIR:CEHostStandalone>/../Resources/hostage.json"
        VERBATIM)
    # A build target also refreshes helpers when only a helper changed and the app
    # itself did not relink (POST_BUILD alone would leave a stale scanner).
    add_custom_target(HoSTageMac
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:CEditorPluginScanner>" "$<TARGET_FILE_DIR:CEHostStandalone>/CEditorPluginScanner"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:CEditorPluginWorker>" "$<TARGET_FILE_DIR:CEHostStandalone>/CEditorPluginWorker"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/tools/macos/hostage.json" "$<TARGET_FILE_DIR:CEHostStandalone>/../Resources/hostage.json"
        DEPENDS CEHostStandalone CEditorPluginScanner CEditorPluginWorker VERBATIM)
endif()

# JUCE handles the entry point via START_JUCE_APPLICATION
# Run this from the CE/web/ directory:
# cd CE/web && npm run dev
# That starts the Vite dev server with hot reload. It'll show the localhost URL (usually http://localhost:5173) in the terminal output.


# “Earth is the insane asylum of the universe.”
# ― Albert Einstein
