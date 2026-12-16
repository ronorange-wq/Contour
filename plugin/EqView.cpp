#include "Editor.h"
using namespace contour;

EqView::EqView (ContourEditor& e) : ed (e) { setWantsKeyboardFocus (true); setTitle ("Filter editor"); setDescription ("Arrow keys move the selected handle. Tab key h or l selects the key high-pass or low-pass."); }
float EqView::pxPerDb() const { if (dragging >= 0 && dragScale > 0) return dragScale; return ed.proc.layout.tab == 1 ? 208.0f / 36 : ed.view.mixed[sShelfRange] < -24.5f || ed.view.scalars[(size_t) ed.view.slot][sShelfRange] < -24.5f ? 4.0f : 8.0f; }
juce::Point<float> EqView::handle (int i) const
{
    const auto& m = ed.view.mixed;
    if (ed.proc.layout.tab == 0) return { xOf (std::exp (m[sShelfLogHz])), zero - m[sShelfRange] * 0.5f * pxPerDb() };
    return { xOf (std::exp (m[i == 0 ? sHpLogHz : sLpLogHz])), zero + 3.01f * pxPerDb() * (1 - m[i == 0 ? sHpOff : sLpOff]) };
}
int EqView::handleAt (juce::Point<float> p) const
{
    int best = -1; float d = 22; const int n = ed.proc.layout.tab == 0 ? 1 : 2;
    for (int i = 0; i < n; ++i) if (const float v = handle (i).getDistanceFrom (p); v < d) { d = v; best = i; }
    return best;
}

void EqView::paint (juce::Graphics& g)
{
    using namespace theme; const bool key = ed.proc.layout.tab == 1; const auto& m = ed.view.mixed; const float px = pxPerDb();
    g.setColour (grid); const double marks[] { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 }; const char* names[] { "20 Hz", "50", "100", "200", "500", "1 k", "2 k", "5 k", "10 k", "20 k" };
    for (double dec = 10; dec < 20000; dec *= 10) for (int k = 1; k < 10; ++k) if (const double f = dec * k; f > 20 && f < 20000) g.fillRect (xOf (f) - 0.5f, top, 1.0f, bottom - top);
    const int stepDb = key ? 6 : px < 5 ? 12 : 6; const int lowest = key ? 36 : px < 5 ? 48 : 24;
    for (int d = 0; d <= lowest; d += stepDb)
    {
        const float y = zero + (float) d * px; g.setColour (d ? grid : hairline); g.fillRect (left, y - 0.5f, right - left, 1.0f);
        g.setColour (dim); g.fillRect (right, y - 0.5f, 11.0f, 1.0f); text_ (g, d ? minus + juce::String (d) : juce::String ("0 dB"), { 1477, std::min (y, bottom - 3) - 14, 58, 28 }, 18.5f, text);
    }
    for (int i = 0; i < 10; ++i) { const float x = xOf (marks[i]); g.setColour (dim); g.fillRect (x - 0.5f, bottom, 1.0f, 8.0f); text_ (g, names[i], juce::Rectangle<float> (x - 45, bottom + 10, 90, 28).translated (i == 0 ? 11.0f : i == 9 ? 4.0f : 0, 0), 20, text, juce::Justification::centred); }
    g.setColour (hairline); g.fillRect (left, bottom, right - left, 1.0f); g.fillRect (right, top, 1.0f, bottom - top);

    g.saveState(); g.reduceClipRegion (juce::Rectangle<float> (left, top, right - left, bottom - top).toNearestInt());
    // Spectra: -96..0 dBFS over the plot height, 0 dB = full-scale sine.
    const auto trace = [&] (const std::array<float, Spectra::points>& s, C line, C fillTop, C fillBottom)
    {
        juce::Path p; p.startNewSubPath (left, bottom + 2);
        for (int i = 0; i < Spectra::points; ++i) p.lineTo (left + (right - left) * (float) i / (Spectra::points - 1), juce::jmin (bottom + 2, top + 8 + (bottom - top - 8) * -s[(size_t) i] / 96.0f));
        auto f = p; f.lineTo (right, bottom + 2); f.closeSubPath(); g.setGradientFill ({ fillTop, 0, top, fillBottom, 0, bottom, false }); g.fillPath (f); g.setColour (line); g.strokePath (p, juce::PathStrokeType (1.2f));
    };
    trace (ed.spectra.pre, silver.withAlpha (0.55f), silver.withAlpha (0.35f), silver.withAlpha (0.08f));
    if (key) trace (ed.spectra.key, lavender.withAlpha (0.95f), lavender.withAlpha (0.40f), lavender.withAlpha (0.06f));
    else trace (ed.spectra.post, amber.withAlpha (0.85f), amber.withAlpha (0.10f), amber.withAlpha (0.02f));

    const auto response = [&] (auto&& dbAt) { juce::Path p; for (float x = left; x <= right + 1; x += 3) { const float y = juce::jmin (bottom + 20, zero - (float) dbAt (hzAt (x)) * px); if (x == left) p.startNewSubPath (x, y); else p.lineTo (x, y); } return p; };
    if (! key)
    {
        const double fc = std::exp ((double) m[sShelfLogHz]), live = ed.view.tele.hitMs < 0 && ! ed.view.live ? ed.view.shelfDbAt (1e9) : ed.view.tele.shelfDb, limit = m[sShelfRange];
        const auto now = response ([&] (double f) { return ampToDb (shelfMagnitude (f, fc, live)); }); const auto deep = response ([&] (double f) { return ampToDb (shelfMagnitude (f, fc, limit)); });
        auto between = now; for (float x = right + 1; x >= left; x -= 3) between.lineTo (x, zero - (float) ampToDb (shelfMagnitude (hzAt (x), fc, limit)) * px); between.closeSubPath();
        g.setColour (amber.withAlpha (0.10f)); g.fillPath (between);
        const float on = m[sShelfOn] > 0 ? 1.0f : 0.35f; juce::Path dashed; const float dash[] { 9, 6 }; juce::PathStrokeType (2.0f).createDashedStroke (dashed, deep, dash, 2);
        g.setColour (amber.withAlpha (0.8f * on)); g.fillPath (dashed); g.setColour (amber.withAlpha (on)); g.strokePath (now, juce::PathStrokeType (3.2f));
    }
    else
    {
        const double hp = std::exp ((double) m[sHpLogHz]), lp = std::exp ((double) m[sLpLogHz]);
        const auto edge = [&] (double f, double fc, bool high, int base) { return m[(size_t) base] + m[(size_t) base + 1] * butterworthMagnitude (f, fc, high, 1) + m[(size_t) base + 2] * butterworthMagnitude (f, fc, high, 2); };
        const auto p = response ([&] (double f) { return ampToDb (edge (f, hp, true, sHpOff) * edge (f, lp, false, sLpOff)); });
        auto f = p; f.lineTo (right, bottom + 22); f.lineTo (left, bottom + 22); f.closeSubPath(); g.setGradientFill ({ lavender.withAlpha (0.22f), 0, zero, lavender.withAlpha (0.03f), 0, bottom, false }); g.fillPath (f);
        g.setColour (lavender); g.strokePath (p, juce::PathStrokeType (3.0f));
    }
    g.restoreState();
    for (int i = 0; i < (key ? 2 : 1); ++i)
    {
        const auto h = handle (i); const bool off = key ? m[i == 0 ? sHpOff : sLpOff] > 0.5f : m[sShelfOn] < 0.5f; const auto c = (key ? lavender : amber).withAlpha (off ? 0.4f : 1.0f);
        g.setColour (c); g.fillEllipse (h.x - 10, h.y - 10, 20, 20); g.setColour (background); g.fillEllipse (h.x - 6.5f, h.y - 6.5f, 13, 13); g.setColour (text); g.drawEllipse (h.x - 5.5f, h.y - 5.5f, 11, 11, 2);
        if (hasKeyboardFocus (false) && active == i) { g.setColour (c.withAlpha (0.6f)); g.drawEllipse (h.x - 15, h.y - 15, 30, 30, 1.5f); }
    }
    if (dragging >= 0)
    {
        const auto h = handle (dragging); const auto& pf = ed.active (key ? dragging == 0 ? ids::hpFreq : ids::lpFreq : ids::shelfFreq); auto t = pf.getCurrentValueAsText(); if (! key) t << "   max cut " << ed.active (ids::shelfRange).getCurrentValueAsText();
        const float w = juce::GlyphArrangement::getStringWidth (font (17), t) + 24; juce::Rectangle<float> r (juce::jlimit (left, right - w, h.x + 18), juce::jmax (top, h.y - 42), w, 30); g.setColour (panel); g.fillRoundedRectangle (r, 6); g.setColour (key ? lavender : amber); g.drawRoundedRectangle (r, 6, 1); text_ (g, t, r, 17, text, juce::Justification::centred);
    }
}

juce::RangedAudioParameter& EqView::P (ids::SceneParam p) const { return ed.proc.sceneParam (dragSlot, p); }
static void write (juce::RangedAudioParameter& p, double plain) { p.setValueNotifyingHost (p.convertTo0to1 ((float) juce::jlimit ((double) p.getNormalisableRange().start, (double) p.getNormalisableRange().end, plain))); }
static double plain (juce::RangedAudioParameter& p) { return p.convertFrom0to1 (p.getValue()); }
void EqView::nudge (int h, float oct, float db)
{
    const bool key = ed.proc.layout.tab == 1; auto& pf = P (key ? h == 0 ? ids::hpFreq : ids::lpFreq : ids::shelfFreq);
    dragHz = juce::jlimit (20.0, (double) maxFrequency (ed.proc.rate()), dragHz * std::pow (2.0, oct)); double hz = dragHz;
    if (key) hz = h == 0 ? std::min (hz, plain (P (ids::lpFreq))) : std::max (hz, plain (P (ids::hpFreq)));
    if (key) ed.enableKeyEdge (dragSlot, h == 0); // moving a switched-off edge switches it on
    write (pf, hz);
    if (! key) { dragDb = juce::jlimit (-48.0, 0.0, dragDb + db); write (P (ids::shelfRange), dragDb); }
    ed.refresh();
}
void EqView::mouseMove (const juce::MouseEvent& e) { setMouseCursor (handleAt (e.position) >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor); }
void EqView::mouseDown (const juce::MouseEvent& e)
{
    dragSlot = ed.view.slot; dragging = ed.view.morphing ? -1 : handleAt (e.position); if (dragging < 0) return;
    dragScale = 0; dragScale = pxPerDb(); active = dragging; last = e.position; const bool key = ed.proc.layout.tab == 1; auto& pf = P (key ? dragging == 0 ? ids::hpFreq : ids::lpFreq : ids::shelfFreq);
    dragHz = plain (pf); dragDb = plain (P (ids::shelfRange)); ed.proc.beginEdit(); pf.beginChangeGesture(); if (! key) P (ids::shelfRange).beginChangeGesture(); repaint();
}
void EqView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging < 0) return; if (dragSlot != ed.view.slot) { mouseUp (e); return; } const auto d = (e.position - last) * (e.mods.isShiftDown() ? 0.1f : 1.0f); last = e.position;
    nudge (dragging, d.x / (right - left) * std::log2 (1000.0f), -2 * d.y / pxPerDb());
}
void EqView::mouseUp (const juce::MouseEvent&)
{
    if (dragging < 0) return; const bool key = ed.proc.layout.tab == 1;
    P (key ? dragging == 0 ? ids::hpFreq : ids::lpFreq : ids::shelfFreq).endChangeGesture(); if (! key) P (ids::shelfRange).endChangeGesture(); ed.proc.endEdit(); dragging = -1; repaint();
}
void EqView::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int h = handleAt (e.position); if (h < 0 || ed.view.morphing) return; if (dragging >= 0) mouseUp (e); dragSlot = ed.view.slot;
    const bool key = ed.proc.layout.tab == 1; ed.proc.beginEdit(); auto& pf = P (key ? h == 0 ? ids::hpFreq : ids::lpFreq : ids::shelfFreq); pf.setValueNotifyingHost (pf.getDefaultValue()); if (key) { auto& sl = P (h == 0 ? ids::hpSlope : ids::lpSlope); sl.setValueNotifyingHost (sl.getDefaultValue()); }
    if (! key) { auto& r = P (ids::shelfRange); r.setValueNotifyingHost (r.getDefaultValue()); } ed.proc.endEdit(); ed.refresh();
}
bool EqView::keyPressed (const juce::KeyPress& k)
{
    if (ed.view.morphing) return false; dragSlot = ed.view.slot; const bool key = ed.proc.layout.tab == 1; const auto ch = k.getTextCharacter();
    if (key && (ch == 'h' || ch == 'l')) { active = ch == 'l'; repaint(); return true; } if (! key) active = 0;
    const float f = k.getModifiers().isShiftDown() ? 0.1f : 1.0f; float oct = 0, db = 0; const int c = k.getKeyCode();
    if (c == juce::KeyPress::leftKey) oct = -f / 12; else if (c == juce::KeyPress::rightKey) oct = f / 12; else if (c == juce::KeyPress::upKey && ! key) db = f; else if (c == juce::KeyPress::downKey && ! key) db = -f; else return false;
    auto& pf = P (key ? active == 0 ? ids::hpFreq : ids::lpFreq : ids::shelfFreq); dragHz = plain (pf); dragDb = plain (P (ids::shelfRange)); ed.proc.beginEdit(); nudge (active, oct, db); ed.proc.endEdit(); return true;
}
