#pragma once

#include <atomic>
#include <cerrno>
#include <chrono>
#include <thread>

namespace cm::nativeMidi
{
// One deadline per event. A large dump may take minutes while still making
// progress. The caller holds the sequencer lock only inside writeOnce.
template<class Write>
int writeAlsaEvent (const std::atomic<bool>& cancelled, Write writeOnce,
                    std::chrono::milliseconds stallLimit = std::chrono::seconds (3))
{
    using Clock = std::chrono::steady_clock;
    const auto deadline = Clock::now() + stallLimit;
    while (! cancelled.load())
    {
        const int rc = writeOnce();
        if (rc != -EAGAIN) return rc;
        if (Clock::now() >= deadline) return -ETIMEDOUT;
        std::this_thread::sleep_for (std::chrono::milliseconds (1));
    }
    return -ECANCELED;
}
}
