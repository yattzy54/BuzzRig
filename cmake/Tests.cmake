# CTest registration (v3 card 16-test-runner). Include after every test target, in the same directory.
# Every *_test executable (and dsp_benchmark) is registered automatically; any other executable has to be listed in
# BUZZRIG_NON_TESTS, otherwise configure fails, so a new test cannot be left out by accident.
#   cmake --build <dir> --target buzzrig_tests && ctest --test-dir <dir> -j 6 --output-on-failure

set(BUZZRIG_NON_TESTS
    buzzrig_render pitch_cli splice_cli
    buzzrig_nam_probe buzzrig_tails_probe buzzrig_note_tracker_eval
    buzzrig_mir_bench buzzrig_nam_control)

# Tests that drive the CoreFoundation run loop: not built and not registered outside macOS.
set(BUZZRIG_MACOS_TESTS
    buzzrig_amp_cab_choice_test buzzrig_amp_voices_test buzzrig_buzz_mzero_test buzzrig_cab_align_connect_test buzzrig_cab_clean_law_test buzzrig_cab_level_law_test buzzrig_cab_slots_connect_test
    buzzrig_chug_satellite_test buzzrig_crush_connect_test buzzrig_fx_tails_connect_test buzzrig_gate_ui_test buzzrig_ir_slots_ui_test
    buzzrig_integration_ui_test buzzrig_nam_start_test buzzrig_notices_ui_test buzzrig_old_names_test buzzrig_pedal_ui_test buzzrig_presets_test
    buzzrig_relink_test buzzrig_rig_ab_test buzzrig_routing_test buzzrig_shimmer_freeze_test buzzrig_stale_sections_test polyshift_notices_ui_test)

# Timeouts in seconds, at least 5x the time measured on an M-series Mac with 4 tests in parallel (22.12.2026).
set(BUZZRIG_DEFAULT_TIMEOUT 120)
set(BUZZRIG_TIMEOUT_buzzrig_amp_swap_test 400)            # 49 s with the DI
set(BUZZRIG_TIMEOUT_buzzrig_amp_swap_test_di 400)
set(BUZZRIG_TIMEOUT_buzzrig_boost_connect_test 600)       # 124 s
set(BUZZRIG_TIMEOUT_buzzrig_cab_mics_test 900)            # 100-420 s, with the load of the machine
set(BUZZRIG_TIMEOUT_buzzrig_crush_connect_test 200)
set(BUZZRIG_TIMEOUT_buzzrig_doubler_layout_test 600)      # 109 s
set(BUZZRIG_TIMEOUT_buzzrig_eq_position_test 400)         # 36 s
set(BUZZRIG_TIMEOUT_buzzrig_fx_tails_test 400)            # 50 s
set(BUZZRIG_TIMEOUT_buzzrig_glitch_connect_test 400)      # 45 s
set(BUZZRIG_TIMEOUT_buzzrig_glitch_connect_test_di 600)
set(BUZZRIG_TIMEOUT_buzzrig_integration_ui_test 700)   # 133 s, longer while the mouse is used
set(BUZZRIG_TIMEOUT_buzzrig_multivoicer_connect_test 600)
set(BUZZRIG_TIMEOUT_buzzrig_multivoicer_connect_test_di 600)
set(BUZZRIG_TIMEOUT_buzzrig_multivoicer_test 400)         # 55 s
set(BUZZRIG_TIMEOUT_buzzrig_pedal_chain_test 900)         # 170 s
set(BUZZRIG_TIMEOUT_buzzrig_presets_test 400)             # 36 s
set(BUZZRIG_TIMEOUT_buzzrig_radio_connect_test 200)       # 15 s
set(BUZZRIG_TIMEOUT_buzzrig_radio_connect_test_di 400)    # 48 s
set(BUZZRIG_TIMEOUT_buzzrig_rig_ab_test 600)              # 70 s
set(BUZZRIG_TIMEOUT_buzzrig_rig_ab_test_di 900)           # 150 s
set(BUZZRIG_TIMEOUT_buzzrig_stale_sections_test 600)      # 80 s
set(BUZZRIG_TIMEOUT_buzzrig_trance_gate_connect_test 600) # 110 s
set(BUZZRIG_TIMEOUT_buzzrig_transpose_parity_test 400)    # 47 s
set(BUZZRIG_TIMEOUT_buzzrig_transpose_parity_test_di 600)
set(BUZZRIG_TIMEOUT_buzzrig_voice_edit_test 400)          # 60 s
set(BUZZRIG_TIMEOUT_splice_unison_test 300)               # 44 s
set(BUZZRIG_TIMEOUT_transpose_m4_test 300)                # 34 s under load
set(BUZZRIG_TIMEOUT_transpose_low_pair_test 400)          # 55 s
set(BUZZRIG_TIMEOUT_transpose_track_test 400)             # 53 s

# Tests that run more checks with a DI WAV as argv[1]. The extra run is labelled `di` and is reported as skipped
# when the file is absent (DI recordings are local and not in Git).
set(BUZZRIG_DI_TESTS buzzrig_amp_swap_test buzzrig_glitch_connect_test buzzrig_multivoicer_connect_test buzzrig_radio_connect_test buzzrig_rig_ab_test buzzrig_shimmer_satellite_test buzzrig_transpose_parity_test transpose_m4_test)
set(BUZZRIG_TEST_DI "${CMAKE_CURRENT_SOURCE_DIR}/docs/archive/v2/ab-verification/work/in/DI_A01.wav"
    CACHE FILEPATH "DI WAV (48 kHz) for the tests labelled 'di'")

# Each test gets its own directory, emptied before the run, with a private home and TMPDIR inside: parallel runs
# (also from other build directories) do not share fixtures, and the user's settings files are never touched.
function(buzzrig_register_test name target)
    set(timeout ${BUZZRIG_DEFAULT_TIMEOUT})
    if(DEFINED BUZZRIG_TIMEOUT_${name})
        set(timeout ${BUZZRIG_TIMEOUT_${name}})
    endif()
    set(work "${CMAKE_CURRENT_BINARY_DIR}/test-work/${name}")
    add_test(NAME ${name} COMMAND ${CMAKE_COMMAND}
        "-DTEST_EXE=$<TARGET_FILE:${target}>" "-DTEST_WORK_DIR=${work}" ${ARGN}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/RunTest.cmake")
    # CFFIXED_USER_HOME redirects the home directory on macOS (JUCE temp and app data), HOME and TMPDIR on Linux.
    set_tests_properties(${name} PROPERTIES
        TIMEOUT ${timeout}
        ENVIRONMENT "HOME=${work}/home;CFFIXED_USER_HOME=${work}/home;TMPDIR=${work}/tmp/")
endfunction()

add_custom_target(buzzrig_tests)
get_property(all_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(target IN LISTS all_targets)
    get_target_property(type ${target} TYPE)
    if(NOT type STREQUAL "EXECUTABLE" OR target MATCHES "_Standalone$|^juce_" OR target IN_LIST BUZZRIG_NON_TESTS)
        continue()
    endif()
    if(NOT target MATCHES "_test$" AND NOT target STREQUAL "dsp_benchmark")
        message(FATAL_ERROR "Executable '${target}' is neither a test (*_test) nor listed in BUZZRIG_NON_TESTS "
                            "(cmake/Tests.cmake)")
    endif()
    if(NOT APPLE)
        if(target IN_LIST BUZZRIG_MACOS_TESTS)
            set_target_properties(${target} PROPERTIES EXCLUDE_FROM_ALL TRUE)
            continue()
        endif()
        # Test targets compile JUCE modules themselves: no WebKit/GTK and libcurl headers needed.
        target_compile_definitions(${target} PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    endif()
    add_dependencies(buzzrig_tests ${target})
    buzzrig_register_test(${target} ${target})
    if(target IN_LIST BUZZRIG_DI_TESTS)
        buzzrig_register_test(${target}_di ${target} "-DTEST_DI=${BUZZRIG_TEST_DI}")
        set_tests_properties(${target}_di PROPERTIES LABELS di SKIP_REGULAR_EXPRESSION "BUZZRIG_TEST_SKIPPED")
    endif()
endforeach()
