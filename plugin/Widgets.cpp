#include "Widgets.h"
#include "ContourAssets.h"

namespace theme
{
juce::Font font (float h, bool medium)
{
    static const auto regular = juce::Typeface::createSystemTypefaceFor (Assets::InterRegular_otf, Assets::InterRegular_otfSize);
    static const auto mediumFace = juce::Typeface::createSystemTypefaceFor (Assets::InterMedium_otf, Assets::InterMedium_otfSize);
    return juce::Font (juce::FontOptions (medium ? mediumFace : regular).withHeight (h * 1.21f).withFeatureEnabled (juce::FontFeatureTag ("tnum")));
}
void text_ (juce::Graphics& g, const juce::String& t, juce::Rectangle<float> r, float size, C c, juce::Justification j, bool medium) { g.setFont (font (size, medium)); g.setColour (c); g.drawText (t, r, j, false); }
void chevron (juce::Graphics& g, juce::Point<float> c, float w, bool up, C col)
{
    juce::Path p; const float h = w * 0.27f * (up ? -1.0f : 1.0f); p.startNewSubPath (c.x - w / 2, c.y - h); p.lineTo (c.x, c.y + h); p.lineTo (c.x + w / 2, c.y - h);
    g.setColour (col); g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
void focusRing (juce::Graphics& g, const juce::Component& c, float radius) { g.setColour (text.withAlpha (0.75f)); g.drawRoundedRectangle (c.getLocalBounds().toFloat().reduced (1), radius, 1.4f); }

LookAndFeel::LookAndFeel()
{
    setDefaultSansSerifTypeface (font (14).getTypefacePtr());
    setColour (juce::PopupMenu::backgroundColourId, field); setColour (juce::PopupMenu::textColourId, text); setColour (juce::PopupMenu::highlightedBackgroundColourId, mint.withAlpha (0.18f));
    setColour (juce::TextEditor::backgroundColourId, background); setColour (juce::TextEditor::textColourId, text); setColour (juce::TextEditor::outlineColourId, outline); setColour (juce::TextEditor::focusedOutlineColourId, mint);
    setColour (juce::TextEditor::highlightColourId, mint.withAlpha (0.35f)); setColour (juce::CaretComponent::caretColourId, mint);
}
void LookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int w, int h) { g.fillAll (field); g.setColour (outline); g.drawRect (0, 0, w, h); }
void LookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& a, bool sep, bool active, bool hot, bool ticked, bool sub, const juce::String& t, const juce::String& key, const juce::Drawable*, const C*)
{
    auto r = a.toFloat(); if (sep) { g.setColour (outline); g.fillRect (r.withSizeKeepingCentre (r.getWidth() - 16, 1)); return; }
    if (hot && active) { g.setColour (mint.withAlpha (0.18f)); g.fillRoundedRectangle (r.reduced (4, 1), 4); }
    if (ticked) { g.setColour (mint); g.fillEllipse (r.getX() + 11, r.getCentreY() - 3, 6, 6); }
    text_ (g, t, r.withTrimmedLeft (26), 14, active ? ticked ? mint : text : dim); if (key.isNotEmpty()) text_ (g, key, r.withTrimmedRight (10), 12, dim, juce::Justification::centredRight);
    if (sub) { juce::Path p; const float x = r.getRight() - 14, y = r.getCentreY(); p.addTriangle (x, y - 4, x, y + 4, x + 5, y); g.setColour (dim); g.fillPath (p); }
}
juce::Rectangle<int> LookAndFeel::getTooltipBounds (const juce::String& t, juce::Point<int> p, juce::Rectangle<int> area)
{
    int w = 0; const auto lines = juce::StringArray::fromLines (t); for (auto& l : lines) w = std::max (w, (int) juce::GlyphArrangement::getStringWidth (font (12.5f), l) + 22);
    const int h = lines.size() * 18 + 10; return juce::Rectangle<int> (p.x > area.getCentreX() ? p.x - w - 8 : p.x + 14, p.y > area.getCentreY() ? p.y - h - 6 : p.y + 16, w, h).constrainedWithin (area);
}
void LookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& t, int w, int h)
{
    g.fillAll (field); g.setColour (outline); g.drawRect (0, 0, w, h); const auto lines = juce::StringArray::fromLines (t);
    for (int i = 0; i < lines.size(); ++i) text_ (g, lines[i], { 10, 5.0f + (float) i * 18, (float) w - 12, 18 }, 12.5f, i ? dim : text);
}
}

ParamControl::ParamControl (ContourProcessor& p, const juce::String& title, Source s, bool h) : proc (p), source (std::move (s)), horizontal (h) { setTitle (title); setWantsKeyboardFocus (true); }
juce::String ParamControl::valueText() const { return liveText ? liveText() : param().getCurrentValueAsText(); }
void ParamControl::setNorm (float n, bool gesture, bool reset)
{
    auto& p = dragParam ? *dragParam : param(); n = juce::jlimit (0.0f, 1.0f, n); if (constrain) n = p.convertTo0to1 (constrain (p.convertFrom0to1 (n)));
    if (gesture) { proc.beginEdit(); p.beginChangeGesture(); } if (onEdit && ! reset) onEdit(); p.setValueNotifyingHost (n); if (gesture) { p.endChangeGesture(); proc.endEdit(); } repaint();
}
void ParamControl::setPlain (float v) { setNorm (param().convertTo0to1 (v), true); }
void ParamControl::mouseDown (const juce::MouseEvent& e)
{
    stopTimer(); if (e.mods.isPopupMenu()) { openEditor(); return; }
    dragging = true; moved = false; last = e.position; dragParam = &param(); dragNorm = norm();
}
void ParamControl::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging || (! moved && e.getDistanceFromDragStart() < 3)) return;
    if (! moved) { moved = true; proc.beginEdit(); dragParam->beginChangeGesture(); if (horizontal) last = e.getMouseDownPosition().toFloat(); }
    const auto d = e.position - last; last = e.position;
    dragNorm = juce::jlimit (0.0f, 1.0f, dragNorm + (horizontal ? d.x / (float) getWidth() : -d.y / 260.0f) * (e.mods.isShiftDown() ? 0.1f : 1.0f)); setNorm (dragNorm, false);
}
void ParamControl::finishDrag() { if (moved) { dragParam->endChangeGesture(); proc.endEdit(); } dragging = moved = false; dragParam = nullptr; }
void ParamControl::mouseUp (const juce::MouseEvent& e)
{
    const bool click = dragging && ! moved && e.getNumberOfClicks() == 1; finishDrag(); if (click && ! horizontal) startTimer (juce::MouseEvent::getDoubleClickTimeout() + 20);
}
void ParamControl::mouseDoubleClick (const juce::MouseEvent&) { stopTimer(); finishDrag(); setNorm (param().getDefaultValue(), true, true); }
void ParamControl::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) { if (! dragging && ! w.isInertial) setNorm (norm() + w.deltaY * (e.mods.isShiftDown() ? 0.02f : 0.12f), true); }
bool ParamControl::keyPressed (const juce::KeyPress& k)
{
    const int c = k.getKeyCode(); const auto ch = k.getTextCharacter(); const float f = k.getModifiers().isShiftDown() ? 0.002f : 0.02f;
    if (c == juce::KeyPress::upKey || c == juce::KeyPress::rightKey) { setNorm (norm() + f, true); return true; }
    if (c == juce::KeyPress::downKey || c == juce::KeyPress::leftKey) { setNorm (norm() - f, true); return true; }
    if (c == juce::KeyPress::homeKey) { setNorm (param().getDefaultValue(), true, true); return true; }
    if (c == juce::KeyPress::returnKey) { openEditor(); return true; }
    if (! k.getModifiers().isCommandDown() && (ch == '-' || ch == '.')) { openEditor (juce::String::charToString (ch)); return true; }
    return false;
}
void ParamControl::openEditor (const juce::String& initial)
{
    auto* parent = getParentComponent(); if (parent == nullptr) return;
    editor = std::make_unique<juce::TextEditor>(); editor->setTitle (getTitle()); editor->setFont (theme::font (19)); editor->setJustification (juce::Justification::centred);
    editor->setText (initial.isNotEmpty() ? initial : param().getCurrentValueAsText(), false);
    auto r = getBounds().withSizeKeepingCentre (std::max (getWidth(), 110), 36); editor->setBounds (r.constrainedWithin (parent->getLocalBounds())); parent->addAndMakeVisible (*editor);
    if (initial.isEmpty()) editor->selectAll(); else editor->moveCaretToEnd(); editor->grabKeyboardFocus();
    auto* target = &param();
    const auto close = [sp = juce::Component::SafePointer<ParamControl> (this)] { juce::MessageManager::callAsync ([sp] { if (sp) { sp->editor.reset(); sp->repaint(); } }); };
    editor->onEscapeKey = close; editor->onFocusLost = close;
    editor->onReturnKey = [this, target, close] { const auto t = editor->getText(); if (t.containsAnyOf ("0123456789") || t.containsIgnoreCase ("mute") || t.containsIgnoreCase ("inf")) { dragParam = target; setNorm (target->getValueForText (t), true); dragParam = nullptr; } close(); };
}
std::unique_ptr<juce::AccessibilityHandler> ParamControl::createAccessibilityHandler()
{
    struct Value final : juce::AccessibilityValueInterface
    {
        explicit Value (ParamControl& o) : c (o) {} bool isReadOnly() const override { return false; } double getCurrentValue() const override { return c.norm(); } juce::String getCurrentValueAsString() const override { return c.valueText(); }
        void setValue (double v) override { c.setNorm ((float) v, true); } void setValueAsString (const juce::String& s) override { c.setNorm (c.param().getValueForText (s), true); }
        AccessibleValueRange getRange() const override { return { { 0.0, 1.0 }, 0.01 }; } ParamControl& c;
    };
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::slider, juce::AccessibilityActions().addAction (juce::AccessibilityActionType::press, [this] { openEditor(); }), juce::AccessibilityHandler::Interfaces { std::make_unique<Value> (*this) });
}

void ValueField::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat(); if (box) { g.setColour (theme::field); g.fillRoundedRectangle (r, 8); }
    if (! isEditing()) theme::text_ (g, valueText(), r, fontSize, theme::text.withAlpha (isEnabled() ? 1.0f : 0.4f), just); if (hasKeyboardFocus (false)) theme::focusRing (g, *this);
}
void drawSlider (juce::Graphics& g, juce::Rectangle<float> r, float pos)
{
    const float y = r.getCentreY(), x0 = r.getX() + 8, x1 = r.getRight() - 8, x = x0 + (x1 - x0) * pos;
    g.setColour (juce::Colour (0xff4a5154)); g.fillRoundedRectangle (x0 - 8, y - 2.5f, x1 - x0 + 16, 5, 2.5f); g.setColour (theme::mint.darker (0.08f)); g.fillRoundedRectangle (x0 - 8, y - 2.5f, x - x0 + 8, 5, 2.5f);
    g.setColour (theme::background); g.fillEllipse (x - 7, y - 7, 14, 14); g.setColour (theme::mint); g.drawEllipse (x - 7, y - 7, 14, 14, 2.4f);
}
void ParamSlider::paint (juce::Graphics& g) { float n = liveNorm ? (float) liveNorm() : norm(); drawSlider (g, getLocalBounds().toFloat(), flipped ? 1 - n : n); if (hasKeyboardFocus (false)) theme::focusRing (g, *this); }
