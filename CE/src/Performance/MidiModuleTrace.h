#pragma once
#include <array>
#include <juce_audio_basics/juce_audio_basics.h>

namespace conspire::perf
{
// A two-second look at the MIDI actually arriving at and leaving the selected module.
// Access is serialised by MidiInsertRack's existing lock. The audio path only writes fixed storage.
class MidiModuleTrace
{
public:
    struct Mark { uint8_t start, end, pitch, strength, channel; };
    struct Snapshot
    {
        std::array<std::array<Mark, 16>, 2> lanes {};
        std::array<unsigned, 2> counts {};
        std::array<bool,128> held {};
    };

    Snapshot read (int64_t now, int64_t window)
    {
        if (now >= observeUntil) lanes = {};
        observeUntil = now + window;
        Snapshot result;
        for (size_t side = 0; side < lanes.size(); ++side)
        {
            const auto& lane = lanes[side];
            for (size_t i = 0; i < lane.events.size(); ++i)
            {
                const auto& event = lane.events[(lane.next + i) % lane.events.size()];
                const auto end = event.open ? now : event.end;
                if (!event.used || end < now-window) continue;
                const auto x = [=](int64_t sample)
                { return static_cast<uint8_t> (juce::jlimit<int64_t> (0, 127, 127*(sample-now+window)/window)); };
                result.lanes[side][result.counts[side]++] = {x(event.start), x(end), event.pitch, event.strength, event.channel};
            }
        }
        return result;
    }

    void capture (int64_t now, const juce::MidiBuffer& in, const juce::MidiBuffer& out, bool expression)
    {
        if (now >= observeUntil) return;
        record (lanes[0], in, now, expression);
        record (lanes[1], out, now, expression);
    }

private:
    struct Event
    {
        int64_t start = 0, end = 0;
        uint8_t channel = 0, pitch = 0, strength = 0;
        bool used = false, open = false;
    };
    struct Lane { std::array<Event,16> events {}; size_t next = 0; };
    static void record (Lane& lane, const juce::MidiBuffer& messages, int64_t now, bool expression)
    {
        for (const auto meta : messages)
        {
            if (meta.numBytes > 3) continue;
            const auto message = meta.getMessage();
            const auto at = now + meta.samplePosition;
            const auto channel = static_cast<uint8_t> (message.getChannel());
            if (expression)
            {
                int level = 0;
                if (message.isChannelPressure()) level = message.getChannelPressureValue();
                else if (message.isAftertouch()) level = message.getAfterTouchValue();
                else if (message.isPitchWheel()) level = message.getPitchWheelValue() >> 7;
                else if (message.isController()) level = message.getControllerValue();
                else continue;
                lane.events[lane.next] = {at, at, channel, static_cast<uint8_t>(level), 100, true, false};
            }
            else
            {
                if (message.isAllNotesOff() || message.isAllSoundOff())
                {
                    for (auto& held : lane.events)
                        if (held.open && held.channel == channel) { held.end = at; held.open = false; }
                    continue;
                }
                if (!message.isNoteOnOrOff()) continue;
                const auto pitch = static_cast<uint8_t> (message.getNoteNumber());
                for (auto& held : lane.events)
                    if (held.open && held.channel == channel && held.pitch == pitch)
                    { held.end = at; held.open = false; }
                if (!message.isNoteOn()) continue;
                lane.events[lane.next] = {at, at, channel, pitch, message.getVelocity(), true, true};
            }
            lane.next = (lane.next+1) % lane.events.size();
        }
    }
    int64_t observeUntil = 0;
    std::array<Lane,2> lanes {};
};
}
