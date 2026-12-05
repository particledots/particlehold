// euclideanCheck: runs the plugin layer without a host. The build workflow runs it on every push and fails if any
// check fails.
//
//   1. The controls: 37, exactly the script's (from euclid::controls(), which the equivalence test checks against the
//      script): ids, names, order, ranges, defaults, menu.
//   2. It is a MIDI effect: no audio buses, MIDI in and out, no latency, no tail, no panel of its own (Logic's generic
//      controls).
//   3. Plugin against engine: the plugin's MIDI is the engine's notes at the right samples (note on at its beat, note
//      off at its own beat, channel 1, pitch, velocity), through odd block sizes, 44.1 / 48 / 96 kHz, tempo changes
//      and cycle loops.
//   4. A note played in resets the mutations; incoming MIDI does not pass through (as in the script).
//   5. Reset Mutations resets them and springs back to off; it never opens held from a saved project.
//   6. Transport stop, bypass, reset() and prepareToPlay(): every pending note off goes out at once.
//   7. Saved state: every control comes back.
//   8. Stuck-note fuzz: random block sizes (0 and 1 too), every control moved, stops, loops, relocations, bypass,
//      notes in. After a stop nothing is left sounding.

#include "PluginProcessor.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <random>
#include <tuple>
#include <vector>

static int checks = 0, failures = 0;

#define CHECK(cond, ...)                                                   \
    do {                                                                   \
        ++checks;                                                          \
        if (! (cond)) {                                                    \
            if (failures < 40) {                                           \
                std::printf ("FAIL line %d: %s   ", __LINE__, #cond);      \
                std::printf (__VA_ARGS__);                                 \
                std::printf ("\n");                                        \
            }                                                              \
            ++failures;                                                    \
        }                                                                  \
    } while (0)

struct FakePlayHead final : juce::AudioPlayHead
{
    bool playing = true;
    double ppq = 0.0, bpm = 120.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setIsPlaying (playing);
        p.setPpqPosition (ppq);
        p.setBpm (bpm);
        return p;
    }
};

struct Ev { long long at; bool on; int channel, pitch, velocity; };

struct Runner
{
    EuclideanProcessor proc;
    FakePlayHead ph;
    double sr = 48000.0;
    long long pos = 0;
    std::vector<Ev> events;

    explicit Runner (double rate = 48000.0, std::uint32_t seed = 42) : sr (rate)
    {
        proc.setSeed (seed);
        proc.setPlayHead (&ph);
        proc.prepareToPlay (sr, 512);
    }
    ~Runner() { proc.setPlayHead (nullptr); }

    // One block; the playhead moves on by the block's length when playing.
    juce::MidiBuffer block (int n, const juce::MidiBuffer& in = {}, bool bypass = false)
    {
        juce::AudioBuffer<float> audio (0, n);
        juce::MidiBuffer midi (in);
        if (bypass) proc.processBlockBypassed (audio, midi);
        else proc.processBlock (audio, midi);
        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            if (m.isNoteOn()) events.push_back ({ pos + meta.samplePosition, true, m.getChannel(), m.getNoteNumber(), m.getVelocity() });
            else if (m.isNoteOff()) events.push_back ({ pos + meta.samplePosition, false, m.getChannel(), m.getNoteNumber(), 0 });
        }
        pos += n;
        if (ph.playing) ph.ppq += (double) n * ph.bpm / (60.0 * sr);
        return midi;
    }

    void set (int index, float value)
    {
        auto* p = dynamic_cast<juce::RangedAudioParameter*> (proc.getValueTreeState().getParameter (euclid::controls()[(size_t) index].id));
        p->setValueNotifyingHost (p->convertTo0to1 (value));
    }
    float get (int index) { return proc.getValueTreeState().getRawParameterValue (euclid::controls()[(size_t) index].id)->load(); }
};

static bool mutated (const euclid::Engine& e)
{
    for (int v = 0; v < euclid::kNumVoices; ++v)
        if (e.currentPattern (v) != e.basePattern (v)) return true;
    return false;
}

// ---------------------------------------------------------------------------------------------- 1. controls
static void checkControls()
{
    EuclideanProcessor proc;
    const auto& list = euclid::controls();
    CHECK ((int) list.size() == 37, "the script has 37 controls, the list has %d", (int) list.size());
    const auto params = proc.getParameters();
    CHECK (params.size() == 37, "%d parameters", params.size());
    for (int i = 0; i < juce::jmin ((int) list.size(), params.size()); ++i)
    {
        const auto& c = list[(size_t) i];
        auto* p = dynamic_cast<juce::RangedAudioParameter*> (params[i]);
        CHECK (p != nullptr && p->getParameterID() == juce::String (c.id), "control %d id", i);
        if (p == nullptr) continue;
        CHECK (p->getName (64) == juce::String (c.name), "control %d name %s", i, p->getName (64).toRawUTF8());
        const auto range = p->getNormalisableRange();
        CHECK ((int) range.start == c.minValue && (int) range.end == c.maxValue, "%s range", c.name.c_str());
        CHECK (juce::roundToInt (p->convertFrom0to1 (p->getDefaultValue())) == c.defaultValue, "%s default", c.name.c_str());
        CHECK (juce::roundToInt (p->convertFrom0to1 (p->getValue())) == c.defaultValue, "%s starts at its default", c.name.c_str());
        if (c.type == euclid::ControlType::menu)
        {
            auto* ch = dynamic_cast<juce::AudioParameterChoice*> (p);
            CHECK (ch != nullptr && ch->choices.joinIntoString (",") == "1/4,1/8,1/8T,1/16,1/16T,1/32", "%s menu", c.name.c_str());
        }
        if (c.type == euclid::ControlType::checkbox || c.type == euclid::ControlType::momentary)
            CHECK (dynamic_cast<juce::AudioParameterBool*> (p) != nullptr, "%s is a switch", c.name.c_str());
        if (c.type == euclid::ControlType::lin)
            CHECK (dynamic_cast<juce::AudioParameterInt*> (p) != nullptr && p->getNumSteps() == c.maxValue - c.minValue + 1,
                   "%s whole numbers", c.name.c_str());
    }
    std::printf ("control list: %d controls, the script's names, ranges and defaults\n", params.size());
}

// ---------------------------------------------------------------------------------------------- 2. MIDI effect
static void checkMidiEffect()
{
    EuclideanProcessor proc;
    CHECK (proc.getBusCount (true) == 0 && proc.getBusCount (false) == 0, "no audio buses");
    CHECK (proc.acceptsMidi() && proc.producesMidi() && proc.isMidiEffect(), "MIDI effect");
    CHECK (! proc.hasEditor() && proc.createEditor() == nullptr, "no panel of its own");
    CHECK (proc.getLatencySamples() == 0 && proc.getTailLengthSeconds() <= 0.0, "no latency, no tail");
}

// ---------------------------------------------------------------------------------------------- 3. plugin against engine
struct RefSink final : euclid::NoteSink
{
    long long blockStart = 0; int n = 0; double startBeat = 0, spb = 0;
    std::vector<Ev>* out = nullptr;
    void note (int, double beat, int pitch, int velocity, double offBeat) override
    {
        const int last = std::max (0, n - 1);
        const long long on = blockStart + std::clamp ((long long) std::llround ((beat - startBeat) * spb), 0LL, (long long) last);
        const long long off = std::max (on + 1, blockStart + (long long) std::llround ((offBeat - startBeat) * spb));
        out->push_back ({ on, true, 1, pitch, velocity });
        out->push_back ({ off, false, 1, pitch, 0 });
    }
};

static void checkAgainstEngine()
{
    int scenarios = 0;
    long long notes = 0;
    const double rates[] = { 44100.0, 48000.0, 96000.0 };
    for (int sc = 0; sc < 9; ++sc)
    {
        const double sr = rates[sc % 3];
        const bool loops = sc >= 3 && sc < 6, tempoChanges = sc >= 6;
        Runner r (sr, 100u + (std::uint32_t) sc);
        std::mt19937 g (7u + (unsigned) sc);
        // A few settings away from the defaults, the same on both sides.
        euclid::Params params;
        if (sc > 0)
            for (int v = 0; v < euclid::kNumVoices; ++v)
            {
                auto& vp = params.voice[(size_t) v];
                vp.steps = 1 + (int) (g() % 32); vp.hits = (int) (g() % 33); vp.rotation = (int) (g() % 32);
                vp.rate = (int) (g() % 6); vp.mutation = (int) (g() % 101); vp.gate = 5 + (int) (g() % 96);
                vp.note = 30 + v; vp.velocity = 1 + (int) (g() % 127);
                r.set (euclid::controlIndex (v, euclid::vcSteps), (float) vp.steps);
                r.set (euclid::controlIndex (v, euclid::vcHits), (float) vp.hits);
                r.set (euclid::controlIndex (v, euclid::vcRotation), (float) vp.rotation);
                r.set (euclid::controlIndex (v, euclid::vcRate), (float) vp.rate);
                r.set (euclid::controlIndex (v, euclid::vcMutation), (float) vp.mutation);
                r.set (euclid::controlIndex (v, euclid::vcGate), (float) vp.gate);
                r.set (euclid::controlIndex (v, euclid::vcNote), (float) vp.note);
                r.set (euclid::controlIndex (v, euclid::vcVelocity), (float) vp.velocity);
            }
        euclid::Mulberry32 rng (100u + (std::uint32_t) sc);
        euclid::Engine ref ([&rng] { return rng(); });
        ref.setParams (params);
        std::vector<Ev> expected;
        RefSink sink;
        sink.out = &expected;

        const int sizes[] = { 1, 13, 64, 128, 256, 480, 512, 1000, 2048 };
        const double loopStart = 4.0, loopEnd = 20.0;   // ppq
        for (int b = 0; b < 3000; ++b)
        {
            const int n = sizes[g() % 9];
            if (tempoChanges && g() % 50 == 0) r.ph.bpm = 50.0 + (double) (g() % 180);
            if (loops && r.ph.ppq >= loopEnd) r.ph.ppq = loopStart + (r.ph.ppq - loopEnd);
            euclid::Timing t;
            t.playing = true;
            t.blockStartBeat = r.ph.ppq + 1.0;
            t.blockEndBeat = t.blockStartBeat + (double) n * r.ph.bpm / (60.0 * sr);
            sink.blockStart = r.pos; sink.n = n; sink.startBeat = t.blockStartBeat; sink.spb = sr * 60.0 / r.ph.bpm;
            ref.process (t, sink);
            r.block (n);
        }
        // Only what has happened by now (later note offs are still pending in the plugin).
        expected.erase (std::remove_if (expected.begin(), expected.end(), [&] (const Ev& e) { return e.at >= r.pos; }), expected.end());
        auto key = [] (const Ev& e) { return std::make_tuple (e.at, e.on, e.pitch, e.velocity, e.channel); };
        auto byKey = [&] (const Ev& a, const Ev& b) { return key (a) < key (b); };
        auto got = r.events;
        std::sort (expected.begin(), expected.end(), byKey);
        std::sort (got.begin(), got.end(), byKey);
        bool same = got.size() == expected.size();
        size_t firstBad = 0;
        for (; same && firstBad < got.size(); ++firstBad)
            if (key (got[firstBad]) != key (expected[firstBad])) same = false;
        CHECK (same, "scenario %d: plugin %d events, engine %d; first difference at %d (plugin at %lld pitch %d %s, engine at %lld pitch %d %s)",
               sc, (int) got.size(), (int) expected.size(), (int) firstBad,
               firstBad < got.size() ? got[firstBad].at : -1LL, firstBad < got.size() ? got[firstBad].pitch : -1,
               firstBad < got.size() && got[firstBad].on ? "on" : "off",
               firstBad < expected.size() ? expected[firstBad].at : -1LL, firstBad < expected.size() ? expected[firstBad].pitch : -1,
               firstBad < expected.size() && expected[firstBad].on ? "on" : "off");
        // At the same sample a note off always comes before a note on.
        bool order = true;
        for (size_t i = 1; i < r.events.size(); ++i)
            if (r.events[i].at == r.events[i - 1].at && ! r.events[i].on && r.events[i - 1].on) order = false;
            else if (r.events[i].at < r.events[i - 1].at) order = false;
        CHECK (order, "scenario %d: events in time order, note offs first at the same sample", sc);
        CHECK (std::count_if (got.begin(), got.end(), [] (const Ev& e) { return e.on; }) > 20, "scenario %d: plays", sc);
        ++scenarios;
        notes += (long long) std::count_if (got.begin(), got.end(), [] (const Ev& e) { return e.on; });
    }
    std::printf ("plugin against engine: %d scenarios, %lld notes at the exact samples\n", scenarios, notes);
}

// Play with 100%% mutation on every voice until some pattern has mutated.
static void playUntilMutated (Runner& r)
{
    for (int v = 0; v < euclid::kNumVoices; ++v)
    {
        r.set (euclid::controlIndex (v, euclid::vcMutation), 100.0f);
        r.set (euclid::controlIndex (v, euclid::vcRate), 5.0f);
    }
    for (int b = 0; b < 2000 && ! mutated (r.proc.getEngine()); ++b) r.block (512);
}

// ---------------------------------------------------------------------------------------------- 4. note in
static void checkNoteIn()
{
    Runner r;
    playUntilMutated (r);
    CHECK (mutated (r.proc.getEngine()), "mutation happens at 100%%");
    juce::MidiBuffer in;
    in.addEvent (juce::MidiMessage::noteOn (5, 100, (juce::uint8) 90), 10);
    in.addEvent (juce::MidiMessage::controllerEvent (5, 1, 64), 20);
    in.addEvent (juce::MidiMessage::noteOff (5, 100), 30);
    const auto out = r.block (512, in);
    CHECK (! mutated (r.proc.getEngine()), "a note in resets the mutations");
    bool passed = false;
    for (const auto meta : out) if (meta.getMessage().getChannel() == 5) passed = true;
    CHECK (! passed, "incoming MIDI does not pass through (as in the script)");
}

// ---------------------------------------------------------------------------------------------- 5. Reset Mutations
static void checkResetButton()
{
    Runner r;
    playUntilMutated (r);
    CHECK (mutated (r.proc.getEngine()), "mutated before the reset");
    r.set (euclid::kResetIndex, 1.0f);
    r.block (64);
    CHECK (r.get (euclid::kResetIndex) >= 0.5f, "the button is on until the message thread releases it");
    r.proc.releaseResetButtonNow();
    CHECK (r.get (euclid::kResetIndex) < 0.5f, "Reset Mutations springs back to off");

    // Directly: with the transport stopped nothing can mutate again, so the reset shows.
    Runner s;
    playUntilMutated (s);
    s.ph.playing = false;
    s.block (64);
    CHECK (mutated (s.proc.getEngine()), "still mutated after stop");
    s.set (euclid::kResetIndex, 1.0f);
    s.block (64);
    CHECK (! mutated (s.proc.getEngine()), "Reset Mutations resets every voice");
    s.block (64);
    s.proc.releaseResetButtonNow();
    s.block (64);
    s.ph.playing = true;
    playUntilMutated (s);
    CHECK (mutated (s.proc.getEngine()), "mutates again");
    s.set (euclid::kResetIndex, 1.0f);   // pressed again after springing back: works again
    s.ph.playing = false;
    s.block (64);
    CHECK (! mutated (s.proc.getEngine()), "the button works a second time");
}

// ---------------------------------------------------------------------------------------------- 6. nothing left sounding
static int sounding (const std::vector<Ev>& ev)
{
    std::map<int, int> n;
    for (const auto& e : ev) n[e.pitch] = e.on ? n[e.pitch] + 1 : std::max (0, n[e.pitch] - 1);
    int total = 0;
    for (auto& [p, c] : n) total += c;
    return total;
}

static void checkNoHangingNotes()
{
    struct Case { const char* name; int kind; };
    const Case cases[] = { { "transport stop", 0 }, { "bypass", 1 }, { "reset()", 2 }, { "prepareToPlay()", 3 }, { "releaseResources()", 4 } };
    for (const auto& c : cases)
    {
        Runner r;
        for (int v = 0; v < euclid::kNumVoices; ++v)
        {
            r.set (euclid::controlIndex (v, euclid::vcGate), 100.0f);
            r.set (euclid::controlIndex (v, euclid::vcHits), 16.0f);
        }
        for (int b = 0; b < 400; ++b) r.block (100);
        CHECK (sounding (r.events) > 0 && r.proc.pendingNoteOffs() > 0, "%s: notes sounding before (%d events, %d sounding, %d pending)", c.name, (int) r.events.size(), sounding (r.events), r.proc.pendingNoteOffs());
        switch (c.kind)
        {
            case 0: r.ph.playing = false; r.block (256); break;
            case 1: r.block (256, {}, true); break;
            case 2: r.proc.reset(); r.ph.playing = false; r.block (256); break;
            case 3: r.proc.prepareToPlay (48000.0, 512); r.ph.playing = false; r.block (256); break;
            case 4: r.proc.releaseResources(); r.ph.playing = false; r.block (256); break;
        }
        CHECK (sounding (r.events) == 0 && r.proc.pendingNoteOffs() == 0, "%s: nothing left sounding (%d)", c.name, sounding (r.events));
        // The note offs came at the first sample of that block.
        bool atStart = true;
        for (const auto& e : r.events) if (! e.on && e.at > r.pos - 256 && e.at != r.pos - 256) atStart = false;
        CHECK (atStart, "%s: the note offs come at once", c.name);
        // And it plays again.
        r.ph.playing = true;
        const auto before = r.events.size();
        for (int b = 0; b < 400; ++b) r.block (100);
        CHECK (r.events.size() > before, "%s: plays again", c.name);
    }
    // Bypass passes the incoming MIDI untouched.
    Runner r;
    juce::MidiBuffer in;
    in.addEvent (juce::MidiMessage::noteOn (3, 64, (juce::uint8) 99), 5);
    const auto out = r.block (128, in, true);
    bool through = false;
    for (const auto meta : out) if (meta.getMessage().isNoteOn() && meta.getMessage().getChannel() == 3 && meta.samplePosition == 5) through = true;
    CHECK (through, "bypassed: incoming MIDI passes untouched");
}

// ---------------------------------------------------------------------------------------------- 7. saved state
static void checkState()
{
    juce::MemoryBlock saved;
    std::vector<float> want;
    {
        Runner r;
        std::mt19937 g (5);
        for (int i = 1; i < euclid::kNumControls; ++i)
        {
            const auto& c = euclid::controls()[(size_t) i];
            r.set (i, (float) (c.minValue + (int) (g() % (unsigned) (c.maxValue - c.minValue + 1))));
        }
        r.set (euclid::kResetIndex, 1.0f);
        for (int i = 0; i < euclid::kNumControls; ++i) want.push_back (r.get (i));
        r.proc.getStateInformation (saved);
    }
    Runner r2;
    r2.proc.setStateInformation (saved.getData(), (int) saved.getSize());
    bool all = true;
    for (int i = 1; i < euclid::kNumControls; ++i) if (juce::roundToInt (r2.get (i)) != juce::roundToInt (want[(size_t) i])) all = false;
    CHECK (all, "every control comes back from a saved project");
    CHECK (r2.get (euclid::kResetIndex) < 0.5f, "Reset Mutations never opens held");
}

// ---------------------------------------------------------------------------------------------- 8. fuzz
static void checkFuzz()
{
    long long blocks = 0, notes = 0;
    for (int run = 0; run < 20; ++run)
    {
        Runner r (run % 2 ? 44100.0 : 48000.0, 900u + (std::uint32_t) run);
        std::mt19937 g (1234u + (unsigned) run);
        for (int b = 0; b < 4000; ++b)
        {
            const unsigned e = g() % 1000;
            if (e < 30)
            {
                const int i = (int) (g() % euclid::kNumControls);
                const auto& c = euclid::controls()[(size_t) i];
                r.set (i, (float) (c.minValue + (int) (g() % (unsigned) (c.maxValue - c.minValue + 1))));
                if (i == euclid::kResetIndex) r.proc.releaseResetButtonNow();
            }
            else if (e < 40) r.ph.playing = ! r.ph.playing;
            else if (e < 45) r.ph.ppq = (double) (g() % 64) + (double) (g() % 1000) / 1000.0;   // relocate / loop
            else if (e < 50) r.ph.bpm = 30.0 + (double) (g() % 270);
            else if (e < 52) r.proc.reset();
            juce::MidiBuffer in;
            if (e >= 52 && e < 60) in.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
            const int sizes[] = { 0, 1, 2, 31, 64, 256, 512, 1024, 2048, 4096 };
            const int n = sizes[g() % 10];
            r.block (n, in, e >= 990);
            ++blocks;
        }
        r.ph.playing = false;
        r.block (64);
        CHECK (sounding (r.events) == 0 && r.proc.pendingNoteOffs() == 0, "fuzz run %d: nothing left sounding after stop (%d)", run, sounding (r.events));
        bool ok = true;
        for (const auto& e : r.events)
            if (e.channel != 1 || e.pitch < 0 || e.pitch > 127 || (e.on && (e.velocity < 1 || e.velocity > 127))) ok = false;
        CHECK (ok, "fuzz run %d: every note valid, channel 1", run);
        notes += (long long) std::count_if (r.events.begin(), r.events.end(), [] (const Ev& x) { return x.on; });
    }
    std::printf ("stuck-note fuzz: 20 runs, %lld blocks, %lld notes, nothing left sounding\n", blocks, notes);
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    checkControls();
    checkMidiEffect();
    checkAgainstEngine();
    checkNoteIn();
    checkResetButton();
    checkNoHangingNotes();
    checkState();
    checkFuzz();
    if (failures)
    {
        std::printf ("plugin checks: %d of %d checks FAILED\n", failures, checks);
        return 1;
    }
    std::printf ("plugin checks: %d checks passed\n", checks);
    return 0;
}
