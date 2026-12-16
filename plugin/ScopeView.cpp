#include "Editor.h"
#include <numeric>
using namespace contour;

static constexpr double axisDb[] { 0, -6, -12, -24, -48, -60, -96 }, axisPos[] { 0, 0.237, 0.411, 0.616, 0.817, 0.93, 0.985 };
double GateAxis::position (double db)
{
    if (db >= 0) return 0;
    if (db <= -96) return std::min (1.0, axisPos[6] + (1 - axisPos[6]) * (-96 - db) / 24);
    static const auto slope = [] // monotone cubic through the axis marks, so drawn curves have no false corners
    {
        std::array<double, 7> m {}; const auto d = [] (int i) { return (axisPos[i + 1] - axisPos[i]) / (axisDb[i] - axisDb[i + 1]); };
        m[0] = d (0) * 1.1; m[6] = d (5) * 0.8; for (int i = 1; i < 6; ++i) m[(size_t) i] = 2 * d (i - 1) * d (i) / (d (i - 1) + d (i)); return m;
    }();
    int i = 0; while (db < axisDb[i + 1]) ++i;
    const double h = axisDb[i] - axisDb[i + 1], t = (axisDb[i] - db) / h, t2 = t * t, t3 = t2 * t;
    return (2 * t3 - 3 * t2 + 1) * axisPos[i] + (t3 - 2 * t2 + t) * h * slope[(size_t) i] + (3 * t2 - 2 * t3) * axisPos[i + 1] + (t3 - t2) * h * slope[(size_t) i + 1];
}

ScopeView::ScopeView (ContourEditor& e) : ed (e)
{
    setWantsKeyboardFocus (true); setTitle ("Envelope editor");
    setDescription ("Double-click adds a point. Arrow keys move the selected point, brackets select, Delete removes, Enter types time and level.");
}
float ScopeView::xOf (double ms) const { return left + (right - left) * (float) (ms / ed.proc.layout.zoomMs); }
double ScopeView::msAt (float x) const { return (x - left) / (right - left) * ed.proc.layout.zoomMs; }

static double gateDbOf (const Scalars& s, double closure) { GateMix m; m.add (1, closure, s[sGateRange], s[sGateMute]); return ampToDb (m.amp()); }
float ScopeView::nodeY (bool shelf, const Node& n) const
{
    const auto& s = ed.view.scalars[(size_t) ed.view.slot];
    return zero + (bottom - zero) * (float) (shelf ? 0.99 * n.closure : GateAxis::position (gateDbOf (s, n.closure)));
}
double ScopeView::closureAtY (bool shelf, float y) const
{
    const double p = juce::jlimit (0.0, 1.0, (double) (y - zero) / (bottom - zero));
    if (shelf) return std::min (1.0, p / 0.99);
    const auto& s = ed.view.scalars[(size_t) ed.view.slot];
    if (s[sGateRange] > -0.05f && s[sGateMute] < 0.5f) return p;
    double lo = 0, hi = 1; for (int i = 0; i < 40; ++i) { const double m = (lo + hi) / 2; (GateAxis::position (gateDbOf (s, m)) < p ? lo : hi) = m; }
    return hi > 0.9999 ? 1.0 : (lo + hi) / 2;
}
float ScopeView::curveY (bool shelf, double ms) const
{
    return zero + (bottom - zero) * (float) (shelf ? 0.99 * ed.view.shelfClosureAt (ms) : GateAxis::position (ed.view.gateDbAt (ms)));
}
Curve ScopeView::current (bool shelf) const { const auto& s = ed.view.bank.curves[(size_t) ed.view.slot]; return shelf ? s.shelf : s.gate; }
juce::Point<float> ScopeView::nodePoint (bool shelf, int i) const { const auto c = current (shelf); return { xOf (c.nodes[(size_t) i].timeMs), nodeY (shelf, c.nodes[(size_t) i]) }; }
void ScopeView::commit (bool shelf, const Curve& c) { ed.proc.setCurve (ed.view.slot, shelf, c); ed.refresh(); }

juce::String ScopeView::offsetLabel (int k, int gridIndex)
{
    if (k == 0 || gridIndex <= 0) return "0";
    const auto& n = noteValues()[(size_t) gridIndex - 1];
    if (n.name.endsWith ("T")) return k == 1 ? n.name : juce::String (k) + theme::times + n.name;
    const int a = n.num * k, g = std::gcd (a, n.den);
    return n.den / g == 1 ? juce::String (a / g) : juce::String (a / g) + "/" + juce::String (n.den / g);
}

void ScopeView::drawGrid (juce::Graphics& g)
{
    using namespace theme;
    g.setColour (grid); for (double d : { 0.0, -6.0, -12.0, -24.0, -48.0 }) g.fillRect (left, zero + (bottom - zero) * (float) GateAxis::position (d) - 0.5f, right - left + 40, 1.0f);
    const char* names[] { "0 dB", "6", "12", "24", "48" }; const double dbs[] { 0, -6, -12, -24, -48 };
    for (int i = 0; i < 5; ++i)
    {
        const float y = zero + (bottom - zero) * (float) GateAxis::position (dbs[i]);
        text_ (g, (i ? minus : juce::String()) + names[i], { 0, y - 14, 64, 28 }, 20, text, juce::Justification::centredRight);
        g.setColour (dim); g.fillRect (76.0f, y - 0.5f, 5.0f, 1.0f);
    }
    text_ (g, infinity, { 0, bottom - 20, 64, 28 }, 20, text, juce::Justification::centredRight);

    const int gi = ed.proc.layout.grid; const double visible = ed.proc.layout.zoomMs;
    double step = 0; bool musical = gi > 0;
    if (musical) { const auto& n = noteValues()[(size_t) gi - 1]; step = 240000.0 * n.num / (n.den * ed.view.bpm); if (step > visible * 1.0001) musical = false; } // grid wider than the view: plain ms ruler
    if (! musical) for (double s : { 1.0, 2.0, 5.0, 10.0, 25.0, 50.0, 100.0, 125.0, 250.0, 500.0 }) { step = s; if (visible / s <= 8) break; }
    int stride = 1; while (xOf (step * stride) - left < 112) stride *= 2;
    const double minor = step / 4;
    if (xOf (minor) - left > 9)
    {
        g.setColour (hairline.withAlpha (0.75f)); const float dash[] { 2.0f, 5.0f };
        for (int k = 1; k * minor <= visible + 1e-6; ++k) if (k % 4) g.drawDashedLine ({ xOf (k * minor), top + 8, xOf (k * minor), bottom }, dash, 2, 1.0f);
    }
    for (int k = 0; k * step <= visible + 1e-6; ++k)
    {
        const double ms = k * step; const float x = xOf (ms); const bool labelled = k % stride == 0;
        if (xOf (step) - left < 5 && ! labelled) continue;
        g.setColour (labelled ? hairline.brighter (0.15f) : hairline.withAlpha (0.6f)); g.fillRect (x - 0.5f, labelled ? top - 8 : top, 1.0f, bottom - top + (labelled ? 16.0f : 0.0f));
        if (! labelled) continue;
        if (musical) text_ (g, offsetLabel (k, gi), { x - 60, 7, 120, 28 }, 20, mint, juce::Justification::centred);
        const auto label = juce::String (ms, std::abs (ms - std::round (ms)) < 0.005 ? 0 : ms < 100 ? 2 : 1) + " ms";
        text_ (g, label, juce::Rectangle<float> (x - 66, bottom + 10, 132, 28).translated (k == 0 ? 5.0f : 0, 0), 20, text, juce::Justification::centred);
    }
    g.setColour (dim); g.fillRect (left, top - 0.5f, right - left, 1.0f); g.fillRect (left - 15, bottom - 0.5f, right - left + 60, 1.0f);
}

void ScopeView::drawWaveform (juce::Graphics& g)
{
    const auto cap = ed.shownCapture; if (cap == nullptr || cap->samples.empty()) return;
    const auto& s = cap->samples; const double perPx = ed.proc.layout.zoomMs * cap->rate / 1000.0 / (right - left);
    const float mid = 168, amp = 124;
    const auto y = [&] (float v) { return mid - juce::jlimit (-1.0f, 1.0f, v) * amp; };
    g.saveState(); g.reduceClipRegion (juce::Rectangle<float> (left, top, right - left, bottom - top).toNearestInt());
    if (perPx < 2.0) // real sample trace
    {
        juce::Path p; const int n = std::min ((int) s.size(), (int) ((right - left) * perPx) + 2);
        for (int i = 0; i < n; ++i) { const juce::Point<float> q (left + (float) (i / perPx), y (s[(size_t) i])); if (i == 0) p.startNewSubPath (q); else p.lineTo (q); }
        g.setColour (theme::silver); g.strokePath (p, juce::PathStrokeType (1.2f));
        if (perPx < 0.12) for (int i = 0; i < n; ++i) g.fillEllipse (left + (float) (i / perPx) - 2.5f, y (s[(size_t) i]) - 2.5f, 5, 5);
    }
    else
    {
        juce::RectangleList<float> r; const float sub = 0.5f; const double per = perPx * sub; float lastLo = 0, lastHi = 0;
        for (int px = 0; px < (int) ((right - left) / sub); ++px)
        {
            const size_t a = (size_t) (px * per), b = std::min (s.size(), std::max (a + 1, (size_t) ((px + 1) * per))); if (a >= s.size()) break;
            const auto mm = std::minmax_element (s.begin() + (long) a, s.begin() + (long) b); float lo = *mm.first, hi = *mm.second;
            const float jlo = px ? std::min (lo, lastHi) : lo, jhi = px ? std::max (hi, lastLo) : hi; lastLo = lo; lastHi = hi; // join neighbouring columns
            const float y0 = y (jhi), y1 = y (jlo); r.addWithoutMerging ({ left + (float) px * sub, y0 - 0.5f, sub, std::max (1.0f, y1 - y0 + 1.0f) });
        }
        g.setColour (theme::silver.withAlpha (0.88f)); g.fillRectList (r);
    }
    g.restoreState();
}

void ScopeView::drawCurve (juce::Graphics& g, bool shelf)
{
    const auto colour = shelf ? theme::amber : theme::mint; juce::Path p;
    for (float x = left; x <= right; x += 1.5f) { const float y = curveY (shelf, msAt (x)); if (x == left) p.startNewSubPath (x, y); else p.lineTo (x, y); }
    if (! shelf) // keep corners exact
    {
        auto fill = p; fill.lineTo (right, bottom); fill.lineTo (left, bottom); fill.closeSubPath();
        g.setGradientFill ({ theme::mint.withAlpha (0.10f), 0, zero, theme::mint.withAlpha (0.13f), 0, bottom, false }); g.fillPath (fill);
    }
    const bool selected = shelf == shelfSelected; const bool enabled = ! shelf || ed.view.mixed[sShelfOn] > 0;
    g.setColour (colour.withMultipliedAlpha (enabled ? 1.0f : 0.4f)); g.strokePath (p, juce::PathStrokeType (selected ? 3.2f : 2.6f, juce::PathStrokeType::curved));
    if (ed.view.morphing) return; // handles return when the morph has settled
    const auto c = current (shelf);
    for (int i = 0; i < c.count; ++i)
    {
        const auto q = nodePoint (shelf, i); if (q.x > right + 1) break;
        const bool sel = selected && i == selectedNode, hot = hover.node == i && hover.shelf == shelf; const float r = sel || hot ? 8.0f : 6.5f;
        g.setColour (sel ? colour : theme::background); g.fillEllipse (q.x - r, q.y - r, r * 2, r * 2);
        g.setColour (colour); g.drawEllipse (q.x - r, q.y - r, r * 2, r * 2, 2.4f);
    }
}

static juce::String dbText (double db, int decimals = 1) { return db < -150 ? theme::infinity + " dB" : juce::String (db, decimals).replace ("-", theme::minus) + " dB"; }
void ScopeView::drawReadout (juce::Graphics& g)
{
    if (ed.view.morphing) return;
    const bool useHover = hover.node >= 0 && ! editing; const bool shelf = useHover ? hover.shelf : shelfSelected; const int i = useHover ? hover.node : selectedNode;
    const auto c = current (shelf); if (i < 0 || i >= c.count || (shelf && ! ed.proc.layout.advanced)) return;
    const auto& n = c.nodes[(size_t) i]; const auto q = nodePoint (shelf, i); if (q.x > right + 1) return;
    const auto& s = ed.view.scalars[(size_t) ed.view.slot]; const double db = shelf ? n.closure * s[sShelfRange] : gateDbOf (s, n.closure);
    const double unit = 240000.0 / (16 * ed.view.bpm);
    const auto t = juce::String (n.timeMs, 1) + " ms   " + juce::String (n.timeMs / unit, 2) + theme::times + "1/16   " + dbText (db) + (shelf ? " shelf" : "");
    const float w = juce::GlyphArrangement::getStringWidth (theme::font (17), t) + 24;
    juce::Rectangle<float> r (juce::jlimit (left + 4, right - w, q.x + 14), q.y - 44 < top + 2 ? q.y + 14 : q.y - 44, w, 30);
    g.setColour (theme::panel.withAlpha (0.95f)); g.fillRoundedRectangle (r, 6); g.setColour ((shelf ? theme::amber : theme::mint).withAlpha (0.6f)); g.drawRoundedRectangle (r, 6, 1);
    theme::text_ (g, t, r, 17, theme::text, juce::Justification::centred);
}

void ScopeView::paint (juce::Graphics& g)
{
    drawGrid (g); drawWaveform (g);
    const bool both = ed.proc.layout.advanced;
    if (both && ! shelfSelected) drawCurve (g, true);
    drawCurve (g, false);
    if (both && shelfSelected) drawCurve (g, true);
    drawReadout (g);
    if (hasKeyboardFocus (false)) { g.setColour (theme::mint.withAlpha (0.35f)); g.drawRect (juce::Rectangle<float> (left - 4, top - 4, right - left + 8, bottom - top + 8), 1); }
}

ScopeView::Hit ScopeView::hitTestCurves (juce::Point<float> p) const
{
    Hit h; if (p.x < left - 12 || p.x > right + 12 || p.y < top || p.y > bottom + 12) return h;
    const int curves = ed.proc.layout.advanced ? 2 : 1; float best = 14;
    for (int k = 0; k < curves; ++k) // selected curve first
    {
        const bool shelf = curves == 1 ? false : (k == 0) == shelfSelected; const auto c = current (shelf);
        for (int i = 0; i < c.count; ++i) if (const float d = nodePoint (shelf, i).getDistanceFrom (p); d < best && nodePoint (shelf, i).x <= right + 1) { best = d - 1; h = { i, -1, shelf }; }
    }
    if (h.node >= 0) return h;
    for (int k = 0; k < curves; ++k)
    {
        const bool shelf = curves == 1 ? false : (k == 0) == shelfSelected;
        for (float dx = -6; dx <= 6; dx += 2)
        {
            const double ms = msAt (p.x + dx); const float y = curveY (shelf, ms);
            if (ms >= 0 && std::hypot (dx, y - p.y) < 9) { h = { -1, current (shelf).segmentAt (msAt (p.x)), shelf }; if (h.segment >= 0) return h; }
        }
    }
    return { };
}
double ScopeView::snapped (double ms, bool off) const
{
    const auto& l = ed.proc.layout; if (! l.snap || l.grid == 0 || off) return ms;
    const auto& n = noteValues()[(size_t) l.grid - 1]; const double step = 240000.0 * n.num / (n.den * ed.view.bpm); return std::round (ms / step) * step;
}
void ScopeView::mouseMove (const juce::MouseEvent& e)
{
    hover = ed.view.morphing ? Hit {} : hitTestCurves (e.position);
    setMouseCursor (hover.node >= 0 ? juce::MouseCursor::DraggingHandCursor : hover.segment >= 0 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor); repaint();
}
void ScopeView::mouseExit (const juce::MouseEvent&) { hover = {}; repaint(); }
void ScopeView::mouseDown (const juce::MouseEvent& e)
{
    entry.reset(); drag = {}; editing = false; if (ed.view.morphing) return;
    drag = hitTestCurves (e.position); last = pos = e.position; editSlot = ed.view.slot;
    if (drag.node < 0 && drag.segment < 0) { selectedNode = -1; repaint(); return; }
    shelfSelected = drag.shelf; selectedNode = drag.node; dragCurve = current (drag.shelf);
    if (drag.node >= 0) pos = nodePoint (drag.shelf, drag.node);
    if (e.mods.isAltDown() && drag.node >= 0)
    {
        if (dragCurve.erase (drag.node)) { ed.proc.beginEdit(); commit (drag.shelf, dragCurve); ed.proc.endEdit(); selectedNode = -1; }
        else ed.message ("Endpoints cannot be deleted");
        drag = {};
    }
    else if (e.mods.isPopupMenu() && drag.node >= 0) { editNodeText(); drag = {}; }
    repaint();
}
void ScopeView::mouseDrag (const juce::MouseEvent& e)
{
    if ((drag.node < 0 && drag.segment < 0) || (! editing && e.getDistanceFromDragStart() < 3)) return;
    if (editSlot != ed.view.slot || ed.view.morphing) { mouseUp (e); return; } // the host recalled another slot mid-gesture
    if (! editing) { editing = true; ed.proc.beginEdit(); }
    const float fine = e.mods.isShiftDown() ? 0.1f : 1.0f; const auto d = (e.position - last) * fine; last = e.position; pos += d;
    if (drag.node >= 0) dragCurve.move (drag.node, snapped (std::max (0.0, msAt (pos.x)), e.mods.isCommandDown()), closureAtY (drag.shelf, pos.y));
    else
    {
        auto& a = dragCurve.nodes[(size_t) drag.segment]; const auto& b = dragCurve.nodes[(size_t) drag.segment + 1];
        const float sign = b.closure > a.closure ? -1.0f : b.closure < a.closure ? 1.0f : 0.0f;
        a.bend = juce::jlimit (-1.0f, 1.0f, a.bend + sign * d.y / 140.0f);
    }
    commit (drag.shelf, dragCurve);
}
void ScopeView::mouseUp (const juce::MouseEvent&) { if (editing) { editing = false; ed.proc.endEdit(); } drag = {}; repaint(); }
void ScopeView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (ed.view.morphing || e.mods.isAltDown()) return;
    if (editing) mouseUp (e);
    const auto h = hitTestCurves (e.position); if (h.node >= 0) return;
    if (h.segment >= 0) { auto c = current (h.shelf); c.nodes[(size_t) h.segment].bend = 0; ed.proc.beginEdit(); commit (h.shelf, c); ed.proc.endEdit(); return; }
    if (e.position.x < left || e.position.x > right || e.position.y < top || e.position.y > bottom) return;
    auto c = current (shelfSelected); const int i = c.insert ((float) snapped (msAt (e.position.x), e.mods.isCommandDown()), (float) closureAtY (shelfSelected, e.position.y));
    if (i < 0) { ed.message (c.count >= kMaxNodes ? "64 points is the limit" : "Too close to another point"); return; }
    ed.proc.beginEdit(); commit (shelfSelected, c); ed.proc.endEdit(); selectedNode = i; repaint();
}
void ScopeView::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) { ed.setZoom (ed.proc.layout.zoomMs * std::pow (2.0, (w.isReversed ? 1 : -1) * (double) w.deltaY * 1.6)); }

bool ScopeView::keyPressed (const juce::KeyPress& k)
{
    if (ed.view.morphing) return false;
    auto c = current (shelfSelected); const auto ch = k.getTextCharacter();
    if (ch == ']' || ch == '[') { selectedNode = selectedNode < 0 ? 0 : (selectedNode + (ch == ']' ? 1 : c.count - 1)) % c.count; repaint(); return true; }
    if (ch == 'c' && ed.proc.layout.advanced) { shelfSelected = ! shelfSelected; selectedNode = 0; repaint(); return true; }
    if (selectedNode < 0 || selectedNode >= c.count) return false;
    if (k == juce::KeyPress::returnKey) { editNodeText(); return true; }
    if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) { if (c.erase (selectedNode)) { ed.proc.beginEdit(); commit (shelfSelected, c); ed.proc.endEdit(); selectedNode = -1; } return true; }
    const double f = k.getModifiers().isShiftDown() ? 0.1 : 1.0; const auto& n = c.nodes[(size_t) selectedNode]; double ms = n.timeMs, cl = n.closure; const int code = k.getKeyCode();
    if (code == juce::KeyPress::leftKey) ms -= f; else if (code == juce::KeyPress::rightKey) ms += f; else if (code == juce::KeyPress::upKey) cl -= 0.01 * f; else if (code == juce::KeyPress::downKey) cl += 0.01 * f; else return false;
    c.move (selectedNode, ms, cl); ed.proc.beginEdit(); commit (shelfSelected, c); ed.proc.endEdit(); return true;
}
void ScopeView::editNodeText()
{
    const bool shelf = shelfSelected; const int i = selectedNode, slot = ed.view.slot; const auto c = current (shelf); const auto& n = c.nodes[(size_t) i]; const auto& s = ed.view.scalars[(size_t) slot];
    const double db = shelf ? n.closure * s[sShelfRange] : gateDbOf (s, n.closure); const auto q = nodePoint (shelf, i);
    entry = std::make_unique<juce::TextEditor>(); entry->setFont (theme::font (17)); entry->setTitle ("Time in ms, level in dB"); entry->setJustification (juce::Justification::centred);
    entry->setText (juce::String (n.timeMs, 1) + ", " + (db < -150 ? juce::String ("mute") : juce::String (db, 1))); entry->setBounds (juce::Rectangle<int> ((int) juce::jlimit (left, right - 160, q.x - 80), (int) std::max (top + 2, q.y - 44), 160, 30));
    addAndMakeVisible (*entry); entry->selectAll(); entry->grabKeyboardFocus();
    const auto done = [this] { juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<ScopeView> (this)] { if (sp) { sp->entry.reset(); sp->repaint(); } }); };
    entry->onEscapeKey = done; entry->onFocusLost = done;
    entry->onReturnKey = [this, shelf, i, slot, done]
    {
        auto parts = juce::StringArray::fromTokens (entry->getText().replace (theme::minus, "-"), ", ", ""); parts.removeEmptyStrings(); parts.removeString ("ms"); parts.removeString ("dB");
        auto cur = current (shelf); if (slot != ed.view.slot || i >= cur.count || parts.isEmpty() || ! parts[0].containsAnyOf ("0123456789")) { done(); return; }
        double closure = cur.nodes[(size_t) i].closure;
        if (parts.size() > 1)
        {
            const auto& sc = ed.view.scalars[(size_t) slot]; const double want = parts[1].containsIgnoreCase ("mute") ? -200.0 : -std::abs (parts[1].getDoubleValue());
            if (shelf) closure = sc[sShelfRange] < 0 ? want / sc[sShelfRange] : 0;
            else { double lo = 0, hi = 1; for (int k = 0; k < 40; ++k) { const double m = (lo + hi) / 2; (gateDbOf (sc, m) > want ? lo : hi) = m; } closure = hi > 0.9999 ? 1 : lo; }
        }
        cur.move (i, parts[0].getDoubleValue(), closure); ed.proc.beginEdit(); commit (shelf, cur); ed.proc.endEdit(); done();
    };
}
