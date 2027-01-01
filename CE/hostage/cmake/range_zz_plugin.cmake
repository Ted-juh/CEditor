# HoSTage as a plug-in in a DAW (plugin/Plugin.cpp): a CLAP, the VST3 through our own adapter in
# CE/plugin-probe, and the LV2 through plugin/Lv2.cpp. Small modules: HoSTage's own program does the playing (src/DawLink.h).
#   <build>/plugins/HoSTage/HoSTage.clap
#   <build>/plugins/HoSTage/HoSTage.vst3/Contents/<arch>-win|linux/HoSTage.vst3|so
#   <build>/plugins/HoSTage/HoSTage.lv2/HoSTage.dll|so, with its two .ttl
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
add_library (HoSTage_lv2 MODULE $<TARGET_OBJECTS:hostage_daw> plugin/Lv2.cpp)
target_include_directories (HoSTage_lv2 PRIVATE "${HOSTAGE_ADAPTER}/.." "${HOSTAGE_THIRDPARTY}/lv2/include" "${HOSTAGE_THIRDPARTY}/clap/include")
if (NOT WIN32)
    find_package (X11 REQUIRED)
    target_include_directories (HoSTage_lv2 PRIVATE ${X11_INCLUDE_DIR})
    target_link_libraries (HoSTage_lv2 PRIVATE ${X11_LIBRARIES})
endif()
foreach (format IN ITEMS clap vst3 lv2)
    target_link_libraries (HoSTage_${format} PRIVATE hostage_core Threads::Threads ${CMAKE_DL_LIBS})
    # A folder each for the import library MSVC writes, or the two links fight over one file (LNK1104).
    set_target_properties (HoSTage_${format} PROPERTIES PREFIX "" OUTPUT_NAME HoSTage SUFFIX ".${format}"
        ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/implib/${format}/$<0:>"
        LIBRARY_OUTPUT_DIRECTORY "${hostage_modules}/$<0:>")
    add_dependencies (HoSTage_${format} HoSTage)
endforeach()
set_target_properties (HoSTage_lv2 PROPERTIES SUFFIX "${CMAKE_SHARED_LIBRARY_SUFFIX}" LIBRARY_OUTPUT_DIRECTORY "${hostage_modules}/HoSTage.lv2/$<0:>")
if (WIN32)
    set_target_properties (HoSTage_vst3 PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${hostage_modules}/HoSTage.vst3/Contents/${hostage_arch}-win/$<0:>")
else()
    set_target_properties (HoSTage_vst3 PROPERTIES SUFFIX ".so" LIBRARY_OUTPUT_DIRECTORY "${hostage_modules}/HoSTage.vst3/Contents/${hostage_arch}-linux/$<0:>")
    foreach (format IN ITEMS clap vst3 lv2)
        # Only the entry points are for the DAW to see; the rest stays out of its other plug-ins' way.
        target_link_options (HoSTage_${format} PRIVATE "LINKER:--version-script=${CMAKE_CURRENT_LIST_DIR}/plugin-exports.map")
    endforeach()
endif()

# What an LV2 host reads before it loads anything. The ports are in the order of `Port` in plugin/Lv2.cpp.
set (hostage_ports "")
set (hostage_port_index 0)
macro (hostage_port types symbol name)
    if (hostage_ports)
        string (APPEND hostage_ports ", ")
    endif()
    string (APPEND hostage_ports "[\n        a ${types} ;\n        lv2:index ${hostage_port_index} ; lv2:symbol \"${symbol}\" ; lv2:name \"${name}\"${ARGN}\n    ]")
    math (EXPR hostage_port_index "${hostage_port_index} + 1")
endmacro()
foreach (side IN ITEMS Left Right)
    string (TOLOWER "${side}" key)
    hostage_port ("lv2:InputPort, lv2:AudioPort" "live_in_${key}" "Live Input ${side}" " ; lv2:portProperty lv2:connectionOptional")
endforeach()
hostage_port ("lv2:OutputPort, lv2:AudioPort" "out_1" "Output Left")
hostage_port ("lv2:OutputPort, lv2:AudioPort" "out_2" "Output Right")
foreach (channel RANGE 3 8)
    hostage_port ("lv2:OutputPort, lv2:AudioPort" "out_${channel}" "Out ${channel}" " ; lv2:portProperty lv2:connectionOptional")
endforeach()
hostage_port ("lv2:InputPort, atom:AtomPort" "events" "MIDI In" " ; lv2:designation lv2:control ;
        atom:bufferType atom:Sequence ; atom:supports midi:MidiEvent, time:Position ; rsz:minimumSize 65536")
hostage_port ("lv2:OutputPort, atom:AtomPort" "notify" "Notify" " ; lv2:portProperty lv2:connectionOptional ;
        atom:bufferType atom:Sequence ; atom:supports atom:Object")
hostage_port ("lv2:OutputPort, lv2:ControlPort" "latency" "Latency" " ; lv2:designation lv2:latency ;
        lv2:portProperty lv2:reportsLatency, lv2:integer, lv2:connectionOptional ; lv2:minimum 0 ; lv2:maximum 192000 ; lv2:default 0")
hostage_port ("lv2:InputPort, lv2:ControlPort" "freewheeling" "Free Wheeling" " ; lv2:designation lv2:freeWheeling ;
        lv2:portProperty lv2:toggled, lv2:connectionOptional ; lv2:minimum 0 ; lv2:maximum 1 ; lv2:default 0")
foreach (macro RANGE 1 16)
    hostage_port ("lv2:InputPort, lv2:ControlPort" "macro_${macro}" "Macro ${macro}" " ; lv2:minimum 0.0 ; lv2:maximum 1.0 ; lv2:default 0.0")
endforeach()
hostage_port ("lv2:InputPort, lv2:ControlPort" "scene" "Scene" " ; lv2:portProperty lv2:integer ;
        lv2:minimum 0 ; lv2:maximum 32 ; lv2:default 0 ; lv2:scalePoint [ rdfs:label \"None\" ; rdf:value 0 ]")
hostage_port ("lv2:InputPort, lv2:ControlPort" "master_level" "Master Level" " ; lv2:minimum 0.0 ; lv2:maximum 2.0 ; lv2:default 1.0")
set (HOSTAGE_LV2_PORTS "${hostage_ports}")
set (HOSTAGE_LV2_SUFFIX "${CMAKE_SHARED_LIBRARY_SUFFIX}")
if (WIN32)
    set (HOSTAGE_LV2_UI WindowsUI)
else()
    set (HOSTAGE_LV2_UI X11UI)
endif()
foreach (file IN ITEMS manifest hostage)
    configure_file ("plugin/${file}.ttl.in" "${hostage_modules}/HoSTage.lv2/${file}.ttl" @ONLY)
endforeach()
