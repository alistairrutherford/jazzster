juce_add_plugin(Jazzster
    PRODUCT_NAME                "Jazzster"
    COMPANY_NAME                "Alistair Rutherford"   # the vendor DAWs group plugins under
    COMPANY_WEBSITE             "https://github.com/alistairrutherford/jazzster"
    BUNDLE_ID                   "com.alistairrutherford.jazzster"
    VERSION                     ${PROJECT_VERSION}
    # The plugin's identity: kept from 1.0, so projects that use Jazzster still find it.
    PLUGIN_MANUFACTURER_CODE    Jzst
    PLUGIN_CODE                 Jzcp
    FORMATS                     VST3 Standalone
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           TRUE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD     ${JAZZSTER_COPY_PLUGINS}
    VST3_CATEGORIES             Instrument Synth
    MICROPHONE_PERMISSION_ENABLED FALSE)

target_sources(Jazzster PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/InfoView.cpp
    Source/PianoSynth.cpp
    Source/LibraryIO.cpp
    Source/Presets.cpp
    Source/MidiExport.cpp)

target_compile_definitions(Jazzster PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(Jazzster
    PRIVATE
        chordcore
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
