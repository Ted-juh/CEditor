#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <span>

namespace probe
{
// One instance per plug-in. Only the current value crosses between the host and UI threads.
class Knob
{
public:
    static constexpr int initial = 64;
    static constexpr int controller = 74;
    using Message = std::array<std::uint8_t, 3>;
    using State = std::array<std::uint8_t, 5>;

    int value() const noexcept { return current.load (std::memory_order_relaxed); }

    bool set (double next) noexcept
    {
        if (! std::isfinite (next) || next < 0 || next > 127)
            return false;
        current.store (static_cast<int> (std::lround (next)), std::memory_order_relaxed);
        return true;
    }

    Message midi() const noexcept { return { 0xb0, controller, static_cast<std::uint8_t> (value()) }; }

    // Fixed bytes keep the file independent of compiler padding and byte order.
    State save() const noexcept { return { 'M', 'O', 'P', 1, static_cast<std::uint8_t> (value()) }; }

    bool restore (std::span<const std::uint8_t> bytes) noexcept
    {
        return bytes.size() == State{}.size() && bytes[0] == 'M' && bytes[1] == 'O'
            && bytes[2] == 'P' && bytes[3] == 1 && set (bytes[4]);
    }

private:
    static_assert (std::atomic<int>::is_always_lock_free);
    std::atomic<int> current { initial };
};
}
