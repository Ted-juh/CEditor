#pragma once

#include "Transport.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <bitset>
#include <map>
#include <memory>
#include <vector>

namespace conspire::perf
{
struct MidiBackingFile
{
    juce::MidiFile midi;
    juce::StringArray names;
    double duration = 0;

    juce::Result read (const juce::File& file)
    {
        juce::FileInputStream input (file);
        if (! input.openedOk()) return juce::Result::fail ("Could not open the MIDI backing file.");
        return read (input);
    }

    juce::Result read (juce::InputStream& input)
    {
        int type = -1;
        if (! midi.readFrom (input, true, &type) || type == 2)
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
            struct Bank { int msb = -1, lsb = -1; };
            struct Patch { Bank pending, committed; int program = -1; };
            std::array<Patch, 16> patches;
            for (const auto* event : track)
            {
                const auto& msg = event->message;
                if (msg.getTimeStamp() >= start) break;
                if (msg.getChannel() == 0) continue;
                auto& patch = patches[(size_t) msg.getChannel()-1];
                if (msg.isControllerOfType (0)) patch.pending.msb = msg.getControllerValue();
                if (msg.isControllerOfType (32)) patch.pending.lsb = msg.getControllerValue();
                if (msg.isProgramChange())
                {
                    patch.committed = patch.pending;
                    patch.program = msg.getProgramChangeNumber();
                }
            }
            for (int ch = 1; ch <= 16; ++ch)
            {
                const auto& patch = patches[(size_t) ch-1];
                const auto bank = [&] (const Bank& values, const Bank& previous)
                {
                    if (values.msb >= 0 && values.msb != previous.msb)
                        events.push_back (juce::MidiMessage::controllerEvent (ch, 0, values.msb));
                    if (values.lsb >= 0 && values.lsb != previous.lsb)
                        events.push_back (juce::MidiMessage::controllerEvent (ch, 32, values.lsb));
                };
                if (patch.program >= 0)
                {
                    bank (patch.committed, {});
                    events.push_back (juce::MidiMessage::programChange (ch, patch.program));
                }
                bank (patch.pending, patch.committed);
                juce::Array<juce::MidiMessage> state;
                track.createControllerUpdatesForTime (ch, std::nextafter (start, 0.0), state);
                for (const auto& msg : state)
                    if (!msg.isAllSoundOff() && !msg.isAllNotesOff() && !msg.isProgramChange()
                        && !msg.isControllerOfType (0) && !msg.isControllerOfType (32))
                        events.push_back (msg.withTimeStamp (0));
            }
        }
        // Recreate released keys still sounding under the damper. Their note-offs
        // must follow their synthetic attacks while the restored pedal is down.
        if (start > 0)
        {
            std::array<bool, 16> pedal {};
            std::array<int, 16> pressure;
            pressure.fill (-1);
            std::array<std::array<int, 128>, 16> keys {}, ringing {};
            for (const auto* evt : track)
            {
                const auto& msg = evt->message;
                if (msg.getTimeStamp() >= start) break;
                const int ch = msg.getChannel() - 1;
                if (ch < 0) continue;
                if (msg.isControllerOfType (64) || msg.isControllerOfType (121))
                {
                    pedal[ch] = msg.isControllerOfType (64) && msg.getControllerValue() >= 64;
                    if (! pedal[ch]) ringing[ch].fill (0);
                    if (msg.isControllerOfType (121)) pressure[ch] = -1;
                }
                else if (msg.isAllSoundOff())
                {
                    ringing[ch].fill (0);
                    keys[ch].fill (0);
                }
                else if (msg.isAllNotesOff())
                {
                    for (size_t k = 0; k < keys[ch].size(); ++k)
                        if (pedal[ch] && keys[ch][k]) ringing[ch][k] = keys[ch][k];
                    keys[ch].fill (0);
                }
                else if (msg.isChannelPressure()) pressure[ch] = msg.getChannelPressureValue();
                else if (msg.isNoteOn())
                    keys[ch][msg.getNoteNumber()] = msg.getVelocity();
                else if (msg.isNoteOff())
                {
                    const auto key = msg.getNoteNumber();
                    if (pedal[ch] && keys[ch][key]) ringing[ch][key] = keys[ch][key];
                    keys[ch][key] = 0;
                }
            }
            for (int ch = 0; ch < 16; ++ch)
            {
                if (pressure[ch] >= 0)
                    events.push_back (juce::MidiMessage::channelPressureChange (ch+1, pressure[ch]));
                for (int key = 0; key < 128; ++key)
                {
                    if (ringing[ch][key])
                    {
                        events.push_back (juce::MidiMessage::noteOn (ch+1, key, (juce::uint8) ringing[ch][key]));
                        events.push_back (juce::MidiMessage::noteOff (ch+1, key));
                    }
                    if (keys[ch][key])
                        events.push_back (juce::MidiMessage::noteOn (ch+1, key, (juce::uint8) keys[ch][key]));
                }
            }
        }
        for (const auto* evt : track)
        {
            const auto& msg = evt->message;
            const auto t = msg.getTimeStamp();
            if (t >= end) break;
            if (msg.getChannel() == 0) continue;
            if (t >= start) events.push_back (msg.withTimeStamp (t-start));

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
        if (! guard.isLocked()) { if (panic || !enabled || !block.playing || block.justStopped) release (out, 0); return; }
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
                for (size_t i = 0; i < holdControllers.size(); ++i)
                    if (msg.isControllerOfType (holdControllers[i]))
                        holds[channel][i] = msg.getControllerValue() >= 64;
                if (msg.isControllerOfType (121)) holds[channel] = {};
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
            for (size_t i = 0; i < holdControllers.size(); ++i)
                if (holds[ch][i])
                    out.addEvent (juce::MidiMessage::controllerEvent ((int) ch+1, holdControllers[i], 0), offset);
            holds[ch] = {};
            if (notes[ch].none()) continue;
            for (int pitch = 0; pitch < 128; ++pitch)
                if (notes[ch].test ((size_t) pitch)) out.addEvent (juce::MidiMessage::noteOff ((int)ch+1,pitch),offset);
            notes[ch].reset();
        }
    }
    juce::SpinLock lock;
    std::unique_ptr<MidiBackingRegion> region;
    std::array<std::bitset<128>,16> notes;
    static constexpr std::array<int,3> holdControllers {64, 66, 69};
    std::array<std::array<bool,3>,16> holds {};
    size_t cursor = 0;
    double position = 0;
    bool rewind = false;
};
}
