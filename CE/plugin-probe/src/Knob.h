#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <span>

namespace probe
{
// Keep the recall generation and the 7-bit value in one atomic word. An edit
// already taken by process() cannot overwrite a newer project recall.
class Knob
{
public:
    static constexpr int initial = 64;
    static constexpr int controller = 74;
    using Message = std::array<std::uint8_t, 3>;
    using State = std::array<std::uint8_t, 5>;

    using Snapshot = std::uint32_t;
    Snapshot snapshot() const noexcept { return current.load(); }
    int value() const noexcept { return static_cast<int> (snapshot() & 127u); }

    bool applyEdit (Snapshot before, int next) noexcept
    {
        if (next < 0 || next > 127) return false;
        const auto after = (before & ~127u) | static_cast<Snapshot> (next);
        return current.compare_exchange_strong (before, after);
    }

    bool set (double next) noexcept
    {
        if (! std::isfinite (next) || next < 0 || next > 127)
            return false;
        return applyEdit (snapshot(), static_cast<int> (std::lround (next)));
    }

    Message midi() const noexcept { return { 0xb0, controller, static_cast<std::uint8_t> (value()) }; }

    // Fixed bytes keep the file independent of compiler padding and byte order.
    State save() const noexcept { return { 'M', 'O', 'P', 1, static_cast<std::uint8_t> (value()) }; }

    static bool valid (std::span<const std::uint8_t> bytes) noexcept
    {
        return bytes.size() == State{}.size() && bytes[0] == 'M' && bytes[1] == 'O'
            && bytes[2] == 'P' && bytes[3] == 1 && bytes[4] <= 127;
    }

    bool restore (std::span<const std::uint8_t> bytes) noexcept
    {
        if (!valid (bytes)) return false;
        // Only the main thread advances the generation.
        current.store (((snapshot() & ~127u) + 128u) | bytes[4]);
        return true;
    }

private:
    static_assert (std::atomic<Snapshot>::is_always_lock_free);
    std::atomic<Snapshot> current { initial };
};
}
