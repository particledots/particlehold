// particleholdCheck: runs the plugin layer without a host. The build workflow runs it on every push and fails if any
// check fails. Adapted from Bryn's check.
//
//   1. The control list is exactly what 0.1.0 shipped (ids, order, ranges, defaults, menu lists): golden file
//      layout-<version>.txt for every version that shipped one.
//   2. Projects saved by every earlier version (golden saved states, every control away from its default) load
//      unchanged; the Trigger button never opens held.
//   3. It is a MIDI effect: no audio buses, MIDI in and out, no latency, no tail, 32 controls, the defaults.
//   4. The MIDI path: everything passes unchanged and in order (notes keep channel, velocity and sample); Signal goes
//      out on channel 13 as CC 75 / 76 at the note's sample, Noise as CC 77 / 78, the Clock as CC 79, note 48 or
//      both; 0 V sent at the start; every source read from the real MIDI (pitch bend, 14-bit CC, aftertouch).
//   5. Automation: every control moved through its range, with and without a held note: never more than one value
//      per output per block, no bursts from the Clock, and changing Send as, the channel or a switch never starts a
//      note or a gate.
//   6. Transport stop, reset / releaseResources / prepareToPlay, All Notes Off, bypass and a long pause in Logic's
//      calls while a note is held (Clock sent as CC and as notes): 0 V and the Clock's end sent at once, the key's
//      later release does nothing, the next note plays.
//   7. Stuck-gate and stuck-note fuzz through the real plugin: random notes, controllers, block sizes (including 0 and
//      1), control changes (all of them), stops, resets and bypass. After every key is released: the clock low, no
//      Clock note or CC left on; after a rest every channel at 0 V.
//   8. The panel: opens at its design size, draws, resizes between 80% and 200% with locked proportions, every
//      control inside the window and moving only its own parameter, the Trigger button samples, the lights and the
//      scope follow the engine. --snapshot <folder> writes pictures of it.
//   9. The look: the title inside its area at every window size (also in the drawn pixels), every text fits.
//  11. The random section (0.3.0): off in every older project and by default; follows Logic's song position; its CC,
//      note and channel; a locked loop saved and reopened; the Tap button; stops; its panel.
//  12. Hold follows, Count legato and Slew down (0.4.0) through the real plugin; no control lies over another.
//  13. The presets (0.5.0): each sets what it should, leaves the track's and song's controls alone, does what its
//      line in the README says, and is never loaded by opening a project.
//  10. Drawing cost: the 30-times-a-second update is lighter than drawing the whole panel.

#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "Parameters.h"
#include "Presets.h"

#include <algorithm>
#include <cstdio>
#include <functional>
#include <map>
#include <random>
#include <thread>
#include <vector>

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

static constexpr int kNumControls = 33;
static const char* const kVersions[] = { "0.1.0", "0.2.0", "0.3.0", "0.4.0", "0.5.0" };   // every version with a golden list and state
static int controlsIn (const juce::String& version) { return version == "0.1.0" || version == "0.2.0" ? 15 : (version == "0.3.0" ? 29 : (version == "0.4.0" ? 32 : 33)); }
static constexpr int kMiddle = particlehold::kMiddle14;

static std::vector<juce::RangedAudioParameter*> allParams (ParticleholdProcessor& proc)
{
    std::vector<juce::RangedAudioParameter*> v;
    for (auto* base : proc.getParameters())
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (base)) v.push_back (p);
    return v;
}
static juce::RangedAudioParameter* P (ParticleholdProcessor& proc, const char* id)
{
    return dynamic_cast<juce::RangedAudioParameter*> (proc.getValueTreeState().getParameter (id));
}
static void setReal (ParticleholdProcessor& proc, const char* id, float v)
{
    auto* p = P (proc, id);
    p->setValueNotifyingHost (p->convertTo0to1 (v));
}

// A play head we can start and stop.
struct FakePlayHead final : juce::AudioPlayHead
{
    bool playing = false, song = false;   // song: also gives the tempo and the song position, as Logic does
    double bpm = 120.0, ppq = 0.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (playing);
        if (song) { info.setBpm (bpm); info.setPpqPosition (ppq); }
        return info;
    }
};

struct Out { int pos; juce::MidiMessage m; };

static std::vector<Out> run (ParticleholdProcessor& proc, juce::MidiBuffer midi, int numSamples, bool bypassed = false)
{
    juce::AudioBuffer<float> audio (0, numSamples);
    if (bypassed) proc.processBlockBypassed (audio, midi);
    else          proc.processBlock (audio, midi);
    std::vector<Out> v;
    for (const auto meta : midi) v.push_back ({ meta.samplePosition, meta.getMessage() });
    return v;
}
static std::vector<Out> runEmpty (ParticleholdProcessor& proc, int blocks, int n = 512)
{
    std::vector<Out> all;
    for (int i = 0; i < blocks; ++i) for (auto& o : run (proc, {}, n)) all.push_back (o);
    return all;
}

static bool isOurCc (const juce::MidiMessage& m)
{
    if (! m.isController()) return false;
    const int n = m.getControllerNumber();
    return (n >= 75 && n <= 79) || n == 92 || n == 94 || n == 95;
}
static bool isRandomMessage (const juce::MidiMessage& m)
{
    if (m.isNoteOnOrOff()) return m.getNoteNumber() == 49;
    return m.isController() && (m.getControllerNumber() == 92 || m.getControllerNumber() == 94 || m.getControllerNumber() == 95);
}
static bool isClockNote (const juce::MidiMessage& m) { return m.isNoteOnOrOff() && m.getNoteNumber() == 48; }

// What a mapper on each channel knows: the latest 14-bit Signal (CC 75 + 76) and Noise (CC 77 + 78).
struct Receiver
{
    int coarse[17][2] {};
    int value[17][2];
    Receiver() { for (auto& c : value) c[0] = c[1] = -1; }
    void take (const juce::MidiMessage& m)
    {
        if (! m.isController()) return;
        const int ch = m.getChannel(), n = m.getControllerNumber();
        if (n == 75) coarse[ch][0] = m.getControllerValue();
        if (n == 76) value[ch][0] = coarse[ch][0] * 128 + m.getControllerValue();
        if (n == 77) coarse[ch][1] = m.getControllerValue();
        if (n == 78) value[ch][1] = coarse[ch][1] * 128 + m.getControllerValue();
    }
    void take (const std::vector<Out>& v) { for (auto& o : v) take (o.m); }
};

// The Clock as a receiver sees it, per channel: CC 79 and note 48. Notes from the player use other note numbers.
struct ClockWatch
{
    int ccVal[17] {};
    bool noteOn[17] {};
    int doubled = 0, strayOff = 0, ccRepeat = 0, starts = 0;
    void take (const juce::MidiMessage& m)
    {
        const int ch = m.getChannel();
        if (m.isController() && m.getControllerNumber() == 79)
        {
            const int v = m.getControllerValue();
            ccRepeat += ccVal[ch] == v ? 1 : 0;
            starts += v == 127 ? 1 : 0;
            ccVal[ch] = v;
        }
        if (isClockNote (m))
        {
            if (m.isNoteOn()) { doubled += noteOn[ch] ? 1 : 0; noteOn[ch] = true; ++starts; }
            else              { strayOff += noteOn[ch] ? 0 : 1; noteOn[ch] = false; }
        }
    }
    void take (const std::vector<Out>& v) { for (auto& o : v) take (o.m); }
    bool anythingOn() const
    {
        for (int ch = 0; ch <= 16; ++ch) if (ccVal[ch] != 0 || noteOn[ch]) return true;
        return false;
    }
};

static void prepare (ParticleholdProcessor& proc, double sr = 48000.0, int block = 512)
{
    proc.setRateAndBufferSizeDetails (sr, block);
    proc.prepareToPlay (sr, block);
}
static juce::MidiBuffer one (const juce::MidiMessage& m, int pos = 0) { juce::MidiBuffer b; b.addEvent (m, pos); return b; }
static unsigned edges (const ParticleholdProcessor& p) { return p.getDisplay().edges.load(); }

// ------------------------------------------------------------------------------------------------ 1. control list

static juce::StringArray dumpLayout (ParticleholdProcessor& proc)
{
    juce::StringArray lines;
    int i = 0;
    for (auto* p : allParams (proc))
    {
        const auto& r = p->getNormalisableRange();
        juce::String line;
        line << i++ << " " << p->paramID << " v" << p->getVersionHint() << " | " << p->getName (100)
             << " | range " << juce::String (r.start, 3) << ".." << juce::String (r.end, 3) << " step " << juce::String (r.interval, 3)
             << " | default " << juce::String (p->convertFrom0to1 (p->getDefaultValue()), 3)
             << " | centre " << juce::String (p->convertFrom0to1 (0.5f), 3);
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (p)) line << " | choices " << c->choices.joinIntoString (";");
        if (dynamic_cast<juce::AudioParameterBool*> (p) != nullptr) line << " | switch";
        lines.add (line);
    }
    return lines;
}

// The normalised value every control gets in a golden project: away from its default. Each version its own pattern.
static float goldenValue (juce::RangedAudioParameter* p, int i, const juce::String& version)
{
    const int n = juce::jmax (2, p->getNumSteps() < 1000 ? p->getNumSteps() : 10);
    int k = version == "0.1.0" ? (i * 7 + 3) % n : (i * 5 + 2) % n;
    float v = (float) k / (float) (n - 1);
    if (std::abs (v - p->getDefaultValue()) < 1.0e-3f) v = (float) ((k + 1) % n) / (float) (n - 1);
    return p->convertTo0to1 (p->convertFrom0to1 (v));
}

static void testControlList (const juce::File& goldenDir, bool writeGolden)
{
    ParticleholdProcessor proc;
    const auto now = dumpLayout (proc);
    if (writeGolden)
    {   // writes the golden files of THIS version only, and never overwrites a version that already shipped
        const juce::String version (JucePlugin_VersionString);
        const juce::File golden = goldenDir.getChildFile ("layout-" + version + ".txt");
        const juce::File state  = goldenDir.getChildFile ("state-" + version + ".xml");
        if (golden.existsAsFile() || state.existsAsFile()) { std::printf ("golden files for %s already exist: not touched\n", version.toRawUTF8()); return; }
        golden.replaceWithText (now.joinIntoString ("\n") + "\n");
        auto params = allParams (proc);
        // The Preset control first: it moves the others, which then get their own values.
        for (int i = 0; i < (int) params.size(); ++i) if (params[(size_t) i]->paramID == PhParams::preset) params[(size_t) i]->setValueNotifyingHost (goldenValue (params[(size_t) i], i, version));
        for (int i = 0; i < (int) params.size(); ++i) if (params[(size_t) i]->paramID != PhParams::preset) params[(size_t) i]->setValueNotifyingHost (goldenValue (params[(size_t) i], i, version));
        juce::MemoryBlock mb;
        proc.getStateInformation (mb);
        auto xml = juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
        state.replaceWithText (xml->toString());
        std::printf ("wrote %s (%d controls) and %s\n", golden.getFullPathName().toRawUTF8(), now.size(), state.getFullPathName().toRawUTF8());
        return;
    }
    for (const char* version : kVersions)
    {
        juce::StringArray old;
        old.addLines (goldenDir.getChildFile (juce::String ("layout-") + version + ".txt").loadFileAsString());
        old.removeEmptyStrings();
        CHECK (old.size() == controlsIn (version), "reference list %s has %d controls", version, old.size());
        CHECK (now.size() >= old.size(), "control count %d is smaller than %s's %d", now.size(), version, old.size());
        int same = 0;
        for (int i = 0; i < old.size() && i < now.size(); ++i)
        {
            if (old[i] == now[i]) ++same;
            else std::printf ("control %d differs from %s:\n   shipped: %s\n   now:     %s\n", i, version, old[i].toRawUTF8(), now[i].toRawUTF8());
        }
        CHECK (same == old.size(), "%d of %d controls identical to %s", same, old.size(), version);
        std::printf ("control list: %d controls, first %d identical to %s\n", now.size(), same, version);
    }
    for (int i = 15; i < now.size(); ++i)
        CHECK (now[i].contains (i < 29 ? " v2 " : (i < 32 ? " v3 " : " v4 ")), "control added in 0.3.0 must be version 2, in 0.4.0 version 3, in 0.5.0 version 4: %s", now[i].toRawUTF8());
}

// ------------------------------------------------------------------------------------------------ 2. old projects

static void testOldProjects (const juce::File& goldenDir)
{
    for (const char* version : kVersions)
    {
        const auto xml = juce::parseXML (goldenDir.getChildFile (juce::String ("state-") + version + ".xml"));
        CHECK (xml != nullptr, "golden state %s readable", version);
        if (xml == nullptr) continue;
        CHECK (xml->getStringAttribute ("pluginVersion") == version, "golden state is from %s", version);
        juce::MemoryBlock mb;
        juce::AudioProcessor::copyXmlToBinary (*xml, mb);
        ParticleholdProcessor proc;
        proc.setStateInformation (mb.getData(), (int) mb.getSize());
        auto params = allParams (proc);
        const int kThen = controlsIn (version);
        int same = 0;
        for (int i = 0; i < kThen; ++i)
        {
            auto* p = params[(size_t) i];
            const float want = p->paramID == PhParams::trigger ? 0.0f : goldenValue (p, i, version);
            if (std::abs (p->getValue() - want) < 1.0e-4f) ++same;
            else std::printf ("  %s: %f, saved %f\n", p->paramID.toRawUTF8(), p->getValue(), want);
        }
        CHECK (same == kThen, "project saved by %s: %d of %d controls restored (the Trigger button released)", version, same, kThen);
        int atDefault = 0;
        for (int i = kThen; i < kNumControls; ++i) atDefault += juce::approximatelyEqual (params[(size_t) i]->getValue(), params[(size_t) i]->getDefaultValue()) ? 1 : 0;
        CHECK (atDefault == kNumControls - kThen, "project saved by %s: the newer controls at their defaults (the new outputs off)", version);
        CHECK (P (proc, PhParams::trigger)->getValue() < 0.5f, "a project never opens with the Trigger button held");
        juce::MemoryBlock again;
        proc.getStateInformation (again);
        ParticleholdProcessor proc2;
        proc2.setStateInformation (again.getData(), (int) again.getSize());
        auto p2 = allParams (proc2);
        int same2 = 0;
        for (int i = 0; i < kNumControls; ++i) same2 += std::abs (p2[(size_t) i]->getValue() - params[(size_t) i]->getValue()) < 1.0e-6f ? 1 : 0;
        CHECK (same2 == kNumControls, "save and reopen: %d of %d", same2, kNumControls);
        // Playing after loading it: the note samples, and the clock ends low.
        prepare (proc);
        if (kThen == 15)
        {   // Logic playing, notes and the clock running: the random section sends nothing
            FakePlayHead ph; ph.playing = ph.song = true;
            proc.setPlayHead (&ph);
            int ours = 0;
            for (int k = 0; k < 600; ++k)
            {
                for (auto& o : run (proc, one (k % 20 < 10 ? juce::MidiMessage::noteOn (1, 60, (juce::uint8) 90) : juce::MidiMessage::noteOff (1, 60)), 512)) ours += isRandomMessage (o.m) ? 1 : 0;
                ph.ppq += 512.0 * ph.bpm / 60.0 / 48000.0;
            }
            CHECK (ours == 0, "%s project playing for 6 s: nothing from the random section (%d)", version, ours);
            proc.setPlayHead (nullptr);
            proc.reset();
        }
        runEmpty (proc, 2);
        setReal (proc, PhParams::clock, (float) particlehold::clockNotes);
        setReal (proc, PhParams::holdFollows, (float) particlehold::followClock);
        const unsigned before = edges (proc);
        run (proc, one (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100)), 512);
        runEmpty (proc, 20);
        run (proc, one (juce::MidiMessage::noteOff (1, 60)), 512);
        runEmpty (proc, 20);
        CHECK (edges (proc) == before + 1 && ! proc.getDisplay().gate.load() && ! proc.getDisplay().pulseOn.load(), "%s project: a note samples, and the clock ends low", version);
        std::printf ("old projects: %s restored (%d controls)\n", version, same);
    }
    ParticleholdProcessor proc;
    const char junk[] = "not a saved state";
    proc.setStateInformation (junk, (int) sizeof (junk));
    for (auto* p : allParams (proc)) CHECK (juce::approximatelyEqual (p->getValue(), p->getDefaultValue()), "junk state ignored (%s)", p->paramID.toRawUTF8());
    ParticleholdProcessor held;
    setReal (held, PhParams::trigger, 1.0f);
    juce::MemoryBlock mb;
    held.getStateInformation (mb);
    ParticleholdProcessor reopened;
    reopened.setStateInformation (mb.getData(), (int) mb.getSize());
    CHECK (P (reopened, PhParams::trigger)->getValue() < 0.5f, "Trigger button saved held reopens released");
}

// ------------------------------------------------------------------------------------------------ 3. flags

static void testFlags()
{
    ParticleholdProcessor proc;
    CHECK (proc.isMidiEffect() && proc.acceptsMidi() && proc.producesMidi(), "MIDI effect, MIDI in and out");
    CHECK (proc.getBusCount (true) == 0 && proc.getBusCount (false) == 0, "no audio buses (%d in, %d out)", proc.getBusCount (true), proc.getBusCount (false));
    CHECK (proc.getLatencySamples() == 0 && proc.getTailLengthSeconds() <= 0.0, "no latency, no tail");
    CHECK (proc.getName() == "Tyche RVG", "name");
    CHECK ((int) allParams (proc).size() == kNumControls, "%d controls", (int) allParams (proc).size());
    auto* slew = P (proc, PhParams::slew);
    CHECK (juce::exactlyEqual (slew->convertFrom0to1 (0.0f), 0.0f) && slew->getCurrentValueAsText() == "Off", "Slew: far left is Off, the default");
    CHECK (std::abs (slew->convertFrom0to1 (0.001f) - 5.04f) < 0.05f && std::abs (slew->convertFrom0to1 (1.0f) - 10000.0f) < 0.5f, "Slew: 5 ms just right of Off, 10 s at the right");
    CHECK (std::abs (slew->convertFrom0to1 (0.5f) - 223.6f) < 0.5f, "Slew: centre 224 ms");
    CHECK (std::abs (slew->getValueForText ("1.2 s") - slew->convertTo0to1 (1200.0f)) < 1e-4f && juce::exactlyEqual (slew->getValueForText ("off"), 0.0f), "typing 1.2 s, and Off");
    auto txt = [&] (const char* id) { return P (proc, id)->getCurrentValueAsText(); };
    CHECK (P (proc, PhParams::randomOn)->getValue() < 0.5f && P (proc, PhParams::randomClockOn)->getValue() < 0.5f, "defaults: Random and Random clock off");
    CHECK (txt (PhParams::holdFollows) == "This clock" && P (proc, PhParams::countLegato)->getValue() < 0.5f && txt (PhParams::slewDown) == "Same", "defaults of the 0.4.0 controls");
    auto* down = P (proc, PhParams::slewDown);
    CHECK (down->convertFrom0to1 (0.0f) < -0.5f && juce::exactlyEqual (down->convertFrom0to1 (0.03f), 0.0f) && std::abs (down->convertFrom0to1 (0.05f) - 5.0f) < 0.01f && std::abs (down->convertFrom0to1 (1.0f) - 10000.0f) < 0.5f
           && std::abs (down->getValueForText ("1.2 s") - down->convertTo0to1 (1200.0f)) < 1e-4f && juce::exactlyEqual (down->getValueForText ("same"), 0.0f), "Slew down: Same, Off, 5 ms to 10 s");
    CHECK (txt (PhParams::algorithm) == "Classic stepped" && txt (PhParams::sliderMoves) == "Algorithm" && txt (PhParams::randomTempoFrom) == "Logic" && txt (PhParams::randomBeat) == "1/4"
           && txt (PhParams::randomTempo) == "120 BPM" && txt (PhParams::randomCv) == "0.0 V" && txt (PhParams::randomCvFrom) == "Knob only" && txt (PhParams::randomLevel) == "100%",
           "defaults of the random section (%s, %s)", txt (PhParams::randomTempo).toRawUTF8(), txt (PhParams::randomCv).toRawUTF8());
    CHECK (txt (PhParams::mode) == "Sample and hold" && txt (PhParams::clock) == "Notes" && txt (PhParams::source) == "Noise"
           && txt (PhParams::range) == "Low" && txt (PhParams::sendAs) == "CC" && txt (PhParams::level) == "100%" && txt (PhParams::rate) == "50%",
           "defaults: Sample and hold, Notes, Noise, Low, Send as CC, Level 100%%, Rate 50%%");
    CHECK (juce::roundToInt (P (proc, PhParams::outChannel)->convertFrom0to1 (P (proc, PhParams::outChannel)->getValue())) == 13, "default MIDI out channel 13");
    CHECK (P (proc, PhParams::signalOn)->getValue() > 0.5f && P (proc, PhParams::noiseOn)->getValue() < 0.5f && P (proc, PhParams::clockOn)->getValue() > 0.5f
           && P (proc, PhParams::rectify)->getValue() < 0.5f, "defaults: Signal and Clock on, Noise off, rectifier off");
    CHECK (juce::roundToInt (P (proc, PhParams::sourceCc)->convertFrom0to1 (P (proc, PhParams::sourceCc)->getValue())) == 1, "default Source CC 1 (mod wheel)");
    const auto s = PhParams::read (proc.getValueTreeState());
    CHECK (std::abs (s.rateHz - 0.4472) < 1e-3, "Rate 50%%, Low: 0.45 Hz");
    setReal (proc, PhParams::range, 1.0f);
    CHECK (std::abs (PhParams::read (proc.getValueTreeState()).rateHz - 4.472) < 1e-2, "Rate 50%%, High: 4.5 Hz");
}

// ------------------------------------------------------------------------------------------------ 4. MIDI path

static void testMidiPath()
{
    ParticleholdProcessor proc;
    prepare (proc);
    auto first = run (proc, {}, 512);
    Receiver rx;
    rx.take (first);
    CHECK (first.size() == 2 && rx.value[13][0] == kMiddle, "first block: 0 V (the middle) sent once on channel 13 (%d messages)", (int) first.size());
    CHECK (run (proc, {}, 512).empty(), "nothing more while nothing happens");

    juce::MidiBuffer in;
    in.addEvent (juce::MidiMessage::controllerEvent (3, 1, 64), 10);
    in.addEvent (juce::MidiMessage::pitchWheel (3, 9000), 20);
    in.addEvent (juce::MidiMessage::channelPressureChange (3, 50), 30);
    in.addEvent (juce::MidiMessage::programChange (3, 7), 40);
    in.addEvent (juce::MidiMessage::aftertouchChange (3, 60, 33), 50);
    const juce::uint8 sysex[] = { 0x7d, 0x01, 0x02 };
    in.addEvent (juce::MidiMessage::createSysExMessage (sysex, 3), 60);
    in.addEvent (juce::MidiMessage::noteOn (3, 60, (juce::uint8) 90), 100);
    in.addEvent (juce::MidiMessage::controllerEvent (3, 64, 127), 100);
    auto out = run (proc, in, 512);
    std::vector<Out> theirs, ours;
    for (auto& o : out) (isOurCc (o.m) && o.m.getChannel() == 13 ? ours : theirs).push_back (o);
    CHECK (theirs.size() == 8, "all 8 incoming messages passed on (%d)", (int) theirs.size());
    if (theirs.size() == 8)
    {
        CHECK (theirs[0].pos == 10 && theirs[0].m.isController() && theirs[0].m.getControllerValue() == 64, "CC 1 unchanged");
        CHECK (theirs[1].pos == 20 && theirs[1].m.getPitchWheelValue() == 9000, "pitch bend unchanged");
        CHECK (theirs[2].pos == 30 && theirs[2].m.getChannelPressureValue() == 50, "channel pressure unchanged");
        CHECK (theirs[3].pos == 40 && theirs[3].m.getProgramChangeNumber() == 7, "program change unchanged");
        CHECK (theirs[4].pos == 50 && theirs[4].m.isAftertouch(), "poly aftertouch unchanged");
        CHECK (theirs[5].pos == 60 && theirs[5].m.isSysEx() && theirs[5].m.getSysExDataSize() == 3, "sysex unchanged");
        CHECK (theirs[6].pos == 100 && theirs[6].m.isNoteOn() && theirs[6].m.getNoteNumber() == 60 && theirs[6].m.getChannel() == 3
               && theirs[6].m.getVelocity() == 90, "note: same note, channel 3, velocity 90, sample 100");
        CHECK (theirs[7].pos == 100 && theirs[7].m.isSustainPedalOn(), "pedal after the note, same sample, in order");
    }
    bool sigAt = false, clockAt = false;
    for (auto& o : ours)
    {
        if (o.m.getControllerNumber() == 76 && o.pos == 100) sigAt = true;
        if (o.m.getControllerNumber() == 79 && o.m.getControllerValue() == 127 && o.pos == 100) clockAt = true;
    }
    CHECK (sigAt && clockAt, "the note's sample (100): a new Signal value (CC 75 / 76) and the Clock (CC 79) on");
    for (auto& o : ours) CHECK (o.m.getChannel() == 13, "particlehold's CC on channel 13");
    rx.take (out);
    CHECK (rx.value[13][0] >= 0 && std::abs (rx.value[13][0] - juce::roundToInt (proc.getDisplay().output.load() * 16383.0f)) <= 1, "the receiver has the held value the panel shows");
    // Release: velocity 0 counts as a note-off, and passes on unchanged; the Clock ends.
    ClockWatch w; w.take (out);
    auto rel = run (proc, one (juce::MidiMessage (0x92, 60, 0), 5), 512);
    w.take (rel);
    bool passed = false;
    for (auto& o : rel) if (o.m.isNoteOff() && o.m.getChannel() == 3 && o.pos == 5) passed = true;
    w.take (runEmpty (proc, 4));
    CHECK (passed && ! proc.getDisplay().gate.load() && ! w.anythingOn(), "velocity-0 note-on passed on, released the clock; the Clock ended");
    // 0- and 1-sample blocks.
    run (proc, one (juce::MidiMessage::noteOn (1, 62, (juce::uint8) 100)), 0);
    out = run (proc, one (juce::MidiMessage::noteOff (1, 62)), 1);
    CHECK (out.size() >= 1 && out[0].pos == 0, "0- and 1-sample blocks");
    runEmpty (proc, 10);
    CHECK (! proc.getDisplay().gate.load(), "and the note in the 0-sample block was released");
    // Another channel set: everything goes there.
    setReal (proc, PhParams::outChannel, 7);
    Receiver rx2;
    auto o2 = run (proc, one (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100)), 512);
    rx2.take (o2);
    bool only7 = true;
    for (auto& o : o2) if (isOurCc (o.m)) only7 = only7 && (o.m.getChannel() == 7 || (o.m.getChannel() == 13 && o.pos == 0));
    CHECK (only7 && rx2.value[7][0] >= 0 && rx2.value[13][0] == kMiddle, "MIDI out channel 7: 0 V left on channel 13, then everything on channel 7");
    run (proc, one (juce::MidiMessage::noteOff (1, 60)), 512);
    runEmpty (proc, 10);

    // Send as Note and Both.
    for (int mode : { 1, 2 })
    {
        ParticleholdProcessor p2;
        prepare (p2);
        runEmpty (p2, 2);
        setReal (p2, PhParams::sendAs, (float) mode);
        ClockWatch cw;
        int ccs = 0;
        auto o = run (p2, one (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 90), 100), 512);
        cw.take (o);
        bool noteAt = false, playedPassed = false;
        for (auto& x : o)
        {
            if (x.m.isNoteOn() && x.m.getNoteNumber() == 48 && x.m.getVelocity() == 100 && x.pos == 100 && x.m.getChannel() == 13) noteAt = true;
            if (x.m.isNoteOn() && x.m.getNoteNumber() == 60 && x.m.getVelocity() == 90 && x.m.getChannel() == 1 && x.pos == 100) playedPassed = true;
            ccs += x.m.isController() && x.m.getControllerNumber() == 79 ? 1 : 0;
        }
        for (int i = 0; i < 20; ++i) for (auto& x : run (p2, {}, 512)) { cw.take (x.m); ccs += x.m.isController() && x.m.getControllerNumber() == 79 ? 1 : 0; }
        cw.take (run (p2, one (juce::MidiMessage::noteOff (1, 60)), 512));
        cw.take (runEmpty (p2, 4));
        CHECK (noteAt && playedPassed, "Send as %s: Clock note C2 (48) at the note's sample, velocity 100, channel 13; the played note passes unchanged", mode == 1 ? "Note" : "Both");
        CHECK ((mode == 1) == (ccs == 0), "Send as %s: %s", mode == 1 ? "Note" : "Both", mode == 1 ? "no Clock CC" : "Clock CC too");
        CHECK (! cw.anythingOn() && cw.doubled == 0 && cw.strayOff == 0, "Send as %s: the Clock note released, not doubled", mode == 1 ? "Note" : "Both");
    }
    // The internal clock runs without notes: Rate 100%, High = 40 Hz for 1 s.
    {
        ParticleholdProcessor p2;
        prepare (p2);
        setReal (p2, PhParams::clock, (float) particlehold::clockInternal);
        setReal (p2, PhParams::range, 1.0f);
        setReal (p2, PhParams::rate, 100.0f);
        int clockOn = 0;
        for (int i = 0; i < 94; ++i) for (auto& x : run (p2, {}, 512)) clockOn += x.m.isController() && x.m.getControllerNumber() == 79 && x.m.getControllerValue() == 127 ? 1 : 0;
        CHECK (std::abs ((int) edges (p2) - 40) <= 1 && clockOn == (int) edges (p2), "Internal, Rate 100%%, High: 40 samples and 40 Clock pulses in 1 s (%u, %d)", edges (p2), clockOn);
    }
    // Every source, read from the real MIDI.
    struct S { int source, cc; std::function<void (juce::MidiBuffer&)> send; int want; const char* name; };
    const std::vector<S> sources {
        { particlehold::sourcePitchBend, 1, [] (juce::MidiBuffer& b) { b.addEvent (juce::MidiMessage::pitchWheel (2, 12345), 10); }, 12345, "pitch bend 12345 comes out as 12345" },
        { particlehold::sourceCc, 20, [] (juce::MidiBuffer& b) { b.addEvent (juce::MidiMessage::controllerEvent (16, 20, 40), 10); b.addEvent (juce::MidiMessage::controllerEvent (16, 52, 99), 10); }, 40 * 128 + 99, "CC 20 + 52 (Ogdoad LFO 1) at full 14-bit" },
        { particlehold::sourceCc, 1, [] (juce::MidiBuffer& b) { b.addEvent (juce::MidiMessage::controllerEvent (1, 1, 127), 10); }, 16383, "the mod wheel at 127 is the very top" },
        { particlehold::sourceAftertouch, 1, [] (juce::MidiBuffer& b) { b.addEvent (juce::MidiMessage::channelPressureChange (1, 90), 10); }, 90 * 129, "channel pressure 90" },
        { particlehold::sourceAftertouch, 1, [] (juce::MidiBuffer& b) { b.addEvent (juce::MidiMessage::aftertouchChange (1, 60, 30), 10); }, 30 * 129, "polyphonic aftertouch 30" },
        { particlehold::sourceVelocity, 1, [] (juce::MidiBuffer&) {}, 77 * 129, "the note's own velocity 77" },
    };
    for (auto& s : sources)
    {
        ParticleholdProcessor p2;
        prepare (p2);
        runEmpty (p2, 1);
        setReal (p2, PhParams::source, (float) s.source);
        setReal (p2, PhParams::sourceCc, (float) s.cc);
        juce::MidiBuffer b;
        s.send (b);
        b.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 77), 100);
        Receiver r;
        r.take (run (p2, b, 512));
        CHECK (r.value[13][0] == s.want, "source: %s (got %d)", s.name, r.value[13][0]);
    }
}

// ------------------------------------------------------------------------------------------------ 5. automation

static void testAutomation()
{
    ParticleholdProcessor proc;
    prepare (proc);
    runEmpty (proc, 2);
    auto params = allParams (proc);
    int notes = 0, nonRest = 0;
    // No notes held, clock on Notes: moving any control (but the Trigger button and Clock, which can sample, and
    // the Noise switch, which starts the noise) sends at most 0 V (after a channel change or switching an output back
    // on), never anything else.
    for (auto* p : params)
    {
        if (p->paramID == PhParams::trigger || p->paramID == PhParams::clock || p->paramID == PhParams::noiseOn) continue;
        if (p->paramID == PhParams::preset) continue;                 // it moves those too: testPresets
        for (int i = 0; i <= 20; ++i)
        {
            p->setValueNotifyingHost ((float) i / 20.0f);
            for (auto& o : run (proc, {}, 256))
            {
                notes += o.m.isNoteOnOrOff() ? 1 : 0;
                if (o.m.isController() && o.m.getControllerNumber() == 79 && o.m.getControllerValue() != 0) ++nonRest;
                if (o.m.isController() && (o.m.getControllerNumber() == 75 || o.m.getControllerNumber() == 77) && o.m.getControllerValue() != 64 && o.m.getControllerValue() != 0) ++nonRest;
            }
        }
        p->setValueNotifyingHost (p->getDefaultValue());
        runEmpty (proc, 2);
    }
    CHECK (notes == 0 && nonRest == 0, "moving controls with no note held: only 0 V (%d notes, %d others)", notes, nonRest);
    CHECK (edges (proc) == 0, "and no sample moment (%u)", edges (proc));

    // A note held: automate everything hard. Never more than one value per output per block; the Clock never more
    // than two on and two off per block, never a doubled note.
    ClockWatch watch;
    run (proc, one (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100)), 512);
    std::mt19937 rng (42);
    int bad = 0, burst = 0;
    for (int k = 0; k < 3000; ++k)
    {
        auto* p = params[rng() % params.size()];
        if (p->paramID == PhParams::trigger) continue;
        p->setValueNotifyingHost ((float) (rng() % 1001) / 1000.0f);
        const auto out = run (proc, {}, 64 + (int) (rng() % 512));
        watch.take (out);
        std::map<std::pair<int, int>, int> perFine;
        int perClock = 0;
        for (auto& o : out)
        {
            if (o.m.isController() && (o.m.getControllerNumber() == 76 || o.m.getControllerNumber() == 78 || o.m.getControllerNumber() == 95)) ++perFine[{ o.m.getChannel(), o.m.getControllerNumber() }];
            if ((o.m.isController() && o.m.getControllerNumber() == 79) || isClockNote (o.m)) ++perClock;
            notes += o.m.isNoteOnOrOff() && ! isClockNote (o.m) && ! isRandomMessage (o.m) ? 1 : 0;
        }
        for (auto& [key, count] : perFine) bad += count > 1 ? 1 : 0;
        burst += perClock > 4 ? 1 : 0;
    }
    CHECK (notes == 0, "automation while held sends no other notes (%d)", notes);
    CHECK (bad == 0, "automation while held: never more than one value per output per block (%d blocks over)", bad);
    CHECK (burst == 0 && watch.doubled == 0 && watch.strayOff == 0, "automation while held: no Clock bursts (%d), no doubled or stray Clock notes (%d, %d)", burst, watch.doubled, watch.strayOff);
    for (auto* p : params) p->setValueNotifyingHost (p->getDefaultValue());
    watch.take (run (proc, one (juce::MidiMessage::noteOff (1, 60)), 512));
    for (int i = 0; i < 10; ++i) watch.take (run (proc, {}, 512));
    CHECK (! proc.getDisplay().gate.load() && ! watch.anythingOn(), "after automation and release: the clock low, no Clock left on, on any channel");

    // A key held, the Clock sent as both: Send as, the channel and the switches changed over and over. These only ever
    // end the Clock gate; none of them starts one.
    {
        ParticleholdProcessor p2;
        prepare (p2);
        setReal (p2, PhParams::sendAs, 2.0f);
        ClockWatch w;
        w.take (run (p2, one (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100)), 512));
        for (int i = 0; i < 4; ++i) w.take (run (p2, {}, 512));
        const int startsBefore = w.starts;
        CHECK (w.noteOn[13] && w.ccVal[13] == 127 && startsBefore == 2, "held: the Clock on as a note and as CC");
        std::mt19937 r2 (7);
        const char* changeable[] = { PhParams::sendAs, PhParams::outChannel, PhParams::clockOn, PhParams::signalOn, PhParams::noiseOn, PhParams::mode };
        for (int k = 0; k < 600; ++k)
        {
            P (p2, changeable[r2() % 6])->setValueNotifyingHost ((float) (r2() % 1001) / 1000.0f);
            w.take (run (p2, {}, 32 + (int) (r2() % 600)));
        }
        CHECK (p2.getDisplay().gate.load() && edges (p2) == 1, "still held, still one sample moment (%u)", edges (p2));
        CHECK (w.starts == startsBefore && w.doubled == 0 && w.strayOff == 0, "changing Send as, channel, switches and mode while held never starts the Clock (%d new)", w.starts - startsBefore);
        for (auto* p : allParams (p2)) p->setValueNotifyingHost (p->getDefaultValue());
        w.take (run (p2, one (juce::MidiMessage::noteOff (1, 60)), 512));
        for (int i = 0; i < 10; ++i) w.take (run (p2, {}, 512));
        CHECK (! w.anythingOn(), "released: nothing left on");
    }
}

// ------------------------------------------------------------------------------------------------ 6. stops

static void testStops()
{
    struct Case { const char* name; std::function<void (ParticleholdProcessor&, FakePlayHead&, double&)> stop; bool bypass; };
    const std::vector<Case> cases {
        { "transport stop", [] (ParticleholdProcessor&, FakePlayHead& ph, double&) { ph.playing = false; }, false },
        { "reset", [] (ParticleholdProcessor& p, FakePlayHead&, double&) { p.reset(); }, false },
        { "releaseResources", [] (ParticleholdProcessor& p, FakePlayHead&, double&) { p.releaseResources(); }, false },
        { "prepareToPlay", [] (ParticleholdProcessor& p, FakePlayHead&, double&) { p.prepareToPlay (44100.0, 256); }, false },
        { "All Notes Off", [] (ParticleholdProcessor&, FakePlayHead&, double&) {}, false },
        { "bypass", [] (ParticleholdProcessor&, FakePlayHead&, double&) {}, true },
        { "a 2 s pause in Logic's calls", [] (ParticleholdProcessor&, FakePlayHead&, double& t) { t += 2000.0; }, false },
    };
    for (int mode : { 0, 2 })   // the Clock sent as CC, then as CC and notes
    for (const auto& c : cases)
    {
        ParticleholdProcessor proc;
        FakePlayHead ph;
        ph.playing = true;
        proc.setPlayHead (&ph);
        double t = 0.0;
        proc.clock = [&t] { return t; };
        prepare (proc);
        setReal (proc, PhParams::sendAs, (float) mode);
        setReal (proc, PhParams::mode, (float) particlehold::modeHoldTrack);   // tracking the noise while held
        Receiver rx;
        ClockWatch w;
        auto step = [&] (juce::MidiBuffer m, bool bypassed = false) { t += 10.0; auto o = run (proc, m, 512, bypassed); rx.take (o); w.take (o); return o; };
        step ({});
        step (one (juce::MidiMessage::noteOn (2, 64, (juce::uint8) 100)));
        for (int i = 0; i < 10; ++i) step ({});
        CHECK (proc.getDisplay().tracking.load() && rx.value[13][0] != kMiddle, "%s: tracking before", c.name);
        CHECK (w.ccVal[13] == 127 && w.noteOn[13] == (mode == 2), "%s: the Clock on before (%s)", c.name, mode == 2 ? "CC and note" : "CC");
        c.stop (proc, ph, t);
        if (juce::String (c.name) == "All Notes Off")
        {
            step (one (juce::MidiMessage::allNotesOff (2)));
            CHECK (! proc.getDisplay().tracking.load() && ! proc.getDisplay().gate.load(), "All Notes Off: the clock falls, the value is held");
            for (int i = 0; i < 10; ++i) step ({});
            CHECK (! w.anythingOn(), "All Notes Off: the Clock ended");
        }
        else
        {
            const auto o = step ({}, c.bypass);
            bool restFirst = false;
            for (auto& m : o) if (m.pos == 0 && m.m.isController() && m.m.getControllerNumber() == 76 && m.m.getControllerValue() == 0) restFirst = true;
            CHECK (! proc.getDisplay().gate.load() && ! proc.getDisplay().tracking.load(), "%s: at rest at once", c.name);
            CHECK (restFirst && rx.value[13][0] == kMiddle, "%s: 0 V sent at the first sample", c.name);
            int ends = 0;
            for (auto& m : o)
                if (m.pos == 0 && ((m.m.isController() && m.m.getControllerNumber() == 79 && m.m.getControllerValue() == 0) || (m.m.isNoteOff() && m.m.getNoteNumber() == 48)))
                    ++ends;
            CHECK (ends == (mode == 2 ? 2 : 1) && ! w.anythingOn(), "%s: the Clock ended at the first sample (%s)", c.name, mode == 2 ? "CC 0 and note-off" : "CC 0");
            if (c.bypass)
            {
                int ours = 0;
                for (int i = 0; i < 20; ++i) for (auto& m : step (one (juce::MidiMessage::noteOn (1, 70, (juce::uint8) 100)), true)) ours += isOurCc (m.m) || isClockNote (m.m) ? 1 : 0;
                CHECK (ours == 0, "bypassed: notes pass, nothing is sent (%d)", ours);
                step (one (juce::MidiMessage::noteOff (1, 70)), true);
            }
            // The key's later release passes on and changes nothing; nothing more is sent.
            ph.playing = false;
            const auto o2 = step (one (juce::MidiMessage::noteOff (2, 64)));
            int ours = 0; bool offPassed = false;
            for (auto& m : o2) { ours += isOurCc (m.m) ? 1 : 0; offPassed = offPassed || (m.m.isNoteOff() && m.m.getNoteNumber() == 64); }
            for (int i = 0; i < 20; ++i) for (auto& m : step ({})) ours += isOurCc (m.m) ? 1 : 0;
            CHECK (offPassed && ours == 0, "%s: the key's release passes on, nothing else happens (%d)", c.name, ours);
        }
        // And the next note plays normally.
        const unsigned before = edges (proc);
        step (one (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100)));
        CHECK (edges (proc) == before + 1 && proc.getDisplay().tracking.load(), "%s: the next note plays", c.name);
        step (one (juce::MidiMessage::noteOff (1, 60)));
        for (int i = 0; i < 10; ++i) step ({});
        CHECK (! proc.getDisplay().gate.load() && ! w.anythingOn() && w.doubled == 0 && w.strayOff == 0, "%s: and nothing left on (%s)", c.name, mode == 2 ? "Both" : "CC");
        proc.setPlayHead (nullptr);
    }
    // The internal clock: a transport stop sends 0 V, the next tick comes half a tick later.
    {
        ParticleholdProcessor proc;
        FakePlayHead ph;
        ph.playing = true;
        proc.setPlayHead (&ph);
        prepare (proc);
        setReal (proc, PhParams::clock, (float) particlehold::clockInternal);
        setReal (proc, PhParams::range, 1.0f);
        setReal (proc, PhParams::rate, 50.0f);   // 4.47 Hz
        runEmpty (proc, 40);
        ph.playing = false;
        const auto o = run (proc, {}, 512);
        bool zeroFirst = false;
        for (auto& m : o) if (m.m.isController() && m.m.getControllerNumber() == 76 && m.pos == 0 && m.m.getControllerValue() == 0) zeroFirst = true;
        const unsigned at = edges (proc);
        runEmpty (proc, 9);    // 0.096 s: before half a tick (0.112 s)
        const unsigned mid = edges (proc);
        runEmpty (proc, 3);
        CHECK (zeroFirst && mid == at && edges (proc) == at + 1, "internal clock, transport stop: 0 V sent, the next tick half a tick later");
        proc.setPlayHead (nullptr);
    }
}

// ------------------------------------------------------------------------------------------------ 7. fuzz

static void fuzz (unsigned seed, bool withBypass)
{
    ParticleholdProcessor proc;
    FakePlayHead ph;
    proc.setPlayHead (&ph);
    double t = 0.0;
    proc.clock = [&t] { return t; };
    prepare (proc);
    std::mt19937 rng (seed);
    auto params = allParams (proc);
    Receiver rx;
    ClockWatch w;
    bool down[17][128] {};
    long long events = 0;
    for (int block = 0; block < 18000; ++block)
    {
        t += rng() % 400 == 0 ? 1500.0 : 10.0;
        const int n = rng() % 40 == 0 ? (int) (rng() % 2) : 1 + (int) (rng() % 1024);
        juce::MidiBuffer in;
        const int count = (int) (rng() % 6);
        for (int k = 0; k < count; ++k)
        {
            const int at = n > 0 ? (int) (rng() % (unsigned) n) : 0, ch = 1 + (int) (rng() % 3), note = 58 + (int) (rng() % 6);
            const unsigned kind = rng() % 26;
            if (kind == 0)      { in.addEvent (juce::MidiMessage::allNotesOff (ch), at); for (auto& d : down[ch]) d = false; }
            else if (kind < 3)  in.addEvent (juce::MidiMessage::controllerEvent (ch, (int) (rng() % 64), (int) (rng() % 128)), at);
            else if (kind < 4)  in.addEvent (juce::MidiMessage::pitchWheel (ch, (int) (rng() % 16384)), at);
            else if (kind < 13) { in.addEvent (juce::MidiMessage::noteOn (ch, note, (juce::uint8) (1 + rng() % 127)), at); down[ch][note] = true; }
            else if (kind < 15) { in.addEvent (juce::MidiMessage (0x90 + ch - 1, note, 0), at); down[ch][note] = false; }
            else                { in.addEvent (juce::MidiMessage::noteOff (ch, note), at); down[ch][note] = false; }
            ++events;
        }
        if (rng() % 30 == 0)
        {
            auto* p = params[rng() % params.size()];
            p->setValueNotifyingHost ((float) (rng() % 1001) / 1000.0f);
        }
        if (rng() % 200 == 0) ph.playing = ! ph.playing;
        if (rng() % 500 == 0) proc.reset();
        const bool bypassed = withBypass && (block / 300) % 4 == 3;
        const auto o = run (proc, in, n, bypassed);
        rx.take (o);
        w.take (o);
    }
    // Release everything (and the Trigger button), the clock on Notes, then wait.
    juce::MidiBuffer offs;
    for (int ch = 1; ch <= 16; ++ch) for (int nt = 0; nt < 128; ++nt) if (down[ch][nt]) offs.addEvent (juce::MidiMessage::noteOff (ch, nt), 0);
    setReal (proc, PhParams::trigger, 0.0f);
    setReal (proc, PhParams::clock, (float) particlehold::clockNotes);
    t += 10.0;
    { const auto o = run (proc, offs, 512); rx.take (o); w.take (o); }
    for (int i = 0; i < 20; ++i) { t += 10.0; const auto o = run (proc, {}, 512); rx.take (o); w.take (o); }
    CHECK (! proc.getDisplay().gate.load() && ! proc.getDisplay().pulseOn.load(), "fuzz %u: the clock low after every key is released", seed);
    CHECK (! w.anythingOn() && w.doubled == 0 && w.strayOff == 0, "fuzz %u: no Clock CC or note left on, none doubled (%d starts)", seed, w.starts);
    // A rest: every channel's receiver at 0 V (the middle, or the bottom where the rectifier was on).
    proc.reset();
    setReal (proc, PhParams::noiseOn, 0.0f);
    { t += 10.0; const auto o = run (proc, {}, 512); rx.take (o); w.take (o); }
    bool allZero = true;
    for (int ch = 1; ch <= 16; ++ch)
        for (int k = 0; k < 2; ++k)
            allZero = allZero && (rx.value[ch][k] < 0 || rx.value[ch][k] == kMiddle || (k == 0 && rx.value[ch][k] == 0));
    CHECK (allZero, "fuzz %u: after a rest every channel's receiver at 0 V", seed);
    std::printf ("stuck-gate and stuck-note fuzz%s: %lld random events in 18,000 blocks, %d Clock starts, nothing stuck\n", withBypass ? " with bypass" : "", events, w.starts);
    proc.setPlayHead (nullptr);
}

// ------------------------------------------------------------------------------------------------ 8. panel

static void testPanel()
{
    ParticleholdProcessor proc;
    prepare (proc);
    runEmpty (proc, 2);
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditorAndMakeActive());
    auto* editor = dynamic_cast<ParticleholdEditor*> (ed.get());
    CHECK (editor != nullptr, "panel opens");
    if (editor == nullptr) return;
    CHECK (ed->getWidth() == ParticleholdEditor::kWidth && ed->getHeight() == ParticleholdEditor::kHeight, "design size %dx%d", ed->getWidth(), ed->getHeight());
    const auto image = ed->createComponentSnapshot (ed->getLocalBounds());
    CHECK (image.isValid() && image.getWidth() == ParticleholdEditor::kWidth, "panel draws");

    // Every control inside the panel, live, moves only its own parameter.
    auto params = allParams (proc);
    CHECK ((int) editor->panel.controls().size() == kNumControls, "every control is on the panel (%d)", (int) editor->panel.controls().size());
    for (auto& c : editor->panel.controls())
    {
        CHECK (juce::Rectangle<int> (0, 0, ParticleholdPanel::kWidth, ParticleholdPanel::kHeight).contains (c.control->getBounds()), "%s inside the panel", c.paramId.toRawUTF8());
        CHECK (c.control->isEnabled() && c.control->isVisible(), "%s live", c.paramId.toRawUTF8());
        std::vector<float> before;
        for (auto* p : params) before.push_back (p->getValue());
        if (auto* s = dynamic_cast<juce::Slider*> (c.control))            s->setValue (s->getMinimum() + (s->getMaximum() - s->getMinimum()) * 0.71, juce::sendNotificationSync);
        else if (auto* b = dynamic_cast<juce::ToggleButton*> (c.control)) b->setToggleState (! b->getToggleState(), juce::sendNotificationSync);
        else if (auto* cb = dynamic_cast<juce::ComboBox*> (c.control))     cb->setSelectedItemIndex (cb->getSelectedItemIndex() == 0 ? 2 : 0, juce::sendNotificationSync);
        else if (auto* sg = dynamic_cast<Segmented*> (c.control))          sg->choose (sg->selected() == 0 ? 1 : 0);
        else if (auto* tb = dynamic_cast<TriggerButton*> (c.control))      tb->press (true);
        int changed = 0; bool own = false;
        for (size_t i = 0; i < params.size(); ++i)
            if (std::abs (params[i]->getValue() - before[i]) > 1e-6f) { ++changed; own = own || params[i]->paramID == c.paramId; }
        if (c.paramId == PhParams::preset) CHECK (changed > 1 && own, "the Preset menu loads a preset (%d changed)", changed);
        else CHECK (changed == 1 && own, "%s moves only its own parameter (%d changed)", c.paramId.toRawUTF8(), changed);
        if (auto* tb = dynamic_cast<TriggerButton*> (c.control)) tb->press (false);
        for (size_t i = 0; i < params.size(); ++i) params[i]->setValueNotifyingHost (params[i]->getDefaultValue());
    }
    runEmpty (proc, 4);

    // The texts under the knobs.
    auto& panel = editor->panel;
    CHECK (panel.labelFor (PhParams::level) == "level 100%" && panel.labelFor (PhParams::slew) == "slew Off" && panel.labelFor (PhParams::rate) == "rate 0.45 Hz",
           "texts: %s, %s, %s", panel.labelFor (PhParams::level).toRawUTF8(), panel.labelFor (PhParams::slew).toRawUTF8(), panel.labelFor (PhParams::rate).toRawUTF8());
    setReal (proc, PhParams::range, 1.0f);
    setReal (proc, PhParams::slew, 1200.0f);
    CHECK (panel.labelFor (PhParams::rate) == "rate 4.5 Hz" && panel.labelFor (PhParams::slew) == "slew 1.20 s", "texts follow Range and Slew: %s, %s",
           panel.labelFor (PhParams::rate).toRawUTF8(), panel.labelFor (PhParams::slew).toRawUTF8());
    setReal (proc, PhParams::range, 0.0f);
    setReal (proc, PhParams::slew, 0.0f);

    // The Trigger button samples; the clock light follows; in hold and track the track light while held.
    auto& now = panel.getNow();
    const unsigned e0 = edges (proc);
    panel.getTriggerButton().press (true);
    runEmpty (proc, 2);
    now.refresh();
    CHECK (edges (proc) == e0 + 1 && proc.getDisplay().gate.load() && now.clockLit(), "Trigger button: a sample moment, the clock light lit");
    panel.getTriggerButton().press (false);
    runEmpty (proc, 6);
    for (int i = 0; i < 5; ++i) now.refresh();
    CHECK (! now.clockLit() && now.status() == "holding", "Trigger button let go: the clock light out, holding");
    panel.getModeSwitch().choose (particlehold::modeHoldTrack);
    panel.getTriggerButton().press (true);
    runEmpty (proc, 2);
    now.refresh();
    CHECK (now.trackLit() && now.status() == "tracking", "hold and track, Trigger held: the track light lit, tracking");
    panel.getTriggerButton().press (false);
    runEmpty (proc, 2);
    now.refresh();
    CHECK (! now.trackLit(), "let go: the track light out");
    panel.getModeSwitch().choose (particlehold::modeSampleHold);

    // The output lights and the scope follow the engine.
    auto& lights = panel.getOutputLights();
    run (proc, one (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100)), 512);
    runEmpty (proc, 3);
    lights.refresh();
    CHECK (lights.level (0) > 0.0f && juce::exactlyEqual (lights.level (1), 0.0f) && lights.level (2) > 0.0f, "a note: Signal and Clock lights lit, Noise (off) dark");
    run (proc, one (juce::MidiMessage::noteOff (1, 60)), 512);
    runEmpty (proc, 10);
    for (int i = 0; i < 5; ++i) lights.refresh();
    CHECK (juce::exactlyEqual (lights.level (2), 0.0f), "released: the Clock light out");
    setReal (proc, PhParams::noiseOn, 1.0f);
    runEmpty (proc, 3);
    lights.refresh();
    CHECK (lights.level (1) > 0.0f, "Noise on: its light lit");
    setReal (proc, PhParams::noiseOn, 0.0f);
    auto& scope = panel.getScope();
    scope.refresh();
    const auto pt = scope.newest();
    CHECK (pt.x > 0.0f && std::abs (pt.y - scope.yOf (proc.getDisplay().output.load())) < 0.5f, "the scope's newest point is the present output (%.1f)", pt.y);
    CHECK (proc.getDisplay().scopeCount.load() > 30, "the scope fills (%llu points)", (unsigned long long) proc.getDisplay().scopeCount.load());

    // Resizing: 80% to 200%, proportions locked, size saved with the project.
    ed->setSize (ParticleholdEditor::kWidth * 3 / 2, ParticleholdEditor::kHeight * 3 / 2);
    CHECK (ed->getWidth() == ParticleholdEditor::kWidth * 3 / 2, "panel resizes to 150%%");
    auto* cons = ed->getConstrainer();
    CHECK (cons != nullptr && cons->getMinimumWidth() == 1056 && cons->getMaximumWidth() == 2640 && std::abs (cons->getFixedAspectRatio() - 1320.0 / 600.0) < 1e-9,
           "size limits 1056..2640 wide, proportions locked");
    const int savedWidth = (int) proc.getValueTreeState().state.getProperty (ParticleholdEditor::widthProperty, -1);
    CHECK (savedWidth == 780 * 3 / 2, "window size saved with the project, in the older versions' terms (%d)", savedWidth);
    proc.editorBeingDeleted (ed.get());
    ed.reset();
    juce::MemoryBlock mb;
    proc.getStateInformation (mb);
    ParticleholdProcessor proc2;
    proc2.setStateInformation (mb.getData(), (int) mb.getSize());
    std::unique_ptr<juce::AudioProcessorEditor> ed2 (proc2.createEditorAndMakeActive());
    CHECK (ed2->getWidth() == ParticleholdEditor::kWidth * 3 / 2, "reopened at the saved size (%d)", ed2->getWidth());
    proc2.editorBeingDeleted (ed2.get());
}

// ------------------------------------------------------------------------------------------------ 9. the look

// The title stays inside its area (measured, and in the drawn pixels) at every window size; every text on the panel
// fits its room, with every menu choice shown.
static void testLook()
{
    using namespace PhStyle;
    ParticleholdProcessor proc;
    prepare (proc);
    runEmpty (proc, 2);
    CHECK (proc.getName() == "Tyche RVG", "the plugin's name: %s", proc.getName().toRawUTF8());
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditorAndMakeActive());
    auto* editor = dynamic_cast<ParticleholdEditor*> (ed.get());
    if (editor == nullptr) { CHECK (false, "panel opens"); return; }
    auto& panel = editor->panel;
    CHECK (panel.getBackdrop().getCachedComponentImage() != nullptr, "the panel's fixed artwork is stored as a picture");

    const float w = widthOf (titleString, titleFont());
    CHECK (w > 120.0f && w <= titleRight - titleLeft, "title width %.1f fits its area (%.0f)", w, titleRight - titleLeft);
    std::printf ("title: %.1f of %.0f panel units\n", w, titleRight - titleLeft);
    int sizes = 0, bad = 0;
    for (int width = ParticleholdEditor::kMinWidth; width <= ParticleholdEditor::kMaxWidth; width += 66)
    {
        ed->setSize (width, ParticleholdEditor::heightForWidth (width));
        const float s = (float) ed->getWidth() / (float) ParticleholdEditor::kWidth;
        const auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        int inside = 0, spill = 0;
        for (int y = (int) (10 * s); y < (int) (42 * s); ++y)
        {
            auto lit = [&] (int x) { return img.getPixelAt (x, y).getBrightness() > 0.5f; };
            for (int x = (int) std::ceil (titleLeft * s); x < (int) (titleRight * s); ++x) if (lit (x)) ++inside;
            for (int x = (int) std::ceil ((ornamentLeftEnd + 1.5f) * s); x < (int) ((titleLeft - 0.5f) * s); ++x) if (lit (x)) ++spill;
            for (int x = (int) std::ceil ((titleRight + 0.5f) * s); x < (int) ((ornamentRightStart - 1.5f) * s); ++x) if (lit (x)) ++spill;
        }
        ++sizes;
        if (! (inside > 100 && spill == 0)) { ++bad; std::printf ("  title at width %d: %d lit inside, %d outside\n", width, inside, spill); }
    }
    CHECK (bad == 0 && sizes >= 25, "title drawn inside its area at %d window sizes (%d wrong)", sizes, bad);
    ed->setSize (ParticleholdEditor::kWidth, ParticleholdEditor::kHeight);

    std::vector<TextFit> log;
    int tooWide = 0, drawn = 0;
    auto look = [&] {
        log.clear();
        runEmpty (proc, 2);
        panel.refreshTexts(); panel.getScope().refresh(); panel.getNow().refresh(); panel.getRandomScope().refresh(); panel.getRandomNow().refresh();
        panel.getBackdrop().setBufferedToImage (false);
        fitLog = &log;
        ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        fitLog = nullptr;
        panel.getBackdrop().setBufferedToImage (true);
        for (const auto& t : log)
        {
            ++drawn;
            if (t.width > t.room && ++tooWide < 8) std::printf ("  too wide: \"%s\" %.1f of %.1f\n", t.text.toRawUTF8(), t.width, t.room);
        }
    };
    look();
    CHECK (log.size() > 40, "the panel's texts are measured (%d)", (int) log.size());
    setReal (proc, PhParams::source, (float) particlehold::sourceCc);
    for (int n = 0; n < 128; ++n) { setReal (proc, PhParams::sourceCc, (float) n); look(); }
    for (int k = 0; k < 5; ++k) { setReal (proc, PhParams::source, (float) k); look(); }
    for (int ch = 1; ch <= 16; ++ch) { setReal (proc, PhParams::outChannel, (float) ch); look(); }
    for (int k = 0; k < 3; ++k) { setReal (proc, PhParams::sendAs, (float) k); setReal (proc, PhParams::clock, (float) k); look(); }
    for (float v : { 0.0f, 5.0f, 9.9f, 99.0f, 999.0f, 8888.0f, 10000.0f }) { setReal (proc, PhParams::slew, v); look(); }
    for (int r = 0; r < 2; ++r)
        for (int v = 0; v <= 100; v += 4) { setReal (proc, PhParams::range, (float) r); setReal (proc, PhParams::rate, (float) v); setReal (proc, PhParams::level, (float) v); look(); }
    setReal (proc, PhParams::mode, 1.0f); setReal (proc, PhParams::rectify, 1.0f); setReal (proc, PhParams::noiseOn, 1.0f);
    panel.getTriggerButton().press (true); look(); panel.getTriggerButton().press (false);
    setReal (proc, PhParams::randomOn, 1.0f); setReal (proc, PhParams::randomClockOn, 1.0f);
    for (float v : { -1.0f, 0.0f, 5.0f, 9.9f, 99.0f, 999.0f, 8888.0f, 10000.0f }) { setReal (proc, PhParams::slewDown, v); look(); }
    for (int k = 0; k < 3; ++k) { setReal (proc, PhParams::holdFollows, (float) k); setReal (proc, PhParams::countLegato, (float) (k % 2)); look(); }
    // The random section: every menu choice, every text under its slider and knobs, running and waiting.
    for (int k = 0; k < 6; ++k) { setReal (proc, PhParams::randomCvFrom, (float) k); look(); }
    for (int n = 0; n < 128; n += 3) { setReal (proc, PhParams::randomCvCc, (float) n); look(); }
    setReal (proc, PhParams::randomCvFrom, 0.0f);
    for (int k = 0; k < 7; ++k) { setReal (proc, PhParams::randomBeat, (float) k); look(); }
    for (int tempo : { 2, 1 })
        for (int alg = 0; alg < 6; ++alg)
            for (int moves = 0; moves < 3; ++moves)
                for (int v = 0; v <= 20; ++v)
                {
                    setReal (proc, PhParams::randomTempoFrom, (float) tempo);
                    setReal (proc, PhParams::algorithm, (float) alg);
                    setReal (proc, PhParams::sliderMoves, 1.0f);
                    setReal (proc, PhParams::randomSlider, (float) v * 5.0f);
                    runEmpty (proc, 1);
                    setReal (proc, PhParams::sliderMoves, (float) moves);
                    setReal (proc, PhParams::randomCv, -5.0f + 0.5f * (float) v);
                    setReal (proc, PhParams::randomOffset, 5.0f - 0.5f * (float) v);
                    setReal (proc, PhParams::randomTempo, 10.0f + 14.5f * (float) v);
                    setReal (proc, PhParams::randomLock, (float) (v % 2));
                    look();
                }
    for (int i = 0; i < PhPresets::kNum; ++i) { setReal (proc, PhParams::preset, (float) i); look(); }
    CHECK (tooWide == 0, "every text fits its room (%d drawn, %d too wide)", drawn, tooWide);
    std::printf ("texts: %d measured, %d too wide\n", drawn, tooWide);
    proc.editorBeingDeleted (ed.get());
}

// ------------------------------------------------------------------------------------------------ 10. drawing cost

// The fixed artwork is drawn once into a stored picture; 30 times a second only the live areas are redrawn. Measured
// against drawing the whole panel every time, with the scope full of noise.
static void testDrawingCost()
{
    ParticleholdProcessor proc;
    prepare (proc);
    setReal (proc, PhParams::clock, (float) particlehold::clockInternal);
    setReal (proc, PhParams::range, 1.0f);
    setReal (proc, PhParams::rate, 40.0f);
    setReal (proc, PhParams::noiseOn, 1.0f);
    // Both sections as busy as they get: the random section on a fast LFO.
    setReal (proc, PhParams::randomOn, 1.0f);
    setReal (proc, PhParams::randomTempoFrom, 1.0f);
    setReal (proc, PhParams::algorithm, 3.0f);
    runEmpty (proc, 500);
    for (int width : { 1320, 2640 })
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditorAndMakeActive());
        auto* editor = dynamic_cast<ParticleholdEditor*> (ed.get());
        if (editor == nullptr) { CHECK (false, "panel opens"); return; }
        ed->setSize (width, ParticleholdEditor::heightForWidth (width));
        const float s = (float) ed->getWidth() / (float) ParticleholdEditor::kWidth;
        juce::Image img (juce::Image::ARGB, ed->getWidth(), ed->getHeight(), true);
        juce::RectangleList<int> live;
        for (const auto& a : ParticleholdPanel::liveAreas())
            live.add (a.toFloat().transformedBy (juce::AffineTransform::scale (s)).getSmallestIntegerContainer());
        auto timeIt = [&] (bool liveOnly, int n) {
            double best = 1.0e9;                  // the fastest of five runs: other work on the build machine only adds time
            for (int run_ = 0; run_ < 5; ++run_)
            {
                const double t0 = juce::Time::getMillisecondCounterHiRes();
                for (int i = 0; i < n; ++i)
                {
                    juce::Graphics g (img);
                    if (liveOnly) g.reduceClipRegion (live);
                    ed->paintEntireComponent (g, true);
                }
                best = juce::jmin (best, (juce::Time::getMillisecondCounterHiRes() - t0) / n);
            }
            return best;
        };
        auto& backdrop = editor->panel.getBackdrop();
        backdrop.setBufferedToImage (false);
        timeIt (false, 2);
        const double whole = timeIt (false, 12);
        backdrop.setBufferedToImage (true);
        timeIt (true, 2);
        const double tick = timeIt (true, 12);
        std::printf ("drawing at width %d: live update %.2f ms, whole panel every time %.2f ms\n", width, tick, whole);
        CHECK (tick < 0.8 * whole, "width %d: the live update (%.2f ms) is lighter than drawing the whole panel (%.2f ms)", width, tick, whole);
        CHECK (tick < 12.0, "width %d: the live update takes %.2f ms (30 updates a second)", width, tick);
        proc.editorBeingDeleted (ed.get());
    }
}

// ------------------------------------------------------------------------------------------------ 11. the random section

static void testRandomSection()
{
    struct Rig
    {
        ParticleholdProcessor proc; FakePlayHead ph; std::vector<Out> all; std::vector<long long> at; long long pos = 0;
        Rig() { ph.song = true; proc.setPlayHead (&ph); prepare (proc); }
        ~Rig() { proc.setPlayHead (nullptr); }
        void go (int blocks, bool bypassed = false)
        {
            for (int k = 0; k < blocks; ++k)
            {
                for (auto& o : run (proc, {}, 512, bypassed)) { all.push_back (o); at.push_back (pos + o.pos); }
                pos += 512;
                if (ph.playing) ph.ppq += 512.0 * ph.bpm / 60.0 / 48000.0;
            }
        }
        void clear() { all.clear(); at.clear(); }
        std::vector<int> steps() const
        {
            std::vector<int> v; int c = 0;
            for (auto& o : all) if (o.m.isController()) { if (o.m.getControllerNumber() == 94) c = o.m.getControllerValue(); if (o.m.getControllerNumber() == 95) v.push_back (c * 128 + o.m.getControllerValue()); }
            return v;
        }
    };
    {   // Logic's tempo and song position
        Rig r;
        setReal (r.proc, PhParams::randomOn, 1.0f); setReal (r.proc, PhParams::randomClockOn, 1.0f);
        r.go (50);
        const auto quiet = r.steps();
        CHECK (quiet.size() == 1 && quiet[0] == kMiddle && ! r.proc.getDisplay().randomRunning.load(), "Logic stopped: 0 V once, then it waits (%d)", (int) quiet.size());
        r.clear(); const long long start = r.pos; r.ph.ppq = 8.0; r.ph.playing = true; r.go (470);   // 5 s = 10 beats
        std::vector<long long> on; bool ch13 = true;
        for (size_t i = 0; i < r.all.size(); ++i)
            if (isRandomMessage (r.all[i].m)) { ch13 = ch13 && r.all[i].m.getChannel() == 13; if (r.all[i].m.getControllerNumber() == 92 && r.all[i].m.getControllerValue() == 127) on.push_back (r.at[i]); }
        bool grid = on.size() == 11; for (size_t k = 0; grid && k < on.size(); ++k) grid = std::abs (on[k] - start - (long long) k * 24000) <= 1;
        CHECK (grid && ch13, "Logic at 120: the Random clock on every beat of the song, channel 13 (%d in 5 s)", (int) on.size());
        CHECK (r.steps().size() == 11, "and a new Random value at each (%d)", (int) r.steps().size());
        r.clear(); r.ph.playing = false; r.go (100);
        CHECK (r.steps().size() == 1 && r.steps()[0] == kMiddle && r.all[0].pos == 0 && ! r.proc.getDisplay().randomClockOn.load(), "Stop: 0 V at once, then silence");
        setReal (r.proc, PhParams::sendAs, 1.0f); r.ph.playing = true; r.clear(); r.go (200); int ons = 0, offs = 0, ccs = 0;
        for (auto& o : r.all) { ons += o.m.isNoteOn() && o.m.getNoteNumber() == 49 && o.m.getChannel() == 13 ? 1 : 0; offs += o.m.isNoteOff() && o.m.getNoteNumber() == 49 ? 1 : 0; ccs += o.m.isController() && o.m.getControllerNumber() == 92 ? 1 : 0; }
        CHECK (ons >= 4 && offs >= ons - 1 && ccs == 0, "Send as Note: C#2 (%d on, %d off)", ons, offs);
        r.go (20, true); CHECK (! r.proc.getDisplay().randomClockOn.load(), "bypass ends the note");
    }
    {   // a locked loop is saved with the project, also when Logic saves before playing
        Rig r;
        setReal (r.proc, PhParams::randomOn, 1.0f); setReal (r.proc, PhParams::algorithm, 1.0f); setReal (r.proc, PhParams::randomSlider, 100.0f * 7.0f / 15.0f);
        r.ph.playing = true; r.go (900); setReal (r.proc, PhParams::randomLock, 1.0f); r.go (300); r.ph.playing = false; r.go (5);
        auto played = [] (Rig& x) { x.clear(); x.ph.ppq = 0.0; x.ph.playing = true; x.go (94 * 8); x.ph.playing = false; x.go (2); auto v = x.steps(); return v; };
        const auto a = played (r);
        juce::MemoryBlock mb; r.proc.getStateInformation (mb);
        Rig s; s.proc.setStateInformation (mb.getData(), (int) mb.getSize());
        juce::MemoryBlock mb2; s.proc.getStateInformation (mb2);
        Rig u; u.go (3); u.proc.setStateInformation (mb2.getData(), (int) mb2.getSize());
        const auto b = played (u);
        CHECK (a.size() > 16 && a == b, "a locked loop comes back with the project, from its first step (%d values)", (int) a.size());
        CHECK (a.size() > 9 && a[0] == a[8] && a[1] == a[9] && a[0] != a[1], "and it is the 8 step loop");
    }
    {   // the slider's place for the algorithm, held while the toggle is on Rhythm, is saved too
        Rig r; setReal (r.proc, PhParams::randomOn, 1.0f); setReal (r.proc, PhParams::randomSlider, 40.0f); r.go (2); setReal (r.proc, PhParams::sliderMoves, 0.0f); setReal (r.proc, PhParams::randomSlider, 90.0f); r.go (2);
        juce::MemoryBlock mb; r.proc.getStateInformation (mb); Rig s; s.proc.setStateInformation (mb.getData(), (int) mb.getSize()); s.go (3);
        CHECK (std::abs (s.proc.getDisplay().randomHeld.load() - 0.4f) < 0.001f, "the held slider comes back (%.2f)", s.proc.getDisplay().randomHeld.load());
    }
    {   // the panel: Tap, the texts, the lights
        Rig r; r.go (2);
        { RandomNowView v (r.proc); CHECK (v.status() == "off", "both outputs off: off"); }
        setReal (r.proc, PhParams::randomOn, 1.0f); r.go (2);
        std::unique_ptr<juce::AudioProcessorEditor> ed (r.proc.createEditorAndMakeActive());
        auto& panel = dynamic_cast<ParticleholdEditor*> (ed.get())->panel;
        auto bpm = [&] { return P (r.proc, PhParams::randomTempo)->convertFrom0to1 (P (r.proc, PhParams::randomTempo)->getValue()); };
        panel.getTapButton().press (1000.0); panel.getTapButton().press (1400.0);
        CHECK (std::abs (bpm() - 120.0f) < 0.1f, "Tap does nothing while Logic sets the tempo");
        CHECK (panel.getRandomNow().status() == "press play", "waiting for Logic: press play");
        setReal (r.proc, PhParams::randomTempoFrom, 1.0f); r.go (20);
        panel.getTapButton().press (5000.0); CHECK (std::abs (bpm() - 120.0f) < 0.1f, "one tap changes nothing");
        const unsigned beats = r.proc.getDisplay().randomBeats.load();
        panel.getTapButton().press (5400.0); r.go (1);
        CHECK (std::abs (bpm() - 150.0f) < 0.2f && r.proc.getDisplay().randomBeats.load() == beats + 1, "two taps 0.4 s apart: 150 BPM, and the beat starts there (%.1f)", bpm());
        panel.getRandomNow().refresh(); CHECK (panel.getRandomNow().beatLit(), "the beat light");
        panel.getTapButton().press (5820.0); CHECK (bpm() > 145.0f && bpm() < 148.0f, "a third tap is averaged (%.1f)", bpm());
        panel.getTapButton().press (6820.0); CHECK (std::abs (bpm() - 60.0f) < 0.1f, "a different gap starts afresh (%.1f)", bpm());
        setReal (r.proc, PhParams::algorithm, 1.0f); setReal (r.proc, PhParams::randomSlider, 20.0f); r.go (1);
        CHECK (panel.sliderLine() == "4 steps" && panel.cvLine() == "locks at 4.7 V", "texts: %s, %s", panel.sliderLine().toRawUTF8(), panel.cvLine().toRawUTF8());
        setReal (r.proc, PhParams::randomLock, 1.0f); r.go (100); panel.getRandomNow().refresh();
        CHECK (panel.getRandomNow().status() == "looping" && panel.cvLine() == "loop locked", "locked: looping");
        panel.getRandomScope().refresh(); const auto pt = panel.getRandomScope().newest();
        CHECK (pt.x > 0 && std::abs (pt.y - panel.getRandomScope().yOf (r.proc.getDisplay().randomOutput.load())) < 0.5f, "the random scope's newest point is the present value");
        r.proc.editorBeingDeleted (ed.get());
    }
    {   // a window size saved by an older version opens at the same scale
        ParticleholdProcessor p; p.getValueTreeState().state.setProperty (ParticleholdEditor::widthProperty, 702, nullptr);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditorAndMakeActive());
        CHECK (ed->getWidth() == 1188 && ed->getHeight() == 540, "0.2.0's 90%% window opens at 90%% (%d x %d)", ed->getWidth(), ed->getHeight());
        p.editorBeingDeleted (ed.get());
    }
}

// ------------------------------------------------------------------------------------------------ 12. 0.4.0

// Hold follows, Count legato and Slew down through the real plugin.
static void testHoldAdditions()
{
    ParticleholdProcessor proc; FakePlayHead ph; ph.song = true; proc.setPlayHead (&ph); prepare (proc);
    long long random = 0;
    auto go = [&] (int blocks, juce::MidiBuffer m = {}) { ClockWatch w; for (int k = 0; k < blocks; ++k) { const auto o = run (proc, k == 0 ? m : juce::MidiBuffer(), 512); w.take (o); for (auto& x : o) random += isRandomMessage (x.m) ? 1 : 0; if (ph.playing) ph.ppq += 512.0 * 2.0 / 48000.0; } return w.starts; };
    setReal (proc, PhParams::holdFollows, 1.0f); go (100);
    CHECK (edges (proc) == 0, "Hold follows Random beat, Logic stopped: it waits");
    ph.playing = true; int starts = go (470);
    CHECK (edges (proc) == 11 && starts == 11, "Logic at 120 for 5 s: a sample moment and a Clock at every beat (%u, %d)", edges (proc), starts);
    setReal (proc, PhParams::holdFollows, 2.0f); setReal (proc, PhParams::sliderMoves, 0.0f); setReal (proc, PhParams::randomSlider, 100.0f); const unsigned before = edges (proc); go (940);
    CHECK (edges (proc) - before > 30, "Random clock, slider at the top: more than the beats (%u in 10 s)", edges (proc) - before);
    CHECK (random == 0, "RANDOM and RND CLOCK off: nothing of theirs is sent");
    juce::MemoryBlock mb; proc.getStateInformation (mb); ParticleholdProcessor again; again.setStateInformation (mb.getData(), (int) mb.getSize());
    CHECK (P (again, PhParams::holdFollows)->getCurrentValueAsText() == "Random clock", "saved with the project");
    ph.playing = false; go (3); setReal (proc, PhParams::holdFollows, 0.0f); go (50);
    CHECK (! proc.getDisplay().gate.load() && ! proc.getDisplay().pulseOn.load(), "stopped and back on This clock: the Clock low");
    const unsigned e0 = edges (proc); setReal (proc, PhParams::countLegato, 1.0f);
    starts = go (20, one (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 90))); starts += go (20, one (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 90))); go (20, one (juce::MidiMessage::noteOff (1, 60))); go (20, one (juce::MidiMessage::noteOff (1, 64)));
    CHECK (edges (proc) == e0 + 2 && starts == 2 && ! proc.getDisplay().gate.load(), "Count legato: the second, overlapping note counts, the releases do not (%u, %d)", edges (proc) - e0, starts);
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditorAndMakeActive()); auto& panel = dynamic_cast<ParticleholdEditor*> (ed.get())->panel;
    CHECK (panel.labelFor (PhParams::slewDown) == "down Same", "Slew down says Same"); setReal (proc, PhParams::slewDown, 420.0f); CHECK (panel.labelFor (PhParams::slewDown) == "down 420 ms", "and its time (%s)", panel.labelFor (PhParams::slewDown).toRawUTF8());
    // No control on the panel lies over another.
    const auto all = panel.controls(); int overlaps = 0;
    for (size_t i = 0; i < all.size(); ++i) for (size_t k = i + 1; k < all.size(); ++k) if (all[i].control->getBounds().intersects (all[k].control->getBounds())) { ++overlaps; std::printf ("  %s and %s overlap\n", all[i].paramId.toRawUTF8(), all[k].paramId.toRawUTF8()); }
    std::printf ("panel: %d controls, %d pairs of areas overlap\n", (int) all.size(), overlaps);
    CHECK (overlaps == 0, "controls apart (%d pairs)", overlaps);
    proc.editorBeingDeleted (ed.get()); proc.setPlayHead (nullptr);
}

// ------------------------------------------------------------------------------------------------ 13. the presets

// A plugin with Logic's play head, run in 480-sample blocks (10 ms at 48 kHz), keeping what it sends.
struct PresetRig
{
    ParticleholdProcessor proc; FakePlayHead ph;
    int signalCoarse = 0, randomCoarse = 0;   // the coarse half is only sent when it changes
    int signal = kMiddle, random = kMiddle, signalMessages = 0, clockStarts = 0, randomStarts = 0, randomMessages = 0;
    PresetRig (int preset, bool playing)
    {
        ph.song = true; ph.playing = playing; proc.setPlayHead (&ph); prepare (proc, 48000.0, 480);
        setReal (proc, PhParams::preset, (float) preset);
    }
    ~PresetRig() { proc.setPlayHead (nullptr); }
    void block (const juce::MidiBuffer& midi = {})
    {
        for (auto& o : run (proc, midi, 480))
        {
            if (isRandomMessage (o.m)) ++randomMessages;
            if (! o.m.isController()) continue;
            const int n = o.m.getControllerNumber(), v = o.m.getControllerValue();
            if (n == 75) signalCoarse = v;
            if (n == 76) { signal = signalCoarse * 128 + v; ++signalMessages; }
            if (n == 94) randomCoarse = v;
            if (n == 95) random = randomCoarse * 128 + v;
            if (n == 79 && v == 127) ++clockStarts;
            if (n == 92 && v == 127) ++randomStarts;
        }
        if (ph.playing) ph.ppq += 480.0 * ph.bpm / 60.0 / 48000.0;
    }
    void go (int blocks) { for (int i = 0; i < blocks; ++i) block(); }
    void on (int note, int velocity) { block (one (juce::MidiMessage::noteOn (1, note, (juce::uint8) velocity))); }
    void off (int note) { block (one (juce::MidiMessage::noteOff (1, note))); }
    void wheel (int v) { block (one (juce::MidiMessage::controllerEvent (1, 1, v))); }
    // The Random output's place (0 .. 1) after each of n blocks.
    std::vector<float> trace (int n) { std::vector<float> v; for (int i = 0; i < n; ++i) { block(); v.push_back (proc.getDisplay().randomOutput.load()); } return v; }
};
static int distinct (std::vector<float> v, float apart)
{
    std::sort (v.begin(), v.end());
    int n = v.empty() ? 0 : 1; float last = v.empty() ? 0.0f : v[0];
    for (float x : v) if (x - last > apart) { ++n; last = x; }
    return n;
}

static void testPresets (const juce::File& goldenDir)
{
    CHECK (PhParams::presetNames.size() == PhPresets::kNum && PhPresets::kNum == 13, "%d presets", PhParams::presetNames.size());

    // Each one: every control it looks after at its preset value, the others left as they were.
    std::vector<std::vector<float>> all;
    for (int i = 0; i < PhPresets::kNum; ++i)
    {
        ParticleholdProcessor proc;
        setReal (proc, PhParams::preset, i == 0 ? 1.0f : 0.0f);
        auto params = allParams (proc);
        std::map<juce::String, float> mine;
        for (int k = 0; k < (int) params.size(); ++k)
            if (params[(size_t) k]->paramID != PhParams::preset) { params[(size_t) k]->setValueNotifyingHost (goldenValue (params[(size_t) k], k, "0.1.0")); mine[params[(size_t) k]->paramID] = params[(size_t) k]->getValue(); }
        setReal (proc, PhParams::preset, (float) i);
        const auto wanted = PhPresets::changes (i);
        int right = 0, kept = 0;
        std::vector<float> values;
        for (auto* p : params)
        {
            if (p->paramID == PhParams::preset) continue;
            if (PhPresets::leavesAlone (p->paramID)) { kept += std::abs (p->getValue() - mine[p->paramID]) < 1.0e-6f ? 1 : 0; continue; }
            float want = p->getDefaultValue();
            for (const auto& s : wanted) if (p->paramID == s.id) want = p->convertTo0to1 (s.value);
            if (std::abs (p->getValue() - want) < 1.0e-5f) ++right;
            else std::printf ("  %s, %s: %f, wanted %f\n", PhPresets::kNames[i], p->paramID.toRawUTF8(), p->getValue(), want);
            values.push_back (p->getValue());
        }
        CHECK (right == 26 && kept == 6, "%s: %d of 26 controls set, %d of 6 left alone", PhPresets::kNames[i], right, kept);
        CHECK (juce::roundToInt (P (proc, PhParams::preset)->convertFrom0to1 (P (proc, PhParams::preset)->getValue())) == i, "the menu names %s", PhPresets::kNames[i]);
        all.push_back (values);

        // A change after loading survives saving and reopening: opening never loads the preset.
        setReal (proc, PhParams::level, 37.0f);
        juce::MemoryBlock mb; proc.getStateInformation (mb);
        for (int other : { -1, (i + 5) % PhPresets::kNum })
        {
            ParticleholdProcessor again;
            if (other >= 0) setReal (again, PhParams::preset, (float) other);
            again.setStateInformation (mb.getData(), (int) mb.getSize());
            auto a = allParams (again);
            int same = 0;
            for (size_t k = 0; k < a.size(); ++k) same += std::abs (a[k]->getValue() - (params[k]->paramID == PhParams::trigger ? 0.0f : params[k]->getValue())) < 1.0e-6f ? 1 : 0;
            CHECK (same == kNumControls, "%s, changed, reopens as saved (%d of %d)", PhPresets::kNames[i], same, kNumControls);
            setReal (again, PhParams::preset, (float) i);   // a host repeating the value it already has
            CHECK (std::abs (P (again, PhParams::level)->getValue() - 0.37f) < 1.0e-5f, "the same preset value again changes nothing");
            setReal (again, PhParams::preset, (float) ((i + 1) % PhPresets::kNum));
            CHECK (std::abs (P (again, PhParams::level)->getValue() - 1.0f) < 1.0e-5f, "and another one loads after opening");
        }
        proc.loadPreset();
        CHECK (std::abs (P (proc, PhParams::level)->getValue() - 1.0f) < 1.0e-5f, "%s loaded again undoes the change", PhPresets::kNames[i]);
    }
    for (size_t i = 0; i < all.size(); ++i) for (size_t k = i + 1; k < all.size(); ++k) CHECK (all[i] != all[k], "presets %d and %d differ", (int) i, (int) k);

    // An older project opened while a preset is showing: its own settings, the menu back to Init, nothing loaded.
    {
        const auto xml = juce::parseXML (goldenDir.getChildFile ("state-0.4.0.xml"));
        juce::MemoryBlock mb; juce::AudioProcessor::copyXmlToBinary (*xml, mb);
        ParticleholdProcessor proc; setReal (proc, PhParams::preset, 9.0f);
        proc.setStateInformation (mb.getData(), (int) mb.getSize());
        proc.loadPendingPreset();
        auto params = allParams (proc);
        int same = 0;
        for (int i = 0; i < 32; ++i) same += std::abs (params[(size_t) i]->getValue() - (params[(size_t) i]->paramID == PhParams::trigger ? 0.0f : goldenValue (params[(size_t) i], i, "0.4.0"))) < 1.0e-4f ? 1 : 0;
        CHECK (same == 32 && params[32]->getValue() < 0.01f, "a 0.4.0 project over a preset: %d of 32 restored, the menu on Init", same);
    }
    // Automation off the message thread: the controls move on the message thread.
    {
        ParticleholdProcessor proc;
        std::thread t ([&proc] { setReal (proc, PhParams::preset, 2.0f); });
        t.join();
        CHECK (P (proc, PhParams::mode)->getValue() < 0.5f, "from another thread: not moved at once");
        proc.loadPendingPreset();
        CHECK (P (proc, PhParams::mode)->getValue() > 0.5f, "then loaded on the message thread");
    }
    // The menu: the entry already shown loads it again.
    {
        ParticleholdProcessor proc; prepare (proc);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditorAndMakeActive());
        auto& panel = dynamic_cast<ParticleholdEditor*> (ed.get())->panel;
        PresetMenu* menu = nullptr;
        for (auto& c : panel.controls()) if (c.paramId == PhParams::preset) menu = dynamic_cast<PresetMenu*> (c.control);
        CHECK (menu != nullptr, "the Preset menu");
        if (menu != nullptr)
        {
            menu->chosen (3);
            CHECK (P (proc, PhParams::slewDown)->convertFrom0to1 (P (proc, PhParams::slewDown)->getValue()) > 2999.0f, "choosing Wheel Trail loads it");
            setReal (proc, PhParams::level, 20.0f);
            menu->chosen (3);
            CHECK (P (proc, PhParams::level)->getValue() > 0.99f, "choosing it again brings it back");
            menu->chosen (0);
            for (auto* p : allParams (proc)) CHECK (juce::approximatelyEqual (p->getValue(), p->getDefaultValue()), "Init: %s at its default", p->paramID.toRawUTF8());
        }
        proc.editorBeingDeleted (ed.get());
    }

    // What each one does, through the real plugin (480 samples = 10 ms a block).
    {   PresetRig r (0, true); r.go (100); r.on (60, 100); r.go (100);
        CHECK (edges (r.proc) == 1 && r.randomMessages == 0, "Init: one new value for a note, nothing from the random half (%u, %d)", edges (r.proc), r.randomMessages); }
    {   PresetRig r (1, false); std::vector<float> v; for (int i = 0; i < 1500; ++i) { r.block(); v.push_back ((float) r.signal); }
        CHECK (edges (r.proc) >= 4 && edges (r.proc) <= 5 && distinct (v, 20.0f) > 50, "Slow Weather: with no notes, a new place about every 3.5 s, gliding (%u in 15 s)", edges (r.proc)); }
    {   PresetRig r (2, false); r.go (5); r.on (60, 100); std::vector<float> v; for (int i = 0; i < 100; ++i) { r.block(); v.push_back ((float) r.signal); }
        r.off (60); r.go (3); const int sent = r.signalMessages; r.go (100);
        CHECK (distinct (v, 100.0f) > 30 && r.signalMessages == sent, "Flicker Freeze: flickers while held (%d places), then still", distinct (v, 100.0f)); }
    {   PresetRig r (3, false); r.on (60, 100); r.wheel (127); r.go (6); const int up = r.signal; r.wheel (0); r.go (50); const int half = r.signal; r.go (300); const int down = r.signal;
        std::printf ("  Wheel Trail: up %d, 0.5 s after the wheel drops %d, 3.5 s after %d\n", up, half, down);
        CHECK (up > 16000 && half > 1500 && down < 100, "Wheel Trail: up quickly, down slowly (%d, %d, %d)", up, half, down); }
    {   PresetRig r (4, false); r.on (60, 20); r.go (2); const int soft = r.signal; r.on (64, 120); r.go (2); const int hard = r.signal;
        CHECK (soft == 20 * 129 && hard == 120 * 129 && edges (r.proc) == 2, "Touch: soft low, hard high, legato counted (%d, %d)", soft, hard); }
    for (int i = 5; i <= 11; ++i)
    {
        PresetRig r (i, false); r.go (100);
        CHECK (distinct (r.trace (100), 0.001f) == 1, "%s waits for Logic to play", PhPresets::kNames[i]);
    }
    {   PresetRig r (5, true); auto v = r.trace (500);
        CHECK (r.randomStarts == 10 && distinct (v, 0.001f) > 30, "Soft Steps: a step every beat, rounded (%d, %d)", r.randomStarts, distinct (v, 0.001f)); }
    {   PresetRig r (6, true); std::vector<float> mid; for (int k = 0; k < 32; ++k) { auto v = r.trace (25); mid.push_back (v[12]); }
        bool loops = true; for (int k = 8; k < 24; ++k) loops = loops && std::abs (mid[(size_t) k] - mid[(size_t) k + 8]) < 0.001f;
        CHECK (loops && distinct ({ mid.begin() + 8, mid.begin() + 16 }, 0.001f) >= 6, "Eight-Step Phrase: eight steps round and round"); }
    {   PresetRig r (7, true); auto v = r.trace (800);
        CHECK (distinct (v, 0.01f) > 30, "Loose Wire: on the move (%d places)", distinct (v, 0.01f)); }
    {   PresetRig r (8, true); r.go (200); auto a = r.trace (200), b = r.trace (200);
        float worst = 0.0f, lo = 1.0f, hi = 0.0f; for (size_t k = 0; k < a.size(); ++k) { worst = std::max (worst, std::abs (a[k] - b[k])); lo = std::min (lo, a[k]); hi = std::max (hi, a[k]); }
        CHECK (worst < 0.01f && lo < 0.02f && hi > 0.98f, "Bar Wave: a full rise and fall each bar (%.3f, %.2f .. %.2f)", worst, lo, hi); }
    {   PresetRig r (9, true); r.go (2000);   // 20 s = 20 half-note beats
        CHECK (r.randomStarts > 20 && r.randomStarts < 60, "Stutter Wave: beats split (%d pulses in 20 beats)", r.randomStarts); }
    {   PresetRig r (10, true); r.go (200); auto a = r.trace (200);
        int moves = 0; for (size_t k = 1; k < a.size(); ++k) moves += std::abs (a[k] - a[k - 1]) > 0.05f ? 1 : 0;
        CHECK (moves >= 7 && moves <= 8 && distinct (a, 0.05f) == 5, "Stair Wave: eight stairs a bar (%d moves, %d levels)", moves, distinct (a, 0.05f)); }
    {   PresetRig r (11, true); r.go (2000);
        CHECK (r.randomStarts > 48 && std::abs ((int) edges (r.proc) - r.randomStarts) <= 1, "Same Heartbeat: the hold steps with the random clock, more often than the beat (%u, %d)", edges (r.proc), r.randomStarts); }
    {   PresetRig r (12, false); std::vector<float> v;
        for (int k = 0; k < 16; ++k) { r.on (60, 100); for (auto x : r.trace (20)) v.push_back (x); r.off (60); for (auto x : r.trace (20)) v.push_back (x); }
        CHECK (edges (r.proc) == 16 && r.randomStarts > 16 && distinct (v, 0.01f) > 8, "Your Pulse: no Play needed, the random half steps with the notes (%d pulses for 16 notes)", r.randomStarts); }

    // Changing presets while playing and holding notes leaves nothing on.
    {
        PresetRig r (0, true); ClockWatch w; bool randomNote = false; int randomCc = 0;
        auto step = [&] (const juce::MidiBuffer& m) {
            for (auto& o : run (r.proc, m, 480))
            {
                w.take (o.m);
                if (o.m.isNoteOnOrOff() && o.m.getNoteNumber() == 49) randomNote = o.m.isNoteOn();
                if (o.m.isController() && o.m.getControllerNumber() == 92) randomCc = o.m.getControllerValue();
            }
            r.ph.ppq += 480.0 * 2.0 / 48000.0;
        };
        setReal (r.proc, PhParams::sendAs, 2.0f);
        for (int i = 0; i < 80; ++i)
        {
            setReal (r.proc, PhParams::preset, (float) ((i * 5) % PhPresets::kNum));
            step (one (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100)));
            for (int k = 0; k < 17; ++k) step ({});
            step (one (juce::MidiMessage::noteOff (1, 60)));
        }
        setReal (r.proc, PhParams::preset, 0.0f);
        for (int k = 0; k < 100; ++k) step ({});
        CHECK (! w.anythingOn() && ! randomNote && randomCc == 0 && w.doubled == 0, "80 preset changes while playing: nothing left on");
    }
    std::printf ("presets: %d, each does what its line says and is never loaded by opening a project\n", PhPresets::kNum);
}

static void writeSnapshots (const juce::File& dir)
{
    dir.createDirectory();
    auto shoot = [&] (const char* name, int width, std::function<void (ParticleholdProcessor&)> setup) {
        ParticleholdProcessor proc;
        prepare (proc);
        runEmpty (proc, 2);
        setup (proc);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditorAndMakeActive());
        ed->setSize (width, ParticleholdEditor::heightForWidth (width));
        auto& panel = dynamic_cast<ParticleholdEditor*> (ed.get())->panel;
        panel.refreshTexts(); panel.getScope().refresh(); panel.getNow().refresh(); panel.getOutputLights().refresh();
        panel.getRandomScope().refresh(); panel.getRandomNow().refresh();
        const auto image = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        juce::PNGImageFormat png;
        juce::FileOutputStream os (dir.getChildFile (name));
        os.setPosition (0); os.truncate();
        png.writeImageToStream (image, os);
        proc.editorBeingDeleted (ed.get());
        std::printf ("wrote %s\n", dir.getChildFile (name).getFullPathName().toRawUTF8());
    };
    // Notes every 300 ms for 4 s (the scope full), the last one held.
    auto play = [] (ParticleholdProcessor& p, bool releaseLast) {
        for (int k = 0; k < 13; ++k)
        {
            run (p, one (juce::MidiMessage::noteOn (1, 60 + k % 5, (juce::uint8) 100)), 512);
            runEmpty (p, 13);
            if (k < 12 || releaseLast) run (p, one (juce::MidiMessage::noteOff (1, 60 + k % 5)), 512);
            runEmpty (p, 14);
        }
    };
    shoot ("window-1-default.png", 1320, [] (ParticleholdProcessor&) {});
    shoot ("window-2-notes-sample-and-hold.png", 1320, [&] (ParticleholdProcessor& p) { play (p, false); });
    shoot ("window-3-slew-300ms.png", 1320, [&] (ParticleholdProcessor& p) { setReal (p, PhParams::slew, 300.0f); play (p, true); });
    shoot ("window-4-hold-and-track-held.png", 1320, [&] (ParticleholdProcessor& p) {
        setReal (p, PhParams::mode, (float) particlehold::modeHoldTrack);
        setReal (p, PhParams::slew, 40.0f);
        play (p, false);
    });
    shoot ("window-5-internal-rectified-noise-out.png", 1320, [&] (ParticleholdProcessor& p) {
        setReal (p, PhParams::clock, (float) particlehold::clockInternal);
        setReal (p, PhParams::range, 1.0f);
        setReal (p, PhParams::rate, 40.0f);
        setReal (p, PhParams::rectify, 1.0f);
        setReal (p, PhParams::level, 70.0f);
        setReal (p, PhParams::noiseOn, 1.0f);
        runEmpty (p, 400);
    });
    shoot ("window-6-small-80.png", 1056, [&] (ParticleholdProcessor& p) { play (p, false); });
    shoot ("window-7-send-as-note-source-cc.png", 1320, [&] (ParticleholdProcessor& p) {
        setReal (p, PhParams::sendAs, 1.0f);
        setReal (p, PhParams::source, (float) particlehold::sourceCc);
        setReal (p, PhParams::sourceCc, 20.0f);
        play (p, false);
    });
    shoot ("window-8-send-as-both-ch3.png", 1320, [&] (ParticleholdProcessor& p) { setReal (p, PhParams::sendAs, 2.0f); setReal (p, PhParams::outChannel, 3.0f); play (p, false); });
    shoot ("window-9-large-200.png", 2640, [&] (ParticleholdProcessor& p) { play (p, false); });
    shoot ("preset-wheel-trail.png", 1320, [&] (ParticleholdProcessor& p) { setReal (p, PhParams::preset, 3.0f); });
    // The random section running with Logic at 120 BPM.
    auto song = [] (ParticleholdProcessor& p, int alg, int moves, float slider, float cv) {
        static FakePlayHead ph;
        ph.playing = ph.song = true; ph.ppq = 0.0;
        p.setPlayHead (&ph);
        setReal (p, PhParams::randomOn, 1.0f); setReal (p, PhParams::randomClockOn, 1.0f);
        setReal (p, PhParams::algorithm, (float) alg); setReal (p, PhParams::sliderMoves, (float) moves);
        setReal (p, PhParams::randomSlider, slider); setReal (p, PhParams::randomCv, cv);
        for (int k = 0; k < 520; ++k) { run (p, {}, 512); ph.ppq += 512.0 * 2.0 / 48000.0; }
        p.setPlayHead (nullptr);
    };
    shoot ("hold-1-follows-random-clock.png", 1320, [&] (ParticleholdProcessor& p) { setReal (p, PhParams::holdFollows, 2.0f); setReal (p, PhParams::slew, 20.0f); setReal (p, PhParams::slewDown, 200.0f); song (p, 0, 1, 80.0f, 0.0f); });
    shoot ("random-1-classic-both.png", 1320, [&] (ParticleholdProcessor& p) { song (p, 0, 1, 45.0f, 0.0f); });
    shoot ("random-2-repeatable-locked.png", 1320, [&] (ParticleholdProcessor& p) { setReal (p, PhParams::randomLock, 1.0f); song (p, 1, 2, 20.0f, 0.0f); });
    shoot ("random-3-chaos.png", 1320, [&] (ParticleholdProcessor& p) { setReal (p, PhParams::randomBeat, 3.0f); song (p, 2, 2, 0.0f, 0.0f); });
    shoot ("random-4-lfo-triangle.png", 1320, [&] (ParticleholdProcessor& p) { song (p, 3, 2, 25.0f, 0.0f); });
    shoot ("random-5-probability-lfo.png", 1320, [&] (ParticleholdProcessor& p) { song (p, 4, 0, 100.0f, 0.0f); });
    shoot ("random-6-downsampled-lfo.png", 1320, [&] (ParticleholdProcessor& p) { song (p, 5, 2, 25.0f, -2.5f); });
    shoot ("random-7-tap-tempo-both.png", 1056, [&] (ParticleholdProcessor& p) { setReal (p, PhParams::randomTempoFrom, 1.0f); setReal (p, PhParams::sendAs, 2.0f); setReal (p, PhParams::randomCvFrom, 2.0f); song (p, 0, 1, 80.0f, 0.0f); });
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    bool writeGolden = false;
    juce::File goldenDir (PARTICLEHOLD_GOLDEN_DIR);
    for (int i = 1; i < argc; ++i)
    {
        if (juce::String (argv[i]) == "--write-golden") writeGolden = true;
        if (juce::String (argv[i]) == "--snapshot" && i + 1 < argc) { writeSnapshots (juce::File (argv[i + 1])); return 0; }
    }
    testControlList (goldenDir, writeGolden);
    if (writeGolden) return 0;
    testOldProjects (goldenDir);
    testFlags();
    testMidiPath();
    testAutomation();
    testStops();
    fuzz (777, false);
    fuzz (4242, true);
    testPanel();
    testLook();
    testRandomSection();
    testHoldAdditions();
    testPresets (goldenDir);
    testDrawingCost();
    std::printf ("plugin checks: %d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
