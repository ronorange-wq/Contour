#include "Analysis.h"

AnalysisThread::AnalysisThread (contour::Engine& e, std::function<double()> r) : Thread ("Contour analysis"), engine (e), getRate (std::move (r)), shown (std::make_shared<Capture>()), window (size), buffer (size * 2)
{
    for (auto& h : history) h.assign (size, 0);
    for (int i = 0; i < size; ++i) window[(size_t) i] = 0.5f - 0.5f * (float) std::cos (2 * contour::kPi * i / size);
    while (engine.scope.beginRead() != nullptr) engine.scope.endRead(); // stale data from an earlier editor
    engine.analysisEnabled = true;
    startThread (Priority::low);
}
AnalysisThread::~AnalysisThread() { engine.analysisEnabled = false; stopThread (2000); }

void AnalysisThread::run()
{
    while (! threadShouldExit())
    {
        const double rate = getRate(); const size_t maxLen = (size_t) (rate * 2.05);
        while (const auto* c = engine.scope.beginRead())
        {
            int from = 0;
            for (int h = 0; h < c->numHits; ++h)
            {
                from = c->hits[(size_t) h]; capturing = true; changed = true;
                work.samples.clear(); work.samples.reserve (maxLen); work.rate = rate; ++work.serial;
            }
            if (capturing)
            {
                for (int i = from; i < c->size && work.samples.size() < maxLen; ++i) work.samples.push_back (c->raw[(size_t) i]);
                changed = true; if (work.samples.size() >= maxLen) capturing = false;
            }
            for (size_t i = 0; i < (size_t) c->size; ++i)
            {
                history[0][writePos] = c->pre[i]; history[1][writePos] = c->post[i]; history[2][writePos] = c->key[i];
                writePos = (writePos + 1) & (size - 1);
            }
            engine.scope.endRead();
        }
        if (changed) { auto copy = std::make_shared<const Capture> (work); const juce::ScopedLock l (lock); shown = std::move (copy); changed = false; }
        if (wantSpectra) computeSpectra();
        wait (33);
    }
}

void AnalysisThread::computeSpectra()
{
    const double rate = getRate(), top = std::min (20000.0, rate * 0.499);
    std::array<float, Spectra::points>* dst[] { &held.pre, &held.post, &held.key };
    for (size_t k = 0; k < 3; ++k)
    {
        for (size_t i = 0; i < (size_t) size; ++i) buffer[i] = history[k][(writePos + i) & (size - 1)] * window[i];
        std::fill (buffer.begin() + size, buffer.end(), 0.0f);
        fft.performFrequencyOnlyForwardTransform (buffer.data(), true);
        for (int p = 0; p < Spectra::points; ++p)
        {
            const auto binAt = [&] (double q) { return 20.0 * std::pow (1000.0, q / (Spectra::points - 1)) * size / rate; };
            const double centre = binAt (p), lo = binAt (p - 0.5), hi = binAt (p + 0.5);
            float m = 0;
            if (centre * rate / size <= top)
            {
                const int b = (int) centre; const float f = (float) (centre - b);
                m = buffer[(size_t) b] * (1 - f) + buffer[(size_t) b + 1] * f;
                for (int i = (int) std::ceil (lo); i <= (int) hi && i < size / 2; ++i) m = std::max (m, buffer[(size_t) i]);
            }
            const float db = juce::jmax (Spectra::floorDb, 20.0f * std::log10 (m * 4.0f / size + 1.0e-9f)); // 0 dB = full-scale sine
            auto& h = (*dst[k])[(size_t) p]; h = std::max (db, h - 1.3f);
        }
    }
    const juce::ScopedLock l (lock); shownSpectra = held;
}
