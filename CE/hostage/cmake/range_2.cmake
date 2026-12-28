# Range 2 of the service (PORTING.md, "The ranges"): handleCommand's groups E, F and G.
add_library (hostage_range_2 OBJECT src/HostService_2.cpp)
target_link_libraries (hostage_range_2 PRIVATE hostage_core)
