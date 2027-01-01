# HoSTage as a plug-in in a DAW (plugin/Plugin.cpp): a CLAP, and the VST3 through our own adapter in
# CE/plugin-probe. Small modules: HoSTage's own program does the playing (src/DawLink.h).
#   <build>/plugins/HoSTage/HoSTage.clap
#   <build>/plugins/HoSTage/HoSTage.vst3/Contents/<arch>-win|linux/HoSTage.vst3|so
# Not on macOS: no process can put its window inside another's there.
if (APPLE)
    return()
endif()
set (HOSTAGE_ADAPTER "${CMAKE_CURRENT_LIST_DIR}/../../plugin-probe/src/vst3")
set (hostage_modules "${CMAKE_BINARY_DIR}/plugins/HoSTage")
if (CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|arm64|aarch64)$")
    set (hostage_arch $<IF:$<BOOL:${WIN32}>,arm64,aarch64>)
else()
    set (hostage_arch x86_64)
endif()

add_library (hostage_daw OBJECT plugin/Plugin.cpp plugin/HostageProcess.cpp)
target_include_directories (hostage_daw PUBLIC "${HOSTAGE_THIRDPARTY}/clap/include")
target_compile_definitions (hostage_daw PRIVATE HOSTAGE_PLUGIN_VERSION="${PROJECT_VERSION}")
target_link_libraries (hostage_daw PUBLIC hostage_core)

add_library (HoSTage_clap MODULE $<TARGET_OBJECTS:hostage_daw>)
add_library (HoSTage_vst3 MODULE $<TARGET_OBJECTS:hostage_daw> "${HOSTAGE_ADAPTER}/Vst3Module.cpp" "${HOSTAGE_ADAPTER}/Vst3Plugin.cpp"
                                 "${HOSTAGE_ADAPTER}/Vst3View.cpp" "${HOSTAGE_ADAPTER}/Vst3Loop.cpp")
target_include_directories (HoSTage_vst3 PRIVATE "${HOSTAGE_THIRDPARTY}/vst3sdk" "${HOSTAGE_THIRDPARTY}/clap/include")
foreach (format IN ITEMS clap vst3)
    target_link_libraries (HoSTage_${format} PRIVATE hostage_core Threads::Threads ${CMAKE_DL_LIBS})
    # A folder each for the import library MSVC writes, or the two links fight over one file (LNK1104).
    set_target_properties (HoSTage_${format} PROPERTIES PREFIX "" OUTPUT_NAME HoSTage SUFFIX ".${format}"
        ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/implib/${format}/$<0:>"
        LIBRARY_OUTPUT_DIRECTORY "${hostage_modules}/$<0:>")
    add_dependencies (HoSTage_${format} HoSTage)
endforeach()
if (WIN32)
    set_target_properties (HoSTage_vst3 PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${hostage_modules}/HoSTage.vst3/Contents/${hostage_arch}-win/$<0:>")
else()
    set_target_properties (HoSTage_vst3 PROPERTIES SUFFIX ".so" LIBRARY_OUTPUT_DIRECTORY "${hostage_modules}/HoSTage.vst3/Contents/${hostage_arch}-linux/$<0:>")
    foreach (format IN ITEMS clap vst3)
        # Only the entry points are for the DAW to see; the rest stays out of its other plug-ins' way.
        target_link_options (HoSTage_${format} PRIVATE "LINKER:--version-script=${CMAKE_CURRENT_LIST_DIR}/plugin-exports.map")
    endforeach()
endif()
