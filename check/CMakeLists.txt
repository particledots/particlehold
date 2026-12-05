# euclideanCheck: a console program that runs the plugin layer (controls, saved state, the MIDI path) without a host.
# It compiles the plugin's own source files, so what it checks is what Logic gets.
# Not part of the plugin; the build workflow runs it on every push.

juce_add_console_app(euclideanCheck PRODUCT_NAME "euclideanCheck")

target_sources(euclideanCheck PRIVATE
    Check.cpp
    ../plugin/Source/Parameters.cpp
    ../plugin/Source/PluginProcessor.cpp
)

target_include_directories(euclideanCheck PRIVATE ../plugin/Source)

target_compile_definitions(euclideanCheck PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_ALSA=0
    JUCE_JACK=0
    JUCE_MODAL_LOOPS_PERMITTED=0
    JucePlugin_Name="Euclidean Rhythm"
    JucePlugin_VersionString="${PROJECT_VERSION}"
)

target_link_libraries(euclideanCheck
    PRIVATE
        euclid_engine
        juce::juce_audio_processors
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)
