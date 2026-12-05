#include "PluginProcessor.h"

#include <cmath>

EuclideanProcessor::EuclideanProcessor()
    : AudioProcessor (BusesProperties()),   // a MIDI effect: no audio buses
      apvts (*this, nullptr, "euclidean", EuParams::createLayout()),
      rng ((std::uint32_t) juce::Random::getSystemRandom().nextInt() ^ (std::uint32_t) juce::Time::getHighResolutionTicks()),
      engine ([this] { return rng(); })
{
    const auto& list = euclid::controls();
    for (int i = 0; i < euclid::kNumControls; ++i)
        raw[(size_t) i] = apvts.getRawParameterValue (list[(size_t) i].id);
    collector.owner = this;
    outBuf.ensureSize (65536);
}

EuclideanProcessor::~EuclideanProcessor() { cancelPendingUpdate(); }

bool EuclideanProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet().isDisabled() && layouts.getMainInputChannelSet().isDisabled();
}

// Logic may call these when it stops, resets or rebuilds the plugin. A MIDI effect cannot send MIDI from here, so the
// next block starts by sending every pending note off. The patterns and their mutations are kept.
void EuclideanProcessor::prepareToPlay (double sr, int)
{
    if (sr > 0.0) sampleRate = sr;
    outBuf.ensureSize (65536);
    flushRequested = true;
}
void EuclideanProcessor::releaseResources() { flushRequested = true; }
void EuclideanProcessor::reset()            { flushRequested = true; }

void EuclideanProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& m)          { process (m, b.getNumSamples(), false); }
void EuclideanProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer& m)         { process (m, b.getNumSamples(), false); }
void EuclideanProcessor::processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer& m)  { process (m, b.getNumSamples(), true); }
void EuclideanProcessor::processBlockBypassed (juce::AudioBuffer<double>& b, juce::MidiBuffer& m) { process (m, b.getNumSamples(), true); }

// Every pending note off, now (at the block's first sample).
void EuclideanProcessor::flushAll (juce::MidiBuffer& midi)
{
    for (int i = 0; i < numPending; ++i)
        midi.addEvent (juce::MidiMessage::noteOff (kOutChannel, pending[(size_t) i].pitch), 0);
    numPending = 0;
}

void EuclideanProcessor::addPending (long long at, int pitch, juce::MidiBuffer& midi)
{
    if (numPending >= kMaxPending)   // never in practice; never leave a note hanging
    {
        midi.addEvent (juce::MidiMessage::noteOff (kOutChannel, pitch), juce::jmax (0, blockLength - 1));
        return;
    }
    pending[(size_t) numPending++] = { at, pitch };
}

// One of the script's notes: the note on at its beat in this block, the note off at its own beat (this block or later).
void EuclideanProcessor::Collector::note (int, double beat, int pitch, int velocity, double offBeat)
{
    auto& p = *owner;
    const int last = juce::jmax (0, p.blockLength - 1);
    const int on = juce::jlimit (0, last, (int) std::llround ((beat - p.blockStartBeat) * p.samplesPerBeat));
    const long long onAbs = p.blockStart + on;
    const long long offAbs = juce::jmax (onAbs + 1, p.blockStart + std::llround ((offBeat - p.blockStartBeat) * p.samplesPerBeat));
    if (p.numOut < (int) p.outNotes.size()) p.outNotes[(size_t) p.numOut++] = { on, true, pitch, velocity };
    if (offAbs < p.blockStart + p.blockLength && p.numOut < (int) p.outNotes.size())
        p.outNotes[(size_t) p.numOut++] = { (int) (offAbs - p.blockStart), false, pitch, 0 };
    else
        p.addPending (offAbs, pitch, *p.blockMidi);
}

void EuclideanProcessor::process (juce::MidiBuffer& midi, int numSamples, bool bypassed)
{
    numSamples = juce::jmax (0, numSamples);
    auto& out = outBuf;
    out.clear();
    blockMidi = &out;
    blockLength = numSamples;

    if (flushRequested.exchange (false)) flushAll (out);

    for (int i = 0; i < euclid::kNumControls; ++i) values[(size_t) i] = raw[(size_t) i]->load();
    engine.setParams (euclid::paramsFrom (values.data()));

    // Reset Mutations: on when pressed; it springs back to off by itself (a momentary button, as in Scripter).
    const bool resetOn = values[euclid::kResetIndex] >= 0.5f;
    if (resetOn && ! resetWasOn)
    {
        engine.resetAllMutations();
        triggerAsyncUpdate();
    }
    resetWasOn = resetOn;

    if (bypassed)
    {
        // Incoming MIDI passes untouched; every pending note off goes out; the engine starts afresh on return.
        flushAll (out);
        for (const auto meta : midi) out.addEvent (meta.getMessage(), meta.samplePosition);
        engine.process ({}, collector);
        midi.swapWith (out);
        blockStart += numSamples;
        return;
    }

    // Incoming MIDI: a note resets the mutations (HandleMIDI in the script); nothing passes through.
    for (const auto meta : midi)
        if (meta.getMessage().isNoteOn()) engine.resetAllMutations();

    euclid::Timing timing;
    double bpm = 0.0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            const auto ppq = pos->getPpqPosition();
            const auto tempo = pos->getBpm();
            if (pos->getIsPlaying() && ppq.hasValue() && tempo.hasValue() && *tempo > 0.0)
            {
                bpm = *tempo;
                timing.playing = true;
                timing.blockStartBeat = *ppq + 1.0;   // Scripter counts beats from 1 (bar 1 = beat 1)
                timing.blockEndBeat = timing.blockStartBeat + (double) numSamples * bpm / (60.0 * sampleRate);
            }
        }

    if (! timing.playing)
    {
        flushAll (out);                 // transport stopped: nothing left sounding
        engine.process (timing, collector);
    }
    else
    {
        blockStartBeat = timing.blockStartBeat;
        samplesPerBeat = sampleRate * 60.0 / bpm;
        numOut = 0;

        // Note offs from earlier blocks that fall in this one.
        const long long end = blockStart + numSamples;
        for (int i = 0; i < numPending;)
        {
            if (pending[(size_t) i].at < end)
            {
                if (numOut < (int) outNotes.size())
                    outNotes[(size_t) numOut++] = { (int) juce::jmax (0LL, pending[(size_t) i].at - blockStart), false, pending[(size_t) i].pitch, 0 };
                pending[(size_t) i] = pending[(size_t) --numPending];
            }
            else ++i;
        }

        engine.process (timing, collector);

        // In time order; at the same sample, note offs before note ons (a 100% gate ends exactly as the next note starts).
        for (int i = 1; i < numOut; ++i)
        {
            const auto x = outNotes[(size_t) i];
            int j = i - 1;
            auto before = [] (const OutNote& a, const OutNote& b) { return a.sample < b.sample || (a.sample == b.sample && ! a.on && b.on); };
            while (j >= 0 && before (x, outNotes[(size_t) j])) { outNotes[(size_t) j + 1] = outNotes[(size_t) j]; --j; }
            outNotes[(size_t) j + 1] = x;
        }
        for (int i = 0; i < numOut; ++i)
        {
            const auto& n = outNotes[(size_t) i];
            if (n.on) out.addEvent (juce::MidiMessage::noteOn (kOutChannel, n.pitch, (juce::uint8) juce::jlimit (1, 127, n.velocity)), n.sample);
            else      out.addEvent (juce::MidiMessage::noteOff (kOutChannel, n.pitch), n.sample);
        }
    }

    midi.swapWith (out);
    blockStart += numSamples;
}

// The Reset Mutations button springs back to off (on the message thread).
void EuclideanProcessor::handleAsyncUpdate()
{
    if (auto* p = apvts.getParameter (euclid::controls()[euclid::kResetIndex].id))
        if (p->getValue() >= 0.5f) p->setValueNotifyingHost (0.0f);
}

void EuclideanProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    if (auto xml = state.createXml())
    {
        xml->setAttribute ("pluginVersion", JucePlugin_VersionString);
        copyXmlToBinary (*xml, destData);
    }
}

void EuclideanProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            // Reset Mutations is a momentary button: a project never opens with it held.
            if (auto* p = apvts.getParameter (euclid::controls()[euclid::kResetIndex].id)) p->setValueNotifyingHost (0.0f);
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new EuclideanProcessor(); }
