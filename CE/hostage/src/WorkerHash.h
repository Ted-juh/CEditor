#pragma once
//
// WorkerHash.h — two small helpers of the worker's files: the 64-bit hash the plug-in catalogue and the worker's files name things by.
// (ported: these were the old framework's own 64-bit string hash, which is not ours to copy;
// FNV-1a 64 now, as the library store's and the hardware claim lock's are. Everything named by it
// is a cache key, a lock name or a change stamp, so a different number costs one rescan.)

#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

namespace conspire::host
{

inline std::uint64_t workerHash64 (std::string_view text) noexcept
{
    std::uint64_t hash = 14695981039346656037ull;
    for (const auto c : text) { hash ^= static_cast<std::uint8_t> (c); hash *= 1099511628211ull; }
    return hash;
}

/** The hash in lower-case hex, no leading zeros. */
inline std::string workerHashHex (std::string_view text)
{
    char buffer[24];
    std::snprintf (buffer, sizeof (buffer), "%llx", static_cast<unsigned long long> (workerHash64 (text)));
    return buffer;
}

/** The first `count` characters of UTF-8 text, never half a character (the old string's
    substring (0, count) counted characters; a byte count could split one, and the JSON writer
    refuses text that is not whole UTF-8). */
inline std::string firstCharacters (std::string_view text, int count)
{
    if (count <= 0) return {};
    std::size_t at = 0;
    for (int n = 0; at < text.size() && n < count; ++n)
    {
        ++at;
        while (at < text.size() && (static_cast<unsigned char> (text[at]) & 0xc0) == 0x80) ++at;
    }
    return std::string (text.substr (0, at));
}

} // namespace conspire::host
