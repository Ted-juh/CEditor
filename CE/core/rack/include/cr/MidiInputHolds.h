// cr/MidiInputHolds.h — merging several hardware MIDI inputs into one stream without one input
// releasing what another still holds.
//
// Used on the ingress side (under the ingress lock, before the merged stream reaches the rack).
// A note or a pedal held on two inputs is released downstream only when the last input lets go.
// Removing an input releases what only it was holding.

#pragma once

#include "Midi.h"

#include <bitset>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace cr
{

class MidiInputHolds
{
    struct Holds { std::bitset<2048> notes, pedals; };
    std::map<std::string, Holds> inputs;

    static bool isPedal (const MidiEvent& m) noexcept
    {
        return m.isController() && (m.controllerNumber() == 64 || m.controllerNumber() == 66
                                    || m.controllerNumber() == 67 || m.controllerNumber() == 69);
    }

public:
    /** Passes `message` on through `send (const MidiEvent&)` unless another input still holds
        the note or pedal it would release. */
    template <class Send>
    void route (const std::string& id, const MidiEvent& message, Send send)
    {
        const int base = (message.channel() - 1) * 128;
        if (base >= 0)
        {
            const bool pedal = isPedal (message);
            if (message.isNoteOnOrOff() || pedal)
            {
                auto member = pedal ? &Holds::pedals : &Holds::notes;
                const int key = base + (pedal ? message.controllerNumber() : message.note());
                (inputs[id].*member).set ((size_t) key, pedal ? message.controllerValue() >= 64 : message.isNoteOn());
                for (const auto& [other, holds] : inputs)
                    if (other != id && (holds.*member)[(size_t) key]) return;
            }
            else if (message.isController (123) || message.isController (120) || message.isController (121))
            {
                // Channel-wide commands reach every voice at the receiver.
                for (auto& [other, holds] : inputs)
                    for (int key = base; key < base + 128; ++key)
                        (message.isController (121) ? holds.pedals : holds.notes).reset ((size_t) key);
            }
        }
        send (message);
    }

    template <class Send>
    void release (const std::string& id, Send send)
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
            const auto channel = (std::uint8_t) (i / 128), key = (std::uint8_t) (i % 128);
            if (released.notes[i])
            {
                const std::uint8_t bytes[3] { (std::uint8_t) (0x80 | channel), key, 0 };
                send (MidiEvent { 0, bytes, 3 });
            }
            if (released.pedals[i])
            {
                const std::uint8_t bytes[3] { (std::uint8_t) (0xb0 | channel), key, 0 };
                send (MidiEvent { 0, bytes, 3 });
            }
        }
    }

    template <class Send>
    void releaseMissing (const std::vector<std::string>& present, Send send)
    {
        for (auto it = inputs.begin(); it != inputs.end();)
        {
            const auto id = (it++)->first;
            bool found = false;
            for (const auto& p : present) found = found || p == id;
            if (! found) release (id, send);
        }
    }
};

} // namespace cr
