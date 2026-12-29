#pragma once
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <span>
#include <tuple>
#include <vector>

namespace conspire::perf
{
class TimedParameterBlock
{
public:
    struct Point { int parameter, offset; float value; int sequence; };
    static constexpr int detailedPoints = 512;

    // Prepare once when the isolated plug-in's parameter inventory is available.
    void prepare (std::size_t parameters)
    {
        points.resize (detailedPoints + parameters);
        overflowSlot.assign (parameters, -1);
        refresh = std::vector<std::atomic<bool>> (parameters);
    }

    // The proxy asks the active lane to resend its value, even when the
    // normal change threshold would suppress it. No replay after clip stop.
    void requestRefresh (int parameter) noexcept
    {
        if (static_cast<std::size_t> (parameter) < refresh.size())
            refresh[static_cast<std::size_t> (parameter)].store (true, std::memory_order_relaxed);
    }

    bool takeRefresh (int parameter) noexcept
    {
        if (static_cast<std::size_t> (parameter) >= refresh.size()) return false;
        auto& flag = refresh[static_cast<std::size_t> (parameter)];
        return flag.load (std::memory_order_relaxed) && flag.exchange (false, std::memory_order_relaxed);
    }

    void append (int parameter, int offset, float value) noexcept
    {
        if (parameter < 0 || static_cast<std::size_t> (parameter) >= overflowSlot.size()) return;

        const Point point {parameter, offset, value, sequence++};
        if (count < detailedPoints)
        {
            points[static_cast<std::size_t> (count++)] = point;
            return;
        }

        // Keep each destination's last overflow value. The detailed points still
        // play in order, and earlier intermediate overflow values can be skipped.
        auto& slot = overflowSlot[static_cast<std::size_t> (parameter)];
        if (slot < 0)
        {
            slot = count++;
            points[static_cast<std::size_t> (slot)] = point;
        }
        else if (point.offset >= points[static_cast<std::size_t> (slot)].offset)
            points[static_cast<std::size_t> (slot)] = point;
    }

    std::span<const Point> finish() noexcept
    {
        for (int i = detailedPoints; i < count; ++i)
            overflowSlot[static_cast<std::size_t> (points[static_cast<std::size_t> (i)].parameter)] = -1;
        std::sort (points.begin(), points.begin() + count, [] (const auto& a, const auto& b)
        {
            return std::tie (a.offset, a.sequence) < std::tie (b.offset, b.sequence);
        });
        const auto result = std::span<const Point> (points.data(), static_cast<std::size_t> (count));
        count = sequence = 0;
        return result;
    }

private:
    std::vector<std::atomic<bool>> refresh;
    std::vector<Point> points;
    std::vector<int> overflowSlot;
    int count = 0;
    int sequence = 0;
};
}
