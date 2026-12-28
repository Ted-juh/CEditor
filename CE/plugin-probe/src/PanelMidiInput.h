#pragma once
#include <clap/clap.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>

namespace baked
{
// One process writer, one main-thread consumer. Store the bytes themselves:
// a CLAP SysEx buffer belongs to the host only for the duration of process().
class MidiInput
{
    static constexpr unsigned capacity = 131072;
    std::array<uint8_t, capacity> bytes;
    std::array<unsigned, 512> lengths;
    std::atomic<unsigned> published {}, released {}, byteRead {};
    unsigned byteWrite = 0;

    bool push (const uint8_t* data, unsigned size) noexcept
    {
        auto slot = published.load();
        if (!data || !size || slot - released.load() >= lengths.size()
            || size > capacity - (byteWrite - byteRead.load())) return false;
        auto start = byteWrite % capacity;
        auto first = std::min (size, capacity - start);
        std::copy_n (data, first, bytes.data() + start);
        std::copy_n (data + first, size - first, bytes.data());
        lengths[slot % lengths.size()] = size;
        byteWrite += size;
        published.store (slot + 1);
        return true;
    }

public:
    bool accept (const clap_event_header_t& h) noexcept
    {
        // The VST3 wrapper sends note events even on a MIDI 1 port.
        // Preserve a zero-velocity note-on as a note-on in MIDI 1.
        if ((h.type == CLAP_EVENT_NOTE_ON || h.type == CLAP_EVENT_NOTE_OFF)
            && h.size >= sizeof (clap_event_note_t))
        {
            auto& note = reinterpret_cast<const clap_event_note_t&> (h);
            if (note.port_index != 0 || note.channel < 0 || note.channel > 15
                || note.key < 0 || note.key > 127 || !std::isfinite (note.velocity)) return false;
            bool on = h.type == CLAP_EVENT_NOTE_ON;
            auto velocity = std::lround (std::clamp (note.velocity, 0.0, 1.0) * 127);
            const uint8_t data[] = { uint8_t ((on ? 0x90 : 0x80) | note.channel), uint8_t (note.key),
                                     uint8_t (on && !velocity ? 1 : velocity) };
            return push (data, sizeof data);
        }
        if (h.type == CLAP_EVENT_MIDI && h.size >= sizeof (clap_event_midi_t))
        {
            auto& m = reinterpret_cast<const clap_event_midi_t&> (h);
            auto status = m.data[0];
            if (m.port_index || status < 0x80 || status == 0xf0) return false;
            if (status < 0xf0) return push (m.data, (status & 0xe0) == 0xc0 ? 2 : 3);
            return push (m.data, status == 0xf2 ? 3 : status == 0xf1 || status == 0xf3 ? 2 : 1);
        }
        if (h.type == CLAP_EVENT_MIDI_SYSEX && h.size >= sizeof (clap_event_midi_sysex_t))
        {
            auto& m = reinterpret_cast<const clap_event_midi_sysex_t&> (h);
            return !m.port_index && m.buffer && m.size && m.buffer[0] == 0xf0 && push (m.buffer, m.size);
        }
        return false;
    }

    template<class Deliver>
    void drain (Deliver deliver)
    {
        auto end = published.load();
        for (auto slot = released.load(); slot != end; ++slot)
        {
            auto size = lengths[slot % lengths.size()];
            auto offset = byteRead.load();
            std::vector<uint8_t> packet (size);
            for (unsigned i = 0; i < size; ++i) packet[i] = bytes[(offset + i) % capacity];
            byteRead.store (offset + size);
            released.store (slot + 1);
            deliver (packet);
        }
    }
};
}
