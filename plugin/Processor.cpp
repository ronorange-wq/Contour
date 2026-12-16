#include "Processor.h"
#include "Editor.h"
using namespace contour;

void contourTimedParameter (juce::AudioProcessor& p, juce::AudioProcessorParameter& param, int offset, float value);
void contourTimedParameter (juce::AudioProcessor& p, juce::AudioProcessorParameter& param, int offset, float value)
{
    static_cast<ContourProcessor&> (p).timedParameter (param, offset, value);
}

const std::vector<NoteValue>& noteValues()
{
    static const auto list = []
    {
        std::vector<NoteValue> v;
        for (int d = 64; d >= 1; d /= 2) v.push_back ({ "1/" + juce::String (d), 1, d });
        for (int d = 64; d >= 1; d /= 2) v.push_back ({ "1/" + juce::String (d) + " D", 3, d * 2 });
        for (int d = 64; d >= 1; d /= 2) v.push_back ({ "1/" + juce::String (d) + " T", 2, d * 3 });
        return v;
    }();
    return list;
}

namespace
{
constexpr int kStateVersion = 2, kBankVersion = 2;
const char* const sceneIds[] { "threshold", "range", "shelf_freq", "shelf_range", "shelf_on", "hp_freq", "hp_slope", "lp_freq", "lp_slope", "hysteresis", "lockout", "release" };
const char* const sceneNames[] { "Threshold", "Gate Range", "Shelf Freq", "Shelf Range", "Shelf On", "Key HP", "Key HP Slope", "Key LP", "Key LP Slope", "Hysteresis", "Lockout", "Detector Release" };

double parseNumber (juce::String t)
{
    t = t.trim().toLowerCase().replace (juce::String::fromUTF8 ("\xe2\x88\x92"), "-").replaceCharacter (',', '.');
    if (t.contains ("inf") || t.contains ("mute") || t.contains (juce::String::fromUTF8 ("\xe2\x88\x9e"))) return -1000.0;
    const double v = t.getDoubleValue();
    return t.contains ("k") ? v * 1000.0 : v;
}
juce::String minus (juce::String s) { return s.replaceCharacter ('-', (juce::juce_wchar) 0x2212); }

auto floatParam (const juce::String& id, const juce::String& name, juce::NormalisableRange<float> r, float def, const juce::String& unit, int decimals, float muteBelow = -1.0e9f)
{
    return std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name, r, def,
        juce::AudioParameterFloatAttributes().withLabel (unit)
            .withStringFromValueFunction ([=] (float v, int) -> juce::String
            {
                if (v < muteBelow) return "Mute";
                if (unit == "Hz") return v >= 1000 ? juce::String (v / 1000, v >= 9995 ? 1 : 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + " kHz" : juce::String (juce::roundToInt (v)) + " Hz";
                auto s = juce::String (v, decimals); if (s.contains (".")) s = s.trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
                return minus (s == "-0" ? "0" : s) + " " + unit;
            })
            .withValueFromStringFunction ([=] (const juce::String& t)
            {
                double v = parseNumber (t);
                if (unit == "dB" && r.end <= 0 && v > 0) v = -v; // "24" in a cut-only field means -24
                return (float) juce::jlimit ((double) r.start, (double) r.end, v);
            }));
}
juce::NormalisableRange<float> logRange (float lo, float hi)
{
    return { lo, hi, [] (float a, float b, float n) { return a * std::pow (b / a, n); }, [] (float a, float b, float v) { return std::log (v / a) / std::log (b / a); }, [] (float a, float b, float v) { return juce::jlimit (a, b, v); } };
}
juce::StringArray divisionNames()
{
    juce::StringArray s; for (auto& n : noteValues()) s.add (n.name);
    s.addArray ({ "1 bar", "2 bars", "4 bars", "8 bars" }); return s;
}

juce::ValueTree curveToTree (const Curve& c, const juce::Identifier& type)
{
    juce::ValueTree t (type); if (c.lead != 0.0f) t.setProperty ("lead", (double) c.lead, nullptr);
    for (int i = 0; i < c.count; ++i)
    {
        const auto& n = c.nodes[(size_t) i];
        t.appendChild ({ "NODE", { { "t", (double) n.timeMs }, { "c", (double) n.closure }, { "b", (double) n.bend } } }, nullptr);
    }
    return t;
}
bool number (const juce::ValueTree& t, const juce::Identifier& id, double& out)
{
    if (! t.hasProperty (id)) return false;
    const auto& v = t[id];
    if (v.isString()) // strict: the whole string must be one finite number
    {
        const auto text = v.toString(); auto ptr = text.getCharPointer();
        if (! text.containsOnly ("0123456789.-+eE") || ! text.containsAnyOf ("0123456789")) return false;
        out = juce::CharacterFunctions::readDoubleValue (ptr); return ptr.isEmpty() && std::isfinite (out);
    }
    out = (double) v; return std::isfinite (out);
}
bool treeToCurve (const juce::ValueTree& t, Curve& c)
{
    if (! t.isValid() || t.getNumChildren() > kMaxNodes) return false;
    c = {}; if (double lead = 0; t.hasProperty ("lead")) { if (! number (t, "lead", lead)) return false; c.lead = (float) lead; }
    for (const auto& n : t)
    {
        double a, b, d; if (! number (n, "t", a) || ! number (n, "c", b) || ! number (n, "b", d)) return false;
        c.nodes[(size_t) c.count++] = { (float) a, (float) b, (float) d };
    }
    return c.valid();
}
struct SceneLimits { double lo, hi; };
constexpr SceneLimits limits[] { { -90, 0 }, { -97, 0 }, { 20, 20000 }, { -48, 0 }, { 0, 1 }, { 20, 20000 }, { 0, 2 }, { 20, 20000 }, { 0, 2 }, { 0, 24 }, { 0, 100 }, { 1, 100 } };
}

ContourProcessor::ContourProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                                       .withInput ("Key", juce::AudioChannelSet::stereo(), false))
{
    using Choice = juce::AudioParameterChoice;
    const auto add = [this] (auto p) { auto* raw = p.get(); addParameter (p.release()); return raw; };
    juce::StringArray slots; for (int i = 1; i <= kNumSlots; ++i) slots.add (juce::String (i));
    slot         = add (std::make_unique<Choice> (juce::ParameterID { "slot", 1 }, "Slot", slots, 0));
    transMode    = add (std::make_unique<Choice> (juce::ParameterID { "transition_mode", 1 }, "Transition Mode", juce::StringArray { "ms", "Sync" }, 1));
    transMs      = add (std::make_unique<juce::AudioParameterInt> (juce::ParameterID { "transition_ms", 1 }, "Transition ms", 0, 10000, 100,
                        juce::AudioParameterIntAttributes().withLabel ("ms").withStringFromValueFunction ([] (int v, int) { return juce::String (v) + " ms"; })
                            .withValueFromStringFunction ([] (const juce::String& t) { return juce::jlimit (0, 10000, juce::roundToInt (parseNumber (t))); })));
    transDiv     = add (std::make_unique<Choice> (juce::ParameterID { "transition_sync", 1 }, "Transition Sync", divisionNames(), 3));
    juce::NormalisableRange<float> m (-61, 12, 0.01f, 2.48f);
    master       = add (floatParam ("master", "Master Volume", m, 0, "dB", 2, -60.5f));
    lookahead    = add (std::make_unique<Choice> (juce::ParameterID { "lookahead", 1 }, "Lookahead", juce::StringArray { "0 ms", "1 ms", "2 ms", "5 ms", "10 ms" }, 4));
    oversampling = add (std::make_unique<Choice> (juce::ParameterID { "oversampling", 1 }, "Oversampling", juce::StringArray { "Off", juce::String::fromUTF8 ("2\xc3\x97"), juce::String::fromUTF8 ("4\xc3\x97"), juce::String::fromUTF8 ("8\xc3\x97") }, 2));
    keySource    = add (std::make_unique<Choice> (juce::ParameterID { "key_source", 1 }, "Key Source", juce::StringArray { "Internal", "External" }, 0));
    bypass       = add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "bypass", 1 }, "Bypass", false));

    for (int s = 0; s < kNumSlots; ++s)
    {
        auto group = std::make_unique<juce::AudioProcessorParameterGroup> ("scene" + juce::String (s + 1), "Slot " + juce::String (s + 1), "|");
        for (int p = 0; p < ids::numSceneParams; ++p)
        {
            const auto id = "s" + juce::String (s + 1) + "_" + sceneIds[p];
            const auto name = "S" + juce::String (s + 1) + " " + sceneNames[p];
            std::unique_ptr<juce::RangedAudioParameter> param;
            switch ((ids::SceneParam) p)
            {
                case ids::threshold:  param = floatParam (id, name, { -90, 0, 0.1f }, -24, "dB", 1); break;
                case ids::range:      param = floatParam (id, name, { -97, 0, 0.1f }, -60, "dB", 1, -96.05f); break;
                case ids::shelfFreq:  param = floatParam (id, name, logRange (20, 20000), 4800, "Hz", 1); break;
                case ids::shelfRange: param = floatParam (id, name, { -48, 0, 0.1f }, -24, "dB", 1); break;
                case ids::shelfOn:    param = std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, true); break;
                case ids::hpFreq:     param = floatParam (id, name, logRange (20, 20000), 120, "Hz", 1); break;
                case ids::lpFreq:     param = floatParam (id, name, logRange (20, 20000), 3500, "Hz", 1); break;
                case ids::hpSlope:
                case ids::lpSlope:    param = std::make_unique<Choice> (juce::ParameterID { id, 1 }, name, juce::StringArray { "Off", "12 dB/oct", "24 dB/oct" }, 0); break;
                case ids::hysteresis: param = floatParam (id, name, { 0, 24, 0.1f }, 6, "dB", 1); break;
                case ids::lockout:    param = floatParam (id, name, { 0, 100, 0.1f }, 12, "ms", 1); break;
                case ids::release:    param = floatParam (id, name, { 1, 100, 0.1f }, 5, "ms", 1); break;
                case ids::numSceneParams: break;
            }
            scene[(size_t) s][(size_t) p] = param.get();
            group->addChild (std::move (param));
        }
        addParameterGroup (std::move (group));
        revisions[(size_t) s] = 1;
    }
    publish();
}

bool ContourProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    const auto in = l.getMainInputChannelSet();
    if (in != l.getMainOutputChannelSet() || (in != mono && in != stereo)) return false;
    if (l.inputBuses.size() > 1) { const auto& k = l.inputBuses.getReference (1); return k.isDisabled() || k == mono || k == stereo; }
    return true;
}

void ContourProcessor::prepareToPlay (double rate, int)
{
    fs = rate;
    engine.prepare (rate);
    for (int i = 0; i < kNumSlots; ++i) engine.setScene (i, sceneSettings (i));
    lastSlot = slot->getIndex(); engine.snapTo (lastSlot); snapDone = snapRequest.load();
    numEvents = 0; keySilence = 0;
    setLatencySamples (engine.latency());
}

void ContourProcessor::timedParameter (juce::AudioProcessorParameter& p, int offset, float value)
{
    if (&p == slot && numEvents < (int) events.size())
        events[(size_t) numEvents++] = { std::max (0, offset), juce::jlimit (0, kNumSlots - 1, juce::roundToInt (value * (kNumSlots - 1))) };
}

SceneSettings ContourProcessor::sceneSettings (int s) const
{
    const auto v = [&] (ids::SceneParam p) { auto& r = *scene[(size_t) s][(size_t) p]; return r.convertFrom0to1 (r.getValue()); };
    SceneSettings o;
    o.thresholdDb = v (ids::threshold); const float g = v (ids::range); o.gateMute = g < -96.05f; o.gateRangeDb = std::max (-96.0f, g);
    o.shelfHz = v (ids::shelfFreq); o.shelfRangeDb = v (ids::shelfRange); o.shelfOn = v (ids::shelfOn) > 0.5f;
    o.hpHz = v (ids::hpFreq); o.lpHz = v (ids::lpFreq); o.hpSlope = juce::roundToInt (v (ids::hpSlope)); o.lpSlope = juce::roundToInt (v (ids::lpSlope));
    o.hysteresisDb = v (ids::hysteresis); o.lockoutMs = v (ids::lockout); o.releaseMs = v (ids::release);
    return o;
}

std::array<Scalars, kNumSlots> ContourProcessor::sceneScalars() const
{
    std::array<Scalars, kNumSlots> a; for (int i = 0; i < kNumSlots; ++i) a[(size_t) i] = toScalars (sceneSettings (i), fs); return a;
}

void ContourProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    auto main = getBusBuffer (buffer, true, 0);
    if (main.getNumChannels() == 0) { numEvents = 0; return; }
    if (resetRequest.exchange (false)) engine.reset();

    if (auto* ph = getPlayHead())
        if (const auto p = ph->getPosition())
        {
            if (const auto t = p->getBpm(); t && std::isfinite (*t) && *t > 0) { bpm = *t; tempoValid = true; }
            if (const auto ts = p->getTimeSignature(); ts && ts->numerator > 0 && ts->denominator > 0) { meterNum = ts->numerator; meterDen = ts->denominator; }
        }

    GlobalSettings g;
    g.masterDb = master->get(); g.masterMute = g.masterDb < -60.5f;
    static constexpr int looks[] { 0, 1, 2, 5, 10 };
    g.lookaheadMs = looks[lookahead->getIndex()]; g.oversampling = oversampling->getIndex();
    g.externalKey = keySource->getIndex() == 1; g.bypass = bypass->get(); g.monitor = monitor();
    const int div = transDiv->getIndex(), notes = (int) noteValues().size();
    g.transition = { transMode->getIndex() == 1, transMs->get(), div < notes ? noteValues()[(size_t) div].quarters() : 0.0, div >= notes ? 1 << (div - notes) : 0 };
    g.bpm = bpm; g.meterNum = meterNum; g.meterDen = meterDen;
    for (int i = 0; i < kNumSlots; ++i) engine.setScene (i, sceneSettings (i));
    engine.setGlobals (g);

    const int wanted = slot->getIndex();
    if (const auto snap = snapRequest.load (std::memory_order_acquire); snap != snapDone)
    {
        snapDone = snap; engine.snapTo (wanted); numEvents = 0;
    }
    else
    {
        for (int i = 0; i < numEvents; ++i) events[(size_t) i].offset = std::min (events[(size_t) i].offset, std::max (0, n - 1));
        if (numEvents == 0 ? wanted != lastSlot : events[(size_t) numEvents - 1].slot != wanted)
            events[(size_t) std::min (numEvents++, (int) events.size() - 1)] = { numEvents > 1 ? events[(size_t) numEvents - 2].offset : 0, wanted };
        numEvents = std::min (numEvents, (int) events.size());
    }
    lastSlot = wanted;

    const float* keys[2] {}; int keyChannels = 0;
    if (getBusCount (true) > 1 && getBus (true, 1)->isEnabled())
    {
        auto kb = getBusBuffer (buffer, true, 1); keyChannels = std::min (2, kb.getNumChannels());
        float peak = 0;
        for (int c = 0; c < keyChannels; ++c) { keys[c] = kb.getReadPointer (c); peak = std::max (peak, kb.getMagnitude (c, 0, n)); }
        keySilence = peak > 1.0e-5f ? 0 : std::min (keySilence + n, 1 << 28);
    }
    keyPresent = keyChannels > 0; keySilent = keySilence > (int) fs.load();

    engine.process (main.getArrayOfWritePointers(), std::min (2, main.getNumChannels()), keyChannels ? keys : nullptr, keyChannels, n, events.data(), numEvents);
    numEvents = 0;
    lastBlock = juce::Time::getMillisecondCounter();
}

juce::AudioProcessorEditor* ContourProcessor::createEditor() { return new ContourEditor (*this); }

//============================================================================== bank model
void ContourProcessor::publish()
{
    CurveSnapshot s; s.curves = bank.curves; s.revision = revisions; engine.publishCurves (s); // bankLock serialises writers
}
BankState ContourProcessor::bankCopy() const { const juce::ScopedLock l (bankLock); return bank; }
Curve ContourProcessor::curve (int s, bool shelf) const { const juce::ScopedLock l (bankLock); return shelf ? bank.curves[(size_t) s].shelf : bank.curves[(size_t) s].gate; }
void ContourProcessor::setCurve (int s, bool shelf, const Curve& c)
{
    if (! c.valid()) return;
    const juce::ScopedLock l (bankLock);
    auto& dst = shelf ? bank.curves[(size_t) s].shelf : bank.curves[(size_t) s].gate;
    if (dst == c) return;
    dst = c; ++revisions[(size_t) s]; bank.dirty = true; publish();
}
void ContourProcessor::setSlotName (int s, const juce::String& n) { const juce::ScopedLock l (bankLock); bank.slotNames[(size_t) s] = n.trim().substring (0, 40); bank.dirty = true; }

void ContourProcessor::setParam (juce::AudioProcessorParameter& p, float v)
{
    if (p.getValue() == v) return;
    p.beginChangeGesture(); p.setValueNotifyingHost (v); p.endChangeGesture();
}
void ContourProcessor::recall (int i) { setParam (*slot, slot->convertTo0to1 ((float) juce::jlimit (0, kNumSlots - 1, i))); }

//============================================================================== undo
bool ContourProcessor::isUndoable (const juce::AudioProcessorParameter* p) const { return p != slot && p != bypass && p != keySource; }
ContourProcessor::Snapshot ContourProcessor::snapshot() const
{
    Snapshot s; s.bank = bankCopy(); for (auto* p : getParameters()) s.params.push_back (p->getValue()); return s;
}
void ContourProcessor::beginEdit() { if (editDepth++ == 0) editStart = snapshot(); }
void ContourProcessor::endEdit()
{
    if (editDepth == 0 || --editDepth > 0) return;
    Change c { std::move (editStart), snapshot() };
    bool changed = c.before.bank.slotNames != c.after.bank.slotNames || c.before.bank.name != c.after.bank.name, sceneChanged = changed;
    for (size_t i = 0; i < kNumSlots; ++i) sceneChanged |= c.before.bank.curves[i].gate != c.after.bank.curves[i].gate || c.before.bank.curves[i].shelf != c.after.bank.curves[i].shelf;
    const auto& params = getParameters(); const int firstScene = scene[0][0]->getParameterIndex();
    for (int i = 0; i < params.size(); ++i)
        if (isUndoable (params[i]) && c.before.params[(size_t) i] != c.after.params[(size_t) i]) { changed = true; sceneChanged |= i >= firstScene; }
    changed |= sceneChanged;
    if (! changed) return;
    if (sceneChanged && ! c.after.bank.dirty && c.before.bank.name == c.after.bank.name) { const juce::ScopedLock l (bankLock); bank.dirty = c.after.bank.dirty = true; }
    history.resize ((size_t) undoPos); history.push_back (std::move (c));
    if (history.size() > 100) history.erase (history.begin());
    undoPos = (int) history.size();
}
void ContourProcessor::restore (const Snapshot& from, const Snapshot& to)
{
    {
        const juce::ScopedLock l (bankLock);
        for (size_t i = 0; i < kNumSlots; ++i)
            if (bank.curves[i].gate != to.bank.curves[i].gate || bank.curves[i].shelf != to.bank.curves[i].shelf) ++revisions[i];
        bank = to.bank; publish();
    }
    const auto& params = getParameters();
    for (int i = 0; i < params.size(); ++i)
        if (isUndoable (params[i]) && from.params[(size_t) i] != to.params[(size_t) i]) setParam (*params[i], to.params[(size_t) i]);
}
void ContourProcessor::undo() { if (canUndo() && editDepth == 0) { --undoPos; restore (history[(size_t) undoPos].after, history[(size_t) undoPos].before); } }
void ContourProcessor::redo() { if (canRedo() && editDepth == 0) { restore (history[(size_t) undoPos].before, history[(size_t) undoPos].after); ++undoPos; } }

//============================================================================== serialisation
juce::ValueTree ContourProcessor::slotToTree (int i) const
{
    juce::ValueTree t ("SLOT"); t.setProperty ("name", bank.slotNames[(size_t) i], nullptr);
    for (int p = 0; p < ids::numSceneParams; ++p) { auto& r = *scene[(size_t) i][(size_t) p]; t.setProperty (sceneIds[p], (double) r.convertFrom0to1 (r.getValue()), nullptr); }
    t.appendChild (curveToTree (bank.curves[(size_t) i].gate, "GATE"), nullptr);
    t.appendChild (curveToTree (bank.curves[(size_t) i].shelf, "SHELF"), nullptr);
    return t;
}
juce::ValueTree ContourProcessor::bankToTree() const
{
    const juce::ScopedLock l (bankLock);
    juce::ValueTree t ("CONTOUR_BANK"); t.setProperty ("version", kBankVersion, nullptr); t.setProperty ("name", bank.name, nullptr);
    for (int i = 0; i < kNumSlots; ++i) t.appendChild (slotToTree (i), nullptr);
    return t;
}
static juce::Result validateSlot (const juce::ValueTree& s)
{
    Curve c; double v;
    if (! s.hasType ("SLOT") || ! treeToCurve (s.getChildWithName ("GATE"), c) || ! treeToCurve (s.getChildWithName ("SHELF"), c)) return juce::Result::fail ("Invalid curve data");
    for (int p = 0; p < ids::numSceneParams; ++p)
        if (! number (s, sceneIds[p], v) || v < limits[p].lo - 0.001 || v > limits[p].hi + 0.001) return juce::Result::fail ("Invalid value: " + juce::String (sceneIds[p]));
    return juce::Result::ok();
}
juce::Result ContourProcessor::validateBank (const juce::ValueTree& t)
{
    if (! t.hasType ("CONTOUR_BANK")) return juce::Result::fail ("Not a Contour bank");
    double v; if (! number (t, "version", v) || v < 1) return juce::Result::fail ("Missing bank version");
    if (v > kBankVersion) return juce::Result::fail ("Bank was made by a newer version");
    if (t.getNumChildren() != kNumSlots) return juce::Result::fail ("Bank must hold 8 slots");
    for (const auto& s : t) if (auto r = validateSlot (s); r.failed()) return r;
    return juce::Result::ok();
}
juce::Result ContourProcessor::applyBank (const juce::ValueTree& t)
{
    if (auto r = validateBank (t); r.failed()) return r;
    {
        const juce::ScopedLock l (bankLock);
        for (int i = 0; i < kNumSlots; ++i)
        {
            const auto s = t.getChild (i); auto& c = bank.curves[(size_t) i];
            treeToCurve (s.getChildWithName ("GATE"), c.gate); treeToCurve (s.getChildWithName ("SHELF"), c.shelf);
            bank.slotNames[(size_t) i] = s["name"].toString().substring (0, 40); ++revisions[(size_t) i];
        }
        bank.name = t["name"].toString().substring (0, 60); if (bank.name.isEmpty()) bank.name = "Untitled";
        bank.dirty = false; publish();
    }
    for (int i = 0; i < kNumSlots; ++i) for (int p = 0; p < ids::numSceneParams; ++p) { auto& r = *scene[(size_t) i][(size_t) p]; setParam (r, r.convertTo0to1 ((float) (double) t.getChild (i)[sceneIds[p]])); }
    return juce::Result::ok();
}

void ContourProcessor::copySlot (int i) { const juce::ScopedLock l (bankLock); clipboard = slotToTree (i); }
bool ContourProcessor::pasteSlot (int i)
{
    if (! clipboard.isValid()) return false;
    beginEdit();
    Curve g, s; treeToCurve (clipboard.getChildWithName ("GATE"), g); treeToCurve (clipboard.getChildWithName ("SHELF"), s);
    setCurve (i, false, g); setCurve (i, true, s); setSlotName (i, clipboard["name"].toString());
    for (int p = 0; p < ids::numSceneParams; ++p) { auto& r = *scene[(size_t) i][(size_t) p]; setParam (r, r.convertTo0to1 ((float) (double) clipboard[sceneIds[p]])); }
    endEdit(); return true;
}
void ContourProcessor::resetSlot (int i)
{
    beginEdit(); setCurve (i, false, {}); setCurve (i, true, {}); setSlotName (i, {});
    for (auto* p : scene[(size_t) i]) setParam (*p, p->getDefaultValue());
    endEdit();
}
void ContourProcessor::loadStudioSnare (int i) { beginEdit(); const auto d = studioSnare(); setCurve (i, false, d.gate); setCurve (i, true, d.shelf); endEdit(); }
void ContourProcessor::newBank()
{
    beginEdit(); for (int i = 0; i < kNumSlots; ++i) resetSlot (i);
    { const juce::ScopedLock l (bankLock); bank.name = "Untitled"; bank.dirty = false; }
    endEdit();
}
juce::File ContourProcessor::bankFolder()
{
    auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    base = base.getChildFile ("Application Support");
   #endif
    return base.getChildFile ("Contour Audio/Contour Drum Gate/Banks");
}
juce::Result ContourProcessor::saveBank (const juce::File& f)
{
    const auto name = f.getFileNameWithoutExtension();
    auto t = bankToTree(); t.setProperty ("name", name, nullptr);
    if (auto r = f.getParentDirectory().createDirectory(); r.failed()) return r;
    juce::TemporaryFile temp (f);
    if (! temp.getFile().replaceWithText (t.toXmlString()) || ! temp.overwriteTargetFileWithTemporary()) return juce::Result::fail ("Could not write " + f.getFileName());
    const juce::ScopedLock l (bankLock); bank.name = name; bank.dirty = false;
    return juce::Result::ok();
}
juce::Result ContourProcessor::loadBank (const juce::File& f)
{
    if (! f.existsAsFile() || f.getSize() > 4 * 1024 * 1024) return juce::Result::fail ("Cannot read " + f.getFileName());
    const auto t = juce::ValueTree::fromXml (f.loadFileAsString());
    if (auto r = validateBank (t); r.failed()) return r;
    beginEdit(); const auto r = applyBank (t); endEdit(); return r;
}

void ContourProcessor::getStateInformation (juce::MemoryBlock& out)
{
    juce::ValueTree t ("CONTOUR_STATE"); t.setProperty ("version", kStateVersion, nullptr);
    t.setProperty ("bank_dirty", bankCopy().dirty, nullptr);
    juce::ValueTree g ("GLOBALS");
    for (auto* p : std::initializer_list<juce::RangedAudioParameter*> { slot, transMode, transMs, transDiv, master, lookahead, oversampling, keySource, bypass })
        g.setProperty (p->getParameterID(), (double) p->convertFrom0to1 (p->getValue()), nullptr);
    t.appendChild (g, nullptr); t.appendChild (bankToTree(), nullptr);
    t.appendChild ({ "LAYOUT", { { "advanced", layout.advanced }, { "tab", layout.tab }, { "width", layout.width }, { "grid", layout.grid }, { "snap", layout.snap }, { "zoom", layout.zoomMs }, { "scroll", layout.scrollMs }, { "wave", (double) layout.waveDb } } }, nullptr);
    if (auto xml = t.createXml()) copyXmlToBinary (*xml, out);
}
void ContourProcessor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size); if (xml == nullptr) return;
    const auto t = juce::ValueTree::fromXml (*xml); double v;
    if (! t.hasType ("CONTOUR_STATE") || ! number (t, "version", v) || v < 1 || v > kStateVersion) return;
    const auto g = t.getChildWithName ("GLOBALS"), b = t.getChildWithName ("CONTOUR_BANK");
    if (! g.isValid() || validateBank (b).failed()) return;
    const std::initializer_list<juce::RangedAudioParameter*> globals { slot, transMode, transMs, transDiv, master, lookahead, oversampling, keySource, bypass };
    for (auto* p : globals) { const auto r = p->getNormalisableRange(); if (! number (g, p->getParameterID(), v) || v < r.start - 0.001 || v > r.end + 0.001) return; }

    // Everything checked; commit.
    for (auto* p : globals) p->setValueNotifyingHost (p->convertTo0to1 ((float) (double) g[p->getParameterID()]));
    applyBank (b);
    { const juce::ScopedLock l (bankLock); bank.dirty = (bool) t["bank_dirty"]; }
    if (const auto l = t.getChildWithName ("LAYOUT"); l.isValid())
    {
        const auto num = [&] (const char* id, double lo, double hi, double def) { double x; return number (l, id, x) ? juce::jlimit (lo, hi, x) : def; };
        layout.advanced = num ("advanced", 0, 1, 0) > 0.5; layout.tab = (int) num ("tab", 0, 1, 0); layout.width = (int) num ("width", 768, 3072, 1152);
        layout.grid = (int) num ("grid", 0, (double) noteValues().size(), 3); layout.snap = num ("snap", 0, 1, 0) > 0.5; layout.zoomMs = num ("zoom", 10, 2000, 500); layout.scrollMs = num ("scroll", 0, 2000 - layout.zoomMs, 0); layout.waveDb = (float) num ("wave", 0, 36, 0);
    }
    history.clear(); undoPos = 0; monitorMode = 0;
    snapRequest.fetch_add (1, std::memory_order_release);
    if (auto* e = dynamic_cast<ContourEditor*> (getActiveEditor()))
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<ContourEditor> (e)] { if (safe != nullptr) safe->layoutFromState(); });
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ContourProcessor(); }
