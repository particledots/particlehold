#include "Controls.h"
#include <PhFontData.h>

using namespace PhStyle;

// ------------------------------------------------------------------------------------------------ fonts

namespace
{
    juce::Typeface::Ptr load (const char* data, int size) { return juce::Typeface::createSystemTypefaceFor (data, (size_t) size); }
    struct Faces
    {
        juce::Typeface::Ptr regular = load (PhFontData::SpaceGroteskRegular_ttf, PhFontData::SpaceGroteskRegular_ttfSize);
        juce::Typeface::Ptr title   = load (PhFontData::MarcellusRegular_ttf, PhFontData::MarcellusRegular_ttfSize);
    };
    Faces& faces() { static Faces f; return f; }

    juce::Font make (juce::Typeface::Ptr face, float size, float spacing)
    {
        // If a font could not be read for any reason, fall back to the system font rather than draw nothing.
        juce::FontOptions o = face != nullptr ? juce::FontOptions (face) : juce::FontOptions();
        juce::Font f (o.withPointHeight (size));
        if (spacing > 0.0f) f = f.withExtraKerningFactor (spacing / f.getHeight());
        return f;
    }
}

juce::Font PhStyle::font (float size, float spacing) { return make (faces().regular, size, spacing); }
juce::Font PhStyle::titleFont()                      { return make (faces().title, titleSize, 8.0f); }

// ------------------------------------------------------------------------------------------------ look

PhLookAndFeel::PhLookAndFeel()
{
    setColour (juce::PopupMenu::backgroundColourId, menu());
    setColour (juce::PopupMenu::textColourId, text());
    setColour (juce::PopupMenu::highlightedBackgroundColourId, lampFill());
    setColour (juce::PopupMenu::highlightedTextColourId, text());
    setColour (juce::ComboBox::textColourId, juce::Colours::transparentBlack);   // drawComboBox draws the text
    setColour (juce::Label::textColourId, text());
}

// A black skirt with a cream cap and a dark pointer line. The gold range arc is part of the panel's fixed artwork. The
// slider's bounds are the arc's square (62 x 62 units).
void PhLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& slider)
{
    const auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
    const float u = juce::jmin (r.getWidth(), r.getHeight()) / 62.0f;
    const auto c = r.getCentre();
    auto disc = [&] (float radius, juce::Colour fill, juce::Colour line, float lw)
    {
        g.setColour (shade (slider, fill));
        g.fillEllipse (c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f);
        g.setColour (shade (slider, line));
        g.drawEllipse (c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f, lw);
    };
    disc (22.0f * u, skirt(), skirtLine(), 1.2f * u);
    disc (16.0f * u, cap(), capLine(), 0.8f * u);

    const float a = start + pos * (end - start);
    const float sx = std::sin (a), sy = -std::cos (a);
    juce::Path p;
    p.startNewSubPath (c.x + 5.0f * u * sx, c.y + 5.0f * u * sy);
    p.lineTo (c.x + 15.0f * u * sx, c.y + 15.0f * u * sy);
    g.setColour (shade (slider, pointer()));
    g.strokePath (p, juce::PathStrokeType (2.0f * u, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

// The random slider: a gold slot with a cream cap (the tick marks are part of the panel's fixed artwork).
void PhLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider::SliderStyle, juce::Slider&)
{
    const float cx = (float) x + (float) w * 0.5f, top = (float) y, bottom = (float) (y + h);
    g.setColour (gold());
    g.drawRoundedRectangle (cx - 9.0f, top - 6.0f, 18.0f, bottom - top + 12.0f, 4.0f, 0.9f);
    g.setColour (skirtLine());
    g.fillRect (cx - 1.0f, top, 2.0f, bottom - top);
    g.setColour (cap());
    g.fillRoundedRectangle (cx - 13.0f, pos - 6.0f, 26.0f, 12.0f, 3.0f);
    g.setColour (capLine());
    g.drawRoundedRectangle (cx - 13.0f, pos - 6.0f, 26.0f, 12.0f, 3.0f, 0.8f);
    g.setColour (pointer());
    g.fillRect (cx - 10.0f, pos - 0.8f, 20.0f, 1.6f);
}

// An output's switch: a lamp (lit = on) with its name.
void PhLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool, bool)
{
    const bool on = b.getToggleState();
    const float cy = (float) b.getHeight() * 0.5f;
    drawLamp (g, 9.0f, cy, on ? 1.0f : 0.0f, on ? 3.2f : 3.0f);
    textIn (g, b.getButtonText(), font (11.0f, 1.5f), 20.0f, cy + 4.0f, on ? text() : soft(),
            juce::Justification::centredLeft, (float) b.getWidth() - 22.0f);
}

juce::String PhLookAndFeel::closedText (const juce::String& choice, int boxWidth)
{
    const auto full = choice.toUpperCase();
    if (widthOf (full, comboFont()) <= comboTextRoom (boxWidth) || ! choice.startsWith ("CC ")) return full;
    return choice.upToFirstOccurrenceOf (" ", false, false) + " " + choice.fromFirstOccurrenceOf (" ", false, false).upToFirstOccurrenceOf (" ", false, false);
}

void PhLookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) w, (float) h).reduced (0.5f);
    g.setColour (shade (box, gold()));
    g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 0.8f);
    juce::Path chevron;
    const float cx = (float) w - 13.0f, cy = (float) h * 0.5f;
    chevron.startNewSubPath (cx - 4.0f, cy - 2.5f);
    chevron.lineTo (cx, cy + 2.5f);
    chevron.lineTo (cx + 4.0f, cy - 2.5f);
    g.strokePath (chevron, juce::PathStrokeType (0.9f));
    textIn (g, closedText (box.getText(), w), comboFont(), ((float) w - 14.0f) * 0.5f, cy + 4.0f, shade (box, text()),
            juce::Justification::centred, comboTextRoom (w));
}

void PhLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBorderSize (juce::BorderSize<int> (0));
    label.setBounds (0, 0, box.getWidth() - 14, box.getHeight());
    label.setFont (comboFont());
}
