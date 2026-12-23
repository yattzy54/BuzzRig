# BuzzRigGrind — BOOST // GRIND satellite (v3 stage 07) on the shared buzzrig/dsp/GrindPedal.h.
# 24-names: shown as "BuzzRig Grit". The codes and the bundle id keep the old name: hosts find the plugin by them.
# Codes: manufacturer BzOt, plugin BzGr. COPY_PLUGIN_AFTER_BUILD stays FALSE until verified in a host.
juce_add_plugin(BuzzRigGrind
    COMPANY_NAME "BuzzOuter"
    PLUGIN_MANUFACTURER_CODE BzOt
    PLUGIN_CODE BzGr
    BUNDLE_ID "com.BuzzOuter.BuzzRigGrind"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    MICROPHONE_PERMISSION_ENABLED TRUE
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "BuzzRig Grit"
    AU_MAIN_TYPE kAudioUnitType_Effect
)

target_sources(BuzzRigGrind PRIVATE src/satellite/GrindSatellitePlugin.cpp)
target_include_directories(BuzzRigGrind PRIVATE src src/buzzrig)
target_compile_definitions(BuzzRigGrind PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(BuzzRigGrind PRIVATE
    buzzrig_card_params
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Satellite test: links the BuzzRig shared code for the bit-exact comparison with the built-in Grind pedal.
add_executable(buzzrig_grind_satellite_test tests/buzzrig_grind_satellite_test.cpp)
target_include_directories(buzzrig_grind_satellite_test PRIVATE $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_grind_satellite_test PRIVATE $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_grind_satellite_test PRIVATE
    BuzzRig
    buzzrig_card_params
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
