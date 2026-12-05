// The Euclidean rhythm engine: a line-by-line C++ copy of euclidean_rhythm_generator.js (the Scripter script in
// tools/script). Plain C++17, no JUCE. It works in beats, exactly as the script does: each block it is told where the
// playhead is (start and end beat, playing or not) and it reports the notes the script would send, at the beats the
// script would send them. The plugin layer turns beats into samples.
//
// Everything that decides a note (the order of the steps, the order of the random numbers, every floor and every
// comparison) follows the script, so that with the same random numbers the C++ gives exactly the same notes at
// exactly the same beats. The equivalence test (engine/tests/equivalence_test.js) runs the real script in Node.js
// next to this engine and checks it.

#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

namespace euclid
{
inline constexpr int kNumVoices = 4;
inline constexpr int kNumRates = 6;
inline constexpr int kMaxSteps = 32;

// RATE_BEATS in the script, the same expressions.
inline const double kRateBeats[kNumRates] = { 1.0, 0.5, (1.0 / 3.0), 0.25, (1.0 / 6.0), 0.125 };
inline const char* const kRateLabels[kNumRates] = { "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32" };

// The script's defaults.
inline constexpr int kDefaultNote[kNumVoices]     = { 36, 38, 42, 39 };
inline constexpr int kDefaultSteps[kNumVoices]    = { 16, 16, 16, 12 };
inline constexpr int kDefaultHits[kNumVoices]     = { 4, 3, 7, 5 };
inline constexpr int kDefaultRotation[kNumVoices] = { 0, 4, 0, 2 };
inline constexpr int kDefaultMutation[kNumVoices] = { 15, 15, 20, 25 };
inline constexpr int kDefaultVelocity[kNumVoices] = { 100, 95, 80, 85 };
inline constexpr int kDefaultGate[kNumVoices]     = { 40, 40, 30, 35 };
inline constexpr int kDefaultRate = 3;   // 1/16

// One voice's controls, as the script's GetParameter returns them.
struct VoiceParams
{
    double enabled = 1, note = 36, steps = 16, hits = 4, rotation = 0, rate = kDefaultRate, mutation = 15,
           velocity = 100, gate = 40;
};

struct Params
{
    std::array<VoiceParams, kNumVoices> voice;
    Params();   // the script's defaults
};

// GetTimingInfo() in the script.
struct Timing
{
    bool playing = false;
    double blockStartBeat = 0, blockEndBeat = 0;
};

struct NoteSink
{
    virtual ~NoteSink() = default;
    // noteOn.sendAtBeat(beat) and noteOff.sendAtBeat(offBeat) in the script, in that order. Velocity 1..127.
    virtual void note (int voice, double beat, int pitch, int velocity, double offBeat) = 0;
};

// Math.random(): a number in [0, 1). The plugin uses its own; the tests use the same sequence on both sides.
using Random = std::function<double()>;

// Bjorklund's algorithm (euclideanRhythm in the script) and rotateArray.
std::vector<bool> euclideanRhythm (int steps, int hits);
std::vector<bool> rotateArray (const std::vector<bool>& arr, int rotation);

class Engine
{
public:
    explicit Engine (Random random);

    void setParams (const Params& p) { params = p; }
    const Params& getParams() const { return params; }

    // ParameterChanged(0, value > 0) and HandleMIDI(NoteOn) in the script: every voice back to its pure shape.
    void resetAllMutations();

    // ProcessMIDI() in the script.
    void process (const Timing& t, NoteSink& sink);

    // Back to the state the script has just after Run (patterns forgotten, every voice at step 0).
    void clear();

    // For the checks and (later) the panel.
    const std::vector<bool>& currentPattern (int v) const { return current[(size_t) v]; }
    const std::vector<bool>& basePattern (int v) const { return base[(size_t) v]; }
    int stepIndex (int v) const { return stepIdx[(size_t) v]; }

private:
    void ensurePatternCurrent (int v);
    void scheduleVoiceStep (int v, double beat, NoteSink& sink);
    std::vector<bool> mutatePattern (const std::vector<bool>& pattern);
    static double jsRound (double x);

    Random random;
    Params params;
    std::array<std::vector<bool>, kNumVoices> base, current;
    std::array<int, kNumVoices> stepIdx {};
    std::array<double, kNumVoices> lastStepBeat {};
    std::array<double, kNumVoices> cachedSteps {}, cachedHits {}, cachedRotation {};
    bool havePrevEnd = false;
    double prevBlockEndBeat = 0;
};

// The same random numbers on both sides of the equivalence test: mulberry32, as a [0, 1) double.
struct Mulberry32
{
    std::uint32_t a;
    explicit Mulberry32 (std::uint32_t seed) : a (seed) {}
    double operator()()
    {
        a += 0x6D2B79F5u;
        std::uint32_t t = a;
        t = (t ^ (t >> 15)) * (t | 1u);
        t ^= t + (t ^ (t >> 7)) * (t | 61u);
        t = t ^ (t >> 14);
        return (double) t / 4294967296.0;
    }
};
}
