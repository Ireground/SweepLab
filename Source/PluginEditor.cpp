#include "PluginEditor.h"

using namespace juce;
using namespace sl;

Font uiFont (float h, bool bold)
{
    auto o = FontOptions (h);
    return Font (bold ? o.withStyle ("Bold") : o);
}

void Pal::apply()
{
    const auto& T = ith::palette();
    style = T.knobStyle;
    const bool light = ! T.dark, graphite = T.dark && style == 3, flat = T.dark && style == 4;
    bgTop = flat ? T.bg : T.bgTop;  bgBottom = T.bg;
    box = light || graphite || flat ? T.panel : T.inset;
    panel = light || graphite || flat ? T.inset : T.panel;
    btn = graphite ? T.inset2 : panel;
    btnOver = light ? btn.darker (0.06f) : btn.brighter (0.14f);
    header = flat || light ? T.inset2 : graphite ? T.panel : T.bgTop.darker (0.28f);
    panelEdge = T.line; text = T.text; dim = T.label; faint = T.track; blue = T.accent;
    gold = style == 4 ? T.accent : fit (Colour (0xfff2c14e));
    title = style == 4 ? T.accent : T.text;
}

Colour Pal::fit (Colour c)
{
    if (ith::palette().dark) return c;
    return Colour::fromHSL (c.getHue(), jmin (1.0f, c.getSaturationHSL() * 0.72f), jmin (c.getLightness(), 0.45f), 1.0f);
}

Colour Pal::key (int k)
{
    if (k == goldKey) return gold;
    if (k >= macroKey)
    {
        static const Colour c[] { Colour (0xff4fd1c5), Colour (0xffb388ff), Colour (0xffff9f43), Colour (0xff7bed9f) };
        return fit (c[jlimit (0, 3, k - macroKey)]);
    }
    if (k < 0 || simple()) return blue;                     // Simple: one colour for the whole plugin (macros keep theirs)
    const auto c = modules()[(size_t) k].accent;
    return c == Colour (0xff5ab4e8) ? blue : fit (c);       // the blue modules follow the theme's accent
}

namespace
{
    Colour keyed (const Component& c, const char* name = "accent") { return Pal::key ((int) c.getProperties().getWithDefault (name, Pal::mainKey)); }
    // selected buttons: solid in the newer skins, tinted in Midnight
    bool solid() { return Pal::style != 0; }
    Colour fillOf (Colour accent) { return Pal::style == 3 ? accent.withMultipliedSaturation (0.62f).withMultipliedBrightness (0.94f) : accent; }
    float roundOf (float h) { return Pal::simple() ? 4.0f : h * 0.5f; }
    String cap (const String& s) { return Pal::simple() ? ui::label (s) : s.toUpperCase(); }

    void askForText (const String& title, const String& message, const String& current, std::function<void (String)> done)
    {
        auto* w = new AlertWindow (title, message, MessageBoxIconType::NoIcon);
        w->addTextEditor ("t", current);
        w->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
        w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        w->enterModalState (true, ModalCallbackFunction::create ([w, done] (int r)
        {
            if (r == 1 && done) done (w->getTextEditorContents ("t"));
        }), true);
    }

    PopupMenu::Options atMouse()
    {
        const auto m = Desktop::getMousePosition();
        return PopupMenu::Options().withTargetScreenArea (Rectangle<int> (m.x, m.y, 1, 1)).withStandardItemHeight (22);
    }

    struct DelayDiv { const char* name; double beats; };
    const DelayDiv delayDivs[] { { "Off", 0.0 }, { "1/16", 0.25 }, { "1/8", 0.5 }, { "1/4", 1.0 }, { "1/2", 2.0 }, { "1 bar", 4.0 },
                                 { "2 bars", 8.0 }, { "4 bars", 16.0 }, { "8 bars", 32.0 } };

    String delayLabel (int mode, float v)
    {
        if (v <= 0.0f) return "Off";
        if (mode == 1) return String (roundToInt (v)) + " ms";
        for (auto& d : delayDivs) if (std::abs (d.beats - v) < 0.001) return d.name;
        return String (v, 2) + " beats";
    }
}

//==============================================================================
void SweepLook::refreshColours()
{
    setColour (PopupMenu::backgroundColourId, Pal::panel);
    setColour (PopupMenu::textColourId, Pal::text);
    setColour (PopupMenu::headerTextColourId, Pal::gold);
    setColour (PopupMenu::highlightedBackgroundColourId, solid() ? fillOf (Pal::blue) : Pal::blue.withAlpha (0.35f));
    setColour (PopupMenu::highlightedTextColourId, solid() ? ith::onColour (fillOf (Pal::blue)) : Colours::white);
    setColour (ComboBox::textColourId, Pal::text);
    setColour (ComboBox::backgroundColourId, Pal::panel);
    setColour (ComboBox::outlineColourId, Pal::panelEdge);
    setColour (ComboBox::arrowColourId, Pal::dim);
    setColour (TextButton::textColourOffId, Pal::text);
    setColour (TooltipWindow::backgroundColourId, Pal::panel);
    setColour (TooltipWindow::textColourId, Pal::text);
    setColour (TooltipWindow::outlineColourId, Pal::panelEdge);
    setColour (AlertWindow::backgroundColourId, Pal::box);
    setColour (AlertWindow::textColourId, Pal::text);
    setColour (TextEditor::backgroundColourId, Pal::panel);
    setColour (TextEditor::textColourId, Pal::text);
    setColour (TextEditor::outlineColourId, Pal::panelEdge);
    setColour (ScrollBar::thumbColourId, Pal::faint);
}

void SweepLook::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float start, float end, Slider& s)
{
    auto& pr = s.getProperties();
    const bool bipolar = (bool) pr["bipolar"];
    const auto accent = keyed (s);
    const int macroCol = (int) pr.getWithDefault ("macroCol", Pal::noKey);
    const float depth = (float) pr.getWithDefault ("lfoDepth", 0.0f);
    const float eff = (float) pr.getWithDefault ("eff", pos);

    auto b = Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
    const float r = jmin (b.getWidth(), b.getHeight()) * 0.5f * 0.70f;
    const auto c = b.getCentre();
    auto angleOf = [&] (float p) { return start + jlimit (0.0f, 1.0f, p) * (end - start); };

    // the knob and its value ring (dimmer when a macro is in charge)
    const bool hot = s.isMouseOverOrDragging();
    ui::knob (g, c, r * (Pal::simple() ? 1.04f : 1.18f), start, end, pos, bipolar, accent, s.isEnabled(), hot, macroCol != Pal::noKey ? 0.35f : hot || Pal::simple() ? 1.0f : 0.85f);
    // macro range (outer ring) and the live value
    if (macroCol != Pal::noKey)
    {
        const auto mc = Pal::key (macroCol);
        const float lo = (float) pr["lo"], hi = (float) pr["hi"];
        Path arc;
        arc.addCentredArc (c.x, c.y, r * 1.42f, r * 1.42f, 0.0f, angleOf (jmin (lo, hi)), angleOf (jmax (lo, hi)), true);
        g.setColour (mc.withAlpha (0.85f));
        g.strokePath (arc, PathStrokeType (2.6f, PathStrokeType::curved, PathStrokeType::rounded));
        const auto p = c.getPointOnCircumference (r * 1.42f, angleOf (eff));
        g.setColour (Pal::text);
        g.fillEllipse (p.x - 2.6f, p.y - 2.6f, 5.2f, 5.2f);
    }
    // LFO reach around the current value
    if (depth > 0.001f)
    {
        const auto lc = keyed (s, "lfoCol").brighter (0.3f);
        Path arc;
        const float lr = r * (Pal::simple() ? 1.04f : 1.18f);
        arc.addCentredArc (c.x, c.y, lr, lr, 0.0f, angleOf (eff - depth), angleOf (eff + depth), true);
        g.setColour (lc.withAlpha (0.55f));
        g.strokePath (arc, PathStrokeType (4.0f, PathStrokeType::curved, PathStrokeType::butt));
    }
}

void SweepLook::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider::SliderStyle, Slider& s)
{
    // used for the macro "Start" bar
    auto r = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (0.5f);
    const auto col = keyed (s);
    g.setColour (Pal::panel);
    g.fillRoundedRectangle (r, roundOf (r.getHeight()));
    if (pos > r.getX() + 1.0f)
    {
        g.setColour (col.withAlpha (ith::palette().dark ? 0.35f : 0.45f));
        g.saveState();
        g.reduceClipRegion (r.withRight (pos).toNearestInt());
        g.fillRoundedRectangle (r, roundOf (r.getHeight()));
        g.restoreState();
    }
    g.setColour (s.isMouseOverOrDragging() ? col : Pal::panelEdge);
    g.drawRoundedRectangle (r, roundOf (r.getHeight()), 1.0f);
    g.setColour (s.isEnabled() ? Pal::text : Pal::faint);
    g.setFont (uiFont (11.5f, true));
    g.drawText (s.getTextFromValue (s.getValue()), r, Justification::centred);
}

void SweepLook::drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const auto accent = keyed (b);
    const bool on = b.getToggleState();
    g.setColour (on ? (solid() ? fillOf (accent).withMultipliedBrightness (over ? 1.06f : 1.0f) : accent.withAlpha (0.28f))
                    : down ? accent.withAlpha (0.25f) : over ? Pal::btnOver : Pal::btn);
    g.fillRoundedRectangle (r, roundOf (r.getHeight()));
    if (on && solid()) return;
    g.setColour (on ? accent : over ? accent.withAlpha (0.7f) : Pal::panelEdge);
    g.drawRoundedRectangle (r, roundOf (r.getHeight()), 1.0f);
}

void SweepLook::drawButtonText (Graphics& g, TextButton& b, bool, bool)
{
    g.setColour (b.getToggleState() && solid() ? ith::onColour (fillOf (keyed (b))) : b.isEnabled() ? Pal::text : Pal::faint);
    g.setFont (uiFont (jmin ((float) b.getProperties().getWithDefault ("fontH", 13.0f), b.getHeight() * 0.58f), true));
    g.drawText (b.getButtonText(), b.getLocalBounds().reduced (6, 0), Justification::centred);
}

void SweepLook::drawToggleButton (Graphics& g, ToggleButton& b, bool over, bool)
{
    // module on/off switch
    auto r = b.getLocalBounds().toFloat();
    if (Pal::simple())
    {
        ui::powerIcon (g, r.withSizeKeepingCentre (14.0f, 14.0f), b.getToggleState() ? keyed (b).brighter (over ? 0.3f : 0.0f) : over ? Pal::text : Pal::dim.withAlpha (0.6f));
        return;
    }
    const float h = 14.0f, w = 26.0f;
    auto sw = Rectangle<float> (r.getX(), r.getCentreY() - h * 0.5f, w, h);
    const bool on = b.getToggleState();
    const auto accent = keyed (b);
    g.setColour (on ? accent.withAlpha (0.85f) : Pal::faint);
    g.fillRoundedRectangle (sw, h * 0.5f);
    const float d = h - 4.0f;
    g.setColour (over ? Colours::white : Colour (0xffe6ebf0));
    g.fillEllipse (on ? sw.getRight() - d - 2.0f : sw.getX() + 2.0f, sw.getY() + 2.0f, d, d);
}

void SweepLook::drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& box)
{
    auto r = Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    g.setColour (box.isMouseOver (true) ? Pal::btnOver : Pal::btn);
    g.fillRoundedRectangle (r, roundOf (r.getHeight()));
    g.setColour (box.isMouseOver (true) ? Pal::blue.withAlpha (0.7f) : Pal::panelEdge);
    g.drawRoundedRectangle (r, roundOf (r.getHeight()), 1.0f);
    Path arrow;
    const float ax = (float) w - 13.0f, ay = (float) h * 0.5f;
    arrow.addTriangle (ax - 4, ay - 2, ax + 4, ay - 2, ax, ay + 3);
    g.setColour (Pal::dim);
    g.fillPath (arrow);
}

Font SweepLook::getComboBoxFont (ComboBox& b) { return uiFont (jmin (12.5f, b.getHeight() * 0.56f), true); }
Font SweepLook::getPopupMenuFont() { return uiFont (14.0f); }
void SweepLook::positionComboBoxText (ComboBox& box, Label& l)
{
    l.setBounds (8, 0, box.getWidth() - 24, box.getHeight());
    l.setFont (getComboBoxFont (box));
}

//==============================================================================
void KnobSlider::mouseDown (const MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { rightDown = true; if (onRightClick) onRightClick(); return; }
    rightDown = false;
    if (onPress) onPress();
    Slider::mouseDown (e);
}
void KnobSlider::mouseDrag (const MouseEvent& e) { if (! rightDown) Slider::mouseDrag (e); }
void KnobSlider::mouseUp (const MouseEvent& e) { if (! rightDown) Slider::mouseUp (e); rightDown = false; }
double KnobSlider::snapValue (double v, DragMode)
{
    if (octaveSnap && ModifierKeys::currentModifiers.isShiftDown()) return jlimit (-48.0, 48.0, std::round (v / 12.0) * 12.0);
    return v;
}

//==============================================================================
Knob::Knob (SweepLabEditor& e, const String& id, const String& t, int m, bool bipolar, bool isCompact)
    : paramId (id), module (m), ed (e), title (t), compact (isCompact)
{
    param = e.proc.apvts.getParameter (id);
    jassert (param != nullptr);
    modIndex = e.proc.modIndexOf (id);
    slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    slider.setRotaryParameters (MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true);
    slider.setPopupMenuEnabled (false);
    slider.getProperties().set ("bipolar", bipolar);
    slider.getProperties().set ("accent", m);
    slider.octaveSnap = id.endsWith ("_pitch");
    addAndMakeVisible (slider);
    attach = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (e.proc.apvts, id, slider);
    slider.setDoubleClickReturnValue (true, param->convertFrom0to1 (param->getDefaultValue()));
    slider.onValueChange = [this] { repaint(); };
    slider.onPress = [this] { if (module >= 0) ed.select (module); };
    slider.onRightClick = [this] { if (module >= 0) ed.select (module); showMenu(); };
    if (slider.octaveSnap) slider.setTooltip ("Shift + drag: whole octaves. Right-click: assign to a macro.");
    else if (modIndex >= 0) slider.setTooltip ("Right-click: assign to a macro. Double-click: default.");
}

void Knob::showMenu()
{
    PopupMenu m;
    if (modIndex >= 0)
    {
        const int cur = ed.proc.assigns[(size_t) modIndex].macro.load();
        m.addSectionHeader (ed.proc.modDisplayName (modIndex));
        for (int k = 0; k < numMacros; ++k)
            m.addItem ("Assign to " + ed.proc.macros[(size_t) k].name, true, cur == k, [this, k] { ed.proc.assignToMacro (modIndex, k); });
        if (cur >= 0) m.addItem ("Remove from " + ed.proc.macros[(size_t) cur].name, [this] { ed.proc.assignToMacro (modIndex, -1); });
        m.addSeparator();
    }
    m.addItem ("Reset to default", [this] { param->setValueNotifyingHost (param->getDefaultValue()); });
    m.showMenuAsync (atMouse());
}

void Knob::refresh()
{
    if (modIndex < 0) return;
    auto& pr = slider.getProperties();
    auto& a = ed.proc.assigns[(size_t) modIndex];
    const int mc = a.macro.load();
    const float effN = ed.proc.effNorm[(size_t) modIndex].load();
    const float lo = a.lo.load(), hi = a.hi.load();

    // LFO of this module aimed at this knob?
    float depth = 0.0f;
    if (module >= 0)
    {
        const auto& def = modules()[(size_t) module];
        const auto names = lfoTargetParams (def.kind);
        const auto mine = paramId.fromFirstOccurrenceOf ("_", false, false);
        for (int k = 1; k <= 2; ++k)
        {
            const int t = (int) std::round (ed.proc.apvts.getRawParameterValue (pid (def.prefix, ("lfoT" + String (k)).toRawUTF8()))->load());
            if (t > 0 && t < (int) names.size() && mine == names[(size_t) t])
            {
                const int ai = ed.proc.modIndexOf (pid (def.prefix, ("lfoA" + String (k)).toRawUTF8()));
                const float amt = ai >= 0 ? ed.proc.modParams[(size_t) ai]->convertFrom0to1 (ed.proc.effNorm[(size_t) ai].load()) : 0.0f;
                depth += std::abs (amt) * 0.01f * lfoReach (def.kind, t);
            }
        }
    }

    if (mc == lastMacro && std::abs (effN - lastEff) < 0.002f && std::abs (depth - lastDepth) < 0.002f
        && std::abs (lo - lastLo) < 1.0e-6f && std::abs (hi - lastHi) < 1.0e-6f) return;
    lastMacro = mc; lastEff = effN; lastDepth = depth; lastLo = lo; lastHi = hi;
    pr.set ("macroCol", mc >= 0 ? Pal::macroKey + mc : Pal::noKey);
    pr.set ("lo", lo); pr.set ("hi", hi);
    pr.set ("eff", effN);
    pr.set ("lfoDepth", depth);
    pr.set ("lfoCol", module);
    repaint();
}

void Knob::resized()
{
    auto b = getLocalBounds();
    if (compact) { slider.setBounds (b.removeFromRight (b.getHeight())); return; }
    b.removeFromTop (14);
    b.removeFromBottom (14);
    slider.setBounds (b.withSizeKeepingCentre (b.getHeight() + 8, b.getHeight()));
}

void Knob::paint (Graphics& g)
{
    const bool hot = slider.isMouseOverOrDragging();
    String val = param->getCurrentValueAsText();
    Colour valCol = hot ? Pal::text : Pal::dim;
    if (modIndex >= 0 && lastMacro >= 0)
    {
        val = param->getText (jlimit (0.0f, 1.0f, lastEff), 32);   // what the macro makes it right now
        valCol = Pal::macro (lastMacro);
    }
    if (valueText) { val = valueText(); if (paramId == "master") valCol = Pal::text; }
    if (compact)
    {
        auto b = getLocalBounds().withTrimmedRight (getHeight() + 4);
        g.setColour (Pal::dim);
        g.setFont (uiFont (10.5f, true));
        g.drawText (cap (title), b.removeFromTop (b.getHeight() / 2), Justification::bottomRight);
        g.setColour (valCol);
        g.setFont (uiFont (11.5f, hot));
        g.drawText (val, b, Justification::topRight);
        return;
    }
    g.setColour (Pal::dim);
    g.setFont (uiFont (10.5f, true));
    g.drawText (cap (title), getLocalBounds().removeFromTop (14), Justification::centred);
    g.setColour (valCol);
    g.setFont (uiFont (11.0f, hot));
    g.drawText (val, getLocalBounds().removeFromBottom (14), Justification::centred);
}

//==============================================================================
ComboCell::ComboCell (SweepLabEditor& e, const String& id, const String& t, int module) : title (t)
{
    auto* p = e.proc.apvts.getParameter (id);
    if (auto* ch = dynamic_cast<AudioParameterChoice*> (p)) box.addItemList (ch->choices, 1);
    addAndMakeVisible (box);
    attach = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (e.proc.apvts, id, box);
    if (module >= 0)
    {
        box.addMouseListener (this, true);
        onPress = [&e, module] { e.select (module); };
    }
}
void ComboCell::mouseDown (const MouseEvent&) { if (onPress) onPress(); }
void ComboCell::paint (Graphics& g)
{
    if (! showTitle) return;
    g.setColour (Pal::dim);
    g.setFont (uiFont (10.5f, true));
    g.drawText (cap (title), getLocalBounds().removeFromTop (14), Justification::centred);
}
void ComboCell::resized()
{
    auto b = getLocalBounds();
    if (showTitle) b.removeFromTop (16);
    box.setBounds (b.withSizeKeepingCentre (b.getWidth(), jmin (24, b.getHeight())));
}

//==============================================================================
ModuleBox::ModuleBox (SweepLabEditor& e, int m) : module (m), ed (e)
{
    addAndMakeVisible (power);
    power.getProperties().set ("accent", m);
    power.setTooltip ("On / off");
    attach = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (e.proc.apvts, pid (modules()[(size_t) m].prefix, "on"), power);
    power.onClick = [this] { repaint(); };
}

void ModuleBox::resized() { if (Pal::simple()) power.setBounds (6, 4, 22, 20); else power.setBounds (getWidth() - 40, 6, 30, 18); }

void ModuleBox::mouseDown (const MouseEvent&) { ed.select (module); }

void ModuleBox::paint (Graphics& g)
{
    const auto& def = modules()[(size_t) module];
    const auto accent = ed.accentOf (module);
    const bool sel = ed.selected == module;
    const bool on = power.getToggleState();
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (Pal::box);
    g.fillRoundedRectangle (r, 7.0f);
    const float tx = Pal::simple() ? 32.0f : 12.0f;
    if (Pal::simple())
    {
        // header strip with the plugin's colour under it
        Path head;
        head.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), 27.0f, 7.0f, 7.0f, true, true, false, false);
        g.setColour (Pal::header);
        g.fillPath (head);
        g.setColour (accent.withAlpha (on ? 0.85f : 0.3f));
        g.fillRect (r.getX(), 27.0f, r.getWidth(), 1.2f);
    }
    g.setColour (sel ? accent.withAlpha (0.9f) : Pal::simple() ? accent.withAlpha (0.35f) : Pal::panelEdge);
    g.drawRoundedRectangle (r, 7.0f, sel ? 1.6f : 1.0f);

    // title
    String t = def.title;
    if (def.kind == Kind::filter) t = def.prefix.startsWith ("o") ? "OSC FILTER" : "NOISE FILTER";
    t = cap (t);
    g.setColour (on ? accent : Pal::faint);
    g.setFont (uiFont (12.5f, true));
    g.drawText (t, (int) tx, 6, 160, 18, Justification::centredLeft);

    // LFO active dot
    bool lfoOn = false;
    for (int k = 1; k <= 2; ++k)
    {
        const int tt = (int) std::round (ed.proc.apvts.getRawParameterValue (pid (def.prefix, ("lfoT" + String (k)).toRawUTF8()))->load());
        const int ai = ed.proc.modIndexOf (pid (def.prefix, ("lfoA" + String (k)).toRawUTF8()));
        const float amt = ed.proc.modParams[(size_t) ai]->convertFrom0to1 (ed.proc.effNorm[(size_t) ai].load());
        if (tt > 0 && std::abs (amt) > 0.5f) lfoOn = true;
    }
    const float tw = GlyphArrangement::getStringWidth (uiFont (12.5f, true), t);
    const float dx = tx + tw + 10.0f;
    g.setColour (lfoOn ? accent.brighter (ith::palette().dark ? 0.3f : 0.0f) : Pal::faint);
    g.fillEllipse (dx, 11.0f, 7.0f, 7.0f);
    g.setColour (lfoOn ? Pal::text : Pal::dim.withAlpha (0.7f));
    g.setFont (uiFont (10.0f, true));
    g.drawText ("LFO", (int) dx + 10, 6, 40, 18, Justification::centredLeft);

    if (! on)
    {
        g.setColour (Pal::bgBottom.withAlpha (0.55f));
        g.fillRoundedRectangle (r.withTrimmedTop (28.5f), 7.0f);
    }
}

//==============================================================================
LfoStrip::LfoStrip (SweepLabEditor& e) : ed (e)
{
    for (int m = 0; m < 4; ++m)
    {
        const auto p = modules()[(size_t) m].prefix;
        auto& pg = pages[(size_t) m];
        pg.shape = std::make_unique<ComboCell> (e, pid (p, "lfoShape"), "Shape");
        pg.mode = std::make_unique<ComboCell> (e, pid (p, "lfoMode"), "Mode");
        pg.div = std::make_unique<ComboCell> (e, pid (p, "lfoDiv"), "Rate");
        pg.t1 = std::make_unique<ComboCell> (e, pid (p, "lfoT1"), "Target 1");
        pg.t2 = std::make_unique<ComboCell> (e, pid (p, "lfoT2"), "Target 2");
        pg.rate = std::make_unique<Knob> (e, pid (p, "lfoRate"), "Rate", m);
        pg.a1 = std::make_unique<Knob> (e, pid (p, "lfoA1"), "Amount 1", m, true);
        pg.a2 = std::make_unique<Knob> (e, pid (p, "lfoA2"), "Amount 2", m, true);
        for (Component* c : { (Component*) pg.shape.get(), (Component*) pg.mode.get(), (Component*) pg.div.get(), (Component*) pg.t1.get(),
                              (Component*) pg.t2.get(), (Component*) pg.rate.get(), (Component*) pg.a1.get(), (Component*) pg.a2.get() })
            addChildComponent (c);
    }
}

void LfoStrip::resized()
{
    for (auto& pg : pages)
    {
        int x = 130;
        pg.shape->setBounds (x, 18, 130, 60); x += 140;
        pg.mode->setBounds (x, 18, 100, 60); x += 110;
        pg.div->setBounds (x, 18, 100, 60);
        pg.rate->setBounds (x + 18, 10, 64, 76); x += 120;
        pg.t1->setBounds (x, 18, 130, 60); x += 134;
        pg.a1->setBounds (x, 10, 70, 76); x += 92;
        pg.t2->setBounds (x, 18, 130, 60); x += 134;
        pg.a2->setBounds (x, 10, 70, 76);
    }
}

void LfoStrip::refresh()
{
    for (int m = 0; m < 4; ++m)
    {
        auto& pg = pages[(size_t) m];
        const bool vis = m == ed.selected;
        const bool synced = ed.proc.apvts.getRawParameterValue (pid (modules()[(size_t) m].prefix, "lfoMode"))->load() < 0.5f;
        pg.shape->setVisible (vis); pg.mode->setVisible (vis); pg.t1->setVisible (vis); pg.t2->setVisible (vis);
        pg.a1->setVisible (vis); pg.a2->setVisible (vis);
        pg.div->setVisible (vis && synced); pg.rate->setVisible (vis && ! synced);
        if (vis) { pg.rate->refresh(); pg.a1->refresh(); pg.a2->refresh(); }
    }
    repaint (wave.expanded (4));
}

float LfoStrip::shapeAt (int sh, float ph) const
{
    switch (sh)
    {
        case 0: return std::sin (ph * MathConstants<float>::twoPi);
        case 1: return ph < 0.5f ? 4 * ph - 1 : 3 - 4 * ph;
        case 2: return 2 * ph - 1;
        case 3: return 1 - 2 * ph;
        case 4: return ph < 0.5f ? 1.0f : -1.0f;
        case 5: return ph < 0.25f ? 0.6f : ph < 0.5f ? -0.3f : ph < 0.75f ? 0.9f : -0.7f;
        default: return std::sin (ph * 6.283f) * 0.6f + std::sin (ph * 15.0f) * 0.3f;
    }
}

void LfoStrip::paint (Graphics& g)
{
    const int m = ed.selected;
    const auto& def = modules()[(size_t) m];
    const auto accent = ed.accentOf (m);
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (Pal::box);
    g.fillRoundedRectangle (r, 7.0f);
    g.setColour (accent.withAlpha (0.6f));
    g.drawRoundedRectangle (r, 7.0f, 1.2f);

    String t = def.title;
    if (def.kind == Kind::filter) t = def.prefix.startsWith ("o") ? "OSC FILTER" : "NOISE FILTER";
    g.setColour (accent);
    g.setFont (uiFont (11.5f, true));
    g.drawText ("LFO  |  " + cap (t), 14, 8, 200, 18, Justification::centredLeft);

    auto a = wave.toFloat();
    g.setColour (Pal::panel);
    g.fillRoundedRectangle (a, 4.0f);
    const int sh = (int) std::round (ed.proc.apvts.getRawParameterValue (pid (def.prefix, "lfoShape"))->load());
    Path w;
    for (int i = 0; i <= 48; ++i)
    {
        const float ph = (float) i / 48.0f;
        const auto pt = Point<float> (a.getX() + 4 + ph * (a.getWidth() - 8), a.getCentreY() - shapeAt (sh, ph) * (a.getHeight() * 0.5f - 6));
        if (i == 0) w.startNewSubPath (pt); else w.lineTo (pt);
    }
    g.setColour (Pal::faint);
    g.strokePath (w, PathStrokeType (1.4f));
    const float ph = ed.proc.lfoPhase[(size_t) m].load(), v = ed.proc.lfoValue[(size_t) m].load();
    g.setColour (accent);
    g.fillEllipse (a.getX() + 4 + ph * (a.getWidth() - 8) - 3.5f, a.getCentreY() - v * (a.getHeight() * 0.5f - 6) - 3.5f, 7.0f, 7.0f);

    g.setColour (Pal::dim.withAlpha (0.8f));
    g.setFont (uiFont (10.5f));
    g.drawText ("Click a module to show its LFO", getWidth() - 214, getHeight() - 22, 200, 16, Justification::centredRight);
}

//==============================================================================
RangeRow::RangeRow (SweepLabEditor& e, int i, int m) : modIndex (i), macro (m), ed (e)
{
    setTooltip ("Drag the handles: start (hollow) and end (filled). Right-click for options.");
}

Rectangle<float> RangeRow::track() const { return { 10.0f, 19.0f, (float) getWidth() - 20.0f, 6.0f }; }

float RangeRow::snap (float norm, bool shift) const
{
    auto* p = ed.proc.modParams[(size_t) modIndex];
    const auto id = p->getParameterID();
    if (id.endsWith ("_pitch"))
    {
        float st = p->convertFrom0to1 (norm);
        st = shift ? std::round (st / 12.0f) * 12.0f : std::round (st);
        return p->convertTo0to1 (st);
    }
    if (id.endsWith ("_lfoDiv") || id.endsWith ("_voices")) return p->convertTo0to1 (std::round (p->convertFrom0to1 (norm)));
    return norm;
}

void RangeRow::paint (Graphics& g)
{
    auto& a = ed.proc.assigns[(size_t) modIndex];
    auto* p = ed.proc.modParams[(size_t) modIndex];
    const float lo = a.lo.load(), hi = a.hi.load(), effN = ed.proc.effNorm[(size_t) modIndex].load();
    const auto col = Pal::macro (macro);
    const bool hot = isMouseOver() || dragging != 0;

    g.setColour (hot ? Pal::text : Pal::dim);
    g.setFont (uiFont (10.0f, true));
    g.drawText (cap (ed.proc.modDisplayName (modIndex).toUpperCase()), 8, 1, getWidth() - 16, 14, Justification::centredLeft, true);
    g.setColour (hot ? col : Pal::dim.withAlpha (0.85f));
    g.setFont (uiFont (10.0f));
    g.drawText ("start " + p->getText (lo, 16), 8, 27, getWidth() / 2 - 8, 13, Justification::centredLeft);
    g.drawText ("end " + p->getText (hi, 16), getWidth() / 2, 27, getWidth() / 2 - 8, 13, Justification::centredRight);

    auto t = track();
    g.setColour (Pal::panel);
    g.fillRoundedRectangle (t, 3.0f);
    const float x0 = t.getX() + lo * t.getWidth(), x1 = t.getX() + hi * t.getWidth();
    g.setColour (col.withAlpha (0.55f));
    g.fillRect (Rectangle<float> (jmin (x0, x1), t.getY(), std::abs (x1 - x0), t.getHeight()));
    // current value
    const float xe = t.getX() + effN * t.getWidth();
    g.setColour (Pal::text);
    g.fillRect (xe - 1.0f, t.getY() - 2.0f, 2.0f, t.getHeight() + 4.0f);
    // handles: start hollow, end filled
    const float hr = 5.5f, cy = t.getCentreY();
    g.setColour (Pal::box);
    g.fillEllipse (x0 - hr, cy - hr, hr * 2, hr * 2);
    g.setColour (col);
    g.drawEllipse (x0 - hr, cy - hr, hr * 2, hr * 2, 2.0f);
    g.fillEllipse (x1 - hr, cy - hr, hr * 2, hr * 2);
}

void RangeRow::mouseDown (const MouseEvent& e)
{
    auto& a = ed.proc.assigns[(size_t) modIndex];
    if (e.mods.isPopupMenu())
    {
        PopupMenu m;
        m.addItem ("Swap start and end", [this] { auto& aa = ed.proc.assigns[(size_t) modIndex]; const float l = aa.lo.load(); aa.lo = aa.hi.load(); aa.hi = l; repaint(); });
        m.addItem ("Remove from " + ed.proc.macros[(size_t) macro].name, [this] { ed.proc.assignToMacro (modIndex, -1); });
        m.showMenuAsync (atMouse());
        return;
    }
    auto t = track();
    const float x0 = t.getX() + a.lo.load() * t.getWidth(), x1 = t.getX() + a.hi.load() * t.getWidth();
    dragging = std::abs (e.position.x - x0) <= std::abs (e.position.x - x1) ? 1 : 2;
    mouseDrag (e);
}

void RangeRow::mouseDrag (const MouseEvent& e)
{
    if (dragging == 0) return;
    auto t = track();
    const float v = snap (jlimit (0.0f, 1.0f, (e.position.x - t.getX()) / t.getWidth()), e.mods.isShiftDown());
    auto& a = ed.proc.assigns[(size_t) modIndex];
    if (dragging == 1) a.lo = v; else a.hi = v;
    repaint();
}

//==============================================================================
MacroColumn::MacroColumn (SweepLabEditor& e, int i) : ed (e), index (i)
{
    knob = std::make_unique<Knob> (e, "macro" + String (i + 1), "", -1);
    knob->slider.getProperties().set ("accent", Pal::macroKey + i);
    knob->slider.setTooltip ("Macro knob (used when Follow is off). Right-click the name to rename.");
    addAndMakeVisible (*knob);

    for (auto* b : { &follow, &rise, &fall }) { b->getProperties().set ("accent", Pal::macroKey + i); b->getProperties().set ("fontH", 11.5f); addAndMakeVisible (b); }
    knob->valueText = [this]
    {
        auto& m = ed.proc.macros[(size_t) index];
        const float v = m.follow.load() ? m.effective.load() : (float) knob->slider.getValue();
        return String (roundToInt (v * 100.0f)) + " %";
    };
    follow.setClickingTogglesState (true);
    follow.setTooltip ("Follow the Master knob, with the Rise / Fall delays");
    follow.onClick = [this] { ed.proc.macros[(size_t) index].follow = follow.getToggleState(); };
    rise.setTooltip ("Rise delay: how long after the Master this macro starts going up");
    fall.setTooltip ("Fall delay: how long after the Master this macro starts coming down");
    rise.onClick = [this] { delayMenu (true); };
    fall.onClick = [this] { delayMenu (false); };

    start.setSliderStyle (Slider::LinearBar);
    start.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    start.setRange (0.0, 95.0, 1.0);
    start.setPopupMenuEnabled (false);
    start.getProperties().set ("accent", Pal::macroKey + i);
    start.textFromValueFunction = [] (double v) { return "Start " + String (roundToInt (v)) + "%"; };
    start.onValueChange = [this] { ed.proc.macros[(size_t) index].startAt = (float) (start.getValue() / 100.0); };
    start.setDoubleClickReturnValue (true, 0.0);
    start.setTooltip ("Wait until the (delayed) Master passes this point, then go the full way");
    addAndMakeVisible (start);

    view.setViewedComponent (&list, false);
    view.setScrollBarsShown (true, false);
    view.setScrollBarThickness (6);
    addAndMakeVisible (view);
    refresh();
}

void MacroColumn::resized()
{
    knob->setBounds (2, 22, 60, 64);
    const int x0 = 64, w2 = (getWidth() - x0 - 8) / 2;
    follow.setBounds (x0, 28, w2 - 2, 22);
    start.setBounds (x0 + w2 + 2, 28, getWidth() - x0 - w2 - 10, 22);
    rise.setBounds (x0, 56, w2 - 2, 22);
    fall.setBounds (x0 + w2 + 2, 56, getWidth() - x0 - w2 - 10, 22);
    view.setBounds (2, 88, getWidth() - 4, getHeight() - 92);
    list.setSize (view.getWidth() - 8, jmax (view.getHeight(), (int) rows.size() * 42));
    for (int r = 0; r < rows.size(); ++r) rows[r]->setBounds (0, r * 42, list.getWidth(), 42);
}

void MacroColumn::paint (Graphics& g)
{
    const auto col = Pal::macro (index);
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (Pal::box);
    g.fillRoundedRectangle (r, 7.0f);
    g.setColour (Pal::panelEdge);
    g.drawRoundedRectangle (r, 7.0f, 1.0f);
    g.setColour (col);
    g.fillEllipse (10.0f, 9.0f, 8.0f, 8.0f);
    g.setColour (Pal::text);
    g.setFont (uiFont (12.5f, true));
    g.drawText (ed.proc.macros[(size_t) index].name, 24, 4, getWidth() - 30, 18, Justification::centredLeft);
    g.setColour (Pal::panelEdge);
    g.drawHorizontalLine (86, 6.0f, (float) getWidth() - 6.0f);
    if (rows.isEmpty())
    {
        g.setColour (Pal::faint);
        g.setFont (uiFont (11.0f));
        g.drawFittedText ("Right-click any knob\nand choose \"Assign to " + ed.proc.macros[(size_t) index].name + "\"",
                          getLocalBounds().withTrimmedTop (96).reduced (10, 0).removeFromTop (60), Justification::centred, 3);
    }
}

void MacroColumn::mouseDown (const MouseEvent& e)
{
    if (e.y > 24) return;
    PopupMenu m;
    m.addItem ("Rename...", [this]
    {
        askForText ("Rename macro", "Name:", ed.proc.macros[(size_t) index].name, [this] (String s)
        {
            ed.proc.macros[(size_t) index].name = s.trim().isEmpty() ? "Macro " + String (index + 1) : s.trim();
            repaint();
        });
    });
    m.addItem ("Remove all targets", ! rows.isEmpty(), false, [this]
    {
        for (size_t i = 0; i < ed.proc.modParams.size(); ++i)
            if (ed.proc.assigns[i].macro.load() == index) ed.proc.assignToMacro ((int) i, -1);
    });
    m.showMenuAsync (atMouse());
}

void MacroColumn::delayMenu (bool isRise)
{
    auto& m = ed.proc.macros[(size_t) index];
    const int mode = isRise ? m.riseMode.load() : m.fallMode.load();
    const float val = isRise ? m.riseVal.load() : m.fallVal.load();
    PopupMenu menu;
    menu.addSectionHeader (isRise ? "Rise delay (Master going up)" : "Fall delay (Master coming down)");
    for (auto& d : delayDivs)
    {
        const double beats = d.beats;
        const bool ticked = (beats < 0.001 && val <= 0.0f) || (mode == 0 && std::abs (val - beats) < 0.001);
        menu.addItem (d.name, true, ticked, [this, isRise, beats]
        {
            auto& mm = ed.proc.macros[(size_t) index];
            if (isRise) { mm.riseMode = 0; mm.riseVal = (float) beats; } else { mm.fallMode = 0; mm.fallVal = (float) beats; }
            refresh();
        });
    }
    menu.addSeparator();
    menu.addItem ("Free time (ms)...", [this, isRise, mode, val]
    {
        askForText (isRise ? "Rise delay" : "Fall delay", "Delay in milliseconds:", mode == 1 ? String (roundToInt (val)) : "250", [this, isRise] (String s)
        {
            const float ms = jlimit (0.0f, 60000.0f, s.getFloatValue());
            auto& mm = ed.proc.macros[(size_t) index];
            if (isRise) { mm.riseMode = 1; mm.riseVal = ms; } else { mm.fallMode = 1; mm.fallVal = ms; }
            refresh();
        });
    });
    menu.showMenuAsync (PopupMenu::Options().withTargetComponent (isRise ? &rise : &fall));
}

void MacroColumn::rebuildRows()
{
    rows.clear();
    for (int i : shown)
    {
        auto* r = rows.add (new RangeRow (ed, i, index));
        list.addAndMakeVisible (r);
    }
    resized();
    repaint();
}

void MacroColumn::refresh()
{
    auto& m = ed.proc.macros[(size_t) index];
    follow.setToggleState (m.follow.load(), dontSendNotification);
    rise.setButtonText ("Rise " + delayLabel (m.riseMode.load(), m.riseVal.load()));
    fall.setButtonText ("Fall " + delayLabel (m.fallMode.load(), m.fallVal.load()));
    if (! start.isMouseButtonDown()) start.setValue (std::round (m.startAt.load() * 100.0f), dontSendNotification);
    rise.setEnabled (m.follow.load()); fall.setEnabled (m.follow.load()); start.setEnabled (m.follow.load());

    // knob ring: the value the macro really has (cascaded from the Master)
    auto& pr = knob->slider.getProperties();
    const float e = m.effective.load();
    if (m.follow.load()) { pr.set ("macroCol", Pal::macroKey + index); pr.set ("lo", 0.0f); pr.set ("hi", e); pr.set ("eff", e); }
    else pr.set ("macroCol", Pal::noKey);
    knob->repaint();

    std::vector<int> now;
    for (size_t i = 0; i < ed.proc.modParams.size(); ++i)
        if (ed.proc.assigns[i].macro.load() == index) now.push_back ((int) i);
    if (now != shown) { shown = now; rebuildRows(); }
    for (auto* r : rows) r->repaint();
}

//==============================================================================
MasterColumn::MasterColumn (SweepLabEditor& e) : ed (e)
{
    knob = std::make_unique<Knob> (e, "master", "", -1);
    knob->slider.getProperties().set ("accent", Pal::goldKey);
    knob->slider.setTooltip ("Master: drives every macro set to Follow");
    addAndMakeVisible (*knob);
    autoRun = std::make_unique<ComboCell> (e, "autoRun", "Auto-run");
    autoLen = std::make_unique<ComboCell> (e, "autoLen", "Length");
    autoEnd = std::make_unique<ComboCell> (e, "autoEnd", "At release");
    for (auto* c : { autoRun.get(), autoLen.get(), autoEnd.get() }) { c->showTitle = false; addAndMakeVisible (*c); }
    autoRun->box.setTooltip ("First note: the first note after a silence starts the Master sweep (and plays as usual).\n"
                             "Trigger note: MIDI note 0 (C-1) starts it and never makes sound.\n"
                             "Turning the Master or its automation always takes over.");
    autoLen->box.setTooltip ("How long the Master takes to go from 0 to 100 %");
    autoEnd->box.setTooltip ("What the Master does when the notes (or the trigger note) are released");
    for (auto* b : { &reverse, &together }) { b->getProperties().set ("accent", Pal::goldKey); addAndMakeVisible (b); }
    reverse.setTooltip ("Fill in the fall delays so whatever came in last leaves first");
    together.setTooltip ("Set every fall delay to Off: everything drops at once");
    reverse.onClick = [this] { ed.proc.reverseFall(); };
    knob->valueText = [this] { return String (roundToInt (ed.proc.masterEffective.load() * 100.0f)) + " %"; };
    together.onClick = [this] { ed.proc.fallTogether(); };
}

void MasterColumn::resized()
{
    knob->setBounds (6, 18, 104, 104);
    reverse.setBounds (116, 32, getWidth() - 124, 24);
    together.setBounds (116, 62, getWidth() - 124, 24);
    autoRun->setBounds (76, 132, getWidth() - 84, 26);
    autoLen->setBounds (76, 164, getWidth() - 84, 26);
    autoEnd->setBounds (76, 196, getWidth() - 84, 26);
}

void MasterColumn::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (Pal::box);
    g.fillRoundedRectangle (r, 7.0f);
    g.setColour (Pal::gold.withAlpha (0.6f));
    g.drawRoundedRectangle (r, 7.0f, 1.2f);
    g.setColour (Pal::gold);
    g.setFont (uiFont (12.5f, true));
    g.drawText (cap ("MASTER"), 12, 4, 100, 18, Justification::centredLeft);

    const int st = ed.proc.autoState.load();
    g.setColour (st != 0 ? Pal::gold : Pal::faint);
    g.setFont (uiFont (10.5f, true));
    g.drawText (st == 1 ? cap ("AUTO-RUN: RISING") : st == 2 ? cap ("AUTO-RUN: AT 100 %") : st == 3 ? cap ("AUTO-RUN: FALLING") : String(),
                116, 92, getWidth() - 124, 16, Justification::centred);

    g.setColour (Pal::dim);
    g.setFont (uiFont (10.5f, true));
    g.drawText (cap ("AUTO-RUN"), 10, 132, 64, 26, Justification::centredLeft);
    g.drawText (cap ("LENGTH"), 10, 164, 64, 26, Justification::centredLeft);
    g.drawText (cap ("RELEASE"), 10, 196, 64, 26, Justification::centredLeft);
}

void MasterColumn::refresh()
{
    auto& pr = knob->slider.getProperties();
    const float m = ed.proc.masterEffective.load();
    pr.set ("macroCol", Pal::goldKey); pr.set ("lo", 0.0f); pr.set ("hi", m); pr.set ("eff", m);
    knob->repaint();
    repaint (0, 88, getWidth(), 40);
}

//==============================================================================
Colour SweepLabEditor::accentOf (int m) const { return Pal::key (m); }

void SweepLabEditor::select (int m)
{
    if (m == selected) return;
    selected = m;
    for (auto* b : boxes) b->repaint();
    lfoStrip->refresh();
    lfoStrip->repaint();
}

SweepLabEditor::SweepLabEditor (SweepLabProcessor& p) : AudioProcessorEditor (p), proc (p), content (*this)
{
    ith::ownAccent() = Colour (0xff5cc4ff);          // SweepLab's own colour in the Simple skin
    ith::ensureLoaded();
    ith::poll();
    Pal::apply();
    look.refreshColours();
    setLookAndFeel (&look);
    addAndMakeVisible (content);

    // lanes: left = oscillator + its filter, right = noise + its filter
    const int laneW = (baseW - 36) / 2;
    const int lx[2] = { 12, 24 + laneW };
    auto addBox = [this] (int m, Rectangle<int> r) { auto* b = boxes.add (new ModuleBox (*this, m)); b->setBounds (r); content.addAndMakeVisible (b); return b; };
    auto* oscBox = addBox (0, { lx[0], 58, laneW, 196 });
    auto* oflBox = addBox (1, { lx[0], 262, laneW, 112 });
    auto* nzBox  = addBox (2, { lx[1], 58, laneW, 196 });
    auto* nflBox = addBox (3, { lx[1], 262, laneW, 112 });

    auto addKnob = [this] (ModuleBox* box, const char* name, const char* title, int x, int y, bool bip = false)
    {
        auto* k = knobs.add (new Knob (*this, pid (modules()[(size_t) box->module].prefix, name), title, box->module, bip));
        k->setBounds (x, y, 64, 78);
        box->addAndMakeVisible (k);
        return k;
    };
    auto addCombo = [this] (ModuleBox* box, const char* name, const char* title, Rectangle<int> r, bool showTitle = true)
    {
        auto* c = combos.add (new ComboCell (*this, pid (modules()[(size_t) box->module].prefix, name), title, box->module));
        c->showTitle = showTitle;
        c->setBounds (r);
        box->addAndMakeVisible (c);
        return c;
    };

    {   // oscillator
        int x = 12;
        const char* row1[][2] = { { "blend", "Saw / Sq" }, { "pw", "Pulse W." }, { "voices", "Voices" }, { "detune", "Detune" }, { "width", "Width" }, { "pitch", "Pitch" }, { "fine", "Fine" } };
        for (auto& r : row1) { addKnob (oscBox, r[0], r[1], x, 30, String (r[0]) == "pitch" || String (r[0]) == "fine"); x += 66; }
        x = 12;
        const char* row2[][2] = { { "level", "Level" }, { "pan", "Pan" }, { "attack", "Attack" }, { "release", "Release" }, { "glide", "Glide" } };
        for (auto& r : row2) { addKnob (oscBox, r[0], r[1], x, 112, String (r[0]) == "pan"); x += 66; }
    }
    {   // noise
        addKnob (nzBox, "level", "Level", 12, 30);
        addKnob (nzBox, "pan", "Pan", 78, 30, true);
        addKnob (nzBox, "width", "Width", 144, 30);
        addCombo (nzBox, "colour", "Colour", { 230, 30, 130, 40 });
        addCombo (nzBox, "channels", "Channels", { 230, 74, 130, 40 });
        addKnob (nzBox, "attack", "Attack", 12, 112);
        addKnob (nzBox, "release", "Release", 78, 112);
    }
    for (auto* fb : { oflBox, nflBox })   // filters
    {
        addCombo (fb, "type", "Type", { 12, 30, 140, 24 }, false)->box.setTooltip ("Filter type");
        addCombo (fb, "mode", "Mode", { 12, 57, 140, 24 }, false)->box.setTooltip ("Low-pass / high-pass / band-pass");
        addCombo (fb, "slope", "Slope", { 12, 84, 140, 24 }, false)->box.setTooltip ("Slope");
        int x = 168;
        const char* fk[][2] = { { "freq", "Frequency" }, { "res", "Resonance" }, { "drive", "Drive" }, { "mix", "Mix" } };
        for (auto& r : fk) { addKnob (fb, r[0], r[1], x, 28); x += 70; }
    }

    lfoStrip = std::make_unique<LfoStrip> (*this);
    lfoStrip->setBounds (12, 382, baseW - 24, 96);
    content.addAndMakeVisible (*lfoStrip);

    const int colW = 214, gap = 6;
    for (int k = 0; k < numMacros; ++k)
    {
        auto* c = macroCols.add (new MacroColumn (*this, k));
        c->setBounds (12 + k * (colW + gap), 486, colW, 238);
        content.addAndMakeVisible (c);
    }
    master = std::make_unique<MasterColumn> (*this);
    master->setBounds (12 + numMacros * (colW + gap), 486, baseW - 24 - numMacros * (colW + gap), 238);
    content.addAndMakeVisible (*master);

    // header
    presets.setTooltip ("Factory presets, Load, Save As");
    presets.onClick = [this] { presetMenu(); };
    presets.setBounds (190, 12, 120, 26);
    content.addAndMakeVisible (presets);
    osLive = std::make_unique<ComboCell> (*this, "osLive", "Live");
    osRender = std::make_unique<ComboCell> (*this, "osRender", "Render");
    osLive->showTitle = osRender->showTitle = false;
    osLive->setBounds (510, 15, 76, 24);
    osRender->setBounds (660, 15, 76, 24);
    osLive->box.setTooltip ("Oversampling while you play and work. Off = lowest CPU.");
    osRender->box.setTooltip ("Oversampling when REAPER renders or freezes. 4x or 8x for the cleanest result.");
    content.addAndMakeVisible (*osLive);
    content.addAndMakeVisible (*osRender);
    volume = std::make_unique<Knob> (*this, "volume", "Volume", -1, false, true);
    volume->setBounds (baseW - 150, 6, 136, 38);
    content.addAndMakeVisible (*volume);

    themeBtn.setTooltip ("Skins and colours, shared with your other plugins");
    themeBtn.onClick = [this] { theme.setVisible (! theme.isVisible()); theme.toFront (false); };
    themeBtn.setBounds (baseW - 236, 12, 74, 26);
    content.addAndMakeVisible (themeBtn);
    theme.setTopLeftPosition (baseW - theme.panelW - 12, 56);
    theme.onChange = [this] { themeChanged(); };
    content.addChildComponent (theme);

    // size: remembered between opens
    const int saved = proc.editorWidth;
    setResizable (true, true);
    setResizeLimits (roundToInt (baseW * 0.6), roundToInt (baseH * 0.6), baseW * 2, baseH * 2);
    getConstrainer()->setFixedAspectRatio ((double) baseW / (double) baseH);
    const int w = saved > 0 ? jlimit (roundToInt (baseW * 0.6), baseW * 2, saved) : baseW;
    setSize (w, roundToInt (w * (double) baseH / baseW));
    ready = true;
    lfoStrip->refresh();
    timerCallback();
    startTimerHz (30);
}

SweepLabEditor::~SweepLabEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void SweepLabEditor::themeChanged()
{
    Pal::apply();
    look.refreshColours();
    sendLookAndFeelChange();
    for (auto* b : boxes) b->resized();      // the on/off switch sits elsewhere in the Simple skin
    repaint();
}

void SweepLabEditor::paint (Graphics& g) { g.fillAll (Pal::bgBottom); }

void SweepLabEditor::resized()
{
    const float s = (float) getWidth() / (float) baseW;
    content.setBounds (0, 0, baseW, baseH);
    content.setTransform (AffineTransform::scale (s));
    if (ready) proc.editorWidth = getWidth();
}

void SweepLabEditor::Content::paint (Graphics& g)
{
    g.setGradientFill (ColourGradient (Pal::bgTop, 0, 0, Pal::bgBottom, 0, (float) getHeight(), false));
    g.fillAll();
    g.setColour (Pal::header);
    g.fillRect (0, 0, getWidth(), 50);
    g.setColour (Pal::simple() ? Pal::blue : Pal::panelEdge);
    g.drawHorizontalLine (50, 0.0f, (float) getWidth());

    g.setColour (Pal::title);
    g.setFont (uiFont (22.0f, true));
    g.drawText ("SweepLab", 14, 4, 160, 28, Justification::centredLeft);
    g.setColour (Pal::dim);
    g.setFont (uiFont (10.5f));
    g.drawText ("v" JucePlugin_VersionString, 15, 31, 100, 13, Justification::centredLeft);
    g.setFont (uiFont (11.5f));
    g.drawText (ed.presetName, 318, 13, 150, 24, Justification::centredLeft, true);

    g.setFont (uiFont (9.5f, true));
    g.setColour (Pal::dim);
    g.drawText (cap ("OVERSAMPLING"), 470, 1, 266, 13, Justification::centred);
    g.setColour (Pal::dim);
    g.setFont (uiFont (10.5f, true));
    g.drawText (cap ("LIVE"), 466, 15, 40, 24, Justification::centredRight);
    g.drawText (cap ("RENDER"), 590, 15, 66, 24, Justification::centredRight);
    const int now = ed.proc.osNow.load();
    g.setColour (Pal::dim);
    g.drawText ("now: " + osChoices()[now], 744, 15, 90, 24, Justification::centredLeft);

    // signal flow arrows between the boxes
    g.setColour (Pal::faint);
    for (int x : { 12 + (baseW - 36) / 4, 24 + (baseW - 36) / 2 + (baseW - 36) / 4 })
    {
        Path a;
        a.addTriangle ((float) x - 6, 255.0f, (float) x + 6, 255.0f, (float) x, 261.0f);
        g.fillPath (a);
    }
}

void SweepLabEditor::presetMenu()
{
    PopupMenu m;
    m.addSectionHeader ("Factory");
    const auto names = SweepLabProcessor::factoryPresetNames();
    for (int i = 0; i < names.size(); ++i)
        m.addItem (names[i], [this, i, names] { proc.loadFactoryPreset (i); presetName = names[i]; content.repaint(); });
    m.addSeparator();
    m.addItem ("Load preset...", [this]
    {
        chooser = std::make_unique<FileChooser> ("Load SweepLab preset", File(), "*.sweeplab");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (f == File()) return;
            if (auto xml = XmlDocument::parse (f))
            {
                const int keepW = proc.editorWidth;
                proc.stateFromXml (*xml);
                proc.editorWidth = keepW;
                presetName = f.getFileNameWithoutExtension();
                content.repaint();
            }
        });
    });
    m.addItem ("Save preset as...", [this]
    {
        chooser = std::make_unique<FileChooser> ("Save SweepLab preset", File(), "*.sweeplab");
        chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                              [this] (const FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == File()) return;
            f = f.withFileExtension ("sweeplab");
            if (auto xml = proc.stateToXml())
            {
                if (auto* extra = xml->getChildByName ("SWEEPLAB")) extra->removeAttribute ("editorW");
                xml->writeTo (f);
                presetName = f.getFileNameWithoutExtension();
                content.repaint();
            }
        });
    });
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (&presets));
}

void SweepLabEditor::timerCallback()
{
    if (++pollTicks >= 30) { pollTicks = 0; if (! theme.isVisible() && ith::poll()) themeChanged(); }      // picked in another plugin
    for (auto* k : knobs) k->refresh();
    for (auto* b : boxes) b->repaint (0, 0, b->getWidth(), 26);
    lfoStrip->refresh();
    for (auto* c : macroCols) c->refresh();
    master->refresh();
    content.repaint (740, 12, 100, 30);
}
