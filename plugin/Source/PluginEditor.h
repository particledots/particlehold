// The Tyche RVG panel, laid out at 1320 x 600 units: the left 780 as in 0.2.0 (approved 2026-12-03, the gold "sections"
// look), the random section to its right (0.3.0, approved 2026-12-24; in 0.4.0 Hold follows, Count legato and Slew down), scaled to the window (80% to 200%, proportions locked).
//   top:     PARTICLEDOTS, the title, the MIDI out channel;
//   OUTPUT:  the scope (the last 4 s: the input faint, the output cream, a gold ring at each sample moment); the
//            present value with its + and - lamps (brighter further from 0 V), "holding / tracking / gliding" and the
//            clock and track lamps;
//   INPUT:   Source, Source CC, Level, Rectifier;     HOLD: Mode, Slew;
//   CLOCK:   Clock, Rate, Range, Trigger;             OUTPUTS: the three switches, numbers, bars, lamps, Send as.
//   right:   RANDOM (its last 4 s, the Random clock's pulses as ticks, the present value), ALGORITHM (the six, the
//            slider, the three-way toggle, Lock), CV, TEMPO (Logic, Tap, S&H clock, the beat), RANDOM OUTPUTS.
// Gold flow lines: Input and Clock into Hold, Hold to the scope and to the Signal output, Clock to the Clock output.
//
// Drawing is split in two (as Anamnesis): the fixed artwork is a child component drawn once into a stored picture;
// 30 times a second only the live areas are redrawn.

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "Controls.h"
#include "TapTempo.h"

// The scope: the last 4 seconds of the input and the output.
class ScopeView : public juce::Component, private juce::Timer
{
public:
    explicit ScopeView (ParticleholdProcessor& p);
    ~ScopeView() override { stopTimer(); }
    void paint (juce::Graphics&) override;

    static constexpr int kWidth = 540, kHeight = 162, kPoints = 400;   // 400 points of 10 ms = 4 s
    float yOf (float value) const { return 154.0f - value * 128.0f; }   // 0..1 to the drawing
    // For the checks: the newest point drawn (x < 0: nothing yet).
    juce::Point<float> newest() const;
    void refresh() { timerCallback(); }

private:
    void timerCallback() override;
    ParticleholdProcessor& proc;
    unsigned long long shownCount = ~0ull;
    bool shownRect = false;
};

// The present value: the module's LED (white above 0 V, amber below, brighter further out), the value as a number,
// what it is doing (holding, tracking, gliding), and the clock and track lights.
class NowView : public juce::Component, private juce::Timer
{
public:
    explicit NowView (ParticleholdProcessor& p);
    ~NowView() override { stopTimer(); }
    void paint (juce::Graphics&) override;
    static float volts (float output, bool rectified) { return rectified ? output : (output - 0.5f) * 2.0f; }   // -1 .. +1
    bool clockLit() const { return clockShown; }
    bool trackLit() const { return trackShown; }
    juce::String status() const;
    void refresh() { timerCallback(); }

private:
    void timerCallback() override;
    ParticleholdProcessor& proc;
    float shownOut = -1.0f;
    bool clockShown = false, trackShown = false, rectShown = false, glideShown = false;
    unsigned seenEdges = 0;
    int clockHold = 0;
};

// The round Trigger button: pressed = a clock pulse (in sample and hold a new value; in hold and track it tracks while
// held). Glows while the clock is high.
class TriggerButton : public juce::Component, private juce::Timer
{
public:
    explicit TriggerButton (ParticleholdProcessor& p);
    ~TriggerButton() override { stopTimer(); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void press (bool down);                         // also used by the checks

private:
    void timerCallback() override;
    ParticleholdProcessor& proc;
    juce::RangedAudioParameter* param;
    bool pressed = false, lit = false;
};

// A menu or switch control shown as choices with lamps: a row in a gold pill (Rectifier, Range, Send as) or a list
// (Mode, Clock). The chosen one has a lit blue lamp.
class Segmented : public juce::Component
{
public:
    enum class Kind { Pill, List };
    Segmented (juce::RangedAudioParameter& p, const juce::StringArray& names, Kind kind);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void choose (int index);                        // also used by the checks
    int selected() const { return index; }

private:
    juce::StringArray names;
    Kind kind;
    int index = 0;
    juce::ParameterAttachment attachment;
};

// The Preset menu: choosing the entry already shown loads it again (to undo changes).
class PresetMenu : public juce::ComboBox
{
public:
    void showPopup() override;
    void chosen (int index);                        // also used by the checks
    std::function<void()> onSameAgain;
};

// The level bar of the Signal or Noise output (the value it last sent), drawn from 0 V.
class LevelBar : public juce::Component, private juce::Timer
{
public:
    static constexpr int kRandom = 2;               // the Random output (0 Signal, 1 Noise)
    LevelBar (ParticleholdProcessor& p, int output);
    ~LevelBar() override { stopTimer(); }
    void paint (juce::Graphics&) override;

private:
    void timerCallback() override;
    int sent() const;
    ParticleholdProcessor& proc;
    int output;
    int shownValue = -2;
    bool shownRect = false;
};

// The lights of the three outputs: Signal (white / amber, brighter further from 0 V), Noise (flickers while on),
// Clock (lit while on; a pulse shorter than the panel's refresh still flashes for about 100 ms).
class OutputLights : public juce::Component, private juce::Timer
{
public:
    explicit OutputLights (ParticleholdProcessor& p);
    ~OutputLights() override { stopTimer(); }
    void paint (juce::Graphics&) override;
    static constexpr int kTop = 305, kLeft = 728;   // where the panel puts it
    float level (int k) const { return shown[k]; }   // for the checks: 0 = dark
    void refresh() { timerCallback(); }

private:
    void timerCallback() override;
    ParticleholdProcessor& proc;
    float shown[3] {};
    unsigned seenStarts = 0;
    int hold = 0;
};

// The random section's scope: its last 4 seconds, and under it a tick at each Random clock pulse (tall at each beat).
class RandomScopeView : public juce::Component, private juce::Timer
{
public:
    explicit RandomScopeView (ParticleholdProcessor& p);
    ~RandomScopeView() override { stopTimer(); }
    void paint (juce::Graphics&) override;
    static constexpr int kWidth = 352, kHeight = 162, kPoints = 400;
    float yOf (float value) const { return 120.0f - value * 94.0f; }
    juce::Point<float> newest() const;
    void refresh() { timerCallback(); }

private:
    void timerCallback() override;
    ParticleholdProcessor& proc;
    unsigned long long shownCount = ~0ull;
};

// The random section's present value, what it is doing, and its beat and lock lights.
class RandomNowView : public juce::Component, private juce::Timer
{
public:
    explicit RandomNowView (ParticleholdProcessor& p);
    ~RandomNowView() override { stopTimer(); }
    void paint (juce::Graphics&) override;
    bool beatLit() const { return beatShown; }
    juce::String status() const;
    void refresh() { timerCallback(); }

private:
    void timerCallback() override;
    ParticleholdProcessor& proc;
    float shownOut = -1.0f;
    bool beatShown = false, lockShown = false;
    unsigned seenBeats = 0;
    int beatHold = 0;
    juce::String shownStatus;
};

// The Tap button: two presses set the Tempo control and start the beat. Only while the tempo comes from Tap.
class TapButton : public juce::Component, private juce::Timer
{
public:
    explicit TapButton (ParticleholdProcessor& p);
    ~TapButton() override { stopTimer(); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent& e) override { press ((double) e.eventTime.toMilliseconds()); pressed = true; repaint(); }
    void mouseUp (const juce::MouseEvent&) override     { pressed = false; repaint(); }
    void press (double ms);                         // also used by the checks

private:
    void timerCallback() override;
    ParticleholdProcessor& proc;
    TapTempo tapTempo;
    bool pressed = false, lit = false;
    unsigned seenBeats = 0;
    int hold = 0;
};

// The whole panel at its design size (1320 x 600). The editor below scales it to the window.
class ParticleholdPanel : public juce::Component, private juce::Timer
{
public:
    explicit ParticleholdPanel (ParticleholdProcessor&);
    ~ParticleholdPanel() override;

    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    // For the offline checks: the fixed artwork layer, and the areas redrawn 30 times a second (panel units).
    juce::Component& getBackdrop() { return backdrop; }
    static juce::Array<juce::Rectangle<int>> liveAreas();
    void refreshTexts() { timerCallback(); }

    // For the offline checks: every control and the parameter it moves.
    struct ControlInfo { juce::Component* control; juce::String paramId; };
    std::vector<ControlInfo> controls();
    TriggerButton& getTriggerButton() { return triggerButton; }
    OutputLights& getOutputLights() { return outputLights; }
    ScopeView& getScope() { return scope; }
    NowView& getNow() { return now; }
    Segmented& getModeSwitch() { return modeSwitch; }
    RandomScopeView& getRandomScope() { return randomScope; }
    RandomNowView& getRandomNow() { return randomNow; }
    TapButton& getTapButton() { return tapButton; }
    juce::String sliderLine() const;                // the text under the random slider ("slew 45% . rhythm 45%")
    juce::String cvLine() const;                    // the text under the CV knob ("new steps 100%")
    juce::String labelFor (const char* id) const;   // the text under a knob or switch ("level 100%", "rate 0.45 Hz")

    static constexpr int kWidth = 1320, kHeight = 600;
    static constexpr int kRowY[3] = { 320, 392, 480 };   // Signal, Noise, Clock

private:
    struct Backdrop : public juce::Component
    {
        explicit Backdrop (ParticleholdPanel& p) : owner (p) {}
        void paint (juce::Graphics& g) override { owner.paintBackdrop (g); }
        ParticleholdPanel& owner;
    };

    void timerCallback() override;
    void paintBackdrop (juce::Graphics&);
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    ParticleholdProcessor& proc;
    PhLookAndFeel lnf;
    Backdrop backdrop { *this };

    ScopeView scope;
    juce::ComboBox sourceBox, sourceCcBox, channelBox;
    PresetMenu presetBox;                           // 0.5.0
    juce::Slider levelKnob, slewKnob, rateKnob;
    Segmented rectifySwitch, rangeSwitch, modeSwitch, clockSwitch, sendAs;
    TriggerButton triggerButton;
    NowView now;
    juce::ToggleButton outOn[3];
    LevelBar signalBar, noiseBar;
    OutputLights outputLights;

    // The random section.
    RandomScopeView randomScope;
    RandomNowView randomNow;
    Segmented algorithmList, movesSwitch, lockSwitch, tempoSwitch;
    juce::Slider slewDownKnob;                      // 0.4.0, with the next two
    juce::ComboBox holdFollowsBox;
    Segmented legatoSwitch;
    juce::Slider randomSlider, cvKnob, tempoKnob, offsetKnob, randomLevelKnob;
    juce::ComboBox cvFromBox, cvCcBox, beatBox;
    TapButton tapButton;
    juce::ToggleButton randomOn, randomClockOn;
    LevelBar randomBar;

    std::unique_ptr<SliderAttachment> levelAtt, slewAtt, rateAtt, randomSliderAtt, cvAtt, tempoAtt, offsetAtt, randomLevelAtt, slewDownAtt;
    std::unique_ptr<ComboAttachment> sourceAtt, sourceCcAtt, channelAtt, presetAtt, cvFromAtt, cvCcAtt, beatAtt, holdFollowsAtt;
    std::unique_ptr<ButtonAttachment> outOnAtt[3], randomOnAtt, randomClockOnAtt;
    juce::String shownLabels, shownSliderLine, shownCvLine;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ParticleholdPanel)
};

// The plugin window: resizable between 80% and 200% of the design size, proportions locked. Its size is saved with the
// project as the width of the left 780 units, which is what 0.1.0 and 0.2.0 saved, so older projects open at their scale.
class ParticleholdEditor : public juce::AudioProcessorEditor
{
public:
    explicit ParticleholdEditor (ParticleholdProcessor&);
    ~ParticleholdEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int kWidth = ParticleholdPanel::kWidth, kHeight = ParticleholdPanel::kHeight;
    static constexpr int kMinWidth = 1056, kMaxWidth = 2640;    // 80% and 200%
    static constexpr int kSavedDesignWidth = 780;
    static inline const juce::Identifier widthProperty { "editorWidth" };
    static int savedFromWidth (int width) { return juce::roundToInt ((double) width * kSavedDesignWidth / kWidth); }
    static int widthFromSaved (int saved) { return juce::roundToInt ((double) saved * kWidth / kSavedDesignWidth); }
    static int heightForWidth (int width) { return juce::roundToInt ((double) width * kHeight / kWidth); }

    ParticleholdPanel panel;

private:
    ParticleholdProcessor& proc;
    juce::ComponentBoundsConstrainer constrainer;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ParticleholdEditor)
};
