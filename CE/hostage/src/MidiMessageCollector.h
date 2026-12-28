#pragma once
#include "HostTypes.h"
#include <cr/Midi.h>
#include <cm/MidiMessage.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>

// MidiMessageCollector — MIDI from the main thread and the MIDI inputs, handed to the audio
// thread a block at a time (ported: the old framework's collector, which the player owned; ours,
// written for what HoSTage asks of it: the player's callback and SilentRackClock take a block
// each, and admitExpectedAudio carries what is pending over a device switch).
//
// A message is stamped in seconds on cb::counterMs()'s clock (setTimeStamp, as hostNote does).
// A block takes everything queued: a message lands at the sample its stamp falls on within the
// block just ending, at the start when it is older than that, at the end when it is newer.
//
// Storage is fixed when the collector is made: kMaxEvents messages and kMaxBytes of bytes. A
// producer that finds it full drops the message and counts it (dropped()); nothing grows. The
// producers take a lock among themselves, held only for a copy into the fixed storage; the audio
// thread only tries that lock, and when a producer holds it the messages wait for the next block,
// so the audio thread never waits and never allocates.

namespace conspire::host
{
class MidiMessageCollector
{
public:
    static constexpr std::size_t kMaxEvents = 4096;
    static constexpr std::size_t kMaxBytes = 262144;

    MidiMessageCollector() : entries (kMaxEvents), bytes (kMaxBytes) {}

    /** Main thread, while no block is being taken: the rate stamps are turned into samples at.
        Drops whatever is queued. */
    void reset (double newSampleRate)
    {
        const std::scoped_lock lock (guard);
        sampleRate = newSampleRate > 0 ? newSampleRate : 44100.0;
        eventCount = 0;
        byteCount = 0;
    }

    /** Any thread but the audio thread. */
    void addMessageToQueue (const cm::MidiMessage& message)
    {
        const auto size = (std::size_t) std::max (0, (int) message.getRawDataSize());
        if (size == 0) return;
        const std::scoped_lock lock (guard);
        if (eventCount >= kMaxEvents || byteCount + size > kMaxBytes)
        {
            droppedCount.fetch_add (1, std::memory_order_relaxed);
            return;
        }
        entries[eventCount++] = { message.getTimeStamp(), (std::uint32_t) byteCount, (std::uint32_t) size };
        std::copy (message.getRawData(), message.getRawData() + size, bytes.begin() + (std::ptrdiff_t) byteCount);
        byteCount += size;
    }

    /** The audio thread: everything queued, into `out` (which is cleared first). */
    void removeNextBlockOfMessages (cr::MidiEvents& out, int numSamples)
    {
        out.clear();
        std::unique_lock lock (guard, std::try_to_lock);
        if (! lock.owns_lock()) return;   // a producer is copying in: these wait one block
        take (numSamples, [&out, this] (int at, const std::uint8_t* data, int size) {
            if (! out.add (at, data, size)) droppedCount.fetch_add (1, std::memory_order_relaxed);
        });
    }

    /** The main thread: the same, as a buffer of messages (with their stamps kept). */
    void removeNextBlockOfMessages (cm::MidiBuffer& out, int numSamples)
    {
        const std::scoped_lock lock (guard);
        take (numSamples, [&out, this] (int at, const std::uint8_t* data, int size) {
            out.addEvent (cm::MidiMessage (data, (std::size_t) size, stampOf (at)), at);
        });
    }

    /** What a block's event list needs to take everything one take() can hand over. */
    static cr::MidiEvents makeBlockEvents() { return cr::MidiEvents ((int) kMaxEvents, (int) kMaxBytes); }

    /** Messages dropped, since the collector was made: the storage was full, or the block's event
        list could not take them. */
    std::uint64_t dropped() const noexcept { return droppedCount.load (std::memory_order_relaxed); }

private:
    // Called with the lock held.
    template <typename Sink>
    void take (int numSamples, Sink&& sink)
    {
        numSamples = std::max (1, numSamples);
        const double now = cb::counterMs() / 1000.0;
        blockStart = now - numSamples / sampleRate;
        for (std::size_t i = 0; i < eventCount; ++i)
        {
            const auto& entry = entries[i];
            const auto at = std::clamp ((int) std::lround ((entry.time - blockStart) * sampleRate), 0, numSamples - 1);
            sink (at, bytes.data() + entry.offset, (int) entry.size);
        }
        eventCount = 0;
        byteCount = 0;
    }

    double stampOf (int sample) const { return blockStart + sample / sampleRate; }

    struct Entry { double time; std::uint32_t offset, size; };
    std::mutex guard;
    std::vector<Entry> entries;
    std::vector<std::uint8_t> bytes;
    std::size_t eventCount = 0, byteCount = 0;
    std::atomic<std::uint64_t> droppedCount { 0 };
    double sampleRate = 44100.0, blockStart = 0;
};
}
