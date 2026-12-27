#pragma once
#include <bitset>
#include <map>
#include <juce_audio_basics/juce_audio_basics.h>

namespace conspire::host
{
// Used under the ingress lock, before merging hardware inputs into one MIDI stream.
class MidiInputHolds
{
    struct Holds { std::bitset<2048> notes, pedals; };
    std::map<juce::String, Holds> inputs;
public:
    template<class Send>
    void route (const juce::String& id, const juce::MidiMessage& message, Send send)
    {
        const int base = (message.getChannel() - 1) * 128;
        if (base >= 0)
        {
            const bool pedal = message.isController() && (message.isSustainPedalOn() || message.isSustainPedalOff()
                || message.isControllerOfType (66) || message.isControllerOfType (67) || message.isControllerOfType (69));
            if (message.isNoteOnOrOff() || pedal)
            {
                auto member = pedal ? &Holds::pedals : &Holds::notes;
                const int key = base + (pedal ? message.getControllerNumber() : message.getNoteNumber());
                (inputs[id].*member).set (key, pedal ? message.getControllerValue() >= 64 : message.isNoteOn());
                for (const auto& [other, holds] : inputs)
                    if (other != id && (holds.*member)[key]) return;
            }
            else if (message.isAllNotesOff() || message.isAllSoundOff() || message.isControllerOfType (121))
            {
                // These channel-wide commands affect every voice at the receiver.
                for (auto& [other, holds] : inputs)
                    for (int key = base; key < base + 128; ++key)
                        (message.isControllerOfType (121) ? holds.pedals : holds.notes).reset (key);
            }
        }
        send (message);
    }

    template<class Send>
    void release (const juce::String& id, Send send)
    {
        const auto it = inputs.find (id);
        if (it == inputs.end()) return;
        auto released = it->second;
        inputs.erase (it);
        for (const auto& [other, holds] : inputs)
        {
            released.notes &= ~holds.notes;
            released.pedals &= ~holds.pedals;
        }
        for (size_t i = 0; i < released.notes.size(); ++i)
        {
            const int channel = 1 + static_cast<int> (i / 128), key = static_cast<int> (i % 128);
            if (released.notes[i]) send (juce::MidiMessage::noteOff (channel, key));
            if (released.pedals[i]) send (juce::MidiMessage::controllerEvent (channel, key, 0));
        }
    }

    template<class Send>
    void releaseMissing (const juce::StringArray& present, Send send)
    {
        for (auto it = inputs.begin(); it != inputs.end();)
        {
            const auto id = (it++)->first;
            if (! present.contains (id)) release (id, send);
        }
    }
};
}
