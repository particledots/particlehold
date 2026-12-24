// The random section's self-test (0.3.0). Runs without Logic on every push.

#include "particlehold/Engine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <random>
#include <set>
#include <vector>

using namespace particlehold;

static int checks = 0, failures = 0;
#define CHECK(cond, ...)                                                   \
    do {                                                                   \
        ++checks;                                                          \
        if (! (cond)) {                                                    \
            std::printf ("FAIL line %d: %s   ", __LINE__, #cond);          \
            std::printf (__VA_ARGS__);                                     \
            std::printf ("\n");                                            \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

struct Msg { long long at; int ch, n, v; bool note; };
struct Rec final : MidiSink
{
    long long base = 0; std::vector<Msg> m;
    void cc (int o, int ch, int n, int v) override   { m.push_back ({ base + o, ch, n, v, false }); }
    void note (int o, int ch, int n, int v) override { m.push_back ({ base + o, ch, n, v, true }); }
};

// A little host: an engine, a song position and a recorder.
struct Host
{
    Engine e; Settings s; Rec rec; std::vector<RandomTrace> t;
    double sr, ppq = 0.0, bpm = 120.0; bool playing = false; long long pos = 0;
    bool looping = false; double ls = 0, le = 0, jitter = 0.0;
    int block = 256; std::mt19937 rng { 5 };
    explicit Host (double rate = 48000.0, std::uint64_t seed = 99) : sr (rate)
    {
        e.setSeed (seed); e.prepare (sr);
        s.random.outOn = s.random.clockOn = true; s.outOn[0] = false; s.pulseOn[0] = false;
        e.randomTrace = &t; e.setSettings (s); e.panic();
    }
    void once (int n, std::vector<InputEvent> ev = {}, bool manual = false)
    {
        Transport tr; tr.playing = playing; tr.bpm = bpm; tr.hasPpq = true;
        tr.ppq = ppq + jitter * ((double) (rng() % 2001) / 1000.0 - 1.0) * bpm / 60.0 / sr;
        tr.looping = looping; tr.loopStart = ls; tr.loopEnd = le;
        e.setTransport (tr); e.setSettings (s); rec.base = pos;
        e.render (n, ev.data(), (int) ev.size(), manual, rec);
        pos += n;
        if (playing) { ppq += (double) n * bpm / 60.0 / sr; if (looping && ppq >= le) ppq -= le - ls; }
    }
    void run (double seconds) { long long k = std::llround (seconds * sr); while (k > 0) { int n = block > 0 ? block : (int) (rng() % 1025); if (n > k) n = (int) k; once (n); k -= n; } }
    void clear() { t.clear(); rec.m.clear(); base0 = pos; }
    long long base0 = 0;
    std::vector<long long> pulses() const { std::vector<long long> v; for (size_t i = 0; i < t.size(); ++i) if (t[i].pulse) v.push_back ((long long) i); return v; }
    std::vector<long long> beats() const  { std::vector<long long> v; for (size_t i = 0; i < t.size(); ++i) if (t[i].beat) v.push_back ((long long) i); return v; }
    std::vector<double> atPulses() const { std::vector<double> v; for (auto& x : t) if (x.pulse) v.push_back (x.raw); return v; }
    std::vector<std::pair<long long, int>> values() const
    {
        std::vector<std::pair<long long, int>> v; int c = 0;
        for (auto& x : rec.m) { if (x.note) continue; if (x.n == 94) c = x.v; if (x.n == 95) v.push_back ({ x.at, c * 128 + x.v }); }
        return v;
    }
};
static bool near (double a, double b, double e = 1e-9) { return std::fabs (a - b) <= e; }

static void testOffAndTempo()
{
    {   Host h; h.s.random = RandomSettings(); h.playing = true; h.run (2.0);
        int ours = 0; for (auto& m : h.rec.m) ours += m.n == 92 || m.n == 94 || m.n == 95 || (m.note && m.n == 49) ? 1 : 0;
        CHECK (ours == 0, "off by default: nothing sent (%d)", ours); }
    // Logic: every beat length, tempo, sample rate and block size lands on the song's own grid.
    int cases = 0, good = 0;
    for (double sr : { 44100.0, 48000.0, 96000.0 })
        for (double bpm : { 60.0, 97.3, 120.0, 174.0 })
            for (int beat = 2; beat < kNumBeats; ++beat)
                for (int block : { 32, 256, 1024, 0 })
                {
                    Host h (sr); h.block = block; h.bpm = bpm; h.jitter = 0.3; h.s.random.beat = beat; h.playing = true;
                    h.run (6.0);
                    const auto b = h.beats();
                    const double len = kBeatQuarters[beat] * 60.0 / bpm * sr;
                    bool ok = (long long) b.size() == (long long) std::floor ((6.0 * sr - 1.5) / len) + 1;
                    for (size_t k = 0; ok && k < b.size(); ++k) ok = std::fabs ((double) b[k] - (double) k * len) <= 1.6;
                    ++cases; good += ok ? 1 : 0;
                    if (! ok) std::printf ("  sr %.0f bpm %.1f beat %d block %d: %d beats\n", sr, bpm, beat, block, (int) b.size());
                }
    CHECK (good == cases, "Logic tempo: beats on the song's grid in %d of %d cases", good, cases);
    std::printf ("random timing: %d tempo, beat, sample rate and block size cases on the grid\n", good);
    {   // stopped: 0 V and silence; play; stop again
        Host h; h.run (1.0); CHECK (h.beats().empty() && ! h.e.randomSection().running(), "Logic stopped: waits");
        for (auto& x : h.t) if (! near (x.volts, 0)) { CHECK (false, "0 V while waiting"); break; }
        h.playing = true; h.s.random.offset = 2.0; h.run (1.0); CHECK (h.beats().size() == 2, "plays (%d)", (int) h.beats().size());
        h.playing = false; h.e.panic(); h.run (1.0); CHECK (h.beats().size() == 2 && near (h.t.back().volts, 0.0), "stopped: 0 V whatever the offset");
        CHECK (h.values().back().second == 8192 && ! h.e.randomSection().clockOut().isOn(), "0 V sent, the clock ended"); }
    {   // starting in the middle of a beat waits for the next one; a cycle of 1 bar repeats; a jump lands right
        Host h; h.ppq = 0.5; h.playing = true; h.run (0.6); auto b = h.beats();
        CHECK (b.size() == 1 && std::llabs (b[0] - 12000) <= 1, "started mid-beat: the first beat is the song's next");
        for (int block : { 64, 512, 1024, 0 })
        {
            Host c; c.block = block; c.looping = true; c.ls = 4.0; c.le = 8.0; c.ppq = 4.0; c.playing = true; c.run (8.0);
            const auto bb = c.beats(); bool ok = bb.size() == 16;
            for (size_t k = 0; ok && k < bb.size(); ++k) ok = std::llabs (bb[k] - (long long) k * 24000) <= 1;
            CHECK (ok, "a one bar cycle: 16 even beats at block %d (%d)", block, (int) bb.size());
        }
        // a host that gives no cycle points: the beat at the cycle's start is at most a block late, never lost or doubled
        Host d; d.block = 1000; d.ppq = 4.0; d.playing = true; int turns = 0;
        while (d.t.size() < 48000 * 8) { d.once (1000); if (d.ppq >= 8.0) { d.ppq -= 4.0; ++turns; } }
        CHECK (d.beats().size() == 16 && turns >= 3, "cycle points unknown: no beat lost or doubled (%d beats)", (int) d.beats().size());
    }
    {   // tempo change in the song
        Host h; h.playing = true; h.run (2.0); h.bpm = 60.0; h.run (4.0);
        const auto b = h.beats(); CHECK (b.size() == 8 && std::llabs (b[7] - b[6] - 48000) <= 2, "the song's tempo change is followed (%d beats)", (int) b.size()); }
    {   // Tap
        Host h; h.s.random.tempo = tempoTap; h.e.setSettings (h.s); h.e.panic(); h.run (3.0); auto b = h.beats();
        CHECK (b.size() == 6 && b[0] == 2399, "Tap: runs without Logic, first beat 50 ms after a rest (%d, %lld)", (int) b.size(), b.empty() ? -1 : b[0]);
        CHECK (std::llabs (b[5] - b[0] - 5 * 24000) <= 1, "Tap: 120 BPM exact");
        h.clear(); h.s.random.bpm = 90.0; ++h.s.random.taps; h.run (2.0); b = h.beats();
        CHECK (b.size() == 3 && b[0] == 0 && std::llabs (b[1] - 32000) <= 1, "a tap starts the beat at once, at the new tempo");
        h.clear(); h.s.random.bpm = 180.0; h.run (3.0); b = h.beats();
        CHECK (std::llabs (b[b.size() - 1] - b[b.size() - 2] - 16000) <= 1, "turning the Tempo knob arrives at the new tempo"); }
    {   // S&H clock: notes
        Host h; h.s.random.tempo = tempoHoldClock; h.e.setSettings (h.s); h.e.panic(); h.run (0.5); CHECK (h.beats().empty(), "S&H clock: waits for the first note");
        h.clear(); const long long ats[] = { 100, 24100, 40100, 88100 }; size_t k = 0;
        while (h.t.size() < 48000 * 4)
        {
            std::vector<InputEvent> ev; const long long p = (long long) h.t.size();
            if (k < 4 && ats[k] < p + 256) { const int o = (int) (ats[k] - p); ev.push_back ({ o, InputEvent::noteOn, 0, 60, 100 }); ev.push_back ({ o + 5, InputEvent::noteOff, 0, 60, 0 }); ++k; }
            h.once (256, ev);
        }
        const auto b = h.beats(); CHECK (b.size() == 4 && b[0] == 100 && b[1] == 24100 && b[2] == 40100 && b[3] == 88100, "S&H clock: a step at each note's sample, none after the last");
        Host g; g.s.random.tempo = tempoHoldClock; g.s.random.moves = movesRhythm; g.s.random.slider = 1.0; g.s.clock = clockInternal; g.s.rateHz = 2.0;
        g.e.setSettings (g.s); g.e.panic(); g.run (20.0);
        const auto p = g.pulses(); bool grid = p.size() > 50;
        const auto bb = g.beats(); for (auto x : p) { auto it = std::upper_bound (bb.begin(), bb.end(), x); const double f = (double) (x - *(it - 1)) / 24000.0 * g.t[(size_t) x].split; grid = grid && std::fabs (f - std::round (f)) < 0.001; }
        CHECK (grid, "S&H clock, Internal: the splits fit the clock (%d pulses)", (int) p.size()); }
}

static void testRhythm()
{
    for (double slider : { 0.0, 0.2, 0.5, 1.0 })
    {
        Host h; h.playing = true; h.bpm = 240.0; h.s.random.moves = movesRhythm; h.s.random.slider = slider; h.run (400.0);
        const auto b = h.beats(), p = h.pulses(); std::map<int, int> seen; int changes = 0, wrong = 0, prev = 0;
        for (size_t i = 0; i + 1 < b.size(); ++i)
        {
            const int k = h.t[(size_t) b[i]].split; ++seen[k]; changes += prev != 0 && k != prev ? 1 : 0; prev = k;
            auto a = std::lower_bound (p.begin(), p.end(), b[i]), z = std::lower_bound (p.begin(), p.end(), b[i + 1]);
            if (z - a != k) ++wrong;
            else for (int j = 0; j < k; ++j) if (std::fabs ((double) (a[j] - b[i]) - 12000.0 * j / k) > 1.01) ++wrong;
        }
        const int most = RandomEngine::splitsAllowed (slider);
        CHECK (wrong == 0, "slider %.1f: every beat split evenly (%d wrong)", slider, wrong);
        CHECK ((int) seen.size() == most && seen.rbegin()->first == most, "slider %.1f: splits 1 to %d (%d kinds)", slider, most, (int) seen.size());
        const double rate = (double) changes / (double) b.size(), want = slider * (1.0 - 1.0 / most);
        CHECK (std::fabs (rate - want) < 0.04, "slider %.1f: changes on %.2f of beats (%.2f expected)", slider, rate, want);
        std::printf ("rhythm at slider %.0f%%: splits up to %d, a new one on %.0f%% of beats\n", slider * 100, most, rate * 100);
        // the clock output: as many pulses as the trace, at the same samples, alternating, never stuck
        std::vector<long long> on; bool alt = true; int last = 0;
        for (auto& m : h.rec.m) if (! m.note && m.n == 92) { alt = alt && (m.v == 127) == (last == 0); last = m.v; if (m.v) on.push_back (m.at); }
        CHECK (on == p && alt, "Random clock: CC 92 at every pulse (%d of %d)", (int) on.size(), (int) p.size());
    }
    {   Host h; h.playing = true; h.s.random.slider = 1.0; h.run (30.0); CHECK (h.pulses() == h.beats(), "toggle on Algorithm: a steady clock whatever the slider"); }
    {   Host h; h.playing = true; h.bpm = 240; h.s.random.beat = 6; h.s.random.moves = movesBoth; h.s.random.slider = 1.0; h.run (30.0);
        const auto p = h.pulses(); long long least = 1 << 30; for (size_t i = 1; i < p.size(); ++i) least = std::min (least, p[i] - p[i - 1]);
        CHECK (least >= 1199, "never faster than 40 pulses a second (%lld samples apart)", least); }
    {   // the algorithm's setting is held when the toggle goes to Rhythm
        Host h; h.playing = true; h.s.random.algorithm = algRepeatable; h.s.random.slider = 3.0 / 15.0; h.s.random.lock = true; h.run (4.0);
        h.s.random.moves = movesRhythm; h.run (0.1); h.s.random.slider = 0.0; h.clear(); h.run (10.0); auto v = h.atPulses(); bool four = v.size() > 12;
        for (size_t i = 4; i < v.size(); ++i) four = four && near (v[i], v[i - 4]);
        CHECK (four && ! near (v[0], v[1]) && near (h.e.randomSection().heldSlider(), 0.2), "toggle to Rhythm: the loop keeps its 4 steps"); }
}

static void testStepped()
{
    {   // Classic, no slew: a new value at each beat, flat between; evenly spread; sent exactly
        Host h; h.playing = true; h.bpm = 300; h.run (600.0); const auto p = h.pulses(); bool flat = true; int bins[10] {};
        for (size_t i = 0; i + 1 < p.size(); ++i) { flat = flat && near (h.t[(size_t) p[i]].raw, h.t[(size_t) p[i + 1] - 1].raw); ++bins[std::min (9, (int) ((h.t[(size_t) p[i]].raw + 1) * 5))]; }
        CHECK (flat, "Classic: steps are flat");
        bool even = true; for (int b : bins) even = even && b > 230 && b < 370; CHECK (even, "Classic: evenly spread");
        const auto v = h.values(); size_t hit = 0, j = 0; for (auto x : p) { while (j < v.size() && v[j].first < x) ++j; hit += j < v.size() && v[j].first == x && v[j].second == toFourteenBit (h.t[(size_t) x].volts / 10 + .5) ? 1 : 0; }
        CHECK (hit >= p.size() - 2, "Classic: every step sent at its own sample (%d of %d)", (int) hit, (int) p.size()); }
    {   // slew: 50% arrives half way; 100% just as the next one comes; CV up adds
        for (int way = 0; way < 2; ++way)
        {
            Host h; h.playing = true; if (way == 0) h.s.random.slider = 0.5; else { h.s.random.slider = 0.2; h.s.random.cv = 1.5; }
            h.run (10.0); const auto p = h.pulses(); bool ok = true; double most = 0;
            for (size_t i = 1; i + 1 < p.size(); ++i)
            {
                const double end = h.t[(size_t) p[i + 1] - 1].raw, mid = h.t[(size_t) p[i] + 12000].raw, early = h.t[(size_t) p[i] + 11000].raw;
                ok = ok && near (mid, end) && ! near (early, end);
            }
            for (size_t i = 1; i < h.t.size(); ++i) most = std::max (most, std::fabs (h.t[i].raw - h.t[i - 1].raw));
            CHECK (ok && most < 0.002, "Classic: slew 50%% (%s) arrives half way, no jumps (%.4f)", way ? "20% and +1.5 V" : "slider", most);
        } }
    for (double cv : { 0.0, -1.25, -2.5, -5.0 })
    {
        Host h; h.playing = true; h.bpm = 300; h.s.random.cv = cv; h.run (2000.0); const auto v = h.atPulses(); int fresh = 0;
        for (size_t i = 1; i < v.size(); ++i) fresh += near (v[i], v[i - 1]) ? 0 : 1;
        const double got = (double) fresh / (double) (v.size() - 1);
        CHECK (std::fabs (got - (1.0 + cv / 5.0)) < 0.03 && (cv > -5.0 || fresh == 0) && (cv < 0.0 || fresh == (int) v.size() - 1), "Classic: %.2f V gives new steps %.0f%%", cv, got * 100);
        if (cv < 0) std::printf ("classic: at %.2f V, %.0f%% new steps\n", cv, got * 100);
    }
    for (int steps = 1; steps <= 16; ++steps)   // Repeatable: every length, by the switch and by CV
        for (int by = 0; by < 2; ++by)
        {
            Host h; h.playing = true; h.bpm = 300; auto& q = h.s.random; q.algorithm = algRepeatable; q.slider = (steps - 1) / 15.0; h.run (5.0);
            const auto before = h.atPulses(); bool fresh = true; for (size_t i = 1; i < before.size(); ++i) fresh = fresh && ! near (before[i], before[i - 1]);
            h.clear(); if (by == 0) q.lock = true; else q.cv = 4.72;
            h.run (16.0); const auto v = h.atPulses(); bool loop = v.size() >= 64, last = true;
            for (size_t i = (size_t) steps; i < v.size(); ++i) loop = loop && near (v[i], v[i - (size_t) steps]);
            for (int i = 0; i < steps; ++i) last = last && near (v[(size_t) i], before[before.size() - (size_t) steps + (size_t) i]);
            CHECK (fresh && loop && last && h.e.randomSection().locked(), "Repeatable: %d steps repeat exactly (%s), the last ones played", steps, by ? "+4.72 V" : "Lock");
        }
    {   Host h; h.playing = true; h.s.random.algorithm = algRepeatable; h.s.random.slider = 0.2; h.s.random.cv = 4.70; h.run (10.0); const auto v = h.atPulses(); bool loops = true;
        for (size_t i = 4; i < v.size(); ++i) loops = loops && near (v[i], v[i - 4]); CHECK (! loops, "Repeatable: 4.70 V does not lock"); }
    {   // the loop survives a stop (from its first step), a new engine given the saved steps, and another sample rate
        Host h; h.playing = true; auto& q = h.s.random; q.algorithm = algRepeatable; q.slider = 6.0 / 15.0; h.run (5.0); q.lock = true; h.run (3.7); h.playing = false; h.e.panic(); h.run (0.2);
        h.clear(); h.ppq = 0; h.playing = true; h.run (7.0); const auto a = h.atPulses(); float saved[kLoopSize]; h.e.randomSection().getLoop (saved);
        Host g (44100.0, 4321); g.s = h.s; g.e.randomSection().setLoop (saved); g.playing = true; g.run (7.0); const auto b = g.atPulses(); bool same = a.size() >= 14 && a.size() == b.size();
        for (size_t i = 0; same && i < a.size(); ++i) same = near (a[i], b[i], 1e-6);
        CHECK (same && near (a[0], a[7]), "a locked loop starts at its first step after Stop, and comes back with a saved project"); }
    {   // Lock freezes the others
        for (int alg : { algClassic, algChaos, algLfo, algRhythmLfo, algDownsampledLfo })
        {
            Host h; h.playing = true; h.s.random.algorithm = alg; h.run (1.3); h.s.random.lock = true; h.run (0.1); h.clear(); h.run (3.0); bool still = true;
            for (auto& x : h.t) still = still && near (x.volts, h.t[0].volts);
            const bool clock = h.pulses().size() >= 5; h.s.random.lock = false; h.clear(); h.run (3.0); bool moves = false; for (auto& x : h.t) moves = moves || ! near (x.volts, h.t[0].volts, 0.01);
            CHECK (still && clock && moves, "algorithm %d: Lock freezes the output, the clock runs on, letting go moves again", alg);
        } }
}

static void testChaos()
{
    auto movement = [] (double slider, double cv, int& stepsMoving, double& reach) {
        Host h; h.playing = true; h.bpm = 60; h.s.random.algorithm = algChaos; h.s.random.slider = slider; h.s.random.cv = cv; h.run (600.0);
        const auto p = h.pulses(); int moving = 0; bool inside = true; reach = 0;
        for (size_t i = 0; i + 1 < p.size(); ++i)
        {
            double lo = 9, hi = -9; for (long long k = p[i]; k < p[i + 1]; ++k) { const double v = h.t[(size_t) k].raw; lo = std::min (lo, v); hi = std::max (hi, v); inside = inside && std::fabs (v) <= 1.0 + 1e-9; }
            moving += hi - lo > 1e-6 ? 1 : 0; reach += hi - lo;
        }
        stepsMoving = (int) (100.0 * moving / (double) p.size()); reach /= (double) p.size(); return inside;
    };
    int m; double r;
    CHECK (movement (1.0, 0, m, r) && m == 0, "Chaos, slider up: plain steps (%d%% move)", m);
    CHECK (movement (0.5, 0, m, r) && m > 30 && m < 50, "Chaos, middle: some move (%d%%)", m);
    const double mid = r;
    CHECK (movement (0.0, 0, m, r) && m > 70 && r > mid * 1.5, "Chaos, slider down: most move, and further (%d%%)", m);
    std::printf ("chaos: %d%% of steps move at full chaos\n", m);
    CHECK (movement (0.0, 5.0, m, r) && m == 0, "Chaos: +5 V adds to the slider"); CHECK (movement (1.0, -5.0, m, r) && m > 70, "Chaos: -5 V takes from it");
    Host h; h.playing = true; h.bpm = 300; h.s.random.beat = 6; h.s.random.algorithm = algChaos; h.run (30); bool ok = true; for (auto& x : h.t) ok = ok && std::isfinite (x.volts) && std::fabs (x.raw) <= 1.0 + 1e-9;
    CHECK (ok, "Chaos: stays in range at the fastest beat");
}

static void testLfo()
{
    auto W = [] (double p, double ph) { return RandomEngine::wave (p, ph); };
    CHECK (near (W (0, 0), -1) && near (W (0, .5), 1) && near (W (1, .25), 0) && near (W (1, .5), 1) && near (W (2, 0), -1) && near (W (2, .75), .5) && near (W (3, .2), 1) && near (W (3, .7), -1) && near (W (4, 0), 1), "sine, triangle, ramp, square, inverted sine");
    bool inv = true, smooth = true; for (double p = -8; p < 8; p += 0.05) for (double ph = 0.01; ph < 1; ph += 0.07) { inv = inv && near (W (p + 4, ph), -W (p, ph), 1e-9); smooth = smooth && std::fabs (W (p + 0.001, ph) - W (p, ph)) < 0.0025; }
    CHECK (inv && smooth && near (W (6, .25), .5), "past the ends: the shapes upside down (falling saw at 6), and the morph has no jumps");
    const double sliders[] = { 0, .25, .5, .75, 1 };
    for (int alg : { algLfo, algRhythmLfo, algDownsampledLfo }) for (int k = 0; k < 5; ++k)
    {   // on the song's beat, with Logic
        Host h; h.playing = true; h.s.random.algorithm = alg; h.s.random.slider = sliders[k]; h.run (4.0); bool ok = true;
        for (size_t i = 0; i < h.t.size(); ++i) { const double ph = std::fmod ((double) i, 24000.0) / 24000.0; if (ph < 0.0002 || ph > .9998 || std::fabs (ph - .5) < .0002) continue; ok = ok && near (h.t[i].raw, W (k, ph), 1e-3); }
        CHECK (ok, "LFO %d, shape %d: one cycle a beat, on the beat", alg, k);
    }
    {   Host h; h.playing = true; h.s.random.algorithm = algLfo; h.s.random.slider = .5; h.s.random.cv = 5.0; h.run (2.0); CHECK (near (h.t[6000].raw, W (6, .25), 1e-3), "+5 V takes the ramp to the falling saw");
        h.s.random.cv = -5.0; h.run (1.0); CHECK (near (h.t[96000 + 6000].raw, W (-2, .25), 1e-3), "-5 V too, the other way round"); }
    {   // Probability-synced: as many cycles in a beat as its split; no jumps
        Host h; h.playing = true; h.s.random.algorithm = algRhythmLfo; h.s.random.moves = movesRhythm; h.s.random.slider = 1.0; h.run (60.0); const auto b = h.beats(); int ok = 0; double most = 0; std::set<int> kinds;
        for (size_t i = 0; i + 1 < b.size(); ++i) { int tops = 0; for (long long k = b[i] + 1; k < b[i + 1] - 1; ++k) tops += h.t[(size_t) k].raw > h.t[(size_t) k - 1].raw && h.t[(size_t) k].raw >= h.t[(size_t) k + 1].raw ? 1 : 0; ok += tops == h.t[(size_t) b[i]].split ? 1 : 0; kinds.insert (tops); }
        for (size_t i = 1; i < h.t.size(); ++i) most = std::max (most, std::fabs (h.t[i].raw - h.t[i - 1].raw));
        CHECK (ok == (int) b.size() - 1 && kinds.size() == 4 && most < 0.002, "Probability-synced: the cycles follow the rhythm (%d of %d beats), no jumps (%.4f)", ok, (int) b.size() - 1, most);
        Host g; g.playing = true; g.s.random.algorithm = algLfo; g.s.random.moves = movesRhythm; g.s.random.slider = 1.0; g.run (10); CHECK (near (g.t[24000 * 7 + 12000].raw, 1.0, 1e-3), "plain LFO: one cycle a beat whatever the rhythm"); }
    {   // Tap: no jump at a tap or a knob turn
        Host h; h.s.random.tempo = tempoTap; h.s.random.algorithm = algLfo; h.e.setSettings (h.s); h.e.panic(); h.run (1.0); h.clear();
        for (double b : { 200.0, 45.0, 300.0, 10.0 }) { h.s.random.bpm = b; ++h.s.random.taps; h.run (1.3); h.s.random.bpm = 120; h.run (0.9); }
        double most = 0; for (size_t i = 1; i < h.t.size(); ++i) most = std::max (most, std::fabs (h.t[i].raw - h.t[i - 1].raw)); CHECK (most < 0.001, "Tap: the LFO never jumps at a tap or a new tempo (%.5f)", most); }
    // Downsampled: negative = steps tied to the cycle; positive = free steps, stalled at +5 V
    for (double cv : { -5.0, -4.0, -2.5, -1.0, -0.1 })
        for (double bpm : { 60.0, 150.0 })
        {
            Host h; h.playing = true; h.bpm = bpm; h.s.random.algorithm = algDownsampledLfo; h.s.random.slider = 0.5; h.s.random.cv = cv; h.run (12.0); int steps = 0; const long long len = std::llround (48000 * 60 / bpm);
            for (long long i = len + 1; i <= 5 * len; ++i) steps += near (h.t[(size_t) i].raw, h.t[(size_t) i - 1].raw) ? 0 : 1;
            CHECK (steps == 4 * RandomEngine::stepsPerCycle (cv), "%.1f V at %.0f BPM: %d steps in 4 cycles (%d a cycle)", cv, bpm, steps, RandomEngine::stepsPerCycle (cv));
        }
    CHECK (RandomEngine::stepsPerCycle (-5) == 2 && RandomEngine::stepsPerCycle (-0.06) >= 30, "32 steps a cycle down to 2");
    for (double cv : { 1.0, 3.0, 4.5 }) { int n[2]; int j = 0; for (double bpm : { 60.0, 150.0 }) { Host h; h.playing = true; h.bpm = bpm; h.s.random.algorithm = algDownsampledLfo; h.s.random.slider = .5; h.s.random.cv = cv; h.run (30.0); int c = 0; for (size_t i = 1; i < h.t.size(); ++i) c += near (h.t[i].raw, h.t[i - 1].raw, 1e-6) ? 0 : 1; n[j++] = c; }
        const double want = 30 * RandomEngine::freeStepRate (cv); CHECK (std::fabs (n[0] - want) <= want * .05 + 2 && std::fabs (n[1] - want) <= want * .05 + 2, "+%.1f V: %.1f steps a second at any tempo (%d, %d in 30 s)", cv, RandomEngine::freeStepRate (cv), n[0], n[1]); }
    {   Host h; h.playing = true; h.s.random.algorithm = algDownsampledLfo; h.run (1.1); h.s.random.cv = 5.0; h.run (.1); h.clear(); h.run (5.0); bool still = true; for (auto& x : h.t) still = still && near (x.raw, h.t[0].raw); CHECK (still && ! near (h.t[0].raw, 0), "+5 V: stalled where it was"); }
}

static void testOutputs()
{
    auto range = [] (double offset, double level, double& lo, double& hi) { Host h; h.playing = true; h.s.random.algorithm = algLfo; h.s.random.offset = offset; h.s.random.level = level; h.run (3.0); lo = 9; hi = -9; for (auto& x : h.t) { lo = std::min (lo, x.volts); hi = std::max (hi, x.volts); } };
    double lo, hi;
    range (0, 1, lo, hi); CHECK (near (lo, -5, 1e-3) && near (hi, 5, 1e-3), "-5 to +5 V");
    range (5, .5, lo, hi); CHECK (near (lo, 0, 1e-3) && near (hi, 5, 1e-3), "offset +5 V, level 50%%: 0 to +5 V (offset first, then level)");
    range (3, 0, lo, hi); CHECK (near (lo, 0) && near (hi, 0), "level 0%%: 0 V whatever the offset");
    range (3, 1, lo, hi); CHECK (near (lo, -2, 1e-3) && near (hi, 5), "beyond +5 V it stops at +5 V");
    // CV sources
    struct C { int src; InputEvent ev; double want; };
    for (const C& c : { C { cvCcPositive, { 0, InputEvent::controller, 0, 7, 127 }, 5.0 }, C { cvCcPositive, { 0, InputEvent::controller, 0, 7, 0 }, 0.0 }, C { cvCcBipolar, { 0, InputEvent::controller, 0, 7, 127 }, 5.0 },
                        C { cvCcBipolar, { 0, InputEvent::controller, 0, 7, 0 }, -5.0 }, C { cvAftertouch, { 0, InputEvent::pressure, 0, 0, 127 }, 5.0 }, C { cvPitchBend, { 0, InputEvent::pitchBend, 0, 0, 8192 }, 0.0 },
                        C { cvPitchBend, { 0, InputEvent::pitchBend, 0, 0, 0 }, -5.0 }, C { cvVelocity, { 0, InputEvent::noteOn, 0, 60, 127 }, 5.0 }, C { cvKnobOnly, { 0, InputEvent::controller, 0, 7, 127 }, 0.0 } })
    { Host h; h.s.random.cvSource = c.src; h.s.random.cvCc = 7; h.once (256, { c.ev }); CHECK (near (h.e.randomSection().cvNow(), c.want, 0.01), "CV source %d: %.2f V", c.src, h.e.randomSection().cvNow()); }
    { Host h; h.s.random.cvSource = cvCcPositive; h.s.random.cv = -5; h.once (256, { { 0, InputEvent::controller, 0, 1, 64 } }); CHECK (near (h.e.randomSection().cvNow(), -2.48, .05), "the CV source adds to the knob"); }
    // send as, channel, switches: nothing left on; nothing started
    { Host h; h.playing = true; h.s.sendAs = sendAsNote; h.run (1.05); int on = 0; for (auto& m : h.rec.m) if (m.note && m.n == 49) on += m.v ? 1 : -1;
      CHECK (on == 1, "Note: C#2 is on"); h.s.outChannel = 5; h.clear(); h.once (256); bool ended = false; for (auto& m : h.rec.m) ended = ended || (m.note && m.n == 49 && m.v == 0 && m.ch == 13 && m.at == h.base0); CHECK (ended, "a new channel ends the note on the old one");
      bool started = false; for (auto& m : h.rec.m) started = started || (m.note && m.v > 0); CHECK (! started, "and starts none"); h.run (.5); h.s.random.clockOn = false; h.run (.1); CHECK (! h.e.randomSection().clockOut().isOn(), "switched off: ended"); }
    { Host h; h.playing = true; h.run (1.1); h.s.random.outOn = false; h.clear(); h.run (1.0); const auto v = h.values(); CHECK (v.size() == 1 && v[0].second == 8192, "Random switched off: 0 V once, then nothing"); }
    // block sizes: the same trace
    for (int alg = 0; alg < kNumAlgorithms; ++alg)
    {
        std::vector<RandomTrace> first; bool same = true;
        for (int block : { 256, 32, 64, 1024, 0 }) { Host h; h.block = block; h.s.random.tempo = tempoTap; h.s.random.algorithm = alg; h.s.random.moves = movesBoth; h.s.random.slider = .6; h.s.random.cv = -1.5; h.e.setSettings (h.s); h.e.panic(); h.run (6.0);
            if (first.empty()) first = h.t; else for (size_t i = 0; i < first.size(); ++i) same = same && near (first[i].raw, h.t[i].raw) && first[i].pulse == h.t[i].pulse; }
        CHECK (same, "algorithm %d: the same at every block size", alg);
    }
    { // the fastest steps reach a receiver at a 1024 buffer
      Host h (44100.0); h.block = 1024; h.playing = true; h.bpm = 300; h.s.random.beat = 6; h.run (20); const auto p = h.pulses(); size_t hit = 0; const auto v = h.values(); size_t j = 0;
      for (auto x : p) { while (j < v.size() && v[j].first < x) ++j; hit += j < v.size() && v[j].first == x ? 1 : 0; } CHECK (hit + 2 >= p.size(), "20 steps a second at buffer 1024: all sent (%d of %d)", (int) hit, (int) p.size()); }
}

static void fuzz (unsigned seed)
{
    Host h (48000.0, seed); std::mt19937 r (seed); auto pick = [&] (int n) { return (int) (r() % (unsigned) n); }; auto fr = [&] { return (r() % 1001) / 1000.0; };
    h.e.randomTrace = nullptr; std::map<int, int> cc, note; int bad = 0, starts = 0;
    for (int b = 0; b < 60000; ++b)
    {
        auto& q = h.s.random;
        if (pick (8) == 0) switch (pick (17)) { case 0: q.outOn = pick (4); break; case 1: q.clockOn = pick (4); break; case 2: q.algorithm = pick (6); break; case 3: q.slider = fr(); break; case 4: q.moves = pick (3); break; case 5: q.lock = pick (3) == 0; break;
            case 6: q.cv = fr() * 10 - 5; break; case 7: q.cvSource = pick (6); break; case 8: q.cvCc = pick (128); break; case 9: q.offset = fr() * 10 - 5; break; case 10: q.level = fr(); break; case 11: q.tempo = pick (3); break; case 12: q.beat = pick (7); break;
            case 13: q.bpm = 10 + 290 * fr(); break; case 14: ++q.taps; break; case 15: h.s.sendAs = pick (3); break; default: h.s.outChannel = 1 + pick (16); break; }
        if (pick (50) == 0) h.s.clock = pick (3);
        if (pick (200) == 0) { h.playing = ! h.playing; if (! h.playing) h.e.panic(); }
        if (pick (300) == 0) h.ppq = fr() * 64 - 2; if (pick (300) == 0) h.bpm = 5 + fr() * 900;
        if (pick (500) == 0) { h.looping = pick (2); h.ls = pick (8); h.le = h.ls + fr() * 8; }
        if (pick (3000) == 0) h.e.prepare (h.sr);
        std::vector<InputEvent> ev; const int n = pick (5) == 0 ? pick (3) : pick (600); if (pick (5) == 0) ev.push_back ({ 0, pick (2) ? InputEvent::noteOn : InputEvent::noteOff, 0, (std::uint8_t) (60 + pick (3)), 100 });
        h.rec.m.clear(); if (pick (100) == 0) h.e.flushOnly (n, h.rec); else h.once (n, ev, pick (30) == 0);
        std::map<std::pair<int,int>, int> perBlock;
        for (auto& m : h.rec.m)
        {
            if (m.note && m.n == 49) { bad += (m.v > 0) == (note[m.ch] > 0) ? 1 : 0; note[m.ch] = m.v; starts += m.v > 0; }
            if (! m.note && m.n == 92) { bad += (m.v > 0) == (cc[m.ch] > 0) ? 1 : 0; cc[m.ch] = m.v; starts += m.v > 0; }
            if (! m.note && m.n == 95) bad += ++perBlock[{ m.ch, 95 }] > 1 ? 1 : 0;
            bad += m.v < 0 || m.v > 127 ? 1 : 0;
        }
        const double o = h.e.randomSection().output(); bad += std::isfinite (o) && o >= 0.0 && o <= 1.0 ? 0 : 1;
    }
    h.e.panic(); h.rec.m.clear(); h.playing = false; h.s.random.tempo = tempoLogic; h.once (256);
    for (auto& m : h.rec.m) { if (m.note && m.n == 49) note[m.ch] = m.v; if (! m.note && m.n == 92) cc[m.ch] = m.v; }
    int left = 0; for (auto& x : cc) left += x.second > 0; for (auto& x : note) left += x.second > 0;
    CHECK (bad == 0 && left == 0 && starts > 1000, "fuzz %u: %d problems, %d left on, %d pulses", seed, bad, left, starts);
    std::printf ("random fuzz %u: 60,000 blocks, %d Random clock pulses, nothing stuck\n", seed, starts);
}

static void testCost()
{
    double worst = 0; int worstAlg = 0; size_t mostMidi = 0;
    for (int alg = 0; alg < kNumAlgorithms; ++alg)
    {
        Host h; h.e.randomTrace = nullptr; h.playing = true; h.s.random.algorithm = alg; h.s.random.moves = movesBoth; h.s.random.slider = .4; h.s.random.cv = -2; h.run (1);
        h.rec.m.clear(); const auto t0 = std::chrono::steady_clock::now(); h.run (60); const double s = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        if (s / 60 > worst) { worst = s / 60; worstAlg = alg; } mostMidi = std::max (mostMidi, h.rec.m.size() / 60);
    }
    CHECK (worst < 0.01, "under 1%% of a core (%.3f%%)", worst * 100);
    std::printf ("random cost: %.3f%% of one core at most (algorithm %d, whole engine), up to %d MIDI messages a second\n", worst * 100, worstAlg, (int) mostMidi);
}

int main()
{
    testOffAndTempo(); testRhythm(); testStepped(); testChaos(); testLfo(); testOutputs(); fuzz (11); fuzz (2027); testCost();
    std::printf ("random tests: %d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
