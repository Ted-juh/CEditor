#pragma once
//
// cb/Uuid.h — random identifiers (RFC 9562 version 4), as text.
//
//   uuid()     "3f2b8c1e-9a4d-4e6f-8b2a-1c3d5e7f9a0b": 36 characters, lower-case, dashed.
//   uuidHex()  the same 32 hex digits with no dashes, for file names and keys.
//
// 122 random bits from a generator seeded once per thread by std::random_device; ids, not secrets.

#include <cstdint>
#include <random>
#include <string>

namespace cb
{

namespace detail
{
    inline std::string uuidDigits()
    {
        thread_local std::mt19937_64 generator = []
        {
            std::random_device device;
            std::seed_seq seed { device(), device(), device(), device(), device(), device(), device(), device() };
            return std::mt19937_64 (seed);
        }();

        std::uint8_t bytes[16];
        for (int i = 0; i < 16; i += 8)
        {
            const auto r = generator();
            for (int b = 0; b < 8; ++b)
                bytes[i + b] = static_cast<std::uint8_t> (r >> (8 * b));
        }
        bytes[6] = static_cast<std::uint8_t> ((bytes[6] & 0x0f) | 0x40);   // version 4
        bytes[8] = static_cast<std::uint8_t> ((bytes[8] & 0x3f) | 0x80);   // the RFC's variant

        static const char hex[] = "0123456789abcdef";
        std::string out;
        out.reserve (32);
        for (auto b : bytes)
        {
            out += hex[b >> 4];
            out += hex[b & 15];
        }
        return out;
    }
}

inline std::string uuidHex() { return detail::uuidDigits(); }

inline std::string uuid()
{
    const auto d = detail::uuidDigits();
    return d.substr (0, 8) + "-" + d.substr (8, 4) + "-" + d.substr (12, 4) + "-" + d.substr (16, 4) + "-" + d.substr (20);
}

} // namespace cb
