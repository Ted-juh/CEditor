# The HoSTage program: its window (hostage_shell) and the service's eight parts, on hostage_core.
# Named range_zz_ so the glob includes it after every range_<n>.cmake.
set (HOSTAGE_PROGRAM_OBJECTS $<TARGET_OBJECTS:hostage_shell>)
foreach (n RANGE 1 8)
    if (TARGET hostage_range_${n})
        list (APPEND HOSTAGE_PROGRAM_OBJECTS $<TARGET_OBJECTS:hostage_range_${n}>)
    endif()
endforeach()
add_executable (HoSTage WIN32 ${HOSTAGE_PROGRAM_OBJECTS})
target_link_libraries (HoSTage PRIVATE hostage_core hostage_choc)
