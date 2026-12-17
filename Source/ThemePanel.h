#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "IregroundTheme.h"

namespace ui
{
    juce::Font font (float size, bool bold = false);
    juce::Colour fill();        // colour of a selected button
    juce::Colour button (bool over);
    float round();              // corner radius of buttons
    juce::String label (const juce::String&);      // the Simple skin writes "Osc filter" instead of "OSC FILTER"
    // a knob in the current skin: r = radius of the value ring, pos = 0..1
    void knob (juce::Graphics&, juce::Point<float> centre, float r, float start, float end, float pos, bool bipolar,
               juce::Colour accent, bool enabled, bool hot, float ringAlpha = 1.0f);
    void powerIcon (juce::Graphics&, juce::Rectangle<float>, juce::Colour);
}

// Skins and theme adjustments, shared with the other Ireground plugins
class ThemePanel : public juce::Component, private juce::ChangeListener
{
public:
    // wide: two columns, for low windows
    explicit ThemePanel (bool isWide = false) : wide (isWide), panelW (isWide ? 680 : 340), panelH (isWide ? 226 : 352) { setSize (panelW, panelH); }
    ~ThemePanel() override { if (picker != nullptr) picker->removeChangeListener (this); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent& e) override { if (dragSlider >= 0) setSlider (dragSlider, e.position.x); }
    void mouseUp (const juce::MouseEvent&) override     { if (dragSlider >= 0) { dragSlider = -1; changed (true); } }
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    std::function<void()> onChange;
    const bool wide;
    const int panelW, panelH;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    using R = juce::Rectangle<float>;
    // the plugin's own skin (if it has one) comes first
    static int skinAt (int i) { return ith::localSkin().used ? (i == 0 ? ith::numSkins : i - 1) : i; }
    R skinArea (int i) const   { const float n = (float) ith::skinCount(), w = ((float) panelW - 32.0f - 6.0f * (n - 1.0f)) / n; return { 16.0f + (float) i * (w + 6.0f), 46.0f, w, 28.0f }; }
    float col2() const { return wide ? 354.0f : 16.0f; }
    R sliderArea (int k) const { return { k == 0 ? 16.0f : col2(), k == 0 ? 102.0f : wide ? 152.0f : 270.0f, 308.0f, 22.0f }; }
    R accentArea (int i) const { return { 16.0f + (float) i * 34.5f, 154.0f, 26.0f, 26.0f }; }
    R tintArea (int i) const   { return { col2() + (float) i * 34.5f, wide ? 100.0f : 212.0f, 26.0f, 26.0f }; }
    R resetArea() const { return { 16.0f, (float) panelH - 36.0f, 116.0f, 26.0f }; }
    R closeArea() const { return { (float) panelW - 38.0f, 12.0f, 22.0f, 22.0f }; }
    void setSlider (int which, float x);
    void changed (bool store);
    int dragSlider = -1;
    juce::Component::SafePointer<juce::ColourSelector> picker;
};
