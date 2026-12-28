# MacDialogs.cmake — the macOS half of src/Platform.h: src/PlatformMac.mm, AppKit's open and save
# panels and alerts, in Objective-C++ with ARC. Every program that takes CONspire's dialogs
# (src/Platform.cpp) includes this at its CMakeLists' top level, where enable_language has to be,
# and calls conspire_mac_dialogs (<the target that lists Platform.cpp>). Off Apple it adds nothing.

if (APPLE)
    enable_language (OBJCXX)
    if (NOT CMAKE_OBJCXX_STANDARD)
        set (CMAKE_OBJCXX_STANDARD 20)
        set (CMAKE_OBJCXX_STANDARD_REQUIRED ON)
    endif()
endif()

set (CONSPIRE_MAC_DIALOGS_SOURCE "${CMAKE_CURRENT_LIST_DIR}/../src/PlatformMac.mm")

function (conspire_mac_dialogs target)
    if (NOT APPLE)
        return()
    endif()
    target_sources (${target} PRIVATE "${CONSPIRE_MAC_DIALOGS_SOURCE}")
    set_source_files_properties ("${CONSPIRE_MAC_DIALOGS_SOURCE}" PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries (${target} PUBLIC "-framework AppKit")
endfunction()
