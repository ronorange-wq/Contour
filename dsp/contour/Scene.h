// Portable scene model. The DSP and the editor evaluate curves with exactly these functions.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace contour
{
constexpr int kMaxNodes = 64;
constexpr int kNumSlots = 8;
constexpr double kMaxCurveMs = 10000.0;
constexpr double kMinNodeGapMs = 0.1;
constexpr double kMuteFloorDb = -96.0;

struct Node
{
    float timeMs = 0, closure = 0, bend = 0; // bend shapes the segment leaving this node
    bool operator== (const Node& o) const { return timeMs == o.timeMs && closure == o.closure && bend == o.bend; }
};

struct Curve
{
    std::array<Node, kMaxNodes> nodes {};
    int count = 0;
    float lead = 0; // bend of the implicit segment from 0 dB at the hit to a first node placed later

    bool operator== (const Curve& o) const
    {
        return count == o.count && lead == o.lead && std::equal (nodes.begin(), nodes.begin() + count, o.nodes.begin());
    }
    bool operator!= (const Curve& o) const { return ! (*this == o); }

    static double warp (double u, double bend)
    {
        return bend == 0.0 ? u : std::pow (u, std::exp2 (3.0 * bend));
    }

    double closureAt (double ms) const
    {
        if (count <= 0) return 0.0; // no points: flat at 0 dB
        if (ms < nodes[0].timeMs) return nodes[0].closure * warp (std::max (0.0, ms) / nodes[0].timeMs, lead);
        if (ms == nodes[0].timeMs) return nodes[0].closure;
        if (ms >= nodes[(size_t) count - 1].timeMs) return nodes[(size_t) count - 1].closure;
        int lo = 0, hi = count - 1;
        while (hi - lo > 1) { const int m = (lo + hi) / 2; (nodes[(size_t) m].timeMs <= ms ? lo : hi) = m; }
        const auto& a = nodes[(size_t) lo]; const auto& b = nodes[(size_t) hi];
        const double u = (ms - a.timeMs) / ((double) b.timeMs - a.timeMs);
        return a.closure + ((double) b.closure - a.closure) * warp (u, a.bend);
    }

    // Segment i ends at node i; segment 0 is the implicit lead-in and exists only when node 0 is after 0 ms.
    int segmentAt (double ms) const
    {
        for (int i = 0; i < count; ++i)
            if (ms <= nodes[(size_t) i].timeMs) return i > 0 || nodes[0].timeMs > 0 ? i : -1;
        return -1;
    }
    float& bendOf (int segment) { return segment == 0 ? lead : nodes[(size_t) segment - 1].bend; }
    float levelBefore (int segment) const { return segment == 0 ? 0.0f : nodes[(size_t) segment - 1].closure; }
    double idleClosure() const { return count > 0 ? 1.0 : 0.0; } // before the first hit: closed, or open when nothing is drawn

    bool valid() const
    {
        if (count < 0 || count > kMaxNodes || ! std::isfinite (lead) || lead < -1 || lead > 1) return false;
        for (int i = 0; i < count; ++i)
        {
            const auto& n = nodes[(size_t) i];
            if (! std::isfinite (n.timeMs) || ! std::isfinite (n.closure) || ! std::isfinite (n.bend)) return false;
            if (n.closure < 0 || n.closure > 1 || n.bend < -1 || n.bend > 1 || n.timeMs < 0 || n.timeMs > kMaxCurveMs) return false;
            if (i > 0 && n.timeMs <= nodes[(size_t) i - 1].timeMs) return false;
        }
        return true;
    }

    int insert (float ms, float closure) // returns index or -1
    {
        if (count >= kMaxNodes) return -1;
        int at = 0;
        while (at < count && nodes[(size_t) at].timeMs < ms) ++at;
        if (! (ms >= 0)) return -1;
        if (at > 0 && ms - nodes[(size_t) at - 1].timeMs < kMinNodeGapMs) return -1;
        if (at < count && nodes[(size_t) at].timeMs - ms < kMinNodeGapMs) return -1;
        for (int i = count; i > at; --i) nodes[(size_t) i] = nodes[(size_t) i - 1];
        nodes[(size_t) at] = { ms, std::clamp (closure, 0.0f, 1.0f), 0.0f };
        ++count;
        return at;
    }

    bool erase (int i)
    {
        if (i < 0 || i >= count) return false;
        for (int k = i; k + 1 < count; ++k) nodes[(size_t) k] = nodes[(size_t) k + 1];
        --count;
        return true;
    }

    void move (int i, double ms, double closure)
    {
        auto& n = nodes[(size_t) i];
        {
            const double lo = i > 0 ? nodes[(size_t) i - 1].timeMs + kMinNodeGapMs : 0.0;
            const double hi = i + 1 < count ? nodes[(size_t) i + 1].timeMs - kMinNodeGapMs : kMaxCurveMs;
            if (hi >= lo) n.timeMs = (float) std::clamp (ms, lo, hi);
        }
        n.closure = (float) std::clamp (closure, 0.0, 1.0);
    }
};

enum class Slope { off = 0, db12 = 1, db24 = 2 };

struct SceneSettings
{
    float thresholdDb = -24, gateRangeDb = -60;
    bool gateMute = false;
    float shelfHz = 4800, shelfRangeDb = -24;
    bool shelfOn = true;
    float hpHz = 120, lpHz = 3500;
    int hpSlope = 1, lpSlope = 1;
    float hysteresisDb = 6, lockoutMs = 12, releaseMs = 5;
};

enum Scalar
{
    sThreshold, sGateRange, sGateMute, sShelfLogHz, sShelfRange, sShelfOn,
    sHpLogHz, sHpOff, sHp12, sHp24, sLpLogHz, sLpOff, sLp12, sLp24,
    sHysteresis, sLockout, sRelease, kNumScalars
};
using Scalars = std::array<float, kNumScalars>;

inline float finiteClamp (float v, float lo, float hi, float fallback)
{
    return std::isfinite (v) ? std::clamp (v, lo, hi) : fallback;
}

inline float maxFrequency (double sampleRate) { return (float) std::min (20000.0, 0.45 * sampleRate); }

inline Scalars toScalars (const SceneSettings& s, double sampleRate)
{
    const float top = maxFrequency (sampleRate);
    Scalars v {};
    v[sThreshold]  = finiteClamp (s.thresholdDb, -90, 0, -24);
    v[sGateRange]  = finiteClamp (s.gateRangeDb, -96, 0, -60);
    v[sGateMute]   = s.gateMute ? 1.0f : 0.0f;
    v[sShelfLogHz] = std::log (finiteClamp (s.shelfHz, 20, top, std::min (4800.0f, top)));
    v[sShelfRange] = finiteClamp (s.shelfRangeDb, -48, 0, -24);
    v[sShelfOn]    = s.shelfOn ? 1.0f : 0.0f;
    v[sHpLogHz]    = std::log (finiteClamp (s.hpHz, 20, top, 120));
    v[sLpLogHz]    = std::log (finiteClamp (s.lpHz, 20, top, std::min (3500.0f, top)));
    v[sHpLogHz] = std::min (v[sHpLogHz], v[sLpLogHz]); // HP never above LP
    for (int i = 0; i < 3; ++i)
    {
        v[(size_t) (sHpOff + i)] = s.hpSlope == i ? 1.0f : 0.0f;
        v[(size_t) (sLpOff + i)] = s.lpSlope == i ? 1.0f : 0.0f;
    }
    v[sHysteresis] = finiteClamp (s.hysteresisDb, 0, 24, 6);
    v[sLockout]    = finiteClamp (s.lockoutMs, 0, 100, 12);
    v[sRelease]    = finiteClamp (s.releaseMs, 1, 100, 5);
    return v;
}

using Weights = std::array<float, kNumSlots>;

inline Scalars mixScalars (const std::array<Scalars, kNumSlots>& s, const Weights& w)
{
    Scalars out {};
    for (size_t i = 0; i < kNumSlots; ++i)
    {
        if (w[i] == 1.0f) return s[i];
        if (w[i] != 0.0f) for (size_t k = 0; k < kNumScalars; ++k) out[k] += w[i] * s[i][k];
    }
    return out;
}

inline double dbToAmp (double db) { return std::exp (db * 0.11512925464970229); }
inline double ampToDb (double a)  { return a > 1.0e-10 ? 20.0 * std::log10 (a) : -200.0; }

// Mute range: follows -96 dB x closure, offset so that full closure is exactly zero.
inline double muteAmp (double closure)
{
    static const double floorAmp = dbToAmp (kMuteFloorDb);
    return std::max (0.0, (dbToAmp (kMuteFloorDb * closure) - floorAmp) / (1.0 - floorAmp));
}

// Finite ranges are mixed in dB; mute contributions are mixed in linear amplitude. Continuous when
// a mute scene enters or leaves with zero weight.
struct GateMix
{
    double finite = 0, db = 0, linear = 0;
    void add (double w, double closure, double rangeDb, double mute)
    {
        const double f = w * (1.0 - mute);
        finite += f; db += f * closure * rangeDb;
        if (mute > 0.0) linear += w * mute * muteAmp (closure);
    }
    double amp() const { return (finite > 1.0e-9 ? finite * dbToAmp (db / finite) : 0.0) + linear; }
};

struct Scene
{
    Curve gate, shelf;
};
using BankCurves = std::array<Scene, kNumSlots>;

inline Curve makeCurve (std::initializer_list<Node> l)
{
    Curve c; for (auto& n : l) c.nodes[(size_t) c.count++] = n; return c;
}

inline Scene studioSnare()
{
    return { makeCurve ({ { 0, 0, 0 }, { 100, 0, 0.36f }, { 140, 5.0f / 60, 0.12f }, { 170, 0.4f, -0.2f }, { 350, 0.8f, -0.1f }, { 500, 1, 0 } }),
             makeCurve ({ { 0, 0, 0.3f }, { 25, 3.0f / 24, -0.16f }, { 100, 1, 0 } }) };
}

inline double gateAmpAt (const BankCurves& b, const std::array<Scalars, kNumSlots>& s, const Weights& w, double ms)
{
    GateMix m;
    for (size_t i = 0; i < kNumSlots; ++i)
        if (w[i] > 0) m.add (w[i], b[i].gate.closureAt (ms), s[i][sGateRange], s[i][sGateMute]);
    return m.amp();
}

inline double shelfDbAt (const BankCurves& b, const std::array<Scalars, kNumSlots>& s, const Weights& w, double ms)
{
    double db = 0;
    for (size_t i = 0; i < kNumSlots; ++i)
        if (w[i] > 0) db += (double) w[i] * b[i].shelf.closureAt (ms) * s[i][sShelfRange] * s[i][sShelfOn];
    return db;
}
} // namespace contour
