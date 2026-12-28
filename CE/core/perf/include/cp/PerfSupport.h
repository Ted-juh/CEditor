// cp/PerfSupport.h — the small things the performance code took from the old framework, ours.
//
//   clampTo, isPositiveAndBelow, roundToInt, approximatelyEqual   numbers, the old argument order
//   SpinLock (ScopedLockType, ScopedTryLockType)                 a lock the audio thread only tries
//   IndexFifo                                                    a single-reader, single-writer ring
//                                                                of indices (what AbstractFifo was)
//   Random                                                       a seeded generator, the classic
//                                                                48-bit linear congruential one
//   ScopeGuard, hash64                                           a deferred call; a string's hash

#pragma once

#include "PerfMidi.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <string_view>
#include <thread>
#include <utility>

namespace conspire::perf
{

/** `v` held to [lo, hi]; the old order of arguments, and no assertion when hi < lo. */
template <typename T>
constexpr T clampTo (T lo, T hi, T v) noexcept { return v < lo ? lo : (hi < v ? hi : v); }

template <typename T, typename U>
constexpr bool isPositiveAndBelow (T value, U upper) noexcept
{
    return value >= T {} && value < static_cast<T> (upper);
}

/** Nearest integer, a tie to the even one (the rounding the old helper did). */
inline int roundToInt (double v) noexcept { return static_cast<int> (std::nearbyint (v)); }
inline int roundToInt (float v) noexcept  { return static_cast<int> (std::nearbyint (v)); }

inline bool approximatelyEqual (float a, float b) noexcept
{
    const auto diff = std::abs (a - b);
    return diff <= std::numeric_limits<float>::min()
        || diff <= std::numeric_limits<float>::epsilon() * std::max (std::abs (a), std::abs (b));
}

/** The 31-multiplier string hash (h = 31 h + c over the characters, wrapping at 32 bits): what
    seeds a lane's and a clip's deterministic rolls, so it must never change. Ids are ASCII. */
inline int hashCode (std::string_view text) noexcept
{
    std::uint32_t h = 0;
    for (const unsigned char c : text) h = 31u * h + c;
    return static_cast<int> (h);
}

/** FNV-1a, 64 bits. */
inline std::int64_t hash64 (std::string_view text) noexcept
{
    std::uint64_t h = 1469598103934665603ull;
    for (const unsigned char c : text) { h ^= c; h *= 1099511628211ull; }
    return static_cast<std::int64_t> (h);
}

class SpinLock
{
public:
    void enter() const noexcept
    {
        for (int spins = 0; ! tryEnter(); ++spins)
            if (spins > 64) std::this_thread::yield();
    }
    bool tryEnter() const noexcept { return ! flag.test_and_set (std::memory_order_acquire); }
    void exit() const noexcept     { flag.clear (std::memory_order_release); }

    class ScopedLockType
    {
    public:
        explicit ScopedLockType (const SpinLock& l) noexcept : lock (l) { lock.enter(); }
        ~ScopedLockType() { lock.exit(); }
        ScopedLockType (const ScopedLockType&) = delete;
        ScopedLockType& operator= (const ScopedLockType&) = delete;
    private:
        const SpinLock& lock;
    };

    class ScopedTryLockType
    {
    public:
        explicit ScopedTryLockType (const SpinLock& l) noexcept : lock (l), locked (l.tryEnter()) {}
        ~ScopedTryLockType() { if (locked) lock.exit(); }
        bool isLocked() const noexcept { return locked; }
        ScopedTryLockType (const ScopedTryLockType&) = delete;
        ScopedTryLockType& operator= (const ScopedTryLockType&) = delete;
    private:
        const SpinLock& lock;
        bool locked;
    };

private:
    mutable std::atomic_flag flag = ATOMIC_FLAG_INIT;
};

/** The index bookkeeping of a ring of `capacity` slots for one writer and one reader; the slots
    themselves are the owner's array. It holds at most capacity - 1 items. write(n) and read(n)
    hand out up to two runs of indices (the second when the run wraps), and commit them when the
    returned object goes out of scope. */
class IndexFifo
{
public:
    explicit IndexFifo (int capacityToUse) noexcept : capacity (std::max (1, capacityToUse)) {}

    int getTotalSize() const noexcept { return capacity; }
    int getNumReady() const noexcept
    {
        const auto w = writePos.load (std::memory_order_acquire), r = readPos.load (std::memory_order_acquire);
        return w >= r ? w - r : capacity - (r - w);
    }
    int getFreeSpace() const noexcept { return capacity - getNumReady() - 1; }
    void reset() noexcept { writePos.store (0); readPos.store (0); }

    struct Scope
    {
        int startIndex1 = 0, blockSize1 = 0, startIndex2 = 0, blockSize2 = 0;

        template <typename Fn>
        void forEach (Fn&& fn) const
        {
            for (int i = startIndex1; i < startIndex1 + blockSize1; ++i) fn (i);
            for (int i = startIndex2; i < startIndex2 + blockSize2; ++i) fn (i);
        }

        Scope (IndexFifo* f, bool w, int n) noexcept : fifo (f), writing (w)
        {
            const int position = (writing ? fifo->writePos : fifo->readPos).load (std::memory_order_relaxed);
            const int available = writing ? fifo->getFreeSpace() : fifo->getNumReady();
            n = std::clamp (n, 0, std::max (0, available));
            startIndex1 = position;
            blockSize1 = std::min (n, fifo->capacity - position);
            startIndex2 = 0;
            blockSize2 = n - blockSize1;
        }
        ~Scope()
        {
            if (fifo == nullptr) return;
            auto& pos = writing ? fifo->writePos : fifo->readPos;
            auto next = pos.load (std::memory_order_relaxed) + blockSize1 + blockSize2;
            if (next >= fifo->capacity) next -= fifo->capacity;
            pos.store (next, std::memory_order_release);
        }
        Scope (Scope&& other) noexcept
            : startIndex1 (other.startIndex1), blockSize1 (other.blockSize1), startIndex2 (other.startIndex2),
              blockSize2 (other.blockSize2), fifo (std::exchange (other.fifo, nullptr)), writing (other.writing) {}
        Scope (const Scope&) = delete;
        Scope& operator= (const Scope&) = delete;
        Scope& operator= (Scope&&) = delete;

    private:
        IndexFifo* fifo;
        bool writing;
    };

    Scope write (int numToWrite) noexcept { return Scope (this, true, numToWrite); }
    Scope read (int numToRead) noexcept   { return Scope (this, false, numToRead); }

private:
    const int capacity;
    std::atomic<int> writePos { 0 }, readPos { 0 };
};

/** A seeded generator: the 48-bit linear congruential recurrence (multiplier 0x5DEECE66D,
    increment 11), taking the top 32 bits. The same seed gives the same run on every machine. */
class Random
{
public:
    explicit Random (std::int64_t seedValue = 1) noexcept : seed (seedValue) {}
    void setSeed (std::int64_t newSeed) noexcept { seed = newSeed; }

    int nextInt() noexcept
    {
        seed = (std::int64_t) (((std::uint64_t) seed * 0x5deece66dull + 11) & 0xffffffffffffull);
        return (int) (std::uint32_t) (seed >> 16);
    }
    int nextInt (int maxValue) noexcept
    {
        return maxValue > 0 ? (int) (((std::uint64_t) (std::uint32_t) nextInt() * (std::uint64_t) maxValue) >> 32) : 0;
    }
    float nextFloat() noexcept   { return (float) ((std::uint32_t) nextInt() / (std::numeric_limits<std::uint32_t>::max() + 1.0)); }
    double nextDouble() noexcept { return (std::uint32_t) nextInt() / (std::numeric_limits<std::uint32_t>::max() + 1.0); }
    bool nextBool() noexcept     { return (nextInt() & 0x40000000) != 0; }

private:
    std::int64_t seed;
};

/** Calls `fn` when it goes out of scope; holds the callable itself, so it never allocates. */
template <typename Fn>
class ScopeGuard
{
public:
    ScopeGuard (Fn fn) : onExit (std::move (fn)) {}
    ~ScopeGuard() { onExit(); }
    ScopeGuard (const ScopeGuard&) = delete;
    ScopeGuard& operator= (const ScopeGuard&) = delete;
private:
    Fn onExit;
};

} // namespace conspire::perf
