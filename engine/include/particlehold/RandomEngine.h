// The random section (0.3.0): the six algorithms, the rhythm, the tempo, the CV, the lock, the offset and level, and
// the two outputs Random (14-bit CC 94 + 95) and Random clock (CC 92 and / or note C#2). Plain C++, no plugin code.
// It stands beside the sample and hold: it has its own random numbers, CC stream and pulses, and never changes
// anything the sample and hold does or sends (engine/tests/unchanged_test.cpp compares with a frozen 0.2.0 engine).
// Inspired by the Instruo tagh (version 2). The manual was used only to understand what the controls do; it gives no
// maths, so all of it (above all Chaos and the rhythm's odds) is our own.
//
// Per sample:
//   1. The tempo makes beats: Logic's song position, the Tempo knob (Tap), or the sample and hold's own clock.
//   2. The rhythm splits each beat into 1, 2, 3 or 4 equal pulses (always 1 when the slider moves the algorithm only).
//   3. The algorithm steps at each pulse, or runs as an LFO.
//   4. Lock, then the offset, then the level. 0 V is the middle (8192).

#pragma once

#include "particlehold/CcStream.h"
#include "particlehold/Glide.h"
#include "particlehold/Noise.h"
#include "particlehold/Outputs.h"
#include "particlehold/RandomClockOut.h"

#include <cstdint>

namespace particlehold
{
    enum Algorithm { algClassic = 0, algRepeatable, algChaos, algLfo, algRhythmLfo, algDownsampledLfo, kNumAlgorithms };   // the Algorithm menu
    enum SliderMoves { movesRhythm = 0, movesBoth = 1, movesAlgorithm = 2 };             // the toggle: up, centre, down
    enum CvSource { cvKnobOnly = 0, cvCcPositive, cvCcBipolar, cvAftertouch, cvPitchBend, cvVelocity, kNumCvSources };
    enum TempoSource { tempoLogic = 0, tempoTap = 1, tempoHoldClock = 2 };               // the Tempo menu

    inline constexpr int kNumBeats = 7;
    inline constexpr double kBeatQuarters[kNumBeats] = { 16.0, 8.0, 4.0, 2.0, 1.0, 0.5, 0.25 };   // 4 bars (of 4/4) .. 1/16
    inline constexpr double kTempoMin = 10.0, kTempoMax = 300.0;    // BPM
    inline constexpr double kCvVolts = 5.0, kLockVolts = 4.71;      // the manual's threshold for Repeatable
    inline constexpr int kLoopSize = 16;
    inline constexpr double kFastestPulses = 40.0;                  // a second: the most that surely reaches Logic
    inline constexpr double kTempoGlideSeconds = 0.5;

    struct RandomSettings
    {
        bool   outOn = false, clockOn = false;
        int    algorithm = algClassic;
        double slider = 0.0;               // 0 .. 1
        int    moves = movesAlgorithm;
        bool   lock = false;
        double cv = 0.0;                   // the knob, volts
        int    cvSource = cvKnobOnly;
        int    cvCc = 1;
        double offset = 0.0;               // volts
        double level = 1.0;                // 0 .. 1
        int    tempo = tempoLogic;
        int    beat = 4;                   // index into kBeatQuarters
        double bpm = 120.0;                // the Tempo knob
        bool   drivesHold = false;         // 0.4.0: the sample and hold follows it: it runs even with both outputs off
        unsigned taps = 0;                 // goes up by one at each tap that set a tempo: the beat starts there
    };

    // Logic's transport at the start of a block.
    struct Transport
    {
        bool playing = false;
        double bpm = 120.0;
        double ppq = 0.0;                  // song position in quarter notes
        bool hasPpq = false;
        bool looping = false;
        double loopStart = 0.0, loopEnd = 0.0;
    };

    // One sample, for the tests.
    struct RandomTrace { double raw, volts; bool beat, pulse; int split; };

    struct RandomScopePoint { float output; bool beat, pulse; };   // every 10 ms

    class RandomEngine
    {
    public:
        RandomEngine();
        void setSeed (std::uint64_t seed);
        void prepare (double sampleRate);

        void apply (const RandomSettings& s, int channel, int sendAs, long long abs, MidiSink& sink);   // at a block's start
        void moveChannel (int oldChannel, MidiSink& sink) { cc.moveChannel (oldChannel, 0, sink); }
        void beginBlock (const Transport& t, int numSamples);
        void step (long long abs, int offset, bool holdClockRose, double cvVolts, MidiSink& sink);
        // 0.4.0, for the sample and hold: a gate at each beat, or at each pulse of the Random clock, high for the first
        // half; and whether one began at the sample just stepped.
        bool holdGate (bool pulses) const { return (pulses ? pulseGateLeft : beatGateLeft) > 0; }
        bool holdRose (bool pulses) const { return pulses ? pulseNow : beatNow; }
        void flush (int channel, MidiSink& sink) { cc.flush (channel, sink); }
        void rest (long long abs, MidiSink& sink);
        void closeClock (int offset, MidiSink& sink) { pulseOut.close (offset, sink); }

        // What the panel shows.
        double output() const      { return volts / (2.0 * kCvVolts) + 0.5; }   // 0 .. 1
        bool asleep() const        { return ! awake; }   // both outputs off and the hold not following: nothing runs
        bool running() const       { return live; }
        bool locked() const        { return lockedNow; }
        bool gliding() const       { return live && active.algorithm == algClassic && glide.isGliding(); }
        unsigned beats() const     { return beatCount; }
        double cvNow() const       { return cvSeen; }
        const CcStream& ccStream() const { return cc; }
        const RandomClockOut& clockOut() const { return pulseOut; }
        static constexpr int kScopeSize = 512;
        const RandomScopePoint& scopePoint (unsigned long long i) const { return scope[i % kScopeSize]; }
        unsigned long long scopeCount() const { return scopeMade; }

        // Saved with the project: the last 16 steps of Repeatable (oldest first, -1 .. +1), and where the slider was
        // for the algorithm before the toggle went to Rhythm.
        void getLoop (float out[kLoopSize]) const;
        void setLoop (const float in[kLoopSize]);
        double heldSlider() const        { return held; }
        void setHeldSlider (double v)    { held = v; }

        RandomTrace* traceTo = nullptr;    // tests only: where this sample's trace goes

        // The LFO's shapes at a phase (0 .. 1), -1 .. +1. position: 0 sine, 1 triangle, 2 ramp, 3 square, 4 inverted
        // sine, 5 inverted triangle, 6 falling saw, 7 inverted square, 8 = 0 again; in between, a crossfade.
        static double wave (double position, double phase);
        static int loopSteps (double slider) { return 1 + (int) (slider * 15.0 + 0.5); }
        static int stepsPerCycle (double cv);          // Downsampled LFO, negative CV: 32 .. 2
        static double freeStepRate (double cv);        // Downsampled LFO, positive CV: steps a second (0 = stalled)
        static int splitsAllowed (double slider);      // the rhythm: 1 .. 4 kinds of split

    private:
        struct Ramp   // a rate that glides to its target in equal ratios
        {
            double now = 2.0, target = 2.0, factor = 1.0;
            long long left = 0;
            void snap (double r) { now = target = r; left = 0; }
            void go (double r, double samples);
            void next() { if (left > 0) { now *= factor; if (--left == 0) now = target; } }
        };
        struct Chaos { int kind = 0; double from = 0, a = 0, b = 0, cycles = 1, length = 1; long long n = 0; };

        void resetBeats();                                    // everything about the tempo and the algorithm to its start
        double uniform() { return noise.next(); }             // -1 .. +1
        double chance() { return (noise.next() + 1.0) * 0.5; }   // 0 .. 1
        void chooseSplit();
        void stepAlgorithm (double lengthSamples, double cv);
        double chaosValue();
        double lfo (double cv, bool& stepped);

        RandomSettings active;
        Transport transport;
        Noise noise;
        CcStream cc;
        RandomClockOut pulseOut;
        double sampleRate = 48000.0;

        // tempo
        int blockSize = 0, lastBlockSize = 0;
        double ppqStart = 0.0, ppqStep = 0.0;
        long long inBlock = 0;
        bool synced = false;
        double lastPos = 0.0, beatIndex = 0.0;
        Ramp beatRate, lfoRate;              // beats a second (Tap); the LFO's (Tap and S&H clock)
        double frac = 0.0, beatSamples = 24000.0;
        bool tapPending = false;
        long long sinceTick = -1;            // S&H clock: samples since the last tick; -1: none yet
        double tickLength = 0.0;             // 0: not known yet

        // the sample and hold's gates: samples left high
        long long beatGateLeft = 0, pulseGateLeft = 0;
        bool beatNow = false, pulseNow = false;

        // rhythm
        int split = 1, pulseIndex = 0;

        // algorithm
        bool awake = false;                  // an output is on, or the sample and hold follows
        bool live = false, lockedNow = false, jumpNow = false;
        double raw = 0.0, frozen = 0.0, volts = 0.0, held = 0.0, cvSeen = 0.0;
        Glide glide;
        double ring[kLoopSize] {};
        int ringNext = 0, loopPos = 0;
        Chaos chaos;
        double lfoPhase = 0.0, sampled = 0.0, freePhase = 0.0;
        int lastStep = -1, downMode = 0;

        unsigned beatCount = 0;
        long long scopeStep = 480, scopeIn = 0;
        bool scopeBeat = false, scopePulse = false;
        RandomScopePoint scope[kScopeSize] {};
        unsigned long long scopeMade = 0;
    };
}
