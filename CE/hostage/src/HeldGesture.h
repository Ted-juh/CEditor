#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace conspire::host
{
// The explicit samples at either end retain their microtiming. Fill just
// the intervening steps, visiting each at most once even on a long hold.
template<class Write>
void fillHeldSteps (double start, double end, int count, Write write)
{
    if (count <= 0 || end <= start) return;
    const auto first = std::llround (start) + 1;
    const auto limit = std::min (std::llround (end), first + count);
    for (auto step = first; step < limit; ++step)
        write (static_cast<int> ((step % count + count) % count));
}
}
