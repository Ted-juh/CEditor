# The service (its eight parts) as one library, and the HoSTage program: its window (hostage_shell)
# on that library. Named range_zz_ so the glob includes it after every range_<n>.cmake.
set (HOSTAGE_SERVICE_OBJECTS)
foreach (n RANGE 1 8)
    if (TARGET hostage_range_${n})
        list (APPEND HOSTAGE_SERVICE_OBJECTS $<TARGET_OBJECTS:hostage_range_${n}>)
    endif()
endforeach()
add_library (hostage_service STATIC ${HOSTAGE_SERVICE_OBJECTS})
target_link_libraries (hostage_service PUBLIC hostage_core)
# A range's own links do not travel with its objects: the service's system libraries go here.
if (WIN32)
    target_link_libraries (hostage_service PUBLIC ws2_32)
endif()

add_executable (HoSTage WIN32 MACOSX_BUNDLE $<TARGET_OBJECTS:hostage_shell>)
target_link_libraries (HoSTage PRIVATE hostage_service hostage_window hostage_tempo_sync)
# A release names the public key HoSTage's licence keys are checked against: the short key
# ("ED1. ...") from LicenceTool keypair --short, and any RSA key, with a ';' between them
# (docs/selling.md). Without it, HoSTage reads the key and product id from its Host Project.
set (HOSTAGE_LICENCE_PUBLIC_KEY "" CACHE STRING "The public key HoSTage's licence keys are checked against")
if (HOSTAGE_LICENCE_PUBLIC_KEY)
    string (REPLACE "\n" "\\n" _hostage_key "${HOSTAGE_LICENCE_PUBLIC_KEY}")
    string (REPLACE "\"" "\\\"" _hostage_key "${_hostage_key}")
    # A key of both kinds has a ';' in it, which CMake would split into two definitions.
    string (REPLACE ";" "\\;" _hostage_key "${_hostage_key}")
    target_compile_definitions (hostage_shell PRIVATE "HOSTAGE_LICENCE_PUBLIC_KEY=\"${_hostage_key}\"")
endif()
if (MSVC)
    # main(), not WinMain(), in a program without a console window: MinGW accepts that, MSVC's
    # linker needs to be told where to start (as CONspire, INFOrmant and the rest do).
    target_link_options (HoSTage PRIVATE /ENTRY:mainCRTStartup)
endif()
if (TARGET hostage_pipewire)
    target_link_libraries (HoSTage PRIVATE hostage_pipewire)
    target_compile_definitions (hostage_shell PRIVATE HOSTAGE_PIPEWIRE_LISTEN=1)
endif()

# The CTRL49 test drives the broker against the real service.
if (TARGET HoSTageCtrl49Tests)
    target_link_libraries (HoSTageCtrl49Tests PRIVATE hostage_service)
endif()

# What the program reads from beside itself, copied there after each build: the hardware catalogue
# the synth discovery reads (HostService_5.cpp, "Hardware instruments"): a profile and its panel for each synth.
set (HOSTAGE_CE_ROOT "${CMAKE_CURRENT_LIST_DIR}/../..")
set (hostage_resources "$<TARGET_FILE_DIR:HoSTage>")
if (APPLE)
    set (hostage_resources "$<TARGET_BUNDLE_CONTENT_DIR:HoSTage>/Resources")
    foreach (helper IN ITEMS HoSTagePluginScanner HoSTagePluginWorker)
        add_dependencies (HoSTage ${helper})
        set_property (TARGET HoSTage APPEND PROPERTY LINK_DEPENDS "$<TARGET_FILE:${helper}>")
        add_custom_command (TARGET HoSTage POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:${helper}>" "$<TARGET_FILE_DIR:HoSTage>"
            VERBATIM)
    endforeach()
endif()
set (HOSTAGE_CATALOG "${hostage_resources}/Hardware instruments")
add_custom_command (TARGET HoSTage POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${HOSTAGE_CATALOG}"
    VERBATIM)
foreach (instrument IN ITEMS "roland-sh-201|Roland SH-201" "roland-gaia-sh01|Roland GAIA SH-01" "yamaha-an1x-dpd|Yamaha AN1x")
    string (REPLACE "|" ";" instrument "${instrument}")
    list (GET instrument 0 profile)
    list (GET instrument 1 panel)
    add_custom_command (TARGET HoSTage POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${HOSTAGE_CE_ROOT}/profiles/test/${profile}.mo-device.json" "${HOSTAGE_CATALOG}/${profile}.mo-device.json"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${HOSTAGE_CE_ROOT}/panels/${panel}.conspire" "${HOSTAGE_CATALOG}/${profile}.conspire"
        VERBATIM)
endforeach()

# Every third-party component in HoSTage and the worker and scanner beside it, in one notices
# file beside the program (CE/cmake/ThirdPartyNotices.cmake).
include ("${HOSTAGE_CE_ROOT}/cmake/ThirdPartyNotices.cmake")
conspire_third_party_notices (NAME HoSTage TARGETS HoSTage ALSO HoSTagePluginWorker HoSTagePluginScanner
                              DESTINATIONS "${hostage_resources}")

# The sold HoSTage's licence: a fixed product id and a built-in key, the same on every install.
if (HOSTAGE_TESTS)
    add_executable (HoSTageLicenceTests "${CMAKE_CURRENT_LIST_DIR}/../tests/LicenceWorks.cpp")
    target_link_libraries (HoSTageLicenceTests PRIVATE hostage_service)
    add_test (NAME HoSTageLicence COMMAND HoSTageLicenceTests)
endif()
