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
    using Sink = std::function<void (const juce::MidiBuffer&, double sampleRate)>;

    void prepare (double sampleRate, int blockSize)
    {
        const juce::SpinLock::ScopedLockType lock (mutex);
        rate = sampleRate;
        messages.ensureSize (static_cast<size_t> (128 + blockSize * 8));
    }

    void setDestination (Sink next)
    {
        const juce::SpinLock::ScopedLockType lock (mutex);
        stop();
        sink = std::move (next);
    }

    void release()
    {
        const juce::SpinLock::ScopedLockType lock (mutex);
        stop();
    }

    void render (const Transport::BlockTime& block, int samples, bool followingMidi)
    {
        const juce::SpinLock::ScopedTryLockType lock (mutex);
        if (! lock.isLocked() || ! sink || rate <= 0) return;
        if (followingMidi || ! block.playing)
        {
            stop();
            return;
        }

        messages.clear();
        if (! running || block.justStarted || std::abs (expectedPosition - block.startPpq) > 1e-7)
        {
            if (running) messages.addEvent (juce::MidiMessage::midiStop(), 0);
            if (block.startPpq < 1e-8)
                messages.addEvent (juce::MidiMessage::midiStart(), block.leadingSamples);
            else
            {
                const auto position = static_cast<int> (std::fmod (block.startPpq * 4.0, 16384.0));
                messages.addEvent (juce::MidiMessage::songPositionPointer (position), block.leadingSamples);
                messages.addEvent (juce::MidiMessage::midiContinue(), block.leadingSamples);
            }
            nextTick = static_cast<juce::int64> (std::ceil (block.startPpq * 24.0 - 1e-9));
            running = true;
        }
        while (nextTick / 24.0 < block.endPpq - 1e-10)
        {
            messages.addEvent (juce::MidiMessage::midiClock(), block.sampleFor (nextTick / 24.0, samples));
            ++nextTick;
        }
        expectedPosition = block.endPpq;
        if (! messages.isEmpty()) sink (messages, rate);
    }

private:
    void stop()
    {
        if (! running) return;
        messages.clear();
        messages.addEvent (juce::MidiMessage::midiStop(), 0);
        sink (messages, rate);
        running = false;
    }

    juce::SpinLock mutex;
    Sink sink;
    juce::MidiBuffer messages;
    double rate = 0, expectedPosition = 0;
    juce::int64 nextTick = 0;
    bool running = false;
};
}
