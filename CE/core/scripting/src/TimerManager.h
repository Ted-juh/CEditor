#pragma once
//
// TimerManager — message-thread multiplexer for named script timers (Milestone: timer subsystem).
//
// Backs the panel API's startTimer(id, ms) / stopTimer(id) / onTimer events. Timers REPEAT by
// default (matches the timer-system design: a bare startTimer(id, ms) fires every ms until stopped).
// Scheduling is fixed-rate with drift compensation: missed fires are coalesced to a single fire and
// the schedule realigns.
//
// WHO TICKS IT. This class owns no thread and no event loop: the host does, and calls poll() from
// its message thread every tickMs while ticking is wanted. setTicker() tells the host when that is:
// it is called with true when the first timer starts and with false when the last one goes, as the
// old implementation started and stopped its own 5 ms message-thread timer. A host with a choc
// message loop runs a choc::messageloop::Timer for it; a test calls pollAt() with a clock it owns.
//
// THREADING: all methods run on the host's message thread, matching the ScriptRuntime threading
// contract. The fire callback is invoked from poll(), so on the same thread.
//
// Reentrancy: a fired callback may start/stop timers (including itself); the tick snapshots the due
// ids before firing, so mutation during firing is safe.
//
// See CE/web/src/CE_Application/docs/timer-system.md.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace conspire::scripting
{

class TimerManager final
{
public:
    /** Invoked (message thread) when a named timer fires. */
    using FireCallback = std::function<void (const std::string& id)>;
    /** Told whether poll() needs calling every tickMs from now on. */
    using Ticker = std::function<void (bool wanted)>;

    static constexpr int kMinIntervalMs = 5;   // practical message-thread floor
    static constexpr int tickMs         = 5;   // the poll resolution a host should tick at

    // No ticker call from the destructor: whatever ticks may already be gone.

    void setFireCallback (FireCallback cb) { onFire = std::move (cb); }

    void setTicker (Ticker t)
    {
        ticker = std::move (t);
        if (ticker && ticking) ticker (true);
    }

    /** Start, or reconfigure + restart, a timer. intervalMs is clamped to a minimum.
        Repeats by default; `once` fires a single time and removes itself. */
    void start (const std::string& id, int intervalMs, bool once = false)
    {
        const auto interval = static_cast<std::uint32_t> (std::max (kMinIntervalMs, intervalMs));
        const auto now = millisecondCounter();

        for (auto& t : timers)
        {
            if (t.id == id)
            {
                t.intervalMs = interval;
                t.nextDue = now + interval;
                t.once = once;
                ensureTicking();
                return;
            }
        }

        timers.push_back ({ id, interval, now + interval, once });
        ensureTicking();
    }

    void stop (const std::string& id)
    {
        for (int i = static_cast<int> (timers.size()); --i >= 0;)
            if (timers[static_cast<std::size_t> (i)].id == id)
                timers.erase (timers.begin() + i);

        if (timers.empty())
            stopTicking();
    }

    void stopAll()
    {
        timers.clear();
        stopTicking();
    }

    bool isTicking() const noexcept { return ticking; }
    bool isRunning (const std::string& id) const
    {
        return std::any_of (timers.begin(), timers.end(), [&] (const Entry& t) { return t.id == id; });
    }

    /** Fire every timer that is due now. */
    void poll() { pollAt (millisecondCounter()); }

    /** Fire every timer due at `now`, a reading of millisecondCounter() or of a clock a test owns
        (setClock). */
    void pollAt (std::uint32_t now)
    {
        // Snapshot the ids that are due BEFORE firing, so callbacks may safely mutate `timers`.
        std::vector<std::string> due;
        std::vector<std::string> finished;   // one-shots that just fired
        for (auto& t : timers)
        {
            if (now >= t.nextDue)
            {
                due.push_back (t.id);
                if (t.once)
                {
                    finished.push_back (t.id);
                    continue;
                }
                t.nextDue += t.intervalMs;             // fixed-rate advance
                if (now >= t.nextDue)                   // fell behind (missed fires) -> coalesce + realign
                    t.nextDue = now + t.intervalMs;
            }
        }

        // Remove finished one-shots BEFORE firing, so a callback restarting the same id wins.
        for (const auto& id : finished)
            stop (id);

        for (const auto& id : due)
            if (onFire)
                onFire (id);
    }

    /** The clock start() schedules against. Default: milliseconds of the steady clock, as 32 bits. */
    void setClock (std::function<std::uint32_t()> c) { clock = std::move (c); }

    std::uint32_t millisecondCounter() const
    {
        if (clock) return clock();
        using namespace std::chrono;
        return static_cast<std::uint32_t> (duration_cast<milliseconds> (steady_clock::now().time_since_epoch()).count());
    }

private:
    struct Entry { std::string id; std::uint32_t intervalMs; std::uint32_t nextDue; bool once = false; };

    void ensureTicking()
    {
        if (ticking) return;
        ticking = true;
        if (ticker) ticker (true);
    }

    void stopTicking()
    {
        if (! ticking) return;
        ticking = false;
        if (ticker) ticker (false);
    }

    std::vector<Entry> timers;
    FireCallback onFire;
    Ticker ticker;
    std::function<std::uint32_t()> clock;
    bool ticking = false;
};

} // namespace conspire::scripting
