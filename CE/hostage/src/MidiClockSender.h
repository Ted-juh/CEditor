#pragma once

#include <cr/Midi.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <thread>
#include <utility>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <mmsystem.h>
 // Windows' RPC headers expose `small` as a legacy macro (see PluginWorkerJob.h).
 #ifdef small
  #undef small
 #endif
#endif

// MidiClockSender — sends the MIDI clock close to each message's own time, from a thread of its
// own.
//
// The engine works a block's clock messages out on the audio thread, each with the sample in the
// block it belongs at. Sending them there would put them all out when the block starts, a block's
// length apart from where they belong, and would make a call into the MIDI system from the audio
// thread. So the audio thread only notes each message and the time it is due in a queue of fixed
// size, and this thread sleeps to each one and sends it (as the old output's own thread did).
//
// How close. This thread sleeps until a message is due and the system wakes it when it likes:
// within a millisecond or so of the time asked (Windows is asked for that, see run()). While the
// queue is empty it looks again every millisecond, so a message that is due as soon as it is
// queued (the first of a block) can wait that long too. A tick therefore goes out up to one or
// two milliseconds after its time, never before it, and the MIDI system's own delay comes on top.
//
// When a block starts. The audio system calls for its blocks unevenly: late, and then two
// straight after one another. A caller that gives each block's length (every block, also one
// without messages) gets a clock free of that: while the blocks follow one another, a block
// starts where the one before ended and not at the moment of its call, at most one block's
// length ahead of the call. After a call that came later than that (a stall, or the first block
// after a pause) and after a Stop, the next block starts at its call again. A caller that gives
// no length has every block start at its call, with the calls' unevenness in the clock.
//
// Threads. push() is the audio thread's alone: it allocates nothing and waits for nothing, and
// what it keeps between blocks is its own. The queue has one writer (the audio thread) and one
// reader (the sender thread). finish(), and the destructor, are the main thread's, called once
// nothing can call push() any more.
//
// A full queue (the sender thread starved, or the port stuck) loses clock ticks rather than hold
// the audio thread up. The last few places are kept for Start, Stop, Continue and the song
// position, so a burst of ticks cannot push those out.

namespace conspire::host
{

class MidiClockSender final
{
public:
    /** Called on the sender thread with one message's bytes (one to three of them). */
    using Send = std::function<void (const std::uint8_t* bytes, std::size_t size)>;

    explicit MidiClockSender (Send sendMessage) : send (std::move (sendMessage))
    {
        thread = std::thread ([this] { run(); });
    }

    ~MidiClockSender() { finish(); }

    MidiClockSender (const MidiClockSender&) = delete;
    MidiClockSender& operator= (const MidiClockSender&) = delete;

    /** Audio thread: a block's clock messages, each at its sample in the block. `blockFrames` is
        the block's length: given for every block (one without messages too), the blocks are
        timed one after another; left at 0, each block is taken to start now. */
    void push (const cr::MidiEvents& messages, double sampleRate, int blockFrames = 0) noexcept
    {
        if (messages.empty() && blockFrames <= 0) return;
        const auto now = nowNanos();
        const auto nanosPerSample = sampleRate > 0.0 ? 1.0e9 / sampleRate : 0.0;
        const auto length = (std::int64_t) ((double) (blockFrames > 0 ? blockFrames : 0) * nanosPerSample);
        // On from the block before, if this call is not later than that (then it is a late call
        // or a stall, and the clock starts again from it). Not more than a block ahead of the
        // call either: a device that runs a little faster than this computer's clock would
        // otherwise carry the clock further and further behind.
        auto blockStart = now;
        if (length > 0 && following && blockEnd > now)
            blockStart = std::min (blockEnd, now + length);
        following = length > 0;
        blockEnd = blockStart + length;
        auto at = head.load (std::memory_order_relaxed);
        for (const auto event : messages)
        {
            if (event.size < 1 || event.size > 3) continue;       // nothing the clock sends
            // A Stop ends the run of blocks; a Start or Continue after it in this block does not.
            if (event.data[0] == 0xfc) following = false;
            else if (event.data[0] == 0xfa || event.data[0] == 0xfb) following = length > 0;
            const auto used = at - tail.load (std::memory_order_acquire);
            const bool tick = event.data[0] == 0xf8;
            if (used >= capacity || (tick && used >= capacity - keptForTransport))
            {
                lost.fetch_add (1, std::memory_order_relaxed);
                continue;
            }
            auto& entry = queue[(std::size_t) (at % capacity)];
            entry.due = blockStart + (std::int64_t) ((double) (event.time > 0 ? event.time : 0) * nanosPerSample);
            entry.size = (std::uint8_t) event.size;
            for (int i = 0; i < event.size; ++i) entry.bytes[(std::size_t) i] = event.data[i];
            head.store (++at, std::memory_order_release);
        }
    }

    /** Main thread, once the audio thread no longer has this sender: sends what is still waiting
        except the ticks (a Stop must still go out), and ends the thread. */
    void finish()
    {
        stopping.store (true);
        if (thread.joinable()) thread.join();
    }

    /** Messages a full queue lost, since the start. */
    std::uint32_t lostMessages() const noexcept { return lost.load (std::memory_order_relaxed); }

private:
    struct Entry
    {
        std::int64_t due = 0;                  // on the steady clock, in nanoseconds
        std::array<std::uint8_t, 3> bytes {};
        std::uint8_t size = 0;
    };

    static constexpr std::uint32_t capacity = 1024;          // a power of two: the counters wrap
    static constexpr std::uint32_t keptForTransport = 16;

    static std::int64_t nowNanos() noexcept
    {
        return std::chrono::duration_cast<std::chrono::nanoseconds> (
                   std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    void run()
    {
       #if defined (_WIN32)
        // Windows otherwise wakes a sleeping thread only every 15 ms or so, which is worse than
        // the block's own jitter. Ask for a millisecond while the clock is being sent.
        timeBeginPeriod (1);
       #endif
        for (;;)
        {
            const bool ending = stopping.load();
            const auto at = tail.load (std::memory_order_relaxed);
            if (at == head.load (std::memory_order_acquire))
            {
                if (ending) break;
                // Nothing waiting: look again shortly (the audio thread cannot wake this thread).
                std::this_thread::sleep_for (std::chrono::milliseconds (1));
                continue;
            }
            const auto& entry = queue[(std::size_t) (at % capacity)];
            if (! ending)
            {
                // In short sleeps, so finish() is not kept waiting for a long block's last tick.
                const auto wait = entry.due - nowNanos();
                if (wait > 0)
                {
                    std::this_thread::sleep_for (std::chrono::nanoseconds (std::min<std::int64_t> (wait, 2'000'000)));
                    continue;
                }
            }
            if (send && ! (ending && entry.bytes[0] == 0xf8))
                send (entry.bytes.data(), (std::size_t) entry.size);
            tail.store (at + 1, std::memory_order_release);
        }
       #if defined (_WIN32)
        timeEndPeriod (1);
       #endif
    }

    Send send;
    std::array<Entry, capacity> queue {};
    std::atomic<std::uint32_t> head { 0 }, tail { 0 };       // messages written and sent, ever
    std::atomic<std::uint32_t> lost { 0 };
    // push() only: where the last block ended, on the steady clock, and whether the next block
    // may go on from there.
    std::int64_t blockEnd = 0;
    bool following = false;
    std::atomic<bool> stopping { false };
    std::thread thread;
};

} // namespace conspire::host
