#pragma once
#include <cstdint>

namespace conspire::perf
{
inline bool isMidiRelease (const std::uint8_t* data, int size) noexcept
{
    if (size != 3)
        return false;
    const auto type = data[0] & 0xf0;
    return type == 0x80 || (type == 0x90 && data[2] == 0)
        || (type == 0xb0 && (data[1] == 120 || data[1] == 123
            || ((data[1] == 64 || data[1] == 66 || data[1] == 69) && data[2] < 64)));
}
}
