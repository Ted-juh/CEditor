# Range 1 of the service (PORTING.md, "The ranges"): HostService_1.cpp.
#
# The Stage Lock list and the performance command catalogue are the page's JSON files
# (CE/shared/); range 1 is the only part that reads them, so its header is made here, as the root
# build made one from the same files.
set (HOSTAGE_SHARED_DIR "${CMAKE_CURRENT_LIST_DIR}/../../shared")
set_property (DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
              "${HOSTAGE_SHARED_DIR}/stageSafeCommands.json" "${HOSTAGE_SHARED_DIR}/performanceCommands.json")
file (READ "${HOSTAGE_SHARED_DIR}/stageSafeCommands.json" HOSTAGE_STAGE_COMMANDS)
string (JSON HOSTAGE_COMMAND_COUNT LENGTH "${HOSTAGE_STAGE_COMMANDS}")
math (EXPR HOSTAGE_LAST_COMMAND "${HOSTAGE_COMMAND_COUNT} - 1")
set (HOSTAGE_STAGE_COMMAND_NAMES "")
foreach (index RANGE 0 ${HOSTAGE_LAST_COMMAND})
    string (JSON command GET "${HOSTAGE_STAGE_COMMANDS}" ${index})
    string (APPEND HOSTAGE_STAGE_COMMAND_NAMES "        \"${command}\",\n")
endforeach()
file (READ "${HOSTAGE_SHARED_DIR}/performanceCommands.json" HOSTAGE_PERFORMANCE_COMMANDS)
configure_file ("${CMAKE_CURRENT_LIST_DIR}/HostCommands.h.in" "${CMAKE_CURRENT_BINARY_DIR}/range_1/HostCommands.h" @ONLY)

# Our own picture reader (CE/core/image): setPluginArtwork reads the chosen PNG, JPEG or GIF.
# On hostage_core, as the range objects end up in hostage_service, which links hostage_core.
if (NOT TARGET ce_image)
    set (CE_IMAGE_TESTS OFF CACHE BOOL "" FORCE)
    add_subdirectory ("${CMAKE_CURRENT_SOURCE_DIR}/../core/image" ce_image)
endif()
target_link_libraries (hostage_core PUBLIC ce_image)

add_library (hostage_range_1 OBJECT src/HostService_1.cpp)
target_include_directories (hostage_range_1 PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/range_1")
target_link_libraries (hostage_range_1 PRIVATE hostage_core)
if (WIN32)
    # setTabletRemote asks a socket for this computer's address (localNetworkAddress).
    target_link_libraries (hostage_range_1 PRIVATE ws2_32)
endif()
