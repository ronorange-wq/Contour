#include "Editor.h"
using namespace contour; using namespace theme; using juce::Justification;
using Rect = juce::Rectangle<float>;

double ViewState::shelfClosureAt (double ms) const
{
    double num = 0, den = 0, plain = 0; // position inside the (mixed) orange range
    for (size_t i = 0; i < kNumSlots; ++i) if (weights[i] > 0) { const double c = bank.curves[i].shelf.closureAt (ms), r = weights[i] * -scalars[i][sShelfRange]; num += r * c; den += r; plain += weights[i] * c; }
    return den > 0.01 ? num / den : plain;
}

//============================================================================== vector icons
static void stroke (juce::Graphics& g, const juce::Path& p, C c, float w = 2) { g.setColour (c); g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
static void drawLogo (juce::Graphics& g, float x, float cy) { const float h[] { 9, 17, 30, 21, 13, 6 }; g.setColour (mint); for (int i = 0; i < 6; ++i) g.fillRoundedRectangle (x + (float) i * 5.6f, cy - h[i] / 2, 2.2f, h[i], 1.1f); }
static void headphones (juce::Graphics& g, Rect r, C c) { juce::Path p; const auto o = r.getCentre(); p.addCentredArc (o.x, o.y + 2, 11, 12, 0, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true); stroke (g, p, c, 2.4f); g.setColour (c); g.fillRoundedRectangle (o.x - 14, o.y + 1, 6, 11, 2); g.fillRoundedRectangle (o.x + 8, o.y + 1, 6, 11, 2); }
static void shelfIcon (juce::Graphics& g, float x, float cy, C c) { juce::Path p; p.startNewSubPath (x, cy - 7); p.lineTo (x + 18, cy - 7); p.lineTo (x + 30, cy + 7); p.lineTo (x + 48, cy + 7); stroke (g, p, c, 2.4f); }
static void bellIcon (juce::Graphics& g, float x, float cy, C c) { juce::Path p; p.startNewSubPath (x, cy + 7); p.lineTo (x + 10, cy + 7); p.cubicTo (x + 18, cy + 7, x + 17, cy - 8, x + 27, cy - 8); p.cubicTo (x + 37, cy - 8, x + 36, cy + 7, x + 44, cy + 7); p.lineTo (x + 53, cy + 7); stroke (g, p, c, 2.2f); }
static void undoIcon (juce::Graphics& g, Rect r, bool flip, C c)
{
    juce::Path p; p.startNewSubPath (7, 0); p.lineTo (0, 6); p.lineTo (7, 12); p.startNewSubPath (0, 6); p.lineTo (16, 6); p.cubicTo (27, 6, 27, 21, 16, 21); p.lineTo (9, 21);
    p.applyTransform (flip ? juce::AffineTransform::scale (-1, 1).translated (r.getCentreX() + 12, r.getCentreY() - 10) : juce::AffineTransform::translation (r.getCentreX() - 12, r.getCentreY() - 10)); stroke (g, p, c, 1.9f);
}
static void gearIcon (juce::Graphics& g, Rect r, C c)
{
    juce::Path p; const auto o = r.getCentre(); for (int i = 0; i < 32; ++i) { const float a = juce::MathConstants<float>::twoPi * ((float) i + 0.5f) / 32, d = (i / 2) % 2 ? 14.0f : 10.8f; const auto q = o.getPointOnCircumference (d, a); if (i == 0) p.startNewSubPath (q); else p.lineTo (q); }
    p.closeSubPath(); stroke (g, p, c, 1.9f); g.drawEllipse (o.x - 4.5f, o.y - 4.5f, 9, 9, 1.9f);
}
static void snowflake (juce::Graphics& g, juce::Point<float> o, C c)
{
    juce::Path p; for (int i = 0; i < 6; ++i) { const float a = juce::MathConstants<float>::pi * (float) i / 3; p.startNewSubPath (o); p.lineTo (o.getPointOnCircumference (13, a)); const auto k = o.getPointOnCircumference (7.5f, a); for (float s : { -0.8f, 0.8f }) { p.startNewSubPath (k); p.lineTo (k.getPointOnCircumference (4.5f, a + s)); } } stroke (g, p, c, 1.7f);
}
static void linkIcon (juce::Graphics& g, juce::Point<float> o, C c)
{
    for (int s : { -1, 1 }) { juce::Path p; p.addRoundedRectangle (-9.0f, -4.5f, 18.0f, 9.0f, 4.5f); stroke (g, [&] { p.applyTransform (juce::AffineTransform::rotation (-0.785f).translated (o.x + (float) s * 4.6f, o.y - (float) s * 4.6f)); return p; }(), c, 2); }
}
static void dropText (juce::Graphics& g, Rect r, const juce::String& t, C text, float size = 20) { text_ (g, t, r.withTrimmedLeft (14).withTrimmedRight (34), size, text, Justification::centred); chevron (g, { r.getRight() - 20, r.getCentreY() + 1 }, 13, false, text); }
static void separator (juce::Graphics& g, float x, float y, float h = 32) { g.setColour (juce::Colour (0xff6a7275)); g.fillRect (x, y - h / 2, 1.2f, h); }

//============================================================================== canvas
void ContourEditor::Canvas::paint (juce::Graphics& g)
{
    auto& p = e.proc; const auto& v = e.view;
    g.fillAll (background); g.setColour (panel); g.fillRect (0, 0, 1536, 60); g.setColour (row); g.fillRect (0, 60, 1536, 53); g.setColour (hairline); g.fillRect (0, 60, 1536, 1);
    drawLogo (g, 45, 30); text_ (g, "Contour", { 99, 8, 150, 44 }, 31, text);
    separator (g, 907, 29, 34); separator (g, 1276, 29, 34); text_ (g, "Transition", { 932, 10, 100, 38 }, 19.5f, text);
    g.setColour (outline); g.drawRoundedRectangle (1033, 10, 125, 37, 8, 1.2f);
    text_ (g, "Threshold", { 238, 69, 110, 37 }, 19.5f, dim); linkIcon (g, { 543, 88 }, p.hostTempoValid() ? text : dim);
    text_ (g, juce::String (v.bpm, std::abs (v.bpm - std::round (v.bpm)) < 0.005 ? 0 : 2) + " BPM", { 582, 69, 150, 37 }, 20, p.hostTempoValid() ? text : dim); text_ (g, "Grid", { 786, 69, 60, 37 }, 19.5f, dim);
    juce::Path glass; glass.addEllipse (1007, 78, 15, 15); glass.startNewSubPath (1020, 91); glass.lineTo (1028, 99); stroke (g, glass, text, 2);
    g.setColour (panel); g.fillRect (0, 501, 1536, 39); g.setColour (hairline); g.fillRect (0, 501, 1536, 1); g.fillRect (0, 539, 1536, 1);

    const auto m = p.monitor(); const auto status = e.statusText();
    if (m != Monitor::off) { const auto c = m == Monitor::key ? lavender : amber; g.setColour (c); g.fillEllipse (30, 516, 9, 9); text_ (g, juce::String ("Monitoring ") + (m == Monitor::shelf ? "shelf output" : m == Monitor::key ? "filtered key" : "removed signal (" + delta + ")"), { 48, 502, 420, 38 }, 18, c); }
    if (status.isNotEmpty()) text_ (g, status, { 960, 502, 548, 38 }, 18, e.note.isNotEmpty() && ! e.noteWarning ? text : amber, Justification::centredRight);
    if (! p.layout.advanced) return;

    const bool key = p.layout.tab == 1; const float y = 568;
    if (key) { separator (g, 893, y, 30); separator (g, 1205, y, 30); separator (g, 1371, y, 30); g.setColour (outline); g.drawRoundedRectangle (926, 552, 251, 41, 8, 1.2f); }
    else
    {
        separator (g, 926, y, 30); separator (g, 1127, y, 30); separator (g, 1335, y, 30); text_ (g, "Freq", { 962, 549, 60, 38 }, 19.5f, text); text_ (g, "Gain", { 1159, 549, 60, 38 }, 19.5f, text); text_ (g, "Range", { 1367, 549, 70, 38 }, 19.5f, text);
        const double live = v.live ? v.tele.shelfDb : v.shelfDbAt (1e9); text_ (g, juce::String (live, 1).replace ("-", minus).replace (minus + "0.0", "0.0") + " dB", { 1212, 549, 94, 38 }, 19.5f, text, Justification::centredRight);
    }
    g.setColour (hairline); g.fillRect (0, 921, 1536, 1); separator (g, 435, 954, 32); separator (g, 888, 954, 32); separator (g, 1172, 954, 32); separator (g, 1461, 954, 32);
    text_ (g, "Master Volume", { 48, 935, 160, 38 }, 19.5f, text); text_ (g, "Range", { 473, 935, 70, 38 }, 19.5f, text); text_ (g, "Lookahead", { 919, 935, 120, 38 }, 19.5f, text); text_ (g, "Oversampling", { 1199, 935, 150, 38 }, 19.5f, text);
    // gate reduction, right to left, 0..60 dB
    const int segments = 18, lit = juce::roundToInt (juce::jlimit (0.0f, 1.0f, -e.meterDb / 60) * segments);
    for (int i = 0; i < segments; ++i) { g.setColour (i >= segments - lit ? mint : mint.withAlpha (0.16f)); g.fillRect (214 + (float) i * 9.35f, 970.0f, 6.6f, 5.5f); }
}

//============================================================================== editor
ContourEditor::ContourEditor (ContourProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    setLookAndFeel (&laf); setWantsKeyboardFocus (true); addAndMakeVisible (canvas);
    analysis = std::make_unique<AnalysisThread> (proc.engine, [this] { return proc.rate(); });
    buildControls(); canvas.addAndMakeVisible (scope); canvas.addChildComponent (eq);
    setResizable (true, true); layoutFromState(); refresh (true); startTimerHz (60);
}
ContourEditor::~ContourEditor() { proc.setMonitor (Monitor::off); stopTimer(); settings.reset(); analysis.reset(); setLookAndFeel (nullptr); }
void ContourEditor::paint (juce::Graphics& g) { g.fillAll (background); }

void ContourEditor::layoutFromState()
{
    const juce::ScopedValueSetter<bool> s (applyingLayout, true); const bool open = proc.layout.advanced; const int w = proc.layout.width, logical = open ? 1024 : 540;
    getConstrainer()->setSizeLimits (768, 768 * logical / 1536, 3072, 3072 * logical / 1536); getConstrainer()->setFixedAspectRatio (1536.0 / logical);
    setSize (w, juce::roundToInt (w * logical / 1536.0)); layoutControls(); resized(); refresh (true);
}
void ContourEditor::resized()
{
    if (! applyingLayout) proc.layout.width = getWidth();
    canvas.setBounds (0, 0, 1536, 1024); canvas.setTransform (juce::AffineTransform::scale ((float) getWidth() / 1536.0f));
}
void ContourEditor::setScale (int w) { proc.layout.width = juce::jlimit (768, 3072, w); layoutFromState(); }
void ContourEditor::setAdvanced (bool open)
{
    proc.layout.advanced = open; if (! open) { setMonitor (Monitor::off); scope.shelfSelected = false; scope.clearSelection(); showSettings (false); } layoutFromState();
}
void ContourEditor::setTab (int t) { proc.layout.tab = t; scope.shelfSelected = t == 0; scope.clearSelection(); layoutControls(); refresh (true); }
void ContourEditor::setZoom (double ms) { setView (ms, proc.layout.scrollMs); }
void ContourEditor::setView (double ms, double scroll)
{
    auto& l = proc.layout; l.zoomMs = juce::jlimit (10.0, 2000.0, ms); l.scrollMs = juce::jlimit (0.0, 2000.0 - l.zoomMs, scroll); refresh (true);
}
void ContourEditor::enableKeyEdge (int slot, bool highPass)
{
    auto& p = proc.sceneParam (slot, highPass ? ids::hpSlope : ids::lpSlope); if (p.getValue() > 0) return;
    p.beginChangeGesture(); p.setValueNotifyingHost (p.convertTo0to1 (1)); p.endChangeGesture();
}
void ContourEditor::setMonitor (Monitor m) { proc.setMonitor (proc.monitor() == m ? Monitor::off : m); refresh (true); }
void ContourEditor::toggleFreeze() { frozen = ! frozen; refresh (true); }
void ContourEditor::message (const juce::String& t, bool warn) { note = t; noteWarning = warn; noteUntil = juce::Time::getMillisecondCounter() + 4000; canvas.repaint(); }
juce::String ContourEditor::statusText() const
{
    if (note.isNotEmpty()) return note;
    if (proc.externalKeyMissing()) return "External key is not connected: no triggers";
    if (proc.externalKeySilent()) return "External key is silent";
    return {};
}

void ContourEditor::refresh (bool force)
{
    auto& v = view; const auto previous = v.tele; proc.engine.telemetry.read (v.tele);
    v.live = proc.audioRunning(); v.slot = proc.activeSlot(); v.bank = proc.bankCopy(); v.scalars = proc.sceneScalars(); v.bpm = proc.hostTempoValid() ? proc.hostBpm() : 120.0;
    if (v.live) v.weights = v.tele.weights; else { v.weights.fill (0); v.weights[(size_t) v.slot] = 1; }
    v.mixed = mixScalars (v.scalars, v.weights); v.morphing = v.weights[(size_t) v.slot] != 1.0f;
    const float db = v.live ? (float) ampToDb (v.tele.gateAmp) : 0.0f; meterDb = db < meterDb ? db : std::min (db, meterDb + 3.0f); juce::ignoreUnused (previous, force);
    analysis->wantSpectra = proc.layout.advanced; if (! frozen) shownCapture = analysis->capture(); spectra = analysis->spectra();
    if (note.isNotEmpty() && juce::Time::getMillisecondCounter() > noteUntil) note = {};
    if (lastSlot != v.slot) { lastSlot = v.slot; scope.clearSelection(); }
    const bool settled = ! v.morphing; for (auto* c : std::initializer_list<juce::Component*> { threshold.get(), freq.get(), range.get(), hp.get(), lp.get(), rangeValue.get(), rangeSlider.get() }) c->setInterceptsMouseClicks (settled, settled);
    undoButton->setEnabled (proc.canUndo()); redoButton->setEnabled (proc.canRedo());
    const bool sync = proc.transMode->getIndex() == 1; division->setVisible (sync); transMs->setVisible (! sync);
    canvas.repaint();
}
void ContourEditor::timerCallback() { refresh(); }

void ContourEditor::layoutControls()
{
    const auto put = [] (juce::Component& c, float x, float y, float w, float h) { c.setBounds (Rect (x, y, w, h).toNearestInt()); };
    put (*bankButton, 254, 10, 215, 37); for (int i = 0; i < 8; ++i) put (*slots[i], 509 + (float) i * 46.7f, 10, 46.7f, 37);
    put (*modeMs, 1033, 10, 59, 37); put (*modeSync, 1092, 10, 66, 37); put (*division, 1172, 10, 90, 37); put (*transMs, 1168, 10, 98, 37);
    put (*undoButton, 1298, 10, 42, 38); put (*redoButton, 1352, 10, 42, 38); put (*settingsButton, 1410, 10, 42, 38); put (*power, 1466, 10, 42, 38);
    put (*gateButton, 48, 67, 134, 41); put (*threshold, 341, 69, 102, 37); put (*gridButton, 846, 69, 104, 37); put (*zoomOut, 1043, 71, 30, 34); put (zoom, 1082, 74, 196, 28); put (*zoomIn, 1285, 71, 30, 34); put (*freezeButton, 1344, 69, 156, 37);
    put (scope, 0, 113, 1536, 388); put (wave, 1484, 150, 48, 300); put (*advancedButton, 640, 503, 256, 35);
    put (*shelfEnable, 28, 552, 78, 41); put (*shelfTab, 106, 552, 220, 41); put (*shelfSolo, 338, 552, 49, 41); put (*keyTab, 414, 552, 228, 41); put (*keySolo, 662, 552, 49, 41);
    put (*freq, 1010, 549, 96, 38); put (*range, 1422, 549, 88, 38); put (*internalKey, 931, 556, 119, 33); put (*externalKey, 1053, 556, 120, 33); put (*hpLabel, 1226, 549, 46, 38); put (*hp, 1263, 549, 92, 38); put (*lpLabel, 1390, 549, 44, 38); put (*lp, 1422, 549, 92, 38);
    put (eq, 0, 605, 1536, 295); put (*masterSlider, 213, 940, 169, 28); put (*rangeSlider, 553, 940, 204, 28); put (*rangeValue, 776, 935, 92, 38); put (*lookaheadButton, 1046, 938, 99, 32); put (*oversamplingButton, 1353, 938, 89, 32); put (*deltaButton, 1476, 938, 34, 32);
    const bool open = proc.layout.advanced, key = proc.layout.tab == 1;
    for (auto* c : std::initializer_list<juce::Component*> { shelfEnable.get(), shelfTab.get(), shelfSolo.get(), keyTab.get(), keySolo.get(), &eq, masterSlider.get(), rangeSlider.get(), rangeValue.get(), lookaheadButton.get(), oversamplingButton.get(), deltaButton.get() }) c->setVisible (open);
    for (auto* c : std::initializer_list<juce::Component*> { freq.get(), range.get() }) c->setVisible (open && ! key);
    for (auto* c : std::initializer_list<juce::Component*> { internalKey.get(), externalKey.get(), hpLabel.get(), hp.get(), lpLabel.get(), lp.get() }) c->setVisible (open && key);
    advancedButton->setTooltip (open ? "Hide the filter editors (processing continues)" : "Show the filter editors");
}

void ContourEditor::setChoice (juce::AudioParameterChoice& p, int i, bool undoable)
{
    if (undoable) proc.beginEdit(); p.beginChangeGesture(); p.setValueNotifyingHost (p.convertTo0to1 ((float) i)); p.endChangeGesture(); if (undoable) proc.endEdit(); refresh (true);
}
void ContourEditor::showChoice (juce::AudioParameterChoice& p, juce::Component& target)
{
    juce::PopupMenu m; m.setLookAndFeel (&laf); for (int i = 0; i < p.choices.size(); ++i) m.addItem (i + 1, p.choices[i], true, i == p.getIndex());
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), [sp = juce::Component::SafePointer<ContourEditor> (this), &p] (int r) { if (sp && r > 0) sp->setChoice (p, r - 1); });
}
static void addNotes (juce::PopupMenu& m, int base, int ticked)
{
    const char* groups[] { "Straight", "Dotted", "Triplet" };
    for (int g = 0; g < 3; ++g) { juce::PopupMenu s; for (int i = 0; i < 7; ++i) s.addItem (base + g * 7 + i, noteValues()[(size_t) (g * 7 + i)].name, true, ticked == g * 7 + i); m.addSubMenu (groups[g], s, true, nullptr, ticked >= g * 7 && ticked < g * 7 + 7); }
}
void ContourEditor::showGridMenu()
{
    juce::PopupMenu m; m.setLookAndFeel (&laf); m.addItem (1, "Off", true, proc.layout.grid == 0); addNotes (m, 2, proc.layout.grid - 1); m.addSeparator(); m.addItem (100, "Snap edits to grid", true, proc.layout.snap);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (*gridButton), [sp = juce::Component::SafePointer<ContourEditor> (this)] (int r) { if (! sp || r == 0) return; if (r == 100) sp->proc.layout.snap = ! sp->proc.layout.snap; else sp->proc.layout.grid = r - 1; sp->refresh (true); });
}
void ContourEditor::showDivisionMenu()
{
    juce::PopupMenu m; m.setLookAndFeel (&laf); const int t = proc.transDiv->getIndex(), n = (int) noteValues().size(); addNotes (m, 1, t); m.addSeparator(); for (int i = n; i < proc.transDiv->choices.size(); ++i) m.addItem (i + 1, proc.transDiv->choices[i], true, i == t);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (*division), [sp = juce::Component::SafePointer<ContourEditor> (this)] (int r) { if (sp && r > 0) sp->setChoice (*sp->proc.transDiv, r - 1); });
}
void ContourEditor::showSlopeMenu (bool high)
{
    auto& p = static_cast<juce::AudioParameterChoice&> (active (high ? ids::hpSlope : ids::lpSlope)); juce::PopupMenu m; m.setLookAndFeel (&laf); m.addItem (1, "Bypass", true, p.getIndex() == 0); m.addItem (2, "12 dB/oct", true, p.getIndex() == 1); m.addItem (3, "24 dB/oct", true, p.getIndex() == 2);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (high ? *hpLabel : *lpLabel), [sp = juce::Component::SafePointer<ContourEditor> (this), &p] (int r) { if (sp && r > 0) sp->setChoice (p, r - 1); });
}
void ContourEditor::showSlotMenu (int i)
{
    juce::PopupMenu m; m.setLookAndFeel (&laf); m.addItem (1, "Rename" + ellipsis); m.addItem (2, "Copy"); m.addItem (3, "Paste", proc.hasClipboard()); m.addSeparator(); m.addItem (5, "Load Studio Snare curves"); m.addItem (4, "Reset slot (flat)");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (*slots[i]), [sp = juce::Component::SafePointer<ContourEditor> (this), i] (int r) { if (! sp) return; if (r == 1) sp->renameSlot (i); if (r == 2) sp->proc.copySlot (i); if (r == 3) sp->proc.pasteSlot (i); if (r == 4) sp->proc.resetSlot (i); if (r == 5) sp->proc.loadStudioSnare (i); sp->refresh (true); });
}
void ContourEditor::closePrompt() { juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<ContourEditor> (this)] { if (sp) sp->prompt.reset(); }); }
void ContourEditor::renameSlot (int i)
{
    prompt = std::make_unique<juce::TextEditor>(); prompt->setTitle ("Slot name"); prompt->setFont (font (19)); prompt->setText (view.bank.slotNames[(size_t) i]); prompt->setTextToShowWhenEmpty ("Slot " + juce::String (i + 1) + " name", dim);
    prompt->setBounds (slots[i]->getBounds().withY (50).withWidth (230).withHeight (38)); canvas.addAndMakeVisible (*prompt); prompt->selectAll(); prompt->grabKeyboardFocus();
    prompt->onEscapeKey = prompt->onFocusLost = [this] { closePrompt(); }; prompt->onReturnKey = [this, i] { proc.beginEdit(); proc.setSlotName (i, prompt->getText()); proc.endEdit(); closePrompt(); };
}
void ContourEditor::showBankMenu()
{
    juce::PopupMenu m; m.setLookAndFeel (&laf); m.addItem (1, "New bank"); m.addItem (2, "Save as" + ellipsis); m.addSeparator(); m.addItem (3, "Import" + ellipsis); m.addItem (4, "Export" + ellipsis);
    auto files = ContourProcessor::bankFolder().findChildFiles (juce::File::findFiles, false, "*.contourbank"); files.sort(); if (! files.isEmpty()) { m.addSeparator(); m.addSectionHeader ("Saved banks"); for (int i = 0; i < files.size(); ++i) m.addItem (100 + i, files[i].getFileNameWithoutExtension(), true, files[i].getFileNameWithoutExtension() == view.bank.name); }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (*bankButton), [sp = juce::Component::SafePointer<ContourEditor> (this), files] (int r)
    {
        if (! sp || r == 0) return; auto& e = *sp;
        const auto report = [sp] (const juce::Result& res, const juce::String& ok) { if (! sp) return; if (res.failed()) sp->message (res.getErrorMessage()); else sp->message (ok, false); sp->refresh (true); };
        if (r == 1) { e.proc.newBank(); e.refresh (true); return; }
        if (r >= 100) { report (e.proc.loadBank (files[r - 100]), "Bank loaded"); return; }
        const bool open = r == 3; auto start = r == 2 ? ContourProcessor::bankFolder() : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory); if (r == 2) start.createDirectory();
        e.chooser = std::make_unique<juce::FileChooser> (open ? "Import bank" : r == 2 ? "Save bank as" : "Export bank", open ? start : start.getChildFile (juce::File::createLegalFileName (e.view.bank.name) + ".contourbank"), "*.contourbank");
        e.chooser->launchAsync (open ? juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles : juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
            [sp, open, report] (const juce::FileChooser& c) { const auto f = c.getResult(); if (! sp || f == juce::File()) return; if (open) report (sp->proc.loadBank (f), "Bank imported"); else report (sp->proc.saveBank (f.withFileExtension ("contourbank")), "Bank saved"); });
    });
}
void ContourEditor::showSettings (bool show)
{
    if (! show) { if (settings) juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<ContourEditor> (this)] { if (sp) { sp->settings.reset(); sp->canvas.repaint(); } }); return; }
    settings = std::make_unique<SettingsPanel> (*this); settings->setBounds (1086, 56, 422, 352); canvas.addAndMakeVisible (*settings); settings->grabKeyboardFocus();
}

bool ContourEditor::keyPressed (const juce::KeyPress& k)
{
    const auto ch = k.getTextCharacter(); const auto mods = k.getModifiers();
    if (mods.isCommandDown() && (k.getKeyCode() == 'Z' || k.getKeyCode() == 'z')) { if (mods.isShiftDown()) proc.redo(); else proc.undo(); refresh (true); return true; }
    if (! mods.isAnyModifierKeyDown() && ch >= '1' && ch <= '8') { proc.recall (ch - '1'); refresh (true); return true; }
    return false;
}

void ContourEditor::buildControls()
{
    const auto make = [this] (std::unique_ptr<PaintButton>& b, const juce::String& title, const juce::String& tip, PaintButton::Paint paint, std::function<void()> click) { b = std::make_unique<PaintButton> (title, tip, std::move (paint)); b->onClick = std::move (click); canvas.addAndMakeVisible (*b); };
    const auto boxed = [] (juce::Graphics& g, Rect r, bool over) { g.setColour (over ? field.brighter (0.06f) : juce::Colour (0xff161e20)); g.fillRoundedRectangle (r.reduced (0.6f), 8); g.setColour (outline); g.drawRoundedRectangle (r.reduced (0.6f), 8, 1.2f); };
    make (bankButton, "Bank", "Bank: new, save as, import, export", [this, boxed] (auto& g, Rect r, bool o, bool) { boxed (g, r, o); dropText (g, r, view.bank.name + (view.bank.dirty ? " " + bullet : juce::String()), text, 19.5f); }, [this] { showBankMenu(); });
    for (int i = 0; i < 8; ++i)
    {
        auto* b = slots.add (new PaintButton ("Slot " + juce::String (i + 1), "Recall slot " + juce::String (i + 1) + " (key " + juce::String (i + 1) + "). Right-click for rename, copy, paste, reset", [this, i] (juce::Graphics& g, Rect r, bool o, bool)
        {
            const float w = view.weights[(size_t) i]; const bool target = view.slot == i; auto q = r.reduced (0.8f);
            g.setColour (juce::Colour (0xff151d1f)); g.fillRoundedRectangle (q, 8); g.setColour (outline.withAlpha (o ? 1.0f : 0.8f)); g.drawRoundedRectangle (q, 8, 1.1f);
            if (w > 0) { g.setColour (mint.withAlpha (w)); g.fillRoundedRectangle (q, 8); }
            if (target && view.morphing) { g.setColour (mint); g.drawRoundedRectangle (q.reduced (1), 7, 2); g.fillRect (q.getX() + 5, q.getBottom() - 5, (q.getWidth() - 10) * view.tele.progress, 3.0f); }
            text_ (g, juce::String (i + 1), r, 20, w > 0.5f ? background : text, Justification::centred);
        }));
        b->onClick = [this, i] { proc.recall (i); refresh (true); }; b->onContext = [this, i] { showSlotMenu (i); }; canvas.addAndMakeVisible (b);
    }
    const auto segment = [] (juce::Graphics& g, Rect r, const juce::String& t, bool on, C c, float size = 20) { if (on) { g.setColour (c); g.fillRoundedRectangle (r.reduced (0.8f), 7); } text_ (g, t, r, size, on ? background : text, Justification::centred); };
    make (modeMs, "Transition in milliseconds", "Transition length in ms. 0 ms switches immediately", [this, segment] (auto& g, Rect r, bool, bool) { segment (g, r, "ms", proc.transMode->getIndex() == 0, mint); }, [this] { setChoice (*proc.transMode, 0); });
    make (modeSync, "Transition synced to tempo", "Transition length in note values or bars", [this, segment] (auto& g, Rect r, bool, bool) { segment (g, r, "Sync", proc.transMode->getIndex() == 1, mint); }, [this] { setChoice (*proc.transMode, 1); });
    make (division, "Transition length", "Morph duration. It starts immediately", [this, boxed] (auto& g, Rect r, bool o, bool) { boxed (g, r, o); const auto t = proc.transDiv->getCurrentChoiceName(); text_ (g, t, r.withTrimmedLeft (8).withTrimmedRight (25), t.length() > 4 ? 15.5f : 19.5f, text, Justification::centred); chevron (g, { r.getRight() - 16, r.getCentreY() + 1 }, 12, false, text); }, [this] { showDivisionMenu(); });
    make (undoButton, "Undo", "Undo", [this] (auto& g, Rect r, bool, bool) { undoIcon (g, r, false, proc.canUndo() ? text : dim.withAlpha (0.6f)); }, [this] { proc.undo(); refresh (true); });
    make (redoButton, "Redo", "Redo", [this] (auto& g, Rect r, bool, bool) { undoIcon (g, r, true, proc.canRedo() ? text : dim.withAlpha (0.6f)); }, [this] { proc.redo(); refresh (true); });
    make (settingsButton, "Settings", "Trigger tuning, snapping, display scale", [this] (auto& g, Rect r, bool, bool) { gearIcon (g, r, settings ? mint : text); }, [this] { showSettings (settings == nullptr); });
    make (power, "Power", "Latency-matched bypass", [this] (auto& g, Rect r, bool, bool) { const auto c = proc.bypass->get() ? dim : mint; const auto o = r.getCentre(); juce::Path p; p.addCentredArc (o.x, o.y + 1.5f, 12, 12, 0, 0.6f, juce::MathConstants<float>::twoPi - 0.6f, true); p.startNewSubPath (o.x, o.y - 14); p.lineTo (o.x, o.y - 1); stroke (g, p, c, 2.6f); },
          [this] { proc.bypass->beginChangeGesture(); proc.bypass->setValueNotifyingHost (proc.bypass->get() ? 0.0f : 1.0f); proc.bypass->endChangeGesture(); refresh (true); });
    make (gateButton, "Gate", "Select the mint gate envelope", [this] (auto& g, Rect r, bool, bool) { const float y = r.getCentreY(); const auto c = scope.shelfSelected ? mint.withAlpha (0.65f) : mint; g.setColour (c); g.fillRoundedRectangle (8, y - 2, 27, 4, 2); g.drawEllipse (33, y - 7.5f, 15, 15, 2.6f); text_ (g, "Gate", r.withTrimmedLeft (68), 22, scope.shelfSelected ? dim : text); }, [this] { scope.shelfSelected = false; scope.clearSelection(); refresh (true); });
    make (gridButton, "Grid", "Grid spacing and snapping", [this] (auto& g, Rect r, bool, bool) { const auto t = proc.layout.grid == 0 ? juce::String ("Off") : noteValues()[(size_t) proc.layout.grid - 1].name; text_ (g, t, r.withTrimmedLeft (13), t.length() > 5 ? 18.0f : 20.0f, mint); chevron (g, { r.getRight() - 24.0f + (t.length() > 5 ? 14.0f : 0.0f), r.getCentreY() + 1 }, 13, false, text); }, [this] { showGridMenu(); });
    const auto plus = [] (juce::Graphics& g, Rect r, bool cross) { juce::Path p; const auto o = r.getCentre(); p.startNewSubPath (o.x - 8, o.y); p.lineTo (o.x + 8, o.y); if (cross) { p.startNewSubPath (o.x, o.y - 8); p.lineTo (o.x, o.y + 8); } stroke (g, p, text, 2); };
    make (zoomOut, "Zoom out", "Show more time", [plus] (auto& g, Rect r, bool, bool) { plus (g, r, false); }, [this] { setZoom (proc.layout.zoomMs * 1.25); });
    make (zoomIn, "Zoom in", "Show less time", [plus] (auto& g, Rect r, bool, bool) { plus (g, r, true); }, [this] { setZoom (proc.layout.zoomMs / 1.25); });
    canvas.addAndMakeVisible (zoom); canvas.addAndMakeVisible (wave);
    make (freezeButton, "Freeze", "Hold the input waveform. Audio, editing and morphing continue", [this] (auto& g, Rect r, bool o, bool) { g.setColour (frozen ? mint.withAlpha (0.22f) : o ? field.brighter (0.08f) : field); g.fillRoundedRectangle (r, 8); if (frozen) { g.setColour (mint); g.drawRoundedRectangle (r.reduced (1), 8, 1.4f); } snowflake (g, { 37, r.getCentreY() }, frozen ? mint : text); text_ (g, "Freeze", r.withTrimmedLeft (68), 20, frozen ? mint : text); }, [this] { toggleFreeze(); });
    make (advancedButton, "Advanced", "", [this] (auto& g, Rect r, bool o, bool) { text_ (g, "Advanced", r.withTrimmedLeft (60), 20, o ? juce::Colours::white : text); chevron (g, { r.getX() + 185, r.getCentreY() + 1 }, 15, proc.layout.advanced, text); }, [this] { setAdvanced (! proc.layout.advanced); });

    const auto tabFrame = [] (juce::Graphics& g, Rect whole, bool on, C c) { g.setColour (on ? c.withAlpha (0.17f) : panel); g.fillRoundedRectangle (whole, 8); g.setColour (on ? c : outline.brighter (0.2f)); g.drawRoundedRectangle (whole, 8, 1.5f); };
    make (shelfEnable, "Dynamic high shelf on or off", "Turn the dynamic high shelf on or off for this slot", [this, tabFrame] (auto& g, Rect r, bool, bool) { const bool on = proc.layout.tab == 0, enabled = view.mixed[sShelfOn] > 0.5f; tabFrame (g, Rect (0.8f, 0.8f, 296.4f, r.getHeight() - 1.6f), on, amber); shelfIcon (g, 18, r.getCentreY(), (on ? amber : dim).withMultipliedAlpha (enabled ? 1.0f : 0.35f)); if (! enabled) { g.setColour (on ? amber : dim); g.drawLine (22, r.getBottom() - 8, 62, 8, 2); } },
          [this] { auto& p = active (ids::shelfOn); proc.beginEdit(); p.beginChangeGesture(); p.setValueNotifyingHost (p.getValue() > 0.5f ? 0.0f : 1.0f); p.endChangeGesture(); proc.endEdit(); refresh (true); });
    make (shelfTab, "Dynamic High Shelf editor", "Edit the shelf and the orange envelope", [this, tabFrame] (auto& g, Rect r, bool, bool) { const bool on = proc.layout.tab == 0; tabFrame (g, Rect (-77.2f, 0.8f, 296.4f, r.getHeight() - 1.6f), on, amber); text_ (g, "Dynamic High Shelf", r.withTrimmedLeft (3), 20, on ? text : dim); }, [this] { setTab (0); });
    const auto solo = [tabFrame] (juce::Graphics& g, Rect r, bool on, C c) { tabFrame (g, r.reduced (0.8f), on, c); headphones (g, r, on ? c : dim); };
    make (shelfSolo, "Listen to the shelf output", "Listen to the signal after the shelf, before the gate", [this, solo] (auto& g, Rect r, bool, bool) { solo (g, r, proc.monitor() == Monitor::shelf, amber); }, [this] { setMonitor (Monitor::shelf); });
    make (keyTab, "Sidechain EQ editor", "Edit the key filter. It never changes the audible signal", [this, tabFrame] (auto& g, Rect r, bool, bool) { const bool on = proc.layout.tab == 1; tabFrame (g, r.reduced (0.8f), on, lavender); bellIcon (g, 17, r.getCentreY(), on ? lavender : dim); text_ (g, "Sidechain EQ", r.withTrimmedLeft (83), 20, on ? text : dim); }, [this] { setTab (1); });
    make (keySolo, "Listen to the filtered key", "Listen to the filtered key signal", [this, solo] (auto& g, Rect r, bool, bool) { solo (g, r, proc.monitor() == Monitor::key, lavender); }, [this] { setMonitor (Monitor::key); });
    make (internalKey, "Internal key", "Detect hits on the main input", [this, segment] (auto& g, Rect r, bool, bool) { segment (g, r, "Internal", proc.keySource->getIndex() == 0, lavender, 19.5f); }, [this] { setChoice (*proc.keySource, 0, false); });
    make (externalKey, "External key", "Detect hits on the sidechain input", [this, segment] (auto& g, Rect r, bool, bool) { segment (g, r, "External", proc.keySource->getIndex() == 1, lavender, 19.5f); }, [this] { setChoice (*proc.keySource, 1, false); });
    make (hpLabel, "Key high-pass slope", "High-pass: bypass, 12 or 24 dB per octave", [this] (auto& g, Rect r, bool o, bool) { text_ (g, "HP", r.withTrimmedLeft (7), 19.5f, view.mixed[sHpOff] > 0.5f ? dim : o ? lavender : text); }, [this] { showSlopeMenu (true); });
    make (lpLabel, "Key low-pass slope", "Low-pass: bypass, 12 or 24 dB per octave", [this] (auto& g, Rect r, bool o, bool) { text_ (g, "LP", r.withTrimmedLeft (7), 19.5f, view.mixed[sLpOff] > 0.5f ? dim : o ? lavender : text); }, [this] { showSlopeMenu (false); });
    const auto mintDrop = [] (juce::Graphics& g, Rect r, bool o, const juce::String& t) { g.setColour (o ? mint.brighter (0.1f) : mint); g.fillRoundedRectangle (r, 7); text_ (g, t, r.withTrimmedLeft (6).withTrimmedRight (30), t.length() > 4 ? 17.5f : 19.0f, background, Justification::centred); chevron (g, { r.getRight() - 18, r.getCentreY() + 1 }, 12, false, background); };
    make (lookaheadButton, "Lookahead", "How early the gate opens. Latency stays constant", [this, mintDrop] (auto& g, Rect r, bool o, bool) { mintDrop (g, r, o, proc.lookahead->getCurrentChoiceName()); }, [this] { showChoice (*proc.lookahead, *lookaheadButton); });
    make (oversamplingButton, "Oversampling", "Oversampling of the shelf and gate. Latency stays constant", [this, mintDrop] (auto& g, Rect r, bool o, bool) { mintDrop (g, r, o, proc.oversampling->getCurrentChoiceName()); }, [this] { showChoice (*proc.oversampling, *oversamplingButton); });
    make (deltaButton, "Delta", "Listen to what the shelf removes", [this] (auto& g, Rect r, bool, bool) { const bool on = proc.monitor() == Monitor::delta; g.setColour (on ? amber : panel); g.fillRoundedRectangle (r.reduced (0.8f), 7); g.setColour (amber); g.drawRoundedRectangle (r.reduced (0.8f), 7, 1.5f); text_ (g, delta, r, 19, on ? background : amber, Justification::centred); }, [this] { setMonitor (Monitor::delta); });

    const auto field_ = [this] (std::unique_ptr<ValueField>& f, const juce::String& title, ids::SceneParam p, bool box, int scalar, bool logScale) {
        f = std::make_unique<ValueField> (proc, title, [this, p]() -> juce::RangedAudioParameter& { return active (p); }, box, 19.5f, box ? Justification::centred : Justification::centredRight);
        f->liveText = [this, p, scalar, logScale] { auto& q = active (p); if (! view.morphing) return q.getCurrentValueAsText(); if (p == ids::range && view.mixed[sGateMute] > 0.999f) return juce::String ("Mute"); const float v = view.mixed[(size_t) scalar]; return q.getText (q.convertTo0to1 (logScale ? std::exp (v) : v), 0); };
        canvas.addAndMakeVisible (*f); };
    field_ (threshold, "Threshold", ids::threshold, true, sThreshold, false); field_ (freq, "Shelf frequency", ids::shelfFreq, false, sShelfLogHz, true); field_ (range, "Shelf range", ids::shelfRange, false, sShelfRange, false);
    field_ (hp, "Key high-pass frequency", ids::hpFreq, false, sHpLogHz, true); field_ (lp, "Key low-pass frequency", ids::lpFreq, false, sLpLogHz, true); field_ (rangeValue, "Gate range", ids::range, false, sGateRange, false);
    const auto top = [this] { return maxFrequency (proc.rate()); };
    freq->constrain = [top] (float v) { return std::min (v, top()); };
    hp->constrain = [this] (float v) { auto& o = active (ids::lpFreq); return std::min (v, o.convertFrom0to1 (o.getValue())); }; lp->constrain = [this, top] (float v) { auto& o = active (ids::hpFreq); return juce::jmax (std::min (v, top()), o.convertFrom0to1 (o.getValue())); };
    hp->onEdit = [this] { enableKeyEdge (proc.activeSlot(), true); }; lp->onEdit = [this] { enableKeyEdge (proc.activeSlot(), false); };
    transMs = std::make_unique<ValueField> (proc, "Transition length", [this]() -> juce::RangedAudioParameter& { return *proc.transMs; }, true, 18.5f); transMs->hint = "0 ms switches immediately. Click to type"; canvas.addAndMakeVisible (*transMs);
    masterSlider = std::make_unique<ParamSlider> (proc, "Master Volume", [this]() -> juce::RangedAudioParameter& { return *proc.master; }); canvas.addAndMakeVisible (*masterSlider);
    rangeSlider = std::make_unique<ParamSlider> (proc, "Gate range", [this]() -> juce::RangedAudioParameter& { return active (ids::range); }); rangeSlider->liveNorm = [this] { auto& q = active (ids::range); return (double) (view.morphing ? q.convertTo0to1 (view.mixed[sGateRange]) : q.getValue()); }; canvas.addAndMakeVisible (*rangeSlider);
}

//============================================================================== zoom slider
float ContourEditor::ZoomSlider::pos() const { return 1.0f - (float) (std::log (e.proc.layout.zoomMs / 10) / std::log (200.0)); }
void ContourEditor::ZoomSlider::setPos (float p) { e.setZoom (10 * std::pow (200.0, 1.0 - juce::jlimit (0.0f, 1.0f, p))); }
void ContourEditor::ZoomSlider::paint (juce::Graphics& g) { drawSlider (g, getLocalBounds().toFloat(), pos()); if (hasKeyboardFocus (false)) focusRing (g, *this); }
void ContourEditor::ZoomSlider::mouseDrag (const juce::MouseEvent& ev) { setPos (pos() + (ev.position.x - last) / 180 * (ev.mods.isShiftDown() ? 0.1f : 1.0f)); last = ev.position.x; }
void ContourEditor::ZoomSlider::mouseDoubleClick (const juce::MouseEvent&) { e.setView (500, 0); }
bool ContourEditor::ZoomSlider::keyPressed (const juce::KeyPress& k) { const float s = k.getModifiers().isShiftDown() ? 0.005f : 0.04f; if (k.getKeyCode() == juce::KeyPress::rightKey) setPos (pos() + s); else if (k.getKeyCode() == juce::KeyPress::leftKey) setPos (pos() - s); else return false; return true; }
juce::String ContourEditor::ZoomSlider::getTooltip() { return "Visible time " + juce::String (e.proc.layout.zoomMs, e.proc.layout.zoomMs < 100 ? 1 : 0) + " ms\nMouse wheel over the scope zooms, Shift-wheel scrolls. Double-click to reset"; }
std::unique_ptr<juce::AccessibilityHandler> ContourEditor::ZoomSlider::createAccessibilityHandler()
{
    struct V final : juce::AccessibilityValueInterface { explicit V (ZoomSlider& o) : z (o) {} bool isReadOnly() const override { return false; } double getCurrentValue() const override { return z.pos(); } juce::String getCurrentValueAsString() const override { return juce::String (z.e.proc.layout.zoomMs, 1) + " ms visible"; } void setValue (double v) override { z.setPos ((float) v); } void setValueAsString (const juce::String& s) override { z.e.setZoom (s.getDoubleValue()); } AccessibleValueRange getRange() const override { return { { 0.0, 1.0 }, 0.01 }; } ZoomSlider& z; };
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::slider, juce::AccessibilityActions(), juce::AccessibilityHandler::Interfaces { std::make_unique<V> (*this) });
}

//============================================================================== waveform height
void ContourEditor::WaveSlider::set (float db) { e.proc.layout.waveDb = juce::jlimit (0.0f, 36.0f, db); e.refresh (true); }
void ContourEditor::WaveSlider::paint (juce::Graphics& g)
{
    const float db = e.proc.layout.waveDb, x = 24, y0 = 34, y1 = 256, y = y1 - (y1 - y0) * db / 36;
    text_ (g, "+" + juce::String (juce::roundToInt (db)), { 0, 2, 48, 22 }, 15.5f, db > 0 ? text : dim, Justification::centred);
    g.setColour (juce::Colour (0xff4a5154)); g.fillRoundedRectangle (x - 2.5f, y0 - 6, 5, y1 - y0 + 12, 2.5f); g.setColour (silver.withAlpha (0.8f)); g.fillRoundedRectangle (x - 2.5f, y, 5, y1 - y + 6, 2.5f);
    g.setColour (background); g.fillEllipse (x - 7, y - 7, 14, 14); g.setColour (silver); g.drawEllipse (x - 7, y - 7, 14, 14, 2.2f);
    const float h[] { 5, 12, 20, 12, 5 }; g.setColour (dim); for (int i = 0; i < 5; ++i) g.fillRoundedRectangle (x - 11 + (float) i * 5, 283 - h[i] / 2, 2.2f, h[i], 1.1f); if (hasKeyboardFocus (false)) focusRing (g, *this);
}
void ContourEditor::WaveSlider::mouseDrag (const juce::MouseEvent& ev) { set (e.proc.layout.waveDb - (ev.position.y - last) * 36 / 222 * (ev.mods.isShiftDown() ? 0.1f : 1.0f)); last = ev.position.y; }
void ContourEditor::WaveSlider::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) { set (e.proc.layout.waveDb + (w.isReversed ? -1.0f : 1.0f) * w.deltaY * 18); }
bool ContourEditor::WaveSlider::keyPressed (const juce::KeyPress& k) { const int c = k.getKeyCode(); if (c == juce::KeyPress::upKey) set (e.proc.layout.waveDb + 1); else if (c == juce::KeyPress::downKey) set (e.proc.layout.waveDb - 1); else return false; return true; }
juce::String ContourEditor::WaveSlider::getTooltip() { return "Waveform height +" + juce::String (e.proc.layout.waveDb, 1) + " dB\nDisplay only, the sound does not change. Double-click to reset"; }
std::unique_ptr<juce::AccessibilityHandler> ContourEditor::WaveSlider::createAccessibilityHandler()
{
    struct V final : juce::AccessibilityValueInterface { explicit V (WaveSlider& o) : s (o) {} bool isReadOnly() const override { return false; } double getCurrentValue() const override { return s.e.proc.layout.waveDb; } juce::String getCurrentValueAsString() const override { return juce::String (s.e.proc.layout.waveDb, 1) + " dB"; } void setValue (double v) override { s.set ((float) v); } void setValueAsString (const juce::String& t) override { s.set (t.getFloatValue()); } AccessibleValueRange getRange() const override { return { { 0.0, 36.0 }, 1.0 }; } WaveSlider& s; };
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::slider, juce::AccessibilityActions(), juce::AccessibilityHandler::Interfaces { std::make_unique<V> (*this) });
}

//============================================================================== settings
static constexpr int scaleWidths[] { 922, 1152, 1382, 1536, 1920 };
SettingsPanel::SettingsPanel (ContourEditor& e)
    : hysteresis (e.proc, "Hysteresis", [&e]() -> juce::RangedAudioParameter& { return e.active (ids::hysteresis); }, true, 18), lockout (e.proc, "Retrigger lockout", [&e]() -> juce::RangedAudioParameter& { return e.active (ids::lockout); }, true, 18), release (e.proc, "Detector release", [&e]() -> juce::RangedAudioParameter& { return e.active (ids::release); }, true, 18),
      snap ("Snap edits to grid", "Snap future point edits to the grid. Hold Cmd to bypass", [&e] (juce::Graphics& g, Rect r, bool, bool) { const bool on = e.proc.layout.snap; const auto t = r.withSizeKeepingCentre (46, 24); g.setColour (on ? mint : outline); g.fillRoundedRectangle (t, 12); g.setColour (on ? background : dim); g.fillEllipse (on ? t.getRight() - 21 : t.getX() + 3, t.getY() + 3, 18, 18); }),
      close ("Close settings", "Close", [] (juce::Graphics& g, Rect r, bool, bool) { const auto o = r.getCentre(); juce::Path p; p.startNewSubPath (o.x - 6, o.y - 6); p.lineTo (o.x + 6, o.y + 6); p.startNewSubPath (o.x + 6, o.y - 6); p.lineTo (o.x - 6, o.y + 6); stroke (g, p, text, 2); }), ed (e)
{
    setWantsKeyboardFocus (true); setTitle ("Settings"); for (auto* c : std::initializer_list<juce::Component*> { &hysteresis, &lockout, &release, &snap, &close }) addAndMakeVisible (c);
    snap.onClick = [this] { ed.proc.layout.snap = ! ed.proc.layout.snap; repaint(); }; close.onClick = [this] { ed.showSettings (false); };
    for (int i = 0; i < 5; ++i)
    {
        const int w = scaleWidths[i]; const auto label = juce::String (juce::roundToInt (w / 11.52)) + "%";
        scales[(size_t) i] = std::make_unique<PaintButton> ("Display scale " + label, "Window width " + juce::String (w), [this, w, label] (juce::Graphics& g, Rect r, bool o, bool) { const bool on = std::abs (ed.getWidth() - w) < 3; g.setColour (on ? mint : o ? outline : field); g.fillRoundedRectangle (r, 6); text_ (g, label, r, 16, on ? background : text, Justification::centred); });
        scales[(size_t) i]->onClick = [this, w] { ed.setScale (w); }; addAndMakeVisible (*scales[(size_t) i]);
    }
}
void SettingsPanel::resized()
{
    close.setBounds (getWidth() - 44, 10, 32, 32); hysteresis.setBounds (296, 88, 106, 32); lockout.setBounds (296, 126, 106, 32); release.setBounds (296, 164, 106, 32); snap.setBounds (326, 216, 76, 32); for (int i = 0; i < 5; ++i) scales[(size_t) i]->setBounds (20 + i * 77, 298, 72, 32);
}
void SettingsPanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1); g.setColour (juce::Colour (0xff161f22)); g.fillRoundedRectangle (r, 10); g.setColour (outline); g.drawRoundedRectangle (r, 10, 1.2f);
    text_ (g, "Settings", { 20, 10, 200, 32 }, 20, text); text_ (g, "Trigger tuning, slot " + juce::String (ed.proc.activeSlot() + 1), { 20, 52, 300, 28 }, 16, mint); text_ (g, "Hysteresis", { 20, 88, 240, 32 }, 18, text); text_ (g, "Retrigger lockout", { 20, 126, 240, 32 }, 18, text); text_ (g, "Detector release", { 20, 164, 240, 32 }, 18, text);
    g.setColour (hairline); g.fillRect (20, 206, getWidth() - 40, 1); text_ (g, "Snap edits to grid", { 20, 216, 240, 32 }, 18, text); g.setColour (hairline); g.fillRect (20, 257, getWidth() - 40, 1); text_ (g, "Display scale", { 20, 264, 240, 30 }, 18, text);
}
bool SettingsPanel::keyPressed (const juce::KeyPress& k) { if (k == juce::KeyPress::escapeKey) { ed.showSettings (false); return true; } return false; }
