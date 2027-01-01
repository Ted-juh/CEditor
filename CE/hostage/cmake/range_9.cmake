# Range 9 of the service: not ported. Opening and saving the rack, the songs and their pieces; a song as a file.
add_library (hostage_range_9 OBJECT src/HostService_9.cpp src/HostService_10.cpp src/HostService_11.cpp)
target_link_libraries (hostage_range_9 PRIVATE hostage_core)
