# BuzzRig Multivoicer satellite (v3 stage 20). Core: src/buzzrig/dsp/Multivoicer.h (header only).
# Codes: manufacturer BzOt, plugin BzMv. MusicEffect so hosts route MIDI to the AU.
# COPY_PLUGIN_AFTER_BUILD is FALSE until the satellite is verified in a host. CLAP is not wired yet.
juce_add_plugin(BuzzRigMultivoicer
    COMPANY_NAME "BuzzOuter"
    PLUGIN_MANUFACTURER_CODE BzOt
    PLUGIN_CODE BzMv
    BUNDLE_ID "com.BuzzOuter.BuzzRigMultivoicer"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "BuzzRig Multivoicer"
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
)

target_sources(BuzzRigMultivoicer PRIVATE src/satellite/MultivoicerSatellitePlugin.cpp)
target_include_directories(BuzzRigMultivoicer PRIVATE src)
target_compile_definitions(BuzzRigMultivoicer PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
)
target_link_libraries(BuzzRigMultivoicer PRIVATE
    polypitch_dsp
    buzzrig_card_params
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

add_executable(buzzrig_multivoicer_test tests/buzzrig_multivoicer_test.cpp)
target_include_directories(buzzrig_multivoicer_test PRIVATE src)
target_compile_definitions(buzzrig_multivoicer_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_multivoicer_test PRIVATE
    polypitch_dsp
    buzzrig_card_params
    juce::juce_audio_utils
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Own interval, level, panorama and switch of each voice (v3 20-voice-edit): core, stage and satellite.
add_executable(buzzrig_voice_edit_test tests/buzzrig_voice_edit_test.cpp)
target_include_directories(buzzrig_voice_edit_test PRIVATE src)
target_compile_definitions(buzzrig_voice_edit_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_voice_edit_test PRIVATE
    polypitch_dsp
    buzzrig_card_params
    juce::juce_audio_utils
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
