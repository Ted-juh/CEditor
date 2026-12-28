#pragma once
#include "HostTypes.h"
#include <cr/Midi.h>
#include <cm/MidiMessage.h>
#include <algorithm>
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
// Bytes are kept in one flat pool, so the audio thread frees nothing; it takes a plain lock,
// held only while the queue is copied.

namespace conspire::host
{
class MidiMessageCollector
{
public:
    /** Main thread, while no block is being taken: the rate stamps are turned into samples at.
        Drops whatever is queued. */
    void reset (double newSampleRate)
    {
        const std::scoped_lock lock (guard);
        sampleRate = newSampleRate > 0 ? newSampleRate : 44100.0;
        entries.clear();
        bytes.clear();
        entries.reserve (512);
        bytes.reserve (8192);
    }

    /** Any thread but the audio thread (it can allocate). */
    void addMessageToQueue (const cm::MidiMessage& message)
    {
        if (message.getRawDataSize() <= 0) return;
        const std::scoped_lock lock (guard);
        entries.push_back ({ message.getTimeStamp(), (std::uint32_t) bytes.size(), (std::uint32_t) message.getRawDataSize() });
        bytes.insert (bytes.end(), message.getRawData(), message.getRawData() + message.getRawDataSize());
    }

    /** The audio thread: everything queued, into `out` (which is cleared first). */
    void removeNextBlockOfMessages (cr::MidiEvents& out, int numSamples)
    {
        out.clear();
        take (numSamples, [&out] (int at, const std::uint8_t* data, int size) { out.add (at, data, size); });
    }

    /** The main thread: the same, as a buffer of messages (with their stamps kept). */
    void removeNextBlockOfMessages (cm::MidiBuffer& out, int numSamples)
    {
        take (numSamples, [&out, this] (int at, const std::uint8_t* data, int size) {
            out.addEvent (cm::MidiMessage (data, (std::size_t) size, stampOf (at)), at);
        });
    }

private:
    template <typename Sink>
    void take (int numSamples, Sink&& sink)
    {
        const std::scoped_lock lock (guard);
        numSamples = std::max (1, numSamples);
        const double now = cb::counterMs() / 1000.0;
        blockStart = now - numSamples / sampleRate;
        for (const auto& entry : entries)
        {
            const auto at = std::clamp ((int) std::lround ((entry.time - blockStart) * sampleRate), 0, numSamples - 1);
            sink (at, bytes.data() + entry.offset, (int) entry.size);
        }
        entries.clear();
        bytes.clear();
    }

    double stampOf (int sample) const { return blockStart + sample / sampleRate; }

    struct Entry { double time; std::uint32_t offset, size; };
    std::mutex guard;
    std::vector<Entry> entries;
    std::vector<std::uint8_t> bytes;
    double sampleRate = 44100.0, blockStart = 0;
};
}
