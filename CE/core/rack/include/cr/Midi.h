// cr/Midi.h — the rack's MIDI event list: events with a time in the block and their bytes.
//
// Capacity is fixed by reserve() on the main thread. On the audio thread add() never allocates;
// a list that is full refuses the event and says so (add returns false, overflowed() is set).
// Events are kept in time order; an event at the same time as others goes after them, so the
// order in which events were added at one time is the order they are read.
//
// Short messages (up to three bytes) and system-exclusive both live in one byte pool, so a list
// holds sysex as well as notes without a second kind of event.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace cr
{

struct MidiEvent
{
    int time = 0;                    // sample offset in the block
    const std::uint8_t* data = nullptr;
    int size = 0;

    std::uint8_t status() const noexcept  { return size > 0 ? data[0] : 0; }
    int kind() const noexcept             { return status() & 0xf0; }
    /** 1..16 for a channel message, 0 for a system message. */
    int channel() const noexcept          { const auto s = status(); return s >= 0x80 && s < 0xf0 ? (s & 0x0f) + 1 : 0; }
    // A data byte is seven bits. One that arrives with its top bit set (a plug-in's own MIDI,
    // a caller's unchecked note) is read without it, so that a note or a controller number is
    // always 0..127: tables of 128 are indexed by them. Everything below reads them this way,
    // so a note-on whose velocity is 0x80 is a note-off to every reader alike (the one that
    // counts what is held, the one that rechannels it, the one that asks if it is a release).
    int byte1() const noexcept            { return size > 1 ? data[1] & 0x7f : 0; }
    int byte2() const noexcept            { return size > 2 ? data[2] & 0x7f : 0; }

    bool isNoteOn() const noexcept        { return kind() == 0x90 && size >= 3 && byte2() != 0; }
    bool isNoteOff() const noexcept       { return size >= 3 && (kind() == 0x80 || (kind() == 0x90 && byte2() == 0)); }
    bool isNoteOnOrOff() const noexcept   { return isNoteOn() || isNoteOff(); }
    bool isPolyPressure() const noexcept  { return kind() == 0xa0 && size >= 3; }
    bool isController() const noexcept    { return kind() == 0xb0 && size >= 3; }
    bool isController (int number) const noexcept { return isController() && byte1() == number; }
    int note() const noexcept             { return byte1(); }
    int velocity() const noexcept         { return byte2(); }
    int controllerNumber() const noexcept { return byte1(); }
    int controllerValue() const noexcept  { return byte2(); }
};

namespace midi
{
    inline std::uint8_t statusByte (int kind, int channel1to16) noexcept
    {
        return (std::uint8_t) ((kind & 0xf0) | ((channel1to16 - 1) & 0x0f));
    }
}

class MidiEvents
{
public:
    MidiEvents() = default;
    MidiEvents (int maxEvents, int maxBytes) { reserve (maxEvents, maxBytes); }

    /** Main thread: room for `maxEvents` events and `maxBytes` bytes. Clears the list. */
    void reserve (int maxEvents, int maxBytes)
    {
        entries.assign ((size_t) (maxEvents > 0 ? maxEvents : 0), Entry {});
        bytes.assign ((size_t) (maxBytes > 0 ? maxBytes : 0), 0);
        clear();
    }

    void clear() noexcept { count = 0; used = 0; full = false; lost = false; }
    /** Says that some of the source's events before these were lost (a block that never came
        back); a reader that tracks what is held lets it go. Cleared by clear(). */
    void markLost() noexcept { lost = true; }
    bool lostBefore() const noexcept { return lost; }
    int size() const noexcept { return count; }
    bool empty() const noexcept { return count == 0; }
    int capacity() const noexcept { return (int) entries.size(); }
    /** The byte pool's room (what reserve()'s second argument gave). */
    int byteCapacity() const noexcept { return (int) bytes.size(); }
    bool overflowed() const noexcept { return full; }
    /** How much of the byte pool the events in the list take. */
    int bytesUsed() const noexcept { return (int) used; }

    bool add (int time, const std::uint8_t* data, int size) noexcept
    {
        if (size <= 0 || count >= (int) entries.size() || used + (size_t) size > bytes.size())
        {
            full = full || size > 0;
            return false;
        }
        std::memcpy (bytes.data() + used, data, (size_t) size);
        Entry entry { time, (std::uint32_t) used, (std::uint32_t) size };
        used += (size_t) size;

        // Keep time order; after anything already at this time.
        int at = count;
        while (at > 0 && entries[(size_t) at - 1].time > time)
            --at;
        if (at < count)
            std::memmove (&entries[(size_t) at + 1], &entries[(size_t) at], (size_t) (count - at) * sizeof (Entry));
        entries[(size_t) at] = entry;
        ++count;
        return true;
    }

    bool add (const MidiEvent& event) noexcept { return add (event.time, event.data, event.size); }

    bool add (int time, std::uint8_t b0, std::uint8_t b1, std::uint8_t b2) noexcept
    {
        const std::uint8_t data[3] { b0, b1, b2 };
        const auto kind = b0 & 0xf0;
        const int size = (kind == 0xc0 || kind == 0xd0) ? 2 : 3;
        return add (time, data, size);
    }

    bool noteOn (int time, int channel, int note, int velocity) noexcept
    {
        return add (time, midi::statusByte (0x90, channel), (std::uint8_t) note, (std::uint8_t) velocity);
    }
    bool noteOff (int time, int channel, int note, int velocity = 0) noexcept
    {
        return add (time, midi::statusByte (0x80, channel), (std::uint8_t) note, (std::uint8_t) velocity);
    }
    bool controller (int time, int channel, int number, int value) noexcept
    {
        return add (time, midi::statusByte (0xb0, channel), (std::uint8_t) number, (std::uint8_t) value);
    }
    bool programChange (int time, int channel, int program) noexcept
    {
        return add (time, midi::statusByte (0xc0, channel), (std::uint8_t) program, 0);
    }

    /** Appends every event of `other`, its time moved by `offset`. */
    bool addAll (const MidiEvents& other, int offset = 0) noexcept
    {
        bool ok = true;
        for (const auto event : other)
            ok = add (event.time + offset, event.data, event.size) && ok;
        return ok;
    }

    MidiEvent at (int index) const noexcept
    {
        const auto& entry = entries[(size_t) index];
        return { entry.time, bytes.data() + entry.offset, (int) entry.size };
    }

    class Iterator
    {
    public:
        Iterator (const MidiEvents& owner, int index) noexcept : list (&owner), position (index) {}
        MidiEvent operator*() const noexcept { return list->at (position); }
        Iterator& operator++() noexcept { ++position; return *this; }
        bool operator!= (const Iterator& other) const noexcept { return position != other.position; }
    private:
        const MidiEvents* list;
        int position;
    };

    Iterator begin() const noexcept { return { *this, 0 }; }
    Iterator end() const noexcept   { return { *this, count }; }

    void swap (MidiEvents& other) noexcept
    {
        entries.swap (other.entries);
        bytes.swap (other.bytes);
        std::swap (count, other.count);
        std::swap (used, other.used);
        std::swap (full, other.full);
    }

private:
    struct Entry
    {
        int time = 0;
        std::uint32_t offset = 0;
        std::uint32_t size = 0;
    };

    std::vector<Entry> entries;
    std::vector<std::uint8_t> bytes;
    int count = 0;
    std::size_t used = 0;
    bool full = false;
    bool lost = false;
};

} // namespace cr
