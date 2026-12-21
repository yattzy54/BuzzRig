# BuzzRigRadio — Radio / Lo-Fi satellite (v3 stage 15). Shared DSP core buzzrig/dsp/RadioLoFi.h (header only),
# parameters from card/modules/RadioDesc.h. Codes: manufacturer BzOt, plugin BzRd. No CLAP yet; not installed
# into the system (COPY_PLUGIN_AFTER_BUILD FALSE) until verified in a host.
juce_add_plugin(BuzzRigRadio
    COMPANY_NAME "BuzzOuter"
    PLUGIN_MANUFACTURER_CODE BzOt
    PLUGIN_CODE BzRd
    BUNDLE_ID "com.BuzzOuter.BuzzRigRadio"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "BuzzRig Radio"
    AU_MAIN_TYPE kAudioUnitType_Effect
)

target_sources(BuzzRigRadio PRIVATE src/satellite/RadioSatellitePlugin.cpp)
target_include_directories(BuzzRigRadio PRIVATE src)
target_compile_definitions(BuzzRigRadio PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(BuzzRigRadio PRIVATE
    buzzrig_card_params
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

add_executable(buzzrig_radio_satellite_test tests/buzzrig_radio_satellite_test.cpp)
target_include_directories(buzzrig_radio_satellite_test PRIVATE src)
target_compile_definitions(buzzrig_radio_satellite_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_radio_satellite_test PRIVATE
    buzzrig_card_params
    juce::juce_audio_utils
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
