# A baked instrument uses the same four-character codes as the editor preview.
set(PANEL_AU_SUBTYPE "" CACHE STRING "Panel AU subtype")
set(PANEL_AU_MANUFACTURER "" CACHE STRING "Panel AU manufacturer")
set(au_contents "${CMAKE_BINARY_DIR}/plugins/${PANEL_NAME}.component/Contents")
target_compile_definitions(probe-core PRIVATE PANEL_AU=1)
add_library(PanelAU MODULE src/AudioUnit.cpp src/AuCocoa.mm)
set_source_files_properties(src/AuCocoa.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
string(SHA256 au_class "${PANEL_ID}")
target_compile_definitions(PanelAU PRIVATE PanelView=CEView_${au_class} PanelViewFactory=CEFactory_${au_class})
target_link_libraries(PanelAU PRIVATE probe-core "-framework AudioUnit" "-framework AudioToolbox" "-framework CoreFoundation")
set_target_properties(PanelAU PROPERTIES PREFIX "" SUFFIX ""
    LIBRARY_OUTPUT_DIRECTORY "${au_contents}/MacOS/$<0:>")
set(au_writer "${CMAKE_CURRENT_SOURCE_DIR}/cmake/au-plist.mjs")
set_property(TARGET PanelAU APPEND PROPERTY LINK_DEPENDS "${au_writer}")
add_custom_command(TARGET PanelAU POST_BUILD
    COMMAND "${NODE}" "${au_writer}" "${au_contents}/Info.plist" "${PANEL_ID}" "${PANEL_NAME}"
            "${PANEL_VENDOR}" "${PANEL_VERSION}" "${PANEL_AU_SUBTYPE}" "${PANEL_AU_MANUFACTURER}"
    COMMAND codesign --force --sign - "${CMAKE_BINARY_DIR}/plugins/${PANEL_NAME}.component"
    VERBATIM)
