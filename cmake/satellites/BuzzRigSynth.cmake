# BuzzRigSynth - Guitar Synth // Overlord satellite plugin (v3 stage 19). DSP core: src/buzzrig/dsp/GuitarSynth.h.
# AU type is aumf (effect with MIDI input). COPY_PLUGIN_AFTER_BUILD is FALSE until verified in a host.
juce_add_plugin(BuzzRigSynth
    COMPANY_NAME "BuzzOuter"
    PLUGIN_MANUFACTURER_CODE BzOt
    PLUGIN_CODE BzSy
    BUNDLE_ID "com.BuzzOuter.BuzzRigSynth"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    MICROPHONE_PERMISSION_ENABLED TRUE
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "BuzzRig Synth"
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
)

target_sources(BuzzRigSynth PRIVATE src/satellite/SynthSatellitePlugin.cpp)
target_include_directories(BuzzRigSynth PRIVATE src)
target_compile_definitions(BuzzRigSynth PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
)
target_link_libraries(BuzzRigSynth PRIVATE
    buzzrig_card_params
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Core + processor + editor tests, including the audio Poly chord evaluation.
add_executable(buzzrig_synth_test tests/buzzrig_synth_test.cpp)
target_include_directories(buzzrig_synth_test PRIVATE src)
target_compile_definitions(buzzrig_synth_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_synth_test PRIVATE
    buzzrig_card_params
    juce::juce_audio_utils
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
