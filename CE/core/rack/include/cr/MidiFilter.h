// cr/MidiFilter.h — one rack part's MIDI acceptance zone and its real-time gate.
//
// The rules, shared by the saved document (RackModel.h) and the audio thread:
//   channel        0 accepts every channel (Omni); 1..16 accepts exactly that channel.
//   keyLow/High    inclusive zone tested against the INCOMING note number, before transpose.
//   velocityLow/High  inclusive, tested on note-ons only (a note-off's velocity is not a filter).
//   transpose      semitones added after acceptance; a result outside 0..127 drops the note-on.
//
// THE INVARIANT: a note-off reaches the destination that received the matching note-on, even
// when the rules changed in between. Acceptance is decided at note-on time and remembered: the
// table maps (source channel, source note) to the note actually sent, and a note-off consults
// the table, never the current rules.
//
// THREADING. setRules/setEnabled/requestPanic/requestClear are safe from any thread (one packed
// atomic word and flags read at the top of process()). The table is touched only in process().
//
// PANIC sends a note-off for every tracked note plus all-notes-off and all-sound-off on every
// channel, then forgets: for a destination that stays. CLEAR only forgets: for a destination
// being destroyed, which never played the notes the new one would be told to release.

#pragma once

#include "Midi.h"

#include <atomic>
#include <cstdint>

namespace cr
{

struct PartMidiRules
{
    int channel = 0;        // 0 = Omni
    int keyLow = 0;
    int keyHigh = 127;
    int velocityLow = 1;
    int velocityHigh = 127;
    int transpose = 0;

    bool operator== (const PartMidiRules&) const = default;
};

class PartMidiFilter
{
public:
    PartMidiFilter() { setRules (PartMidiRules()); }

    void setRules (const PartMidiRules& r) noexcept { packed.store (pack (r)); }

    /** Disabling asks for a panic: the notes already through must not ring on behind a gate
        that no longer opens. */
    void setEnabled (bool shouldBeEnabled) noexcept
    {
        const bool was = enabled.exchange (shouldBeEnabled);
        if (was && ! shouldBeEnabled)
            panicRequested.store (true);
    }

    bool isEnabled() const noexcept   { return enabled.load(); }
    void requestPanic() noexcept      { panicRequested.store (true); }
    void requestClear() noexcept      { clearRequested.store (true); }

    /** Audio thread: filters `in` into `out` (out is cleared first). */
    void process (const MidiEvents& in, MidiEvents& out) noexcept
    {
        out.clear();

        if (clearRequested.exchange (false))
            forget();
        if (panicRequested.exchange (false))
            emitPanic (out, 0);

        const auto rules = unpack (packed.load());
        const bool on = enabled.load();

        for (const auto event : in)
        {
            const int time = event.time;
            if (event.isNoteOn())
            {
                if (! on) continue;
                const int channel = event.channel(), note = event.note(), velocity = event.velocity();
                if (rules.channel != 0 && channel != rules.channel) continue;
                if (note < rules.keyLow || note > rules.keyHigh) continue;
                if (velocity < rules.velocityLow || velocity > rules.velocityHigh) continue;
                const int transposed = note + rules.transpose;
                if (transposed < 0 || transposed > 127) continue;

                // A retrigger with no off between: if transpose moved since the first note-on,
                // overwriting the table would orphan the note already sent. Off it first.
                auto& slot = sent[channel - 1][note];
                if (slot != 0 && (int) slot - 1 != transposed)
                    out.noteOff (time, channel, (int) slot - 1);
                slot = (std::uint8_t) (transposed + 1);
                out.noteOn (time, channel, transposed, velocity);
            }
            else if (event.isNoteOff())
            {
                const int channel = event.channel(), note = event.note();
                auto& tracked = sent[channel - 1][note];
                if (tracked != 0)
                {
                    out.noteOff (time, channel, (int) tracked - 1, event.kind() == 0x80 ? event.velocity() : 0);
                    tracked = 0;
                }
            }
            else if (event.isPolyPressure())
            {
                const int pitch = sent[event.channel() - 1][event.note()];
                if (pitch != 0 && on)
                    out.add (time, event.status(), (std::uint8_t) (pitch - 1), (std::uint8_t) event.byte2());
            }
            else if (event.channel() > 0)
            {
                // Controllers, pitch wheel, channel pressure, programs: gated by channel only.
                if (on && (rules.channel == 0 || event.channel() == rules.channel))
                    out.add (event);
            }
            else if (on)
            {
                out.add (event);   // system messages pass while the part is enabled
            }
        }
    }

    void emitPanic (MidiEvents& out, int time) noexcept
    {
        for (int channel = 1; channel <= 16; ++channel)
        {
            for (int note = 0; note < 128; ++note)
            {
                auto& tracked = sent[channel - 1][note];
                if (tracked != 0)
                {
                    out.noteOff (time, channel, (int) tracked - 1);
                    tracked = 0;
                }
            }
            out.controller (time, channel, 123, 0);
            out.controller (time, channel, 120, 0);
        }
    }

private:
    void forget() noexcept
    {
        for (auto& channel : sent)
            for (auto& note : channel)
                note = 0;
    }

    static std::uint64_t pack (const PartMidiRules& r) noexcept
    {
        return  ((std::uint64_t) (std::uint8_t) r.channel)
              | ((std::uint64_t) (std::uint8_t) r.keyLow       << 8)
              | ((std::uint64_t) (std::uint8_t) r.keyHigh      << 16)
              | ((std::uint64_t) (std::uint8_t) r.velocityLow  << 24)
              | ((std::uint64_t) (std::uint8_t) r.velocityHigh << 32)
              | ((std::uint64_t) (std::uint8_t) (std::int8_t) r.transpose << 40);
    }

    static PartMidiRules unpack (std::uint64_t p) noexcept
    {
        PartMidiRules r;
        r.channel      = (int) (p & 0xff);
        r.keyLow       = (int) ((p >> 8) & 0xff);
        r.keyHigh      = (int) ((p >> 16) & 0xff);
        r.velocityLow  = (int) ((p >> 24) & 0xff);
        r.velocityHigh = (int) ((p >> 32) & 0xff);
        r.transpose    = (int) (std::int8_t) ((p >> 40) & 0xff);
        return r;
    }

    std::uint8_t sent[16][128] {};   // (source channel, source note) -> sent note + 1; 0 = silent
    std::atomic<std::uint64_t> packed { 0 };
    std::atomic<bool> enabled { true };
    std::atomic<bool> panicRequested { false };
    std::atomic<bool> clearRequested { false };
};

} // namespace cr
