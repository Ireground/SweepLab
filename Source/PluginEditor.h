#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "ThemePanel.h"

// Colours of the current skin (shared Ireground theme). Pal::apply() refills them when the theme changes.
namespace Pal
{
    inline juce::Colour bgTop, bgBottom, panel, btn, btnOver, panelEdge, text, dim, faint, blue, gold, box, header, title;
    inline int style = 0;
    inline bool simple() { return style == 4; }
    void apply();
    juce::Colour fit (juce::Colour);      // darker on light skins, so it stays readable

    // controls remember which colour they use, not the colour itself, so they follow the skin
    constexpr int mainKey = -1, macroKey = 100, goldKey = 200, noKey = -100;
    juce::Colour key (int);               // 0.. = module, macroKey + n, goldKey, mainKey
    inline juce::Colour macro (int i) { return key (macroKey + i); }
}

juce::Font uiFont (float h, bool bold = false);

class SweepLook : public juce::LookAndFeel_V4
{
public:
    SweepLook() { refreshColours(); }
    void refreshColours();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
};

class SweepLabEditor;

//==============================================================================
// Slider with right-click, press callback and Shift+drag = whole octaves (for Pitch)
class KnobSlider : public juce::Slider
{
public:
    std::function<void()> onPress, onRightClick;
    bool octaveSnap = false;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    double snapValue (double v, DragMode) override;
private:
    bool rightDown = false;
};

class Knob : public juce::Component
{
public:
    Knob (SweepLabEditor&, const juce::String& paramId, const juce::String& title, int module, bool bipolar = false, bool compact = false);
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();   // modulation rings (timer)

    KnobSlider slider;
    std::function<juce::String()> valueText;   // overrides the value shown under the knob
    juce::String paramId;
    int module, modIndex;

private:
    void showMenu();
    SweepLabEditor& ed;
    juce::RangedAudioParameter* param;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attach;
    juce::String title;
    bool compact;
    int lastMacro = -2;
    float lastEff = -1.0f, lastDepth = -1.0f, lastLo = -1.0f, lastHi = -1.0f;
};

class ComboCell : public juce::Component
{
public:
    ComboCell (SweepLabEditor&, const juce::String& paramId, const juce::String& title, int module = -1);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    juce::ComboBox box;
    bool showTitle = true;
    std::function<void()> onPress;
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attach;
    juce::String title;
};

//==============================================================================
class ModuleBox : public juce::Component
{
public:
    ModuleBox (SweepLabEditor&, int module);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    int module;
    juce::ToggleButton power;
private:
    SweepLabEditor& ed;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> attach;
};

class LfoStrip : public juce::Component
{
public:
    explicit LfoStrip (SweepLabEditor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();
private:
    struct Page
    {
        std::unique_ptr<ComboCell> shape, mode, div, t1, t2;
        std::unique_ptr<Knob> rate, a1, a2;
    };
    SweepLabEditor& ed;
    std::array<Page, 4> pages;
    juce::Rectangle<int> wave { 14, 34, 96, 50 };
    float shapeAt (int shape, float ph) const;
};

class RangeRow : public juce::Component, public juce::SettableTooltipClient
{
public:
    RangeRow (SweepLabEditor&, int modIndex, int macro);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    int modIndex, macro;
private:
    juce::Rectangle<float> track() const;
    float snap (float norm, bool shift) const;
    SweepLabEditor& ed;
    int dragging = 0;   // 1 start, 2 end
};

class MacroColumn : public juce::Component
{
public:
    MacroColumn (SweepLabEditor&, int index);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void refresh();
private:
    void delayMenu (bool rise);
    void rebuildRows();
    SweepLabEditor& ed;
    int index;
    std::unique_ptr<Knob> knob;
    juce::TextButton follow { "Follow" }, rise, fall;
    juce::Slider start;
    juce::Viewport view;
    juce::Component list;
    juce::OwnedArray<RangeRow> rows;
    std::vector<int> shown;
};

class MasterColumn : public juce::Component
{
public:
    explicit MasterColumn (SweepLabEditor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();
private:
    SweepLabEditor& ed;
    std::unique_ptr<Knob> knob;
    std::unique_ptr<ComboCell> autoRun, autoLen, autoEnd;
    juce::TextButton reverse { "Reverse fall" }, together { "Fall together" };
};

//==============================================================================
class SweepLabEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    static constexpr int baseW = 1120, baseH = 732;

    explicit SweepLabEditor (SweepLabProcessor&);
    ~SweepLabEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

    SweepLabProcessor& proc;
    int selected = 0;   // module whose LFO is shown
    void select (int module);
    juce::Colour accentOf (int module) const;

private:
    void timerCallback() override;
    void presetMenu();
    void themeChanged();

    struct Content : public juce::Component
    {
        explicit Content (SweepLabEditor& e) : ed (e) {}
        void paint (juce::Graphics&) override;
        SweepLabEditor& ed;
    };

    SweepLook look;
    Content content;
    juce::TooltipWindow tips { this, 600 };
    juce::OwnedArray<ModuleBox> boxes;
    juce::OwnedArray<Knob> knobs;
    juce::OwnedArray<ComboCell> combos;
    std::unique_ptr<LfoStrip> lfoStrip;
    juce::OwnedArray<MacroColumn> macroCols;
    std::unique_ptr<MasterColumn> master;
    std::unique_ptr<ComboCell> osLive, osRender;
    std::unique_ptr<Knob> volume;
    juce::TextButton presets { "Presets" }, themeBtn { "Theme" };
    ThemePanel theme;
    int pollTicks = 0;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String presetName { "Riser" };
    bool ready = false;

    friend class Knob;
    friend class LfoStrip;
    friend class MacroColumn;
};
