# The plug-in in its two shared formats from one CLAP implementation (probe-core): the CLAP itself
# (src/Entry.cpp), and the VST3 through our own adapter (src/vst3) on Steinberg's interface headers.
# Both keep the layouts the exporter copies: on Windows plugins/CLAP/<name>.clap and
# plugins/VST3/<name>.vst3/Contents/<arch>-win/<name>.vst3, elsewhere plugins/<name>.clap and
# plugins/<name>.vst3/Contents/<arch>-linux/<name>.so; on macOS two bundles.
find_package(Threads REQUIRED)
set(panel_plugins "${CMAKE_BINARY_DIR}/plugins")

if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|amd64|x86_64|x64|X64)$")
    set(panel_arch x86_64)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|arm64|aarch64)$")
    set(panel_arch $<IF:$<BOOL:${WIN32}>,arm64,aarch64>)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86|X86|i.86)$")
    set(panel_arch $<IF:$<BOOL:${WIN32}>,x86,i386>)
else()
    set(panel_arch "${CMAKE_SYSTEM_PROCESSOR}")
endif()

add_library(PanelProbe_clap MODULE src/Entry.cpp)
target_link_libraries(PanelProbe_clap PRIVATE probe-core)

add_library(PanelProbe_vst3 MODULE src/Entry.cpp src/vst3/Vst3Module.cpp src/vst3/Vst3Plugin.cpp
                                   src/vst3/Vst3View.cpp src/vst3/Vst3Loop.cpp)
target_include_directories(PanelProbe_vst3 PRIVATE "${VST3_SDK_ROOT}")
target_link_libraries(PanelProbe_vst3 PRIVATE probe-core Threads::Threads ${CMAKE_DL_LIBS})

# The module file has the product's name: no lib prefix from MinGW or Linux.
set_target_properties(PanelProbe_clap PanelProbe_vst3 PROPERTIES PREFIX "" OUTPUT_NAME "${PANEL_NAME}")
# A host's own copies of what the plug-in carries (Ardour's libardour exports Lua's lua_* functions)
# would otherwise stand in for ours: an ELF module's calls to a function it exports go to the first
# definition the loader finds, and the host's comes first. Ardour then ran the panel's scripts in its
# own Lua and crashed while loading a session. The plug-in exports only its entry points, and binds
# everything else to itself.
set(panel_module_link_options "$<$<PLATFORM_ID:Linux>:LINKER:--exclude-libs,ALL;LINKER:-Bsymbolic>")
target_link_options(PanelProbe_clap PRIVATE ${panel_module_link_options})
target_link_options(PanelProbe_vst3 PRIVATE ${panel_module_link_options})

if(APPLE)
    target_link_libraries(PanelProbe_vst3 PRIVATE "-framework CoreFoundation")
    foreach(format IN ITEMS clap vst3)
        set(contents "${panel_plugins}/${PANEL_NAME}.${format}/Contents")
        set_target_properties(PanelProbe_${format} PROPERTIES SUFFIX ""
            LIBRARY_OUTPUT_DIRECTORY "${contents}/MacOS/$<0:>")
        set(PLIST_EXECUTABLE "${PANEL_NAME}")
        set(PLIST_IDENTIFIER "${PANEL_ID}.${format}")
        set(PLIST_NAME "${PANEL_NAME}")
        set(PLIST_VERSION "${PANEL_VERSION}")
        configure_file(cmake/PluginInfo.plist.in "${contents}/Info.plist" @ONLY)
        file(WRITE "${contents}/PkgInfo" "BNDL????")
        add_custom_command(TARGET PanelProbe_${format} POST_BUILD
            COMMAND codesign --force --sign - "${panel_plugins}/${PANEL_NAME}.${format}" VERBATIM)
    endforeach()
elseif(WIN32)
    set_target_properties(PanelProbe_clap PROPERTIES SUFFIX ".clap"
        LIBRARY_OUTPUT_DIRECTORY "${panel_plugins}/CLAP/$<0:>")
    set_target_properties(PanelProbe_vst3 PROPERTIES SUFFIX ".vst3"
        LIBRARY_OUTPUT_DIRECTORY "${panel_plugins}/VST3/${PANEL_NAME}.vst3/Contents/${panel_arch}-win/$<0:>")
else()
    set_target_properties(PanelProbe_clap PROPERTIES SUFFIX ".clap"
        LIBRARY_OUTPUT_DIRECTORY "${panel_plugins}/$<0:>")
    set_target_properties(PanelProbe_vst3 PROPERTIES SUFFIX ".so"
        LIBRARY_OUTPUT_DIRECTORY "${panel_plugins}/${PANEL_NAME}.vst3/Contents/${panel_arch}-linux/$<0:>")
endif()
