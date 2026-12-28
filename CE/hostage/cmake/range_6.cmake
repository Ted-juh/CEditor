# The service's sixth part (PORTING.md, "The ranges"): the library, the catalogue, rack captures,
# preset audition, sound comparison, soundcheck, surface pages and the capture helpers, through
# cancelGestureRecording.
add_library (hostage_range_6 OBJECT src/HostService_6.cpp)
target_link_libraries (hostage_range_6 PRIVATE hostage_core)
