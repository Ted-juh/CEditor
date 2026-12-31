#pragma once

#include "NamedPipe.h"
#include "PluginWorkerProtocol.h"
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <mutex>

// Framed, duplex, message-thread control channel. Audio/MIDI never travels here. A single
// request/reply lock is deliberate: state and editor lifecycle are rare, ordered operations,
// while parameter automation uses the shared block data plane.
//
// ported: the pipe is ours (NamedPipe.h), made and named as the old one was so the existing
// worker connects to it; the frame is the same — a four-byte little-endian length, then the
// encoded message. The locks were the old framework's recursive critical sections; nothing here
// takes one while holding it, so they are plain mutexes now.

namespace conspire::host::plugin_worker
{

class PluginWorkerControlChannel
{
public:
    PluginWorkerControlChannel() = default;
    // Under close()'s locks, as any other close: the pipe is not freed under a transfer another
    // thread is still in.
    ~PluginWorkerControlChannel() { close(); }

    bool createHost (const std::string& pipeName, std::string& error)
    {
        close();
        error.clear();
        if (pipeName.empty() || ! pipe.createNewPipe (pipeName, true))
        {
            error = "could not create the plug-in worker control pipe";
            return false;
        }
        return true;
    }

    bool openWorker (const std::string& pipeName, std::string& error)
    {
        close();
        error.clear();
        if (pipeName.empty() || ! pipe.openExisting (pipeName))
        {
            error = "could not connect to the plug-in worker control pipe";
            return false;
        }
        return true;
    }

    void close()
    {
        // Both locks, so the pipe is not freed under a send or a receive another thread is in
        // the middle of: it waits for that transfer's own deadline.
        const std::scoped_lock lock (readLock, writeLock);
        pipe.close();
        resetReceiveState();
    }
    bool isOpen() const { return pipe.isOpen(); }

    bool send (const Message& message, int timeoutMs, std::string& error,
               const std::function<bool()>& cancelled = {})
    {
        const std::scoped_lock lock (writeLock);
        error.clear();
        const auto body = encode (message);
        if (body.empty())
        {
            error = "plug-in worker control message is too large";
            return false;
        }

        Bytes prefix;
        wire::put (prefix, static_cast<std::uint32_t> (body.size()), 4);
        const auto deadline = makeDeadline (timeoutMs);
        if (! writeFully (prefix.data(), static_cast<int> (prefix.size()),
                          timeoutMs, deadline, cancelled)
            || ! writeFully (body.data(), static_cast<int> (body.size()),
                             timeoutMs, deadline, cancelled))
        {
            error = "plug-in worker control write failed";
            return false;
        }
        return true;
    }

    DecodeResult receive (int timeoutMs, const std::function<bool()>& cancelled = {})
    {
        const std::scoped_lock lock (readLock);
        DecodeResult result;
        const auto deadline = makeDeadline (timeoutMs);
        if (pendingFrameBytes == 0
            && ! readFully (pendingPrefix.data(), static_cast<int> (pendingPrefix.size()),
                            pendingPrefixBytes, timeoutMs, deadline, cancelled))
        {
            result.error = "plug-in worker control read timed out or disconnected";
            return result;
        }

        if (pendingFrameBytes == 0)
        {
            pendingFrameBytes = static_cast<std::uint32_t> (
                wire::get (reinterpret_cast<const std::uint8_t*> (pendingPrefix.data()), 4));
            if (pendingFrameBytes < static_cast<std::uint32_t> (headerBytes)
                || pendingFrameBytes > static_cast<std::uint32_t> (headerBytes + maxPayloadBytes))
            {
                resetReceiveState();
                result.error = "plug-in worker control frame length is invalid";
                return result;
            }
            pendingBody.resize (pendingFrameBytes);
            pendingBodyBytes = 0;
        }

        if (! readFully (pendingBody.data(), static_cast<int> (pendingFrameBytes),
                         pendingBodyBytes, timeoutMs, deadline, cancelled))
        {
            // A polling deadline is not a framing boundary. Keep both prefix and body progress so
            // the next receive() resumes this exact frame instead of interpreting its remaining
            // state bytes as a fresh length prefix.
            result.error = "plug-in worker control frame is incomplete";
            return result;
        }

        result = decode (pendingBody);
        resetReceiveState();
        return result;
    }

private:
    static double makeDeadline (int timeoutMs) noexcept
    {
        return timeoutMs < 0 ? 0.0
                             : cb::counterMs() + timeoutMs;
    }

    static int remainingTimeout (int timeoutMs, double deadline) noexcept
    {
        if (timeoutMs < 0)
            return -1;
        return static_cast<int> (std::clamp (
            std::ceil (deadline - cb::counterMs()),
            0.0, static_cast<double> (std::numeric_limits<int>::max())));
    }

    bool readFully (void* destination, int bytes, int& received,
                    int timeoutMs, double deadline, const std::function<bool()>& cancelled)
    {
        auto* write = static_cast<std::byte*> (destination);
        while (received < bytes)
        {
            const auto remaining = remainingTimeout (timeoutMs, deadline);
            if (timeoutMs >= 0 && remaining <= 0)
                return false;

            // The Windows pipe has a 4 KiB kernel buffer. Asking an overlapped ReadFile
            // for an entire multi-megabyte state blob makes a short deadline all-or-nothing:
            // cancellation reports no partial progress. Matching the pipe quantum lets each
            // completed piece become resumable state before the polling deadline expires.
            const auto wanted = std::min (pipeTransferChunkBytes, bytes - received);
            // A reply may already be outstanding when audio declares failure.
            // Keep the original frame and deadline across short waits.
            const bool slice = cancelled && (remaining < 0 || remaining > 25);
            const auto chunk = pipe.read (write + received, wanted, slice ? 25 : remaining);
            if (chunk == 0 && slice && ! cancelled())
                continue;
            if (chunk <= 0)
                return false;
            received += chunk;
        }
        return true;
    }

    void resetReceiveState()
    {
        pendingPrefix.fill (std::byte {});
        pendingPrefixBytes = 0;
        pendingFrameBytes = 0;
        pendingBody.clear();
        pendingBodyBytes = 0;
    }

    bool writeFully (const void* source, int bytes, int timeoutMs, double deadline,
                     const std::function<bool()>& cancelled)
    {
        const auto* read = static_cast<const std::byte*> (source);
        int written = 0;
        while (written < bytes)
        {
            const auto remaining = remainingTimeout (timeoutMs, deadline);
            if (timeoutMs >= 0 && remaining <= 0)
                return false;

            const auto wanted = std::min (pipeTransferChunkBytes, bytes - written);
            const bool slice = cancelled && (remaining < 0 || remaining > 25);
            const auto chunk = pipe.write (read + written, wanted, slice ? 25 : remaining);
            if (chunk == 0 && slice && ! cancelled())
                continue;
            if (chunk <= 0)
                return false;
            written += chunk;
        }
        return true;
    }

    NamedPipe pipe;
    static constexpr int pipeTransferChunkBytes = 4096;
    std::mutex readLock;
    std::mutex writeLock;
    std::array<std::byte, sizeof (std::uint32_t)> pendingPrefix {};
    int pendingPrefixBytes = 0;
    std::uint32_t pendingFrameBytes = 0;
    Bytes pendingBody;
    int pendingBodyBytes = 0;
};

} // namespace conspire::host::plugin_worker
