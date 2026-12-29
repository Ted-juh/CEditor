# Tempo sync on the local network, compatible with Link apps: our own code (src/sync), written in a
# clean room from a description of the protocol worked out from captured packets
# (CLEAN-ROOM/link-protocol.md on the hub). On Linux, the PipeWire listen device.
if (NOT TARGET hostage_tempo_sync)
    add_library (hostage_tempo_sync STATIC "${CMAKE_CURRENT_LIST_DIR}/../src/sync/TempoWire.cpp"
                                     "${CMAKE_CURRENT_LIST_DIR}/../src/sync/TempoSync.cpp")
    target_include_directories (hostage_tempo_sync PUBLIC "${CMAKE_CURRENT_LIST_DIR}/../src")
    target_link_libraries (hostage_tempo_sync PRIVATE cp_perf Threads::Threads)
    if (WIN32)
        target_link_libraries (hostage_tempo_sync PRIVATE ws2_32 iphlpapi)
    endif()
endif()

if (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT TARGET hostage_pipewire)
    find_package (PkgConfig REQUIRED)
    pkg_check_modules (HOSTAGE_PIPEWIRE REQUIRED IMPORTED_TARGET libpipewire-0.3)
    add_library (hostage_pipewire STATIC "${CMAKE_CURRENT_LIST_DIR}/../src/PipeWireListen.cpp")
    target_link_libraries (hostage_pipewire PUBLIC PkgConfig::HOSTAGE_PIPEWIRE)
    target_include_directories (hostage_pipewire PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../src")
    target_link_libraries (hostage_pipewire PRIVATE hostage_core)
endif()
