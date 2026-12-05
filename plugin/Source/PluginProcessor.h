// What Logic sees: a MIDI effect (AU type aumi) with no audio and (milestone 1) no panel of its own, so Logic shows
// its generic controls. Each block it tells the engine where the playhead is, in Scripter's beats (bar 1 = beat 1),
// and turns the engine's notes into MIDI at the exact samples: the note on at its beat, the note off at its own beat,
// in this block or a later one. Notes go out on channel 1, as Scripter's NoteOn does.
//
// Like the script: a note played into the plugin resets the mutations, and incoming MIDI does not pass through (the
// script's HandleMIDI never calls send()).
//
// Never leaves a note hanging: transport stop, bypass, reset and Logic rebuilding the plugin send every pending
// note off at once.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <euclid/Controls.h>
#include <euclid/Engine.h>
#include "Parameters.h"

#include <array>
#include <atomic>

class EuclideanProcessor final : public juce::AudioProcessor,
                                 private juce::AsyncUpdater
{
public:
    EuclideanProcessor();
    ~EuclideanProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }   // milestone 1: Logic's generic controls

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return true; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getValueTreeState() { return apvts; }

    // For the checks.
    const euclid::Engine& getEngine() const { return engine; }
    void setSeed (std::uint32_t seed) { rng = euclid::Mulberry32 (seed); }
    int pendingNoteOffs() const { return numPending; }
    void releaseResetButtonNow() { handleUpdateNowIfNeeded(); }

    static constexpr int kOutChannel = 1;
    static constexpr int kMaxPending = 512;

private:
    struct PendingOff { long long at; int pitch; };
    struct OutNote { int sample; bool on; int pitch; int velocity; };

    struct Collector final : euclid::NoteSink
    {
        EuclideanProcessor* owner = nullptr;
        void note (int voice, double beat, int pitch, int velocity, double offBeat) override;
    };

    void process (juce::MidiBuffer& midi, int numSamples, bool bypassed);
    void flushAll (juce::MidiBuffer& midi);
    void addPending (long long at, int pitch, juce::MidiBuffer& midi);
    void handleAsyncUpdate() override;

    juce::AudioProcessorValueTreeState apvts;
    std::array<std::atomic<float>*, euclid::kNumControls> raw {};
    std::array<float, euclid::kNumControls> values {};

    euclid::Mulberry32 rng;
    euclid::Engine engine;
    Collector collector;

    // The block being worked on (audio thread only).
    double sampleRate = 48000.0;
    long long blockStart = 0;          // samples since the plugin was made
    int blockLength = 0;
    double blockStartBeat = 0.0, samplesPerBeat = 24000.0;
    juce::MidiBuffer outBuf;
    juce::MidiBuffer* blockMidi = nullptr;
    std::array<OutNote, 4 * kMaxPending> outNotes {};
    int numOut = 0;

    std::array<PendingOff, kMaxPending> pending {};
    int numPending = 0;
    std::atomic<bool> flushRequested { false };
    bool resetWasOn = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EuclideanProcessor)
};
