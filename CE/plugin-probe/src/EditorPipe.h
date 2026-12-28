// The messages between the plug-in and its editor helper (EditorLinux.cpp, EditorHelper.cpp), over
// a Unix socket pair: the helper's end is its standard input.
//
// A message is its length (4 bytes, little-endian, not counting itself), a type byte, and the
// type's fields: numbers little-endian, strings as a 4-byte length and their bytes.
//
//   plug-in to helper                         helper to plug-in
//   A parent u64, width u32, height u32       a plug u64         (the answer to A; 0: it failed)
//   V visible u8                              c name, arguments  (a page's call, arguments as JSON)
//   B name            (bind)                  f id u32, path     (a page of the plug-in's)
//   N url             (navigate)
//   H html            (setHTML)
//   E script          (evaluate)
//   R id u32, found u8, type, data   (the answer to f)
//   Q                 (quit; so does the socket closing)
//
// Neither end may wait on the other to write. The helper's one thread also reads, and runs the
// page: a socket that blocked it, with the plug-in blocked writing to it, would stop both. So the
// helper writes what the socket takes and keeps the rest for when it can take more (Outbox). The
// plug-in writes from a thread of its own (Writer), so the host's thread never waits on a helper,
// and closing the editor never waits longer than a tenth of a second for one that has stalled.

#pragma once

#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace probe::pipe
{
enum Type : char
{
    attach = 'A', visible = 'V', bind = 'B', navigate = 'N', html = 'H', evaluate = 'E', resource = 'R', quit = 'Q',
    attached = 'a', call = 'c', fetch = 'f'
};

constexpr std::uint32_t largest = 1u << 30;

struct Message
{
    char type = 0;
    std::string body;
    std::size_t at = 0;

    bool u32 (std::uint32_t& value)
    {
        if (body.size() - at < 4) return false;
        value = 0;
        for (int i = 0; i < 4; ++i) value |= std::uint32_t (std::uint8_t (body[at + i])) << (8 * i);
        at += 4;
        return true;
    }
    bool u64 (std::uint64_t& value)
    {
        std::uint32_t low, high;
        if (!u32 (low) || !u32 (high)) return false;
        value = low | (std::uint64_t (high) << 32);
        return true;
    }
    bool u8 (std::uint8_t& value)
    {
        if (at >= body.size()) return false;
        value = std::uint8_t (body[at++]);
        return true;
    }
    bool text (std::string& value)
    {
        std::uint32_t size;
        if (!u32 (size) || body.size() - at < size) return false;
        value.assign (body, at, size);
        at += size;
        return true;
    }
};

// One message, built: Out (pipe::evaluate).text (script).bytes
struct Out
{
    std::string bytes;
    explicit Out (char type) : bytes (4, '\0') { bytes += type; }
    Out& u32 (std::uint32_t value)
    {
        for (int i = 0; i < 4; ++i) bytes += char ((value >> (8 * i)) & 0xff);
        return *this;
    }
    Out& u64 (std::uint64_t value) { return u32 (std::uint32_t (value)).u32 (std::uint32_t (value >> 32)); }
    Out& u8 (std::uint8_t value) { bytes += char (value); return *this; }
    Out& text (std::string_view value)
    {
        u32 (std::uint32_t (value.size()));
        bytes.append (value);
        return *this;
    }
    // The whole message, its length in front.
    const std::string& framed()
    {
        const auto size = std::uint32_t (bytes.size() - 4);
        for (int i = 0; i < 4; ++i) bytes[i] = char ((size >> (8 * i)) & 0xff);
        return bytes;
    }
};

// Messages waiting to be written, and how far into the first one the socket has taken.
struct Outbox
{
    std::deque<std::string> queue;
    std::size_t offset = 0;
    std::size_t waiting = 0;   // bytes not yet written

    void add (std::string bytes)
    {
        waiting += bytes.size();
        queue.push_back (std::move (bytes));
    }
    bool empty() const { return queue.empty(); }

    // Writes what the socket takes now, without waiting; false when the other end has gone.
    // Never raises SIGPIPE.
    bool flush (int fd)
    {
        while (!queue.empty())
        {
            const auto& front = queue.front();
            const auto n = ::send (fd, front.data() + offset, front.size() - offset, MSG_NOSIGNAL | MSG_DONTWAIT);
            if (n < 0 && errno == EINTR) continue;
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return true;
            if (n <= 0) return false;
            offset += std::size_t (n);
            waiting -= std::size_t (n);
            if (offset == front.size())
            {
                queue.pop_front();
                offset = 0;
            }
        }
        return true;
    }
};

// A thread that writes to a socket, so that whoever sends never waits on the other end.
class Writer
{
public:
    explicit Writer (int socket) : fd (socket), thread ([this] { run(); }) {}
    ~Writer() { stop(); }

    // Queues a message; false once the socket has failed, or when the other end has stopped
    // reading with more than `largest` waiting.
    bool send (std::string bytes)
    {
        std::lock_guard guard (lock);
        if (failed || stopping || backlog + incoming.waiting + bytes.size() > largest) return false;
        incoming.add (std::move (bytes));
        wake.notify_one();
        return true;
    }

    // Returns within a tenth of a second, whatever the other end does; what has not gone, stays.
    void stop()
    {
        {
            std::lock_guard guard (lock);
            stopping = true;
            wake.notify_one();
        }
        if (thread.joinable()) thread.join();
    }

private:
    void run()
    {
        Outbox out;
        for (;;)
        {
            {
                std::unique_lock guard (lock);
                wake.wait (guard, [&] { return stopping || !incoming.empty() || !out.empty(); });
                if (stopping) return;
                while (!incoming.empty())
                {
                    out.add (std::move (incoming.queue.front()));
                    incoming.queue.pop_front();
                }
                incoming.waiting = 0;
                backlog = out.waiting;   // counted against the cap from the moment it leaves `incoming`
            }
            const bool ok = out.flush (fd);
            {
                std::lock_guard guard (lock);
                backlog = out.waiting;
            }
            if (!ok) break;
            if (!out.empty())
            {
                pollfd p { fd, POLLOUT, 0 };
                if (poll (&p, 1, 100) < 0 && errno != EINTR) break;
            }
        }
        std::lock_guard guard (lock);
        failed = true;
    }

    const int fd;
    std::mutex lock;
    std::condition_variable wake;
    Outbox incoming;
    std::size_t backlog = 0;   // taken by the thread, not yet written
    bool stopping = false, failed = false;
    std::thread thread;
};

// Bytes as they come, cut into messages.
struct In
{
    std::string buffer;

    // A whole message at the front, taken off; false when there is none yet, or (bad set) when
    // the bytes are not messages.
    bool next (Message& message, bool& bad)
    {
        if (buffer.size() < 4) return false;
        std::uint32_t size = 0;
        for (int i = 0; i < 4; ++i) size |= std::uint32_t (std::uint8_t (buffer[i])) << (8 * i);
        if (size == 0 || size > largest) { bad = true; return false; }
        if (buffer.size() - 4 < size) return false;
        message.type = buffer[4];
        message.body.assign (buffer, 5, size - 1);
        message.at = 0;
        buffer.erase (0, 4 + size);
        return true;
    }

    // Reads what there is (blocking when the socket does): false at the end or on an error.
    bool read (int fd)
    {
        char chunk[65536];
        for (;;)
        {
            const auto n = ::read (fd, chunk, sizeof chunk);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK);
            buffer.append (chunk, std::size_t (n));
            return true;
        }
    }
};
}
