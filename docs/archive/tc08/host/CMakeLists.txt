cmake_minimum_required(VERSION 3.22)
project(tc08_format_check VERSION 1.0.0 LANGUAGES C CXX OBJC OBJCXX)

# TC-08: offline host that loads the built BuzzRig AU and VST3 through JUCE's plugin-hosting
# code and drives Transpose/Chug through each format's own parameter API.
set(CMAKE_CXX_STANDARD 17)
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../../../../third_party/JUCE ${CMAKE_BINARY_DIR}/JUCE)

juce_add_console_app(tc08_format_check PRODUCT_NAME "tc08_format_check")
target_sources(tc08_format_check PRIVATE format_check.cpp)
target_compile_definitions(tc08_format_check PRIVATE
    JUCE_PLUGINHOST_AU=1
    JUCE_PLUGINHOST_VST3=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)
target_link_libraries(tc08_format_check PRIVATE
    juce::juce_audio_processors
    juce::juce_audio_formats
    juce::juce_audio_utils
    juce::juce_recommended_config_flags)
