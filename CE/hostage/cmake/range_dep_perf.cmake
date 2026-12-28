# The performance system (CE/core/perf, cp_perf): the engine, the transport, the part MIDI chain,
# MIDI backing, the capture journal, the clock output and practice mode, with no framework. It
# plugs into the rack through cp/RackStages.h (conspire::perf::attachToRack). The rack is already
# here, so the library's own CMake does not add it again.
if (NOT TARGET cp_perf)
    set (CP_PERF_TESTS OFF CACHE BOOL "" FORCE)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/perf" cp_perf)
endif()
target_link_libraries (hostage_core PUBLIC cp_perf)
