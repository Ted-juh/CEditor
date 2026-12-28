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

#pragma once

#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <string>
#include <string_view>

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

// Writes all of it; false when the other end has gone. Never raises SIGPIPE.
inline bool send (int fd, const std::string& bytes)
{
    std::size_t done = 0;
    while (done < bytes.size())
    {
        const auto n = ::send (fd, bytes.data() + done, bytes.size() - done, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        done += std::size_t (n);
    }
    return true;
}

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
