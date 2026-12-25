#include "Parameters.h"
#include "Presets.h"

#include <cmath>

namespace PhParams
{
const char* const outputOnIds[3] = { signalOn, noiseOn, clockOn };
const juce::StringArray modeNames   { "Sample and hold", "Hold and track" };
const juce::StringArray rangeNames  { "Low", "High" };
const juce::StringArray clockNames  { "Internal", "Notes", "Button only" };
const juce::StringArray sourceNames { "Noise", "CC", "Aftertouch", "Pitch bend", "Velocity" };
const juce::StringArray sendAsNames { "CC", "Note", "Both" };

const juce::StringArray algorithmNames   { "Classic stepped", "Repeatable stepped", "Chaos", "LFO", "Probability LFO", "Downsampled LFO" };
const juce::StringArray sliderMovesNames { "Rhythm", "Both", "Algorithm" };
const juce::StringArray cvFromNames      { "Knob only", "CC 0 to 5 V", "CC -5 to 5 V", "Aftertouch", "Pitch bend", "Velocity" };
const juce::StringArray tempoFromNames   { "Logic", "Tap", "S&H clock" };
const juce::StringArray beatNames        { "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16" };

const juce::StringArray holdFollowsNames { "This clock", "Random beat", "Random clock" };

const juce::StringArray presetNames (PhPresets::kNames, PhPresets::kNum);

juce::String voltText (double v)
{
    const double r = std::round (v * 10.0) / 10.0;
    return (r > 0.0 ? "+" : (r < 0.0 ? "-" : "")) + juce::String (std::fabs (r), 1) + " V";
}

juce::String sliderText (int alg, double slider)
{
    const juce::String percent = juce::String (juce::roundToInt (slider * 100.0)) + "%";
    switch (alg)
    {
        case particlehold::algClassic:    return slider <= 0.0 ? juce::String ("no slew") : "slew " + percent;
        case particlehold::algRepeatable: { const int n = particlehold::RandomEngine::loopSteps (slider); return juce::String (n) + (n == 1 ? " step" : " steps"); }
        case particlehold::algChaos:      return "chaos " + juce::String (juce::roundToInt ((1.0 - slider) * 100.0)) + "%";
        default: break;
    }
    const char* shapes[] = { "sine", "triangle", "ramp", "square", "inv. sine" };
    const char* shorter[] = { "sine", "tri", "ramp", "square", "inv" };
    const double x = slider * 4.0;
    const int k = (int) (x + 0.5);
    if (std::fabs (x - (double) k) < 0.06) return shapes[k];
    return juce::String (shorter[(int) x]) + "-" + shorter[(int) x + 1];
}

juce::String cvText (int alg, double cv, bool locked)
{
    const int percent = juce::roundToInt (cv * 20.0);
    const juce::String sign = (percent >= 0 ? "+" : "-") + juce::String (std::abs (percent)) + "%";
    switch (alg)
    {
        case particlehold::algClassic:    return cv > 0.0 && percent > 0 ? "slew " + sign : "new steps " + juce::String (100 + juce::jmin (0, percent)) + "%";
        case particlehold::algRepeatable: return locked ? "loop locked" : "locks at 4.7 V";
        case particlehold::algChaos:      return "slider " + sign;
        case particlehold::algDownsampledLfo:
            if (cv < -0.05) return juce::String (particlehold::RandomEngine::stepsPerCycle (cv)) + " steps a cycle";
            if (cv > 0.05)
            {
                const double r = particlehold::RandomEngine::freeStepRate (cv);
                return r <= 0.0 ? juce::String ("stalled") : juce::String (r, r < 10.0 ? 1 : 0) + " steps a sec.";
            }
            return "smooth";
        default: return "shape " + sign;
    }
}

juce::String timeText (float ms)
{
    if (ms < kSlewMinMs * 0.5f) return "Off";
    if (ms < 10.0f)    return juce::String (ms, 1) + " ms";
    if (ms < 1000.0f)  return juce::String (juce::roundToInt (ms)) + " ms";
    return juce::String (ms / 1000.0f, 2) + " s";
}

juce::String downText (float ms) { return ms < -0.5f ? juce::String ("Same") : timeText (ms); }

juce::String hzText (double hz)
{
    if (hz < 1.0)  return juce::String (hz, 2) + " Hz";
    if (hz < 10.0) return juce::String (hz, 1) + " Hz";
    return juce::String (juce::roundToInt (hz)) + " Hz";
}

juce::String ccName (int n)
{
    juce::String name;
    switch (n)
    {
        case 0: name = "bank select"; break;   case 1: name = "mod wheel"; break;      case 2: name = "breath"; break;
        case 3: name = "Hillside envelope"; break;  case 4: name = "foot"; break;      case 7: name = "volume"; break;
        case 9: name = "Hillside linear"; break;    case 10: name = "pan"; break;      case 11: name = "expression"; break;
        case 64: name = "sustain"; break;       case 74: name = "brightness"; break;
        case 75: name = "Tyche RVG Signal"; break;  case 77: name = "Tyche RVG Noise"; break;
        case 80: name = "Bryn Function"; break;
        default: break;
    }
    if (n >= 20 && n <= 27) name = "Ogdoad LFO " + juce::String (n - 19);
    const char* drift[] = { "ripple X", "ripple Y", "tide X", "tide Y", "glacier X", "glacier Y", "blend" };
    if (n >= 106 && n <= 112) name = juce::String ("Strange Drift ") + drift[n - 106];
    return "CC " + juce::String (n) + (name.isEmpty() ? juce::String() : " " + name);
}

namespace
{
    using Layout = juce::AudioProcessorValueTreeState::ParameterLayout;

    void addBool (Layout& l, const char* id, const char* name, bool def)
    {
        l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, def));
    }
    void addChoice (Layout& l, const char* id, const char* name, const juce::StringArray& names, int def)
    {
        l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 1 }, name, names, def));
    }
    void addPercent (Layout& l, const char* id, const char* name, float def, int versionHint = 1)
    {
        l.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id, versionHint }, name, juce::NormalisableRange<float> (0.0f, 100.0f, 0.0f), def,
            juce::AudioParameterFloatAttributes()
                .withLabel ("%")
                .withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (v)) + "%"; })
                .withValueFromStringFunction ([] (const juce::String& t) { return t.getFloatValue(); })));
    }
    // The controls added in 0.3.0: version 2.
    void addBool2 (Layout& l, const char* id, const char* name)
    {
        l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 2 }, name, false));
    }
    void addChoice2 (Layout& l, const char* id, const char* name, const juce::StringArray& names, int def)
    {
        l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 2 }, name, names, def));
    }
    void addVolts2 (Layout& l, const char* id, const char* name)
    {
        l.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id, 2 }, name, juce::NormalisableRange<float> (-5.0f, 5.0f, 0.0f), 0.0f,
            juce::AudioParameterFloatAttributes()
                .withLabel ("V")
                .withStringFromValueFunction ([] (float v, int) { return voltText (v); })
                .withValueFromStringFunction ([] (const juce::String& t) { return t.getFloatValue(); })));
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    Layout l;
    addChoice (l, mode, "Mode", modeNames, particlehold::modeSampleHold);
    addPercent (l, level, "Level", 100.0f);
    addBool (l, rectify, "Rectifier", false);
    {
        // The slew: the knob's far left is Off; from there it moves the time on a logarithmic scale, 5 ms to 10 s
        // (equal ratios for equal turns; the centre is 224 ms).
        juce::NormalisableRange<float> r (0.0f, kSlewMaxMs,
            [] (float, float, float x) { return x <= 0.0f ? 0.0f : kSlewMinMs * std::pow (kSlewMaxMs / kSlewMinMs, juce::jlimit (0.0f, 1.0f, x)); },
            [] (float, float, float v) {
                if (v < kSlewMinMs * 0.5f) return 0.0f;
                return juce::jmax (1.0e-4f, std::log (juce::jlimit (kSlewMinMs, kSlewMaxMs, v) / kSlewMinMs) / std::log (kSlewMaxMs / kSlewMinMs)); });
        l.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { slew, 1 }, "Slew", r, 0.0f,
            juce::AudioParameterFloatAttributes()
                .withLabel ("ms")
                .withStringFromValueFunction ([] (float v, int) { return timeText (v); })
                .withValueFromStringFunction ([] (const juce::String& t) {
                    if (t.trim().equalsIgnoreCase ("off")) return 0.0f;
                    const float x = t.getFloatValue();
                    return t.containsIgnoreCase ("ms") || ! t.containsIgnoreCase ("s") ? x : x * 1000.0f; })));
    }
    addPercent (l, rate, "Rate", 50.0f);
    addChoice (l, range, "Range", rangeNames, 0);
    addChoice (l, clock, "Clock", clockNames, particlehold::clockNotes);
    addChoice (l, source, "Source", sourceNames, particlehold::sourceNoise);
    l.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { sourceCc, 1 }, "Source CC", 0, 127, 1));
    addBool (l, trigger, "Trigger button", false);
    l.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { outChannel, 1 }, "MIDI out channel", 1, 16, particlehold::kDefaultChannel));
    addBool (l, signalOn, "Signal out", true);
    addBool (l, noiseOn, "Noise out", false);
    addBool (l, clockOn, "Clock out", true);
    addChoice (l, sendAs, "Send as", sendAsNames, 0);

    // 0.3.0: the random section. Always added at the end.
    addBool2 (l, randomOn, "Random out");
    addBool2 (l, randomClockOn, "Random clock out");
    addChoice2 (l, algorithm, "Random algorithm", algorithmNames, particlehold::algClassic);
    addPercent (l, randomSlider, "Random slider", 0.0f, 2);
    addChoice2 (l, sliderMoves, "Random slider moves", sliderMovesNames, particlehold::movesAlgorithm);
    addBool2 (l, randomLock, "Random lock");
    addVolts2 (l, randomCv, "Random CV");
    addChoice2 (l, randomCvFrom, "Random CV from", cvFromNames, particlehold::cvKnobOnly);
    l.add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { randomCvCc, 2 }, "Random CV CC", 0, 127, 1));
    addVolts2 (l, randomOffset, "Random offset");
    addPercent (l, randomLevel, "Random level", 100.0f, 2);
    addChoice2 (l, randomTempoFrom, "Random tempo from", tempoFromNames, particlehold::tempoLogic);
    addChoice2 (l, randomBeat, "Random beat", beatNames, 4);
    {   // equal ratios for equal turns
        constexpr float lo = (float) particlehold::kTempoMin, hi = (float) particlehold::kTempoMax;
        juce::NormalisableRange<float> r (lo, hi,
            [] (float, float, float x) { return lo * std::pow (hi / lo, juce::jlimit (0.0f, 1.0f, x)); },
            [] (float, float, float v) { return std::log (juce::jlimit (lo, hi, v) / lo) / std::log (hi / lo); });
        l.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { randomTempo, 2 }, "Random tempo", r, 120.0f,
            juce::AudioParameterFloatAttributes()
                .withLabel ("BPM")
                .withStringFromValueFunction ([] (float v, int) { return juce::String (v, v < 100.0f ? 1 : 0) + " BPM"; })
                .withValueFromStringFunction ([] (const juce::String& t) { return t.getFloatValue(); })));
    }

    // 0.4.0. Always added at the end.
    l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { holdFollows, 3 }, "Hold follows", holdFollowsNames, particlehold::followClock));
    l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { countLegato, 3 }, "Count legato", false));
    {   // far left: Same (as Slew); just right of it: Off; then as the Slew knob
        constexpr float offUpTo = 0.05f;
        juce::NormalisableRange<float> r (-1.0f, kSlewMaxMs,
            [] (float, float, float x) { return x <= 0.0f ? -1.0f : (x < offUpTo ? 0.0f : kSlewMinMs * std::pow (kSlewMaxMs / kSlewMinMs, juce::jlimit (0.0f, 1.0f, (x - offUpTo) / (1.0f - offUpTo)))); },
            [] (float, float, float v) {
                if (v < -0.5f) return 0.0f;
                if (v < kSlewMinMs * 0.5f) return offUpTo * 0.5f;
                return offUpTo + (1.0f - offUpTo) * std::log (juce::jlimit (kSlewMinMs, kSlewMaxMs, v) / kSlewMinMs) / std::log (kSlewMaxMs / kSlewMinMs); });
        l.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { slewDown, 3 }, "Slew down", r, -1.0f,
            juce::AudioParameterFloatAttributes()
                .withLabel ("ms")
                .withStringFromValueFunction ([] (float v, int) { return downText (v); })
                .withValueFromStringFunction ([] (const juce::String& t) {
                    if (t.trim().equalsIgnoreCase ("same")) return -1.0f;
                    if (t.trim().equalsIgnoreCase ("off")) return 0.0f;
                    const float x = t.getFloatValue();
                    return t.containsIgnoreCase ("ms") || ! t.containsIgnoreCase ("s") ? x : x * 1000.0f; })));
    }
    // 0.5.0. Always added at the end. "Meta": it moves other controls, and Apple's validator insists that such a
    // control says so.
    l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { preset, 4 }, "Preset", presetNames, 0,
                                                         juce::AudioParameterChoiceAttributes().withMeta (true)));
    return l;
}

particlehold::Settings read (const juce::AudioProcessorValueTreeState& apvts)
{
    auto v = [&] (const char* id) { return apvts.getRawParameterValue (id)->load(); };
    particlehold::Settings s;
    s.mode       = juce::jlimit (0, 1, juce::roundToInt (v (mode)));
    s.level      = juce::jlimit (0.0, 1.0, (double) v (level) / 100.0);
    s.rectify    = v (rectify) >= 0.5f;
    s.slew       = v (slew) < kSlewMinMs * 0.5f ? 0.0 : (double) v (slew) / 1000.0;
    s.rateHz     = particlehold::rateHz ((double) v (rate) / 100.0, juce::roundToInt (v (range)) == 1);
    s.clock      = juce::jlimit (0, 2, juce::roundToInt (v (clock)));
    s.source     = juce::jlimit (0, 4, juce::roundToInt (v (source)));
    s.sourceCc   = juce::jlimit (0, 127, juce::roundToInt (v (sourceCc)));
    s.outChannel = juce::jlimit (1, 16, juce::roundToInt (v (outChannel)));
    s.outOn[particlehold::outSignal] = v (signalOn) >= 0.5f;
    s.outOn[particlehold::outNoise]  = v (noiseOn) >= 0.5f;
    s.pulseOn[particlehold::kClockIndex] = v (clockOn) >= 0.5f;
    s.sendAs     = juce::jlimit (0, 2, juce::roundToInt (v (sendAs)));
    s.holdFollows = juce::jlimit (0, 2, juce::roundToInt (v (holdFollows)));
    s.countLegato = v (countLegato) >= 0.5f;
    s.slewDown    = v (slewDown) < -0.5f ? -1.0 : (v (slewDown) < kSlewMinMs * 0.5f ? 0.0 : (double) v (slewDown) / 1000.0);
    auto& r = s.random;
    r.outOn     = v (randomOn) >= 0.5f;
    r.clockOn   = v (randomClockOn) >= 0.5f;
    r.algorithm = juce::jlimit (0, 5, juce::roundToInt (v (algorithm)));
    r.slider    = juce::jlimit (0.0, 1.0, (double) v (randomSlider) / 100.0);
    r.moves     = juce::jlimit (0, 2, juce::roundToInt (v (sliderMoves)));
    r.lock      = v (randomLock) >= 0.5f;
    r.cv        = juce::jlimit (-5.0, 5.0, (double) v (randomCv));
    r.cvSource  = juce::jlimit (0, 5, juce::roundToInt (v (randomCvFrom)));
    r.cvCc      = juce::jlimit (0, 127, juce::roundToInt (v (randomCvCc)));
    r.offset    = juce::jlimit (-5.0, 5.0, (double) v (randomOffset));
    r.level     = juce::jlimit (0.0, 1.0, (double) v (randomLevel) / 100.0);
    r.tempo     = juce::jlimit (0, 2, juce::roundToInt (v (randomTempoFrom)));
    r.beat      = juce::jlimit (0, particlehold::kNumBeats - 1, juce::roundToInt (v (randomBeat)));
    r.bpm       = (double) v (randomTempo);
    return s;
}
}
