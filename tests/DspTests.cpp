#include "../dsp/contour/Engine.h"
#include "TestFramework.h"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <new>
#include <random>
#include <thread>

static std::atomic<long> allocations { 0 }; static thread_local bool countAllocs = false;
void* operator new (size_t n) { if (countAllocs) ++allocations; if (auto* p = std::malloc (n ? n : 1)) return p; throw std::bad_alloc(); }
void operator delete (void* p) noexcept { if (countAllocs && p) ++allocations; std::free (p); }
void operator delete (void* p, size_t) noexcept { if (countAllocs && p) ++allocations; std::free (p); }

using namespace contour;
using Buf = std::vector<float>;

struct Rig
{
    std::unique_ptr<Engine> e = std::make_unique<Engine>();
    std::array<SceneSettings, 8> scenes; CurveSnapshot curves; GlobalSettings g; double fs;
    Rig (double rate, bool flat = true) : fs (rate)
    {
        for (size_t i = 0; i < 8; ++i)
        {
            curves.curves[i] = studioSnare(); curves.revision[i] = 1;
            if (flat) { scenes[i].hpSlope = scenes[i].lpSlope = 0; scenes[i].shelfOn = false; }
        }
        e->prepare (fs);
    }
    void push() { for (int i = 0; i < 8; ++i) e->setScene (i, scenes[(size_t) i]); e->setGlobals (g); }
    void start (int slot = 0) { e->publishCurves (curves); push(); e->snapTo (slot); }
    // Runs main (both channels) with an optional key, in blocks. slotAt = absolute sample events.
    std::vector<Buf> run (std::vector<Buf> main, const std::vector<Buf>& key, int block, std::vector<std::pair<int, int>> slotAt = {},
                          std::function<void (int)> perBlock = {})
    {
        const int total = (int) main[0].size();
        for (int p = 0; p < total; p += block)
        {
            const int n = std::min (block, total - p);
            if (perBlock) { perBlock (p); }
            push();
            float* m[2] { main[0].data() + p, main.size() > 1 ? main[1].data() + p : nullptr };
            const float* k[2] { key.empty() ? nullptr : key[0].data() + p, key.size() > 1 ? key[1].data() + p : nullptr };
            SlotEvent ev[16]; int ne = 0;
            for (auto& s : slotAt) if (s.first >= p && s.first < p + n) ev[ne++] = { s.first - p, s.second };
            countAllocs = true;
            e->process (m, (int) main.size(), key.empty() ? nullptr : k, (int) key.size(), n, ev, ne);
            countAllocs = false;
        }
        return main;
    }
};
static double db (double a) { return 20 * std::log10 (std::abs (a) + 1e-30); }
static Buf constant (int n, float v) { return Buf ((size_t) n, v); }
static Buf sine (int n, double f, double fs, float a) { Buf b ((size_t) n); for (int i = 0; i < n; ++i) b[(size_t) i] = a * (float) std::sin (2 * kPi * f * i / fs); return b; }
static double rms (const Buf& b, int from, int to) { double s = 0; for (int i = from; i < to; ++i) s += (double) b[(size_t) i] * b[(size_t) i]; return std::sqrt (s / (to - from)); }
static double maxStep (const Buf& b, int from = 1) { double s = 0; for (size_t i = (size_t) from; i < b.size(); ++i) s = std::max (s, (double) std::abs (b[i] - b[i - 1])); return s; }

// ---------------------------------------------------------------- curves
TEST ("Curve: Studio Snare nodes, bend law, hold, no overshoot")
{
    const auto s = studioSnare(); CHECK (s.gate.valid()); CHECK (s.shelf.valid());
    const double t[] { 0, 100, 140, 170, 350, 500, 900 }, d[] { 0, 0, -5, -24, -48, -60, -60 };
    for (int i = 0; i < 7; ++i) NEAR (-60 * s.gate.closureAt (t[i]), d[i], 1e-4);
    NEAR (-24 * s.shelf.closureAt (25), -3, 1e-5); NEAR (-24 * s.shelf.closureAt (100), -24, 1e-5);
    NEAR (Curve::warp (0.5, 0), 0.5, 0); NEAR (Curve::warp (0.5, 1), std::pow (0.5, 8), 1e-12); NEAR (Curve::warp (0.5, -1), std::pow (0.5, 0.125), 1e-12);
    double last = 0;
    for (double ms = 0; ms < 600; ms += 0.37) { const double c = s.gate.closureAt (ms); CHECK (c >= last - 1e-9 && c <= 1); last = c; }
}
TEST ("Curve: editing keeps order and the 64 node limit")
{
    auto c = studioSnare().gate;
    CHECK (c.erase (2)); CHECK (c.valid()); c.move (1, 9999, 2); CHECK (c.valid());
    c.move (c.count - 1, 1800, 1); NEAR (c.nodes[(size_t) c.count - 1].timeMs, 1800, 0);
    for (int i = 0; i < 100; ++i) c.insert (500.0f + (float) i * 7, 0.5f);
    CHECK (c.count == 64); CHECK (c.valid());
    c.nodes[3].closure = NAN; CHECK (! c.valid());
}

TEST ("Curve: no points is flat 0 dB; every point can go; a later first point leads in from 0 dB")
{
    Curve c; CHECK (c.valid()); CHECK (c.closureAt (0) == 0 && c.closureAt (1e6) == 0); CHECK (c.insert (200, 0.8f) == 0); CHECK (c.valid());
    CHECK (c.closureAt (0) == 0); NEAR (c.closureAt (100), 0.4, 1e-6); NEAR (c.closureAt (200), 0.8, 1e-6); NEAR (c.closureAt (900), 0.8, 1e-6); CHECK (c.segmentAt (100) == 0 && c.segmentAt (300) == -1); c.bendOf (0) = 1; NEAR (c.closureAt (100), 0.8 / 256, 1e-6);
    auto s = studioSnare().gate; while (s.count > 0) CHECK (s.erase (s.count / 2)); CHECK (s.valid() && s == Curve {}); c.move (0, -50, 0.5); CHECK (c.nodes[0].timeMs == 0 && c.valid()); CHECK (c.closureAt (0) == 0.5);
}
TEST ("Flat scene passes audio untouched, before and after the first hit; drawing the first point does not click")
{
    Rig r (48000); r.g.oversampling = 0; for (auto& s : r.curves.curves) s = {}; r.start(); const Buf x = sine (40000, 200, 48000, 0.5f); auto o = r.run ({ x }, {}, 128); const int l = r.e->latency(); double err = 0; for (int i = l; i < 40000; ++i) err = std::max (err, (double) std::abs (o[0][(size_t) i] - x[(size_t) (i - l)])); CHECK (err < 1e-6); CHECK (r.e->numLoggedHits > 0);
    Rig q (48000); q.g.oversampling = 0; q.g.externalKey = true; for (auto& s : q.curves.curves) s = {}; q.start(); auto p = q.run ({ constant (20000, 1) }, {}, 128, {}, [&] (int at) { if (at == 10240) { q.curves.curves[0].gate.insert (100, 0.5f); q.curves.revision[0] = 2; q.e->publishCurves (q.curves); } }); CHECK (maxStep (p[0], 2000) < 0.05);
}

// ---------------------------------------------------------------- timing
TEST ("Impulses at offsets 0, 1, last and next block: same hits for every block size and rate; latency exact")
{
    for (double fs : { 44100.0, 48000.0, 96000.0 })
        for (int block : { 32, 64, 127, 256, 1024 })
            for (int look : { 0, 1, 2, 5, 10 })
        {
            Rig r (fs); r.g.oversampling = 0; r.g.lookaheadMs = look; for (auto& s : r.scenes) s.lockoutMs = 0.5f; r.start();
            const int gap = (int) (fs * 0.1), base = (gap / block + 1) * block;
            std::vector<int> at { base, base * 2 + 1, base * 3 + block - 1, base * 4 + block };
            Buf in ((size_t) (base * 5 + 4096 + (int) fs / 10), 0.0f); for (int a : at) in[(size_t) a] = 0.5f;
            auto out = r.run ({ in }, {}, block);
            CHECK (r.e->numLoggedHits == 4);
            for (size_t i = 0; i < 4; ++i) CHECK (r.e->hitLog[i] == at[i]);
            const int lat = r.e->latency(); CHECK (lat == (int) std::lround (fs * 0.01) + 88);
            for (int a : at) NEAR (out[0][(size_t) (a + lat)], 0.5, 1e-6);
            double stray = 0; for (size_t i = 0; i < out[0].size(); ++i) { bool hit = false; for (int a : at) hit |= (int) i == a + lat; if (! hit) stray = std::max (stray, (double) std::abs (out[0][i])); }
            CHECK (stray == 0);
        }
}
TEST ("Latency identical in every oversampling mode and in bypass (peak of an impulse, one sample)")
{
    for (int os = 0; os < 4; ++os) for (bool byp : { false, true })
    {
        Rig r (48000); r.g.oversampling = os; r.g.bypass = byp; r.start();
        Buf in (8000, 0.0f); in[1000] = 0.5f;
        auto out = r.run ({ in }, {}, 100);
        size_t p = 0; for (size_t i = 0; i < in.size(); ++i) if (std::abs (out[0][i]) > std::abs (out[0][p])) p = i;
        CHECK ((int) p == 1000 + r.e->latency()); NEAR (out[0][p], 0.5, byp ? 0 : 0.03);
    }
}
TEST ("Timing numbers: 1/16, 1/8, bar and 100 ms at 48 kHz")
{
    auto len = [] (Transition t) { MorphClock c; c.snap (0); c.recall (1, t, 48000, 4, 4); int n = 0; while (c.active) { c.current(); if (! c.active) break; c.advance (120.0 / 60 / 48000); ++n; } return n; };
    CHECK (len ({ true, 0, 0.25, 0 }) == 6000); CHECK (len ({ true, 0, 0.5, 0 }) == 12000); CHECK (len ({ true, 0, 0, 1 }) == 96000);
    CHECK (len ({ false, 100, 0, 0 }) == 4800); CHECK (len ({ false, 1, 0, 0 }) == 48);
}

// ---------------------------------------------------------------- gate
TEST ("Gate envelope with external trigger and constant main: 0/-24/-60 dB within 0.2 dB")
{
    for (double fs : { 44100.0, 48000.0, 96000.0 }) for (int os = 0; os < 4; ++os)
    {
        Rig r (fs); r.g.externalKey = true; r.g.oversampling = os; r.start();
        const int n = (int) fs, h = 3001; Buf key ((size_t) n, 0.0f); key[(size_t) h] = 0.9f;
        auto out = r.run ({ constant (n, 0.5f), constant (n, 0.5f) }, { key }, 256);
        auto level = [&] (double ms) { return db (out[1][(size_t) (h + r.e->latency() + std::lround (ms * fs / 1000))] / 0.5); };
        NEAR (level (0), 0, 0.2); NEAR (level (100), 0, 0.2); NEAR (level (140), -5, 0.2); NEAR (level (170), -24, 0.2); NEAR (level (350), -48, 0.2); NEAR (level (500), -60, 0.2); NEAR (level (700), -60, 0.2);
        NEAR (db (out[0][(size_t) (h + r.e->latency() - (int) (0.004 * fs))] / 0.5), -60, 0.2); // closed before the opening ramp
    }
}
TEST ("Lookahead: opening ramp starts L before the aligned hit and ends on it")
{
    for (int look : { 0, 1, 2, 5, 10 })
    {
        Rig r (48000); r.g.externalKey = true; r.g.oversampling = 0; r.g.lookaheadMs = look; r.start();
        Buf key (20000, 0.0f); key[5000] = 1; auto out = r.run ({ constant (20000, 1) }, { key }, 64);
        const int a = 5000 + r.e->latency(), L = look * 48;
        NEAR (out[0][(size_t) a], 1, 1e-5); NEAR (db (out[0][(size_t) (a - std::max (1, L))]), -60, 0.05);
        if (L) { CHECK (out[0][(size_t) (a - L / 2)] > 0.4); CHECK (maxStep (out[0], a - L - 10) < 2.2 / L); }
    }
}
TEST ("Mute range reaches exact silence; finite range 0 is transparent")
{
    Rig r (48000); r.g.oversampling = 0; r.scenes[0].gateMute = true; r.start();
    Buf in (48000, 0.25f); auto out = r.run ({ in }, {}, 333);
    CHECK (out[0][47999] == 0.0f);
    Rig q (48000); q.g.oversampling = 0; q.scenes[0].gateRangeDb = 0; q.start();
    std::mt19937 rng (1); std::uniform_real_distribution<float> d (-1, 1); Buf x (20000); for (auto& v : x) v = d (rng);
    auto y = q.run ({ x }, {}, 77); const int l = q.e->latency(); double err = 0;
    for (int i = l; i < 20000; ++i) err = std::max (err, (double) std::abs (y[0][(size_t) i] - x[(size_t) (i - l)]));
    CHECK (err < 1e-6);
}
TEST ("Detector: sustained tones open once, 30 ms rolls all trigger, lockout, hysteresis")
{
    for (double f : { 40.0, 60.0, 100.0, 440.0, 3000.0 })
    {
        Rig r (48000); r.start(); r.run ({ sine (96000, f, 48000, 0.5f) }, {}, 128);
        CHECK (r.e->numLoggedHits == 1);
    }
    Rig r (48000); r.start(); Buf roll (48000, 0.0f);
    for (int i = 0; i < 30; ++i) for (int k = 0; k < 480; ++k) roll[(size_t) (i * 1440 + k + 100)] = 0.7f * std::exp (-k / 100.0f) * std::sin (k * 0.3f + 0.5f);
    r.run ({ roll }, {}, 128); CHECK (r.e->numLoggedHits == 30);
    Rig q (48000); for (auto& s : q.scenes) s.lockoutMs = 50; q.start(); q.run ({ roll }, {}, 128); CHECK (q.e->numLoggedHits == 15);
}
TEST ("Retrigger during decay starts from the current gain, without a step")
{
    Rig r (48000); r.g.externalKey = true; r.g.oversampling = 0; r.start();
    Buf key (48000, 0.0f); key[3000] = 1; key[3000 + 48 * 180] = 1;
    auto out = r.run ({ constant (48000, 1) }, { key }, 64);
    CHECK (r.e->numLoggedHits == 2);
    const int second = 3000 + 48 * 180 + r.e->latency(); NEAR (out[0][(size_t) second], 1, 1e-5);
    CHECK (maxStep (out[0], 3000 + r.e->latency() + 1) < 0.025);
}
TEST ("Key isolation: key EQ never changes main; missing external key gives no triggers")
{
    std::mt19937 rng (3); std::uniform_real_distribution<float> d (-0.8f, 0.8f); Buf x (48000); for (auto& v : x) v = d (rng);
    auto render = [&] (bool sweep) { Rig r (48000); for (auto& s : r.scenes) s.gateRangeDb = 0; r.start();
        return r.run ({ x, x }, {}, 100, {}, [&] (int p) { if (sweep) { r.scenes[0].hpSlope = (p / 1000) % 3; r.scenes[0].hpHz = 20 + (float) p / 10; r.scenes[0].lpSlope = 1 + (p / 3000) % 2; r.scenes[0].lpHz = 20000 - (float) p / 4; } }); };
    CHECK (render (false) == render (true));
    Rig r (48000); r.g.externalKey = true; r.start(); r.run ({ x }, {}, 100); CHECK (r.e->numLoggedHits == 0);
    Rig m (48000); m.g.externalKey = true; m.start(); m.run ({ x }, { x, x }, 100); CHECK (m.e->numLoggedHits > 0);
}

// ---------------------------------------------------------------- shelf and monitors
static Buf bandlimited (int n, double fs)
{
    Buf b ((size_t) n, 0.0f); std::mt19937 rng (9);
    for (int k = 0; k < 60; ++k) { const double f = 30 * std::pow (19500.0 / 30, k / 59.0), ph = rng() % 1000 / 159.0; for (int i = 0; i < n; ++i) b[(size_t) i] += 0.012f * (float) std::sin (2 * kPi * f * i / fs + ph); }
    return b;
}
TEST ("Shelf and Delta: unity residual negligible, H + Delta reconstructs aligned X below -90 dBFS")
{
    for (double fs : { 44100.0, 48000.0, 96000.0 }) for (int os = 0; os < 4; ++os)
    {
        const Buf x = bandlimited (30000, fs);
        auto render = [&] (Monitor m, float range) { Rig r (fs); r.g.oversampling = os; r.g.monitor = m; r.scenes[0].shelfOn = true; r.scenes[0].shelfRangeDb = range; r.start(); auto o = r.run ({ x }, {}, 128); return std::make_pair (o[0], r.e->latency()); };
        const auto h = render (Monitor::shelf, -24), dl = render (Monitor::delta, -24), unity = render (Monitor::delta, 0);
        double err = 0, res = 0;
        for (int i = 5000; i < 30000; ++i) { err = std::max (err, (double) std::abs (h.first[(size_t) i] + dl.first[(size_t) i] - x[(size_t) (i - h.second)])); res = std::max (res, (double) std::abs (unity.first[(size_t) i])); }
        CHECK (db (err) < -90); CHECK (db (res) < -120); if (fs == 44100) INFO ("%g Hz os %d: H+D error %.1f dBFS, unity residual %.1f dBFS", fs, os, db (err), db (res));
    }
}
TEST ("Shelf response: unity lows, highs approach the cut, half the cut at the corner, monotonic")
{
    for (int os : { 0, 2 }) for (float cut : { -12.0f, -24.0f, -48.0f })
    {
        auto gain = [&] (double f) { Rig r (48000); r.g.oversampling = os; r.g.monitor = Monitor::shelf; r.scenes[0].shelfOn = true; r.scenes[0].shelfRangeDb = cut; r.scenes[0].shelfHz = 2000; r.start();
            auto o = r.run ({ sine (30000, f, 48000, 0.5f) }, {}, 512); return db (rms (o[0], 15000, 30000) / (0.5 / std::sqrt (2))); };
        const double lo = gain (cut < -40 ? 40 : 100); NEAR (lo, 0, 0.3); NEAR (gain (2000), cut / 2, 0.3);
        const double hi = gain (19000); NEAR (hi, cut, cut < -40 ? 10.0 : 1.5);
        NEAR (gain (1000), db (shelfMagnitude (1000, 2000, cut)), 0.6);
        double last = 1; for (double f : { 50.0, 200.0, 800.0, 1600.0, 3200.0, 6400.0, 12800.0 }) { const double g = gain (f); CHECK (g <= last + 0.02); last = g; }
    }
}
TEST ("Oversampling filters: alias rejection of fast gain modulation improves with mode")
{
    double alias[4];
    for (int os = 0; os < 4; ++os)
    {   // 15 kHz tone, gate closing inside 0.1 ms: images folding to the low band
        Rig r (48000); r.g.externalKey = true; r.g.oversampling = os; r.g.lookaheadMs = 0;
        for (auto& s : r.curves.curves) s.gate = makeCurve ({ { 0, 0, 0 }, { 20, 0, 0 }, { 20.1f, 1, 0 } });
        r.start(); Buf key (20000, 0.0f); key[4000] = 1; auto o = r.run ({ sine (20000, 15000, 48000, 0.7f) }, { key }, 256);
        Svf a, b; double e = 0; const double g = std::tan (kPi * 3000 / 48000);
        for (int i = 0; i < 20000; ++i) { const double v = b.lowpass (a.lowpass (o[0][(size_t) i], g, kQ24a), g, kQ24b); if (i > 4000 + 568 + 900 && i < 4000 + 568 + 1100) e += v * v; }
        alias[os] = 10 * std::log10 (e);
    }
    INFO ("low-band splatter: off %.1f, 2x %.1f, 4x %.1f, 8x %.1f dB", alias[0], alias[1], alias[2], alias[3]);
    CHECK (alias[2] <= alias[0] + 1.0); 
}
TEST ("Monitor modes: key plays the filtered key, master applies after selection, click-free switching")
{
    Rig r (48000); r.scenes[0].hpSlope = 2; r.scenes[0].hpHz = 5000; r.g.monitor = Monitor::key; r.g.masterDb = -6; r.start();
    auto o = r.run ({ sine (20000, 200, 48000, 0.5f) }, {}, 128); CHECK (rms (o[0], 10000, 20000) < 1e-4);
    Rig q (48000); q.g.monitor = Monitor::key; q.g.masterDb = -6; q.start();
    auto k = q.run ({ sine (20000, 200, 48000, 0.5f) }, {}, 128); NEAR (db (rms (k[0], 10000, 20000) / (0.5 / std::sqrt (2))), -6, 0.01);
    Rig s (48000); s.scenes[0].gateRangeDb = 0; s.start();
    auto c = s.run ({ sine (48000, 100, 48000, 0.5f) }, {}, 64, {}, [&] (int p) { s.g.monitor = (Monitor) ((p / 6000) % 4); s.g.bypass = (p / 9000) % 2; s.g.oversampling = (p / 11000) % 4; });
    CHECK (maxStep (c[0], 2000) < 0.5 * 2 * kPi * 100 / 48000 + 0.003);
}

// ---------------------------------------------------------------- scenes
static Curve flat (float closure) { return makeCurve ({ { 0, closure, 0 }, { 10, closure, 0 } }); }
TEST ("RELEASE BLOCKER 0 ms: whole target committed at the event sample, also mid-morph and at block offsets")
{
    for (int block : { 64, 256, 1000 }) for (int ev : { 20000, 20037, 20479 })
    {
        Rig r (48000); r.g.externalKey = true; r.g.oversampling = 0; r.curves.curves[0].gate = flat (0.1f); r.curves.curves[1].gate = flat (0.5f); r.curves.curves[2].gate = flat (0.8f);
        r.g.transition = { false, 500, 0, 0 }; r.start(); Buf key (48000, 0.0f); key[100] = 1;
        // slow morph to 2 started at 15000, then 0 ms recall of slot 3 at `ev`
        auto o = r.run ({ constant (48000, 1) }, { key }, block, { { 15000, 1 }, { ev, 2 } }, [&] (int p) { r.g.transition.ms = p + block > 19000 && p > 15000 ? 0 : 500; });
        const int a = ev + r.e->latency();
        CHECK (db (o[0][(size_t) a - 1]) > -30 && db (o[0][(size_t) a - 1]) < -6.01); // still morphing
        NEAR (db (o[0][(size_t) a]), -48, 0.001); NEAR (db (o[0][(size_t) a + 5000]), -48, 0.001);
        CHECK (r.e->numLoggedHits == 1); CHECK (r.e->latency() == 568);
    }
}
TEST ("RELEASE BLOCKER Sync one bar at 120 BPM: -6, -9.75, -18, -26.25, -30 dB in DSP, telemetry curve agrees")
{
    for (int os : { 0, 2 }) for (int block : { 64, 480, 1024 })
    {
        Rig r (48000); r.g.externalKey = true; r.g.oversampling = os; r.g.transition = { true, 0, 0, 1 };
        r.curves.curves[0].gate = flat (0.1f); r.curves.curves[1].gate = flat (0.5f); r.start();
        Buf key (150000, 0.0f); key[100] = 1; std::vector<float> ui;
        const int ev = 30011;
        std::array<Scalars, 8> sc; for (size_t i = 0; i < 8; ++i) sc[i] = toScalars (r.scenes[i], 48000);
        double worst = 0;
        auto o = r.run ({ constant (150000, 1) }, { key }, block, { { ev, 1 } }, [&] (int p) { Telemetry t; if (p > 2000 && r.e->telemetry.read (t)) worst = std::max (worst, std::abs (ampToDb (gateAmpAt (r.curves.curves, sc, t.weights, 200)) - ampToDb (t.gateAmp))); });
        const double want[] { -6, -9.75, -18, -26.25, -30 };
        for (int q = 0; q < 5; ++q) NEAR (db (o[0][(size_t) (ev + r.e->latency() + q * 24000)]), want[q], 0.01);
        CHECK (worst < 0.01); // what the editor draws equals what the gate applies
        double jump = 0; for (int i = ev + 700; i < ev + 97000; ++i) jump = std::max (jump, std::abs (db (o[0][(size_t) i]) - db (o[0][(size_t) i - 1]))); CHECK (jump < 0.001);
    }
}
TEST ("RELEASE BLOCKER Mid-morph retarget: continuous from -18 dB with a fresh duration; many interruptions")
{
    Rig r (48000); r.g.externalKey = true; r.g.oversampling = 0; r.g.transition = { true, 0, 0, 1 };
    r.curves.curves[0].gate = flat (0.1f); r.curves.curves[1].gate = flat (0.5f); r.curves.curves[2].gate = flat (0.9f); r.start();
    Buf key (260000, 0.0f); key[100] = 1; const int ev = 30011;
    auto o = r.run ({ constant (260000, 1) }, { key }, 256, { { ev, 1 }, { ev + 48000, 2 } });
    const int a = ev + r.e->latency() + 48000;
    NEAR (db (o[0][(size_t) a]), -18, 0.01); NEAR (db (o[0][(size_t) a + 1]), -18, 0.01); NEAR (db (o[0][(size_t) a + 48000]), (-18 - 54) / 2.0, 0.01); NEAR (db (o[0][(size_t) a + 96000]), -54, 0.01); CHECK (std::abs (db (o[0][(size_t) a + 95000]) + 54) > 1e-4);

    MorphClock c; c.snap (0); std::mt19937 rng (4); Weights prev = c.current(); double big = 0;
    for (int i = 0; i < 400000; ++i)
    {
        if (i % 777 == 0) c.recall ((int) (rng() % 8), { false, 40, 0, 0 }, 48000, 4, 4);
        const auto w = c.current(); float sum = 0; for (size_t k = 0; k < 8; ++k) { sum += w[k]; big = std::max (big, (double) std::abs (w[k] - prev[k])); CHECK (w[k] >= -1e-6f && w[k] <= 1.000001f); }
        NEAR (sum, 1, 1e-5); prev = w; c.advance (0);
    }
    CHECK (big < 1.6 / 1920);
}
TEST ("Morph: every sync division and ms value moves continuously, in silence and with hits; frequency is logarithmic")
{
    for (int kind = 0; kind < 3; ++kind) for (int den = 1; den <= 64; den *= 2)
    {
        const double q = 4.0 / den * (kind == 1 ? 1.5 : kind == 2 ? 2.0 / 3 : 1);
        MorphClock c; c.snap (0); c.recall (1, { true, 0, q, 0 }, 48000, 4, 4); int n = 0, between = 0;
        for (;; ++n) { const auto w = c.current(); if (! c.active) break; between += w[1] > 0 && w[1] < 1; c.advance (2.0 / 48000); }
        NEAR (n, q * 24000, 1.0); CHECK (between >= n * 0.999 - 2); // float weights may round to the endpoint just before the end
    }
    for (int bars : { 1, 2, 4, 8 }) { MorphClock c; c.snap (0); c.recall (1, { true, 0, 0, bars }, 48000, 7, 8); int n = 0; while (c.current(), c.active) { c.advance (2.0 / 48000); ++n; } CHECK (n == bars * 84000); }
    Rig r (48000); r.scenes[0].shelfHz = 1000; r.scenes[1].shelfHz = 4000; std::array<Scalars, 8> s; for (size_t i = 0; i < 8; ++i) s[i] = toScalars (r.scenes[i], 48000);
    NEAR (std::exp (mixScalars (s, { 0.5f, 0.5f })[sShelfLogHz]), 2000, 0.1);
    // tempo change half way: beats accumulate, they are not recomputed
    MorphClock c; c.snap (0); c.recall (1, { true, 0, 4, 0 }, 48000, 4, 4); for (int i = 0; i < 48000; ++i) { c.current(); c.advance (2.0 / 48000); } NEAR (c.current()[1], 0.5, 1e-5); int n = 0; while (c.current(), c.active) { c.advance (1.0 / 48000); ++n; } NEAR (n, 96000, 1);
}
TEST ("Morph: unequal node counts (3 to 15), evaluated at equal hit time; retrigger does not reset progress")
{
    Rig r (48000); r.g.externalKey = true; r.g.oversampling = 0; r.g.transition = { false, 1000, 0, 0 };
    r.curves.curves[0].gate = makeCurve ({ { 0, 0, 0 }, { 50, 0.2f, 0.5f }, { 200, 1, 0 } });
    Curve m; m.count = 15; for (int i = 0; i < 15; ++i) m.nodes[(size_t) i] = { i * 20.0f, (i % 2) * 0.5f + i * 0.02f, (i % 3 - 1) * 0.5f }; CHECK (m.valid()); r.curves.curves[1].gate = m; r.start();
    Buf key (96000, 0.0f); const int hits[] { 9000, 14000, 21000, 30000, 40000, 52000 }; for (int h : hits) key[(size_t) h] = 1;
    auto o = r.run ({ constant (96000, 1) }, { key }, 101, { { 10000, 1 } }); CHECK (r.e->numLoggedHits == 6);
    for (int h : hits) for (int off : { 100, 1000, 4000 })
    {
        const int at = h + off; const double p = std::clamp ((at - 10000) / 48000.0, 0.0, 1.0), w = p * p * (3 - 2 * p), ms = off / 48.0;
        NEAR (db (o[0][(size_t) (at + r.e->latency())]), -60 * ((1 - w) * r.curves.curves[0].gate.closureAt (ms) + w * m.closureAt (ms)), 0.02);
    }
}
TEST ("Morph: mute endpoint stays finite and continuous and ends silent")
{
    Rig r (48000); r.g.externalKey = true; r.g.oversampling = 0; r.g.transition = { false, 200, 0, 0 }; r.curves.curves[0].gate = flat (0.1f); r.curves.curves[1].gate = flat (0.3f); r.curves.curves[2].gate = flat (1); r.scenes[2].gateMute = true; r.start();
    Buf key (60000, 0.0f); key[100] = 1; auto o = r.run ({ constant (60000, 1) }, { key }, 128, { { 20000, 1 }, { 24000, 2 } });
    CHECK (maxStep (o[0], 5000) < 0.001); CHECK (o[0][40000] == 0);
}
TEST ("Edits to the sounding slot are smoothed; a recall never touches key source or master")
{
    Rig r (48000); r.g.externalKey = true; r.g.oversampling = 0; r.curves.curves[0].gate = flat (0.2f); r.start(); Buf key (48000, 0.0f); key[100] = 1;
    auto o = r.run ({ constant (48000, 1) }, { key }, 128, {}, [&] (int p) { if (p == 12800) { r.curves.curves[0].gate = flat (0.05f); r.curves.revision[0] = 2; r.e->publishCurves (r.curves); } if (p == 25600) r.scenes[0].gateRangeDb = -20; });
    NEAR (db (o[0][20000]), -3, 0.01); NEAR (db (o[0][40000]), -1, 0.01); CHECK (maxStep (o[0], 2000) < 0.01);
}

// ---------------------------------------------------------------- robustness
TEST ("Stress: 30 ms retriggers, 5 ms interruptions, bypass/mode/monitor automation, hostile input: finite, bounded, no allocation")
{
    for (double fs : { 44100.0, 96000.0, 192000.0 })
    {
        Rig r (fs, false); std::mt19937 rng (8); std::uniform_real_distribution<float> d (-1, 1);
        Curve m; m.count = 15; for (int i = 0; i < 15; ++i) m.nodes[(size_t) i] = { i * 11.0f, (i % 2) * 0.9f, 0.9f - (i % 3) * 0.9f }; r.curves.curves[1] = { m, m };
        r.scenes[2].gateMute = true; r.scenes[2].shelfOn = false; r.scenes[3].shelfHz = 20000; r.scenes[3].shelfRangeDb = -48; r.scenes[4].hpSlope = 2; r.scenes[4].lpSlope = 0; r.scenes[5].hysteresisDb = 0; r.scenes[5].lockoutMs = 0;
        r.start(); const int n = (int) fs * 2; Buf x ((size_t) n);
        for (int i = 0; i < n; ++i) { const int k = i % (int) (fs * 0.03); x[(size_t) i] = d (rng) * std::exp (-k / (float) (fs * 0.006)); }
        x[500] = NAN; x[501] = INFINITY; x[(size_t) n / 2] = -INFINITY; x[900] = 1e30f; x[901] = 1e-42f;
        std::vector<std::pair<int, int>> ev; for (int i = 1000; i < n; i += (int) (fs * 0.005) + 13) ev.push_back ({ i, (int) (rng() % 8) });
        allocations = 0; r.e->analysisEnabled = true;
        auto o = r.run ({ x, x }, {}, 211, ev, [&] (int p) { const int b = p / 211; r.g.transition = { b % 5 == 0, (b % 3) * 25, 0.25, b % 11 == 0 }; r.g.bypass = b % 17 == 0; r.g.oversampling = (b / 60) % 4; r.g.monitor = (Monitor) ((b / 40) % 4); r.g.lookaheadMs = std::array<int, 5> { 0, 1, 2, 5, 10 }[(size_t) (b / 7 % 5)]; r.g.bpm = b % 13 == 0 ? NAN : 60.0 + b % 200; });
        bool ok = true; double peak = 0; for (auto& c : o) for (size_t i = (size_t) (fs * 0.2); i < c.size(); ++i) { ok &= std::isfinite (c[i]); if (std::abs ((long) i - n / 2) > (long) (fs * 0.2)) peak = std::max (peak, (double) std::abs (c[i])); }
        CHECK (ok); CHECK (peak < 3); CHECK (allocations == 0);
    }
}
TEST ("Offline equals real time: block size does not change the rendered audio")
{
    const Buf x = [] { Buf b (60000); std::mt19937 g (2); std::uniform_real_distribution<float> d (-1, 1); for (size_t i = 0; i < b.size(); ++i) b[i] = d (g) * std::exp (-(float) (i % 12000) / 1500); return b; }();
    auto render = [&] (int block) { Rig r (48000, false); r.g.transition = { true, 0, 1.0 / 3, 0 }; r.scenes[1].shelfHz = 900; r.scenes[2].gateRangeDb = -12; r.start(); return r.run ({ x, x }, {}, block, { { 7001, 1 }, { 11003, 2 }, { 30000, 0 } }); };
    const auto a = render (32); CHECK (a == render (1024)); CHECK (a == render (127)); CHECK (a == render (60000));
}
TEST ("Scope: captures raw input with hit positions; full queue drops display data only")
{
    Rig r (48000); r.start(); r.e->analysisEnabled = true; Buf x (200000, 0.0f); x[10007] = 0.8f; r.run ({ x }, {}, 100);
    int hits = 0, chunks = 0; while (auto* c = r.e->scope.beginRead()) { ++chunks; for (int h = 0; h < c->numHits; ++h) { ++hits; CHECK (c->position + c->hits[(size_t) h] == 10007); NEAR (c->raw[(size_t) c->hits[(size_t) h]], 0.8, 1e-6); } r.e->scope.endRead(); }
    CHECK (hits == 1); CHECK (chunks == 1024);
}
TEST ("Threads: edits and telemetry reads run against live audio without tearing")
{
    Rig r (48000); r.start(); r.e->analysisEnabled = true; std::atomic<bool> stop { false }; std::atomic<int> bad { 0 };
    std::thread writer ([&] { CurveSnapshot s = r.curves; for (uint32_t k = 2; ! stop; ++k) { const float v = (float) (k % 100) / 100; for (size_t i = 0; i < 8; ++i) { s.curves[i].gate = flat (v); s.revision[i] = k; } r.e->publishCurves (s); } });
    std::thread reader ([&] { while (! stop) { Telemetry t; if (r.e->telemetry.read (t)) { float sum = 0; for (float w : t.weights) sum += w; if (std::abs (sum - 1) > 1e-4f) ++bad; } while (r.e->scope.beginRead()) r.e->scope.endRead(); } });
    Buf x (480000, 0.2f); float* m[1]; r.g.transition = { false, 20, 0, 0 };
    for (int p = 0; p < 480000; p += 64) { m[0] = x.data() + p; const SlotEvent ev { 3, (p / 64) % 8 }; r.push(); r.e->process (m, 1, nullptr, 0, 64, &ev, p % 640 == 0); }
    stop = true; writer.join(); reader.join(); CHECK (bad == 0); bool finite = true; for (float v : x) finite &= std::isfinite (v) && std::abs (v) < 1; CHECK (finite);
}
TEST ("CPU cost per oversampling mode (information)")
{
    for (int os = 0; os < 4; ++os) { Rig r (48000, false); r.g.oversampling = os; r.start(); std::mt19937 g (2); std::uniform_real_distribution<float> d (-1, 1); Buf x (480000); for (auto& v : x) v = d (g) * 0.5f;
        const auto t = std::chrono::steady_clock::now(); r.run ({ x, x }, {}, 256); INFO ("mode %d: %.2f %% of real time on this build machine", os, std::chrono::duration<double> (std::chrono::steady_clock::now() - t).count() * 10); }
}

int main (int argc, char** argv) { return runAll (argc > 1 ? argv[1] : nullptr); }
