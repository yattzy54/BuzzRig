# BuzzRigTranspose — Transpose satellite (v3 stage 09). Included from the root CMakeLists.txt.
# Codes: manufacturer BzOt, plugin BzTr. PolyShift (PShf) is a separate, unchanged plugin.
juce_add_plugin(BuzzRigTranspose
    COMPANY_NAME "BuzzOuter"
    PLUGIN_MANUFACTURER_CODE BzOt
    PLUGIN_CODE BzTr
    BUNDLE_ID "com.BuzzOuter.BuzzRigTranspose"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "BuzzRig Transpose"
    AU_MAIN_TYPE kAudioUnitType_Effect
)

target_sources(BuzzRigTranspose PRIVATE
    src/buzzrig/dsp/TransposeModule.h
    src/card/modules/TransposeDesc.h
    src/satellite/TransposeSatelliteProcessor.h
    src/satellite/TransposeSatelliteEditor.h
    src/satellite/TransposeSatellitePlugin.cpp
)
target_include_directories(BuzzRigTranspose PRIVATE src)
target_compile_definitions(BuzzRigTranspose PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
)
target_link_libraries(BuzzRigTranspose PRIVATE
    polypitch_dsp
    buzzrig_card_params
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Parameters / state / JSON / PDC / bypass / editor / allocations / M4 (no BuzzRig dependency).
add_executable(buzzrig_transpose_satellite_test tests/buzzrig_transpose_satellite_test.cpp)
target_include_directories(buzzrig_transpose_satellite_test PRIVATE src)
target_compile_definitions(buzzrig_transpose_satellite_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_transpose_satellite_test PRIVATE
    polypitch_dsp
    buzzrig_card_params
    juce::juce_audio_utils
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Bit comparison with the Transpose stage of the full BuzzRigProcessor.
add_executable(buzzrig_transpose_parity_test tests/buzzrig_transpose_parity_test.cpp)
target_include_directories(buzzrig_transpose_parity_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_transpose_parity_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_transpose_parity_test PRIVATE
    BuzzRig
    buzzrig_card_params
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# 09-switch: Live <-> HQ without a hole, satellite and BuzzRig.
add_executable(buzzrig_transpose_switch_test tests/buzzrig_transpose_switch_test.cpp)
target_include_directories(buzzrig_transpose_switch_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_transpose_switch_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_transpose_switch_test PRIVATE
    BuzzRig
    buzzrig_card_params
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
