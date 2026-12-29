#pragma once

#include <cstddef>
#include <limits>

namespace conspire
{
// Status counters and display sizes have an int interface. Never wrap a large count negative.
inline int hostCount (std::size_t count) noexcept
{
    constexpr auto limit = (std::numeric_limits<int>::max)();
    return count > static_cast<std::size_t> (limit) ? limit : static_cast<int> (count);
}
}
