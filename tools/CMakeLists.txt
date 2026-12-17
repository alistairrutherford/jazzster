# Headless check: runs the real processor offline, writes a WAV + MIDI of a short progression and a PNG of the editor.
juce_add_console_app(jazzster_render PRODUCT_NAME "jazzster_render")

target_sources(jazzster_render PRIVATE
    render.cpp
    ${PROJECT_SOURCE_DIR}/plugin/Source/PluginProcessor.cpp
    ${PROJECT_SOURCE_DIR}/plugin/Source/PluginEditor.cpp
    ${PROJECT_SOURCE_DIR}/plugin/Source/InfoView.cpp
    ${PROJECT_SOURCE_DIR}/plugin/Source/PianoSynth.cpp
    ${PROJECT_SOURCE_DIR}/plugin/Source/LibraryIO.cpp
    ${PROJECT_SOURCE_DIR}/plugin/Source/Presets.cpp
    ${PROJECT_SOURCE_DIR}/plugin/Source/MidiExport.cpp
    ${PROJECT_SOURCE_DIR}/plugin/Source/VoicingImport.cpp)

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

# Voicing-library tool: take-sheet template, export, import from a MIDI recording, voice-leading check.
juce_add_console_app(jazzster_voicings PRODUCT_NAME "jazzster_voicings")

target_sources(jazzster_voicings PRIVATE
    voicings.cpp
    ${PROJECT_SOURCE_DIR}/plugin/Source/LibraryIO.cpp
    ${PROJECT_SOURCE_DIR}/plugin/Source/VoicingImport.cpp)

target_include_directories(jazzster_voicings PRIVATE ${PROJECT_SOURCE_DIR}/plugin/Source)
target_compile_definitions(jazzster_voicings PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)

target_link_libraries(jazzster_voicings
    PRIVATE
        chordcore
        juce::juce_core
        juce::juce_audio_basics
    PUBLIC
        juce::juce_recommended_config_flags)

# Real-time hardening checks: audio-thread allocations, concurrency, stuck notes, CPU, bypass, corrupt state.
# macOS only: the allocation counter interposes malloc from a preloaded dylib.
if(APPLE)
    add_library(jazzster_allochook SHARED allochook.c)

    juce_add_console_app(jazzster_stress PRODUCT_NAME "jazzster_stress")
    target_sources(jazzster_stress PRIVATE
        stress.cpp
        ${PROJECT_SOURCE_DIR}/plugin/Source/PluginProcessor.cpp
        ${PROJECT_SOURCE_DIR}/plugin/Source/PluginEditor.cpp
    ${PROJECT_SOURCE_DIR}/plugin/Source/InfoView.cpp
        ${PROJECT_SOURCE_DIR}/plugin/Source/PianoSynth.cpp
        ${PROJECT_SOURCE_DIR}/plugin/Source/LibraryIO.cpp
        ${PROJECT_SOURCE_DIR}/plugin/Source/Presets.cpp
        ${PROJECT_SOURCE_DIR}/plugin/Source/MidiExport.cpp)
    target_include_directories(jazzster_stress PRIVATE ${PROJECT_SOURCE_DIR}/plugin/Source)
    target_compile_definitions(jazzster_stress PRIVATE
        JucePlugin_Name="Jazzster"
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JAZZSTER_ALLOCHOOK_PATH="$<TARGET_FILE:jazzster_allochook>")
    add_dependencies(jazzster_stress jazzster_allochook)
    target_link_libraries(jazzster_stress
        PRIVATE
            chordcore
            juce::juce_audio_utils
            juce::juce_audio_processors
            juce::juce_gui_basics
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags)
endif()
