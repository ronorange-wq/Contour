// Loads the BUILT .vst3 through the raw VST3 API and checks it the way a host drives it: buses, latency,
// automation points with offsets inside a block, offline mode, state. Not a substitute for a Live session.
#include <pluginterfaces/base/ibstream.h>
#include <pluginterfaces/base/ipluginbase.h>
#include <pluginterfaces/vst/ivstaudioprocessor.h>
#include <pluginterfaces/vst/ivstcomponent.h>
#include <pluginterfaces/vst/ivstparameterchanges.h>
#include <pluginterfaces/vst/ivstprocesscontext.h>
#include <pluginterfaces/vst/vstspeaker.h>
#include "TestFramework.h"
#include <cstring>
#include <dlfcn.h>
#include <map>
#if __APPLE__
 #include <CoreFoundation/CoreFoundation.h>
#endif
using namespace Steinberg; using namespace Steinberg::Vst;
// The SDK only declares these IIDs in headers; the definitions normally live in its base library.
static const TUID iidComponent = INLINE_UID (0xE831FF31, 0xF2D54301, 0x928EBBEE, 0x25697802), iidProcessor = INLINE_UID (0x42043F99, 0xB7DA453C, 0xA569E79D, 0x9AAEC33D);

struct Queue final : IParamValueQueue
{
    ParamID id = 0; std::vector<std::pair<int32, double>> points;
    tresult PLUGIN_API queryInterface (const TUID, void** o) override { *o = nullptr; return kNoInterface; } uint32 PLUGIN_API addRef() override { return 1; } uint32 PLUGIN_API release() override { return 1; }
    ParamID PLUGIN_API getParameterId() override { return id; } int32 PLUGIN_API getPointCount() override { return (int32) points.size(); }
    tresult PLUGIN_API getPoint (int32 i, int32& o, ParamValue& v) override { if (i < 0 || i >= getPointCount()) return kResultFalse; o = points[(size_t) i].first; v = points[(size_t) i].second; return kResultTrue; }
    tresult PLUGIN_API addPoint (int32, ParamValue, int32&) override { return kResultFalse; }
};
struct Changes final : IParameterChanges
{
    std::vector<Queue> q; void add (ParamID id, int32 offset, double v) { for (auto& x : q) if (x.id == id) { x.points.push_back ({ offset, v }); return; } Queue n; n.id = id; n.points.push_back ({ offset, v }); q.push_back (n); }
    tresult PLUGIN_API queryInterface (const TUID, void** o) override { *o = nullptr; return kNoInterface; } uint32 PLUGIN_API addRef() override { return 1; } uint32 PLUGIN_API release() override { return 1; }
    int32 PLUGIN_API getParameterCount() override { return (int32) q.size(); } IParamValueQueue* PLUGIN_API getParameterData (int32 i) override { return &q[(size_t) i]; } IParamValueQueue* PLUGIN_API addParameterData (const ParamID&, int32&) override { return nullptr; }
};
struct Stream final : IBStream
{
    std::vector<char> d; int64 p = 0; tresult PLUGIN_API queryInterface (const TUID, void** o) override { *o = nullptr; return kNoInterface; } uint32 PLUGIN_API addRef() override { return 1; } uint32 PLUGIN_API release() override { return 1; }
    tresult PLUGIN_API read (void* b, int32 n, int32* r) override { n = (int32) std::min<int64> (n, (int64) d.size() - p); std::memcpy (b, d.data() + p, (size_t) n); p += n; if (r) *r = n; return kResultOk; }
    tresult PLUGIN_API write (void* b, int32 n, int32* w) override { if ((int64) d.size() < p + n) d.resize ((size_t) (p + n)); std::memcpy (d.data() + p, b, (size_t) n); p += n; if (w) *w = n; return kResultOk; }
    tresult PLUGIN_API seek (int64 o, int32 m, int64* r) override { p = m == kIBSeekSet ? o : m == kIBSeekCur ? p + o : (int64) d.size() + o; if (r) *r = p; return kResultOk; } tresult PLUGIN_API tell (int64* r) override { *r = p; return kResultOk; }
};
static ParamID paramID (const char* s) { uint32 h = 0; for (; *s; ++s) h = 31 * h + (uint32) *s; return h & 0x7fffffff; } // JUCE's stable ID rule
static IPluginFactory* factory = nullptr;

struct Plugin
{
    IComponent* c = nullptr; IAudioProcessor* a = nullptr; int block;
    explicit Plugin (int blockSize = 512, int32 mode = kRealtime, double fs = 48000) : block (blockSize)
    {
        for (int32 i = 0; i < factory->countClasses(); ++i) { PClassInfo ci; factory->getClassInfo (i, &ci); if (std::strcmp (ci.category, kVstAudioEffectClass) == 0) factory->createInstance (ci.cid, iidComponent, (void**) &c); }
        CHECK (c != nullptr); CHECK (c->initialize (nullptr) == kResultOk); CHECK (c->queryInterface (iidProcessor, (void**) &a) == kResultOk);
        SpeakerArrangement in[] { SpeakerArr::kStereo, SpeakerArr::kStereo }, out[] { SpeakerArr::kStereo }; CHECK (c->getBusCount (kAudio, kInput) == 2); CHECK (a->setBusArrangements (in, 2, out, 1) == kResultTrue);
        c->activateBus (kAudio, kInput, 0, true); c->activateBus (kAudio, kOutput, 0, true); ProcessSetup s { mode, kSample32, blockSize, fs }; CHECK (a->setupProcessing (s) == kResultOk); CHECK (c->setActive (true) == kResultOk); a->setProcessing (true);
    }
    ~Plugin() { a->setProcessing (false); c->setActive (false); a->release(); c->terminate(); c->release(); }
    void process (std::vector<float>& out, float level, Changes* ch = nullptr)
    {
        std::vector<float> l ((size_t) block, level), r = l, k ((size_t) block, 0.0f); float* in0[] { l.data(), r.data() }; float* in1[] { k.data(), k.data() }; AudioBusBuffers in[2], o[1]; in[0].numChannels = 2; in[0].channelBuffers32 = in0; in[1].numChannels = 2; in[1].channelBuffers32 = in1; o[0].numChannels = 2; std::vector<float> ol ((size_t) block), orr ((size_t) block); float* op[] { ol.data(), orr.data() }; o[0].channelBuffers32 = op;
        ProcessContext pc {}; pc.state = ProcessContext::kTempoValid | ProcessContext::kTimeSigValid; pc.tempo = 120; pc.timeSigNumerator = pc.timeSigDenominator = 4; pc.sampleRate = 48000;
        ProcessData d; d.numSamples = block; d.numInputs = 2; d.numOutputs = 1; d.inputs = in; d.outputs = o; d.inputParameterChanges = ch; d.processContext = &pc; d.symbolicSampleSize = kSample32; CHECK (a->process (d) == kResultOk); out.insert (out.end(), ol.begin(), ol.end());
    }
};
// Gives every slot a gate curve that is always closed, by editing a saved state like a session file.
static void closeGates (Plugin& p)
{
    Stream st; CHECK (p.c->getState (&st) == kResultOk); uint32 len = 0; std::memcpy (&len, st.d.data() + 4, 4); std::string xml (st.d.data() + 8, len); const std::string from = "<GATE/>", to = "<GATE><NODE t=\"0.0\" c=\"1.0\" b=\"0.0\"/></GATE>"; int n = 0;
    for (size_t at = 0; (at = xml.find (from, at)) != std::string::npos; at += to.size()) { xml.replace (at, from.size(), to); ++n; } CHECK (n == 8);
    Stream out; out.d.assign (st.d.begin(), st.d.begin() + 4); const uint32 l = (uint32) xml.size(); out.d.insert (out.d.end(), (const char*) &l, (const char*) &l + 4); out.d.insert (out.d.end(), xml.begin(), xml.end()); out.d.insert (out.d.end(), st.d.begin() + 8 + (long) len, st.d.end()); CHECK (p.c->setState (&out) == kResultOk);
}
static double gain (float v) { return 20 * std::log10 (std::abs (v) / 0.01 + 1e-20); }
static double rangeNorm (double db) { return (db + 97) / 97; }
// 0.01 stays below the threshold, so the closed gate shows each slot's Range.
static std::vector<float> render (int block, int32 mode, int offset, bool sync, size_t& eventAt)
{
    Plugin p (block, mode); closeGates (p); std::vector<float> out; Changes setup; setup.add (paramID ("s2_range"), 0, rangeNorm (-30)); setup.add (paramID ("transition_mode"), 0, sync ? 1 : 0); setup.add (paramID ("transition_ms"), 0, 0); setup.add (paramID ("transition_sync"), 0, 21.0 / 24); p.process (out, 0.01f, &setup);
    while (out.size() < 20000) p.process (out, 0.01f); eventAt = out.size() + (size_t) offset + p.a->getLatencySamples(); Changes ev; ev.add (paramID ("slot"), offset, 1.0 / 7); p.process (out, 0.01f, &ev); while (out.size() < eventAt + 97000) p.process (out, 0.01f); return out;
}
TEST ("Built VST3: buses, stereo key, latency 568 samples at 48 kHz, 96 kHz reprepare")
{
    { Plugin p; CHECK (p.a->getLatencySamples() == 568); } { Plugin p (128, kRealtime, 96000); CHECK (p.a->getLatencySamples() == 1048); }
}
TEST ("Built VST3: a new instance is flat and passes audio at unity") { Plugin p; std::vector<float> o; while (o.size() < 4000) p.process (o, 0.01f); NEAR (gain (o[3000]), 0, 0.001); }
TEST ("Built VST3: 0 ms slot automation lands on its exact sample inside the block")
{
    for (int offset : { 0, 1, 137, 511 }) { size_t at; const auto o = render (512, kRealtime, offset, false, at); NEAR (gain (o[at - 45]), -60, 0.02); NEAR (gain (o[at + 45]), -30, 0.02); size_t cross = 0; for (size_t i = at - 60; i < at + 60 && ! cross; ++i) if (std::abs (o[i]) > 0.5f * 0.01f * 0.0316f) cross = i; NEAR ((double) cross, (double) at, 1); }
}
TEST ("Built VST3: one-bar Sync automation morphs through the eased curve; offline render equals real time")
{
    size_t at, at2; const auto o = render (512, kRealtime, 137, true, at); const double want[] { -60, -55.3125, -45, -34.6875, -30 }; for (size_t q = 0; q < 5; ++q) NEAR (gain (o[at + q * 24000]), want[q], 0.02);
    const auto off = render (512, kOffline, 137, true, at2); CHECK (at == at2); CHECK (off == o);
}
TEST ("Built VST3: two slot points in one block are both honoured")
{
    Plugin p; closeGates (p); std::vector<float> out; Changes s; s.add (paramID ("s2_range"), 0, rangeNorm (-30)); s.add (paramID ("s3_range"), 0, rangeNorm (-12)); s.add (paramID ("transition_mode"), 0, 0); s.add (paramID ("transition_ms"), 0, 0); p.process (out, 0.01f, &s); while (out.size() < 20000) p.process (out, 0.01f);
    const size_t at = out.size() + 568; Changes ev; ev.add (paramID ("slot"), 100, 1.0 / 7); ev.add (paramID ("slot"), 300, 2.0 / 7); p.process (out, 0.01f, &ev); for (int i = 0; i < 6; ++i) p.process (out, 0.01f); NEAR (gain (out[at + 40]), -60, 0.02); NEAR (gain (out[at + 200]), -30, 0.02); NEAR (gain (out[at + 400]), -12, 0.02);
}
TEST ("Built VST3: state saves and restores in a new instance without a morph")
{
    Stream st; { Plugin p; closeGates (p); std::vector<float> o; Changes s; s.add (paramID ("s6_range"), 0, rangeNorm (-20)); s.add (paramID ("slot"), 0, 5.0 / 7); s.add (paramID ("transition_mode"), 0, 0); s.add (paramID ("transition_ms"), 0, 0); p.process (o, 0, &s); CHECK (p.c->getState (&st) == kResultOk); CHECK (st.d.size() > 1000); }
    Plugin q; st.p = 0; CHECK (q.c->setState (&st) == kResultOk); std::vector<float> o; for (int i = 0; i < 6; ++i) q.process (o, 0.01f); NEAR (gain (o[900]), -20, 0.02); NEAR (gain (o[3000]), -20, 0.02);
}
int main (int argc, char** argv)
{
    if (argc < 2) return 2; void* lib = dlopen (argv[1], RTLD_NOW); if (! lib) { std::printf ("%s\n", dlerror()); return 2; }
   #if __APPLE__
    const std::string bin (argv[1]); const auto bundlePath = bin.substr (0, bin.find ("/Contents/")); auto url = CFURLCreateFromFileSystemRepresentation (nullptr, (const UInt8*) bundlePath.c_str(), (CFIndex) bundlePath.size(), true); auto ref = CFBundleCreate (nullptr, url);
    if (auto entry = (bool (*) (CFBundleRef)) dlsym (lib, "bundleEntry")) CHECK (entry (ref));
   #else
    if (auto entry = (bool (*) (void*)) dlsym (lib, "ModuleEntry")) CHECK (entry (lib));
   #endif
    auto get = (IPluginFactory* (*)()) dlsym (lib, "GetPluginFactory"); if (! get) return 2; factory = get(); const int r = runAll(); std::fflush (stdout); std::_Exit (r);
}
