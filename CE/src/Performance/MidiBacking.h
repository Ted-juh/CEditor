#pragma once

#include "Transport.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <bitset>
#include <map>
#include <memory>
#include <vector>

namespace ceditor::perf
{
struct MidiBackingFile
{
    juce::MidiFile midi;
    juce::StringArray names;
    double duration = 0;

    juce::Result read (const juce::File& file)
    {
        juce::FileInputStream input (file);
        int type = -1;
        if (! input.openedOk() || ! midi.readFrom (input, true, &type) || type == 2)
            return juce::Result::fail ("Choose a standard single-song MIDI file (type 0 or 1).");
        midi.convertTimestampTicksToSeconds();
        duration = midi.getLastTimestamp();
        if (! std::isfinite (duration) || duration <= 0)
            return juce::Result::fail ("The MIDI file has no playable duration.");
        names.clear();
        bool playable = false;
        for (int i = 0; i < midi.getNumTracks(); ++i)
        {
            const auto& track = *midi.getTrack (i);
            juce::String name;
            bool channelEvents = false;
            for (const auto* event : track)
            {
                const auto& message = event->message;
                if (message.isTrackNameEvent() && name.isEmpty()) name = message.getTextFromTextMetaEvent();
                channelEvents |= message.getChannel() != 0;
            }
            names.add (channelEvents ? (name.isNotEmpty() ? name : "Track " + juce::String (i+1)) : juce::String());
            playable |= channelEvents;
        }
        return playable ? juce::Result::ok() : juce::Result::fail ("The MIDI file has no channel messages.");
    }
};

struct MidiBackingRegion
{
    std::vector<juce::MidiMessage> events;
    double seconds = 0;
    bool loop = false;

    void appendTrack (juce::MidiMessageSequence track, double start, double end)
    {
        // Restore program, controls and notes sounding across the left trim edge.
        if (start > 0)
        {
            for (int ch = 1; ch <= 16; ++ch)
            {
                juce::Array<juce::MidiMessage> state;
                track.createControllerUpdatesForTime (ch, std::nextafter (start, 0.0), state);
                for (auto msg : state) events.push_back (msg.withTimeStamp (0));
            }
        }
        for (const auto* evt : track)
        {
            const auto& msg = evt->message;
            const auto t = msg.getTimeStamp();
            if (t >= end) break;
            if (msg.getChannel() == 0) continue;
            if (t >= start) events.push_back (msg.withTimeStamp (t-start));
            else if (msg.isNoteOn() && evt->noteOffObject && evt->noteOffObject->message.getTimeStamp() > start)
                events.push_back (msg.withTimeStamp (0));
        }
    }
};

class MidiBackingPlayer
{
public:
    void select (std::unique_ptr<MidiBackingRegion> next)
    {
        const juce::SpinLock::ScopedLockType guard (lock);
        region.swap (next);
        rewind = true;
    }

    void render (juce::MidiBuffer& out, const Transport::BlockTime& block, int size, double rate, bool panic, bool enabled)
    {
        const juce::SpinLock::ScopedTryLockType guard (lock);
        if (! guard.isLocked()) { if (panic || block.justStopped) release (out, 0); return; }
        if (rewind || (block.justStarted && block.startPpq == 0))
        {
            release (out, 0);
            position = 0;
            cursor = 0;
            rewind = false;
        }
        if (panic || ! enabled || ! block.playing) release (out, 0);
        if (! block.playing) return;
        if (! region || rate <= 0) return;
        for (int offset = block.leadingSamples; offset < size;)
        {
            if (position >= region->seconds - 1e-12)
            {
                release (out, offset);
                if (! region->loop) return;
                position = 0;
                cursor = 0;
            }
            const int count = juce::jlimit (1, size-offset, (int) std::ceil (juce::jmin (
                (double) (size-offset), (region->seconds-position) * rate - 1e-9)));
            const auto end = position + count/rate;
            while (cursor < region->events.size() && region->events[cursor].getTimeStamp() < end)
            {
                const auto& msg = region->events[cursor++];
                if (! enabled || panic) continue;
                const int sample = offset + juce::jlimit (0,count-1, (int) std::floor ((msg.getTimeStamp()-position)*rate + 1e-8));
                out.addEvent (msg, sample);
                const auto channel = (size_t) (msg.getChannel()-1);
                if (msg.isNoteOnOrOff()) notes[channel].set ((size_t) msg.getNoteNumber(), msg.isNoteOn());
                if (msg.isControllerOfType (64)) sustain[channel] = msg.getControllerValue() >= 64;
                if (msg.isAllNotesOff() || msg.isAllSoundOff()) notes[channel].reset();
            }
            position = end;
            offset += count;
        }
    }
private:
    void release (juce::MidiBuffer& out, int offset)
    {
        for (size_t ch = 0; ch < notes.size(); ++ch)
        {
            if (sustain[ch]) out.addEvent (juce::MidiMessage::controllerEvent ((int)ch+1,64,0), offset);
            sustain[ch] = false;
            if (notes[ch].none()) continue;
            for (int pitch = 0; pitch < 128; ++pitch)
                if (notes[ch].test ((size_t) pitch)) out.addEvent (juce::MidiMessage::noteOff ((int)ch+1,pitch),offset);
            notes[ch].reset();
        }
    }
    juce::SpinLock lock;
    std::unique_ptr<MidiBackingRegion> region;
    std::array<std::bitset<128>,16> notes;
    std::array<bool,16> sustain {};
    size_t cursor = 0;
    double position = 0;
    bool rewind = false;
};
}
