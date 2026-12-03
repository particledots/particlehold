#include "PluginEditor.h"
#include "Parameters.h"

#include <cmath>

using namespace PhStyle;

namespace
{
    float param (const ParticleholdProcessor& p, const char* id)
    {
        return const_cast<ParticleholdProcessor&> (p).getValueTreeState().getRawParameterValue (id)->load();
    }
    int choice (const ParticleholdProcessor& p, const char* id) { return juce::roundToInt (param (p, id)); }

    juce::String minusSign() { return juce::String::fromUTF8 ("\xe2\x88\x92"); }
    juce::String dots (const char* a, const char* b) { return juce::String (a) + juce::String::fromUTF8 ("  \xc2\xb7  ") + b; }

    void strokeGold (juce::Graphics& g, float x0, float y0, float x1, float y1)
    {
        g.setColour (gold());
        g.drawLine (x0, y0, x1, y1, 0.9f);
    }
    void node (juce::Graphics& g, float x, float y)
    {
        g.setColour (PhStyle::panel());
        g.fillEllipse (x - 2.6f, y - 2.6f, 5.2f, 5.2f);
        g.setColour (gold());
        g.drawEllipse (x - 2.6f, y - 2.6f, 5.2f, 5.2f, 0.9f);
    }
    // A section's frame with its title set into the top line.
    void frame (juce::Graphics& g, float x, float y, float w, float h, const juce::String& title, bool centred)
    {
        g.setColour (gold());
        g.drawRoundedRectangle (x, y, w, h, 10.0f, 0.9f);
        const auto f = font (11.0f, 2.0f);
        const float tw = widthOf (title, f);
        const float tx = centred ? x + w * 0.5f - tw * 0.5f : x + 18.0f;
        g.setColour (PhStyle::panel());
        g.fillRect (tx - 6.0f, y - 5.0f, tw + 12.0f, 10.0f);
        textIn (g, title, f, tx, y + 4.0f, goldText(), juce::Justification::centredLeft, w - 36.0f);
    }
}

// ================================================================================================ scope
ScopeView::ScopeView (ParticleholdProcessor& p) : proc (p)
{
    setInterceptsMouseClicks (false, false);
    startTimerHz (30);
}

void ScopeView::timerCallback()
{
    const auto c = proc.getDisplay().scopeCount.load();
    const bool rect = proc.getDisplay().rectified.load();
    if (c != shownCount || rect != shownRect) { shownCount = c; shownRect = rect; repaint(); }
}

juce::Point<float> ScopeView::newest() const
{
    const auto& d = proc.getDisplay();
    const auto c = d.scopeCount.load();
    if (c == 0) return { -1.0f, -1.0f };
    const auto slot = (size_t) ((c - 1) % (unsigned long long) ParticleholdDisplay::kScope);
    return { (float) kWidth - 10.0f, yOf (d.scopeOut[slot].load()) };
}

// The box, "+" and the legend are part of the panel's fixed artwork; this draws what moves, and the 0 V line.
void ScopeView::paint (juce::Graphics& g)
{
    const auto& d = proc.getDisplay();
    const bool rect = d.rectified.load();
    const float y0 = yOf (rect ? 0.0f : 0.5f);
    {
        juce::RectangleList<float> dashes;
        for (float x = 28.0f; x < (float) kWidth - 10.0f; x += 8.0f) dashes.addWithoutMerging ({ x, y0 - 0.45f, 4.0f, 0.9f });
        g.setColour (gold().withAlpha (0.55f));
        g.fillRectList (dashes);
    }
    textIn (g, "0 V", font (10.0f), 5.0f, y0 + 3.5f, muted(), juce::Justification::centredLeft, 22.0f);
    if (! rect) textIn (g, minusSign(), font (12.0f), 10.0f, yOf (0.0f) + 4.0f, muted(), juce::Justification::centredLeft, 12.0f);

    const auto count = d.scopeCount.load();
    if (count == 0) return;
    const int n = (int) juce::jmin ((unsigned long long) kPoints, count);
    const float step = (float) (kWidth - 38) / (float) (kPoints - 1);
    auto slotOf = [&] (int i) { return (size_t) ((count - (unsigned long long) (n - i)) % (unsigned long long) ParticleholdDisplay::kScope); };
    auto xOf = [&] (int i) { return 28.0f + (float) (kPoints - n + i) * step; };

    // The input, faint: an upright stroke from each point to the next (much lighter to draw than a slanted line).
    juce::RectangleList<float> in;
    for (int i = 1; i < n; ++i)
    {
        const float a = yOf (d.scopeIn[slotOf (i - 1)].load()), b = yOf (d.scopeIn[slotOf (i)].load());
        in.addWithoutMerging ({ xOf (i) - 0.5f, juce::jmin (a, b), 0.8f, juce::jmax (0.8f, std::fabs (b - a)) });
    }
    g.setColour (wave());
    g.fillRectList (in);

    juce::Path outPath;
    for (int i = 0; i < n; ++i)
    {
        const float xi = xOf (i), yo = yOf (d.scopeOut[slotOf (i)].load());
        if (i == 0) outPath.startNewSubPath (xi, yo);
        else        outPath.lineTo (xi, yo);
    }
    g.setColour (PhStyle::text());
    g.strokePath (outPath, juce::PathStrokeType (1.8f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));

    // A gold ring at each sample moment.
    for (int i = 0; i < n; ++i)
    {
        const auto s = slotOf (i);
        if (! d.scopeEdge[s].load()) continue;
        const float x = xOf (i), y = yOf (d.scopeOut[s].load());
        g.setColour (PhStyle::panel());
        g.fillEllipse (x - 3.2f, y - 3.2f, 6.4f, 6.4f);
        g.setColour (goldText());
        g.drawEllipse (x - 3.2f, y - 3.2f, 6.4f, 6.4f, 1.2f);
    }
}

// ================================================================================================ the present value
NowView::NowView (ParticleholdProcessor& p) : proc (p)
{
    setInterceptsMouseClicks (false, false);
    seenEdges = proc.getDisplay().edges.load();
    startTimerHz (30);
}

juce::String NowView::status() const
{
    const auto& d = proc.getDisplay();
    if (d.tracking.load()) return "tracking";
    if (d.gliding.load())  return "gliding";
    return "holding";
}

void NowView::timerCallback()
{
    const auto& d = proc.getDisplay();
    const unsigned e = d.edges.load();
    if (e != seenEdges) { seenEdges = e; clockHold = 3; }
    else if (clockHold > 0) --clockHold;
    const bool clk = d.gate.load() || clockHold > 0;
    const float o = std::round (d.output.load() * 500.0f) / 500.0f;
    const bool tr = d.tracking.load(), rc = d.rectified.load(), gl = d.gliding.load();
    if (clk != clockShown || tr != trackShown || rc != rectShown || gl != glideShown || ! juce::exactlyEqual (o, shownOut))
    {
        clockShown = clk; trackShown = tr; rectShown = rc; glideShown = gl; shownOut = o;
        repaint();
    }
}

// The box, the + and minus signs, the dividing line and the lamp names' places are fixed artwork.
void NowView::paint (juce::Graphics& g)
{
    const auto& d = proc.getDisplay();
    const float v = volts (d.output.load(), d.rectified.load());
    drawLamp (g, 30.0f, 35.0f, v > 0.0f ? v : 0.0f, 7.5f);
    drawLamp (g, 30.0f, 73.0f, v < 0.0f ? -v : 0.0f, 7.5f);
    textIn (g, (v >= 0.0f ? "+" : minusSign()) + juce::String (std::fabs (v), 2), font (24.0f), 108.0f, 56.0f, PhStyle::text(),
            juce::Justification::centred, 100.0f);
    textIn (g, status().toUpperCase(), font (11.0f, 1.8f), 108.0f, 75.0f, muted(), juce::Justification::centred, 100.0f);
    drawLamp (g, 24.0f, 120.0f, clockShown ? 1.0f : 0.0f);
    drawLamp (g, 24.0f, 142.0f, trackShown ? 1.0f : 0.0f);
    textIn (g, "CLOCK", font (11.0f, 1.6f), 38.0f, 124.0f, clockShown ? PhStyle::text() : soft(), juce::Justification::centredLeft, 120.0f);
    textIn (g, "TRACK", font (11.0f, 1.6f), 38.0f, 146.0f, trackShown ? PhStyle::text() : soft(), juce::Justification::centredLeft, 120.0f);
}

// ================================================================================================ Trigger button
TriggerButton::TriggerButton (ParticleholdProcessor& p)
    : proc (p), param (p.getValueTreeState().getParameter (PhParams::trigger))
{
    startTimerHz (30);
}

void TriggerButton::press (bool down)
{
    if (down == pressed) return;
    pressed = down;
    if (down) { param->beginChangeGesture(); param->setValueNotifyingHost (1.0f); }
    else      { param->setValueNotifyingHost (0.0f); param->endChangeGesture(); }
    repaint();
}

void TriggerButton::mouseDown (const juce::MouseEvent&) { press (true); }
void TriggerButton::mouseUp (const juce::MouseEvent&)   { press (false); }

void TriggerButton::timerCallback()
{
    const bool l = proc.getDisplay().gate.load();
    if (l != lit) { lit = l; repaint(); }
}

// A round button, lit blue while the clock is high or the button is held.
void TriggerButton::paint (juce::Graphics& g)
{
    const float cx = (float) getWidth() * 0.5f, cy = (float) getHeight() * 0.5f, r = 19.0f;
    const bool on = lit || pressed;
    if (on)
    {
        g.setColour (lamp().withAlpha (pressed ? 0.28f : 0.16f));
        g.fillEllipse (cx - 25.0f, cy - 25.0f, 50.0f, 50.0f);
    }
    g.setColour (on ? lampFill() : skirt());
    g.fillEllipse (cx - r, cy - r, 2.0f * r, 2.0f * r);
    g.setColour (on ? lamp() : gold());
    g.drawEllipse (cx - r, cy - r, 2.0f * r, 2.0f * r, on ? 1.4f : 1.1f);
}

// ================================================================================================ segmented switch
Segmented::Segmented (juce::RangedAudioParameter& p, const juce::StringArray& n, Kind k)
    : names (n), kind (k), attachment (p, [this] (float v) { index = juce::roundToInt (v); repaint(); })
{
    attachment.sendInitialUpdate();
}

void Segmented::choose (int i)
{
    i = juce::jlimit (0, names.size() - 1, i);
    attachment.setValueAsCompleteGesture ((float) i);
}

void Segmented::mouseDown (const juce::MouseEvent& e)
{
    if (! isEnabled()) return;
    const float where = kind == Kind::List ? (float) e.y / (float) getHeight() : (float) e.x / (float) getWidth();
    choose ((int) (where * (float) names.size()));
}

void Segmented::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const int n = names.size();
    const auto f = font (11.0f, 1.2f);
    if (kind == Kind::List)
    {
        const float rowH = b.getHeight() / (float) n;
        for (int i = 0; i < n; ++i)
        {
            const float cy = rowH * ((float) i + 0.5f);
            const bool on = index == i;
            drawLamp (g, 9.0f, cy, on ? 1.0f : 0.0f, on ? 3.2f : 3.0f);
            textIn (g, names[i], f, 19.0f, cy + 4.0f, on ? PhStyle::text() : muted(), juce::Justification::centredLeft, b.getWidth() - 20.0f);
        }
        return;
    }
    const auto r = b.reduced (0.5f);
    g.setColour (gold());
    g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 0.7f);
    const float cw = r.getWidth() / (float) n;
    for (int i = 1; i < n; ++i) g.fillRect (r.getX() + cw * (float) i - 0.35f, r.getY() + 0.5f, 0.7f, r.getHeight() - 1.0f);
    for (int i = 0; i < n; ++i)
    {
        const bool on = index == i;
        const float cx = r.getX() + cw * ((float) i + 0.5f) + (on ? 4.0f : 0.0f), cy = r.getCentreY();
        textIn (g, names[i], f, cx, cy + 4.0f, on ? PhStyle::text() : muted(), juce::Justification::centred, cw - 18.0f);
        if (on) drawLamp (g, cx - widthOf (names[i], f) * 0.5f - 7.0f, cy, 1.0f, 2.2f);
    }
}

// ================================================================================================ level bar
LevelBar::LevelBar (ParticleholdProcessor& p, int o) : proc (p), output (o)
{
    setInterceptsMouseClicks (false, false);
    startTimerHz (30);
}

void LevelBar::timerCallback()
{
    const int v = proc.getDisplay().sent[output].load();
    const bool rc = proc.getDisplay().rectified.load();
    if (v != shownValue || rc != shownRect) { shownValue = v; shownRect = rc; repaint(); }
}

// A gold hairline track with a cream bar from 0 V to the value last sent.
void LevelBar::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const auto track = b.withSizeKeepingCentre (b.getWidth() - 0.6f, 9.0f);
    const int v = proc.getDisplay().sent[output].load();
    const bool rect = output == particlehold::outSignal && proc.getDisplay().rectified.load();
    const float x = track.getX() + 2.0f, w = track.getWidth() - 4.0f;
    const float zero = rect ? 0.0f : 0.5f;
    g.setColour (gold().withAlpha (0.8f));
    g.drawRoundedRectangle (track, 4.5f, 0.6f);
    if (v >= 0)
    {
        const float x0 = x + w * zero, x1 = x + w * ((float) v / 16383.0f);
        g.setColour (PhStyle::text());
        g.fillRect (juce::Rectangle<float> (juce::jmin (x0, x1), track.getY() + 2.0f, juce::jmax (2.0f, std::fabs (x1 - x0)), 5.0f));
    }
    g.setColour (gold());
    g.fillRect (x + w * zero - 0.4f, b.getY() + 1.0f, 0.8f, b.getHeight() - 2.0f);
}

// ================================================================================================ output lights
OutputLights::OutputLights (ParticleholdProcessor& p) : proc (p)
{
    setInterceptsMouseClicks (false, false);
    seenStarts = proc.getDisplay().pulseStarts.load();
    startTimerHz (30);
}

void OutputLights::timerCallback()
{
    const auto& d = proc.getDisplay();
    auto& vts = proc.getValueTreeState();
    auto on = [&] (const char* id) { return vts.getRawParameterValue (id)->load() >= 0.5f; };
    float now[3] {};
    const bool rect = d.rectified.load();
    const int sig = d.sent[particlehold::outSignal].load(), nz = d.sent[particlehold::outNoise].load();
    if (on (PhParams::signalOn) && sig >= 0)
    {
        const float v = NowView::volts ((float) sig / 16383.0f, rect);
        now[0] = juce::jmax (0.08f, std::fabs (v));
    }
    if (on (PhParams::noiseOn) && nz >= 0) now[1] = juce::jmax (0.15f, std::fabs ((float) nz / 16383.0f - 0.5f) * 2.0f);
    const unsigned st = d.pulseStarts.load();
    if (st != seenStarts) { seenStarts = st; hold = 3; }
    else if (hold > 0) --hold;
    now[2] = d.pulseOn.load() || hold > 0 ? 1.0f : 0.0f;
    now[0] = std::round (now[0] * 20.0f) / 20.0f;
    now[1] = std::round (now[1] * 20.0f) / 20.0f;
    bool changed = false;
    for (int k = 0; k < 3; ++k) changed = changed || ! juce::exactlyEqual (now[k], shown[k]);
    if (changed)
    {
        for (int k = 0; k < 3; ++k) shown[k] = now[k];
        repaint();
    }
}

void OutputLights::paint (juce::Graphics& g)
{
    const float x = 742.0f - (float) kLeft;
    for (int k = 0; k < 3; ++k) drawLamp (g, x, (float) (ParticleholdPanel::kRowY[k] - kTop), shown[k], 4.2f);
}

// ================================================================================================ panel
ParticleholdPanel::ParticleholdPanel (ParticleholdProcessor& p)
    : proc (p), scope (p),
      rectifySwitch (*p.getValueTreeState().getParameter (PhParams::rectify), { "OFF", "ON" }, Segmented::Kind::Pill),
      rangeSwitch (*p.getValueTreeState().getParameter (PhParams::range), { "LOW", "HIGH" }, Segmented::Kind::Pill),
      modeSwitch (*p.getValueTreeState().getParameter (PhParams::mode), { "SAMPLE AND HOLD", "HOLD AND TRACK" }, Segmented::Kind::List),
      clockSwitch (*p.getValueTreeState().getParameter (PhParams::clock), { "INTERNAL", "NOTES", "BUTTON ONLY" }, Segmented::Kind::List),
      sendAs (*p.getValueTreeState().getParameter (PhParams::sendAs), { "CC", "NOTE", "BOTH" }, Segmented::Kind::Pill),
      triggerButton (p), now (p),
      signalBar (p, particlehold::outSignal), noiseBar (p, particlehold::outNoise),
      outputLights (p)
{
    setLookAndFeel (&lnf);
    auto& vts = proc.getValueTreeState();

    // The fixed artwork, drawn once into a stored picture (below everything else).
    backdrop.setBounds (0, 0, kWidth, kHeight);
    backdrop.setInterceptsMouseClicks (false, false);
    backdrop.setBufferedToImage (true);
    addAndMakeVisible (backdrop);

    addAndMakeVisible (scope);
    sourceBox.addItemList (PhParams::sourceNames, 1);
    for (int n = 0; n < 128; ++n) sourceCcBox.addItem (PhParams::ccName (n), n + 1);
    for (int ch = 1; ch <= 16; ++ch) channelBox.addItem (juce::String (ch), ch);
    for (auto* b : { &sourceBox, &sourceCcBox, &channelBox }) addAndMakeVisible (*b);
    sourceAtt   = std::make_unique<ComboAttachment> (vts, PhParams::source, sourceBox);
    sourceCcAtt = std::make_unique<ComboAttachment> (vts, PhParams::sourceCc, sourceCcBox);
    channelAtt  = std::make_unique<ComboAttachment> (vts, PhParams::outChannel, channelBox);

    for (auto* k : { &levelKnob, &slewKnob, &rateKnob })
    {
        k->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k->setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        k->setRotaryParameters (juce::degreesToRadians (225.0f), juce::degreesToRadians (495.0f), true);
        addAndMakeVisible (*k);
    }
    levelKnob.setName (PhParams::level); slewKnob.setName (PhParams::slew); rateKnob.setName (PhParams::rate);
    levelAtt = std::make_unique<SliderAttachment> (vts, PhParams::level, levelKnob);
    slewAtt  = std::make_unique<SliderAttachment> (vts, PhParams::slew, slewKnob);
    rateAtt  = std::make_unique<SliderAttachment> (vts, PhParams::rate, rateKnob);
    levelKnob.setDoubleClickReturnValue (true, 100.0);
    slewKnob.setDoubleClickReturnValue (true, 0.0);
    rateKnob.setDoubleClickReturnValue (true, 50.0);

    for (auto* s : { &rectifySwitch, &rangeSwitch, &modeSwitch, &clockSwitch, &sendAs }) addAndMakeVisible (*s);
    addAndMakeVisible (triggerButton);
    addAndMakeVisible (now);
    for (int k = 0; k < 3; ++k)
    {
        const char* names[3] = { "SIGNAL", "NOISE", "CLOCK" };
        outOn[k].setButtonText (names[k]);
        addAndMakeVisible (outOn[k]);
        outOnAtt[k] = std::make_unique<ButtonAttachment> (vts, PhParams::outputOnIds[k], outOn[k]);
    }
    addAndMakeVisible (signalBar);
    addAndMakeVisible (noiseBar);
    addAndMakeVisible (outputLights);
    startTimerHz (10);
    timerCallback();
}

ParticleholdPanel::~ParticleholdPanel() { stopTimer(); setLookAndFeel (nullptr); }

std::vector<ParticleholdPanel::ControlInfo> ParticleholdPanel::controls()
{
    return {
        { &modeSwitch, PhParams::mode }, { &levelKnob, PhParams::level }, { &rectifySwitch, PhParams::rectify },
        { &slewKnob, PhParams::slew }, { &rateKnob, PhParams::rate }, { &rangeSwitch, PhParams::range },
        { &clockSwitch, PhParams::clock }, { &sourceBox, PhParams::source }, { &sourceCcBox, PhParams::sourceCc },
        { &triggerButton, PhParams::trigger }, { &channelBox, PhParams::outChannel },
        { &outOn[0], PhParams::signalOn }, { &outOn[1], PhParams::noiseOn }, { &outOn[2], PhParams::clockOn },
        { &sendAs, PhParams::sendAs },
    };
}

juce::String ParticleholdPanel::labelFor (const char* id) const
{
    auto& vts = proc.getValueTreeState();
    const juce::String key (id);
    if (key == PhParams::level) return "level " + vts.getParameter (PhParams::level)->getCurrentValueAsText();
    if (key == PhParams::slew)  return "slew " + PhParams::timeText (param (proc, PhParams::slew));
    if (key == PhParams::rate)  return "rate " + PhParams::hzText (particlehold::rateHz (param (proc, PhParams::rate) / 100.0, choice (proc, PhParams::range) == 1));
    return {};
}

void ParticleholdPanel::timerCallback()
{
    // The values under the knobs, the lines beside the outputs and the Source CC menu follow the controls.
    const juce::String labels = labelFor (PhParams::level) + labelFor (PhParams::slew) + labelFor (PhParams::rate)
                              + juce::String (choice (proc, PhParams::sendAs)) + juce::String (choice (proc, PhParams::source))
                              + juce::String (choice (proc, PhParams::sourceCc));
    if (labels != shownLabels)
    {
        shownLabels = labels;
        sourceCcBox.setAlpha (choice (proc, PhParams::source) == particlehold::sourceCc ? 1.0f : dimAlpha);
        repaint();
    }
}

void ParticleholdPanel::resized()
{
    scope.setBounds (28, 68, ScopeView::kWidth, ScopeView::kHeight);
    now.setBounds (582, 68, 170, 162);
    channelBox.setBounds (698, 13, 66, 24);
    sourceBox.setBounds (28, 303, 128, 24);
    sourceCcBox.setBounds (28, 357, 128, 24);
    levelKnob.setBounds (180, 293, 62, 62);
    rectifySwitch.setBounds (132, 399, 114, 22);
    modeSwitch.setBounds (296, 288, 200, 56);
    slewKnob.setBounds (364, 345, 62, 62);
    clockSwitch.setBounds (26, 478, 124, 96);
    rateKnob.setBounds (157, 478, 62, 62);
    rangeSwitch.setBounds (236, 514, 112, 22);
    triggerButton.setBounds (402, 487, 52, 52);
    for (int k = 0; k < 3; ++k) outOn[k].setBounds (547, kRowY[k] - 10, 120, 20);
    signalBar.setBounds (650, kRowY[0] + 11, 76, 13);
    noiseBar.setBounds (650, kRowY[1] + 11, 76, 13);
    outputLights.setBounds (OutputLights::kLeft, OutputLights::kTop, 28, 192);
    sendAs.setBounds (550, 553, 200, 22);
}

juce::Array<juce::Rectangle<int>> ParticleholdPanel::liveAreas()
{
    using R = juce::Rectangle<int>;
    return { R { 28, 68, ScopeView::kWidth, ScopeView::kHeight },         // the scope
             R { 582, 68, 170, 162 },                                       // the present value
             R { 402, 487, 52, 52 },                                      // the Trigger button
             R { 650, kRowY[0] + 11, 76, 13 }, R { 650, kRowY[1] + 11, 76, 13 },
             R { OutputLights::kLeft, OutputLights::kTop, 28, 192 } };
}

void ParticleholdPanel::paintBackdrop (juce::Graphics& g)
{
    const auto cream = PhStyle::text();
    g.fillAll (PhStyle::panel());

    // Header: the title between its two ornament lines.
    textIn (g, titleString, titleFont(), 390.0f + 4.0f, titleBaseline, goldText(), juce::Justification::centred, titleRight - titleLeft);
    g.setColour (gold());
    g.fillRect (166.0f, 24.6f, ornamentLeftEnd - 166.0f, 0.8f);
    g.fillRect (ornamentRightStart, 24.6f, 590.0f - ornamentRightStart, 0.8f);
    g.fillEllipse (164.2f, 23.2f, 3.6f, 3.6f);
    g.fillEllipse (588.2f, 23.2f, 3.6f, 3.6f);
    textIn (g, "PARTICLEDOTS", font (11.0f, 2.5f), 22.0f, 29.0f, muted(), juce::Justification::centredLeft, 138.0f);
    textIn (g, "MIDI OUT CH", font (11.0f, 1.2f), 690.0f, 29.0f, muted(), juce::Justification::centredRight, 94.0f);

    // Sections.
    frame (g, 14.5f, 52.5f, 751.0f, 192.0f, dots ("OUTPUT", "LAST 4 SECONDS"), true);
    frame (g, 14.5f, 264.5f, 246.0f, 170.0f, "INPUT", false);
    frame (g, 284.5f, 264.5f, 222.0f, 170.0f, "HOLD", false);
    frame (g, 14.5f, 460.5f, 492.0f, 126.0f, "CLOCK", false);
    frame (g, 534.5f, 264.5f, 231.0f, 322.0f, "OUTPUTS", false);

    // The fixed parts of the scope and of the present value's box.
    g.setColour (gold().withAlpha (0.6f));
    g.drawRoundedRectangle (28.5f, 68.5f, 539.0f, 161.0f, 5.0f, 0.6f);
    g.drawRoundedRectangle (582.5f, 68.5f, 169.0f, 161.0f, 6.0f, 0.6f);
    g.fillRect (594.0f, 165.7f, 146.0f, 0.6f);
    textIn (g, "+", font (12.0f), 38.0f, 85.0f, muted(), juce::Justification::centredLeft, 12.0f);
    textIn (g, dots ("FAINT: INPUT", "CREAM: OUTPUT") + juce::String::fromUTF8 ("  \xc2\xb7  ") + "RING: SAMPLE MOMENT", font (10.0f, 1.0f),
            558.0f, 83.0f, muted(), juce::Justification::centredRight, 500.0f);
    textIn (g, "+", font (13.0f), 612.0f, 86.0f, cream, juce::Justification::centred, 20.0f);
    textIn (g, minusSign(), font (13.0f), 612.0f, 166.0f - 1.0f, cream, juce::Justification::centred, 20.0f);

    // Row titles.
    textIn (g, "SOURCE", font (11.0f, 1.5f), 30.0f, 296.0f, goldText(), juce::Justification::centredLeft, 120.0f);
    textIn (g, "RECTIFIER", font (11.0f, 1.5f), 30.0f, 414.0f, goldText(), juce::Justification::centredLeft, 96.0f);
    textIn (g, "RANGE", font (11.0f, 1.5f), 292.0f, 503.0f, goldText(), juce::Justification::centred, 110.0f);
    textIn (g, "TRIGGER", font (11.0f, 2.0f), 428.0f, 559.0f, cream, juce::Justification::centred, 100.0f);
    textIn (g, "NOW", font (10.0f, 1.2f), 742.0f, 288.0f, muted(), juce::Justification::centred, 36.0f);
    textIn (g, "SEND AS", font (11.0f, 1.5f), 650.0f, 545.0f, goldText(), juce::Justification::centred, 180.0f);
    g.setColour (gold().withAlpha (0.6f));
    g.fillRect (548.0f, 523.7f, 204.0f, 0.6f);

    // The knobs' range arcs (7:30 round to 4:30) with a dot at each end, and their names.
    struct K { float x, y; const char* name; float nameX, nameY; };
    const K ks[] = { { 211.0f, 324.0f, "LEVEL", 211.0f, 374.0f }, { 395.0f, 376.0f, "SLEW", 462.0f, 374.0f },
                     { 188.0f, 509.0f, "RATE", 188.0f, 559.0f } };
    for (const auto& k : ks)
    {
        const float ring = 31.0f, d = ring * 0.70710678f;
        juce::Path arc;
        arc.addCentredArc (k.x, k.y, ring, ring, 0.0f, juce::degreesToRadians (-135.0f), juce::degreesToRadians (135.0f), true);
        g.setColour (gold());
        g.strokePath (arc, juce::PathStrokeType (0.9f));
        g.fillEllipse (k.x - d - 1.8f, k.y + d - 1.8f, 3.6f, 3.6f);
        g.fillEllipse (k.x + d - 1.8f, k.y + d - 1.8f, 3.6f, 3.6f);
        textIn (g, k.name, font (11.0f, 2.0f), k.nameX, k.nameY, cream, juce::Justification::centred, 72.0f);
    }

    // Flow lines: Input into Hold, Clock into Hold, Hold to the scope and to the Signal output, Clock to its output.
    struct L { float x0, y0, x1, y1; };
    const L lines[] = { { 260.5f, 349.0f, 284.5f, 349.0f }, { 395.0f, 460.5f, 395.0f, 434.5f }, { 395.0f, 264.5f, 395.0f, 244.5f },
                        { 506.5f, 320.0f, 534.5f, 320.0f }, { 506.5f, 480.0f, 534.5f, 480.0f } };
    for (const auto& l : lines)
    {
        strokeGold (g, l.x0, l.y0, l.x1, l.y1);
        node (g, l.x0, l.y0);
        node (g, l.x1, l.y1);
    }

    textIn (g, JucePlugin_VersionString, font (10.0f, 0.5f), 736.0f, 598.0f, faint(), juce::Justification::centredRight, 60.0f);
}

// The texts that follow the controls (above the stored picture; redrawn only when a control changes or something near
// them is redrawn).
void ParticleholdPanel::paintOverChildren (juce::Graphics& g)
{
    const bool ccUsed = choice (proc, PhParams::source) == particlehold::sourceCc;
    const float a = ccUsed ? 1.0f : dimAlpha;
    textIn (g, "SOURCE CC", font (11.0f, 1.5f), 30.0f, 350.0f, goldText().withAlpha (a), juce::Justification::centredLeft, 120.0f);
    const auto full = PhParams::ccName (choice (proc, PhParams::sourceCc));
    if (PhLookAndFeel::closedText (full, sourceCcBox.getWidth()) != full.toUpperCase())
        textIn (g, full.fromFirstOccurrenceOf (" ", false, false).fromFirstOccurrenceOf (" ", false, false), font (10.0f), 30.0f, 393.0f,
                muted().withAlpha (a), juce::Justification::centredLeft, 150.0f);

    auto value = [&] (const char* id) { return labelFor (id).fromFirstOccurrenceOf (" ", false, false); };
    textIn (g, value (PhParams::level), font (11.0f), 211.0f, 390.0f, muted(), juce::Justification::centred, 60.0f);
    textIn (g, value (PhParams::slew), font (11.0f), 462.0f, 390.0f, muted(), juce::Justification::centred, 70.0f);
    textIn (g, value (PhParams::rate), font (11.0f), 188.0f, 575.0f, muted(), juce::Justification::centred, 70.0f);

    const int mode = choice (proc, PhParams::sendAs);
    for (int r = 0; r < 3; ++r)
    {
        juce::String number;
        if (r < 2) number = "CC " + juce::String (particlehold::kCoarseCc[r]) + " + " + juce::String (particlehold::kFineCc[r]);
        else if (mode == particlehold::sendAsNote) number = "note C2";
        else if (mode == particlehold::sendAsBoth) number = "CC 79 + C2";
        else                                       number = "CC 79";
        textIn (g, number, font (11.0f), 567.0f, (float) kRowY[r] + 22.0f, muted(), juce::Justification::centredLeft, 80.0f);
    }
}

// ================================================================================================ editor
ParticleholdEditor::ParticleholdEditor (ParticleholdProcessor& p)
    : AudioProcessorEditor (&p), panel (p), proc (p)
{
    addAndMakeVisible (panel);
    constrainer.setFixedAspectRatio ((double) kWidth / (double) kHeight);
    constrainer.setSizeLimits (kMinWidth, heightForWidth (kMinWidth), kMaxWidth, heightForWidth (kMaxWidth));
    setConstrainer (&constrainer);
    setResizable (true, true);                       // with the drag corner

    const int saved = (int) proc.getValueTreeState().state.getProperty (widthProperty, kWidth);
    const int width = juce::jlimit (kMinWidth, kMaxWidth, saved);
    setSize (width, heightForWidth (width));
}

ParticleholdEditor::~ParticleholdEditor() = default;

void ParticleholdEditor::paint (juce::Graphics& g) { g.fillAll (PhStyle::panel()); }

void ParticleholdEditor::resized()
{
    const double scale = juce::jmin ((double) getWidth() / kWidth, (double) getHeight() / kHeight);
    panel.setTransform (juce::AffineTransform::scale ((float) scale));
    panel.setBounds (0, 0, kWidth, kHeight);

    auto& state = proc.getValueTreeState().state;
    if ((int) state.getProperty (widthProperty, -1) != getWidth())
        state.setProperty (widthProperty, getWidth(), nullptr);
}
