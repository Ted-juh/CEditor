#pragma once
#include "Transport.h"
#include <functional>

namespace conspire::perf
{
// Message positions use samples within the current audio block. The device sink schedules
// them against its monotonic clock, including multiple pulses in a large block.
class MidiClockOutput
{
public:
    /** `blockSamples` is the block's length, given for every block the clock runs through, one
        without a message too, so the sink can time the blocks one after another; 0 for a Stop
        sent outside a block. */
    using Sink = std::function<void (const MidiBuffer&, double sampleRate, int blockSamples)>;

    void prepare (double sampleRate, int blockSize)
    {
        const SpinLock::ScopedLockType lock (mutex);
        rate = sampleRate;
        messages.ensureSize (static_cast<size_t> (128 + blockSize * 8));
    }

    void setDestination (Sink next)
    {
        const SpinLock::ScopedLockType lock (mutex);
        stop();
        sink = std::move (next);
    }

    void release()
    {
        const SpinLock::ScopedLockType lock (mutex);
        stop();
    }

    void render (const Transport::BlockTime& block, int samples, bool followingMidi)
    {
        const SpinLock::ScopedTryLockType lock (mutex);
        if (! lock.isLocked() || ! sink || rate <= 0) return;
        if (followingMidi || ! block.playing)
        {
            stop();
            return;
        }

        messages.clear();
        if (! running || block.justStarted || std::abs (expectedPosition - block.startPpq) > 1e-7)
        {
            if (running) messages.addEvent (MidiMessage::midiStop(), 0);
            if (block.startPpq < 1e-8)
                messages.addEvent (MidiMessage::midiStart(), block.leadingSamples);
            else
            {
                const auto position = static_cast<int> (std::fmod (block.startPpq * 4.0, 16384.0));
                messages.addEvent (MidiMessage::songPositionPointer (position), block.leadingSamples);
                messages.addEvent (MidiMessage::midiContinue(), block.leadingSamples);
            }
            nextTick = static_cast<std::int64_t> (std::ceil (block.startPpq * 24.0 - 1e-9));
            running = true;
        }
        while (nextTick / 24.0 < block.endPpq - 1e-10)
        {
            messages.addEvent (MidiMessage::midiClock(), block.sampleFor (nextTick / 24.0, samples));
            ++nextTick;
        }
        expectedPosition = block.endPpq;
        sink (messages, rate, samples);
    }

private:
    void stop()
    {
        if (! running) return;
        messages.clear();
        messages.addEvent (MidiMessage::midiStop(), 0);
        sink (messages, rate, 0);
        running = false;
    }

    SpinLock mutex;
    Sink sink;
    MidiBuffer messages;
    double rate = 0, expectedPosition = 0;
    std::int64_t nextTick = 0;
    bool running = false;
};
}
