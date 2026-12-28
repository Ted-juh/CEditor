# Range 7 of the service (PORTING.md, "The ranges"): old lines 22496–26790 — performance recording
# and replay through buildStatePayload.
add_library (hostage_range_7 OBJECT src/HostService_7.cpp)
target_link_libraries (hostage_range_7 PRIVATE hostage_core)
