#pragma once
#include "PluginWorkerSharedMemory.h"

// macOS has no Linux futex. Wake-ups use non-blocking FIFOs in a private directory;
// audio stays in the existing shared-memory layout. A full FIFO already means wake pending.
// No allocation, lock, retry loop or blocking write occurs on the host audio thread.
#if JUCE_MAC
#include <cmath>
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace conspire::host::plugin_worker::macTransport
{
inline bool signal (int fd) noexcept
{
    const char byte = 1;
    const auto result = ::write (fd, &byte, 1);
    return result == 1 || (result < 0 && (errno == EAGAIN || errno == EWOULDBLOCK));
}

inline WaitResult wait (int fd, int timeoutMs) noexcept
{
    if (fd < 0) return WaitResult::failed;
    const auto deadline = juce::Time::getMillisecondCounterHiRes() + juce::jmax (0, timeoutMs);
    for (;;)
    {
        pollfd event { fd, POLLIN, 0 };
        const auto remaining = timeoutMs < 0 ? -1 : juce::jmax (0, static_cast<int> (
            std::ceil (deadline - juce::Time::getMillisecondCounterHiRes())));
        const auto result = ::poll (&event, 1, remaining);
        if (result == 0) return WaitResult::timedOut;
        if (result < 0)
        {
            if (errno == EINTR) continue;
            return WaitResult::failed;
        }
        if ((event.revents & POLLIN) == 0) return WaitResult::failed;
        char pending[4096];
        const auto count = ::read (fd, pending, sizeof (pending));
        if (count > 0) return WaitResult::signalled;
        if (count < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        return WaitResult::failed;
    }
}
}
#endif
