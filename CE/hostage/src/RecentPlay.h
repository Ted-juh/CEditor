#pragma once

#include <cm/MidiMessage.h>
#include <algorithm>
#include <cmath>
#include <mutex>
#include <vector>

// RecentPlay — the last few bars you played, kept so a preset can be auditioned with them.
//
// This is the small idea the whole audition bar is built around, and it is the one thing here
// that no preset browser has ever done. Auditioning a sound with a single middle C tells you
// almost nothing: a bass sounds wrong up there, a pad has not arrived yet, and a lead is out of
// its register. What tells you everything is your own line — the phrase you were just playing
// when you decided this sound was not the one.
//
// So the host is always listening. Every note that reaches the rack goes into a ring, stamped
// with where it landed in beats, and the audition can ask for "the last eight bars" whenever it
// wants them. Nothing is recorded to disk, nothing is a take, and it costs a few kilobytes.
//
// WHY BEATS AND NOT SECONDS. The rest of this engine times everything in beats — the arpeggiator
// and the pattern lanes share one authority — and a phrase captured in seconds replays at the
// wrong tempo the moment anybody changes it. A phrase in beats is still your phrase at 160.
//
// WHOLE BARS, ALIGNED. Asking for "the last eight bars" and getting eight bars starting wherever
// you happened to stop gives a phrase that starts on an upbeat and loops wrong. The window ends
// at the last bar line you crossed, so what comes back starts on a downbeat and loops.

namespace conspire::host
{

struct RecentNote
{
    double beat = 0.0;              // absolute position when it arrived
    cm::MidiMessage message;
};

class RecentPlay
{
public:
    /** How many notes are kept. Eight bars of enthusiastic playing is a few hundred messages;
        this is several times that, and it is a fixed cost rather than a growing one. */
    static constexpr int capacity = 2048;

    void clear()
    {
        const std::scoped_lock lock (notesLock);
        notes.clear();
    }

    int size() const
    {
        const std::scoped_lock lock (notesLock);
        return (int) notes.size();
    }

    bool isEmpty() const
    {
        const std::scoped_lock lock (notesLock);
        return notes.empty();
    }

    /** Records one message at an absolute beat position. Anything that is not a note is
        dropped: a phrase is what you played, and a stream of controller traffic replayed into a
        different instrument is noise at best and a stuck note at worst. */
    void add (double beat, const cm::MidiMessage& message)
    {
        if (! message.isNoteOnOrOff())
            return;

        const std::scoped_lock lock (notesLock);
        notes.push_back ({ beat, message });
        if ((int) notes.size() > capacity)
            notes.erase (notes.begin(), notes.begin() + ((int) notes.size() - capacity));
    }

    /** The last `bars` whole bars before `now`, rebased so the first bar line is beat 0.
        Empty when nothing was played in that window — the caller then falls back to a single
        note, which is what a browser with nothing to go on should do.

        Note-offs whose note-on fell outside the window are dropped, and notes still held at the
        end are given an off at the window's end: a phrase that leaves a note on is a phrase that
        hangs, and on stage a stuck note is the only bug that matters. */
    std::vector<RecentNote> phrase (double now, int bars, double beatsPerBar) const
    {
        std::vector<RecentNote> out;
        if (bars <= 0 || beatsPerBar <= 0.0)
            return out;

        // MIDI input writes this ring while the message thread asks for an audition. Copy under
        // the short lock and do the windowing work afterwards so the MIDI callback never waits on
        // the rest of phrase construction.
        std::vector<RecentNote> snapshot;
        {
            const std::scoped_lock lock (notesLock);
            snapshot = notes;
        }
        if (snapshot.empty())
            return out;

        // End at the last bar line crossed, so the phrase starts on a downbeat and loops.
        const auto lastLine = std::floor (now / beatsPerBar) * beatsPerBar;
        const auto start = lastLine - bars * beatsPerBar;
        if (! (lastLine > start))
            return out;

        // Channel is part of note identity. Closing every held pitch on channel 1 leaves notes
        // from channels 2..16 sounding in a multi-timbral instrument.
        std::vector<int> sounding;
        for (const auto& note : snapshot)
        {
            if (note.beat < start || note.beat >= lastLine)
                continue;

            const auto pitch = note.message.getNoteNumber();
            const auto noteKey = (note.message.getChannel() - 1) * 128 + pitch;
            if (note.message.isNoteOn())
            {
                sounding.push_back (noteKey);
            }
            else
            {
                // An off for something this window never started would silence a note the
                // instrument is not playing, or worse, one it is.
                const auto held = std::find (sounding.begin(), sounding.end(), noteKey);
                if (held == sounding.end())
                    continue;
                sounding.erase (held);
            }

            out.push_back ({ note.beat - start, note.message });
        }

        for (const auto noteKey : sounding)
            out.push_back ({ lastLine - start,
                       cm::MidiMessage::noteOff (noteKey / 128 + 1, noteKey % 128) });

        return out;
    }

private:
    mutable std::mutex notesLock;
    std::vector<RecentNote> notes;
};

} // namespace conspire::host
