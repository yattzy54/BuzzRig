# BuzzRigGate — Gate / Key-Input satellite (v3 stage 08-gate-satellite). DSP: header-only buzzrig/dsp/KeyGate.h,
# shared with BuzzRig's Studio Gate. Included from the root CMakeLists.txt after the BuzzRig targets.
juce_add_plugin(BuzzRigGate
    COMPANY_NAME "BuzzOuter"
    PLUGIN_MANUFACTURER_CODE BzOt
    PLUGIN_CODE BzGt
    BUNDLE_ID "com.BuzzOuter.BuzzRigGate"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    MICROPHONE_PERMISSION_ENABLED TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "BuzzRig Gate"
    AU_MAIN_TYPE kAudioUnitType_Effect
)

target_sources(BuzzRigGate PRIVATE src/satellite/GateSatellitePlugin.cpp)
target_include_directories(BuzzRigGate PRIVATE src src/buzzrig)
target_compile_definitions(BuzzRigGate PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
)
target_link_libraries(BuzzRigGate PRIVATE
    buzzrig_card_params
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Links BuzzRig only for the output comparison with its Studio Gate.
add_executable(buzzrig_gate_satellite_test tests/buzzrig_gate_satellite_test.cpp)
target_include_directories(buzzrig_gate_satellite_test PRIVATE $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_gate_satellite_test PRIVATE $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_gate_satellite_test PRIVATE
    BuzzRig
    buzzrig_card_params
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
