#pragma once
#include <cstdint>

namespace conspire::perf
{
inline bool isMidiRelease (const std::uint8_t* data, int size) noexcept
{
    if (size != 3)
        return false;
    const auto type = data[0] & 0xf0;
    // Data bytes are read as seven bits, as cr::MidiEvent reads them.
    const auto first = data[1] & 0x7f, second = data[2] & 0x7f;
    return type == 0x80 || (type == 0x90 && second == 0)
        || (type == 0xb0 && (first == 120 || first == 123
            || ((first == 64 || first == 66 || first == 69) && second < 64)));
}
}
