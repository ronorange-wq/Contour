#include "Engine.h"

namespace contour
{
static inline float sanitise (float v) { return std::isfinite (v) ? std::clamp (v, -1000.0f, 1000.0f) : 0.0f; }

void Engine::prepare (double sampleRate)
{
    fs = std::clamp (sampleRate, 8000.0, 768000.0);
    maxLook = (int) std::llround (10.0 * fs / 1000.0);
    size_t n = 1; while (n < (size_t) latency() + 8) n <<= 1;
    mask = n - 1;
    for (auto& r : mainRing) r.assign (n, 0);
    for (auto& r : keyRing) r.assign (n, 0);
    hitRing.assign (n, 0); weightRing.assign (n, Weights {});
    smoothLen = (int) (0.010 * fs); fadeLen = (int) (0.005 * fs);
    warmLen = latency() + (int) (0.020 * fs); xfadeLen = (int) (0.010 * fs);
    for (int i = 0; i < 4; ++i) stages[(size_t) i].prepare (fs, i);
    detector.prepare (fs);
    reset();
}

void Engine::reset()
{
    for (auto& r : mainRing) std::fill (r.begin(), r.end(), 0.0f);
    for (auto& r : keyRing) std::fill (r.begin(), r.end(), 0.0f);
    std::fill (hitRing.begin(), hitRing.end(), (uint8_t) 0);
    for (auto& s : stages) s.reset();
    detector.reset();
    pos = 0; opened = false; rampLen = 0; chunkFill = 0; chunk.numHits = 0; numLoggedHits = 0; nextMode = -1;
    globalsPrimed = false; tele = {};
    for (auto& s : slots) s.lastUsed = -((int64_t) 1 << 40);
    snapTo (clock.target);
    tele.weights = clock.current(); tele.target = clock.target; telemetry.write (tele);
}

void Engine::snapTo (int slot)
{
    pullCurves();
    clock.snap (std::clamp (slot, 0, kNumSlots - 1));
    std::fill (weightRing.begin(), weightRing.end(), clock.current());
    for (auto& s : slots) { s.cur = s.goal; s.left = 0; s.fadeLeft = 0; }
    pullCurves();
    for (auto& s : slots) s.fadeLeft = 0;
    inputPrimed = false;
    c0 = c1 = controlAt (pos - controlDelay());
}

void Engine::setGlobals (const GlobalSettings& g)
{
    globals = g;
    const int newLook = std::min (maxLook, (int) std::llround (std::clamp (g.lookaheadMs, 0, 10) * fs / 1000.0));
    if (newLook > look) // a hit that is now inside the window still gets a ramp
        for (int64_t t = pos - controlDelay() + 1 + look; t < pos - controlDelay() + 1 + newLook; ++t)
            if (t >= 0 && t < pos && hitRing[(size_t) t & mask])
            {
                rampStart = pos - controlDelay(); rampLen = (int) (t - rampStart); rampAmp = c1.gateAmp; rampDb = c1.shelfDb;
                break;
            }
    look = newLook;

    const float m = g.masterMute ? 0.0f : (float) dbToAmp (finiteClamp (g.masterDb, -60, 12, 0));
    const int os = std::clamp (g.oversampling, 0, 3);
    if (! globalsPrimed)
    {
        master.jump (m); bypass.jump (g.bypass ? 1.0f : 0.0f); mode = os;
        for (int i = 0; i < 4; ++i) monitorMix[(size_t) i].jump (i == (int) g.monitor ? 1.0f : 0.0f);
        globalsPrimed = true;
        return;
    }
    master.set (m, 2 * smoothLen); bypass.set (g.bypass ? 1.0f : 0.0f, smoothLen);
    for (int i = 0; i < 4; ++i) monitorMix[(size_t) i].set (i == (int) g.monitor ? 1.0f : 0.0f, smoothLen);
    if (nextMode < 0 && os != mode) { nextMode = os; switchPos = 0; stages[(size_t) os].reset(); }
}

void Engine::setScene (int i, const SceneSettings& settings)
{
    auto& s = slots[(size_t) i];
    const auto v = toScalars (settings, fs);
    if (s.everSet && v == s.goal) return;
    s.goal = v;
    if (! s.everSet || pos - s.lastUsed > latency()) { s.cur = v; s.left = 0; s.everSet = true; }
    else
    {
        s.left = smoothLen;
        for (size_t k = 0; k < kNumScalars; ++k) s.step[k] = (v[k] - s.cur[k]) / (float) smoothLen;
    }
    inputPrimed = false;
}

void Engine::pullCurves()
{
    if (pending == nullptr) pending = mailbox.readIfNew();
    if (pending == nullptr) return;
    bool waiting = false;
    for (size_t i = 0; i < kNumSlots; ++i)
    {
        auto& s = slots[i];
        if (s.revision == pending->revision[i]) continue;
        if (s.fadeLeft > 0) { waiting = true; continue; } // finish the running 5 ms edit fade first
        s.old = s.now; s.now = pending->curves[i]; s.revision = pending->revision[i];
        s.fadeLeft = pos - s.lastUsed > latency() ? 0 : fadeLen;
    }
    if (! waiting) pending = nullptr;
}

Control Engine::controlAt (int64_t tau)
{
    if (tau >= 0)
    {
        if (look > 0 && tau + look < pos + 1 && hitRing[(size_t) (tau + look) & mask])
        {
            rampStart = tau; rampLen = look; rampAmp = c1.gateAmp; rampDb = c1.shelfDb;
        }
        auto& flag = hitRing[(size_t) tau & mask];
        if (flag) { flag = 0; hitAt = tau; opened = true; }
    }
    const double ms = opened ? (double) (tau - hitAt) * 1000.0 / fs : kMaxCurveMs * 2;
    const bool ramping = rampLen > 0 && tau < rampStart + rampLen;
    const auto& w = weightRing[(size_t) tau & mask];

    GateMix gate; double db = 0, logHz = 0, gate0 = 0, db0 = 0; GateMix start;
    for (size_t i = 0; i < kNumSlots; ++i)
    {
        if (w[i] == 0.0f) continue;
        auto& s = slots[i];
        const auto eval = [&s, this] (double t, bool shelf)
        {
            const double n = (shelf ? s.now.shelf : s.now.gate).closureAt (t);
            if (s.fadeLeft <= 0) return n;
            const double o = (shelf ? s.old.shelf : s.old.gate).closureAt (t);
            return n + (o - n) * s.fadeLeft / fadeLen;
        };
        const double shelfGain = (double) w[i] * s.cur[sShelfRange] * s.cur[sShelfOn];
        const auto idle = [&s, this] { const double n = s.now.gate.idleClosure(); return s.fadeLeft <= 0 ? n : n + (s.old.gate.idleClosure() - n) * s.fadeLeft / fadeLen; };
        gate.add (w[i], opened ? eval (ms, false) : idle(), s.cur[sGateRange], s.cur[sGateMute]);
        db += shelfGain * eval (ms, true);
        logHz += (double) w[i] * s.cur[sShelfLogHz];
        if (ramping) { start.add (w[i], eval (0, false), s.cur[sGateRange], s.cur[sGateMute]); db0 += shelfGain * eval (0, true); }
    }
    Control c { gate.amp(), db, logHz };
    if (ramping)
    {
        const double p = (double) (tau - rampStart) / rampLen, e = p * p * (3 - 2 * p);
        gate0 = start.amp();
        c.gateAmp = rampAmp + (gate0 - rampAmp) * e;
        c.shelfDb = rampDb + (db0 - rampDb) * e;
    }
    return c;
}

void Engine::process (float* const* main, int channels, const float* const* key, int keyChannels, int numSamples,
                      const SlotEvent* events, int numEvents)
{
    channels = std::clamp (channels, 1, 2);
    pullCurves();
    const double quartersPerSample = std::clamp (std::isfinite (globals.bpm) ? globals.bpm : 120.0, 1.0, 999.0) / 60.0 / fs;
    const bool analyse = analysisEnabled.load (std::memory_order_relaxed);
    int ev = 0;

    for (int n = 0; n < numSamples; ++n)
    {
        for (; ev < numEvents && events[ev].offset <= n; ++ev)
            clock.recall (events[ev].slot, globals.transition, fs, globals.meterNum, globals.meterDen);

        const size_t at = (size_t) pos & mask;
        const auto& w = clock.current();
        weightRing[at] = w;

        bool smoothing = false;
        std::array<const Scalars*, kNumSlots> cur;
        for (size_t i = 0; i < kNumSlots; ++i)
        {
            auto& s = slots[i];
            cur[i] = &s.cur;
            if (w[i] > 0) s.lastUsed = pos;
            if (s.fadeLeft > 0) --s.fadeLeft;
            if (s.left > 0)
            {
                smoothing = true;
                if (--s.left == 0) s.cur = s.goal;
                else for (size_t k = 0; k < kNumScalars; ++k) s.cur[k] += s.step[k];
            }
        }
        if (! inputPrimed || smoothing || clock.active || w != inputW)
        {
            inputMix.fill (0);
            for (size_t i = 0; i < kNumSlots; ++i)
                if (w[i] != 0) for (size_t k = 0; k < kNumScalars; ++k) inputMix[k] += w[i] * (*cur[i])[k];
            inputW = w; inputPrimed = true;
            detector.set (inputMix);
        }
        clock.advance (quartersPerSample);

        float x[2] {}, k[2] {}, kf[2] {};
        for (int c = 0; c < channels; ++c) mainRing[c][at] = x[c] = sanitise (main[c][n]);
        int kc = channels;
        if (globals.externalKey) { kc = key != nullptr ? std::clamp (keyChannels, 0, 2) : 0; for (int c = 0; c < kc; ++c) k[c] = sanitise (key[c][n]); }
        else { k[0] = x[0]; k[1] = x[1]; }
        const bool hit = kc > 0 ? detector.process (k, kc, kf) : false;
        if (kc == 1) kf[1] = kf[0];
        keyRing[0][at] = kf[0]; keyRing[1][at] = kf[1];
        hitRing[at] = hit ? 1 : 0;
        if (hit) { ++tele.hitCount; if (numLoggedHits < (int) hitLog.size()) hitLog[(size_t) numLoggedHits++] = pos; }

        c0 = c1;
        c1 = controlAt (pos - controlDelay() + 1);

        float in[2] {}, y[2] {}, tap[2] {}, dry[2] {}, km[2] {};
        for (int c = 0; c < channels; ++c)
        {
            in[c]  = mainRing[c][(size_t) (pos - maxLook) & mask];
            dry[c] = mainRing[c][(size_t) (pos - latency()) & mask];
            km[c]  = keyRing[c][(size_t) (pos - latency()) & mask];
        }
        const StageMix mix { monitorMix[0].next(), monitorMix[1].next(), monitorMix[3].next() };
        const float keyMix = monitorMix[2].next(), trim = master.next(), byp = bypass.next();
        stages[(size_t) mode].process (in, y, analyse ? tap : nullptr, channels, c0, c1, mix);
        if (nextMode >= 0) // warm the new path, then crossfade into it
        {
            float y2[2] {}, tap2[2] {};
            stages[(size_t) nextMode].process (in, y2, analyse ? tap2 : nullptr, channels, c0, c1, mix);
            const float f = std::clamp ((float) (switchPos - warmLen) / (float) xfadeLen, 0.0f, 1.0f);
            for (int c = 0; c < channels; ++c) { y[c] += (y2[c] - y[c]) * f; tap[c] += (tap2[c] - tap[c]) * f; }
            if (++switchPos > warmLen + xfadeLen) { mode = nextMode; nextMode = -1; }
        }
        for (int c = 0; c < channels; ++c)
        {
            const float wet = (y[c] + keyMix * km[c]) * trim;
            main[c][n] = byp <= 0.0f ? wet : byp >= 1.0f ? dry[c] : wet + (dry[c] - wet) * byp;
        }

        if (analyse)
        {
            const auto mono = [channels] (const float* v) { return channels == 2 ? 0.5f * (v[0] + v[1]) : v[0]; };
            const auto f = (size_t) chunkFill;
            if (chunkFill == 0) { chunk.position = pos; chunk.numHits = 0; }
            chunk.raw[f] = mono (x); chunk.pre[f] = mono (dry); chunk.post[f] = mono (tap); chunk.key[f] = kc == 2 ? 0.5f * (kf[0] + kf[1]) : kf[0];
            if (hit && chunk.numHits < 4) chunk.hits[(size_t) chunk.numHits++] = (int16_t) chunkFill;
            if (++chunkFill == ScopeChunk::size)
            {
                if (auto* q = scope.beginWrite()) { *q = chunk; scope.endWrite(); }
                chunkFill = 0;
            }
        }
        else chunkFill = 0;
        ++pos;
    }

    tele.weights = weightRing[(size_t) std::max<int64_t> (0, pos - controlDelay()) & mask];
    tele.gateAmp = (float) c0.gateAmp; tele.shelfDb = (float) c0.shelfDb;
    tele.progress = (float) clock.progress; tele.target = clock.target;
    tele.morphing = tele.weights[(size_t) clock.target] != 1.0f;
    tele.hitMs = opened ? (float) ((double) (pos - controlDelay() - hitAt) * 1000.0 / fs) : -1.0f;
    tele.latency = (uint32_t) latency();
    telemetry.write (tele);
}
} // namespace contour
