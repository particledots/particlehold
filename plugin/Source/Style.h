// Tyche RVG's look, 0.2.0 (approved 2026-12-03; widened for the random section in 0.3.0, approved 2026-12-24): the particledots "gold sections" look, taken from Anamnesis 0.3.1.
// Black panel, gold hairline frames and flow lines, cream knob caps in gold range arcs, spaced capitals, the title in
// Marcellus between two ornament lines, and blue lamps as the only colour (meaning on or chosen).

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace PhStyle
{
    inline juce::Colour panel()     { return juce::Colour (0xFF0B0B0C); }
    inline juce::Colour gold()      { return juce::Colour (0xFFB08D57); }   // frames, lines, outlines
    inline juce::Colour goldText()  { return juce::Colour (0xFFD4B27A); }   // the title, section and row titles
    inline juce::Colour text()      { return juce::Colour (0xFFE8E1D0); }   // labels, chosen settings, the output trace
    inline juce::Colour soft()      { return juce::Colour (0xFFB5AC98); }   // labels of switches that are off
    inline juce::Colour muted()     { return juce::Colour (0xFFA39886); }   // values, choices not chosen
    inline juce::Colour faint()     { return juce::Colour (0xFF5E574B); }
    inline juce::Colour wave()      { return juce::Colour (0xFFE8E1D0).withAlpha (0.16f); }   // the input on the scope
    inline juce::Colour lamp()      { return juce::Colour (0xFF4C9BFF); }   // lit lamps
    inline juce::Colour lampFill()  { return juce::Colour (0xFF1B3A66); }   // the lit Trigger button
    inline juce::Colour skirt()     { return juce::Colour (0xFF121212); }
    inline juce::Colour skirtLine() { return juce::Colour (0xFF2E2A22); }
    inline juce::Colour cap()       { return juce::Colour (0xFFE9E2D2); }
    inline juce::Colour capLine()   { return juce::Colour (0xFFBFB6A2); }
    inline juce::Colour pointer()   { return juce::Colour (0xFF161514); }
    inline juce::Colour menu()      { return juce::Colour (0xFF16161A); }

    inline constexpr float dimAlpha = 0.38f;        // a control that does nothing at the moment (Source CC)

    // Dim controls are drawn in dimmed colours, not with Component::setAlpha, which draws through a costly extra layer.
    inline void setDim (juce::Component& c, bool dim)
    {
        if ((bool) c.getProperties().getWithDefault ("dim", false) == dim) return;
        c.getProperties().set ("dim", dim);
        c.repaint();
    }
    inline juce::Colour shade (const juce::Component& c, juce::Colour colour)
    {
        return (bool) c.getProperties().getWithDefault ("dim", false) ? panel().interpolatedWith (colour, dimAlpha) : colour;
    }

    // The title is centred at x = 660 and must stay between titleLeft and titleRight at every window size (inside the
    // two gold ornament lines; checked by particleholdCheck, also in the drawn pixels).
    inline const char* const titleString = "TYCHE RVG";
    inline constexpr float titleLeft = 552.0f, titleRight = 768.0f, titleSize = 25.0f, titleBaseline = 34.0f;
    inline constexpr float ornamentLeftEnd = 545.0f, ornamentRightStart = 775.0f;

    // Space Grotesk (built in, so every Mac and the check measure the same). spacing = extra letter spacing in units.
    juce::Font font (float size, float spacing = 0.0f);
    juce::Font titleFont();                          // Marcellus (built in)

    inline float widthOf (const juce::String& s, const juce::Font& f)
    {
        juce::GlyphArrangement ga;
        ga.addLineOfText (f, s, 0.0f, 0.0f);
        return ga.getBoundingBox (0, -1, true).getWidth();
    }

    // Every text on the panel is drawn through textIn with the room it has; the check program collects them and fails
    // if any is wider than its room.
    struct TextFit { juce::String text; float width, room; };
    inline std::vector<TextFit>* fitLog = nullptr;   // set by the check program only

    // Text centred on x (or starting / ending at x), with y as its baseline, like the draft's SVG text.
    inline void textIn (juce::Graphics& g, const juce::String& s, const juce::Font& f, float x, float y, juce::Colour c,
                        juce::Justification just, float room)
    {
        if (fitLog != nullptr) fitLog->push_back ({ s, widthOf (s, f), room });
        g.setColour (c);
        g.setFont (f);
        const float asc = f.getAscent(), h = f.getHeight(), w = 600.0f;
        juce::Rectangle<float> r;
        if (just == juce::Justification::centredLeft)       r = { x, y - asc, w, h };
        else if (just == juce::Justification::centredRight) r = { x - w, y - asc, w, h };
        else                                                r = { x - w * 0.5f, y - asc, w, h };
        g.drawText (s, r, just, false);
    }

    // A lamp: lit = blue with a soft halo (level sets how brightly); level 0 = a thin ring.
    inline void drawLamp (juce::Graphics& g, float cx, float cy, float level, float r = 3.2f)
    {
        if (level > 0.0f)
        {
            level = juce::jmin (1.0f, level);
            g.setColour (lamp().withAlpha (0.22f * level));
            g.fillEllipse (cx - r * 2.2f, cy - r * 2.2f, r * 4.4f, r * 4.4f);
            g.setColour (lamp().withAlpha (0.15f + 0.85f * level));
            g.fillEllipse (cx - r, cy - r, r * 2.0f, r * 2.0f);
        }
        else
        {
            g.setColour (muted());
            g.drawEllipse (cx - r + 0.3f, cy - r + 0.3f, r * 2.0f - 0.6f, r * 2.0f - 0.6f, 0.9f);
        }
    }
}
