# BuzzRigGlitch — Glitch / Stutter / Laser satellite (v3 stage 17). DSP core: src/buzzrig/dsp/GlitchCore.h
# (not yet connected to BuzzRig). Codes: manufacturer BzOt, plugin BzGl. No host copy until verified.
juce_add_plugin(BuzzRigGlitch
    COMPANY_NAME "BuzzOuter"
    PLUGIN_MANUFACTURER_CODE BzOt
    PLUGIN_CODE BzGl
    BUNDLE_ID "com.BuzzOuter.BuzzRigGlitch"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "BuzzRig Glitch"
    AU_MAIN_TYPE kAudioUnitType_Effect
)

target_sources(BuzzRigGlitch PRIVATE src/satellite/GlitchSatellitePlugin.cpp)
target_include_directories(BuzzRigGlitch PRIVATE src)
target_compile_definitions(BuzzRigGlitch PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
)
target_link_libraries(BuzzRigGlitch PRIVATE
    buzzrig_card_params
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

add_executable(buzzrig_glitch_satellite_test tests/buzzrig_glitch_satellite_test.cpp)
target_include_directories(buzzrig_glitch_satellite_test PRIVATE src)
target_compile_definitions(buzzrig_glitch_satellite_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_glitch_satellite_test PRIVATE
    buzzrig_card_params
    juce::juce_audio_utils
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
