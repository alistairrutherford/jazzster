# Headless check: runs the real processor offline, writes a WAV + MIDI of a short progression and a PNG of the editor.
juce_add_console_app(jazzster_render PRODUCT_NAME "jazzster_render")

target_sources(jazzster_render PRIVATE
    render.cpp
    ${PROJECT_SOURCE_DIR}/plugin/Source/PluginProcessor.cpp
    ${PROJECT_SOURCE_DIR}/plugin/Source/PluginEditor.cpp
    ${PROJECT_SOURCE_DIR}/plugin/Source/PianoSynth.cpp)

target_include_directories(jazzster_render PRIVATE ${PROJECT_SOURCE_DIR}/plugin/Source)

target_compile_definitions(jazzster_render PRIVATE
    JucePlugin_Name="Jazzster"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)

target_link_libraries(jazzster_render
    PRIVATE
        chordcore
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags)
