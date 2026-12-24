# Third-party notices in every plugin bundle and in every interface (v3 card 24-notices).
# Include after all plugin targets, in the same directory. Every target made by juce_add_plugin is found by itself, so a
# new plugin or format cannot be left without the text.

# Contents/Resources/THIRD_PARTY_NOTICES.md of one bundle. The generator copies it as a part of the bundle, before the
# link step and so before every POST_BUILD step of JUCE (signature, copy to the plug-in folders).
function(buzzrig_bundle_notices bundle)
    set(notices "${CMAKE_CURRENT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md")
    target_sources(${bundle} PRIVATE "${notices}")
    set_source_files_properties("${notices}" PROPERTIES HEADER_FILE_ONLY TRUE MACOSX_PACKAGE_LOCATION Resources)
endfunction()

get_property(notices_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(plugin IN LISTS notices_targets)
    get_target_property(bundles ${plugin} JUCE_ACTIVE_PLUGIN_TARGETS)
    if(bundles)
        target_link_libraries(${plugin} PRIVATE BuzzRigNotices)
        foreach(bundle IN LISTS bundles)
            buzzrig_bundle_notices(${bundle})
        endforeach()
    endif()
endforeach()

# Tests that compile a satellite editor from its headers.
foreach(test IN ITEMS chug_satellite gate_satellite glitch_satellite grind_satellite multivoicer radio_satellite
                      shimmer_satellite synth transpose_satellite transpose_parity integration_ui old_names voice_edit)
    target_link_libraries(buzzrig_${test}_test PRIVATE BuzzRigNotices)
endforeach()

# The button and the panel in the real editors: BuzzRig with the nine satellites, and PolyShift in its own process.
foreach(pair IN ITEMS "buzzrig_notices_ui_test;BuzzRig" "polyshift_notices_ui_test;PolyShift")
    list(GET pair 0 test)
    list(GET pair 1 plugin)
    add_executable(${test} tests/buzzrig_notices_ui_test.cpp)
    target_include_directories(${test} PRIVATE $<TARGET_PROPERTY:${plugin},INCLUDE_DIRECTORIES>)
    target_compile_definitions(${test} PRIVATE
        $<TARGET_PROPERTY:${plugin},COMPILE_DEFINITIONS>
        NOTICES_FILE="${CMAKE_CURRENT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md")
    target_link_libraries(${test} PRIVATE
        ${plugin}
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
endforeach()
target_compile_definitions(polyshift_notices_ui_test PRIVATE NOTICES_TEST_POLYSHIFT=1)
target_link_libraries(buzzrig_notices_ui_test PRIVATE buzzrig_card_params)
