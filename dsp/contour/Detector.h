#pragma once
#include "Filters.h"
#include "Scene.h"

namespace contour
{
// Filter each key channel, take the linked peak, report upward threshold crossings.
class Detector
{
public:
    void prepare (double rate) { fs = rate; hold = (int) std::lround (0.0125 * rate); reset(); }
    void reset()
    {
        for (auto& e : hp) e.reset();
        for (auto& e : lp) e.reset();
        env = 0; armed = true; since = 1 << 30; held = 0; primed = false;
    }

    void set (const Scalars& s)
    {
        if (primed && s == last) return;
        if (! primed || s[sHpLogHz] != last[sHpLogHz] || s[sLpLogHz] != last[sLpLogHz])
        {
            gHp = std::tan (kPi * std::exp ((double) s[sHpLogHz]) / fs);
            gLp = std::tan (kPi * std::exp ((double) s[sLpLogHz]) / fs);
        }
        thr = dbToAmp (s[sThreshold]); rearm = dbToAmp (s[sThreshold] - s[sHysteresis]);
        lockout = (int) std::lround (s[sLockout] * fs / 1000.0);
        fall = std::exp (-1000.0 / (s[sRelease] * fs));
        last = s; primed = true;
    }

    // filtered receives the filtered key. Returns true on the crossing sample.
    bool process (const float* key, int channels, float* filtered)
    {
        double peak = 0;
        for (int c = 0; c < channels; ++c)
        {
            double v = hp[(size_t) c].process (key[c], gHp, true, &last[sHpOff]);
            v = lp[(size_t) c].process (v, gLp, false, &last[sLpOff]);
            filtered[c] = (float) v; peak = std::max (peak, std::abs (v));
        }
        // A 12.5 ms hold bridges the zero crossings of low tones, then a fast release allows rolls.
        if (peak >= env) { env = peak; held = hold; }
        else if (held > 0) --held;
        else env = std::max (peak, env * fall);

        if (since < (1 << 30)) ++since;
        if (armed && peak >= thr) { armed = false; since = 0; return true; }
        if (! armed && since >= lockout && env < rearm) armed = true;
        return false;
    }
private:
    std::array<KeyEdge, 2> hp, lp;
    Scalars last {};
    double fs = 48000, gHp = 0, gLp = 0, thr = 0, rearm = 0, fall = 0, env = 0;
    int hold = 0, held = 0, lockout = 0, since = 1 << 30;
    bool armed = true, primed = false;
};
} // namespace contour
