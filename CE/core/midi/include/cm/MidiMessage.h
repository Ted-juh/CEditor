#pragma once
//
// cm/MidiMessage.h — one MIDI message as bytes, and a block of them with sample positions.
//
// Written from the MIDI 1.0 specification for what HoSTage reads and makes of a message: channel
// voice messages, controllers, SysEx and the three meta events a standard MIDI file needs. The
// accessor names are the ones HoSTage's code has always called (isNoteOn, getNoteNumber...), so a
// port changes the type and not the call. Channels are 1..16 wherever a channel is taken or given.
//
// A note-on with velocity 0 is a note-off (isNoteOn says false, isNoteOff says true), as the
// specification has it.

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace cm
{

class MidiMessage
{
public:
    MidiMessage() = default;
    explicit MidiMessage (std::vector<std::uint8_t> raw, double time = 0.0) : bytes (std::move (raw)), timeStamp (time) {}
    MidiMessage (std::initializer_list<std::uint8_t> raw, double time = 0.0) : bytes (raw), timeStamp (time) {}
    MidiMessage (const std::uint8_t* data, std::size_t size, double time = 0.0) : bytes (data, data + size), timeStamp (time) {}

    // -- making ----------------------------------------------------------------------------
    static MidiMessage noteOn (int channel, int note, std::uint8_t velocity)
    {
        return { status (0x90, channel), data7 (note), data7 (velocity) };
    }
    static MidiMessage noteOn (int channel, int note, float velocity)   // 0..1
    {
        return noteOn (channel, note, static_cast<std::uint8_t> (std::clamp (static_cast<int> (velocity * 127.0f + 0.5f), 0, 127)));
    }
    static MidiMessage noteOff (int channel, int note, std::uint8_t velocity = 0)
    {
        return { status (0x80, channel), data7 (note), data7 (velocity) };
    }
    static MidiMessage controllerEvent (int channel, int controller, int value)
    {
        return { status (0xb0, channel), data7 (controller), data7 (value) };
    }
    static MidiMessage programChange (int channel, int program)
    {
        return { status (0xc0, channel), data7 (program) };
    }
    static MidiMessage channelPressureChange (int channel, int pressure)
    {
        return { status (0xd0, channel), data7 (pressure) };
    }
    static MidiMessage aftertouchChange (int channel, int note, int pressure)
    {
        return { status (0xa0, channel), data7 (note), data7 (pressure) };
    }
    static MidiMessage pitchWheel (int channel, int value)   // 0..16383, 8192 centre
    {
        const auto v = std::clamp (value, 0, 16383);
        return { status (0xe0, channel), static_cast<std::uint8_t> (v & 0x7f), static_cast<std::uint8_t> (v >> 7) };
    }
    static MidiMessage allNotesOff (int channel)  { return controllerEvent (channel, 123, 0); }
    static MidiMessage allSoundOff (int channel)  { return controllerEvent (channel, 120, 0); }
    static MidiMessage allControllersOff (int channel) { return controllerEvent (channel, 121, 0); }

    /** F0, the data, F7. `data` is what goes between the two; an F0 or F7 already at either end
        is not doubled. */
    static MidiMessage createSysExMessage (std::span<const std::uint8_t> data)
    {
        std::vector<std::uint8_t> raw;
        raw.reserve (data.size() + 2);
        if (data.empty() || data.front() != 0xf0) raw.push_back (0xf0);
        raw.insert (raw.end(), data.begin(), data.end());
        if (raw.back() != 0xf7) raw.push_back (0xf7);
        return MidiMessage (std::move (raw));
    }
    static MidiMessage createSysExMessage (const void* data, std::size_t size)
    {
        return createSysExMessage (std::span<const std::uint8_t> (static_cast<const std::uint8_t*> (data), size));
    }

    // Meta events, as a standard MIDI file stores them: FF, type, length (variable-length), data.
    static MidiMessage metaEvent (int type, std::span<const std::uint8_t> data)
    {
        std::vector<std::uint8_t> raw { 0xff, static_cast<std::uint8_t> (type & 0x7f) };
        appendVariableLength (raw, static_cast<std::uint32_t> (data.size()));
        raw.insert (raw.end(), data.begin(), data.end());
        return MidiMessage (std::move (raw));
    }
    static MidiMessage textMetaEvent (int type, const std::string& text)   // 1 text, 3 track name, 6 marker...
    {
        return metaEvent (type, std::span<const std::uint8_t> (reinterpret_cast<const std::uint8_t*> (text.data()), text.size()));
    }
    static MidiMessage tempoMetaEvent (int microsecondsPerQuarterNote)
    {
        const auto t = static_cast<std::uint32_t> (std::clamp (microsecondsPerQuarterNote, 1, 0xffffff));
        const std::uint8_t data[] { static_cast<std::uint8_t> (t >> 16), static_cast<std::uint8_t> (t >> 8), static_cast<std::uint8_t> (t) };
        return metaEvent (0x51, data);
    }
    /** `denominator` is the note value (4 for a quarter); it is stored as its power of two. */
    static MidiMessage timeSignatureMetaEvent (int numerator, int denominator)
    {
        int power = 0;
        while ((1 << power) < denominator && power < 7) ++power;
        const std::uint8_t data[] { static_cast<std::uint8_t> (numerator), static_cast<std::uint8_t> (power), 24, 8 };
        return metaEvent (0x58, data);
    }
    static MidiMessage endOfTrack() { return metaEvent (0x2f, {}); }

    // -- reading ---------------------------------------------------------------------------
    const std::uint8_t* getRawData() const noexcept { return bytes.data(); }
    int getRawDataSize() const noexcept             { return static_cast<int> (bytes.size()); }
    const std::vector<std::uint8_t>& raw() const noexcept { return bytes; }
    bool isEmpty() const noexcept                   { return bytes.empty(); }
    bool isNotEmpty() const noexcept                { return ! bytes.empty(); }

    double getTimeStamp() const noexcept            { return timeStamp; }
    void setTimeStamp (double t) noexcept           { timeStamp = t; }

    int statusByte() const noexcept                 { return bytes.empty() ? 0 : bytes[0]; }
    bool isChannelMessage() const noexcept          { return statusByte() >= 0x80 && statusByte() < 0xf0; }
    /** 1..16; 0 for a message that has no channel. */
    int getChannel() const noexcept                 { return isChannelMessage() ? (statusByte() & 0x0f) + 1 : 0; }
    bool isForChannel (int channel) const noexcept  { return getChannel() == channel; }
    void setChannel (int channel)                   { if (isChannelMessage()) bytes[0] = status (static_cast<std::uint8_t> (statusByte() & 0xf0), channel); }

    bool isNoteOn() const noexcept                  { return kind() == 0x90 && byte (2) != 0; }
    bool isNoteOff() const noexcept                 { return kind() == 0x80 || (kind() == 0x90 && byte (2) == 0); }
    bool isNoteOnOrOff() const noexcept             { return kind() == 0x80 || kind() == 0x90; }
    int getNoteNumber() const noexcept              { return byte (1); }
    void setNoteNumber (int note)                   { if ((isNoteOnOrOff() || isAftertouch()) && bytes.size() > 1) bytes[1] = data7 (note); }
    std::uint8_t getVelocity() const noexcept       { return isNoteOnOrOff() ? static_cast<std::uint8_t> (byte (2)) : 0; }
    float getFloatVelocity() const noexcept         { return getVelocity() / 127.0f; }
    void setVelocity (float v)                      { if (isNoteOnOrOff() && bytes.size() > 2) bytes[2] = static_cast<std::uint8_t> (std::clamp (static_cast<int> (v * 127.0f + 0.5f), 0, 127)); }

    bool isController() const noexcept              { return kind() == 0xb0; }
    int getControllerNumber() const noexcept        { return byte (1); }
    int getControllerValue() const noexcept         { return byte (2); }
    bool isAllNotesOff() const noexcept             { return isController() && byte (1) == 123; }
    bool isAllSoundOff() const noexcept             { return isController() && byte (1) == 120; }
    bool isSustainPedalOn() const noexcept          { return isController() && byte (1) == 64 && byte (2) >= 64; }
    bool isSustainPedalOff() const noexcept         { return isController() && byte (1) == 64 && byte (2) < 64; }

    bool isProgramChange() const noexcept           { return kind() == 0xc0; }
    int getProgramChangeNumber() const noexcept     { return byte (1); }
    bool isChannelPressure() const noexcept         { return kind() == 0xd0; }
    int getChannelPressureValue() const noexcept    { return byte (1); }
    bool isAftertouch() const noexcept              { return kind() == 0xa0; }
    int getAfterTouchValue() const noexcept         { return byte (2); }
    bool isPitchWheel() const noexcept              { return kind() == 0xe0; }
    int getPitchWheelValue() const noexcept         { return byte (1) | (byte (2) << 7); }

    bool isSysEx() const noexcept                   { return statusByte() == 0xf0; }
    /** What lies between F0 and F7. */
    std::span<const std::uint8_t> getSysExData() const noexcept
    {
        if (! isSysEx()) return {};
        auto end = bytes.size();
        if (end > 1 && bytes.back() == 0xf7) --end;
        return { bytes.data() + 1, end - 1 };
    }
    int getSysExDataSize() const noexcept           { return static_cast<int> (getSysExData().size()); }

    bool isMetaEvent() const noexcept               { return statusByte() == 0xff; }
    int getMetaEventType() const noexcept           { return isMetaEvent() ? byte (1) : -1; }
    bool isMidiClock() const noexcept               { return statusByte() == 0xf8; }
    bool isMidiStart() const noexcept               { return statusByte() == 0xfa; }
    bool isMidiContinue() const noexcept            { return statusByte() == 0xfb; }
    bool isMidiStop() const noexcept                { return statusByte() == 0xfc; }
    bool isActiveSense() const noexcept             { return statusByte() == 0xfe; }

    /** "C3" for 60 when `middleC` is 3 (the convention HoSTage shows), sharps only. */
    static std::string getMidiNoteName (int note, bool useSharps = true, bool includeOctave = true, int middleC = 3)
    {
        static const char* const sharps[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        static const char* const flats[]  { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
        if (note < 0 || note > 127) return {};
        std::string name = useSharps ? sharps[note % 12] : flats[note % 12];
        if (includeOctave) name += std::to_string (note / 12 + (middleC - 5));
        return name;
    }

    /** One line for a log: the kind and its numbers, or the bytes in hex for anything else. */
    std::string getDescription() const
    {
        const auto ch = " ch " + std::to_string (getChannel());
        if (isNoteOn())          return "Note on " + getMidiNoteName (getNoteNumber()) + " vel " + std::to_string (getVelocity()) + ch;
        if (isNoteOff())         return "Note off " + getMidiNoteName (getNoteNumber()) + ch;
        if (isController())      return "CC " + std::to_string (getControllerNumber()) + " = " + std::to_string (getControllerValue()) + ch;
        if (isProgramChange())   return "Program " + std::to_string (getProgramChangeNumber()) + ch;
        if (isPitchWheel())      return "Pitch bend " + std::to_string (getPitchWheelValue()) + ch;
        if (isChannelPressure()) return "Channel pressure " + std::to_string (getChannelPressureValue()) + ch;
        if (isAftertouch())      return "Aftertouch " + getMidiNoteName (getNoteNumber()) + " " + std::to_string (getAfterTouchValue()) + ch;
        static const char hex[] = "0123456789ABCDEF";
        std::string out = isSysEx() ? "SysEx" : "MIDI";
        for (auto b : bytes) { out += ' '; out += hex[b >> 4]; out += hex[b & 15]; }
        return out;
    }

    static void appendVariableLength (std::vector<std::uint8_t>& out, std::uint32_t value)
    {
        std::uint8_t groups[5];
        int n = 0;
        do { groups[n++] = static_cast<std::uint8_t> (value & 0x7f); value >>= 7; } while (value != 0 && n < 5);
        while (n > 1) out.push_back (static_cast<std::uint8_t> (groups[--n] | 0x80));
        out.push_back (groups[0]);
    }

private:
    static std::uint8_t status (int kindNibble, int channel)
    {
        return static_cast<std::uint8_t> ((kindNibble & 0xf0) | ((std::clamp (channel, 1, 16) - 1) & 0x0f));
    }
    static std::uint8_t data7 (int v) { return static_cast<std::uint8_t> (v & 0x7f); }
    int kind() const noexcept         { return isChannelMessage() ? (statusByte() & 0xf0) : 0; }
    int byte (std::size_t i) const noexcept { return i < bytes.size() ? bytes[i] : 0; }

    std::vector<std::uint8_t> bytes;
    double timeStamp = 0.0;
};

/** Messages with their sample positions inside one block, kept in position order (a message added
    at a position already used goes after the ones there). */
class MidiBuffer
{
public:
    struct Event
    {
        MidiMessage message;
        int samplePosition = 0;
        const MidiMessage& getMessage() const noexcept { return message; }
    };

    void addEvent (MidiMessage message, int samplePosition)
    {
        auto at = std::upper_bound (events.begin(), events.end(), samplePosition,
                                    [] (int p, const Event& e) { return p < e.samplePosition; });
        events.insert (at, Event { std::move (message), samplePosition });
    }
    void addEvents (const MidiBuffer& other, int start = 0, int count = -1, int offset = 0)
    {
        for (const auto& e : other.events)
            if (e.samplePosition >= start && (count < 0 || e.samplePosition < start + count))
                addEvent (e.message, e.samplePosition + offset);
    }
    void clear() noexcept                     { events.clear(); }
    bool isEmpty() const noexcept             { return events.empty(); }
    int getNumEvents() const noexcept         { return static_cast<int> (events.size()); }
    int getFirstEventTime() const noexcept    { return events.empty() ? 0 : events.front().samplePosition; }
    int getLastEventTime() const noexcept     { return events.empty() ? 0 : events.back().samplePosition; }
    void swapWith (MidiBuffer& other) noexcept { events.swap (other.events); }

    auto begin() const noexcept { return events.begin(); }
    auto end() const noexcept   { return events.end(); }

private:
    std::vector<Event> events;
};

} // namespace cm
