# BuzzRigShimmer — Shimmer & Freeze satellite plugin (v3 stage 14). Same FdnShimmerReverb as BuzzRig.
# Codes: manufacturer BzOt, plugin BzSh. No COPY_PLUGIN_AFTER_BUILD until verified in a host. CLAP not wired.
juce_add_plugin(BuzzRigShimmer
    COMPANY_NAME "BuzzOuter"
    PLUGIN_MANUFACTURER_CODE BzOt
    PLUGIN_CODE BzSh
    BUNDLE_ID "com.BuzzOuter.BuzzRigShimmer"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "BuzzRig Shimmer"
    AU_MAIN_TYPE kAudioUnitType_Effect
)

target_sources(BuzzRigShimmer PRIVATE
    src/satellite/ShimmerSatelliteProcessor.h
    src/satellite/ShimmerSatelliteEditor.h
    src/satellite/ShimmerSatellitePlugin.cpp
    src/buzzrig/dsp/ReverbEngine.cpp
)
target_include_directories(BuzzRigShimmer PRIVATE src src/buzzrig)
target_compile_definitions(BuzzRigShimmer PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
)
target_link_libraries(BuzzRigShimmer PRIVATE
    buzzrig_card_params
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# The test links BuzzRig's shared code (which already holds ReverbEngine.cpp) for the bit comparison.
add_executable(buzzrig_shimmer_satellite_test tests/buzzrig_shimmer_satellite_test.cpp)
target_include_directories(buzzrig_shimmer_satellite_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES> src)
target_compile_definitions(buzzrig_shimmer_satellite_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_shimmer_satellite_test PRIVATE
    BuzzRig
    buzzrig_card_params
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
