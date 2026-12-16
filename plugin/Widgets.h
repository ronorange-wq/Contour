#pragma once
#include "Processor.h"

namespace theme
{
using C = juce::Colour;
const C background { 0xff0c1416 }, row { 0xff1a2124 }, panel { 0xff111a1c }, hairline { 0xff3a4346 }, grid { 0xff1c2629 }, field { 0xff1e2629 }, outline { 0xff3b4447 };
const C text { 0xffe8ecec }, dim { 0xff878f92 }, silver { 0xffd9dddd }, mint { 0xff21e5ba }, amber { 0xffffa33e }, lavender { 0xffd1a4fa };
inline const juce::String minus = juce::String::fromUTF8 ("\xe2\x88\x92"), infinity = juce::String::fromUTF8 ("\xe2\x88\x92\xe2\x88\x9e"), delta = juce::String::fromUTF8 ("\xce\x94"), bullet = juce::String::fromUTF8 ("\xe2\x80\xa2"), times = juce::String::fromUTF8 ("\xc3\x97"), ellipsis = juce::String::fromUTF8 ("\xe2\x80\xa6");
juce::Font font (float height, bool medium = false);
void text_ (juce::Graphics&, const juce::String&, juce::Rectangle<float>, float size, juce::Colour, juce::Justification = juce::Justification::centredLeft, bool medium = false);
void chevron (juce::Graphics&, juce::Point<float> centre, float w, bool up, juce::Colour);
void focusRing (juce::Graphics&, const juce::Component&, float radius = 8);
struct LookAndFeel final : juce::LookAndFeel_V4
{
    LookAndFeel();
    void drawPopupMenuBackground (juce::Graphics&, int, int) override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>&, bool, bool, bool, bool, bool, const juce::String&, const juce::String&, const juce::Drawable*, const juce::Colour*) override;
    juce::Font getPopupMenuFont() override { return font (15); }
    juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
    void drawTooltip (juce::Graphics&, const juce::String&, int, int) override;
};
}

// Button whose look is a vector paint function. Keeps JUCE's keyboard and accessibility behaviour.
class PaintButton final : public juce::Button
{
public:
    using Paint = std::function<void (juce::Graphics&, juce::Rectangle<float>, bool over, bool down)>;
    PaintButton (const juce::String& title, const juce::String& tip, Paint p) : Button (title), painter (std::move (p)) { setTitle (title); setTooltip (tip); }
    std::function<void()> onContext;
    void mouseDown (const juce::MouseEvent& e) override { if (e.mods.isPopupMenu() && onContext) onContext(); else Button::mouseDown (e); }
    void paintButton (juce::Graphics& g, bool o, bool d) override { painter (g, getLocalBounds().toFloat(), o, d); if (hasKeyboardFocus (false)) theme::focusRing (g, *this); }
private:
    Paint painter;
};

// Numeric control bound to a host parameter: drag (Shift = fine), click to type, double-click to reset, arrows.
class ParamControl : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    using Source = std::function<juce::RangedAudioParameter&()>;
    ParamControl (ContourProcessor&, const juce::String& title, Source, bool horizontal);
    std::function<juce::String()> liveText; // e.g. the interpolated value while morphing
    std::function<float (float)> constrain;  // plain value
    std::function<double()> liveNorm;
    std::function<void()> onEdit; // before a user change, not on reset
    juce::String valueText() const;
    juce::String getTooltip() override { return getTitle() + "  " + valueText() + (hint.isNotEmpty() ? "\n" + hint : juce::String()); }
    void setPlain (float); void openEditor (const juce::String& initial = {});
    bool isEditing() const { return editor != nullptr; }
    juce::String hint { "Drag, Shift-drag for fine, click to type, double-click to reset" };

    void mouseDown (const juce::MouseEvent&) override; void mouseDrag (const juce::MouseEvent&) override; void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override; void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override; void focusGained (FocusChangeType) override { repaint(); } void focusLost (FocusChangeType) override { repaint(); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;
protected:
    juce::RangedAudioParameter& param() const { return source(); }
    float norm() const { return param().getValue(); }
    ContourProcessor& proc;
private:
    void timerCallback() override { stopTimer(); openEditor(); }
    void setNorm (float, bool gesture, bool reset = false); void finishDrag();
    Source source; bool horizontal, dragging = false, moved = false; float dragNorm = 0; juce::Point<float> last; juce::RangedAudioParameter* dragParam = nullptr;
    std::unique_ptr<juce::TextEditor> editor;
};

class ValueField final : public ParamControl
{
public:
    ValueField (ContourProcessor& p, const juce::String& title, Source s, bool boxed, float size = 20, juce::Justification j = juce::Justification::centred) : ParamControl (p, title, std::move (s), false), box (boxed), fontSize (size), just (j) { setMouseCursor (juce::MouseCursor::UpDownResizeCursor); }
    void paint (juce::Graphics&) override;
private:
    bool box; float fontSize; juce::Justification just;
};

class ParamSlider final : public ParamControl
{
public:
    ParamSlider (ContourProcessor& p, const juce::String& title, Source s, bool flip = false) : ParamControl (p, title, std::move (s), true), flipped (flip) { hint = "Drag, Shift-drag for fine, Enter to type, double-click to reset"; }
    void paint (juce::Graphics&) override;
private:
    bool flipped;
};

void drawSlider (juce::Graphics&, juce::Rectangle<float>, float pos);
