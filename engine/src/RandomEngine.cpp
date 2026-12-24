// The random section. Rules in RandomEngine.h and the README ("The random section"). All our own.
#include "particlehold/RandomEngine.h"

#include <cmath>

namespace particlehold
{
    namespace
    {
        constexpr double kTwoPi = 6.283185307179586476925286766559;
        double clamp (double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
        enum ChaosKind { chaosHold = 0, chaosFlutter, chaosCycle, chaosWobble, chaosDrift };
    }

    RandomEngine::RandomEngine()
    {
        cc.setLane (0, kRandomCoarseCc, kRandomFineCc);
        cc.setRest (0, kMiddle14);
        cc.setEnabled (0, false, 0, 0);
        setSeed (0x9e3779b97f4a7c15ULL);
        prepare (48000.0);
    }

    void RandomEngine::setSeed (std::uint64_t seed)
    {
        noise.setSeed (seed);
        for (auto& r : ring) r = uniform();   // so a loop locked before anything was played already has 16 steps
        ringNext = 0;
    }

    void RandomEngine::getLoop (float out[kLoopSize]) const
    {
        for (int i = 0; i < kLoopSize; ++i) out[i] = (float) ring[(ringNext + i) % kLoopSize];
    }

    void RandomEngine::setLoop (const float in[kLoopSize])
    {
        for (int i = 0; i < kLoopSize; ++i) ring[i] = clamp ((double) in[i], -1.0, 1.0);
        ringNext = 0;
    }

    void RandomEngine::Ramp::go (double r, double samples)
    {
        target = r;
        left = (long long) samples;
        if (left < 1) { snap (r); return; }
        factor = std::pow (target / now, 1.0 / (double) left);
    }

    void RandomEngine::prepare (double sr)
    {
        sampleRate = sr;
        cc.prepare (sr);
        pulseOut.prepare (sr);
        glide.prepare (sr);
        scopeStep = (long long) std::llround (sr / 100.0);
        if (scopeStep < 1) scopeStep = 1;
        scopeIn = 0;
        scopeBeat = scopePulse = false;
        blockSize = lastBlockSize = 0;
        resetBeats();
    }

    void RandomEngine::resetBeats()
    {
        synced = false;
        beatRate.snap (active.bpm / 60.0);
        lfoRate.snap (active.tempo == tempoHoldClock ? 2.0 : active.bpm / 60.0);
        beatSamples = sampleRate / beatRate.now;
        frac = 1.0 - 0.050 * beatRate.now;       // Tap: the first beat 50 ms from now, so 0 V is always sent first
        tapPending = false;
        sinceTick = -1;
        tickLength = 0.0;
        split = 1;
        pulseIndex = 0;
        beatGateLeft = pulseGateLeft = 0;
        beatNow = pulseNow = false;
        live = jumpNow = false;
        raw = frozen = volts = 0.0;
        glide.jump (0.0);
        loopPos = 0;                             // a locked loop starts at its first step again
        chaos = Chaos();
        lfoPhase = sampled = freePhase = 0.0;
        lastStep = -1;
        downMode = 0;
    }

    void RandomEngine::rest (long long abs, MidiSink& sink)
    {
        resetBeats();
        pulseOut.close (0, sink);
        cc.force (0, abs, 0, kMiddle14);
    }

    void RandomEngine::apply (const RandomSettings& in, int channel, int sendAs, long long abs, MidiSink& sink)
    {
        RandomSettings s = in;
        if (s.algorithm < 0 || s.algorithm >= kNumAlgorithms) s.algorithm = algClassic;
        if (s.moves < movesRhythm || s.moves > movesAlgorithm) s.moves = movesAlgorithm;
        if (s.tempo < tempoLogic || s.tempo > tempoHoldClock) s.tempo = tempoLogic;
        if (s.beat < 0 || s.beat >= kNumBeats) s.beat = 4;
        s.slider = clamp (s.slider, 0.0, 1.0);
        s.level = clamp (s.level, 0.0, 1.0);
        s.offset = clamp (s.offset, -kCvVolts, kCvVolts);
        s.bpm = clamp (s.bpm, kTempoMin, kTempoMax);

        if (s.outOn != cc.isEnabled (0)) cc.setEnabled (0, s.outOn, abs, 0);
        pulseOut.configure (s.clockOn, channel, sendAs, 0, sink);

        const bool newTempoSource = s.tempo != active.tempo;
        if (s.beat != active.beat) synced = false;
        const bool tapped = s.taps != active.taps;
        const double rate = s.bpm / 60.0;
        if (! newTempoSource && s.tempo == tempoTap)
        {
            if (tapped)
            {   // the beat starts on the tap, at the new tempo; the LFO's speed glides there
                beatRate.snap (rate);
                lfoRate.go (rate, kTempoGlideSeconds * sampleRate);
                tapPending = true;
            }
            else if (s.bpm < active.bpm || s.bpm > active.bpm)
            {
                beatRate.go (rate, kTempoGlideSeconds * sampleRate);
                lfoRate.go (rate, kTempoGlideSeconds * sampleRate);
            }
        }
        if (s.algorithm != active.algorithm)
        {   // the stepped algorithms hold the present value until their next step
            glide.jump (raw);
            chaos = Chaos();
            chaos.a = raw;
            sampled = raw;
            lastStep = -1;
            downMode = 0;
            loopPos = 0;
        }
        if (s.moves != movesRhythm) held = s.slider;
        active = s;
        const bool wake = s.outOn || s.clockOn || s.drivesHold;
        if (newTempoSource || wake != awake) resetBeats();
        awake = wake;
    }

    void RandomEngine::beginBlock (const Transport& t, int numSamples)
    {
        lastBlockSize = blockSize;
        blockSize = numSamples;
        inBlock = 0;
        const double bpm = t.bpm > 1.0 ? t.bpm : 120.0;
        const bool started = t.playing && ! transport.playing;
        if (! t.hasPpq)   // no song position given: count from the start of playing
            ppqStart = started ? 0.0 : ppqStart + ppqStep * (double) lastBlockSize;
        else
            ppqStart = t.ppq;
        ppqStep = bpm / 60.0 / sampleRate;
        if (started) synced = false;
        transport = t;
    }

    int RandomEngine::splitsAllowed (double slider)
    {
        return slider <= 0.0 ? 1 : (slider <= 1.0 / 3.0 ? 2 : (slider <= 2.0 / 3.0 ? 3 : 4));
    }

    // At each beat. The higher the slider, the more kinds of split and the likelier a new pick.
    void RandomEngine::chooseSplit()
    {
        const double dice = chance(), pick = chance();   // always drawn, so the random numbers never depend on the slider
        if (active.moves == movesAlgorithm) { split = 1; return; }
        const int kinds = splitsAllowed (active.slider);
        if (split > kinds) split = 1;
        if (dice < active.slider)
        {
            split = 1 + (int) (pick * (double) kinds);
            if (split > kinds) split = kinds;
        }
        while (split > 1 && (double) split * sampleRate / beatSamples > kFastestPulses + 1.0e-6) --split;
    }

    void RandomEngine::stepAlgorithm (double len, double cv)
    {
        const double slider = active.moves == movesRhythm ? held : active.slider;
        const double value = uniform(), dice = chance();
        switch (active.algorithm)
        {
            case algClassic:
            {
                const double chanceOfNew = cv < 0.0 ? 1.0 + cv / kCvVolts : 1.0;
                if (dice >= chanceOfNew) break;
                const double slew = clamp (slider + (cv > 0.0 ? cv / kCvVolts : 0.0), 0.0, 1.0);
                glide.jump (glide.level());
                glide.setTime (slew * len / sampleRate);
                glide.setTarget (value, true);
                break;
            }
            case algRepeatable:
            {
                const int steps = loopSteps (slider);
                if (active.lock || cv >= kLockVolts)
                {
                    if (loopPos >= steps) loopPos = 0;
                    raw = ring[(ringNext + kLoopSize - steps + loopPos) % kLoopSize];
                    ++loopPos;
                }
                else
                {
                    ring[ringNext] = raw = value;
                    ringNext = (ringNext + 1) % kLoopSize;
                    loopPos = 0;
                }
                jumpNow = true;
                break;
            }
            case algChaos:
            {   // our own: slider (and CV) up = plain steps; down = mostly the wild moves, and bigger
                const double wild = clamp (1.0 - (slider + cv / kCvVolts), 0.0, 1.0);
                const double pick = chance(), other = uniform(), speed = chance();
                Chaos c;
                c.from = raw;
                c.length = len < 1.0 ? 1.0 : len;
                c.a = c.b = value;
                if (dice < wild)
                {
                    c.kind = (int) (pick * 5.0);
                    if (c.kind > chaosDrift) c.kind = chaosDrift;
                    const double most = len / (0.040 * sampleRate);   // no faster than a cycle in 40 ms: MIDI could not follow
                    if (c.kind == chaosFlutter)     c.cycles = std::floor (3.0 + speed * 4.0);
                    else if (c.kind == chaosCycle)  c.cycles = std::floor (1.0 + speed * 3.0);
                    else if (c.kind == chaosWobble) c.cycles = std::floor (2.0 + speed * 3.0);
                    if (c.cycles > most) c.cycles = std::floor (most);
                    if (c.cycles < 1.0) c.kind = chaosHold;
                    const double reach = 0.35 + 0.65 * wild;          // how far the wild moves swing
                    if (c.kind == chaosFlutter || c.kind == chaosCycle) c.b = c.a + (other - c.a) * reach;
                    if (c.kind == chaosWobble) c.b = c.a + (c.from - c.a) * reach;
                }
                chaos = c;
                jumpNow = true;
                break;
            }
            default: break;   // the LFOs do not step
        }
    }

    // Where the present chaos step is. u runs from 0 to 1 through the step and stays at 1 if the next one is late.
    double RandomEngine::chaosValue()
    {
        auto& c = chaos;
        const double u = c.kind == chaosHold ? 0.0 : clamp ((double) c.n / c.length, 0.0, 1.0);
        ++c.n;
        const double turns = c.cycles * u, p = turns - std::floor (turns);
        const auto fold = [] (double v) { return v > 1.0 ? 2.0 - v : (v < -1.0 ? -2.0 - v : v); };   // turns back at the edges
        switch (c.kind)
        {
            case chaosFlutter: return c.a + (c.b - c.a) * (p < 0.5 ? 2.0 * p : 2.0 - 2.0 * p);              // a zigzag
            case chaosCycle:   return c.a + (c.b - c.a) * 0.5 * (1.0 - std::cos (kTwoPi * turns));          // smooth waves
            case chaosWobble:  return fold (c.a + (c.b - c.a) * std::cos (kTwoPi * turns) * std::exp (-4.0 * u) * (1.0 - u));   // swings, then settles
            case chaosDrift:   return c.from + (c.a - c.from) * u;                                          // a slow straight line
            default:           return c.a;
        }
    }

    double RandomEngine::wave (double position, double phase)
    {
        position -= 8.0 * std::floor (position / 8.0);
        auto shape = [phase] (int k)
        {
            double v = 0.0;
            switch (k & 3)
            {
                case 0: v = -std::cos (kTwoPi * phase); break;                                    // sine, from the bottom
                case 1: v = phase < 0.5 ? 4.0 * phase - 1.0 : 3.0 - 4.0 * phase; break;           // triangle
                case 2: v = 2.0 * phase - 1.0; break;                                             // ramp
                default: v = phase < 0.5 ? 1.0 : -1.0; break;                                     // square
            }
            return (k & 4) != 0 ? -v : v;
        };
        const int k = (int) position;
        const double x = position - (double) k, a = shape (k);
        return x <= 0.0 ? a : a + (shape (k + 1) - a) * x;
    }

    int RandomEngine::stepsPerCycle (double cv)
    {
        return (int) std::lround (32.0 * std::pow (2.0 / 32.0, clamp (-cv / kCvVolts, 0.0, 1.0)));
    }
    double RandomEngine::freeStepRate (double cv)
    {
        return cv >= kCvVolts - 0.01 ? 0.0 : 50.0 * std::pow (0.01, clamp (cv / kCvVolts, 0.0, 1.0));
    }

    double RandomEngine::lfo (double cv, bool& stepped)
    {
        const double slider = active.moves == movesRhythm ? held : active.slider;
        if (active.algorithm != algDownsampledLfo) return wave (4.0 * (slider + cv / kCvVolts), lfoPhase);
        const double now = wave (4.0 * slider, lfoPhase);
        const int mode = cv > 0.05 ? 1 : (cv < -0.05 ? -1 : 0);
        bool take = mode == 0;
        if (mode != downMode) { downMode = mode; lastStep = -1; freePhase = 0.0; take = mode < 0 || freeStepRate (cv) > 0.0 || take; }
        if (mode < 0)
        {   // steps tied to the LFO's own cycle
            const int s = (int) (lfoPhase * (double) stepsPerCycle (cv) + 1.0e-6);
            if (s != lastStep) { take = true; lastStep = s; }
        }
        else if (mode > 0)
        {   // steps at their own free speed; +5 V stops them
            freePhase += freeStepRate (cv) / sampleRate;
            if (freePhase >= 1.0) { freePhase -= 1.0; take = true; }
        }
        if (take) { stepped = mode != 0; sampled = now; }
        return sampled;
    }

    void RandomEngine::step (long long abs, int offset, bool holdClockRose, double cvIn, MidiSink& sink)
    {
        const double cv = clamp (cvIn, -kCvVolts, kCvVolts);
        cvSeen = cv;
        if (! awake)
        {   // both outputs off and the sample and hold not following: asleep. Switched on, it starts with the next beat
            pulseOut.step (abs, offset, sink);
            lockedNow = active.lock;
            if (traceTo != nullptr) *traceTo = {};
            ++inBlock;
            return;
        }
        bool beat = false, fromSong = false;

        // 1. The beat, and how far through it we are (frac).
        if (active.tempo == tempoLogic)
        {
            if (transport.playing)
            {
                fromSong = true;
                double ppq = ppqStart + ppqStep * (double) inBlock;
                const double loopLength = transport.loopEnd - transport.loopStart;
                if (transport.looping && loopLength > 0.01 && ppqStart < transport.loopEnd)
                    while (ppq >= transport.loopEnd - ppqStep * 0.5) ppq -= loopLength;
                const double quarters = kBeatQuarters[active.beat], pos = ppq / quarters;
                beatSamples = quarters / ppqStep;
                const double index = std::floor (pos + 0.5 / beatSamples);   // the nearest sample to the beat
                const double inBeat = pos - index;
                const bool jumped = ! synced || std::fabs (pos - (lastPos + 1.0 / beatSamples)) * beatSamples > 0.010 * sampleRate;
                if (jumped)
                {   // play pressed, a cycle, or the playhead moved. A beat that fell inside the last block is played now
                    synced = true;
                    beatIndex = index;
                    frac = inBeat > 0.0 ? inBeat : 0.0;
                    beat = frac * beatSamples < (double) (lastBlockSize > 0 && lastBlockSize < 4096 ? lastBlockSize : 1);
                    if (! beat) pulseIndex = (int) (frac * (double) split);
                }
                else if (index > beatIndex)
                {
                    beatIndex = index;
                    beat = true;
                    frac = inBeat > 0.0 ? inBeat : 0.0;
                }
                else frac = index < beatIndex ? 0.0 : (inBeat > 0.0 ? inBeat : 0.0);   // a hair early after rounding: still this beat
                lastPos = pos;
            }
            else synced = false;
        }
        else if (active.tempo == tempoTap)
        {
            if (tapPending) { tapPending = false; frac = 0.0; beat = true; }
            else
            {
                frac += beatRate.now / sampleRate;
                if (frac >= 1.0 - 1.0e-9) { frac -= 1.0; if (frac < 0.0) frac = 0.0; beat = true; }
            }
            beatRate.next();
            beatSamples = sampleRate / beatRate.now;
        }
        else
        {
            if (holdClockRose)
            {
                if (sinceTick >= 0 && (double) (sinceTick + 1) < 10.0 * sampleRate)
                {
                    const bool first = tickLength <= 0.0;
                    tickLength = (double) (sinceTick + 1);
                    if (tickLength < sampleRate / kFastestPulses) tickLength = sampleRate / kFastestPulses;
                    if (first) lfoRate.snap (sampleRate / tickLength);
                    else       lfoRate.go (sampleRate / tickLength, kTempoGlideSeconds * sampleRate);
                }
                sinceTick = 0;
                beat = true;
            }
            else if (sinceTick >= 0) ++sinceTick;
            beatSamples = tickLength > 0.0 ? tickLength : 0.5 * sampleRate;
            frac = sinceTick >= 0 ? (double) sinceTick / beatSamples : 0.0;
        }

        // 2. The rhythm: the beat's pulses.
        bool pulse = false;
        if (beat)
        {
            chooseSplit();
            if (active.tempo == tempoHoldClock && tickLength <= 0.0) split = 1;   // the first tick: its length is not known yet
            pulse = true;
            pulseIndex = (int) (frac * (double) split);
            ++beatCount;
            live = true;
        }
        else if (live || fromSong)
        {
            const int j = (int) (frac * (double) split + 0.5 * (double) split / beatSamples);
            if (j > pulseIndex && j < split) { pulse = true; pulseIndex = j; }
        }

        // 3. The algorithm.
        const double pulseSamples = beatSamples / (double) split;
        const double before = volts;
        const bool isLfo = active.algorithm >= algLfo;
        beatNow = beat;
        pulseNow = pulse;
        const auto half = [] (double samples) { const long long n = std::llround (samples * 0.5); return n < 1 ? 1LL : n; };
        if (beat)  beatGateLeft = half (beatSamples);   else if (beatGateLeft > 0) --beatGateLeft;
        if (pulse) pulseGateLeft = half (pulseSamples); else if (pulseGateLeft > 0) --pulseGateLeft;
        jumpNow = false;
        if (fromSong && isLfo) live = true;
        if (pulse) { live = true; stepAlgorithm (pulseSamples, cv); pulseOut.pulse (abs, offset, pulseSamples * 0.5, sink); }
        pulseOut.step (abs, offset, sink);
        bool corner = false;
        if (live)
        {
            if (isLfo)
            {
                const double turns = active.algorithm == algRhythmLfo ? (double) split : 1.0;
                if (fromSong) { lfoPhase = turns * frac; lfoPhase -= std::floor (lfoPhase); }
                raw = lfo (cv, corner);
                if (! fromSong)
                {
                    lfoPhase += turns * lfoRate.now / sampleRate;
                    if (lfoPhase >= 1.0 - 1.0e-9) { lfoPhase -= 1.0; if (lfoPhase < 0.0) lfoPhase = 0.0; }
                }
            }
            else if (active.algorithm == algClassic) { const auto g = glide.next(); raw = g.level; corner = g.corner; }
            else if (active.algorithm == algChaos)   raw = chaosValue();
        }
        lfoRate.next();

        // 4. Lock (in Repeatable it repeats the loop, above; in the others it freezes), offset, level.
        const bool loops = active.algorithm == algRepeatable;
        const bool freeze = active.lock && ! loops;
        lockedNow = active.lock || (loops && cv >= kLockVolts);
        if (! freeze) { frozen = raw; corner = corner || jumpNow; }
        else corner = false;
        volts = live ? clamp ((frozen * kCvVolts + active.offset) * active.level, -kCvVolts, kCvVolts) : 0.0;
        corner = corner || std::fabs (volts - before) > 0.1;   // a jump (a square or ramp LFO, letting go of Lock): sent at its own sample
        cc.consider (0, abs, offset, toFourteenBit (volts / (2.0 * kCvVolts) + 0.5), corner);

        scopeBeat = scopeBeat || beat;
        scopePulse = scopePulse || pulse;
        if (++scopeIn >= scopeStep)
        {
            scopeIn = 0;
            scope[scopeMade % kScopeSize] = { (float) output(), scopeBeat, scopePulse };
            ++scopeMade;
            scopeBeat = scopePulse = false;
        }
        if (traceTo != nullptr) *traceTo = { raw, volts, beat, pulse, split };
        ++inBlock;
    }
}
