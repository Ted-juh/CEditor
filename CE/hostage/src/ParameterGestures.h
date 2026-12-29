#pragma once

#include <atomic>
#include <cstdint>
#include <vector>

namespace conspire::host
{
// A parameter alternates begin/end. Odd counts mean held, even counts released.
// A quick grab and release between two reads therefore survives as two edges.
// One producer per parameter (the editor, or CLAP's serialized process/flush).
class ParameterGestures
{
public:
    void prepare (std::size_t size)
    {
        edges = std::vector<std::atomic<std::uint32_t>> (size);
        read.assign (size, 0);
    }

    void mark (std::size_t index, bool begin) noexcept
    {
        if (index >= edges.size()) return;
        auto& count = edges[index];
        auto before = count.load (std::memory_order_relaxed);
        if (bool (before & 1u) != begin)
            count.store (before + 1, std::memory_order_release);
    }

    // The worker sees a grab before the proxy can hear about it. Protect the
    // first movement and a release that has not yet made it into an output slot.
    bool heldOrPending (std::size_t index) const noexcept
    {
        if (index >= edges.size()) return false;
        const auto count = edges[index].load (std::memory_order_acquire);
        return (count & 1u) != 0 || read[index] != count;
    }

    enum Edge { none, began, ended };

    // Single consumer. A full output block leaves unread edges for the next scan.
    Edge take (std::size_t index) noexcept
    {
        if (index >= edges.size() || read[index] == edges[index].load (std::memory_order_acquire))
            return none;
        return (++read[index] & 1u) ? began : ended;
    }

private:
    std::vector<std::atomic<std::uint32_t>> edges;
    std::vector<std::uint32_t> read;
};
}
