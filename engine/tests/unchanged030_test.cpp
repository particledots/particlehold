// Proves that nothing in 0.3.0 changed: the engine against a frozen copy of the 0.3.0 engine (engine/frozen-0.3.0, only
// its namespace renamed), random section included, with the three 0.4.0 controls at their defaults. Long random
// sessions; every MIDI message the same, in the same order, at the same sample, and everything the panel shows.

#include "particlehold/Engine.h"
#include "particlehold030/Engine.h"

#include <cstdio>
#include <random>
#include <vector>

struct Msg { int o, ch, n, v; bool note; bool operator== (const Msg& b) const { return o == b.o && ch == b.ch && n == b.n && v == b.v && note == b.note; } };
template <class Base> struct Rec final : Base
{
    std::vector<Msg> m;
    void cc (int o, int ch, int n, int v) override   { m.push_back ({ o, ch, n, v, false }); }
    void note (int o, int ch, int n, int v) override { m.push_back ({ o, ch, n, v, true }); }
};

static bool session (unsigned seed, long long& messages, long long& fromRandom)
{
    std::mt19937 r (seed);
    auto pick = [&] (int n) { return (int) (r() % (unsigned) n); };
    auto frac = [&] { return (double) (r() % 10001) / 10000.0; };
    particlehold::Engine a; particlehold030::Engine b;
    a.setSeed (seed * 91ull + 3); b.setSeed (seed * 91ull + 3);
    const double rates[] = { 44100.0, 48000.0, 96000.0 };
    double sr = rates[pick (3)], ppq = 0.0, bpm = 120.0;
    a.prepare (sr); b.prepare (sr);
    particlehold::Settings sa; particlehold030::Settings sb;
    bool manual = false, playing = false;
    std::vector<particlehold::InputEvent> ea; std::vector<particlehold030::InputEvent> eb;
    for (int block = 0; block < 20000; ++block)
    {
        const int n = pick (8) == 0 ? pick (3) : pick (1025);
#define BOTH(field, value) do { const auto x = value; sa.field = x; sb.field = x; } while (0)
        if (pick (6) == 0)
            switch (pick (27))
            {
                case 0: BOTH (mode, pick (2)); break;             case 1: BOTH (level, frac()); break;
                case 2: BOTH (rectify, pick (2) == 0); break;     case 3: BOTH (slew, pick (3) == 0 ? 0.0 : 0.005 + frac() * 0.5); break;
                case 4: BOTH (rateHz, 0.05 + 39.0 * frac()); break; case 5: case 6: BOTH (clock, pick (3)); break;
                case 7: BOTH (source, pick (5)); break;           case 8: BOTH (sourceCc, pick (128)); break;
                case 9: BOTH (outChannel, 1 + pick (16)); break;  case 10: BOTH (outOn[0], pick (4) != 0); BOTH (outOn[1], pick (2) != 0); break;
                case 11: BOTH (pulseOn[0], pick (4) != 0); break; case 12: BOTH (sendAs, pick (3)); break;
                case 13: BOTH (random.outOn, pick (5) != 0); break; case 14: BOTH (random.clockOn, pick (5) != 0); break;
                case 15: BOTH (random.algorithm, pick (6)); break; case 16: BOTH (random.slider, frac()); break;
                case 17: BOTH (random.moves, pick (3)); break;    case 18: BOTH (random.lock, pick (3) == 0); break;
                case 19: BOTH (random.cv, frac() * 10.0 - 5.0); break; case 20: BOTH (random.cvSource, pick (6)); break;
                case 21: BOTH (random.offset, frac() * 10.0 - 5.0); break; case 22: BOTH (random.level, frac()); break;
                case 23: BOTH (random.tempo, pick (3)); break;    case 24: BOTH (random.beat, pick (7)); break;
                case 25: BOTH (random.bpm, 10.0 + 290.0 * frac()); break;
                default: BOTH (random.taps, sa.random.taps + 1u); break;
            }
        if (pick (40) == 0) manual = ! manual;
        a.setSettings (sa); b.setSettings (sb);
        if (pick (250) == 0) playing = ! playing;
        if (pick (400) == 0) ppq = frac() * 64.0;
        if (pick (400) == 0) bpm = 30.0 + 250.0 * frac();
        if (pick (400) == 0) { a.panic(); b.panic(); }
        if (pick (3000) == 0) { sr = rates[pick (3)]; a.prepare (sr); b.prepare (sr); }
        particlehold::Transport ta; ta.playing = playing; ta.bpm = bpm; ta.ppq = ppq; ta.hasPpq = true;
        particlehold030::Transport tb; tb.playing = playing; tb.bpm = bpm; tb.ppq = ppq; tb.hasPpq = true;
        if (playing) ppq += (double) n * bpm / 60.0 / sr;
        a.setTransport (ta); b.setTransport (tb);
        ea.clear(); eb.clear();
        int o = 0;
        for (int k = pick (4) == 0 ? pick (6) : 0; k > 0; --k)
        {
            o += pick (n > 8 ? n / 4 : 2); if (o >= n) o = n > 0 ? n - 1 : 0;
            const int kind = pick (10);
            particlehold::InputEvent e { o, particlehold::InputEvent::noteOff, (std::uint8_t) pick (2), (std::uint8_t) (60 + pick (4)), 0 };
            if (kind < 4)       { e.kind = particlehold::InputEvent::noteOn; e.value = 1 + pick (127); }
            else if (kind == 7) { e.kind = particlehold::InputEvent::controller; e.number = (std::uint8_t) (pick (2) ? 1 : pick (128)); e.value = pick (128); }
            else if (kind == 8) { e.kind = pick (2) ? particlehold::InputEvent::pitchBend : particlehold::InputEvent::pressure; e.value = pick (128); }
            else if (kind == 9 && pick (4) == 0) e.kind = particlehold::InputEvent::allNotesOff;
            ea.push_back (e); eb.push_back ({ e.offset, (particlehold030::InputEvent::Kind) e.kind, e.channel, e.number, e.value });
        }
        Rec<particlehold::MidiSink> ra; Rec<particlehold030::MidiSink> rb;
        if (pick (60) == 0) { a.flushOnly (n, ra); b.flushOnly (n, rb); }
        else { a.render (n, ea.data(), (int) ea.size(), manual, ra); b.render (n, eb.data(), (int) eb.size(), manual, rb); }
        messages += (long long) rb.m.size();
        for (auto& m : rb.m) fromRandom += m.n == 92 || m.n == 94 || m.n == 95 || (m.note && m.n == 49) ? 1 : 0;
        auto same = [] (double x, double y) { return ! (x < y) && ! (x > y); };
        const auto& qa = a.randomSection(); const auto& qb = b.randomSection();
        const bool panel = same (a.output(), b.output()) && same (a.input(), b.input()) && a.gate() == b.gate() && a.tracking() == b.tracking() && a.gliding() == b.gliding()
                        && a.edges() == b.edges() && a.scopeCount() == b.scopeCount() && a.pulses().starts (0) == b.pulses().starts (0)
                        && same (qa.output(), qb.output()) && qa.running() == qb.running() && qa.locked() == qb.locked() && qa.beats() == qb.beats()
                        && qa.asleep() == qb.asleep() && qa.scopeCount() == qb.scopeCount() && same (qa.cvNow(), qb.cvNow()) && same (qa.heldSlider(), qb.heldSlider());
        if (! (ra.m == rb.m) || ! panel) { std::printf ("FAIL seed %u block %d: differs from 0.3.0 (%d messages, 0.3.0 %d)\n", seed, block, (int) ra.m.size(), (int) rb.m.size()); return false; }
    }
    return true;
}

int main()
{
    int bad = 0; long long messages = 0, fromRandom = 0;
    for (unsigned s = 1; s <= 24; ++s) bad += session (s, messages, fromRandom) ? 0 : 1;
    if (fromRandom < 10000) { std::printf ("FAIL the random section hardly sent anything\n"); ++bad; }
    std::printf ("unchanged since 0.3.0: 24 random sessions (480,000 blocks), %lld messages compared (%lld of the random section), %d sessions differ\n", messages, fromRandom, bad);
    return bad == 0 ? 0 : 1;
}
