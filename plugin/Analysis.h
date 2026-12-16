#pragma once
#include <juce_dsp/juce_dsp.h>
#include <contour/Engine.h>

struct Capture { std::vector<float> samples; double rate = 48000; uint32_t serial = 0; }; // raw input, index 0 = aligned hit

struct Spectra
{
    static constexpr int points = 480; static constexpr float floorDb = -100;
    std::array<float, points> pre, post, key;
    Spectra() { pre.fill (floorDb); post.fill (floorDb); key.fill (floorDb); }
};

// Drains the engine's scope queue away from the audio and message threads. Runs only while the editor is open.
class AnalysisThread final : public juce::Thread
{
public:
    AnalysisThread (contour::Engine&, std::function<double()> rate);
    ~AnalysisThread() override;
    std::shared_ptr<const Capture> capture() const { const juce::ScopedLock l (lock); return shown; }
    Spectra spectra() const { const juce::ScopedLock l (lock); return shownSpectra; }
    std::atomic<bool> wantSpectra { false };
private:
    void run() override;
    void computeSpectra();
    static constexpr int order = 12, size = 1 << order;
    contour::Engine& engine; std::function<double()> getRate;
    juce::CriticalSection lock; std::shared_ptr<const Capture> shown; Spectra shownSpectra;
    Capture work; bool capturing = false, changed = false;
    std::array<std::vector<float>, 3> history; size_t writePos = 0;
    juce::dsp::FFT fft { order }; std::vector<float> window, buffer; Spectra held;
};
