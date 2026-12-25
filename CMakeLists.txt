cmake_minimum_required(VERSION 3.22)
project(PolyShift VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Minimum macOS deployment target")

enable_testing()

# OFF: BuzzRig and PolyShift bundles stay in the build directory, the installed plugins are not replaced.
option(BUZZRIG_COPY_PLUGINS "Copy the BuzzRig and PolyShift AU/VST3 to the user's plug-in folders after each build" ON)

# Add local JUCE 8
add_subdirectory(third_party/JUCE)

# Core DSP static library (shared by plugin, test suite, and CLI)
add_library(polypitch_dsp STATIC
    src/dsp/RealFFT.h
    src/dsp/AsymmetricWindow.h
    src/dsp/PolyPitchEngine.h
    src/dsp/PolyPitchEngine.cpp
    src/dsp/SplicePitchEngine.h
    src/dsp/SplicePitchEngine.cpp
)
target_include_directories(polypitch_dsp PUBLIC src)
if(APPLE)
    target_link_libraries(polypitch_dsp PUBLIC "-framework Accelerate")
endif()

# VST3 + AU Audio Plugin
juce_add_plugin(PolyShift
    COMPANY_NAME "BuzzOuter"
    PLUGIN_MANUFACTURER_CODE BzOt
    PLUGIN_CODE PShf
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD ${BUZZRIG_COPY_PLUGINS}
    FORMATS VST3 AU
    PRODUCT_NAME "PolyShift"
    AU_MAIN_TYPE kAudioUnitType_Effect
)

target_sources(PolyShift PRIVATE
    src/plugin/PluginProcessor.h
    src/plugin/PluginProcessor.cpp
    src/plugin/PluginEditor.h
    src/plugin/PluginEditor.cpp
)

target_compile_definitions(PolyShift PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
)

target_link_libraries(PolyShift PRIVATE
    polypitch_dsp
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)

# Objective DSP Verification Benchmark
add_executable(dsp_benchmark tests/dsp_benchmark.cpp)
target_link_libraries(dsp_benchmark PRIVATE polypitch_dsp)

# Standalone WAV Pitch Shifter CLI
add_executable(pitch_cli tests/pitch_cli.cpp)
target_link_libraries(pitch_cli PRIVATE polypitch_dsp)

# Low-latency time-domain engine CLI (plan stage 1N)
add_executable(splice_cli tests/splice_cli.cpp)
target_link_libraries(splice_cli PRIVATE polypitch_dsp)

# ============================================================================
# NeuralAmpModelerCore Static Library (NAM A1 + A2 Inference Engine)
# ============================================================================
set(NAM_CORE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/NeuralAmpModelerCore")
set(NAM_SRC "${NAM_CORE_DIR}/NAM")

add_library(nam_core STATIC
    ${NAM_SRC}/activations.cpp
    ${NAM_SRC}/container.cpp
    ${NAM_SRC}/conv1d.cpp
    ${NAM_SRC}/convnet.cpp
    ${NAM_SRC}/dsp.cpp
    ${NAM_SRC}/get_dsp.cpp
    ${NAM_SRC}/linear.cpp
    ${NAM_SRC}/lstm.cpp
    ${NAM_SRC}/nam_file.cpp
    ${NAM_SRC}/ring_buffer.cpp
    ${NAM_SRC}/sequential.cpp
    ${NAM_SRC}/standard/a2/model.cpp
    ${NAM_SRC}/util.cpp
    ${NAM_SRC}/wav.cpp
    ${NAM_SRC}/wavenet/model.cpp
    ${NAM_SRC}/wavenet/slimmable.cpp
)
target_include_directories(nam_core PUBLIC
    ${NAM_CORE_DIR}
    ${NAM_CORE_DIR}/Dependencies/eigen
    ${NAM_CORE_DIR}/Dependencies/nlohmann
)
target_compile_options(nam_core PRIVATE -fPIC -Wno-deprecated-declarations -Wno-unused-parameter)
# A missing field of a .nam becomes an exception instead of a read past the map (05-nam-bad-file). PUBLIC: the same
# json.hpp must mean the same thing in every file that includes it.
target_compile_options(nam_core PUBLIC
    "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include \"${CMAKE_CURRENT_SOURCE_DIR}/src/buzzrig/dsp/NamJsonGuard.h\">")
set_target_properties(nam_core PROPERTIES
    C_VISIBILITY_PRESET hidden
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN TRUE
)

# ============================================================================
# BuzzRig Embedded Assets (Industrial Hive seamless hex mesh texture)
# ============================================================================
# The grid of MicGrid (src/buzzrig/dsp/PositionalIr.h): six microphones, four places on the cone, six distances.
set(BUZZRIG_CAB_MIC_IRS)
foreach(mic SM57 e906 MD421 RE20 U87 RIBB)
    foreach(place 0 30 55 80)
        foreach(cm 1 3 6 12 20 30)
            list(APPEND BUZZRIG_CAB_MIC_IRS src/buzzrig/assets/cab-mics/${mic}-x${place}-d${cm}.wav)
        endforeach()
    endforeach()
endforeach()
juce_add_binary_data(BuzzRigAssets
    NAMESPACE buzzrig_assets
    HEADER_NAME BuzzRigAssets.h
    SOURCES
        src/buzzrig/assets/hive_hex_mesh.jpg
        src/buzzrig/assets/eq_header_badge.png
        src/buzzrig/assets/eq_rack_ear_l.png
        src/buzzrig/assets/eq_rack_ear_r.png
        src/buzzrig/assets/pedal_wow_treadle.png
        src/buzzrig/assets/pedal_drt_window.png
        # Glass Core amps (16-amp-glass), rendered by scripts/amp-glass/build.sh
        src/buzzrig/assets/amp-body-clean-on.jpg
        src/buzzrig/assets/amp-body-clean-off.jpg
        src/buzzrig/assets/amp-body-rhythm-on.jpg
        src/buzzrig/assets/amp-body-rhythm-off.jpg
        src/buzzrig/assets/amp-body-solo-on.jpg
        src/buzzrig/assets/amp-body-solo-off.jpg
        src/buzzrig/assets/amp-body-buzz-on.jpg
        src/buzzrig/assets/amp-body-buzz-off.jpg
        src/buzzrig/assets/amp-knobs-clean-on.png
        src/buzzrig/assets/amp-knobs-rhythm-on.png
        src/buzzrig/assets/amp-knobs-solo-on.png
        src/buzzrig/assets/amp-knobs-buzz-on.png
        src/buzzrig/assets/amp-knobs-off.png
        src/buzzrig/assets/amp-lamp-clean-on.png
        src/buzzrig/assets/amp-lamp-rhythm-on.png
        src/buzzrig/assets/amp-lamp-solo-on.png
        src/buzzrig/assets/amp-lamp-buzz-on.png
        src/buzzrig/assets/amp-lamp-off.png
        # Cabinets and microphones of the CAB tab (16-ui-amp-cab), rendered by scripts/cab-art/build.sh
        src/buzzrig/assets/cab-art/cab-buzz-pair.jpg
        src/buzzrig/assets/cab-art/cab-buzz.jpg
        src/buzzrig/assets/cab-art/cab-clean-pair.jpg
        src/buzzrig/assets/cab-art/cab-clean.jpg
        src/buzzrig/assets/cab-art/cab-modern-pair.jpg
        src/buzzrig/assets/cab-art/cab-modern.jpg
        src/buzzrig/assets/cab-art/cab-neutral-pair.jpg
        src/buzzrig/assets/cab-art/cab-neutral.jpg
        src/buzzrig/assets/cab-art/cab-oversized-pair.jpg
        src/buzzrig/assets/cab-art/cab-oversized.jpg
        src/buzzrig/assets/cab-art/mic-broadcast.png
        src/buzzrig/assets/cab-art/mic-condenser.png
        src/buzzrig/assets/cab-art/mic-dynamic.png
        src/buzzrig/assets/cab-art/mic-large.png
        src/buzzrig/assets/cab-art/mic-ribbon.png
        src/buzzrig/assets/cab-art/mic-supercardioid.png
        src/buzzrig/assets/cab-art/shadow-broadcast-0.png
        src/buzzrig/assets/cab-art/shadow-broadcast-1.png
        src/buzzrig/assets/cab-art/shadow-broadcast-2.png
        src/buzzrig/assets/cab-art/shadow-condenser-0.png
        src/buzzrig/assets/cab-art/shadow-condenser-1.png
        src/buzzrig/assets/cab-art/shadow-condenser-2.png
        src/buzzrig/assets/cab-art/shadow-dynamic-0.png
        src/buzzrig/assets/cab-art/shadow-dynamic-1.png
        src/buzzrig/assets/cab-art/shadow-dynamic-2.png
        src/buzzrig/assets/cab-art/shadow-large-0.png
        src/buzzrig/assets/cab-art/shadow-large-1.png
        src/buzzrig/assets/cab-art/shadow-large-2.png
        src/buzzrig/assets/cab-art/shadow-ribbon-0.png
        src/buzzrig/assets/cab-art/shadow-ribbon-1.png
        src/buzzrig/assets/cab-art/shadow-ribbon-2.png
        src/buzzrig/assets/cab-art/shadow-supercardioid-0.png
        src/buzzrig/assets/cab-art/shadow-supercardioid-1.png
        src/buzzrig/assets/cab-art/shadow-supercardioid-2.png
        # Microphone cabinets of DualCabIR (11-cab-mics, 11-cab-positions): Darwin's Cat, CC BY 4.0, see THIRD_PARTY_NOTICES.md
        ${BUZZRIG_CAB_MIC_IRS}
)
set_target_properties(BuzzRigAssets PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

# Fonts of src/buzzrig/ui/DesignTokens.h (16-amp-glass). A library of its own: the satellites and PolyShift use the tokens
# without the BuzzRig pictures. It comes along with BuzzRigAssets and BuzzRigNotices, one of which every interface links.
juce_add_binary_data(BuzzRigFonts
    NAMESPACE buzzrig_fonts
    HEADER_NAME BuzzRigFonts.h
    SOURCES
        src/buzzrig/assets/BarlowCondensed-Medium.ttf
        src/buzzrig/assets/BarlowCondensed-SemiBold.ttf
        src/buzzrig/assets/JetBrainsMono-wght.ttf
        src/buzzrig/assets/JetBrainsMono-Bold.ttf
)
set_target_properties(BuzzRigFonts PROPERTIES POSITION_INDEPENDENT_CODE TRUE)
target_link_libraries(BuzzRigAssets INTERFACE BuzzRigFonts)

# Third-party notices shown by src/buzzrig/ui/NoticesPanel.h in every plugin (linked by cmake/Notices.cmake).
juce_add_binary_data(BuzzRigNotices
    NAMESPACE buzzrig_notices
    HEADER_NAME BuzzRigNotices.h
    SOURCES
        THIRD_PARTY_NOTICES.md
)
set_target_properties(BuzzRigNotices PROPERTIES POSITION_INDEPENDENT_CODE TRUE)
target_link_libraries(BuzzRigNotices INTERFACE BuzzRigFonts)

# ============================================================================
# BuzzRig (BuzzOuter Guitar Rig + NAM/IR)
# ============================================================================
juce_add_plugin(BuzzRig
    COMPANY_NAME "BuzzOuter"
    PLUGIN_MANUFACTURER_CODE BzOt
    PLUGIN_CODE BzRg
    BUNDLE_ID "com.BuzzOuter.BuzzRig"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD ${BUZZRIG_COPY_PLUGINS}
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "BuzzRig"
    AU_MAIN_TYPE kAudioUnitType_Effect
)

target_sources(BuzzRig PRIVATE
    src/buzzrig/dsp/NamAmpEngine.h
    src/buzzrig/dsp/NamAmpEngine.cpp
    src/buzzrig/dsp/DualCabIR.h
    src/buzzrig/dsp/DualCabIR.cpp
    src/buzzrig/dsp/BuzzRigEffects.h
    src/buzzrig/dsp/BuzzRigEffects.cpp
    src/buzzrig/dsp/ChugShaper.cpp
    src/buzzrig/dsp/ReverbEngine.h
    src/buzzrig/dsp/ReverbEngine.cpp
    src/buzzrig/ui/DesignTokens.h
    src/buzzrig/ui/HardwareFinish.h
    src/buzzrig/ui/BuzzRigLookAndFeel.h
    src/buzzrig/ui/Pedal.h
    src/buzzrig/ui/tabs/NamTab.h
    src/buzzrig/ui/tabs/DriveTab.h
    src/buzzrig/ui/tabs/MultivoicerPanel.h
    src/buzzrig/ui/ModeSwitch.h
    src/buzzrig/ui/BuzzOuterBranding.h
    src/buzzrig/ui/HardwareWidgets.h
    src/buzzrig/ui/GlassAmp.h
    src/buzzrig/ui/GlassAmpSelector.h
    src/card/StateMigration.h
    src/card/StateMigration.cpp
    src/buzzrig/BuzzRigProcessor.h
    src/buzzrig/BuzzRigProcessor.cpp
    src/buzzrig/BuzzRigEditor.h
    src/buzzrig/BuzzRigEditor.cpp
)

target_include_directories(BuzzRig PRIVATE
    src
    src/buzzrig
)

target_compile_definitions(BuzzRig PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
)

# Force-load nam_core so static NAM ConfigParserHelper registrations (WaveNet, LSTM, A2, etc.) are never stripped!
# CMake maps WHOLE_ARCHIVE to -Wl,-force_load on Apple ld64 and --whole-archive on GNU/LLD.
set(NAM_CORE_LINK_TARGET "$<LINK_LIBRARY:WHOLE_ARCHIVE,nam_core>")

target_link_libraries(BuzzRig PRIVATE
    polypitch_dsp
    buzzrig_card_params
    BuzzRigAssets
    ${NAM_CORE_LINK_TARGET}
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_audio_formats
    juce::juce_dsp
    juce::juce_cryptography
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)

# Smoke test executable for BuzzRig DSP + NAM Core + Dual Cab IR
add_executable(buzzrig_smoke_test
    tests/buzzrig_smoke_test.cpp
    src/buzzrig/dsp/NamAmpEngine.cpp
    src/buzzrig/dsp/DualCabIR.cpp
    src/buzzrig/dsp/BuzzRigEffects.cpp
    src/buzzrig/dsp/ChugShaper.cpp
    src/buzzrig/dsp/ReverbEngine.cpp
)
target_include_directories(buzzrig_smoke_test PRIVATE src src/buzzrig)
target_compile_definitions(buzzrig_smoke_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_smoke_test PRIVATE
    polypitch_dsp
    ${NAM_CORE_LINK_TARGET}
    juce::juce_audio_formats
    juce::juce_dsp
    juce::juce_core
)

# NAM path measurement probe (v3 card 00e-nam): NamAmpEngine vs NAM Core on the same model. Not shipped.
add_executable(buzzrig_nam_probe
    tests/buzzrig_nam_probe.cpp
    src/buzzrig/dsp/NamAmpEngine.cpp
)
target_include_directories(buzzrig_nam_probe PRIVATE src src/buzzrig)
target_compile_definitions(buzzrig_nam_probe PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_nam_probe PRIVATE
    ${NAM_CORE_LINK_TARGET}
    juce::juce_audio_formats
    juce::juce_dsp
    juce::juce_core
)

# Control playback of a .nam file by the NAM core alone (v3 card 11-nam-calibration). Not shipped.
add_executable(buzzrig_nam_control tests/buzzrig_nam_control.cpp)
target_link_libraries(buzzrig_nam_control PRIVATE ${NAM_CORE_LINK_TARGET})

# NamAmpEngine::reset() regression test (v3 card 05-nam-reset): self-contained, writes tiny Linear .nam models.
add_executable(buzzrig_nam_reset_test
    tests/buzzrig_nam_reset_test.cpp
    src/buzzrig/dsp/NamAmpEngine.cpp
)
target_include_directories(buzzrig_nam_reset_test PRIVATE src src/buzzrig)
target_compile_definitions(buzzrig_nam_reset_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_nam_reset_test PRIVATE
    ${NAM_CORE_LINK_TARGET}
    juce::juce_dsp
    juce::juce_core
)

# Damaged .nam files end in an error, not in undefined behaviour (v3 card 05-nam-bad-file).
add_executable(buzzrig_nam_bad_file_test
    tests/buzzrig_nam_bad_file_test.cpp
    src/buzzrig/dsp/NamAmpEngine.cpp
)
target_include_directories(buzzrig_nam_bad_file_test PRIVATE src src/buzzrig)
target_compile_definitions(buzzrig_nam_bad_file_test PRIVATE JUCE_STANDALONE_APPLICATION=1
    BUZZRIG_NAM_MODELS="${CMAKE_CURRENT_SOURCE_DIR}/third_party/NeuralAmpModelerCore/example_models")
target_link_libraries(buzzrig_nam_bad_file_test PRIVATE
    ${NAM_CORE_LINK_TARGET}
    juce::juce_dsp
    juce::juce_core
)

# Pedal NAM slot regression test (v3 card 05-pedal-nam): engine only, synthetic models.
add_executable(buzzrig_pedal_nam_test
    tests/buzzrig_pedal_nam_test.cpp
    src/buzzrig/dsp/NamAmpEngine.cpp
)
target_include_directories(buzzrig_pedal_nam_test PRIVATE src src/buzzrig)
target_compile_definitions(buzzrig_pedal_nam_test PRIVATE JUCE_STANDALONE_APPLICATION=1
    BUZZRIG_NAM_MODELS="${CMAKE_CURRENT_SOURCE_DIR}/third_party/NeuralAmpModelerCore/example_models")
target_link_libraries(buzzrig_pedal_nam_test PRIVATE
    ${NAM_CORE_LINK_TARGET}
    juce::juce_dsp
    juce::juce_core
)

# Another NAM model in the sounding amp channel (v3 card 05-amp-swap): engine only, models from the NAM Core examples.
add_executable(buzzrig_amp_swap_test
    tests/buzzrig_amp_swap_test.cpp
    src/buzzrig/dsp/NamAmpEngine.cpp
)
target_include_directories(buzzrig_amp_swap_test PRIVATE src src/buzzrig)
target_compile_definitions(buzzrig_amp_swap_test PRIVATE JUCE_STANDALONE_APPLICATION=1
    BUZZRIG_NAM_MODELS="${CMAKE_CURRENT_SOURCE_DIR}/third_party/NeuralAmpModelerCore/example_models")
target_link_libraries(buzzrig_amp_swap_test PRIVATE
    ${NAM_CORE_LINK_TARGET}
    juce::juce_audio_formats
    juce::juce_dsp
    juce::juce_core
)

# Four NAM pedals in a row in front of the drives (v3 card 05-nam-pedal-chain): engine only.
add_executable(buzzrig_pedal_chain_test
    tests/buzzrig_pedal_chain_test.cpp
    src/buzzrig/dsp/NamAmpEngine.cpp
)
target_include_directories(buzzrig_pedal_chain_test PRIVATE src src/buzzrig)
target_compile_definitions(buzzrig_pedal_chain_test PRIVATE JUCE_STANDALONE_APPLICATION=1
    BUZZRIG_NAM_MODELS="${CMAKE_CURRENT_SOURCE_DIR}/third_party/NeuralAmpModelerCore/example_models")
target_link_libraries(buzzrig_pedal_chain_test PRIVATE
    ${NAM_CORE_LINK_TARGET}
    juce::juce_dsp
    juce::juce_core
)

# The same four pedals in the real processor: parameters, state, files, sides, presets, latency.
add_executable(buzzrig_pedal_chain_connect_test tests/buzzrig_pedal_chain_connect_test.cpp)
target_include_directories(buzzrig_pedal_chain_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_pedal_chain_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>
    BUZZRIG_NAM_MODELS="${CMAKE_CURRENT_SOURCE_DIR}/third_party/NeuralAmpModelerCore/example_models")
target_link_libraries(buzzrig_pedal_chain_connect_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# DRT Filter law regression test (v3 card 07-drt-filter): DSP only.
add_executable(buzzrig_drt_filter_test
    tests/buzzrig_drt_filter_test.cpp
    src/buzzrig/dsp/BuzzRigEffects.cpp
)
target_include_directories(buzzrig_drt_filter_test PRIVATE src src/buzzrig)
target_compile_definitions(buzzrig_drt_filter_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_drt_filter_test PRIVATE
    polypitch_dsp
    juce::juce_audio_basics
    juce::juce_dsp
    juce::juce_core
)

# OD Tone law regression test (v3 card 07-od-tone): DSP only.
add_executable(buzzrig_od_tone_test
    tests/buzzrig_od_tone_test.cpp
    src/buzzrig/dsp/BuzzRigEffects.cpp
)
target_include_directories(buzzrig_od_tone_test PRIVATE src src/buzzrig)
target_compile_definitions(buzzrig_od_tone_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_od_tone_test PRIVATE
    polypitch_dsp
    juce::juce_audio_basics
    juce::juce_dsp
    juce::juce_core
)

# Offline renderer: runs the full BuzzRigProcessor (no GUI/host) over a WAV file.
# Links the plugin's shared-code static library (target BuzzRig, which already contains the
# compiled JUCE modules, nam_core link deps and createPluginFilter). Include dirs and compile
# definitions are taken from the plugin target so the processor header sees identical JUCE config.
add_executable(buzzrig_render tests/buzzrig_render.cpp)
target_include_directories(buzzrig_render PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_render PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_render PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Dual-mono shortcut of the HQ pitch engine against the full stereo path (v3 09-hq-cpu).
add_executable(polypitch_dualmono_test tests/polypitch_dualmono_test.cpp)
target_link_libraries(polypitch_dualmono_test PRIVATE polypitch_dsp juce::juce_recommended_config_flags)

# PolyShift quality switch while audio runs: no heap or FFT setup calls in processBlock (v3 09-poly-rt).
add_executable(polyshift_quality_switch_test tests/polyshift_quality_switch_test.cpp)
target_include_directories(polyshift_quality_switch_test PRIVATE $<TARGET_PROPERTY:PolyShift,INCLUDE_DIRECTORIES>)
target_compile_definitions(polyshift_quality_switch_test PRIVATE $<TARGET_PROPERTY:PolyShift,COMPILE_DEFINITIONS>)
target_link_libraries(polyshift_quality_switch_test PRIVATE
    PolyShift
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# CPU bench for the multi-IR card (v3 11-mir-cpu). Not a test: run by iterations/11-mir-cpu.py, build Release.
add_executable(buzzrig_mir_bench tests/buzzrig_mir_bench.cpp)
target_include_directories(buzzrig_mir_bench PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_mir_bench PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>
    BUZZRIG_BENCH_BUILD_TYPE="$<CONFIG>")
target_link_libraries(buzzrig_mir_bench PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)

# Studio Gate / External Key integration in the full processor (v3 stage 08-key-host).
add_executable(buzzrig_key_host_test tests/buzzrig_key_host_test.cpp)
target_include_directories(buzzrig_key_host_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_key_host_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_key_host_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Model routing by type + remembered Amp+Cab choice, full processor (v3 card 05-routing-ux).
add_executable(buzzrig_routing_test tests/buzzrig_routing_test.cpp)
target_include_directories(buzzrig_routing_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_routing_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_routing_test PRIVATE
    BuzzRig
    juce::juce_audio_formats
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Cabinet IR ready from the first sample (v3 card 11-ir-start): cold starts, re-prepare, load races.
add_executable(buzzrig_ir_start_test tests/buzzrig_ir_start_test.cpp)
target_include_directories(buzzrig_ir_start_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_ir_start_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_ir_start_test PRIVATE
    BuzzRig
    juce::juce_audio_formats
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Built-in amp silent on silence from sample 0 (v3 card 05-amp-click): engine and full processor.
add_executable(buzzrig_amp_click_test tests/buzzrig_amp_click_test.cpp)
target_include_directories(buzzrig_amp_click_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_amp_click_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_amp_click_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# NAM models ready from sample 0 (v3 card 05-nam-start): real processor, one WaveNet capture from the NAM Core examples.
add_executable(buzzrig_nam_start_test tests/buzzrig_nam_start_test.cpp)
target_include_directories(buzzrig_nam_start_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_nam_start_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>
    BUZZRIG_NAM_EXAMPLE_MODEL="${CMAKE_CURRENT_SOURCE_DIR}/third_party/NeuralAmpModelerCore/example_models/wavenet_a1_standard.nam")
target_link_libraries(buzzrig_nam_start_test PRIVATE
    BuzzRig
    juce::juce_audio_formats
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# LEARN input trim calibration in the real processor and editor, headless (v3 card 23-autogain).
add_executable(buzzrig_input_learn_test tests/buzzrig_input_learn_test.cpp)
target_include_directories(buzzrig_input_learn_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_input_learn_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_input_learn_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# MIDI in the real processBlock: no heap calls for SysEx, CC and Learn values (v3 card 24-midi-rt).
add_executable(buzzrig_midi_rt_test tests/buzzrig_midi_rt_test.cpp)
target_include_directories(buzzrig_midi_rt_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_midi_rt_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_midi_rt_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Splice engine coming back to unison without a level dip (v3 card 10-wow-heel).
add_executable(splice_unison_test tests/splice_unison_test.cpp)
target_link_libraries(splice_unison_test PRIVATE polypitch_dsp)

# Live on inexact intervals: PDC, the exact pair, heap calls, block time (v3 card 09-live-splice).
add_executable(transpose_live_splice_test tests/transpose_live_splice_test.cpp)
target_link_libraries(transpose_live_splice_test PRIVATE polypitch_dsp)

# Fast WOW pedal moves by parameter and CC in the real processBlock (v3 card 10-wow-fix).
add_executable(buzzrig_wow_pedal_test tests/buzzrig_wow_pedal_test.cpp)
target_include_directories(buzzrig_wow_pedal_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_wow_pedal_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_wow_pedal_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Tremolo in the real processor and editor, headless (v3 card 23-tremolo).
add_executable(buzzrig_tremolo_connect_test tests/buzzrig_tremolo_connect_test.cpp)
target_include_directories(buzzrig_tremolo_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_tremolo_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_tremolo_connect_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Reverse Delay in the real processor and editor, headless (v3 card 23-reverse-delay).
add_executable(buzzrig_reverse_delay_connect_test tests/buzzrig_reverse_delay_connect_test.cpp)
target_include_directories(buzzrig_reverse_delay_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_reverse_delay_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_reverse_delay_connect_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Input compressor in the real processor and editor, headless (v3 card 10-comp-connect).
add_executable(buzzrig_comp_connect_test tests/buzzrig_comp_connect_test.cpp)
target_include_directories(buzzrig_comp_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_comp_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_comp_connect_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# EQ before the Cab or at the end of the chain in the real processor (v3 12-eq-position).
add_executable(buzzrig_eq_position_test tests/buzzrig_eq_position_test.cpp)
target_include_directories(buzzrig_eq_position_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_eq_position_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_eq_position_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Radio / Lo-Fi in the real processor against the BuzzRig Radio satellite (v3 15-radio-int).
add_executable(buzzrig_radio_connect_test tests/buzzrig_radio_connect_test.cpp)
target_include_directories(buzzrig_radio_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_radio_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_radio_connect_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Bitcrusher in the real processor (v3 26-crush).
add_executable(buzzrig_crush_connect_test tests/buzzrig_crush_connect_test.cpp)
target_include_directories(buzzrig_crush_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_crush_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_crush_connect_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Glitch in the real processor against the BuzzRig Glitch satellite (v3 17-glitch-int).
add_executable(buzzrig_glitch_connect_test tests/buzzrig_glitch_connect_test.cpp)
target_include_directories(buzzrig_glitch_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_glitch_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_glitch_connect_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Multivoicer stage of BuzzRig against the BuzzRig Multivoicer satellite (v3 20-multi-int).
add_executable(buzzrig_multivoicer_int_test tests/buzzrig_multivoicer_int_test.cpp)
target_include_directories(buzzrig_multivoicer_int_test PRIVATE src)
target_compile_definitions(buzzrig_multivoicer_int_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_multivoicer_int_test PRIVATE
    polypitch_dsp
    buzzrig_card_params
    BuzzRigNotices
    juce::juce_audio_utils
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Multivoicer in the real processor (v3 20-multi-int).
add_executable(buzzrig_multivoicer_connect_test tests/buzzrig_multivoicer_connect_test.cpp)
target_include_directories(buzzrig_multivoicer_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_multivoicer_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_multivoicer_connect_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# IR ball in the real processor (v3 11-ir-sphere).
add_executable(buzzrig_ir_ball_connect_test tests/buzzrig_ir_ball_connect_test.cpp)
target_include_directories(buzzrig_ir_ball_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_ir_ball_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_ir_ball_connect_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# BOOST in the real processor (v3 24-lead).
add_executable(buzzrig_boost_connect_test tests/buzzrig_boost_connect_test.cpp)
target_include_directories(buzzrig_boost_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_boost_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_boost_connect_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# ALIGN of Cab A and B in the real processor: suggestion, apply, undo, what ends them (v3 11-cab-align).
add_executable(buzzrig_cab_align_connect_test tests/buzzrig_cab_align_connect_test.cpp)
target_include_directories(buzzrig_cab_align_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_cab_align_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_cab_align_connect_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Post-IR speaker dynamics and old session defaults (11-cab-dynamics).
add_executable(buzzrig_cab_dynamics_test tests/buzzrig_cab_dynamics_test.cpp)
target_include_directories(buzzrig_cab_dynamics_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_cab_dynamics_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_cab_dynamics_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Independent PRE-FX / PITCH / DRIVE / MOD switches in the real processor (v3 24-sections).
add_executable(buzzrig_sections_test tests/buzzrig_sections_test.cpp)
target_include_directories(buzzrig_sections_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_sections_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_sections_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Sides A and B of the whole rig (v3 24-rig-ab). argv[1]: a DI WAV for the switches under a real take.
add_executable(buzzrig_rig_ab_test tests/buzzrig_rig_ab_test.cpp)
target_include_directories(buzzrig_rig_ab_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_rig_ab_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>
    BUZZRIG_NAM_MODELS="${CMAKE_CURRENT_SOURCE_DIR}/third_party/NeuralAmpModelerCore/example_models")
target_link_libraries(buzzrig_rig_ab_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Models and IRs that are not where the project says (v3 24-relink).
add_executable(buzzrig_relink_test tests/buzzrig_relink_test.cpp)
target_include_directories(buzzrig_relink_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_relink_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>
    BUZZRIG_NAM_MODELS="${CMAKE_CURRENT_SOURCE_DIR}/third_party/NeuralAmpModelerCore/example_models")
target_link_libraries(buzzrig_relink_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Cab slots A..F in the real processor: parameters, files, state, sides (v3 11-mir-dsp).
add_executable(buzzrig_cab_slots_connect_test tests/buzzrig_cab_slots_connect_test.cpp)
target_include_directories(buzzrig_cab_slots_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_cab_slots_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_cab_slots_connect_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Output limiter in the real processor and editor (v3 24-limiter).
add_executable(buzzrig_limiter_connect_test tests/buzzrig_limiter_connect_test.cpp)
target_include_directories(buzzrig_limiter_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_limiter_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_limiter_connect_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Pre-EQ in the real processor (v3 10-eq-connect).
add_executable(buzzrig_pre_eq_connect_test tests/buzzrig_pre_eq_connect_test.cpp)
target_include_directories(buzzrig_pre_eq_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_pre_eq_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_pre_eq_connect_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# SUB block in the real processor (v3 21-sub-block).
add_executable(buzzrig_sub_connect_test tests/buzzrig_sub_connect_test.cpp)
target_include_directories(buzzrig_sub_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_sub_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_sub_connect_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Air Mix in the real processor (v3 25-air).
add_executable(buzzrig_air_connect_test tests/buzzrig_air_connect_test.cpp)
target_include_directories(buzzrig_air_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_air_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_air_connect_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# HM-2 (SAW) as the last pedal of the DRIVE chain in the real processor (v3 21-hm2).
add_executable(buzzrig_hm2_connect_test tests/buzzrig_hm2_connect_test.cpp)
target_include_directories(buzzrig_hm2_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_hm2_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_hm2_connect_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Trance Gate inside BuzzRig: processor, delayed transport, editor (v3 23-trance-gate).
add_executable(buzzrig_trance_gate_connect_test tests/buzzrig_trance_gate_connect_test.cpp)
target_include_directories(buzzrig_trance_gate_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_trance_gate_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_trance_gate_connect_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Studio Gate strip of the editor, headless (v3 stage 08-gate-ui).
add_executable(buzzrig_gate_ui_test tests/buzzrig_gate_ui_test.cpp)
target_include_directories(buzzrig_gate_ui_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_gate_ui_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_gate_ui_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Pedal NAM strip and typed local load of the editor, headless (v3 card 05-pedal-ui).
add_executable(buzzrig_pedal_ui_test tests/buzzrig_pedal_ui_test.cpp)
target_include_directories(buzzrig_pedal_ui_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_pedal_ui_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_pedal_ui_test PRIVATE
    BuzzRig
    juce::juce_audio_formats
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# The MOD tab and the Pre-EQ on the EQ tab (v3 16-ui-mod-eq). Optional argv[1]: snapshots.
add_executable(buzzrig_mod_eq_ui_test tests/buzzrig_mod_eq_ui_test.cpp)
target_include_directories(buzzrig_mod_eq_ui_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_mod_eq_ui_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_mod_eq_ui_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# The SYNTH tab (v3 16-ui-synth-controls). Optional argv[1]: snapshots.
add_executable(buzzrig_synth_ui_test tests/buzzrig_synth_ui_test.cpp)
target_include_directories(buzzrig_synth_ui_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_synth_ui_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_synth_ui_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# IR slots A..F on the CAB tab (v3 11-mir-ui): controls, dropped files, what plays, layout. Optional argv[1]: snapshots.
add_executable(buzzrig_ir_slots_ui_test tests/buzzrig_ir_slots_ui_test.cpp)
target_include_directories(buzzrig_ir_slots_ui_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_ir_slots_ui_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_ir_slots_ui_test PRIVATE
    BuzzRig
    juce::juce_audio_formats
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

add_executable(buzzrig_amp_cab_choice_test tests/buzzrig_amp_cab_choice_test.cpp)
target_include_directories(buzzrig_amp_cab_choice_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_amp_cab_choice_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_amp_cab_choice_test PRIVATE
    BuzzRig
    juce::juce_audio_formats
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# 16-ui-post: POST-FX and CREATIVE, one instrument at a time.
add_executable(buzzrig_post_ui_test tests/buzzrig_post_ui_test.cpp)
target_include_directories(buzzrig_post_ui_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_post_ui_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_post_ui_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Eight-tab editor, readouts, MIDI Learn and user presets, headless (v3 card 16-tabs).
add_executable(buzzrig_integration_ui_test tests/buzzrig_integration_ui_test.cpp)
target_include_directories(buzzrig_integration_ui_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_integration_ui_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_integration_ui_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

add_executable(buzzrig_postfx_test tests/buzzrig_postfx_test.cpp)
target_include_directories(buzzrig_postfx_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_postfx_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_postfx_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# The tail after OFF (v3 card 13-fx-tails): the cores of Delay, Reverse Delay, Reverb and Shimmer, no processor.
add_executable(buzzrig_fx_tails_test tests/buzzrig_fx_tails_test.cpp
    src/buzzrig/dsp/BuzzRigEffects.cpp src/buzzrig/dsp/ReverbEngine.cpp)
target_include_directories(buzzrig_fx_tails_test PRIVATE src)
target_compile_definitions(buzzrig_fx_tails_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_fx_tails_test PRIVATE
    juce::juce_audio_basics
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# FREEZE pressed before there is anything to hold (v3 card 14-shimmer-freeze): core and real processor.
add_executable(buzzrig_shimmer_freeze_test tests/buzzrig_shimmer_freeze_test.cpp)
target_include_directories(buzzrig_shimmer_freeze_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_shimmer_freeze_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_shimmer_freeze_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

add_executable(buzzrig_fx_tails_connect_test tests/buzzrig_fx_tails_connect_test.cpp)
target_include_directories(buzzrig_fx_tails_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_fx_tails_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_fx_tails_connect_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Module card JSON adapter (v3 stage 03a): pure juce_core, shared by BuzzRig and the satellites.
add_library(buzzrig_card STATIC src/card/ModuleCard.cpp)
target_include_directories(buzzrig_card PUBLIC src)
target_link_libraries(buzzrig_card PUBLIC
    juce::juce_core
    PRIVATE juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

add_executable(buzzrig_card_test tests/buzzrig_card_test.cpp)
target_compile_definitions(buzzrig_card_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_card_test PRIVATE
    buzzrig_card
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# ============================================================================
# BuzzRigChug — Chug satellite plugin (v3 stage 04-sub-c). One DSP entry with BuzzRig's Advanced engine
# (ChugShaper::processModule), parameters from the module card (IDs without prefix), compact editor, preset JSON
# export/import. Codes: manufacturer BzOt (shared), plugin BzCh (BuzzRig = BzRg, PolyShift = PShf).
# COPY_PLUGIN_AFTER_BUILD is FALSE until the satellite is verified in a host.
# CLAP: not wired yet. Later add the clap-juce-extensions subdirectory and
#   clap_juce_extensions_plugin(TARGET BuzzRigChug CLAP_ID "com.BuzzOuter.BuzzRigChug" CLAP_FEATURES audio-effect)
# on this same target; no source changes are expected.
# ============================================================================
juce_add_plugin(BuzzRigChug
    COMPANY_NAME "BuzzOuter"
    PLUGIN_MANUFACTURER_CODE BzOt
    PLUGIN_CODE BzCh
    BUNDLE_ID "com.BuzzOuter.BuzzRigChug"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "BuzzRig Chug"
    AU_MAIN_TYPE kAudioUnitType_Effect
)

target_sources(BuzzRigChug PRIVATE
    src/satellite/ChugSatelliteProcessor.h
    src/satellite/ChugSatelliteEditor.h
    src/satellite/ChugSatellitePlugin.cpp
    src/buzzrig/dsp/ChugShaper.cpp
)

target_include_directories(BuzzRigChug PRIVATE src src/buzzrig)

target_compile_definitions(BuzzRigChug PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
)

target_link_libraries(BuzzRigChug PRIVATE
    polypitch_dsp
    buzzrig_card_params
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Saved-state migration registry (v3 stage 03c): pure juce_core, tested without a processor.
add_library(buzzrig_state_migration STATIC src/card/StateMigration.cpp)
target_include_directories(buzzrig_state_migration PUBLIC src)
target_link_libraries(buzzrig_state_migration PUBLIC
    juce::juce_core
    PRIVATE juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

add_executable(buzzrig_migration_test tests/buzzrig_migration_test.cpp)
target_compile_definitions(buzzrig_migration_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_migration_test PRIVATE
    buzzrig_state_migration
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# ModuleDesc -> host parameter registration (v3 stage 03b).
add_library(buzzrig_card_params STATIC src/card/ModuleParams.cpp)
target_include_directories(buzzrig_card_params PUBLIC src)
target_link_libraries(buzzrig_card_params PUBLIC
    buzzrig_card
    juce::juce_audio_processors
    PRIVATE juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

add_executable(buzzrig_params_test tests/buzzrig_params_test.cpp)
target_compile_definitions(buzzrig_params_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_params_test PRIVATE
    buzzrig_card_params
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Chug shells (04-sub-c): BuzzRig chugAdv_* + the satellite header share ChugShaper::processModule().
add_executable(buzzrig_chug_shell_test tests/buzzrig_chug_shell_test.cpp)
target_include_directories(buzzrig_chug_shell_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_chug_shell_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_chug_shell_test PRIVATE
    BuzzRig
    buzzrig_card_params
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Grind pedal DSP (v3 card 07-grind): header only.
add_executable(buzzrig_grind_test tests/buzzrig_grind_test.cpp)
target_include_directories(buzzrig_grind_test PRIVATE src src/buzzrig)
target_compile_definitions(buzzrig_grind_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_grind_test PRIVATE
    juce::juce_audio_basics
    juce::juce_core)

# Grind parameters in the saved state (v3 card 07-grind).
add_executable(buzzrig_grind_state_test tests/buzzrig_grind_state_test.cpp)
target_include_directories(buzzrig_grind_state_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_grind_state_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_grind_state_test PRIVATE
    BuzzRig
    buzzrig_card_params
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Old names of renamed choices, cabinets and the Grit satellite are still read (v3 card 24-names).
add_executable(buzzrig_old_names_test tests/buzzrig_old_names_test.cpp)
target_include_directories(buzzrig_old_names_test PRIVATE $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_old_names_test PRIVATE $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_old_names_test PRIVATE
    BuzzRig
    buzzrig_card_params
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Doubler position (v3 card 12-doubler): Legacy / Studio layout, exactness against an offline StereoDoubler, state, allocations.
add_executable(buzzrig_doubler_layout_test tests/buzzrig_doubler_layout_test.cpp)
target_include_directories(buzzrig_doubler_layout_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_doubler_layout_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_doubler_layout_test PRIVATE
    BuzzRig
    buzzrig_card_params
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# DRIVE (v3 card 07-drive-chain): five pedals in a row, their switches, state, latency, allocations.
add_executable(buzzrig_drive_chain_test tests/buzzrig_drive_chain_test.cpp)
target_include_directories(buzzrig_drive_chain_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_drive_chain_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_drive_chain_test PRIVATE
    BuzzRig
    buzzrig_card_params
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# OD law markers in the saved state (v3 card 07-od-small-signal).
add_executable(buzzrig_od_state_test tests/buzzrig_od_state_test.cpp)
target_include_directories(buzzrig_od_state_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_od_state_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_od_state_test PRIVATE
    BuzzRig
    buzzrig_card_params
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# The built-in Clean cabinet and its state marker, in the real processor (v3 11-cln-cab).
add_executable(buzzrig_cab_clean_law_test tests/buzzrig_cab_clean_law_test.cpp)
target_include_directories(buzzrig_cab_clean_law_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_cab_clean_law_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_cab_clean_law_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# The level of the built-in cabinets above 48 kHz and its state marker, in the real processor (v3 11-cab-96k).
add_executable(buzzrig_cab_level_law_test tests/buzzrig_cab_level_law_test.cpp)
target_include_directories(buzzrig_cab_level_law_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_cab_level_law_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_cab_level_law_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# The built-in BUZZ after the MZero Overdrive and its state marker, engine and processor (v3 11-buzz-mzero).
add_executable(buzzrig_buzz_mzero_test tests/buzzrig_buzz_mzero_test.cpp)
target_include_directories(buzzrig_buzz_mzero_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_buzz_mzero_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_buzz_mzero_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Four different built-in amps and the LEAD law with its state marker, engine and processor (v3 11-amp-voices).
add_executable(buzzrig_amp_voices_test tests/buzzrig_amp_voices_test.cpp)
target_include_directories(buzzrig_amp_voices_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_amp_voices_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_amp_voices_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Nothing old is played when a switched off section returns on silence, in the real processor (v3 07-od-stale).
add_executable(buzzrig_stale_sections_test tests/buzzrig_stale_sections_test.cpp)
target_include_directories(buzzrig_stale_sections_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_stale_sections_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>
    BUZZRIG_NAM_EXAMPLE_MODEL="${CMAKE_CURRENT_SOURCE_DIR}/third_party/NeuralAmpModelerCore/example_models/wavenet_a1_standard.nam")
target_link_libraries(buzzrig_stale_sections_test PRIVATE
    BuzzRig
    buzzrig_card_params
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Factory programs: independent of what was there before, no click and no old tail when chosen while playing (v3 24-presets).
add_executable(buzzrig_presets_test tests/buzzrig_presets_test.cpp)
target_include_directories(buzzrig_presets_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_presets_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>
    BUZZRIG_NAM_EXAMPLE_MODEL="${CMAKE_CURRENT_SOURCE_DIR}/third_party/NeuralAmpModelerCore/example_models/wavenet_a1_standard.nam")
target_link_libraries(buzzrig_presets_test PRIVATE
    BuzzRig
    buzzrig_card_params
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Studio Gate DSP core has no host or JUCE dependencies.
add_executable(buzzrig_key_gate_test tests/buzzrig_key_gate_test.cpp)
target_include_directories(buzzrig_key_gate_test PRIVATE src)

# Radio / Lo-Fi DSP core (stage 15) has no host or JUCE dependencies.
add_executable(buzzrig_radio_test tests/buzzrig_radio_test.cpp)
target_include_directories(buzzrig_radio_test PRIVATE src)

# Palm EQ DSP core (stage 12) has no host or JUCE dependencies.
add_executable(buzzrig_palm_eq_test tests/buzzrig_palm_eq_test.cpp)
target_include_directories(buzzrig_palm_eq_test PRIVATE src)

# Pre-EQ DSP core (stage 10) has no host or JUCE dependencies.
add_executable(buzzrig_pre_eq_test tests/buzzrig_pre_eq_test.cpp)
target_include_directories(buzzrig_pre_eq_test PRIVATE src)

# Input Compressor DSP core (stage 10) has no host or JUCE dependencies.
add_executable(buzzrig_input_comp_test tests/buzzrig_input_comp_test.cpp)
target_include_directories(buzzrig_input_comp_test PRIVATE src)

# Flanger core (v3 25-flanger) has no host or JUCE dependencies.
add_executable(buzzrig_flanger_test tests/buzzrig_flanger_test.cpp)
target_include_directories(buzzrig_flanger_test PRIVATE src)

# Bitcrusher core (v3 26-crush) and its comparison with RadioLoFi; no host or JUCE dependencies.
add_executable(buzzrig_bitcrusher_test tests/buzzrig_bitcrusher_test.cpp)
target_include_directories(buzzrig_bitcrusher_test PRIVATE src)

# Bitcrusher as a ready module (v3 26-crush): description, stage and card, without BuzzRigProcessor.
add_executable(buzzrig_crush_stage_test tests/buzzrig_crush_stage_test.cpp)
target_include_directories(buzzrig_crush_stage_test PRIVATE src src/buzzrig)
target_compile_definitions(buzzrig_crush_stage_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_crush_stage_test PRIVATE
    buzzrig_card_params
    BuzzRigAssets
    juce::juce_audio_formats
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Granular cloud core (v3 25-cloud) has no host or JUCE dependencies.
add_executable(buzzrig_grain_cloud_test tests/buzzrig_grain_cloud_test.cpp)
target_include_directories(buzzrig_grain_cloud_test PRIVATE src)

# SUB block core (v3 21-sub-block): the voice is the Splice engine of polypitch_dsp.
add_executable(buzzrig_sub_block_test tests/buzzrig_sub_block_test.cpp)
target_link_libraries(buzzrig_sub_block_test PRIVATE polypitch_dsp)

# Local library of .nam models (v3 11-nam-library): juce_core and the JSON header of the NAM core, no nam_core.
add_executable(buzzrig_nam_library_test tests/buzzrig_nam_library_test.cpp)
target_include_directories(buzzrig_nam_library_test PRIVATE src third_party/NeuralAmpModelerCore/Dependencies/nlohmann)
target_compile_definitions(buzzrig_nam_library_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_nam_library_test PRIVATE
    juce::juce_core
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# AIR MIX core (v3 25-air): the voice is the Splice engine of polypitch_dsp.
add_executable(buzzrig_air_block_test tests/buzzrig_air_block_test.cpp)
target_link_libraries(buzzrig_air_block_test PRIVATE polypitch_dsp)

# AIR MIX as BuzzRig uses it: parameter, stage and card (v3 25-air).
add_executable(buzzrig_air_stage_test tests/buzzrig_air_stage_test.cpp)
target_include_directories(buzzrig_air_stage_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_air_stage_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_air_stage_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Spectral Freeze core (v3 25-freeze). RealFFT.h uses Accelerate on macOS; no host or JUCE dependencies.
add_executable(buzzrig_spectral_freeze_test tests/buzzrig_spectral_freeze_test.cpp)
target_include_directories(buzzrig_spectral_freeze_test PRIVATE src)
if(APPLE)
    target_link_libraries(buzzrig_spectral_freeze_test PRIVATE "-framework Accelerate")
endif()

# Chord Hold (v3 25-freeze): parameters, stage and card around the Spectral Freeze core.
add_executable(buzzrig_spectral_freeze_stage_test tests/buzzrig_spectral_freeze_stage_test.cpp)
target_include_directories(buzzrig_spectral_freeze_stage_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_spectral_freeze_stage_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_spectral_freeze_stage_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Chord Hold in the real processor (v3 25-freeze).
add_executable(buzzrig_spectral_freeze_connect_test tests/buzzrig_spectral_freeze_connect_test.cpp)
target_include_directories(buzzrig_spectral_freeze_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_spectral_freeze_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_spectral_freeze_connect_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Auto Swell core (v3 25-swell) has no host or JUCE dependencies.
add_executable(buzzrig_auto_swell_test tests/buzzrig_auto_swell_test.cpp)
target_include_directories(buzzrig_auto_swell_test PRIVATE src)

# HM-2 style drive core (v3 21-hm2) has no host or JUCE dependencies.
add_executable(buzzrig_hm2_test tests/buzzrig_hm2_test.cpp)
target_include_directories(buzzrig_hm2_test PRIVATE src)

# Output limiter core (v3 24-limiter) has no host or JUCE dependencies.
add_executable(buzzrig_limiter_test tests/buzzrig_limiter_test.cpp)
target_include_directories(buzzrig_limiter_test PRIVATE src)

# Input calibrator core (v3 23-autogain-core) has no host or JUCE dependencies.
add_executable(buzzrig_input_calibrator_test tests/buzzrig_input_calibrator_test.cpp)
target_include_directories(buzzrig_input_calibrator_test PRIVATE src)

# Trance Gate core (v3 23-trance-gate-core) has no host or JUCE dependencies.
add_executable(buzzrig_trance_gate_test tests/buzzrig_trance_gate_test.cpp)
target_include_directories(buzzrig_trance_gate_test PRIVATE src)

# Transport latency compensation (v3 23-trance-gate), checked against the Trance Gate and Tremolo cores.
add_executable(buzzrig_transport_delay_test tests/buzzrig_transport_delay_test.cpp)
target_include_directories(buzzrig_transport_delay_test PRIVATE src)

# Trance Gate step editor component (v3 23-trance-gate).
add_executable(buzzrig_trance_steps_ui_test tests/buzzrig_trance_steps_ui_test.cpp)
target_include_directories(buzzrig_trance_steps_ui_test PRIVATE src src/buzzrig)
target_compile_definitions(buzzrig_trance_steps_ui_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_trance_steps_ui_test PRIVATE
    BuzzRigAssets
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Glass Core amp page (v3 16-amp-glass): the components alone, without the processor. Optional argv[1]: folder for the PNGs.
add_executable(buzzrig_glass_amp_ui_test tests/buzzrig_glass_amp_ui_test.cpp)
target_include_directories(buzzrig_glass_amp_ui_test PRIVATE src src/buzzrig)
target_compile_definitions(buzzrig_glass_amp_ui_test PRIVATE JUCE_STANDALONE_APPLICATION=1
    GLASS_GEOMETRY="${CMAKE_CURRENT_SOURCE_DIR}/scripts/amp-glass/geometry.json")
target_link_libraries(buzzrig_glass_amp_ui_test PRIVATE
    BuzzRigAssets
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Offline cabinet suggestions (11-cab-multi).
add_executable(buzzrig_ir_multi_test tests/buzzrig_ir_multi_test.cpp)
target_include_directories(buzzrig_ir_multi_test PRIVATE src)

# IR ball (v3 11-ir-sphere): the core without JUCE, and the view alone, without the processor. For the view, optional argv[1]:
# folder for the PNGs.
add_executable(buzzrig_ir_sphere_test tests/buzzrig_ir_sphere_test.cpp)
target_include_directories(buzzrig_ir_sphere_test PRIVATE src)
add_executable(buzzrig_ir_sphere_ui_test tests/buzzrig_ir_sphere_ui_test.cpp)
target_include_directories(buzzrig_ir_sphere_ui_test PRIVATE src src/buzzrig)
target_compile_definitions(buzzrig_ir_sphere_ui_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_ir_sphere_ui_test PRIVATE
    BuzzRigAssets
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Cabinet IR alignment (v3 11-cab-align): the core alone and on the IRs of the real DualCabIR.
add_executable(buzzrig_ir_align_test tests/buzzrig_ir_align_test.cpp src/buzzrig/dsp/DualCabIR.cpp)
target_include_directories(buzzrig_ir_align_test PRIVATE src)
target_compile_definitions(buzzrig_ir_align_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_ir_align_test PRIVATE
    juce::juce_audio_formats
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Six cabinet slots (v3 11-mir-dsp): the sum, Mute / Solo, switching, files, blocks and rates of the real DualCabIR.
add_executable(buzzrig_cab_slots_test tests/buzzrig_cab_slots_test.cpp src/buzzrig/dsp/DualCabIR.cpp)
target_include_directories(buzzrig_cab_slots_test PRIVATE src)
target_compile_definitions(buzzrig_cab_slots_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_cab_slots_test PRIVATE
    juce::juce_audio_formats
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Six microphone cabinets (v3 11-cab-mics): the built-in IRs of the real DualCabIR and their place in the processor.
add_executable(buzzrig_cab_mics_test tests/buzzrig_cab_mics_test.cpp)
target_include_directories(buzzrig_cab_mics_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_cab_mics_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>
    CAB_MICS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/src/buzzrig/assets/cab-mics")
target_link_libraries(buzzrig_cab_mics_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Tremolo core (v3 23-tremolo-core) has no host or JUCE dependencies.
add_executable(buzzrig_tremolo_test tests/buzzrig_tremolo_test.cpp)
target_include_directories(buzzrig_tremolo_test PRIVATE src)

# Reverse Delay core (v3 23-reverse-delay-core) has no host or JUCE dependencies.
add_executable(buzzrig_reverse_delay_test tests/buzzrig_reverse_delay_test.cpp)
target_include_directories(buzzrig_reverse_delay_test PRIVATE src)

# Fuzz Vintage DSP core (stage 06) has no host or JUCE dependencies.
add_executable(buzzrig_fuzz_vintage_test tests/buzzrig_fuzz_vintage_test.cpp)
target_include_directories(buzzrig_fuzz_vintage_test PRIVATE src)

# Satellite plugin: preset export/import, state round trip, PDC, editor (no BuzzRig dependency).
add_executable(buzzrig_chug_satellite_test tests/buzzrig_chug_satellite_test.cpp src/buzzrig/dsp/ChugShaper.cpp)
target_include_directories(buzzrig_chug_satellite_test PRIVATE src src/buzzrig)
target_compile_definitions(buzzrig_chug_satellite_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_chug_satellite_test PRIVATE
    polypitch_dsp
    buzzrig_card_params
    juce::juce_audio_utils
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

add_executable(buzzrig_tails_probe docs/gojira-measurements/v3/iterations/04-sub-c-tails-probe.cpp)
target_include_directories(buzzrig_tails_probe PRIVATE $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_tails_probe PRIVATE $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_tails_probe PRIVATE BuzzRig buzzrig_card_params)

# Satellite plugins (v3): one file per module in cmake/satellites/.
file(GLOB satellite_cmake CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/satellites/*.cmake")
foreach(satellite_file IN LISTS satellite_cmake)
    include(${satellite_file})
endforeach()
# Note tracker (v3 stage 18): the core is header only (src/buzzrig/dsp/NoteTracker.h).
add_executable(buzzrig_note_tracker_test tests/buzzrig_note_tracker_test.cpp)
target_include_directories(buzzrig_note_tracker_test PRIVATE src)
add_executable(buzzrig_note_tracker_eval tests/buzzrig_note_tracker_eval.cpp)
target_include_directories(buzzrig_note_tracker_eval PRIVATE $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_note_tracker_eval PRIVATE $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_note_tracker_eval PRIVATE BuzzRig buzzrig_card_params)


# Third-party notices: every plugin bundle and interface (after all plugin targets).
include(cmake/Notices.cmake)

# 19-synth-int: stage parity against the real Synth satellite.
add_executable(buzzrig_synth_int_test tests/buzzrig_synth_int_test.cpp)
target_include_directories(buzzrig_synth_int_test PRIVATE $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_synth_int_test PRIVATE $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_synth_int_test PRIVATE BuzzRig BuzzRigNotices juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# 25-flanger: description, stage with the level guard and card, without the processor.
add_executable(buzzrig_flanger_stage_test tests/buzzrig_flanger_stage_test.cpp)
target_include_directories(buzzrig_flanger_stage_test PRIVATE $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_flanger_stage_test PRIVATE $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_flanger_stage_test PRIVATE BuzzRig BuzzRigNotices juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# 25-flanger: the Flanger inside the real processor.
add_executable(buzzrig_flanger_connect_test tests/buzzrig_flanger_connect_test.cpp)
target_include_directories(buzzrig_flanger_connect_test PRIVATE $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_flanger_connect_test PRIVATE $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_flanger_connect_test PRIVATE BuzzRig BuzzRigNotices juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Grain Cloud as BuzzRig runs it: stage, parameters, card (v3 25-cloud).
add_executable(buzzrig_grain_cloud_stage_test tests/buzzrig_grain_cloud_stage_test.cpp)
target_include_directories(buzzrig_grain_cloud_stage_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_grain_cloud_stage_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_grain_cloud_stage_test PRIVATE
    BuzzRig BuzzRigNotices
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Grain Cloud in the real processor (v3 25-cloud).
add_executable(buzzrig_grain_cloud_connect_test tests/buzzrig_grain_cloud_connect_test.cpp)
target_include_directories(buzzrig_grain_cloud_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_grain_cloud_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_grain_cloud_connect_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# 16-creative-live: the data of the live screens and the cores with its probe. No JUCE.
add_executable(buzzrig_live_screen_test tests/buzzrig_live_screen_test.cpp
    src/buzzrig/dsp/BuzzRigEffects.cpp src/buzzrig/dsp/ReverbEngine.cpp)
target_include_directories(buzzrig_live_screen_test PRIVATE src)
target_compile_definitions(buzzrig_live_screen_test PRIVATE JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(buzzrig_live_screen_test PRIVATE juce::juce_audio_basics juce::juce_recommended_config_flags)

# 16-creative-live: the screen data in the real processor.
add_executable(buzzrig_live_screen_connect_test tests/buzzrig_live_screen_connect_test.cpp)
target_include_directories(buzzrig_live_screen_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,INCLUDE_DIRECTORIES>)
target_compile_definitions(buzzrig_live_screen_connect_test PRIVATE
    $<TARGET_PROPERTY:BuzzRig,COMPILE_DEFINITIONS>)
target_link_libraries(buzzrig_live_screen_connect_test PRIVATE
    BuzzRig
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# 09-m4-grid: M4 bench for Transpose (tuning and side lines on frequency pairs).
add_executable(transpose_m4_test tests/transpose_m4_test.cpp)
target_link_libraries(transpose_m4_test PRIVATE polypitch_dsp)

# 09-hq-phase: HQ frequency estimate across FFT bin changes (held phase measurement bin).
add_executable(transpose_anchor_test tests/transpose_anchor_test.cpp)
target_link_libraries(transpose_anchor_test PRIVATE polypitch_dsp)

# 09-hq-track: which previous peak each HQ peak takes its synthesis phase from (journal outside the callback).
add_executable(transpose_track_test tests/transpose_track_test.cpp)
target_link_libraries(transpose_track_test PRIVATE polypitch_dsp)
add_executable(transpose_low_pair_test tests/transpose_low_pair_test.cpp)
target_link_libraries(transpose_low_pair_test PRIVATE polypitch_dsp)

# CTest: registers every test target above (keep this last).
include(cmake/Tests.cmake)
