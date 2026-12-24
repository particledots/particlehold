// The 0.4.0 additions to the sample and hold: Hold follows (the random section's beat or Random clock), Count legato
// and Slew down. Runs without Logic on every push.

#include "particlehold/Engine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <random>
#include <vector>

using namespace particlehold;

static int checks = 0, failures = 0;
#define CHECK(cond, ...) do { ++checks; if (! (cond)) { std::printf ("FAIL line %d: %s   ", __LINE__, #cond); std::printf (__VA_ARGS__); std::printf ("\n"); ++failures; } } while (0)

struct Msg { long long at; int ch, n, v; bool note; };
struct Rec final : MidiSink
{
    long long base = 0; std::vector<Msg> m;
    void cc (int o, int ch, int n, int v) override   { m.push_back ({ base + o, ch, n, v, false }); }
    void note (int o, int ch, int n, int v) override { m.push_back ({ base + o, ch, n, v, true }); }
};
struct Ev { long long at; bool on; int note; };

struct Host
{
    Engine e; Settings s; Rec rec; std::vector<TracePoint> t; std::vector<RandomTrace> q; std::vector<Ev> notes; size_t nextNote = 0;
    double sr = 48000.0, ppq = 0.0, bpm = 120.0; bool playing = false; int block = 256; long long pos = 0; std::mt19937 rng { 3 };
    explicit Host (Settings init = {}, double rate = 48000.0) : s (init), sr (rate) { e.setSeed (8); e.prepare (sr); e.trace = &t; e.randomTrace = &q; e.setSettings (s); e.panic(); }
    void play (long long at, long long len, int note) { notes.push_back ({ at, true, note }); notes.push_back ({ at + len, false, note }); }
    void run (double seconds, bool manual = false)
    {
        std::stable_sort (notes.begin() + (long) nextNote, notes.end(), [] (const Ev& a, const Ev& b) { return a.at < b.at; });
        for (long long left = std::llround (seconds * sr); left > 0;)
        {
            int n = block > 0 ? block : (int) (rng() % 1025); if (n > left) n = (int) left;
            std::vector<InputEvent> ev;
            while (nextNote < notes.size() && notes[nextNote].at < pos + n) { const auto& x = notes[nextNote++]; ev.push_back ({ (int) (x.at - pos), x.on ? InputEvent::noteOn : InputEvent::noteOff, 0, (std::uint8_t) x.note, 100 }); }
            Transport tr; tr.playing = playing; tr.bpm = bpm; tr.ppq = ppq; tr.hasPpq = true; e.setTransport (tr); e.setSettings (s); rec.base = pos;
            e.render (n, ev.data(), (int) ev.size(), manual, rec); pos += n; left -= n; if (playing) ppq += n * bpm / 60.0 / sr;
        }
    }
    std::vector<long long> edges() const { std::vector<long long> v; for (size_t i = 0; i < t.size(); ++i) if (t[i].edge) v.push_back ((long long) i); return v; }
    std::vector<long long> of (bool pulses) const { std::vector<long long> v; for (size_t i = 0; i < q.size(); ++i) if (pulses ? q[i].pulse : q[i].beat) v.push_back ((long long) i); return v; }
    std::vector<long long> clockOn() const { std::vector<long long> v; for (auto& m : rec.m) if (! m.note && m.n == 79 && m.v == 127) v.push_back (m.at); return v; }
};

static void testFollows()
{
    for (int tempo : { tempoLogic, tempoTap, tempoHoldClock })
        for (int follow : { followRandomBeat, followRandomClock })
            for (int block : { 32, 256, 1024, 0 })
            {
                Settings s; s.holdFollows = follow; s.random.tempo = tempo; s.random.moves = movesRhythm; s.random.slider = 1.0; s.clock = tempo == tempoHoldClock ? clockInternal : clockNotes; s.rateHz = 2.0;
                Host h (s); h.block = block; h.playing = true; h.run (20.0);
                const auto e = h.edges(), want = h.of (follow == followRandomClock);
                CHECK (e == want && e.size() > (follow == followRandomClock ? 60u : 35u), "tempo %d, follow %d, block %d: a sample moment at every one, at its sample (%d of %d)", tempo, follow, block, (int) e.size(), (int) want.size());
                CHECK (h.clockOn() == e, "and the Clock output with it (%d)", (int) h.clockOn().size());
                bool fresh = true; for (size_t k = 1; k < e.size(); ++k) fresh = fresh && std::fabs (h.t[(size_t) e[k]].level - h.t[(size_t) e[k] - 1].level) > 1e-9;
                bool exact = true; { std::map<long long, int> at; int c = 0; for (auto& m : h.rec.m) { if (m.n == 75) c = m.v; if (m.n == 76) at[m.at] = c * 128 + m.v; } for (auto x : e) exact = exact && at.count (x) && at[x] == toFourteenBit (h.t[(size_t) x].level); }
                CHECK (fresh && exact, "each takes a new value and sends it at its own sample");
                bool quiet = true; for (auto& m : h.rec.m) quiet = quiet && m.n != 92 && m.n != 94 && m.n != 95; CHECK (quiet, "with RANDOM and RND CLOCK off nothing of theirs is sent");
            }
    {   Settings s; s.holdFollows = followRandomBeat; Host h (s); h.play (1000, 5000, 60); h.run (2.0); CHECK (h.edges().empty(), "Logic stopped: it waits, and notes do nothing");
        h.playing = true; h.run (1.0); CHECK (h.edges().size() == 2, "playing: it steps"); h.playing = false; h.e.panic(); h.run (1.0); CHECK (h.edges().size() == 2 && std::fabs (h.t.back().level - 0.5) < 1e-3 && ! h.e.pulses().anyOn(), "stopped: 0 V, the Clock ended"); }
    {   // notes set the beat, the hold steps in the rhythm made from it: no circle
        Settings s; s.holdFollows = followRandomClock; s.random.tempo = tempoHoldClock; s.random.moves = movesRhythm; s.random.slider = 1.0; Host h (s); for (int k = 0; k < 20; ++k) h.play (4800 + k * 24000, 6000, 60); h.run (11.0);
        const auto b = h.of (false); bool ok = b.size() == 20; for (size_t k = 0; ok && k < b.size(); ++k) ok = b[k] == 4800 + (long long) k * 24000; CHECK (ok && h.edges() == h.of (true) && h.edges().size() > 25, "notes, random rhythm: %d notes, %d steps", (int) b.size(), (int) h.edges().size()); }
    {   // the Trigger button still works
        Settings s; s.holdFollows = followRandomBeat; Host h (s); h.run (0.1); h.run (0.1, true); h.run (0.1); CHECK (h.edges().size() == 1, "the Trigger button counts while it waits (%d)", (int) h.edges().size()); }
    {   // hold and track: tracks for the first half of each beat
        Settings s; s.holdFollows = followRandomBeat; s.mode = modeHoldTrack; Host h (s); h.playing = true; h.run (4.0); long long tr = 0; for (auto& x : h.t) tr += x.tracking ? 1 : 0; CHECK (std::llabs (tr - 96000) < 10 && ! h.t[23000].tracking && h.t[1000].tracking, "hold and track: tracks for the first half (%lld)", tr); }
    {   // changing what it follows never makes a sample moment by itself, and never leaves the Clock on
        Settings s; Host h (s); h.play (100, 480000, 60); h.playing = true; h.run (0.21); const auto n = h.edges().size(); CHECK (n == 1, "a held note: one");
        for (int k = 0; k < 30; ++k) { h.s.holdFollows = (k % 3); const size_t before = h.t.size(); h.run (256 / 48000.0); for (auto x : h.edges()) if (x >= (long long) before) { const auto p = h.of (true); CHECK (std::find (p.begin(), p.end(), x) != p.end(), "only a real pulse makes one"); } }
        h.s.holdFollows = followClock; h.run (12.0); CHECK (! h.e.pulses().anyOn() && ! h.e.gate(), "back on This clock, the note released: the Clock low"); }
}

static void testLegato()
{
    auto count = [] (bool on, std::vector<std::vector<long long>> notes, std::vector<long long>* at = nullptr, std::vector<long long>* out = nullptr, int block = 256, int source = clockNotes) {
        Settings s; s.countLegato = on; s.clock = source; Host h (s); h.block = block; int k = 60; for (auto& x : notes) h.play (x[0], x[1], k++); h.run (2.0);
        if (at) *at = h.edges(); if (out) *out = h.clockOn(); CHECK (! h.e.pulses().anyOn() && ! h.e.gate(), "nothing left on"); return (int) h.edges().size(); };
    const std::vector<std::vector<long long>> line { { 1000, 30000 }, { 13000, 30000 }, { 25000, 30000 }, { 60000, 5000 } };
    CHECK (count (false, line) == 2, "off: legato notes do not count, as before");
    for (int block : { 32, 256, 1024, 0 })
    {
        std::vector<long long> at, out; count (true, line, &at, &out, block);
        CHECK ((at == std::vector<long long> { 1000, 13000, 25000, 60000 }) && out == at, "on: every note at its own sample, and the Clock output restarts (%d, %d)", (int) at.size(), (int) out.size());
    }
    CHECK (count (true, { { 1000, 20000 }, { 1300, 20000 }, { 1900, 20000 }, { 2400, 20000 } }) == 1, "a hand-played chord (29 ms) is one");
    CHECK (count (true, { { 1000, 20000 }, { 1000, 20000 }, { 1000, 20000 } }) == 1, "an exact chord is one");
    CHECK (count (true, { { 1000, 20000 }, { 2440, 20000 } }) == 2, "30 ms apart: two");
    CHECK (count (true, { { 1000, 3000 }, { 4000, 3000 }, { 7000, 3000 } }) == 3, "back-to-back: each counts, once");
    CHECK (count (true, { { 1000, 500 }, { 1800, 500 } }) == 2, "separate short notes still both count, however close");
    CHECK (count (true, line, nullptr, nullptr, 256, clockButton) == 0, "only with Clock on Notes");
    {   // a run of 200 overlapping notes; releases never count
        std::vector<std::vector<long long>> run; for (int k = 0; k < 60; ++k) run.push_back ({ 500 + k * 1500, 4000 }); CHECK (count (true, run) == 60, "a fast legato run: every note"); }
    {   Settings s; s.countLegato = true; s.sendAs = sendAsNote; Host h (s); h.play (1000, 40000, 60); h.play (20000, 40000, 62); h.run (2.0); int on = 0, bad = 0; for (auto& m : h.rec.m) if (m.note) { bad += m.v > 0 ? on != 0 : on != 1; on = m.v > 0 ? 1 : 0; } CHECK (bad == 0 && on == 0, "Clock as a note: ended and struck again, never doubled"); }
    {   // switching it on while a key is held does nothing by itself
        Settings s; Host h (s); h.play (1000, 60000, 60); h.play (40000, 9000, 64); h.run (0.5); h.s.countLegato = true; h.run (0.2); CHECK (h.edges().size() == 1, "switched on while held: nothing"); h.run (1.0); CHECK (h.edges().size() == 2, "the next note counts"); }
}

static void testSlew()
{
    for (double sr : { 44100.0, 48000.0, 96000.0 })
        for (auto [up, down] : { std::pair<double, double> { 0.05, 0.4 }, { 0.3, 0.02 }, { 0.0, 0.25 }, { 0.25, 0.0 }, { 0.2, -1.0 } })
        {
            Settings s; s.clock = clockInternal; s.rateHz = 1.0; s.slew = up; s.slewDown = down; Host h (s, sr); h.run (30.0); const auto e = h.edges(); int ups = 0, downs = 0, wrong = 0; double most = 0;
            for (size_t k = 0; k + 1 < e.size(); ++k)
            {
                const double from = h.t[(size_t) e[k] - 1].level, to = h.t[(size_t) e[k + 1] - 1].level; if (std::fabs (to - from) < 0.01) continue;
                const double want = to > from ? up : (down < 0 ? up : down); (to > from ? ups : downs)++;
                long long at = e[k]; while (std::fabs (h.t[(size_t) at].level - to) > 1e-12) ++at;
                const long long len = want <= 0 ? 1 : std::llround (want * sr); if (std::llabs (at - e[k] + 1 - len) > 1) ++wrong;
                if (want > 0) for (long long i = e[k]; i <= at; ++i) most = std::max (most, std::fabs (h.t[(size_t) i].level - h.t[(size_t) i - 1].level));
            }
            CHECK (wrong == 0 && ups > 5 && downs > 5 && most < 0.012, "up %.2f s, down %.2f s at %.0f: exact (%d up, %d down, %d wrong), no jumps (%.4f)", up, down, sr, ups, downs, wrong, most);
        }
    {   // turning about in the middle of a glide, and new times during one: no jump
        Settings s; s.clock = clockInternal; s.rateHz = 9.0; s.slew = 0.3; s.slewDown = 0.7; Host h (s); double most = 0; for (int k = 0; k < 200; ++k) { h.s.slew = 0.05 + 0.01 * (k % 40); h.s.slewDown = k % 9 == 0 ? -1.0 : 0.6 - 0.01 * (k % 50); h.run (0.05); }
        for (size_t i = 1; i < h.t.size(); ++i) most = std::max (most, std::fabs (h.t[i].level - h.t[i - 1].level)); CHECK (most < 0.003, "never a jump (%.5f)", most); }
    {   // hold and track on noise: quick up, slow down rides high
        double mean[2]; for (int k = 0; k < 2; ++k) { Settings s; s.mode = modeHoldTrack; s.slew = k ? 1.0 : 0.02; s.slewDown = k ? 0.02 : 1.0; Host h (s); h.play (100, 480000, 60); h.run (4.0); mean[k] = 0; for (size_t i = 96000; i < h.t.size(); ++i) mean[k] += h.t[i].level / (double) (h.t.size() - 96000); } CHECK (mean[0] > 0.6 && mean[1] < 0.4, "hold and track: quick up rides high (%.2f), quick down low (%.2f)", mean[0], mean[1]); }
}

static void fuzz (unsigned seed)
{
    std::mt19937 r (seed); auto pick = [&] (int n) { return (int) (r() % (unsigned) n); }; auto fr = [&] { return (r() % 1001) / 1000.0; };
    Engine e; e.setSeed (seed); Settings s; std::map<int, int> cc[2], note[2]; int bad = 0, starts = 0; double ppq = 0; bool playing = false, manual = false;
    auto take = [&] (const Rec& rec) { for (auto& m : rec.m) for (int k = 0; k < 2; ++k) { if (! m.note && m.n == (k ? 92 : 79)) { bad += (m.v > 0) == (cc[k][m.ch] > 0); cc[k][m.ch] = m.v; starts += m.v > 0; } if (m.note && m.n == (k ? 49 : 48)) { bad += (m.v > 0) == (note[k][m.ch] > 0); note[k][m.ch] = m.v; starts += m.v > 0; } } };
    for (int b = 0; b < 60000; ++b)
    {
        if (pick (8) == 0) switch (pick (16)) { case 0: case 1: s.holdFollows = pick (3); break; case 2: s.countLegato = pick (2); break; case 3: s.slew = pick (3) ? fr() : 0; break; case 4: s.slewDown = pick (3) ? fr() : pick (2) - 1.0; break; case 5: s.mode = pick (2); break;
            case 6: s.clock = pick (3); break; case 7: s.sendAs = pick (3); break; case 8: s.outChannel = 1 + pick (16); break; case 9: s.random.tempo = pick (3); break; case 10: s.random.slider = fr(); s.random.moves = pick (3); break; case 11: s.random.outOn = pick (2); s.random.clockOn = pick (2); break;
            case 12: s.random.beat = pick (7); break; case 13: s.random.bpm = 10 + 290 * fr(); ++s.random.taps; break; case 14: s.pulseOn[0] = pick (4) != 0; break; default: s.rateHz = 0.1 + 39 * fr(); break; }
        if (pick (150) == 0) { playing = ! playing; if (! playing) e.panic(); } if (pick (60) == 0) manual = ! manual; if (pick (3000) == 0) e.prepare (48000);
        std::vector<InputEvent> ev; const int n = pick (6) == 0 ? pick (3) : pick (800); int o = 0;
        for (int k = pick (3) == 0 ? pick (5) : 0; k > 0; --k) { o = std::min (n > 0 ? n - 1 : 0, o + pick (200)); ev.push_back ({ o, pick (2) ? InputEvent::noteOn : InputEvent::noteOff, 0, (std::uint8_t) (60 + pick (4)), 90 }); }
        Transport t; t.playing = playing; t.ppq = ppq; t.hasPpq = true; if (playing) ppq += n * 2.0 / 48000; e.setTransport (t); e.setSettings (s); Rec rec; if (pick (80) == 0) e.flushOnly (n, rec); else e.render (n, ev.data(), (int) ev.size(), manual, rec); take (rec);
        bad += std::isfinite (e.output()) && e.output() >= 0 && e.output() <= 1 ? 0 : 1;
    }
    s.clock = clockNotes; s.holdFollows = followClock; e.setSettings (s); e.panic(); Rec rec; e.setTransport ({}); e.render (256, nullptr, 0, false, rec); take (rec);
    int left = 0; for (int k = 0; k < 2; ++k) { for (auto& x : cc[k]) left += x.second > 0; for (auto& x : note[k]) left += x.second > 0; }
    CHECK (bad == 0 && left == 0 && starts > 2000, "fuzz %u: %d problems, %d left on, %d starts", seed, bad, left, starts); std::printf ("hold fuzz %u: 60,000 blocks, %d gates, nothing stuck\n", seed, starts);
}

int main()
{
    testFollows(); testLegato(); testSlew(); fuzz (5); fuzz (640);
    std::printf ("hold tests: %d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
