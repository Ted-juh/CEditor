#pragma once
#include <atomic>
#include <cstdint>

namespace probe
{
// The controller sends on the main thread. Hosts can return several earlier
// normalized values together on the audio thread, sometimes rounded to float.
// Keep one claim per edit, bounded in time even if the host never returns it.
class ControllerReturns
{
    struct Entry
    {
        std::atomic<double> value { -1 };
        std::atomic<int64_t> until {};
    };
    static constexpr unsigned capacity = 64;
    Entry recent[capacity];
    unsigned next = 0;
public:
    void sent (double normalized, int64_t now) noexcept
    {
        auto& e = recent[next++ % capacity];
        e.value.store (-1);
        e.until.store (now + 250);
        e.value.store (normalized);
    }

    bool consume (double value, int64_t now) noexcept
    {
        for (auto& e : recent)
        {
            auto sentValue = e.value.load();
            if (sentValue >= 0 && (sentValue == value || double (float (sentValue)) == value)
                && now <= e.until.load() && e.value.compare_exchange_strong (sentValue, -1))
                return true;
        }
        return false;
    }
};
}
