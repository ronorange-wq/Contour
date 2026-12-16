#pragma once
#include "Detector.h"
#include "Morph.h"
#include "Queues.h"
#include "ShelfStage.h"

namespace contour
{
enum class Monitor { off = 0, shelf = 1, key = 2, delta = 3 };

struct CurveSnapshot
{
    BankCurves curves {};
    std::array<uint32_t, kNumSlots> revision {};
};

struct GlobalSettings
{
    float masterDb = 0; bool masterMute = false;
    int lookaheadMs = 2, oversampling = 2; // 0..3 => Off, 2x, 4x, 8x
    bool externalKey = false, bypass = false;
    Monitor monitor = Monitor::off;
    Transition transition;
    double bpm = 120; int meterNum = 4, meterDen = 4;
};

struct SlotEvent { int offset = 0, slot = 0; };

struct Telemetry
{
    Weights weights { 1, 0, 0, 0, 0, 0, 0, 0 };
    float gateAmp = 0, shelfDb = 0, progress = 1, hitMs = -1;
    int target = 0, morphing = 0;
    uint32_t hitCount = 0, latency = 0;
};

struct ScopeChunk
{
    static constexpr int size = 64;
    int64_t position = 0;
    std::array<float, size> raw {}, pre {}, post {}, key {};
    std::array<int16_t, 4> hits {}; int numHits = 0; // offsets of accepted hits (raw position)
};

class Engine
{
public:
    void prepare (double sampleRate);
    void reset();
    int latency() const { return maxLook + ShelfStage::kLatency; }
    int controlDelay() const { return maxLook + ShelfStage::kControlDelay; }

    // Any non-audio thread; callers serialise writers.
    void publishCurves (const CurveSnapshot& s) { mailbox.write (s); }

    // Audio thread.
    void setGlobals (const GlobalSettings& g);
    void setScene (int slot, const SceneSettings& s);
    void snapTo (int slot); // no morph and no smoothing: session load
    // main is processed in place. key may be null. events are ordered by offset.
    void process (float* const* main, int channels, const float* const* key, int keyChannels, int numSamples,
                  const SlotEvent* events = nullptr, int numEvents = 0);

    SeqLock<Telemetry> telemetry;
    SpscQueue<ScopeChunk, 1024> scope;
    std::atomic<bool> analysisEnabled { false };

    // Test hooks, fixed capacity, off in the plug-in.
    std::array<int64_t, 1024> hitLog {}; int numLoggedHits = 0;
    int target() const { return clock.target; }
    double lastGateAmp() const { return c0.gateAmp; }
    double lastShelfDb() const { return c0.shelfDb; }

private:
    struct Slot
    {
        Scalars cur {}, goal {}, step {}; int left = 0;
        Scene now, old; int fadeLeft = 0; uint32_t revision = 0; bool everSet = false;
        int64_t lastUsed = -1;
    };
    struct Ramp
    {
        float value = 0, goal = 0, step = 0; int left = 0;
        void jump (float v) { value = goal = v; left = 0; }
        void set (float g, int n) { if (g == goal) return; goal = g; left = std::max (1, n); step = (goal - value) / (float) left; }
        float next() { if (left > 0) { value += step; if (--left == 0) value = goal; } return value; }
    };

    void pullCurves();
    Control controlAt (int64_t tau);

    double fs = 48000; int maxLook = 480, look = 96;
    size_t mask = 0;
    int64_t pos = 0;
    GlobalSettings globals;
    MorphClock clock;
    Detector detector;
    std::array<Slot, kNumSlots> slots;
    TripleBuffer<CurveSnapshot> mailbox; const CurveSnapshot* pending = nullptr;
    std::vector<float> mainRing[2], keyRing[2];
    std::vector<uint8_t> hitRing;
    std::vector<Weights> weightRing;
    int smoothLen = 480, fadeLen = 240;

    Scalars inputMix {}; Weights inputW {}; bool inputPrimed = false;
    std::array<ShelfStage, 4> stages; int mode = 2, nextMode = -1, switchPos = 0, warmLen = 0, xfadeLen = 0;
    Control c0, c1;
    int64_t hitAt = 0; bool opened = false;
    int64_t rampStart = 0; int rampLen = 0; double rampAmp = 0, rampDb = 0;
    std::array<Ramp, 4> monitorMix; Ramp master, bypass; bool globalsPrimed = false;
    Telemetry tele; ScopeChunk chunk; int chunkFill = 0;
};
} // namespace contour
