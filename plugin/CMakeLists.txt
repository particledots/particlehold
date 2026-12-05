# The Euclidean plugin wrapper: what Logic sees (an AU MIDI effect, type aumi) and its controls. Milestone 1 has no
# panel of its own: Logic shows its generic controls. The rhythm itself lives in ../engine.
#
# The identifiers below were chosen for the first build (0.1.0) and must never change (Logic finds saved projects'
# plugins by them). The NAME Logic shows (PLUGIN_NAME) can change later, as Hillside became Envra ASDR.
# Plugin code Eucr: not used by any other particledots plugin (Phld, Hlsd, Ogd1, Sdr1, Cmpl, Cnto, Pdwr, PdwS, Bead,
# Smru, Bryn). Declared as a MIDI effect the same way as Tyche RVG, Bryn, Hillside, Ogdoad and Strange Drift.

juce_add_plugin(euclidean
    COMPANY_NAME                "particledots"
    BUNDLE_ID                   com.particledots.euclidean
    PLUGIN_MANUFACTURER_CODE    Pdot
    PLUGIN_CODE                 Eucr
    FORMATS                     AU VST3
    PRODUCT_NAME                "euclidean"
    PLUGIN_NAME                 "Euclidean Rhythm"
    DESCRIPTION                 "Four-voice Euclidean rhythm generator with mutation (from the particledots Scripter script)"
    IS_SYNTH                    FALSE
    IS_MIDI_EFFECT              TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           TRUE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Fx
    AU_MAIN_TYPE                kAudioUnitType_MIDIProcessor
)

target_sources(euclidean PRIVATE
    Source/Parameters.h
    Source/Parameters.cpp
    Source/PluginProcessor.h
    Source/PluginProcessor.cpp
)

target_compile_definitions(euclidean PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(euclidean
    PRIVATE
        euclid_engine
        juce::juce_audio_processors
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)
