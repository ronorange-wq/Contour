#pragma once
#include "Scene.h"

namespace contour
{
struct Transition
{
    bool sync = true;
    int ms = 0;                 // 0 = immediate
    double quarterNotes = 0.5;  // sync length in quarter notes (note divisions)
    int bars = 0;               // > 0 overrides quarterNotes
    double quarters (int num, int den) const { return bars > 0 ? bars * num * 4.0 / den : quarterNotes; }
};

// Sample clocked scene weights. Fixed size, so repeated interruptions never allocate or recurse.
class MorphClock
{
public:
    void snap (int slot)
    {
        target = slot; active = false; progress = 1; w.fill (0); w[(size_t) slot] = 1;
    }

    void recall (int slot, const Transition& t, double sampleRate, int num, int den)
    {
        slot = std::clamp (slot, 0, kNumSlots - 1);
        if (! t.sync && t.ms <= 0) { snap (slot); return; } // before any division
        if (slot == target) return;                         // already there or already heading there
        start = w; target = slot; active = true; progress = 0; done = 0; sync = t.sync;
        total = t.sync ? t.quarters (num, den) : (double) std::llround (t.ms * sampleRate / 1000.0);
        if (! (total > 0)) snap (slot);
    }

    // Weights that apply to the current sample.
    const Weights& current()
    {
        if (active)
        {
            progress = done / total;
            if (done >= total - 1.0e-9 * std::max (1.0, total)) snap (target);
            else
            {
                const double e = progress * progress * (3.0 - 2.0 * progress);
                for (size_t i = 0; i < kNumSlots; ++i)
                    w[i] = (float) (start[i] + ((i == (size_t) target ? 1.0 : 0.0) - start[i]) * e);
            }
        }
        return w;
    }

    void advance (double quarterNotesPerSample) { if (active) done += sync ? quarterNotesPerSample : 1.0; }

    int target = 0;
    bool active = false;
    double progress = 1;

private:
    Weights w { 1, 0, 0, 0, 0, 0, 0, 0 }, start {};
    double done = 0, total = 1;
    bool sync = false;
};
} // namespace contour
