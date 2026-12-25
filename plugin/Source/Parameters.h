// Every control of particlehold, as Logic sees it.
//
// IMPORTANT: these ids, their order, ranges and menu lists were fixed in the first build (0.1.0) and must never
// change. Saved projects and automation refer to them.
// If something must be added one day, add it at the END with ParameterID version 2.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <particlehold/Engine.h>

namespace PhParams
{
    inline constexpr const char* mode       = "mode";        // Sample and hold / Hold and track
    inline constexpr const char* level      = "level";       // 0 .. 100 %
    inline constexpr const char* rectify    = "rectify";     // the rectifier, off / on
    inline constexpr const char* slew       = "slew";        // Off, 5 ms .. 10 s
    inline constexpr const char* rate       = "rate";        // 0 .. 100 % (Hz for the Range)
    inline constexpr const char* range      = "range";       // Low / High
    inline constexpr const char* clock      = "clock";       // Internal / Notes / Button only
    inline constexpr const char* source     = "source";      // Noise / CC / Aftertouch / Pitch bend / Velocity
    inline constexpr const char* sourceCc   = "sourceCc";    // 0 .. 127
    inline constexpr const char* trigger    = "trigger";     // the panel's Trigger button (never saved as held)
    inline constexpr const char* outChannel = "outChannel";  // 1 .. 16
    inline constexpr const char* signalOn   = "signalOn";    // Signal output on
    inline constexpr const char* noiseOn    = "noiseOn";     // Noise output on
    inline constexpr const char* clockOn    = "clockOn";     // Clock output on
    inline constexpr const char* sendAs     = "sendAs";      // CC / Note / Both

    // The random section, added at the end in 0.3.0 (ParameterID version 2). Fixed from now on too.
    inline constexpr const char* randomOn      = "randomOn";       // Random output on
    inline constexpr const char* randomClockOn = "randomClockOn";  // Random clock output on
    inline constexpr const char* algorithm     = "algorithm";      // the six algorithms
    inline constexpr const char* randomSlider  = "randomSlider";   // 0 .. 100 %
    inline constexpr const char* sliderMoves   = "sliderMoves";    // Rhythm / Both / Algorithm (the three-way toggle)
    inline constexpr const char* randomLock    = "randomLock";     // off / on
    inline constexpr const char* randomCv      = "randomCv";       // -5 .. +5 V
    inline constexpr const char* randomCvFrom  = "randomCvFrom";   // Knob only / CC .. / Aftertouch / Pitch bend / Velocity
    inline constexpr const char* randomCvCc    = "randomCvCc";     // 0 .. 127
    inline constexpr const char* randomOffset  = "randomOffset";   // -5 .. +5 V
    inline constexpr const char* randomLevel   = "randomLevel";    // 0 .. 100 %
    inline constexpr const char* randomTempoFrom = "randomTempoFrom";  // Logic / Tap / S&H clock
    inline constexpr const char* randomBeat    = "randomBeat";     // 4 bars .. 1/16
    inline constexpr const char* randomTempo   = "randomTempo";    // 10 .. 300 BPM

    // Added at the end in 0.4.0 (ParameterID version 3).
    inline constexpr const char* holdFollows   = "holdFollows";    // This clock / Random beat / Random clock
    inline constexpr const char* countLegato   = "countLegato";    // off / on
    inline constexpr const char* slewDown      = "slewDown";       // Same (-1), Off (0), 5 ms .. 10 s

    // Added at the end in 0.5.0 (ParameterID version 4).
    inline constexpr const char* preset        = "preset";         // Init and twelve (Presets.h)

    inline constexpr float kSlewMinMs = 5.0f, kSlewMaxMs = 10000.0f;

    extern const char* const outputOnIds[3];       // signalOn, noiseOn, clockOn
    extern const juce::StringArray modeNames;      // Sample and hold, Hold and track
    extern const juce::StringArray rangeNames;     // Low, High
    extern const juce::StringArray clockNames;     // Internal, Notes, Button only
    extern const juce::StringArray sourceNames;    // Noise, CC, Aftertouch, Pitch bend, Velocity
    extern const juce::StringArray sendAsNames;    // CC, Note, Both

    extern const juce::StringArray algorithmNames;    // Classic stepped .. Downsampled LFO
    extern const juce::StringArray sliderMovesNames;  // Rhythm, Both, Algorithm
    extern const juce::StringArray cvFromNames;       // Knob only .. Velocity
    extern const juce::StringArray tempoFromNames;    // Logic, Tap, S&H clock
    extern const juce::StringArray holdFollowsNames;  // This clock, Random beat, Random clock
    extern const juce::StringArray beatNames;         // 4 bars .. 1/16

    extern const juce::StringArray presetNames;       // Init .. Your Pulse (Presets.h)

    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // The current values, for the engine.
    particlehold::Settings read (const juce::AudioProcessorValueTreeState& apvts);

    juce::String timeText (float ms);   // "Off", "5.0 ms", "300 ms", "1.20 s"
    juce::String downText (float ms);   // "Same", or as timeText
    juce::String hzText (double hz);    // "0.45 Hz", "12 Hz"
    juce::String voltText (double v);   // "0.0 V", "+1.5 V"
    // What the random slider and the CV do at the moment, in words.
    juce::String sliderText (int alg, double slider);
    juce::String cvText (int alg, double cv, bool locked);
    juce::String ccName (int number);   // "CC 1 mod wheel"
}
