#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <limits>
#include "PerfSupport.h"
#include <cr/PatternModel.h>
#include "Transport.h"

// ArpEngine — the arpeggiator, as a mode over the shared engine (baseline §18.8.5).
//
// It does not own a clock. Rate is steps per beat, exactly as a lane's is, and the step grid
// comes from the SAME transport the pattern scheduler reads — so an arp and a sequence agree
// about where beat three is, which is the whole reason the baseline insists on one timing
// authority.
//
// One deliberate accommodation: a held chord arpeggiates whether or not the transport is
// running. When it runs, the arp locks to its position (so the arp starts on the beat and
// stays there); when it is parked, the arp keeps counting from the same tempo. That is one
// clock used two ways, not two clocks — every step still lands on a transport-derived grid.
//
// HELD NOTES are the arp's input, so this sits AFTER the zone filter and the MIDI FX chain:
// what the part accepted and transformed is what gets arpeggiated. Latch keeps the set after
// the keys are released and replaces it wholesale when a fresh chord starts, which is what
// every hardware arp means by the word.
//
// The notes the arp emits are its own and are tracked as such: stopping, panicking, changing
// mode or losing the held set releases exactly what is sounding, at the sample where it
// happened. Nothing here allocates or locks.

namespace conspire::perf
{

class ArpEngine
{
public:
    static constexpr int maxHeld = 16;
    static constexpr int maxSounding = maxHeld * 4; // four playable octaves
    static constexpr int maxPatternSteps = 32;

    struct WalkSnapshot
    {
        std::array<int, maxHeld> notes {}, velocities {}, order {};
        int count {}, nextStep {}, nextWalk {};
        std::uint32_t seed {};
        std::uint16_t scale {};
        bool constrain {};
    };

    // Called while the insert rack holds its existing audio lock. Only the small
    // input and phase snapshot crosses threads. Forecasting happens after the lock.
    WalkSnapshot walkSnapshot() const noexcept
    {
        WalkSnapshot snapshot;
        snapshot.count = heldCount;
        snapshot.nextStep = stepCounter;
        snapshot.nextWalk = walkStep;
        snapshot.seed = randomState;
        snapshot.scale = mask.load();
        snapshot.constrain = constrain.load();
        for (int i = 0; i < heldCount; ++i)
        {
            const auto& key = held[(size_t) i];
            snapshot.notes[(size_t) i] = key.note;
            snapshot.velocities[(size_t) i] = key.velocity;
            snapshot.order[(size_t) i] = key.order;
        }
        return snapshot;
    }

    static std::array<int, 32> forecast (const ArpSettings& settings, const WalkSnapshot& snapshot)
    {
        std::array<int, 32> pitches;
        pitches.fill (-1);
        if (!snapshot.count) return pitches;
        ArpEngine shadow;
        shadow.setSettings (settings);
        shadow.setScaleMask (snapshot.scale);
        shadow.setConstrainToScale (snapshot.constrain);
        shadow.heldCount = snapshot.count;
        shadow.stepCounter = snapshot.nextStep;
        shadow.walkStep = snapshot.nextWalk;
        shadow.randomState = snapshot.seed;
        for (int i = 0; i < snapshot.count; ++i)
            shadow.held[(size_t) i] = { snapshot.notes[(size_t)i], (std::uint8_t) snapshot.velocities[(size_t)i], snapshot.order[(size_t)i] };
        MidiBuffer generated;
        for (int i = 0; i < (int) pitches.size(); ++i)
        {
            generated.clear();
            shadow.pendingCount = 0;
            shadow.releaseAll (generated, 0);
            shadow.emitStep (generated, snapshot.nextStep + i, i, 1, 0);
            for (const auto event : generated)
                if (const auto note = event.getMessage(); note.isNoteOn())
                {
                    pitches[(size_t)i] = note.getNoteNumber();
                    break;
                }
        }
        return pitches;
    }

    void setSettings (const ArpSettings& settings) noexcept
    {
        enabled.store (settings.enabled);
        mode.store ((int) settings.mode);
        stepsPerBeat.store (clampTo (1, 16, settings.stepsPerBeat));
        gate.store (clampTo (0.05f, 1.0f, settings.gate));
        swing.store (clampTo (0.0f, 0.75f, settings.swing));
        repeat.store (clampTo (1, 4, settings.repeat));
        transpose.store (clampTo (-12, 12, settings.transpose));
        inversion.store (clampTo (0, 15, settings.inversion));
        randomPercent.store (clampTo (0, 100, settings.randomPercent));
        octaves.store (clampTo (1, 4, settings.octaves));
        latch.store (settings.latch);

        // Velocity 0 is a REST — the step passes on the grid and nothing sounds — which is
        // what turns the accent list into a drawable pattern rather than a loudness curve.
        const auto count = std::min (maxPatternSteps, (int) settings.velocityPattern.size());
        for (int i = 0; i < count; ++i)
            velocities[(size_t) i].store ((std::uint8_t) clampTo (0, 127,
                                                                       settings.velocityPattern[i]));
        velocityCount.store (count);

        // The drawn melody (Mode::pattern): per step, a grid row into the held pool or an
        // offset row around the ground note (patternSemitones decides), -1 rest.
        const auto drawn = std::min (maxPatternSteps, (int) settings.degreePattern.size());
        for (int i = 0; i < drawn; ++i)
            degrees[(size_t) i].store (clampTo (-1, 63, settings.degreePattern[i]));
        degreeCount.store (drawn);
        semitoneRows.store (settings.patternSemitones);

        // The lane's other rows: repeats, ties, octave jumps and chance per step.
        const auto storeRow = [] (const std::vector<int>& from, auto& into, auto& length, int low, int high)
        {
            const auto n = std::min (maxPatternSteps, (int) from.size());
            for (int i = 0; i < n; ++i)
                into[(size_t) i].store (clampTo (low, high, from[i]));
            length.store (n);
        };
        storeRow(settings.notePattern,notes,noteCount,-1,127);
        storeRow(settings.kindPattern,kinds,kindCount,0,3);
        root.store(settings.rootNote);
        follow.store(settings.noteFollow=="off" ? 0 : settings.noteFollow=="chord" ? 2 : 1);
        accentAmount.store(settings.accent);
        octaveOrder.store(settings.octaveOrder=="down"?1:settings.octaveOrder=="up-down"?2:settings.octaveOrder=="interleaved"?3:0);
        resetBars.store(settings.resetBars);
        storeRow (settings.ratchetPattern, ratchets, ratchetCount, 1, maxRatchet);
        storeRow (settings.tiePattern, ties, tieCount, 0, 1);
        storeRow (settings.octavePattern, octaveJumps, octaveJumpCount, -10, 10);
        storeRow (settings.chancePattern, chances, chanceCount, 0, 100);
        stepScale.store (settings.feel == "triplet" ? 2.0 / 3.0 : settings.feel == "dotted" ? 1.5 : 1.0);
    }

    /** The scale the arp folds its notes into when the part asks it to; 0x0fff = chromatic. */
    void setScaleMask (std::uint16_t newMask) noexcept   { mask.store (newMask); }
    void setConstrainToScale (bool shouldConstrain) noexcept { constrain.store (shouldConstrain); }

    bool isEnabled() const noexcept                     { return enabled.load(); }

    /** The pattern step that last sounded (0-based), for the UI playhead; -1 while the arp
        is idle, disabled, or running without a drawn pattern. Any thread. */
    int patternStep() const noexcept                    { return livePatternStep.load(); }

    /** The notes the arp is sounding now, and every note it started since the last call, as a
        128-bit set (bit n of word n / 64). A step is often shorter than a screen's redraw, so a
        note that started and stopped between two reads still shows once. Any thread; the
        audio thread only sets and clears bits. */
    std::array<std::uint64_t, 2> takeNotes() noexcept
    {
        return { liveNotes[0].load() | startedNotes[0].exchange (0),
                 liveNotes[1].load() | startedNotes[1].exchange (0) };
    }

    /** Audio thread. Consumes note-ons/offs from `in` into the held set and writes the arp's
        own notes to `out`; non-note messages pass through. When the arp is off this is a
        straight copy, so a part can be switched live without a gap. */
    void process (const MidiBuffer& in, MidiBuffer& out,
                  const Transport::BlockTime& block, int numSamples)
    {
        out.clear();

        const bool on = enabled.load();

        if (! on)
        {
            if (anySounding())
                releaseAll (out, 0);
            heldCount = 0;
            releasedAll = true;
            pendingCount = 0;
            livePatternStep.store (-1);
            for (const auto e : in)
            {
                if (e.numBytes != 3) continue;
                auto msg = e.getMessage();
                if (msg.isNoteOnOrOff())
                {
                    auto& count = through[(size_t) msg.getChannel() - 1][(size_t) msg.getNoteNumber()];
                    if (msg.isNoteOn() && count < std::numeric_limits<unsigned short>::max()) ++count;
                    else if (msg.isNoteOff() && count) --count;
                }
                else if (msg.isAllNotesOff() || msg.isAllSoundOff()) through[(size_t) msg.getChannel() - 1].fill (0);
            }
            out.addEvents (in, 0, -1, 0);
            localPpq = block.playing ? block.endPpq : localPpq;
            return;
        }

        const bool keepLatched = latch.load();
        if (!keepLatched) refreshHeld (false);
        const auto start = block.playing ? block.startPpq : localPpq;
        // A seek changes the meaning of every absolute gate and ratchet deadline.
        // Keep the player's held chord for the next grid point at the new position.
        // Half a block of slack, as the note modules' clock allows (ModuleClock): a host that
        // ramps its tempo starts each block a little off where the last one's slope pointed.
        const auto span = block.ppqPerSample * (double) numSamples;
        const auto slack = std::max ({ 1.0e-8, block.ppqPerSample, std::max (span, lastSpan) * 0.5 });
        lastSpan = span;
        if (block.playing && std::abs (start - localPpq) > slack)
        {
            releaseAll (out, 0);
            pendingCount = 0;
            stepCounter = walkStep = 0;
            resetPeriod = -1;
            livePatternStep.store (-1);
        }
        const auto end = start + block.ppqPerSample * (numSamples - block.leadingSamples);
        localPpq = end;
        double cursor = start;
        for (const auto event : in)
        {
            if (event.numBytes != 3)
            {
                out.addEvent (event.data, event.numBytes, event.samplePosition);
                continue;
            }
            const auto msg = event.getMessage();
            if (msg.isNoteOnOrOff() || msg.isAllNotesOff() || msg.isAllSoundOff())
            {
                const int elapsed = clampTo (0, numSamples - block.leadingSamples,
                                                   event.samplePosition - block.leadingSamples);
                const double edge = start + elapsed * block.ppqPerSample;
                if (edge > cursor) renderWindow (out, start, cursor, edge, block, numSamples);
                cursor = edge;
                if (msg.isNoteOn())
                    addHeld (msg.getNoteNumber(), msg.getVelocity(), msg.getChannel());
                else if (msg.isNoteOff())
                {
                    auto& passed = through[(size_t) msg.getChannel() - 1][(size_t) msg.getNoteNumber()];
                    if (passed > 0) { --passed; out.addEvent (msg, event.samplePosition); }
                    else removeHeld (msg.getNoteNumber(), msg.getChannel(), keepLatched);
                }
                else
                {
                    const auto channel = (size_t) msg.getChannel() - 1;
                    through[channel].fill (0);
                    for (int i = 0; i < heldCount; ++i)
                    {
                        held[(size_t) i].pressed[channel] = 0;
                        held[(size_t) i].owners &= ~(1u << channel);
                    }
                    refreshHeld (keepLatched);
                    if (!heldCount) releaseAll (out, event.samplePosition);
                    out.addEvent (msg, event.samplePosition);
                }
            }
            else out.addEvent (msg, event.samplePosition);
        }
        if (end > cursor) renderWindow (out, start, cursor, end, block, numSamples);

    }

    /** Releases everything the arp is sounding and forgets the held set. */
    void allNotesOff (MidiBuffer& out, int position)
    {
        pendingCount = 0;
        for (size_t channel = 0; channel < through.size(); ++channel)
            for (int note = 0; note < 128; ++note)
            {
                auto& count = through[channel][(size_t) note];
                while (count) { out.addEvent (MidiMessage::noteOff ((int) channel + 1, note), position); --count; }
            }
        releaseAll (out, position);
        heldCount = 0;
        releasedAll = true;
        livePatternStep.store (-1);
    }

private:
    struct Held
    {
        int note = 0;
        std::uint8_t velocity = 100;
        int order = 0;
        std::array<unsigned short, 16> pressed {};
        unsigned owners = 0;
        bool down() const noexcept
        {
            return std::any_of (pressed.begin(), pressed.end(), [] (auto count) { return count != 0; });
        }
    };
    struct Sounding { bool active = false; int note = 0; double releasePpq = 0.0; };

    void refreshHeld (bool keepLatched) noexcept
    {
        auto first = held.begin();
        const auto end = std::remove_if (first, first + heldCount, [keepLatched] (const Held& key)
        { return !key.down() && !(keepLatched && key.owners); });
        heldCount = (int) (end - first);
        releasedAll = std::none_of (first, end, [] (const Held& key) { return key.down(); });
        if (heldCount == 0) { pendingCount = 0; livePatternStep.store (-1); }
    }

    void addHeld (int note, std::uint8_t velocity, int channel) noexcept
    {
        if (releasedAll)
        {
            heldCount = pendingCount = 0;
            releasedAll = false;
            stepCounter = walkStep = 0;
            resetPeriod = -1;
        }
        const auto ch = (size_t) channel - 1;
        for (int i = 0; i < heldCount; ++i)
        {
            auto& key = held[(size_t) i];
            if (key.note != note) continue;
            if (key.pressed[ch] != std::numeric_limits<unsigned short>::max()) ++key.pressed[ch];
            key.owners |= 1u << ch;
            return;
        }
        if (heldCount >= maxHeld) return;
        auto& key = held[(size_t) heldCount++];
        key = { note, velocity, orderCounter++ };
        key.pressed[ch] = 1;
        key.owners = 1u << ch;
        sortHeld();
    }

    void removeHeld (int note, int channel, bool keepLatched) noexcept
    {
        for (int i = 0; i < heldCount; ++i)
        {
            auto& key = held[(size_t) i];
            auto& count = key.pressed[(size_t) channel - 1];
            if (key.note != note || count == 0) continue;
            --count;
            if (!keepLatched && !count) key.owners &= ~(1u << (channel - 1));
            refreshHeld (keepLatched);
            return;
        }
    }

    // Repeatedly advancing a small audio buffer can round an exact grid endpoint
    // just past the beat. Treat a millionth of a sample as the same timestamp.
    static bool beforeBoundary (double eventPpq, double boundary, const Transport::BlockTime& block) noexcept
    {
        return eventPpq < boundary - block.ppqPerSample * 1.0e-6;
    }

    void renderWindow (MidiBuffer& out, double blockStart, double from, double to,
                       const Transport::BlockTime& block, int numSamples)
    {
        const auto renderHitsBefore = [&] (double boundary)
        {
            while (pendingCount > 0)
            {
                if (!beforeBoundary (pending.front().ppq, boundary, block)) break;
                std::pop_heap (pending.begin(), pending.begin() + pendingCount, laterHit);
                const auto hit = pending[(size_t) --pendingCount];
                releaseDue (out, blockStart, hit.ppq, block, numSamples);
                startNote (out, hit.note, hit.velocity, hit.releasePpq,
                           offsetFor (std::max (from, hit.ppq), blockStart, block, numSamples));
            }
            releaseDue (out, blockStart, boundary, block, numSamples);
        };
        if (heldCount > 0)
        {
            const auto stepPpq = stepScale.load() / (double) stepsPerBeat.load();
            const auto swingAmount = (double) swing.load();
            const int first = std::max (0, (int) std::floor (from / stepPpq) - 1);
            const int last = (int) std::ceil (to / stepPpq);
            for (int step = first; step <= last; ++step)
            {
                const double ppq = (step + (step % 2) * swingAmount * .5) * stepPpq;
                if (beforeBoundary (ppq, from, block) || !beforeBoundary (ppq, to, block)) continue;
                renderHitsBefore (ppq);
                const int bars = resetBars.load();
                if (bars > 0)
                {
                    const int period = (int) std::floor (ppq / (bars * std::max (.125, block.barPpq)));
                    if (period != resetPeriod) { stepCounter = walkStep = 0; resetPeriod = period; }
                }
                emitStep (out, step, ppq, stepPpq, offsetFor (ppq, blockStart, block, numSamples));
            }
        }
        renderHitsBefore (to);
    }

    void sortHeld() noexcept
    {
        // Insertion sort by pitch: at most sixteen entries, no allocation, stable enough that
        // `order` mode can still recover the played sequence from its own field.
        for (int i = 1; i < heldCount; ++i)
        {
            auto value = held[(size_t) i];
            int j = i - 1;
            while (j >= 0 && held[(size_t) j].note > value.note)
            {
                held[(size_t) (j + 1)] = held[(size_t) j];
                --j;
            }
            held[(size_t) (j + 1)] = value;
        }
    }

    /** The note this step plays, by mode; also fills `chordAll` for chord mode. */
    int noteForStep (int step, std::uint8_t& velocityOut, bool& chordAll) const noexcept
    {
        const auto count = heldCount;
        const auto octaveCount = octaves.load();
        const auto total = count * octaveCount;
        chordAll = false;

        if (count <= 0 || total <= 0)
            return -1;

        step /= repeat.load();
        int index = 0;
        switch ((ArpSettings::Mode) mode.load())
        {
            case ArpSettings::Mode::up:
            case ArpSettings::Mode::pattern:   // an empty drawing falls back to the up walk
                index = step % total;
                break;

            case ArpSettings::Mode::down:
                index = total - 1 - (step % total);
                break;

            case ArpSettings::Mode::upDown:
            {
                // Endpoints played once: the classic 1-2-3-2 shape rather than 1-2-3-3-2-1.
                const auto span = std::max (1, total * 2 - 2);
                const auto position = step % span;
                index = position < total ? position : span - position;
                break;
            }

            case ArpSettings::Mode::downUp:
            {
                const auto span = std::max (1, total * 2 - 2);
                const auto position = step % span;
                const auto up = position < total ? position : span - position;
                index = total - 1 - up;
                break;
            }

            case ArpSettings::Mode::order:
                index = step % total;
                break;

            case ArpSettings::Mode::upDownDouble:
            {
                const auto pos = step % (2 * total);
                index = pos < total ? pos : 2 * total - 1 - pos;
                break;
            }
            case ArpSettings::Mode::converge:
            case ArpSettings::Mode::diverge:
            {
                // Converge takes the two outer notes then moves inward. Diverge
                // reverses that walk, including for chords with an even note count.
                auto pos = step % total;
                if ((ArpSettings::Mode) mode.load() == ArpSettings::Mode::diverge) pos = total - 1 - pos;
                index = pos % 2 == 0 ? pos / 2 : total - 1 - pos / 2;
                break;
            }
            case ArpSettings::Mode::pinky:
                index = step % 2 != 0 ? total - 1 : (step / 2) % std::max (1, total - 1);
                break;
            case ArpSettings::Mode::thumb:
                index = total == 1 || step % 2 == 0 ? 0 : 1 + (step / 2) % (total - 1);
                break;

            case ArpSettings::Mode::random:
                index = (int) (deterministicRandom (step) % (std::uint32_t) total);
                break;

            case ArpSettings::Mode::chord:
                chordAll = true;
                index = 0;
                break;
        }

        if (! chordAll && randomPercent.load() > (int) (deterministicRandom (step + 32771) % 100u))
            index = (int) (deterministicRandom (step + 8191) % (unsigned) total);
        index = clampTo (0, total - 1, index);
        const int order=octaveOrder.load();
        int octave=order==3 ? index%octaveCount : index/count;
        if(order==1 || (order==2 && (step/total)%2==1)) octave=octaveCount-1-octave;
        if(order==3) index=index/octaveCount;
        const auto shift = std::min (inversion.load(), count - 1);
        int keyIndex = index % count;
        if ((ArpSettings::Mode) mode.load() == ArpSettings::Mode::order)
        {
            std::array<int, maxHeld> arrivals {};
            for (int i = 0; i < count; ++i) arrivals[(size_t) i] = i;
            std::sort (arrivals.begin(), arrivals.begin() + count, [&] (int a, int b)
            { return held[(size_t) a].order < held[(size_t) b].order; });
            keyIndex = arrivals[(size_t) keyIndex];
        }
        const auto within = (keyIndex + shift) % count;
        const auto lifted = within < shift ? 12 : 0;
        velocityOut = held[(size_t) within].velocity;
        return held[(size_t) within].note + octave * 12 + lifted;
    }

    static int offsetFor (double ppq, double startPpq, const Transport::BlockTime& block,
                          int numSamples) noexcept
    {
        return block.playing ? block.sampleFor (ppq, numSamples)
                             : clampTo (0, std::max (0, numSamples - 1),
                                             (int) ((ppq - startPpq)
                                                     / std::max (1.0e-9, block.ppqPerSample)));
    }

    /** Reads row `row` of the lane at `lane`, or `fallback` when the row is empty. */
    template <typename Row, typename Count>
    static int laneValue (const Row& row, const Count& count, int lane, int fallback) noexcept
    {
        const auto n = count.load();
        return n > 0 ? (int) row[(size_t) (lane % n)].load() : fallback;
    }

    void emitStep (MidiBuffer& out, int step, double stepTime, double stepPpq, int offset)
    {

        // Where this step sits on the lane, read before anything below moves the counter.
        const auto lane = stepCounter;
        const int kind = laneValue (kinds, kindCount, lane, 0);
        if (kind == 3)
        {
            livePatternStep.store (lane % std::max (1, kindCount.load()));
            ++stepCounter;
            return;
        }

        // A typed tie continues the preceding note. Compute its release while scheduling
        // that note, including the odd-step swing offset at the far end of the tie.
        int heldSteps = 0;
        while (heldSteps < kindCount.load() && laneValue (kinds, kindCount, lane + heldSteps + 1, 0) == 3)
            ++heldSteps;
        const auto hits = laneValue (ratchets, ratchetCount, lane, 1);
        const auto tied = laneValue (ties, tieCount, lane, 0) != 0;
        const auto jump = laneValue (octaveJumps, octaveJumpCount, lane, 0) * 12;
        const auto chance = laneValue (chances, chanceCount, lane, 100);

        // A tie holds to just past the next step's start, so the two overlap (legato) and a
        // mono synth glides instead of retriggering. Ratchets split the step evenly; the gate
        // applies to each hit, and a tie stretches only the last.
        const double nextStep = stepTime + stepPpq * (1.0 + ((step & 1) ? -0.5 : 0.5) * swing.load());
        const auto hitPpq = (nextStep - stepTime) / (double) hits;
        const auto hitGate = (double) gate.load() * hitPpq;
        const auto releaseOf = [&] (int hit)
        {
            if (heldSteps > 0 && hit == hits - 1)
            {
                const double swingOffset = swing.load() * 0.5 * stepPpq;
                return stepTime + (heldSteps + 1) * stepPpq
                     + (((step + heldSteps + 1) % 2) - (step % 2)) * swingOffset;
            }
            if (tied && hit == hits - 1)
                return nextStep + 0.02 * stepPpq;
            return stepTime + (double) hit * hitPpq + hitGate;
        };
        const auto releasePpq = releaseOf (0);

        const bool patternMode = (ArpSettings::Mode) mode.load() == ArpSettings::Mode::pattern
                                   && (noteCount.load()>0 || degreeCount.load()>0);

        std::uint8_t velocity = 100;
        bool chordAll = false;
        int note = -1;

        if (patternMode)
        {
            // The drawn melody: this step's degree indexes the same pitch-sorted,
            // octave-extended pool the walk modes read — degree 0 is the lowest held note,
            // past the pool clamps to the top, and -1 is a drawn rest.
            const auto count = heldCount;
            const auto total = count * octaves.load();
            if (count <= 0 || total <= 0)
                return;

            const bool placed=noteCount.load()>0;
            const auto position=stepCounter%std::max(1,placed?noteCount.load():degreeCount.load());
            const auto degree=placed?notes[(size_t)position].load():degrees[(size_t)position].load();
            livePatternStep.store (position);
            if (degree < 0)
            {
                ++stepCounter;
                return;
            }

            if (placed)
            {
                velocity=held[0].velocity;
                note=clampTo(0,127,degree+(follow.load()==0?0:held[0].note-root.load()));
                if(follow.load()==2)
                {
                    int nearest=held[0].note, distance=128;
                    for(int i=0;i<count;++i)
                        for(int n=held[(size_t)i].note%12;n<=127;n+=12)
                            if(std::abs(n-note)<distance){nearest=n;distance=std::abs(n-note);}
                    note=nearest;
                }
            }
            else if (semitoneRows.load())
            {
                // Free mode: the row is an offset around the GROUND note — the lowest held
                // key, since the held set is pitch-sorted. Row 12 is the ground itself, so
                // the drawing spans an octave down to an octave up and transposes with the
                // finger. Octaves are the drawing's own business here.
                velocity = held[0].velocity;
                note = clampTo (0, 127, held[0].note + (degree - 12));
            }
            else
            {
                const auto index = clampTo (0, total - 1, degree);
                velocity = held[(size_t) (index % count)].velocity;
                note = held[(size_t) (index % count)].note + (index / count) * 12;
            }
        }
        else
        {
            note = noteForStep (walkStep, velocity, chordAll);
            if (note < 0)
                return;
        }

        // The playhead follows the lane: its longest row in use (the UI keeps them equal).
        const auto laneLength = std::max ({ velocityCount.load(), ratchetCount.load(), tieCount.load(),
                                            std::max (octaveJumpCount.load(), chanceCount.load()) });
        if (! patternMode && laneLength > 0)
            livePatternStep.store (lane % laneLength);

        const auto patternCount = velocityCount.load();
        if (patternCount > 0)
        {
            const auto patternIndex = stepCounter % patternCount;
            const auto patternVelocity = velocities[(size_t) patternIndex].load();
            ++stepCounter;
            if (patternVelocity == 0)
                return;   // a rest: the grid advances, nothing sounds
            velocity = patternVelocity;
        }
        else
        {
            ++stepCounter;
        }

        // Chance is rolled after the lane has moved on, so a skipped step still counts.
        if (chance < 100 && (int) (nextRandom() % 100u) >= chance)
            return;

        if(kind==2) chordAll=true;
        if (kind != 2)
            ++walkStep;
        const auto scale = constrain.load() ? mask.load() : (std::uint16_t) 0x0fff;
        const auto play = [&] (int n, std::uint8_t strength)
        {
            if (kind == 1) strength = (std::uint8_t) std::min (127, (int) strength + accentAmount.load());
            const auto pitch = clampTo (0, 127, constrainNoteToScale (n + transpose.load(), scale) + jump);
            startNote (out, pitch, strength, releasePpq, offset);
            for (int hit = 1; hit < hits; ++hit)
                if (pendingCount < maxPending)
                {
                    pending[(size_t) pendingCount++] = { stepTime + (double) hit * hitPpq, pitch,
                                                         strength, releaseOf (hit) };
                    std::push_heap (pending.begin(), pending.begin() + pendingCount, laterHit);
                }
        };

        if (chordAll)
        {
            const auto octaveCount = octaves.load();
            for (int octave = 0; octave < octaveCount; ++octave)
                for (int i = 0; i < heldCount; ++i)
                    play (held[(size_t) i].note + octave * 12 + (i < std::min (inversion.load(), heldCount - 1) ? 12 : 0),
                          patternCount > 0 ? velocity : held[(size_t) i].velocity);
            return;
        }

        play (note, velocity);
    }

    std::uint32_t nextRandom() noexcept
    {
        randomState ^= randomState << 13;
        randomState ^= randomState >> 17;
        randomState ^= randomState << 5;
        return randomState;
    }

    void startNote (MidiBuffer& out, int note, std::uint8_t velocity, double releasePpq,
                    int offset)
    {
        note = clampTo (0, 127, note);

        for (auto& slot : sounding)
            if (slot.active && slot.note == note)
            {
                out.addEvent (MidiMessage::noteOff (1, note), offset);
                slot.active = false;
                markNote (note, false);
            }

        for (auto& slot : sounding)
        {
            if (slot.active)
                continue;
            slot = { true, note, releasePpq };
            out.addEvent (MidiMessage::noteOn (1, note, velocity), offset);
            markNote (note, true);
            return;
        }
    }

    void releaseDue (MidiBuffer& out, double startPpq, double endPpq,
                     const Transport::BlockTime& block, int numSamples)
    {
        for (auto& slot : sounding)
        {
            if (!slot.active || !beforeBoundary (slot.releasePpq, endPpq, block))
                continue;

            const auto at = std::max (slot.releasePpq, startPpq);
            const auto offset = block.playing
                                  ? block.sampleFor (at, numSamples)
                                  : clampTo (0, std::max (0, numSamples - 1),
                                                  (int) ((at - startPpq)
                                                          / std::max (1.0e-9, block.ppqPerSample)));
            out.addEvent (MidiMessage::noteOff (1, slot.note), offset);
            slot.active = false;
            markNote (slot.note, false);
        }
    }

    void releaseAll (MidiBuffer& out, int position)
    {
        for (auto& slot : sounding)
        {
            if (! slot.active)
                continue;
            out.addEvent (MidiMessage::noteOff (1, slot.note), position);
            slot.active = false;
            markNote (slot.note, false);
        }
    }

    // takeNotes' sets: lock-free bit operations, so the audio thread never waits on a reader.
    void markNote (int note, bool on) noexcept
    {
        const auto word = (std::size_t) ((note >> 6) & 1);
        const auto bit = std::uint64_t { 1 } << (note & 63);
        if (on)
        {
            liveNotes[word].fetch_or (bit, std::memory_order_relaxed);
            startedNotes[word].fetch_or (bit, std::memory_order_relaxed);
        }
        else
            liveNotes[word].fetch_and (~bit, std::memory_order_relaxed);
    }

    bool anySounding() const noexcept
    {
        for (const auto& slot : sounding)
            if (slot.active)
                return true;
        return false;
    }

    std::uint32_t deterministicRandom (int step) const noexcept
    {
        std::uint32_t h = (std::uint32_t) (step * 0x9e3779b9) ^ (std::uint32_t) (heldCount * 0x85ebca6b);
        h ^= h >> 16; h *= 0x7feb352d;
        h ^= h >> 15; h *= 0x846ca68b;
        h ^= h >> 16;
        return h;
    }

    std::array<Held, maxHeld> held {};
    std::array<Sounding, maxSounding> sounding {};

    std::array<std::array<unsigned short, 128>, 16> through {};
    int heldCount = 0;
    int orderCounter = 0;
    int stepCounter = 0, walkStep = 0, resetPeriod = -1;
    std::array<std::atomic<int>,maxPatternSteps> notes {}, kinds {};
    std::atomic<int> root{60},follow{1},accentAmount{20},octaveOrder{0},resetBars{0},noteCount{0},kindCount{0};
    bool releasedAll = true;
    double localPpq = 0.0;
    double lastSpan = 0.0;      // beats the block before this one covered

    std::atomic<bool> enabled { false };
    std::atomic<int> mode { 0 };
    std::atomic<int> stepsPerBeat { 4 };
    std::atomic<float> gate { 0.5f };
    std::atomic<float> swing { 0.0f };
    std::atomic<int> octaves { 1 }, repeat { 1 }, transpose { 0 }, inversion { 0 }, randomPercent { 0 };
    std::atomic<bool> latch { false };
    std::atomic<bool> constrain { false };
    std::atomic<std::uint16_t> mask { 0x0fff };
    std::array<std::atomic<std::uint8_t>, maxPatternSteps> velocities {};
    std::atomic<int> velocityCount { 0 };
    std::array<std::atomic<int>, maxPatternSteps> degrees {};
    std::atomic<int> degreeCount { 0 };
    std::atomic<bool> semitoneRows { false };
    std::atomic<int> livePatternStep { -1 };
    std::array<std::atomic<std::uint64_t>, 2> liveNotes {}, startedNotes {};

    static constexpr int maxRatchet = 4;
    static constexpr int maxPending = maxSounding * (maxRatchet - 1);
    struct PendingHit { double ppq = 0.0; int note = 0; std::uint8_t velocity = 100; double releasePpq = 0.0; };
    static bool laterHit (const PendingHit& a, const PendingHit& b) noexcept
    {
        if (a.ppq != b.ppq) return a.ppq > b.ppq;
        return a.note > b.note;
    }
    std::array<PendingHit, maxPending> pending {};   // audio thread only
    int pendingCount = 0;
    std::uint32_t randomState = 0x2545f491u;

    std::array<std::atomic<int>, maxPatternSteps> ratchets {};
    std::atomic<int> ratchetCount { 0 };
    std::array<std::atomic<int>, maxPatternSteps> ties {};
    std::atomic<int> tieCount { 0 };
    std::array<std::atomic<int>, maxPatternSteps> octaveJumps {};
    std::atomic<int> octaveJumpCount { 0 };
    std::array<std::atomic<int>, maxPatternSteps> chances {};
    std::atomic<int> chanceCount { 0 };
    std::atomic<double> stepScale { 1.0 };
};

} // namespace conspire::perf
