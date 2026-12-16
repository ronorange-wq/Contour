#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>

namespace contour
{
// Bounded single-producer single-consumer queue. A full queue drops the newest item.
template <typename T, size_t N>
class SpscQueue
{
    static_assert ((N & (N - 1)) == 0);
public:
    SpscQueue() : data (std::make_unique<std::array<T, N>>()) {}
    T* beginWrite()
    {
        const auto h = head.load (std::memory_order_relaxed);
        return h - tail.load (std::memory_order_acquire) >= N ? nullptr : &(*data)[h & (N - 1)];
    }
    void endWrite() { head.fetch_add (1, std::memory_order_release); }
    const T* beginRead()
    {
        const auto t = tail.load (std::memory_order_relaxed);
        return t == head.load (std::memory_order_acquire) ? nullptr : &(*data)[t & (N - 1)];
    }
    void endRead() { tail.fetch_add (1, std::memory_order_release); }
private:
    std::unique_ptr<std::array<T, N>> data;
    std::atomic<uint64_t> head { 0 }, tail { 0 };
};

// Latest-value handoff of immutable snapshots. Wait-free on both sides; writers are serialised by the caller.
template <typename T>
class TripleBuffer
{
public:
    TripleBuffer() : slots (std::make_unique<std::array<T, 3>>()) {}
    void write (const T& v)
    {
        (*slots)[(size_t) back] = v;
        back = middle.exchange (back | 4, std::memory_order_acq_rel) & 3;
    }
    const T* readIfNew()
    {
        if ((middle.load (std::memory_order_acquire) & 4) == 0) return nullptr;
        front = middle.exchange (front, std::memory_order_acq_rel) & 3;
        return &(*slots)[(size_t) front];
    }
private:
    std::unique_ptr<std::array<T, 3>> slots;
    std::atomic<int> middle { 1 };
    int back = 0, front = 2;
};

// Small trivially-copyable telemetry, written by the audio thread without waiting.
template <typename T>
class SeqLock
{
    static_assert (std::is_trivially_copyable_v<T> && sizeof (T) % 4 == 0);
    static constexpr size_t W = sizeof (T) / 4;
public:
    void write (const T& v)
    {
        std::array<uint32_t, W> raw; std::memcpy (raw.data(), &v, sizeof (T));
        const auto s = seq.load (std::memory_order_relaxed);
        seq.store (s + 1, std::memory_order_relaxed);
        std::atomic_thread_fence (std::memory_order_release);
        for (size_t i = 0; i < W; ++i) words[i].store (raw[i], std::memory_order_relaxed);
        seq.store (s + 2, std::memory_order_release);
    }
    bool read (T& out) const
    {
        std::array<uint32_t, W> raw;
        for (int attempt = 0; attempt < 8; ++attempt)
        {
            const auto a = seq.load (std::memory_order_acquire);
            for (size_t i = 0; i < W; ++i) raw[i] = words[i].load (std::memory_order_relaxed);
            std::atomic_thread_fence (std::memory_order_acquire);
            if ((a & 1) == 0 && a == seq.load (std::memory_order_relaxed)) { std::memcpy (static_cast<void*> (&out), raw.data(), sizeof (T)); return true; }
        }
        return false;
    }
private:
    std::array<std::atomic<uint32_t>, W> words {};
    std::atomic<uint32_t> seq { 0 };
};
} // namespace contour
