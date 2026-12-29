# Root build only. Give the standalone a real document without turning the
# separate one-knob plug-in probe (and its tests) into a baked plug-in.
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/MacBundle.cmake")
function(ce_suite_player)
    find_program(node_executable node REQUIRED)
    set(ce "${CMAKE_CURRENT_SOURCE_DIR}/CE")
    set(probe "${ce}/plugin-probe")
    set(scripts "${CMAKE_CURRENT_SOURCE_DIR}/tools/scripts")
    set(dist "${ce}/web/dist")
    set(input "${ce}/qa/QA-08-export.conspire")
    set(payload "${CMAKE_CURRENT_BINARY_DIR}/QA08.conspire")
    file(GLOB_RECURSE web CONFIGURE_DEPENDS "${dist}/*")
    file(GLOB profiles CONFIGURE_DEPENDS "${ce}/profiles/test/*.mo-device.json")
    add_custom_command(OUTPUT "${payload}"
        COMMAND "${node_executable}" "${scripts}/prepare-export-panel.mjs" "${input}" "${payload}"
        DEPENDS "${input}" "${scripts}/prepare-export-panel.mjs" "${scripts}/lib/exportDocument.mjs"
                "${scripts}/lib/playerData.mjs" VERBATIM)
    add_custom_command(OUTPUT SuitePanel.cpp
        COMMAND "${node_executable}" "${probe}/cmake/embed.mjs" "${payload}" SuitePanel.cpp
                org.conspire.panel.71613038 QA08 "${ce}/profiles/test" "Modus Operandi" 1.0.0
        DEPENDS "${payload}" ${profiles} "${probe}/cmake/embed.mjs" "${scripts}/lib/playerData.mjs" VERBATIM)
    add_custom_command(OUTPUT SuiteWeb.cpp
        COMMAND "${node_executable}" "${probe}/cmake/player-web.mjs" "${dist}" SuiteWeb.cpp
        DEPENDS ${web} "${probe}/cmake/player-web.mjs" "${probe}/web/player-bridge.js"
                "${ce}/web/scripts/embed-web.mjs" VERBATIM)
    add_executable(PanelPlayer MACOSX_BUNDLE "${probe}/src/Standalone.cpp" SuitePanel.cpp SuiteWeb.cpp)
    if(NOT TARGET ce_window)
        add_subdirectory("${ce}/core/window" ce_window)
    endif()
    target_link_libraries(PanelPlayer PRIVATE ce_window conspire_device_profile cm_midi)
    ce_mac_bundle(PanelPlayer org.conspire.panel.71613038.player)
    include("${ce}/cmake/ThirdPartyNotices.cmake")
    conspire_third_party_notices(NAME PanelPlayer
        TITLE "The CONspire panel player (VST3, CLAP, LV2, Audio Unit and standalone)"
        TARGETS PanelPlayer COMPONENTS vst3sdk clap lv2)
endfunction()
ce_suite_player()
