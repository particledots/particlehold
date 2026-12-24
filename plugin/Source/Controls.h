// The fonts and the look of knobs, menus and output switches, taken from Anamnesis 0.3.1's Controls.

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Style.h"

class PhLookAndFeel : public juce::LookAndFeel_V4
{
public:
    PhLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float lo, float hi, juce::Slider::SliderStyle, juce::Slider&) override;
    int getSliderThumbRadius (juce::Slider&) override { return 7; }
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return comboFont(); }
    juce::Font getPopupMenuFont() override { return PhStyle::font (13.0f); }

    static juce::Font comboFont() { return PhStyle::font (11.0f, 0.8f); }
    static float comboTextRoom (int boxWidth) { return (float) boxWidth - 22.0f; }
    // The text a closed menu shows: its choice in capitals; a controller's long name is left to the line under the box.
    static juce::String closedText (const juce::String& choice, int boxWidth);
};
