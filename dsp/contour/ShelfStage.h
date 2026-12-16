// Oversampled dynamic shelf + gate gain. Every mode has the same latency (kLatency) and its control
// values line up with input sample n - kControlDelay, so modes can be crossfaded.
#pragma once
#include "Filters.h"

namespace contour
{
struct Control { double gateAmp = 0, shelfDb = 0, shelfLogHz = 0; };
struct StageMix { float normal = 1, shelf = 0, delta = 0; }; // monitor weights

class ShelfStage
{
public:
    static constexpr int kLatency = 88, kControlDelay = 44;

    void prepare (double baseRate, int modeIndex) // 0..3 => 1x, 2x, 4x, 8x
    {
        static const HalfbandDesign d1 (40, 112), d2 (7, 112), d3 (5, 112);
        const HalfbandDesign* designs[3] { &d1, &d2, &d3 };
        stages = modeIndex; factor = 1 << modeIndex; fs = baseRate * factor;
        pad = std::array<int, 4> { 44, 4, 1, 0 }[(size_t) modeIndex];
        for (auto& c : ch)
            for (int s = 0; s < stages; ++s)
            {
                c.up[(size_t) s].prepare (*designs[s]); c.down[(size_t) s].prepare (*designs[s]); c.tap[(size_t) s].prepare (*designs[s]);
            }
        reset();
    }

    void reset()
    {
        for (auto& c : ch)
        {
            for (int s = 0; s < stages; ++s) { c.up[(size_t) s].reset(); c.down[(size_t) s].reset(); c.tap[(size_t) s].reset(); }
            c.pre.fill (0); c.post.fill (0); c.tapPost.fill (0); c.svf.reset(); c.upPad = c.downPad = c.tapPad = 0;
        }
        idx = 0; lastLogHz = -1; primed = false;
    }

    void process (const float* x, float* y, float* shelfTap, int channels, const Control& c0, const Control& c1, const StageMix& m)
    {
        if (! primed) { from = coefs (c0); primed = true; }
        const Coefs to = coefs (c1);
        const double inc = 1.0 / factor;
        for (int c = 0; c < channels; ++c)
        {
            auto& s = ch[(size_t) c];
            float os[8], tap[8];
            os[0] = delay (s.pre, x[c]);
            for (int st = 0; st < stages; ++st)
            {
                const int len = 1 << st;
                float tmp[8];
                for (int i = 0; i < len; ++i) s.up[(size_t) st].up (os[i], tmp[2 * i], tmp[2 * i + 1]);
                std::copy (tmp, tmp + len * 2, os);
            }
            for (int i = 0; i < factor; ++i)
            {
                float in = os[i];
                if (stages > 0) std::swap (in, s.upPad);
                const double t = (double) i * inc;
                const double h = s.svf.highShelf (in, from.ga + (to.ga - from.ga) * t, from.a + (to.a - from.a) * t);
                const double g = from.gate + (to.gate - from.gate) * t;
                float out = (float) (h * (m.normal * g + m.shelf) + m.delta * (in - h)), tp = (float) h;
                if (stages > 0) { std::swap (out, s.downPad); std::swap (tp, s.tapPad); }
                os[i] = out; tap[i] = tp;
            }
            y[c] = delay (s.post, reduce (s.down, os));
            if (shelfTap != nullptr) shelfTap[c] = delay (s.tapPost, reduce (s.tap, tap));
        }
        from = to;
        if (pad > 0) idx = (idx + 1) % pad;
    }

private:
    struct Coefs { double gate = 0, ga = 0, a = 1; };
    struct Channel
    {
        std::array<HalfbandState, 3> up, down, tap;
        std::array<float, 44> pre {}, post {}, tapPost {};
        Svf svf; float upPad = 0, downPad = 0, tapPad = 0;
    };

    Coefs coefs (const Control& c)
    {
        if (c.shelfLogHz != lastLogHz)
        {
            lastLogHz = c.shelfLogHz;
            tanF = std::tan (kPi * std::min (0.45 * fs, std::exp (c.shelfLogHz)) / fs);
        }
        if (c.shelfDb != lastDb) { lastDb = c.shelfDb; lastA = std::exp (c.shelfDb * 0.05756462732485115); lastRoot = std::sqrt (lastA); }
        return { c.gateAmp, tanF * lastRoot, lastA };
    }
    float delay (std::array<float, 44>& d, float v) { if (pad > 0) std::swap (d[(size_t) idx], v); return v; }
    float reduce (std::array<HalfbandState, 3>& d, float* v)
    {
        for (int st = stages - 1; st >= 0; --st)
            for (int i = 0; i < (1 << st); ++i) v[i] = d[(size_t) st].down (v[2 * i], v[2 * i + 1]);
        return v[0];
    }

    std::array<Channel, 2> ch;
    Coefs from;
    double fs = 48000, tanF = 0, lastLogHz = -1, lastDb = 0, lastA = 1, lastRoot = 1;
    int stages = 0, factor = 1, pad = 0, idx = 0;
    bool primed = false;
};
} // namespace contour
