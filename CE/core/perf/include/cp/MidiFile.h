// cp/MidiFile.h — a standard MIDI file read into tracks of timed messages, ours.
//
// ported: the backing player, the practice score and the audition phrase read MIDI files and
// timed sequences through the old framework. These two classes are written from the Standard
// MIDI File 1.0 specification for what that code asks:
//
//   MidiMessageSequence  messages in time order, each with its note-off linked (noteOffObject)
//   MidiFile             reads format 0, 1 and 2 files; keeps each track's times in ticks until
//                        convertTimestampTicksToSeconds() maps them through the file's tempo map
//
// Main thread only: both allocate.

#pragma once

#include "PerfMidi.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

namespace conspire::perf
{

class MidiMessageSequence
{
public:
    struct MidiEventHolder
    {
        MidiMessage message;
        /** For a note-on, the note-off that ends it (updateMatchedPairs()); null otherwise. */
        MidiEventHolder* noteOffObject = nullptr;
    };

    MidiMessageSequence() = default;
    MidiMessageSequence (const MidiMessageSequence& other) { copyFrom (other); }
    MidiMessageSequence& operator= (const MidiMessageSequence& other) { if (this != &other) copyFrom (other); return *this; }
    MidiMessageSequence (MidiMessageSequence&&) noexcept = default;
    MidiMessageSequence& operator= (MidiMessageSequence&&) noexcept = default;

    int getNumEvents() const noexcept { return (int) list.size(); }
    MidiEventHolder* getEventPointer (int index) const noexcept
    {
        return index >= 0 && index < (int) list.size() ? list[(size_t) index].get() : nullptr;
    }
    double getStartTime() const noexcept { return list.empty() ? 0.0 : list.front()->message.getTimeStamp(); }
    double getEndTime() const noexcept   { return list.empty() ? 0.0 : list.back()->message.getTimeStamp(); }

    /** Inserts in time order, after any message at the same time; its time moved by `timeAdjustment`. */
    MidiEventHolder* addEvent (const MidiMessage& message, double timeAdjustment = 0.0);
    void clear() noexcept { list.clear(); }
    void swapWith (MidiMessageSequence& other) noexcept { list.swap (other.list); }
    /** Stable, by time. */
    void sort();
    /** Links every note-on to the first note-off of its key and channel after it. A key struck
        again before it was released is released there first (a note-off is added at that time). */
    void updateMatchedPairs();
    /** The state of `channel` at `time` (messages at or before it): its bank and program, each
        controller that was set, and the pitch wheel, as messages at `time`. */
    void createControllerUpdatesForTime (int channel, double time, std::vector<MidiMessage>& dest) const;

    class Iterator
    {
    public:
        explicit Iterator (const std::unique_ptr<MidiEventHolder>* p) noexcept : at (p) {}
        MidiEventHolder* operator*() const noexcept { return at->get(); }
        Iterator& operator++() noexcept { ++at; return *this; }
        bool operator!= (const Iterator& other) const noexcept { return at != other.at; }
    private:
        const std::unique_ptr<MidiEventHolder>* at;
    };
    Iterator begin() const noexcept { return Iterator (list.data()); }
    Iterator end() const noexcept   { return Iterator (list.data() + list.size()); }

private:
    void copyFrom (const MidiMessageSequence& other);
    std::vector<std::unique_ptr<MidiEventHolder>> list;
};

class MidiFile
{
public:
    /** False for something that is not a MIDI file; `fileType` gets the header's format. With
        `createMatchingNoteOffs`, a note still held at a track's end is released there. */
    bool readFrom (const std::uint8_t* data, std::size_t size, bool createMatchingNoteOffs = true, int* fileType = nullptr);
    bool readFrom (const std::vector<std::uint8_t>& bytes, bool createMatchingNoteOffs = true, int* fileType = nullptr)
    {
        return readFrom (bytes.data(), bytes.size(), createMatchingNoteOffs, fileType);
    }
    /** Reads a file from disk; false when it cannot be opened or read. */
    bool readFromFile (const std::filesystem::path& file, bool createMatchingNoteOffs = true, int* fileType = nullptr);

    /** The header's division: ticks per quarter note when positive; when negative, the high byte
        is minus the frame rate and the low byte the ticks per frame. */
    int getTimeFormat() const noexcept { return timeFormat; }
    void setTicksPerQuarterNote (int ticks) noexcept { timeFormat = std::clamp (ticks, 1, 0x7fff); }
    void setSmpteTimeFormat (int framesPerSecond, int subframeResolution) noexcept
    {
        timeFormat = (int) (std::int16_t) (((-framesPerSecond) << 8) | (subframeResolution & 0xff));
    }

    int getNumTracks() const noexcept { return (int) tracks.size(); }
    const MidiMessageSequence* getTrack (int index) const noexcept
    {
        return index >= 0 && index < (int) tracks.size() ? &tracks[(size_t) index] : nullptr;
    }
    void addTrack (const MidiMessageSequence& track) { tracks.push_back (track); }
    void clear() { tracks.clear(); }

    /** The latest time of any track's last message. */
    double getLastTimestamp() const noexcept;
    /** Every tempo meta event of every track, in time order. */
    void findAllTempoEvents (MidiMessageSequence& tempoChanges) const;
    /** Ticks to seconds, through the tempo map (120 bpm until the first tempo event). */
    void convertTimestampTicksToSeconds();

private:
    std::vector<MidiMessageSequence> tracks;
    int timeFormat = 960;
};

} // namespace conspire::perf
