#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace contour
{
constexpr double kPi = 3.14159265358979323846;

// Trapezoidal state variable filter (Simper). Stays stable while coefficients move.
struct Svf
{
    double ic1 = 0, ic2 = 0;
    void reset() { ic1 = ic2 = 0; }
    inline void tick (double v0, double g, double k, double& v1, double& v2)
    {
        const double a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2, v3 = v0 - ic2;
        v1 = a1 * ic1 + a2 * v3;
        v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0 * v1 - ic1; ic2 = 2.0 * v2 - ic2;
    }
    double lowpass (double x, double g, double k)  { double a, b; tick (x, g, k, a, b); return b; }
    double highpass (double x, double g, double k) { double a, b; tick (x, g, k, a, b); return x - k * a - b; }
    // amp4 = 10^(dB/40); ga = tan(pi f/fs) * sqrt(amp4). Q = 1/sqrt(2): monotonic, no resonance.
    double highShelf (double x, double ga, double amp4)
    {
        constexpr double k = 1.4142135623730951;
        double v1, v2; tick (x, ga, k, v1, v2);
        const double a2 = amp4 * amp4;
        return a2 * x + k * (1.0 - amp4) * amp4 * v1 + (1.0 - a2) * v2;
    }
};

inline double shelfMagnitude (double f, double fc, double gainDb) // analogue prototype, for drawing
{
    const double A = std::pow (10.0, gainDb / 40.0), w = f / fc, w2 = w * w, rA = std::sqrt (A) * 1.4142135623730951;
    const double nr = 1 - A * w2, ni = rA * w, dr = A - w2, di = rA * w;
    return A * std::sqrt ((nr * nr + ni * ni) / (dr * dr + di * di));
}

constexpr double kQ12 = 1.4142135623730951, kQ24a = 1.8477590650225735, kQ24b = 0.7653668647301796; // 1/Q

// One edge of the key filter. 12 and 24 dB paths both run so that slope changes crossfade.
struct KeyEdge
{
    Svf a, b, c;
    void reset() { a.reset(); b.reset(); c.reset(); }
    double process (double x, double g, bool high, const float* mix)
    {
        const double y12 = high ? a.highpass (x, g, kQ12) : a.lowpass (x, g, kQ12);
        double y24 = high ? b.highpass (x, g, kQ24a) : b.lowpass (x, g, kQ24a);
        y24 = high ? c.highpass (y24, g, kQ24b) : c.lowpass (y24, g, kQ24b);
        return mix[0] * x + mix[1] * y12 + mix[2] * y24;
    }
};

inline double butterworthMagnitude (double f, double fc, bool high, int slope)
{
    if (slope == 0) return 1.0;
    const double r = high ? fc / f : f / fc;
    return 1.0 / std::sqrt (1.0 + std::pow (r, slope == 2 ? 8.0 : 4.0));
}

// Linear-phase half-band FIR, length 4K-1, centre 2K-1.
class HalfbandDesign
{
public:
    explicit HalfbandDesign (int halfTaps, double attenuationDb) : K (halfTaps), even ((size_t) halfTaps * 2)
    {
        const int c = 2 * K - 1;
        const double beta = 0.1102 * (attenuationDb - 8.7);
        double sum = 0;
        for (int k = 0; k < 2 * K; ++k)
        {
            const double m = 2 * k - c, r = m / (c + 1.0);
            const double v = std::sin (kPi * m / 2) / (kPi * m) * bessel (beta * std::sqrt (1 - r * r)) / bessel (beta);
            even[(size_t) k] = (float) v; sum += v;
        }
        for (auto& v : even) v = (float) (v * 0.5 / sum);
    }
    const int K;
    std::vector<float> even;
private:
    static double bessel (double x)
    {
        double s = 1, t = 1;
        for (int i = 1; i < 60; ++i) { t *= (x / (2 * i)) * (x / (2 * i)); s += t; }
        return s;
    }
};

class HalfbandState
{
public:
    void prepare (const HalfbandDesign& d) { design = &d; n = d.K * 2; a.assign ((size_t) n * 2, 0); b.assign ((size_t) n * 2, 0); pos = 0; }
    void reset() { std::fill (a.begin(), a.end(), 0.0f); std::fill (b.begin(), b.end(), 0.0f); pos = 0; }

    void up (float x, float& e, float& o)
    {
        push (a, x); e = 2.0f * fir (a); o = a[(size_t) (pos + design->K - 1)];
    }
    float down (float e, float o)
    {
        push (a, e); b[(size_t) pos] = b[(size_t) (pos + n)] = o;
        return fir (a) + 0.5f * b[(size_t) (pos + design->K)];
    }
private:
    void push (std::vector<float>& v, float x)
    {
        pos = pos == 0 ? n - 1 : pos - 1;
        v[(size_t) pos] = v[(size_t) (pos + n)] = x;
    }
    float fir (const std::vector<float>& v) const
    {
        const float* p = v.data() + pos; const float* h = design->even.data();
        float s[4] {}; int i = 0;
        for (; i + 4 <= n; i += 4) for (int j = 0; j < 4; ++j) s[j] += p[i + j] * h[i + j];
        float r = s[0] + s[1] + s[2] + s[3];
        for (; i < n; ++i) r += p[i] * h[i];
        return r;
    }
    const HalfbandDesign* design = nullptr;
    std::vector<float> a, b;
    int n = 0, pos = 0;
};
} // namespace contour
