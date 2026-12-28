# Range 8 of the service (PORTING.md, "The ranges"): old lines 26791-30238, from the surface
# transport to the scan paths.
add_library (hostage_range_8 OBJECT src/HostService_8.cpp)
target_link_libraries (hostage_range_8 PRIVATE hostage_core)
