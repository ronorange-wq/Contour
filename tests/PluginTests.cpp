// Tests of the plug-in layer: parameters, state, undo, automation and the live editor. All audio is generated.
#include "../plugin/Editor.h"
#include "TestFramework.h"
#include <random>
#include <set>
#include <cstdlib>
#include <new>
static thread_local bool countAllocs = false; static long allocations = 0;
void* operator new (size_t n) { if (countAllocs) ++allocations; if (auto* p = std::malloc (n ? n : 1)) return p; throw std::bad_alloc(); }
void operator delete (void* p) noexcept { if (countAllocs && p) ++allocations; std::free (p); }
void operator delete (void* p, size_t) noexcept { if (countAllocs && p) ++allocations; std::free (p); }
using namespace contour;

static void useSnare (ContourProcessor&);
struct Host final : juce::AudioPlayHead
{
    ContourProcessor p; double fs, bpm = 120; bool playing = false; int num = 4, den = 4; juce::int64 pos = 0; juce::MidiBuffer midi;
    explicit Host (double rate = 48000, int block = 512, bool withKey = false, bool snare = true) : fs (rate)
    {
        if (snare) useSnare (p);
        if (withKey) { auto l = p.getBusesLayout(); l.inputBuses.getReference (1) = juce::AudioChannelSet::stereo(); CHECK (p.setBusesLayout (l)); }
        p.setPlayHead (this); p.setRateAndBufferSizeDetails (rate, block); p.prepareToPlay (rate, block);
    }
    juce::Optional<PositionInfo> getPosition() const override { PositionInfo i; i.setBpm (bpm); i.setTimeSignature (TimeSignature { num, den }); i.setIsPlaying (playing); i.setTimeInSamples (pos); return i; }
    juce::AudioBuffer<float> run (const juce::AudioBuffer<float>& b) { auto c = b; p.processBlock (c, midi); pos += b.getNumSamples(); return c; }
};
static void useSnare (ContourProcessor& p) // the drawn example the older tests measure against
{
    const auto d = studioSnare(); for (int i = 0; i < 8; ++i) { p.setCurve (i, false, d.gate); p.setCurve (i, true, d.shelf); for (auto q : { ids::hpSlope, ids::lpSlope }) { auto& r = p.sceneParam (i, q); r.setValueNotifyingHost (r.convertTo0to1 (1)); } }
}
static juce::AudioBuffer<float> constant (int n, float v, int ch = 2) { juce::AudioBuffer<float> b (ch, n); for (int c = 0; c < ch; ++c) juce::FloatVectorOperations::fill (b.getWritePointer (c), v, n); return b; }
static float snare (juce::int64 i, double fs) // generated snare with hat bleed, two hits per second
{
    static std::mt19937 rng (5); static std::uniform_real_distribution<float> d (-1, 1); static float lp = 0;
    const double t = (double) (i % (juce::int64) (fs / 2)) / fs; const float w = d (rng); lp += 0.45f * (w - lp);
    const double body = std::sin (2 * kPi * (185 * t + 2.2 * (1 - std::exp (-t * 60)))) * std::exp (-t * 24) * 0.55 + std::sin (2 * kPi * 330 * t) * std::exp (-t * 34) * 0.25;
    return (float) (body + lp * std::exp (-t * 22) * 0.35 + w * std::exp (-t * 120) * 0.2 + (w - lp) * 0.006);
}
static void flatScenes (ContourProcessor& p, std::array<float, 3> closure)
{
    for (int i = 0; i < 3; ++i) p.setCurve (i, false, makeCurve ({ { 0, closure[(size_t) i], 0 }, { 10, closure[(size_t) i], 0 } }));
    for (int s = 0; s < 8; ++s) { p.sceneParam (s, ids::shelfOn).setValueNotifyingHost (0); p.sceneParam (s, ids::hpSlope).setValueNotifyingHost (0); p.sceneParam (s, ids::lpSlope).setValueNotifyingHost (0); }
}
static double db (float v) { return 20 * std::log10 (std::abs (v) + 1e-20); }
static void set (juce::RangedAudioParameter& p, float plain) { p.setValueNotifyingHost (p.convertTo0to1 (plain)); }

TEST ("Parameters: 105 unique stable IDs, documented defaults, text entry")
{
    ContourProcessor p; std::set<juce::String> seen; for (auto* q : p.getParameters()) seen.insert (dynamic_cast<juce::AudioProcessorParameterWithID*> (q)->paramID);
    CHECK (seen.size() == 105 && p.getParameters().size() == 105); for (auto id : { "slot", "transition_mode", "transition_ms", "transition_sync", "master", "lookahead", "oversampling", "key_source", "bypass", "s1_threshold", "s8_release" }) CHECK (seen.count (id));
    CHECK (p.transDiv->getCurrentChoiceName() == "1/8"); CHECK (p.transMode->getCurrentChoiceName() == "Sync"); CHECK (p.lookahead->getCurrentChoiceName() == "10 ms"); CHECK (p.oversampling->getIndex() == 2);
    const auto parse = [] (juce::RangedAudioParameter& q, const char* t) { return (double) q.convertFrom0to1 (q.getValueForText (juce::String::fromUTF8 (t))); };
    NEAR (parse (p.sceneParam (0, ids::shelfFreq), "3.2k"), 3200, 0.5); NEAR (parse (p.sceneParam (0, ids::threshold), "-18 dB"), -18, 0.01); NEAR (parse (p.sceneParam (0, ids::threshold), "18"), -18, 0.01); NEAR (parse (p.sceneParam (0, ids::range), "mute"), -97, 0.01); NEAR (parse (*p.master, "+6"), 6, 0.01); NEAR (parse (*p.transMs, "0"), 0, 0);
    NEAR (parse (p.sceneParam (0, ids::shelfRange), "\xe2\x88\x92" "12.5"), -12.5, 0.01);
}
TEST ("Buses: mono and stereo main, optional mono or stereo key, nothing else")
{
    ContourProcessor p; using S = juce::AudioChannelSet; const auto ok = [&] (S in, S out, S key) { juce::AudioProcessor::BusesLayout l; l.inputBuses.add (in); l.inputBuses.add (key); l.outputBuses.add (out); return p.checkBusesLayoutSupported (l); };
    CHECK (ok (S::mono(), S::mono(), S::disabled())); CHECK (ok (S::stereo(), S::stereo(), S::mono())); CHECK (ok (S::mono(), S::mono(), S::stereo())); CHECK (! ok (S::mono(), S::stereo(), S::disabled())); CHECK (! ok (S::create5point1(), S::create5point1(), S::disabled()));
}
TEST ("External key: triggers from the key bus only; a missing key warns and never falls back")
{
    Host h (48000, 512, true); set (*h.p.keySource, 1); juce::AudioBuffer<float> b (4, 512); b.clear(); for (int i = 0; i < 512; ++i) { b.setSample (0, i, 0.5f); b.setSample (1, i, 0.5f); }
    for (int i = 0; i < 10; ++i) h.run (b); Telemetry t; h.p.engine.telemetry.read (t); CHECK (t.hitCount == 0); b.setSample (2, 7, 0.9f); h.run (b); h.p.engine.telemetry.read (t); CHECK (t.hitCount == 1); CHECK (! h.p.externalKeyMissing());
    Host m; set (*m.p.keySource, 1); for (int i = 0; i < 20; ++i) m.run (constant (512, 0.5f)); m.p.engine.telemetry.read (t); CHECK (t.hitCount == 0); CHECK (m.p.externalKeyMissing()); CHECK (m.p.keySource->getIndex() == 1);
}
TEST ("RELEASE BLOCKER Host automation, 0 ms: committed at the offset inside the block")
{
    for (int offset : { 0, 1, 200, 511 })
    {
        Host h; flatScenes (h.p, { 0.1f, 0.5f, 0.9f }); set (*h.p.transMode, 0); set (*h.p.transMs, 0); set (*h.p.oversampling, 0); h.p.prepareToPlay (48000, 512);
        std::vector<float> out; const auto push = [&] { auto o = h.run (constant (512, 0.5f)); out.insert (out.end(), o.getReadPointer (0), o.getReadPointer (0) + 512); };
        for (int i = 0; i < 20; ++i) push();
        h.p.timedParameter (*h.p.slot, offset, h.p.slot->convertTo0to1 (1)); h.p.slot->setValueNotifyingHost (h.p.slot->convertTo0to1 (1)); // what the VST3 wrapper does
        for (int i = 0; i < 10; ++i) push();
        const size_t at = (size_t) (20 * 512 + offset + h.p.getLatencySamples()); NEAR (db (out[at - 1] / 0.5f), -6, 0.01); NEAR (db (out[at] / 0.5f), -30, 0.01);
    }
}
TEST ("RELEASE BLOCKER Host automation, Sync 1 bar: -6/-9.75/-18/-26.25/-30 dB, transport stopped, tempo and meter from the host")
{
    for (bool playing : { false, true })
    {
        Host h; h.playing = playing; flatScenes (h.p, { 0.1f, 0.5f, 0.9f }); set (*h.p.transDiv, 21); set (*h.p.oversampling, 0); h.p.prepareToPlay (48000, 512); CHECK (h.p.transDiv->getCurrentChoiceName() == "1 bar");
        std::vector<float> out; const auto push = [&] { auto o = h.run (constant (512, 0.5f)); out.insert (out.end(), o.getReadPointer (0), o.getReadPointer (0) + 512); };
        for (int i = 0; i < 20; ++i) push(); h.p.timedParameter (*h.p.slot, 100, h.p.slot->convertTo0to1 (1)); h.p.slot->setValueNotifyingHost (h.p.slot->convertTo0to1 (1)); for (int i = 0; i < 220; ++i) push();
        const size_t at = (size_t) (20 * 512 + 100 + h.p.getLatencySamples()); const double want[] { -6, -9.75, -18, -26.25, -30 }; for (size_t q = 0; q < 5; ++q) NEAR (db (out[at + q * 24000] / 0.5f), want[q], 0.01);
    }
    Host w; w.num = 3; flatScenes (w.p, { 0.1f, 0.5f, 0.9f }); set (*w.p.transDiv, 21); w.run (constant (512, 0.5f)); w.p.recall (1); int blocks = 0; Telemetry t; do { w.run (constant (512, 0.5f)); w.p.engine.telemetry.read (t); ++blocks; } while (t.morphing && blocks < 1000); NEAR (blocks * 512, 72000 + 524, 1100); // 3/4 bar
}
TEST ("State: everything round-trips, 0 ms survives, monitor is off, load does not morph")
{
    Host a; auto& p = a.p; std::mt19937 rng (3); for (auto* q : p.getParameters()) { const float v = (float) (rng() % 1000) / 999.0f; q->setValueNotifyingHost (q->isBoolean() ? std::round (v) : v); }
    for (int s = 0; s < 8; ++s) { set (p.sceneParam (s, ids::hpFreq), 100); set (p.sceneParam (s, ids::lpFreq), 5000); } set (*p.transMode, 0); set (*p.transMs, 0); set (*p.slot, 5); p.bypass->setValueNotifyingHost (0);
    Curve c = studioSnare().gate; for (int i = 0; i < 58; ++i) c.insert (505.0f + (float) i * 3, 0.9f); c.move (c.count - 1, 900, 0.7); CHECK (c.valid()); p.setCurve (6, true, c); p.setSlotName (2, "Ghost <&> notes"); p.layout = { true, 1, 1400, 9, true, 73.5 }; p.setMonitor (Monitor::delta);
    juce::MemoryBlock m; p.getStateInformation (m); Host b; b.p.setStateInformation (m.getData(), (int) m.getSize());
    for (int i = 0; i < p.getParameters().size(); ++i) NEAR (b.p.getParameters()[i]->getValue(), p.getParameters()[i]->getValue(), 2e-5);
    const auto x = p.bankCopy(), y = b.p.bankCopy(); for (size_t i = 0; i < 8; ++i) { CHECK (x.curves[i].gate == y.curves[i].gate); CHECK (x.curves[i].shelf == y.curves[i].shelf); CHECK (x.slotNames[i] == y.slotNames[i]); }
    CHECK (b.p.transMs->get() == 0 && b.p.transMode->getIndex() == 0); CHECK (b.p.activeSlot() == 5); CHECK (b.p.monitor() == Monitor::off); CHECK (b.p.layout.advanced && b.p.layout.tab == 1 && b.p.layout.width == 1400 && b.p.layout.grid == 9 && b.p.layout.snap); NEAR (b.p.layout.zoomMs, 73.5, 1e-9); CHECK (y.dirty);
    set (*b.p.transMode, 1); b.run (constant (512, 0)); Telemetry t; b.p.engine.telemetry.read (t); CHECK (t.target == 5 && ! t.morphing);
}
TEST ("State: corrupt, newer or out-of-range data is rejected without touching the session")
{
    Host h; set (*h.p.master, -7); juce::MemoryBlock good; h.p.getStateInformation (good); const auto text = juce::AudioProcessor::getXmlFromBinary (good.getData(), (int) good.getSize())->toString(); set (*h.p.master, -3);
    const auto attempt = [&] (const juce::String& s) { juce::MemoryBlock m; if (auto x = juce::parseXML (s)) juce::AudioProcessor::copyXmlToBinary (*x, m); else m.append ("garbage", 7); h.p.setStateInformation (m.getData(), (int) m.getSize()); NEAR (h.p.master->get(), -3, 0.02); };
    // Corrupt by attribute, not by matching printed numbers: the last float digit differs between CPUs.
    const auto corrupt = [&] (auto&& edit) { auto x = juce::parseXML (text); edit (*x); const auto t = x->toString(); CHECK (t != text); attempt (t); };
    const auto slot = [] (juce::XmlElement& x) { return x.getChildByName ("CONTOUR_BANK")->getChildByName ("SLOT"); };
    attempt (text.substring (0, text.length() / 2)); attempt (""); attempt ("<X/>"); corrupt ([] (auto& x) { x.setAttribute ("version", 9); }); corrupt ([] (auto& x) { x.getChildByName ("GLOBALS")->setAttribute ("master", "9-7.0"); }); corrupt ([] (auto& x) { x.getChildByName ("GLOBALS")->setAttribute ("master", 99); });
    corrupt ([&] (auto& x) { slot (x)->setAttribute ("threshold", "nan"); }); corrupt ([&] (auto& x) { slot (x)->setAttribute ("threshold", 5); }); corrupt ([&] (auto& x) { slot (x)->removeAttribute ("range"); }); corrupt ([&] (auto& x) { slot (x)->getChildByName ("GATE")->getChildElement (2)->setAttribute ("t", 10.0); }); corrupt ([&] (auto& x) { slot (x)->setTagName ("SLOPE"); });
    h.p.setStateInformation (good.getData(), (int) good.getSize() / 2); NEAR (h.p.master->get(), -3, 0.02); h.p.setStateInformation (good.getData(), (int) good.getSize()); NEAR (h.p.master->get(), -7, 0.02);
}
TEST ("Bank: independent slots, dirty mark, save, load, version check, copy/paste/reset/rename, undo")
{
    ContourProcessor p; useSnare (p); const auto original = p.bankCopy(); auto c = p.curve (0, false); c.move (2, 150, 0.3); p.beginEdit(); p.setCurve (0, false, c); p.endEdit(); for (int i = 1; i < 8; ++i) CHECK (p.curve (i, false) == original.curves[0].gate); CHECK (p.bankCopy().dirty);
    const auto f = juce::File::createTempFile (".contourbank"); CHECK (p.saveBank (f).wasOk()); CHECK (! p.bankCopy().dirty); p.copySlot (0); CHECK (p.pasteSlot (4)); CHECK (p.curve (4, false) == c); p.undo(); CHECK (p.curve (4, false) == original.curves[0].gate); p.redo(); CHECK (p.curve (4, false) == c);
    p.resetSlot (0); CHECK (p.curve (0, false).count == 0); p.newBank(); CHECK (p.bankCopy().name == "Untitled" && ! p.bankCopy().dirty); CHECK (p.loadBank (f).wasOk()); CHECK (p.curve (0, false) == c); p.undo(); CHECK (p.curve (0, false).count == 0); CHECK (p.bankCopy().name == "Untitled");
    auto t = p.bankToTree(); t.setProperty ("version", 3, nullptr); CHECK (p.applyBank (t).failed()); t.setProperty ("version", 1, nullptr); t.removeChild (0, nullptr); CHECK (p.applyBank (t).failed()); f.replaceWithText ("not xml"); CHECK (p.loadBank (f).failed()); f.deleteFile();
}

//============================================================================== editor
static juce::File shots()
{
    const auto d = juce::SystemStats::getEnvironmentVariable ("CONTOUR_SHOTS", {}); return d.isEmpty() ? juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("contour-shots") : juce::File (d);
}
static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
static void play (Host& h, double seconds, int mediaPerMs = 1)
{
    const int blocks = (int) (seconds * h.fs / 512); for (int b = 0; b < blocks; ++b) { juce::AudioBuffer<float> x (2, 512); for (int i = 0; i < 512; ++i) { const float v = snare (h.pos + i, h.fs); x.setSample (0, i, v); x.setSample (1, i, v); } h.run (x); if (b % 4 == 0) pump (mediaPerMs > 1 ? 40 : 1); }
}
static juce::Image shot (ContourEditor& e, const juce::String& name, int width = 1536)
{
    e.refresh (true); const auto img = e.createComponentSnapshot (e.getLocalBounds(), true, (float) width / (float) e.getWidth()); shots().createDirectory(); const auto f = shots().getChildFile (name + ".png"); f.deleteFile(); juce::FileOutputStream o (f); juce::PNGImageFormat().writeImageToStream (img, o); return img;
}
static juce::MouseEvent mouse (juce::Component& c, juce::Point<float> p, juce::Point<float> down, int clicks = 1, juce::ModifierKeys m = juce::ModifierKeys::leftButtonModifier)
{
    return { juce::Desktop::getInstance().getMainMouseSource(), p, m, 1, 0, 0, 0, 0, &c, &c, juce::Time::getCurrentTime(), down, juce::Time::getCurrentTime(), clicks, p != down };
}
static void drag (juce::Component& c, juce::Point<float> a, juce::Point<float> b) { c.mouseDown (mouse (c, a, a)); for (int i = 1; i <= 8; ++i) c.mouseDrag (mouse (c, a + (b - a) * ((float) i / 8), a)); c.mouseUp (mouse (c, b, a)); }

TEST ("Editor: three views rendered with live data")
{
    Host h; auto ed = std::unique_ptr<juce::AudioProcessorEditor> (h.p.createEditor()); auto& e = *dynamic_cast<ContourEditor*> (ed.get());
    CHECK (e.getWidth() == 1152 && e.getHeight() == 405); play (h, 2.3); pump (80);
    auto a = shot (e, "01-compact"); CHECK (a.getHeight() == 540); CHECK (! e.shownCapture->samples.empty()); CHECK (! e.eq.isVisible());
    e.setAdvanced (true); CHECK (e.getWidth() == 1152 && e.getHeight() == 768); play (h, 2.07, 2); auto b = shot (e, "02-high-shelf"); CHECK (b.getHeight() == 1024); e.setTab (1); play (h, 2.0, 2); shot (e, "03-sidechain"); CHECK (e.spectra.key[200] > -90);
}
TEST ("RELEASE BLOCKER Editor: curves, EQ response and numbers follow the DSP weights during a morph, also frozen")
{
    Host h; h.p.setCurve (1, false, makeCurve ({ { 0, 0, 0 }, { 30, 0.15f, 0.3f }, { 90, 0.35f, -0.4f }, { 400, 0.5f, 0 } })); h.p.setCurve (1, true, makeCurve ({ { 0, 0, 0 }, { 300, 1, 0 } })); set (h.p.sceneParam (1, ids::shelfFreq), 1200); set (h.p.sceneParam (1, ids::threshold), -40); set (*h.p.transDiv, 21); set (h.p.sceneParam (1, ids::shelfRange), -12);
    auto ed = std::unique_ptr<juce::AudioProcessorEditor> (h.p.createEditor()); auto& e = *dynamic_cast<ContourEditor*> (ed.get()); e.setAdvanced (true); play (h, 1.0); e.toggleFreeze(); const auto frozen = e.shownCapture;
    e.refresh(); const double y0 = e.view.gateDbAt (400); h.p.recall (1); e.refresh(); NEAR (e.view.gateDbAt (400), y0, 1e-9); // no instant jump to the target artwork
    const double target = [&] { ViewState v = e.view; v.weights.fill (0); v.weights[1] = 1; return v.gateDbAt (400); }(); double last = y0; int moving = 0; float progress = 0;
    for (int i = 0; i < 100; ++i) { h.run (constant (512, 0.0f)); e.refresh(); const double v = e.view.gateDbAt (400); moving += std::abs (v - last) > 1e-7; CHECK (v >= last - 1e-6); last = v; CHECK (e.view.tele.progress >= progress); progress = e.view.tele.progress; if (i == 94) shot (e, "04-morph-halfway"); }
    CHECK (moving > 95); CHECK (e.view.morphing); CHECK (e.threshold->valueText() != "-24 dB"); NEAR (std::exp (e.view.mixed[sShelfLogHz]), 4800 * std::pow (0.25, e.view.weights[1]), 20); CHECK (e.shownCapture == frozen);
    for (int i = 0; i < 100; ++i) h.run (constant (512, 0.0f)); e.refresh(); CHECK (! e.view.morphing); CHECK (e.view.gateDbAt (400) == target);
    set (*h.p.transMode, 0); set (*h.p.transMs, 0); h.p.recall (0); h.run (constant (1024, 0)); e.refresh(); CHECK (! e.view.morphing && e.view.gateDbAt (400) == y0); // 0 ms: final shape on the next frame
}
TEST ("Editor: point editing, bending, deleting, snapping, wheel zoom, one undo step per gesture")
{
    Host h; auto ed = std::unique_ptr<juce::AudioProcessorEditor> (h.p.createEditor()); auto& e = *dynamic_cast<ContourEditor*> (ed.get()); auto& s = e.scope; const auto start = h.p.curve (0, false);
    const auto q = s.nodePoint (false, 3); drag (s, q, q + juce::Point<float> (60, -30)); auto c = h.p.curve (0, false); NEAR (c.nodes[3].timeMs, 170 + 60 * 500 / 1381.0, 0.5); CHECK (c.nodes[3].closure < 0.4f); CHECK (c.valid()); e.proc.undo(); CHECK (h.p.curve (0, false) == start); CHECK (! h.p.canUndo()); e.proc.redo(); CHECK (h.p.curve (0, false) == c); e.proc.undo(); e.refresh();
    drag (s, q, q + juce::Point<float> (900, 0)); CHECK (h.p.curve (0, false).valid()); e.proc.undo(); e.refresh();
    const juce::Point<float> empty (ScopeView::left + 900, ScopeView::zero + 20); s.mouseDoubleClick (mouse (s, empty, empty, 2)); CHECK (h.p.curve (0, false).count == 7); NEAR (s.nodePoint (false, s.selectedNode).getDistanceFrom (empty), 0, 0.5); const auto n = s.nodePoint (false, s.selectedNode); s.mouseDown (mouse (s, n, n, 1, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier))); CHECK (h.p.curve (0, false) == start);
    const juce::Point<float> seg (s.xOf (250), ScopeView::zero + (ScopeView::bottom - ScopeView::zero) * (float) GateAxis::position (-60 * start.closureAt (250))); drag (s, seg, seg + juce::Point<float> (0, -40)); CHECK (h.p.curve (0, false).nodes[3].bend > start.nodes[3].bend); CHECK (h.p.curve (0, false).closureAt (250) < start.closureAt (250)); e.refresh();
    const juce::Point<float> seg2 (s.xOf (250), ScopeView::zero + (ScopeView::bottom - ScopeView::zero) * (float) GateAxis::position (-60 * h.p.curve (0, false).closureAt (250))); const juce::ModifierKeys alt (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier); s.mouseDown (mouse (s, seg2, seg2, 1, alt)); s.mouseUp (mouse (s, seg2, seg2, 1, alt)); CHECK (h.p.curve (0, false).nodes[3].bend == 0); e.refresh();
    h.p.layout.snap = true; const auto r = s.nodePoint (false, 3); drag (s, r, { s.xOf (240), r.y }); NEAR (h.p.curve (0, false).nodes[3].timeMs, 250, 0.01); const auto before = h.p.curve (0, false); h.p.layout.grid = 5; e.refresh(); CHECK (h.p.curve (0, false) == before);
    juce::MouseWheelDetails w; w.deltaX = 0; w.deltaY = 0.5f; w.isReversed = w.isSmooth = w.isInertial = false; s.mouseWheelMove (mouse (s, r, r), w); CHECK (h.p.layout.zoomMs < 500); NEAR (e.zoom.pos(), 1 - std::log (h.p.layout.zoomMs / 10) / std::log (200.0), 1e-5); CHECK (h.p.curve (0, false) == before); e.setZoom (1); NEAR (h.p.layout.zoomMs, 10, 0); play (h, 0.6); pump (60); shot (e, "05-zoom-10ms"); e.zoom.mouseDoubleClick (mouse (e.zoom, {}, {})); NEAR (h.p.layout.zoomMs, 500, 0);
    h.p.layout.snap = false; e.setAdvanced (true); s.shelfSelected = true; e.refresh(); const auto o = s.nodePoint (true, 1); drag (s, o, o + juce::Point<float> (20, 10)); CHECK (h.p.curve (0, true).nodes[1].timeMs > 25); CHECK (h.p.curve (0, false) == before);
}
TEST ("Editor: opens flat with no points, key filter off; double-click on the line adds; Delete and Cmd-A remove everything")
{
    Host h (48000, 512, false, false); CHECK (h.p.lookahead->getIndex() == 4); for (int i = 0; i < 8; ++i) { CHECK (h.p.curve (i, false).count == 0 && h.p.curve (i, true).count == 0); CHECK (h.p.sceneSettings (i).hpSlope == 0 && h.p.sceneSettings (i).lpSlope == 0); }
    auto ed = std::unique_ptr<juce::AudioProcessorEditor> (h.p.createEditor()); auto& e = *dynamic_cast<ContourEditor*> (ed.get()); auto& s = e.scope; play (h, 2.3); pump (80); shot (e, "08-flat-default"); CHECK (e.view.gateDbAt (300) == 0 && e.view.shelfDbAt (300) == 0);
    const auto dbl = [&] (float x, float y) { const juce::Point<float> p (x, y); s.mouseDown (mouse (s, p, p)); s.mouseUp (mouse (s, p, p)); s.mouseDown (mouse (s, p, p, 2)); s.mouseDoubleClick (mouse (s, p, p, 2)); s.mouseUp (mouse (s, p, p, 2)); e.refresh(); };
    dbl (600, ScopeView::zero); CHECK (h.p.curve (0, false).count == 1); dbl (900, ScopeView::zero + 150); dbl (1300, ScopeView::bottom - 2); CHECK (h.p.curve (0, false).count == 3); CHECK (s.selectedNode == 2); NEAR (h.p.curve (0, false).closureAt (0), 0, 0);
    const juce::KeyPress del (juce::KeyPress::deleteKey), all ('a', juce::ModifierKeys::commandModifier, 0); for (int n = 2; n >= 0; --n) { s.clearSelection(); s.selectedNode = 0; CHECK (s.keyPressed (del)); CHECK (h.p.curve (0, false).count == n); } CHECK (s.keyPressed (del)); // consumed with nothing selected
    for (int i = 0; i < 3; ++i) h.p.undo(); e.refresh(); CHECK (h.p.curve (0, false).count == 3); CHECK (s.keyPressed (all)); CHECK (s.keyPressed (juce::KeyPress (juce::KeyPress::backspaceKey))); CHECK (h.p.curve (0, false).count == 0); h.p.undo(); e.refresh(); CHECK (h.p.curve (0, false).count == 3);
    drag (s, { 560, 60 }, { 1000, 300 }); CHECK (s.marked[0] && s.marked[1] && ! s.marked[2]); s.keyPressed (del); CHECK (h.p.curve (0, false).count == 1);
    e.setAdvanced (true); e.setTab (0); dbl (700, ScopeView::zero + 100); CHECK (h.p.curve (0, true).count == 1 && h.p.curve (0, false).count == 1); e.setTab (1); play (h, 0.3); shot (e, "09-key-filter-off");
    const auto hp = e.eq.handle (0); NEAR (hp.y, EqView::zero, 0.01); drag (e.eq, hp, hp + juce::Point<float> (60, 0)); CHECK (h.p.sceneSettings (0).hpSlope == 1 && h.p.sceneSettings (0).lpSlope == 0); h.p.undo(); e.refresh(); CHECK (h.p.sceneSettings (0).hpSlope == 0); e.lp->setPlain (5000); CHECK (h.p.sceneSettings (0).lpSlope == 1); e.lp->mouseDoubleClick (mouse (*e.lp, {}, {}));
    juce::MemoryBlock m; h.p.getStateInformation (m); Host k (48000, 512, false, false); k.p.setStateInformation (m.getData(), (int) m.getSize()); CHECK (k.p.curve (0, true) == h.p.curve (0, true)); CHECK (k.p.curve (1, false).count == 0);
}
TEST ("Editor: zoomed view scrolls with wheel, ruler and bar; waveform height is display only")
{
    Host h; auto ed = std::unique_ptr<juce::AudioProcessorEditor> (h.p.createEditor()); auto& e = *dynamic_cast<ContourEditor*> (ed.get()); auto& s = e.scope; auto& l = h.p.layout; play (h, 0.4); pump (60); const juce::Point<float> mid (781, 200);
    juce::MouseWheelDetails w; w.deltaX = 0; w.deltaY = 0.6f; w.isReversed = w.isSmooth = w.isInertial = false; const double under = s.msAt (mid.x); s.mouseWheelMove (mouse (s, mid, mid), w); CHECK (l.zoomMs < 300); NEAR (s.msAt (mid.x), under, 0.01); // zooms around the pointer
    const double a = l.scrollMs; w.deltaX = -0.2f; w.deltaY = 0; s.mouseWheelMove (mouse (s, mid, mid), w); CHECK (l.scrollMs > a); const double b = l.scrollMs; w.deltaX = 0; w.deltaY = 0.2f; s.mouseWheelMove (mouse (s, mid, mid, 1, juce::ModifierKeys::shiftModifier), w); CHECK (l.scrollMs < b); const double z = l.zoomMs;
    e.setView (100, 120); drag (s, { 800, 20 }, { 662, 20 }); NEAR (l.scrollMs, 130, 0.2); shot (e, "10-scrolled"); const auto q = s.nodePoint (false, 3); drag (s, q, q + juce::Point<float> (138, 0)); NEAR (h.p.curve (0, false).nodes[3].timeMs, 180, 0.2); h.p.undo(); e.refresh();
    drag (s, { 200, ScopeView::bottom + 46 }, { 4000, ScopeView::bottom + 46 }); NEAR (l.scrollMs, 1900, 0.01); e.setView (500, -50); CHECK (l.scrollMs == 0); CHECK (z > 0);
    e.wave.set (24); CHECK (l.waveDb == 24); shot (e, "11-waveform-height"); w.deltaX = 0; w.deltaY = 1; e.wave.mouseWheelMove (mouse (e.wave, {}, {}), w); CHECK (l.waveDb == 36); e.wave.mouseDoubleClick (mouse (e.wave, {}, {})); CHECK (l.waveDb == 0);
    const auto c = h.p.curve (0, false); e.setView (30, 1000); e.wave.set (36); e.createComponentSnapshot (e.getLocalBounds()); CHECK (h.p.curve (0, false) == c);
    juce::MemoryBlock m; h.p.getStateInformation (m); Host k; k.p.setStateInformation (m.getData(), (int) m.getSize()); NEAR (k.p.layout.scrollMs, 1000, 1e-6); NEAR (k.p.layout.waveDb, 36, 1e-6);
}
TEST ("Editor: grid labels project exactly and reduce; every grid and tempo draws")
{
    CHECK (ScopeView::offsetLabel (3, 3) == "3/16"); CHECK (ScopeView::offsetLabel (4, 3) == "1/4"); CHECK (ScopeView::offsetLabel (2, 10) == "3/16"); CHECK (ScopeView::offsetLabel (16, 3) == "1"); CHECK (ScopeView::offsetLabel (1, 17) == "1/16 T"); CHECK (ScopeView::offsetLabel (5, 3, 4) == "5/64"); CHECK (ScopeView::offsetLabel (4, 3, 4) == "1/16"); CHECK (ScopeView::offsetLabel (1, 17, 2) == "1/32 T");
    Host h; auto ed = std::unique_ptr<juce::AudioProcessorEditor> (h.p.createEditor()); auto& e = *dynamic_cast<ContourEditor*> (ed.get()); NEAR (e.scope.xOf (125), 91 + 1381 * 0.25, 0.01); NEAR (e.scope.xOf (500), 1472, 0.01);
    for (int g = 0; g <= 21; ++g) for (double z : { 10.0, 500.0, 2000.0 }) { h.p.layout.grid = g; h.bpm = 40 + g * 9; h.run (constant (64, 0)); e.setZoom (z); e.createComponentSnapshot (e.getLocalBounds()); } NEAR (e.view.bpm, 229, 1e-9);
}
TEST ("Editor: filter handles, HP below LP, double-click reset")
{
    Host h; h.p.layout.advanced = true; auto ed = std::unique_ptr<juce::AudioProcessorEditor> (h.p.createEditor()); auto& e = *dynamic_cast<ContourEditor*> (ed.get()); auto& q = e.eq; const auto f = [&] (ids::SceneParam p) { auto& r = h.p.sceneParam (0, p); return (double) r.convertFrom0to1 (r.getValue()); };
    const auto a = q.handle (0); drag (q, a, a + juce::Point<float> (-200, 16)); NEAR (f (ids::shelfFreq), 4800 * std::pow (1000.0, -200 / 1427.0), 15); NEAR (f (ids::shelfRange), -28, 0.2); h.p.undo(); NEAR (f (ids::shelfFreq), 4800, 1); NEAR (f (ids::shelfRange), -24, 0.01); CHECK (! h.p.canUndo());
    e.setTab (1); const auto hp = q.handle (0); drag (q, hp, hp + juce::Point<float> (1300, 0)); CHECK (f (ids::hpFreq) <= f (ids::lpFreq) + 0.5); q.mouseDoubleClick (mouse (q, q.handle (0), q.handle (0), 2)); NEAR (f (ids::hpFreq), 120, 0.5); const auto lp = q.handle (1); drag (q, lp, lp + juce::Point<float> (-1300, 0)); CHECK (f (ids::lpFreq) >= f (ids::hpFreq) - 0.5);
}
TEST ("Editor: every button acts; collapsing ends monitoring and keeps width and tab; views never change the sound")
{
    Host h; auto ed = std::unique_ptr<juce::AudioProcessorEditor> (h.p.createEditor()); auto& e = *dynamic_cast<ContourEditor*> (ed.get()); const auto click = [] (std::unique_ptr<PaintButton>& b) { b->onClick(); };
    click (e.advancedButton); CHECK (h.p.layout.advanced); click (e.keyTab); CHECK (h.p.layout.tab == 1); e.setScale (1382); CHECK (e.getWidth() == 1382 && e.getHeight() == 921);
    click (e.keySolo); CHECK (h.p.monitor() == Monitor::key); click (e.shelfSolo); CHECK (h.p.monitor() == Monitor::shelf); click (e.deltaButton); CHECK (h.p.monitor() == Monitor::delta); click (e.deltaButton); CHECK (h.p.monitor() == Monitor::off); click (e.deltaButton); play (h, 0.1); shot (e, "06-monitor-indicator");
    click (e.advancedButton); CHECK (h.p.monitor() == Monitor::off); CHECK (e.getWidth() == 1382 && e.getHeight() == 486); click (e.advancedButton); CHECK (h.p.layout.tab == 1); click (e.shelfTab); CHECK (h.p.layout.tab == 0);
    click (e.externalKey); CHECK (h.p.keySource->getIndex() == 1); play (h, 0.1); CHECK (e.statusText().contains ("not connected")); click (e.internalKey); CHECK (h.p.keySource->getIndex() == 0);
    click (e.modeMs); CHECK (h.p.transMode->getIndex() == 0 && e.transMs->isVisible()); click (e.modeSync); CHECK (h.p.transMode->getIndex() == 1 && e.division->isVisible()); click (e.undoButton); CHECK (h.p.transMode->getIndex() == 0); click (e.redoButton); CHECK (h.p.transMode->getIndex() == 1);
    click (e.power); CHECK (h.p.bypass->get()); click (e.power); CHECK (! h.p.bypass->get()); click (e.freezeButton); CHECK (e.frozen); click (e.freezeButton); CHECK (! e.frozen); click (e.shelfEnable); CHECK (h.p.sceneParam (0, ids::shelfOn).getValue() < 0.5f); click (e.shelfEnable); const double z = h.p.layout.zoomMs; click (e.zoomIn); CHECK (h.p.layout.zoomMs < z); click (e.zoomOut);
    e.slots[4]->onClick(); CHECK (h.p.activeSlot() == 4); CHECK (e.keyPressed (juce::KeyPress ('3', {}, '3'))); CHECK (h.p.activeSlot() == 2); click (e.gateButton); CHECK (! e.scope.shelfSelected); click (e.settingsButton); CHECK (e.settings != nullptr); shot (e, "07-settings"); click (e.settingsButton); pump (30); CHECK (e.settings == nullptr);
    e.threshold->setPlain (-31); NEAR (h.p.sceneSettings (2).thresholdDb, -31, 0.05); e.masterSlider->setPlain (-6); NEAR (h.p.master->get(), -6, 0.02); e.rangeSlider->mouseDoubleClick (mouse (*e.rangeSlider, {}, {})); NEAR (h.p.sceneSettings (2).gateRangeDb, -60, 0.01);
    const auto render = [] (bool ui) { Host k; std::unique_ptr<juce::AudioProcessorEditor> x; if (ui) x.reset (k.p.createEditor()); auto* y = dynamic_cast<ContourEditor*> (x.get()); std::vector<float> out; std::mt19937 rng (1); for (int b = 0; b < 90; ++b) { juce::AudioBuffer<float> in (2, 512); for (int i = 0; i < 512; ++i) { const float v = (float) (rng() % 2000) / 1000 - 1; in.setSample (0, i, v); in.setSample (1, i, -v); } if (y) { if (b % 9 == 0) y->setAdvanced (! k.p.layout.advanced); if (b % 7 == 0) y->setTab (b % 2); if (b % 5 == 0) y->toggleFreeze(); y->setZoom (20 + b * 9); } auto o = k.run (in); out.insert (out.end(), o.getReadPointer (0), o.getReadPointer (0) + 512); } return out; };
    CHECK (render (false) == render (true));
}

TEST ("processBlock: no C++ heap use while editing, recalling and analysing")
{
    Host h (48000, 256, true); h.p.engine.analysisEnabled = true; juce::AudioBuffer<float> b (4, 256); allocations = 0;
    for (int i = 0; i < 600; ++i)
    {
        for (int c = 0; c < 4; ++c) for (int k = 0; k < 256; ++k) b.setSample (c, k, snare (h.pos + k, 48000));
        if (i % 20 == 0) h.p.recall (i / 20 % 8); if (i % 7 == 0) set (h.p.sceneParam (i % 8, ids::shelfFreq), 500.0f + (float) i * 5); if (i % 50 == 0) { auto c = h.p.curve (0, false); c.move (2, 120 + i / 50, 0.1); h.p.setCurve (0, false, c); } if (i % 90 == 0) set (*h.p.oversampling, (float) (i / 90 % 4));
        countAllocs = true; h.p.processBlock (b, h.midi); countAllocs = false; h.pos += 256;
    }
    CHECK (allocations == 0);
}
TEST ("Editor: menus open, typed entry, rename")
{
    Host h; h.p.layout.advanced = true; auto ed = std::unique_ptr<juce::AudioProcessorEditor> (h.p.createEditor()); auto& e = *dynamic_cast<ContourEditor*> (ed.get()); e.addToDesktop (0); e.setVisible (true); pump (150);
    const auto& desk = juce::Desktop::getInstance(); const auto opens = [&] (std::function<void()> f) { const int before = desk.getNumComponents(); f(); const bool ok = desk.getNumComponents() > before; if (ok) { auto* menu = desk.getComponent (desk.getNumComponents() - 1); static int n = 0; shots().createDirectory(); const auto img = menu->createComponentSnapshot (menu->getLocalBounds()); const auto out = shots().getChildFile ("menu-" + juce::String (n++) + ".png"); out.deleteFile(); juce::FileOutputStream o (out); juce::PNGImageFormat().writeImageToStream (img, o); } juce::PopupMenu::dismissAllActiveMenus(); pump (60); return ok; };
    if (desk.getDisplays().displays.isEmpty()) { INFO ("no display: menu windows not tested"); }
    else { CHECK (opens ([&] { e.bankButton->onClick(); })); CHECK (opens ([&] { e.gridButton->onClick(); })); CHECK (opens ([&] { e.division->onClick(); })); CHECK (opens ([&] { e.lookaheadButton->onClick(); })); CHECK (opens ([&] { e.oversamplingButton->onClick(); })); CHECK (opens ([&] { e.hpLabel->onClick(); })); CHECK (opens ([&] { e.lpLabel->onClick(); })); CHECK (opens ([&] { e.slots[2]->onContext(); })); }
    const auto type = [&] (ParamControl& c, const char* t) { c.openEditor(); auto* box = dynamic_cast<juce::TextEditor*> (e.canvas.getChildComponent (e.canvas.getNumChildComponents() - 1)); CHECK (box != nullptr); if (box) { box->setText (t); box->onReturnKey(); } pump (30); CHECK (! c.isEditing()); };
    type (*e.threshold, "-31.5 dB"); NEAR (h.p.sceneSettings (0).thresholdDb, -31.5, 0.05); type (*e.freq, "2.5k"); NEAR (h.p.sceneSettings (0).shelfHz, 2500, 1); type (*e.rangeValue, "mute"); CHECK (h.p.sceneSettings (0).gateMute); CHECK (e.rangeValue->valueText() == "Mute"); type (*e.transMs, "0"); CHECK (h.p.transMs->get() == 0); type (*e.masterSlider, "+3"); NEAR (h.p.master->get(), 3, 0.02); type (*e.threshold, "abc"); NEAR (h.p.sceneSettings (0).thresholdDb, -31.5, 0.05);
    e.scope.selectedNode = 3; e.scope.keyPressed (juce::KeyPress (juce::KeyPress::returnKey)); auto* box = dynamic_cast<juce::TextEditor*> (e.scope.getChildComponent (0)); CHECK (box != nullptr); if (box) { box->setText ("180, -30"); box->onReturnKey(); } pump (30);
    const auto n = h.p.curve (0, false).nodes[3]; NEAR (n.timeMs, 180, 0.01); NEAR (ampToDb (muteAmp (n.closure)), -30, 0.05); e.renameSlot (1); e.prompt->setText ("Ghosts"); e.prompt->onReturnKey(); pump (30); CHECK (h.p.bankCopy().slotNames[1] == "Ghosts"); h.p.undo(); CHECK (h.p.bankCopy().slotNames[1].isEmpty());
}

int main (int argc, char** argv) { juce::ScopedJuceInitialiser_GUI gui; return runAll (argc > 1 ? argv[1] : nullptr); }
