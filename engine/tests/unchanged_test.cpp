// Proves that the sample and hold did not change: the engine against a frozen copy of the 0.2.0 engine
// (engine/frozen-0.2.0, only its namespace renamed; its checksums are checked in the workflow).
// Long random sessions: notes, controllers, bends, aftertouch, settings, stops, bypass, sample rate changes, blocks of
// 0 to 1024 samples. Every MIDI message must be the same, in the same order, at the same sample, and so must
// everything the panel shows.
//   Pass 1: the random section off (as every older project opens).
//   Pass 2: the random section on and changing all the time: with its own messages (CC 92, 94, 95, note 49) taken
//           out, the rest must still be the same.

#include "particlehold/Engine.h"
#include "particlehold020/Engine.h"

#include <cstdio>
#include <random>
#include <vector>

struct Msg
{
    int o, ch, n, v; bool note;
    bool operator== (const Msg& b) const { return o == b.o && ch == b.ch && n == b.n && v == b.v && note == b.note; }
};
struct RecNew final : particlehold::MidiSink
{
    std::vector<Msg> old; long long extra = 0;
    void cc (int o, int ch, int n, int v) override
    {
        if (n == 92 || n == 94 || n == 95) ++extra; else old.push_back ({ o, ch, n, v, false });
    }
    void note (int o, int ch, int n, int v) override { if (n == 49) ++extra; else old.push_back ({ o, ch, n, v, true }); }
};
struct RecOld final : particlehold020::MidiSink
{
    std::vector<Msg> m;
    void cc (int o, int ch, int n, int v) override   { m.push_back ({ o, ch, n, v, false }); }
    void note (int o, int ch, int n, int v) override { m.push_back ({ o, ch, n, v, true }); }
};

static bool session (unsigned seed, bool randomOn, long long& messages, long long& extra)
{
    std::mt19937 r (seed);
    auto pick = [&] (int n) { return (int) (r() % (unsigned) n); };
    auto frac = [&] { return (double) (r() % 10001) / 10000.0; };
    particlehold::Engine a;
    particlehold020::Engine b;
    a.setSeed (seed * 77ull + 5); b.setSeed (seed * 77ull + 5);
    const double rates[] = { 44100.0, 48000.0, 96000.0 };
    double sr = rates[pick (3)];
    a.prepare (sr); b.prepare (sr);
    particlehold::Settings sa; particlehold020::Settings sb;
    const int sizes[] = { 32, 64, 128, 256, 512, 1024, 0, 1 };
    bool manual = false; double ppq = 0.0;
    std::vector<particlehold::InputEvent> ea; std::vector<particlehold020::InputEvent> eb;
    for (int block = 0; block < 20000; ++block)
    {
        const int n = pick (3) == 0 ? pick (1025) : sizes[pick (8)];
        if (pick (12) == 0)
        {
            switch (pick (12))
            {
                case 0: sa.mode = sb.mode = pick (2); break;
                case 1: sa.level = sb.level = frac(); break;
                case 2: sa.rectify = sb.rectify = pick (2) == 0; break;
                case 3: sa.slew = sb.slew = pick (2) == 0 ? 0.0 : 0.005 + frac() * 0.4; break;
                case 4: sa.rateHz = sb.rateHz = 0.05 + frac() * 39.0; break;
                case 5: case 6: sa.clock = sb.clock = pick (3); break;
                case 7: sa.source = sb.source = pick (5); break;
                case 8: sa.sourceCc = sb.sourceCc = pick (2) == 0 ? 1 : pick (128); break;
                case 9: sa.outChannel = sb.outChannel = 1 + pick (16); break;
                case 10: { const int k = pick (3); const bool on = pick (4) != 0;
                           if (k < 2) sa.outOn[k] = sb.outOn[k] = on; else sa.pulseOn[0] = sb.pulseOn[0] = on; break; }
                default: sa.sendAs = sb.sendAs = pick (3); break;
            }
        }
        if (randomOn && pick (6) == 0)
        {
            auto& q = sa.random;
            q.outOn = pick (5) != 0; q.clockOn = pick (5) != 0; q.algorithm = pick (6); q.slider = frac(); q.moves = pick (3);
            q.lock = pick (4) == 0; q.cv = frac() * 10.0 - 5.0; q.cvSource = pick (6); q.cvCc = pick (128);
            q.offset = frac() * 10.0 - 5.0; q.level = frac(); q.tempo = pick (3); q.beat = pick (7); q.bpm = 10.0 + frac() * 290.0;
            q.taps += pick (3) == 0 ? 1u : 0u;
        }
        if (pick (40) == 0) manual = ! manual;
        a.setSettings (sa); b.setSettings (sb);
        if (pick (300) == 0) { a.panic(); b.panic(); }
        if (pick (2500) == 0) { sr = rates[pick (3)]; a.prepare (sr); b.prepare (sr); }
        particlehold::Transport t;
        t.playing = randomOn && (block / 500) % 4 != 0; t.bpm = 128.0; t.ppq = ppq; t.hasPpq = true;
        if (t.playing) ppq += (double) n * 128.0 / 60.0 / sr;
        a.setTransport (t);

        ea.clear(); eb.clear();
        int o = 0;
        for (int k = pick (4) == 0 ? pick (6) : 0; k > 0; --k)
        {
            o += pick (n > 8 ? n / 4 : 2); if (o >= n) o = n > 0 ? n - 1 : 0;
            const int kind = pick (10); const int value = pick (128), num = pick (6) == 0 ? pick (128) : 60 + pick (4), ch = pick (2);
            particlehold::InputEvent e { o, particlehold::InputEvent::noteOn, (std::uint8_t) ch, (std::uint8_t) num, value };
            if (kind < 3)       { e.kind = particlehold::InputEvent::noteOn; if (e.value == 0) e.value = 1; }
            else if (kind < 7)  { e.kind = particlehold::InputEvent::noteOff; e.value = 0; }
            else if (kind == 7) { e.kind = particlehold::InputEvent::controller; e.number = (std::uint8_t) (pick (2) == 0 ? 1 : pick (128)); }
            else if (kind == 8) { e.kind = pick (2) == 0 ? particlehold::InputEvent::pitchBend : particlehold::InputEvent::pressure; e.value = value; }
            else                { e.kind = pick (6) == 0 ? particlehold::InputEvent::allNotesOff : particlehold::InputEvent::noteOff; e.value = 0; }
            ea.push_back (e);
            eb.push_back ({ e.offset, (particlehold020::InputEvent::Kind) e.kind, e.channel, e.number, e.value });
        }
        RecNew ra; RecOld rb;
        if (pick (60) == 0) { a.flushOnly (n, ra); b.flushOnly (n, rb); }
        else
        {
            a.render (n, ea.data(), (int) ea.size(), manual, ra);
            b.render (n, eb.data(), (int) eb.size(), manual, rb);
        }
        messages += (long long) rb.m.size(); extra += ra.extra;
        auto same = [] (double x, double y) { return ! (x < y) && ! (x > y); };
        const bool panel = same (a.output(), b.output()) && same (a.input(), b.input()) && a.gate() == b.gate() && a.tracking() == b.tracking()
                        && a.gliding() == b.gliding() && a.edges() == b.edges() && a.heldKeys() == b.heldKeys() && a.scopeCount() == b.scopeCount()
                        && a.pulses().starts (0) == b.pulses().starts (0) && a.ccStream().lastSent (0) == b.ccStream().lastSent (0)
                        && a.ccStream().lastSent (1) == b.ccStream().lastSent (1);
        if (! (ra.old == rb.m) || ! panel) { std::printf ("FAIL seed %u block %d: differs from 0.2.0 (%d messages, 0.2.0 %d)\n", seed, block, (int) ra.old.size(), (int) rb.m.size()); return false; }
        if (! randomOn && ra.extra != 0) { std::printf ("FAIL seed %u: the random section is off but sent something\n", seed); return false; }
    }
    return true;
}

int main()
{
    int bad = 0;
    long long messages = 0, extraOff = 0, extraOn = 0;
    for (unsigned s = 1; s <= 12; ++s) bad += session (s, false, messages, extraOff) ? 0 : 1;
    for (unsigned s = 101; s <= 112; ++s) bad += session (s, true, messages, extraOn) ? 0 : 1;
    if (extraOn < 10000) { std::printf ("FAIL the random section hardly sent anything (%lld)\n", extraOn); ++bad; }
    std::printf ("unchanged: 24 random sessions (480,000 blocks), %lld messages compared with the 0.2.0 engine, %d sessions differ; the random section sent %lld (off) and %lld (on)\n",
                 messages, bad, extraOff, extraOn);
    return bad == 0 ? 0 : 1;
}
