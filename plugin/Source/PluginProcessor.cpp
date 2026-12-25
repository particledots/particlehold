#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Presets.h"

ParticleholdProcessor::ParticleholdProcessor()
    : AudioProcessor (BusesProperties()),   // a MIDI effect: no audio buses
      apvts (*this, nullptr, "particlehold", PhParams::createLayout())
{
    manualParam = apvts.getRawParameterValue (PhParams::trigger);
    events.reserve (4096);
    out.ensureSize (65536);
    // Each copy of the plugin gets its own noise. (The check program alone uses fixed dice, so that its answers are the
    // same on every run; the plugin itself is never built that way.)
   #if defined (PARTICLEHOLD_FIXED_SEED)
    engine.setSeed (PARTICLEHOLD_FIXED_SEED);
   #else
    engine.setSeed ((std::uint64_t) juce::Random::getSystemRandom().nextInt64() ^ (std::uint64_t) juce::Time::getHighResolutionTicks());
   #endif
    engine.prepare (48000.0);
    engine.randomSection().getLoop (keptLoop);
    presetSeen = presetNow();
    apvts.addParameterListener (PhParams::preset, this);
}

ParticleholdProcessor::~ParticleholdProcessor()
{
    apvts.removeParameterListener (PhParams::preset, this);
    cancelPendingUpdate();
}

void ParticleholdProcessor::parameterChanged (const juce::String&, float value)
{
    const int now = juce::roundToInt (value);
    if (opening.load() || presetSeen.exchange (now) == now) return;
    if (juce::MessageManager::existsAndIsCurrentThread()) loadPreset();
    else triggerAsyncUpdate();                               // automation: the controls are moved from the message thread
}

void ParticleholdProcessor::loadPreset() { PhPresets::load (apvts, presetNow()); }

bool ParticleholdProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet().isDisabled() && layouts.getMainInputChannelSet().isDisabled();
}

// Logic may call these when it stops, resets or rebuilds the plugin. A MIDI effect cannot send MIDI from here, so the
// next block starts by sending everything to rest (0 V sent, the Clock gate ended).
void ParticleholdProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate);      // at rest, everything sent afresh
    out.ensureSize (65536);
    pendingRest = true;
}
void ParticleholdProcessor::releaseResources() { pendingRest = true; }
void ParticleholdProcessor::reset()            { pendingRest = true; }

void ParticleholdProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& m)          { process (m, b.getNumSamples()); }
void ParticleholdProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer& m)         { process (m, b.getNumSamples()); }
void ParticleholdProcessor::processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer& m)  { processBypassed (m, b.getNumSamples()); }
void ParticleholdProcessor::processBlockBypassed (juce::AudioBuffer<double>& b, juce::MidiBuffer& m) { processBypassed (m, b.getNumSamples()); }

// The whole MIDI path. Every incoming event passes on unchanged at its own sample; notes, controllers, pitch bend and
// aftertouch are also read (velocity 0 counts as a release; All Notes Off / All Sound Off release that channel's keys).
// The engine adds its MIDI.
void ParticleholdProcessor::process (juce::MidiBuffer& midi, int numSamples)
{
    const double now = clock();
    if (lastCall >= 0.0 && now - lastCall > kGapMs) pendingRest = true;
    lastCall = now;
    wasBypassed = false;

    if (pendingRest.exchange (false)) engine.panic();
    particlehold::Transport transport;   // for the random section's Logic tempo; not playing if Logic says nothing
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            const bool playing = pos->getIsPlaying();
            if (wasPlaying && ! playing) engine.panic();   // transport stop: rest at the first stopped block
            wasPlaying = playing;
            transport.playing = playing;
            if (const auto bpm = pos->getBpm()) transport.bpm = *bpm;
            if (const auto ppq = pos->getPpqPosition()) { transport.ppq = *ppq; transport.hasPpq = true; }
            if (const auto loop = pos->getLoopPoints())
            {
                transport.looping = pos->getIsLooping();
                transport.loopStart = loop->ppqStart;
                transport.loopEnd = loop->ppqEnd;
            }
        }

    engine.setTransport (transport);
    auto settings = PhParams::read (apvts);
    settings.random.taps = taps.load();
    engine.setSettings (settings);
    {
        const juce::SpinLock::ScopedTryLockType lock (keepLock);
        if (lock.isLocked() && keptLoaded)
        {
            engine.randomSection().setLoop (keptLoop);
            engine.randomSection().setHeldSlider (keptHeld);
            keptLoaded = false;
        }
    }

    using IE = particlehold::InputEvent;
    out.clear();
    events.clear();
    const int last = juce::jmax (0, numSamples - 1);
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        const int at = juce::jlimit (0, last, meta.samplePosition);
        out.addEvent (m, at);
        if (events.size() >= 4000) continue;
        const auto ch = (std::uint8_t) juce::jlimit (0, 15, m.getChannel() - 1);
        if (m.isNoteOn())
            events.push_back ({ at, IE::noteOn, ch, (std::uint8_t) m.getNoteNumber(), (int) m.getVelocity() });
        else if (m.isNoteOff())   // includes velocity 0
            events.push_back ({ at, IE::noteOff, ch, (std::uint8_t) m.getNoteNumber(), 0 });
        else if (m.isAllNotesOff() || m.isAllSoundOff())
            events.push_back ({ at, IE::allNotesOff, ch, 0, 0 });
        else if (m.isController())
            events.push_back ({ at, IE::controller, ch, (std::uint8_t) m.getControllerNumber(), m.getControllerValue() });
        else if (m.isPitchWheel())
            events.push_back ({ at, IE::pitchBend, ch, 0, m.getPitchWheelValue() });
        else if (m.isChannelPressure())
            events.push_back ({ at, IE::pressure, ch, 0, m.getChannelPressureValue() });
        else if (m.isAftertouch())   // polyphonic aftertouch counts as aftertouch too (the latest of either)
            events.push_back ({ at, IE::pressure, ch, 0, m.getAfterTouchValue() });
    }

    sink.out = &out;
    sink.last = last;
    engine.render (numSamples, events.data(), (int) events.size(), manualParam->load() >= 0.5f, sink);
    midi.swapWith (out);
    publish();
}

// Bypassed: incoming MIDI passes untouched and nothing is read. Everything goes to rest once (0 V sent, the Clock gate
// ended) and stays there until the bypass is lifted.
void ParticleholdProcessor::processBypassed (juce::MidiBuffer& midi, int numSamples)
{
    lastCall = clock();
    if (! wasBypassed) engine.panic();
    wasBypassed = true;
    pendingRest = false;
    auto settings = PhParams::read (apvts);
    settings.random.taps = taps.load();
    engine.setSettings (settings);
    sink.out = &midi;
    sink.last = juce::jmax (0, numSamples - 1);
    engine.flushOnly (numSamples, sink);
    publish();
}

void ParticleholdProcessor::publish()
{
    display.output.store ((float) engine.output());
    display.input.store ((float) engine.input());
    display.gate.store (engine.gate());
    display.tracking.store (engine.tracking());
    display.gliding.store (engine.gliding());
    display.rectified.store (engine.rectified());
    display.edges.store (engine.edges());
    for (int i = 0; i < particlehold::kNumSmoothOutputs; ++i) display.sent[i].store (engine.ccStream().lastSent (i));
    display.pulseOn.store (engine.pulses().isOn (particlehold::kClockIndex));
    display.pulseStarts.store (engine.pulses().starts (particlehold::kClockIndex));

    // New scope points (at most the last kScope).
    const auto made = engine.scopeCount();
    auto from = display.scopeCount.load();
    if (made > from + (unsigned long long) ParticleholdDisplay::kScope) from = made - (unsigned long long) ParticleholdDisplay::kScope;
    for (auto k = from; k < made; ++k)
    {
        const auto& p = engine.scopePoint (k);
        const auto slot = (size_t) (k % (unsigned long long) ParticleholdDisplay::kScope);
        display.scopeIn[slot].store (p.input);
        display.scopeOut[slot].store (p.output);
        display.scopeEdge[slot].store (p.edge);
    }
    display.scopeCount.store (made);

    const auto& random = engine.randomSection();
    display.randomOutput.store ((float) random.output());
    display.randomCv.store ((float) random.cvNow());
    display.randomRunning.store (random.running());
    display.randomAsleep.store (random.asleep());
    display.randomLocked.store (random.locked());
    display.randomGliding.store (random.gliding());
    display.randomBeats.store (random.beats());
    display.randomClockOn.store (random.clockOut().isOn());
    display.randomSent.store (random.ccStream().lastSent (0));
    const auto randomMade = random.scopeCount();
    auto randomFrom = display.randomScopeCount.load();
    if (randomMade > randomFrom + (unsigned long long) ParticleholdDisplay::kScope) randomFrom = randomMade - (unsigned long long) ParticleholdDisplay::kScope;
    for (auto k = randomFrom; k < randomMade; ++k)
    {
        const auto& p = random.scopePoint (k);
        const auto slot = (size_t) (k % (unsigned long long) ParticleholdDisplay::kScope);
        display.randomScope[slot].store (p.output);
        display.randomTick[slot].store (p.beat ? 2 : (p.pulse ? 1 : 0));
    }
    display.randomScopeCount.store (randomMade);
    {
        const juce::SpinLock::ScopedTryLockType lock (keepLock);
        if (lock.isLocked() && ! keptLoaded)
        {
            random.getLoop (keptLoop);
            keptHeld = random.heldSlider();
            display.randomHeld.store ((float) keptHeld);
        }
    }
    display.blocks.fetch_add (1);
}

void ParticleholdProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    if (auto xml = state.createXml())
    {
        xml->setAttribute ("pluginVersion", JucePlugin_VersionString);
        {
            const juce::SpinLock::ScopedLockType lock (keepLock);
            juce::StringArray steps;
            for (float v : keptLoop) steps.add (juce::String (v, 6));
            xml->setAttribute ("randomLoop", steps.joinIntoString (" "));
            xml->setAttribute ("randomHeld", keptHeld);
        }
        copyXmlToBinary (*xml, destData);
    }
}

void ParticleholdProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            cancelPendingUpdate();
            opening = true;                                  // the saved settings, not the preset they once came from
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            presetSeen = presetNow();
            opening = false;
            // The Trigger button is a momentary button: a project never opens with it held.
            if (auto* p = apvts.getParameter (PhParams::trigger)) p->setValueNotifyingHost (0.0f);
            // 0.3.0 and later: the loop and the held slider (older projects have neither).
            const auto steps = juce::StringArray::fromTokens (xml->getStringAttribute ("randomLoop"), " ", "");
            if (steps.size() == particlehold::kLoopSize)
            {
                const juce::SpinLock::ScopedLockType lock (keepLock);
                for (int i = 0; i < particlehold::kLoopSize; ++i) keptLoop[i] = juce::jlimit (-1.0f, 1.0f, steps[i].getFloatValue());
                keptHeld = juce::jlimit (0.0, 1.0, xml->getDoubleAttribute ("randomHeld"));
                display.randomHeld.store ((float) keptHeld);
                keptLoaded = true;
            }
        }
}

juce::AudioProcessorEditor* ParticleholdProcessor::createEditor() { return new ParticleholdEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ParticleholdProcessor(); }
