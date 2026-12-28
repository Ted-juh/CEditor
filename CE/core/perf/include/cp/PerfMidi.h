// cp/PerfMidi.h — the performance system's MIDI types, over the rack's event list.
//
// ported: the performance code was written against the old framework's message and buffer. These
// are ours, written for what that code calls, with the same method names so the port changed
// types and not calls:
//
//   MidiMessage  one message by value. A channel or system message of up to three bytes lives
//                inline (copying it never allocates, so the audio thread may make and pass them);
//                anything longer (SysEx, a file's meta event) keeps its bytes in a vector.
//   MidiBuffer   the rack's cr::MidiEvents, with the old buffer's verbs (addEvent, addEvents,
//                ensureSize, swapWith...) and an iterator that hands out MidiMetadata. It IS a
//                cr::MidiEvents, so it goes anywhere the rack takes one. When full it grows, as
//                the old buffer did; ensureSize() on the main thread keeps that off the audio
//                thread.
//
// A note-on with velocity 0 is a note-off (isNoteOn false, isNoteOff true), as MIDI 1.0 has it.

#pragma once

#include <cr/Midi.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace conspire::perf
{

class MidiMessage
{
public:
    MidiMessage() = default;
    MidiMessage (const void* data, int size, double time = 0.0) : timeStamp (time) { assign (static_cast<const std::uint8_t*> (data), size); }
    MidiMessage (int b0, int b1, int b2, double time = 0.0) : timeStamp (time)
    {
        const std::uint8_t raw[3] { (std::uint8_t) b0, (std::uint8_t) b1, (std::uint8_t) b2 };
        assign (raw, lengthFor ((std::uint8_t) b0));
    }

    // -- making --------------------------------------------------------------------------------
    static MidiMessage noteOn (int channel, int note, std::uint8_t velocity) noexcept
    {
        return { status (0x90, channel), note & 127, velocity & 127 };
    }
    static MidiMessage noteOn (int channel, int note, float velocity) noexcept
    {
        return noteOn (channel, note, floatToMidiByte (velocity));
    }
    static MidiMessage noteOff (int channel, int note, std::uint8_t velocity = 0) noexcept
    {
        return { status (0x80, channel), note & 127, velocity & 127 };
    }
    static MidiMessage noteOff (int channel, int note, float velocity) noexcept
    {
        return noteOff (channel, note, floatToMidiByte (velocity));
    }
    static MidiMessage controllerEvent (int channel, int controller, int value) noexcept
    {
        return { status (0xb0, channel), controller & 127, value & 127 };
    }
    static MidiMessage programChange (int channel, int program) noexcept
    {
        return { status (0xc0, channel), program & 127, 0 };
    }
    static MidiMessage channelPressureChange (int channel, int pressure) noexcept
    {
        return { status (0xd0, channel), pressure & 127, 0 };
    }
    static MidiMessage aftertouchChange (int channel, int note, int pressure) noexcept
    {
        return { status (0xa0, channel), note & 127, pressure & 127 };
    }
    static MidiMessage pitchWheel (int channel, int value) noexcept   // 0..16383, 8192 centre
    {
        const auto v = std::clamp (value, 0, 16383);
        return { status (0xe0, channel), v & 127, v >> 7 };
    }
    static MidiMessage allNotesOff (int channel) noexcept   { return controllerEvent (channel, 123, 0); }
    static MidiMessage allSoundOff (int channel) noexcept   { return controllerEvent (channel, 120, 0); }
    static MidiMessage midiStart() noexcept     { return single (0xfa); }
    static MidiMessage midiContinue() noexcept  { return single (0xfb); }
    static MidiMessage midiStop() noexcept      { return single (0xfc); }
    static MidiMessage midiClock() noexcept     { return single (0xf8); }
    /** F2 with the position in sixteenths since the start, 14 bits. */
    static MidiMessage songPositionPointer (int positionInMidiBeats) noexcept
    {
        const auto v = std::clamp (positionInMidiBeats, 0, 16383);
        return { 0xf2, v & 127, v >> 7 };
    }
    /** F0, the data, F7: `data` is what lies between the two. */
    static MidiMessage createSysExMessage (const void* data, int size)
    {
        std::vector<std::uint8_t> raw;
        raw.reserve ((size_t) std::max (0, size) + 2);
        raw.push_back (0xf0);
        const auto* bytes = static_cast<const std::uint8_t*> (data);
        raw.insert (raw.end(), bytes, bytes + std::max (0, size));
        raw.push_back (0xf7);
        return MidiMessage (raw.data(), (int) raw.size());
    }

    // -- reading -------------------------------------------------------------------------------
    const std::uint8_t* getRawData() const noexcept { return length <= 3 ? inline_.data() : heap.data(); }
    int getRawDataSize() const noexcept             { return length; }

    double getTimeStamp() const noexcept            { return timeStamp; }
    void setTimeStamp (double t) noexcept           { timeStamp = t; }
    void addToTimeStamp (double delta) noexcept     { timeStamp += delta; }
    MidiMessage withTimeStamp (double t) const      { auto copy = *this; copy.timeStamp = t; return copy; }

    int statusByte() const noexcept                 { return length > 0 ? getRawData()[0] : 0; }
    bool isChannelMessage() const noexcept          { return statusByte() >= 0x80 && statusByte() < 0xf0; }
    /** 1..16; 0 for a message that has no channel. */
    int getChannel() const noexcept                 { return isChannelMessage() ? (statusByte() & 0x0f) + 1 : 0; }
    bool isForChannel (int channel) const noexcept  { return getChannel() == channel; }
    void setChannel (int channel) noexcept
    {
        if (isChannelMessage()) data()[0] = (std::uint8_t) ((statusByte() & 0xf0) | ((std::clamp (channel, 1, 16) - 1) & 0x0f));
    }

    bool isNoteOn (bool returnTrueForVelocity0 = false) const noexcept
    {
        return kind() == 0x90 && length >= 3 && (returnTrueForVelocity0 || byte (2) != 0);
    }
    bool isNoteOff (bool returnTrueForNoteOnVelocity0 = true) const noexcept
    {
        return length >= 3 && (kind() == 0x80 || (returnTrueForNoteOnVelocity0 && kind() == 0x90 && byte (2) == 0));
    }
    bool isNoteOnOrOff() const noexcept             { return length >= 3 && (kind() == 0x80 || kind() == 0x90); }
    int getNoteNumber() const noexcept              { return byte (1); }
    void setNoteNumber (int note) noexcept          { if (isNoteOnOrOff() || isAftertouch()) data()[1] = (std::uint8_t) (note & 127); }
    std::uint8_t getVelocity() const noexcept       { return isNoteOnOrOff() ? (std::uint8_t) byte (2) : 0; }
    float getFloatVelocity() const noexcept         { return getVelocity() * (1.0f / 127.0f); }
    void setVelocity (float v) noexcept             { if (isNoteOnOrOff()) data()[2] = floatToMidiByte (v); }

    bool isController() const noexcept              { return kind() == 0xb0 && length >= 3; }
    bool isControllerOfType (int number) const noexcept { return isController() && byte (1) == number; }
    int getControllerNumber() const noexcept        { return byte (1); }
    int getControllerValue() const noexcept         { return byte (2); }
    bool isAllNotesOff() const noexcept             { return isControllerOfType (123); }
    bool isAllSoundOff() const noexcept             { return isControllerOfType (120); }
    bool isSustainPedalOn() const noexcept          { return isControllerOfType (64) && byte (2) >= 64; }
    bool isSustainPedalOff() const noexcept         { return isControllerOfType (64) && byte (2) < 64; }

    bool isProgramChange() const noexcept           { return kind() == 0xc0; }
    int getProgramChangeNumber() const noexcept     { return byte (1); }
    bool isChannelPressure() const noexcept         { return kind() == 0xd0; }
    int getChannelPressureValue() const noexcept    { return byte (1); }
    bool isAftertouch() const noexcept              { return kind() == 0xa0; }
    int getAfterTouchValue() const noexcept         { return byte (2); }
    bool isPitchWheel() const noexcept              { return kind() == 0xe0; }
    int getPitchWheelValue() const noexcept         { return byte (1) | (byte (2) << 7); }

    bool isSysEx() const noexcept                   { return statusByte() == 0xf0; }
    const std::uint8_t* getSysExData() const noexcept { return isSysEx() ? getRawData() + 1 : nullptr; }
    int getSysExDataSize() const noexcept           { return isSysEx() ? std::max (0, length - (getRawData()[length - 1] == 0xf7 ? 2 : 1)) : 0; }
    bool isMidiClock() const noexcept               { return statusByte() == 0xf8; }
    bool isMidiStart() const noexcept               { return statusByte() == 0xfa; }
    bool isMidiContinue() const noexcept            { return statusByte() == 0xfb; }
    bool isMidiStop() const noexcept                { return statusByte() == 0xfc; }
    bool isSongPositionPointer() const noexcept     { return statusByte() == 0xf2 && length >= 3; }
    int getSongPositionPointerMidiBeat() const noexcept { return byte (1) | (byte (2) << 7); }

    // -- a standard MIDI file's meta events (FF, type, variable-length size, data) --------------
    bool isMetaEvent() const noexcept               { return statusByte() == 0xff && length >= 2; }
    int getMetaEventType() const noexcept           { return isMetaEvent() ? byte (1) : -1; }
    int getMetaEventLength() const noexcept         { int skip = 0; return metaLength (skip); }
    const std::uint8_t* getMetaEventData() const noexcept { int skip = 0; metaLength (skip); return getRawData() + 2 + skip; }
    bool isTrackNameEvent() const noexcept          { return getMetaEventType() == 3; }
    bool isTextMetaEvent() const noexcept           { const auto t = getMetaEventType(); return t >= 1 && t <= 15; }
    std::string getTextFromTextMetaEvent() const
    {
        if (! isTextMetaEvent()) return {};
        return std::string (reinterpret_cast<const char*> (getMetaEventData()), (size_t) getMetaEventLength());
    }
    bool isEndOfTrackMetaEvent() const noexcept     { return getMetaEventType() == 0x2f; }
    bool isTempoMetaEvent() const noexcept          { return getMetaEventType() == 0x51 && getMetaEventLength() >= 3; }
    double getTempoSecondsPerQuarterNote() const noexcept
    {
        if (! isTempoMetaEvent()) return 0.0;
        const auto* d = getMetaEventData();
        return ((d[0] << 16) | (d[1] << 8) | d[2]) / 1000000.0;
    }
    bool isTimeSignatureMetaEvent() const noexcept  { return getMetaEventType() == 0x58 && getMetaEventLength() >= 2; }
    void getTimeSignatureInfo (int& numerator, int& denominator) const noexcept
    {
        if (! isTimeSignatureMetaEvent()) { numerator = 4; denominator = 4; return; }
        const auto* d = getMetaEventData();
        numerator = d[0];
        denominator = 1 << std::min (30, (int) d[1]);
    }
    bool isKeySignatureMetaEvent() const noexcept   { return getMetaEventType() == 0x59; }
    int getKeySignatureNumberOfSharpsOrFlats() const noexcept
    {
        return getMetaEventLength() >= 1 ? (int) (std::int8_t) getMetaEventData()[0] : 0;
    }

    /** "C3" for 60 when `octaveNumForMiddleC` is 3. */
    static std::string getMidiNoteName (int note, bool useSharps, bool includeOctaveNumber, int octaveNumForMiddleC)
    {
        static const char* const sharps[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        static const char* const flats[]  { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };
        if (note < 0 || note > 127) return {};
        std::string name = useSharps ? sharps[note % 12] : flats[note % 12];
        if (includeOctaveNumber) name += std::to_string (note / 12 + (octaveNumForMiddleC - 5));
        return name;
    }

    /** The General MIDI percussion name of a key on channel 10, or null outside 35..81. */
    static const char* getRhythmInstrumentName (int note) noexcept
    {
        static const char* const names[] {
            "Acoustic Bass Drum", "Bass Drum 1", "Side Stick", "Acoustic Snare", "Hand Clap", "Electric Snare",
            "Low Floor Tom", "Closed Hi-Hat", "High Floor Tom", "Pedal Hi-Hat", "Low Tom", "Open Hi-Hat",
            "Low-Mid Tom", "Hi-Mid Tom", "Crash Cymbal 1", "High Tom", "Ride Cymbal 1", "Chinese Cymbal",
            "Ride Bell", "Tambourine", "Splash Cymbal", "Cowbell", "Crash Cymbal 2", "Vibraslap",
            "Ride Cymbal 2", "Hi Bongo", "Low Bongo", "Mute Hi Conga", "Open Hi Conga", "Low Conga",
            "High Timbale", "Low Timbale", "High Agogo", "Low Agogo", "Cabasa", "Maracas",
            "Short Whistle", "Long Whistle", "Short Guiro", "Long Guiro", "Claves", "Hi Wood Block",
            "Low Wood Block", "Mute Cuica", "Open Cuica", "Mute Triangle", "Open Triangle" };
        return note >= 35 && note <= 81 ? names[note - 35] : nullptr;
    }

    /** 0..1 to 1..127 the way a velocity is written: rounded, and never 0 for a positive input. */
    static std::uint8_t floatToMidiByte (float v) noexcept
    {
        const auto scaled = (int) std::nearbyint (std::clamp (v, 0.0f, 1.0f) * 127.0f);
        return (std::uint8_t) std::clamp (scaled, v > 0.0f ? 1 : 0, 127);
    }

private:
    static MidiMessage single (int b0) noexcept { MidiMessage m; m.inline_[0] = (std::uint8_t) b0; m.length = 1; return m; }
    static int status (int kindNibble, int channel) noexcept { return (kindNibble & 0xf0) | ((std::clamp (channel, 1, 16) - 1) & 0x0f); }
    static int lengthFor (std::uint8_t b0) noexcept
    {
        const auto k = b0 & 0xf0;
        if (k == 0xc0 || k == 0xd0) return 2;
        if (b0 >= 0xf0) return b0 == 0xf2 ? 3 : (b0 == 0xf1 || b0 == 0xf3) ? 2 : 1;
        return 3;
    }
    void assign (const std::uint8_t* raw, int size)
    {
        length = std::max (0, size);
        if (length <= 3) { std::copy (raw, raw + length, inline_.begin()); heap.clear(); }
        else heap.assign (raw, raw + length);
    }
    std::uint8_t* data() noexcept { return length <= 3 ? inline_.data() : heap.data(); }
    int kind() const noexcept { return isChannelMessage() ? (statusByte() & 0xf0) : 0; }
    int byte (int i) const noexcept { return i < length ? getRawData()[i] : 0; }
    int metaLength (int& skip) const noexcept
    {
        skip = 0;
        if (! isMetaEvent()) return 0;
        const auto* d = getRawData();
        int value = 0;
        for (int i = 2; i < length && skip < 4; ++i)
        {
            ++skip;
            value = (value << 7) | (d[i] & 0x7f);
            if ((d[i] & 0x80) == 0) break;
        }
        return std::clamp (value, 0, std::max (0, length - 2 - skip));
    }

    std::array<std::uint8_t, 3> inline_ {};
    std::vector<std::uint8_t> heap;
    int length = 0;
    double timeStamp = 0.0;
};

/** One event of a MidiBuffer as its iterator hands it out. */
struct MidiMetadata
{
    const std::uint8_t* data = nullptr;
    int numBytes = 0;
    int samplePosition = 0;
    MidiMessage getMessage() const { return MidiMessage (data, numBytes, (double) samplePosition); }
};

class MidiBufferIterator
{
public:
    MidiBufferIterator() = default;
    MidiBufferIterator (const cr::MidiEvents& owner, int index) noexcept : list (&owner), position (index) {}
    MidiMetadata operator*() const noexcept
    {
        const auto e = list->at (position);
        return { e.data, e.size, e.time };
    }
    MidiBufferIterator& operator++() noexcept { ++position; return *this; }
    MidiBufferIterator operator++ (int) noexcept { auto copy = *this; ++position; return copy; }
    bool operator== (const MidiBufferIterator& other) const noexcept { return list == other.list && position == other.position; }
    bool operator!= (const MidiBufferIterator& other) const noexcept { return ! (*this == other); }

private:
    const cr::MidiEvents* list = nullptr;
    int position = 0;
};

class MidiBuffer : public cr::MidiEvents
{
public:
    MidiBuffer() = default;

    /** Main thread: room for about `bytes` bytes of short messages (events and their bytes). */
    void ensureSize (std::size_t byteCount)
    {
        const auto events = (int) std::max<std::size_t> (64, byteCount / 4);
        const auto pool = (int) std::max<std::size_t> (256, byteCount);
        if (capacity() >= events && byteCapacity() >= pool) return;
        regrow (std::max (events, capacity()), std::max (pool, byteCapacity()));
    }

    void addEvent (const MidiMessage& message, int samplePosition)
    {
        addEvent (message.getRawData(), message.getRawDataSize(), samplePosition);
    }
    void addEvent (const void* data, int size, int samplePosition)
    {
        if (size <= 0) return;
        const auto* raw = static_cast<const std::uint8_t*> (data);
        if (add (samplePosition, raw, size)) return;
        regrow (std::max (64, capacity() * 2), std::max (256, byteCapacity() * 2 + size));
        add (samplePosition, raw, size);
    }
    /** Copies the events of `other` that lie in [start, start + numSamples) — all of them when
        numSamples is negative — moving each by `offset`. */
    void addEvents (const cr::MidiEvents& other, int start = 0, int numSamples = -1, int offset = 0)
    {
        for (const auto event : other)
            if (event.time >= start && (numSamples < 0 || event.time < start + numSamples))
                addEvent (event.data, event.size, event.time + offset);
    }

    bool isEmpty() const noexcept       { return empty(); }
    int getNumEvents() const noexcept   { return size(); }
    int getFirstEventTime() const noexcept { return empty() ? 0 : at (0).time; }
    int getLastEventTime() const noexcept  { return empty() ? 0 : at (size() - 1).time; }
    void swapWith (cr::MidiEvents& other) noexcept { swap (other); }

    MidiBufferIterator begin() const noexcept { return { *this, 0 }; }
    MidiBufferIterator end() const noexcept   { return { *this, size() }; }
    /** The first event at or after `samplePosition`. */
    MidiBufferIterator findNextSamplePosition (int samplePosition) const noexcept
    {
        int i = 0;
        while (i < size() && at (i).time < samplePosition) ++i;
        return { *this, i };
    }

private:
    void regrow (int events, int byteCount)
    {
        cr::MidiEvents bigger (events, byteCount);
        bigger.addAll (*this, 0);
        swap (bigger);
    }
};

} // namespace conspire::perf
