#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <limits>
#include <juce_audio_basics/juce_audio_basics.h>
#include "PatternModel.h"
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

namespace ceditor::perf
{

class ArpEngine
{
public:
    static constexpr int maxHeld = 16;
    static constexpr int maxSounding = 32;
    static constexpr int maxPatternSteps = 32;

    struct WalkSnapshot
    {
        std::array<int, maxHeld> notes {}, velocities {}, order {};
        int count {}, nextStep {}, nextWalk {};
        juce::uint32 seed {};
        juce::uint16 scale {};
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
            shadow.held[(size_t) i] = { snapshot.notes[(size_t)i], (juce::uint8) snapshot.velocities[(size_t)i], snapshot.order[(size_t)i] };
        juce::MidiBuffer generated;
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
        stepsPerBeat.store (juce::jlimit (1, 16, settings.stepsPerBeat));
        gate.store (juce::jlimit (0.05f, 1.0f, settings.gate));
        swing.store (juce::jlimit (0.0f, 0.75f, settings.swing));
        repeat.store (juce::jlimit (1, 4, settings.repeat));
        transpose.store (juce::jlimit (-12, 12, settings.transpose));
        inversion.store (juce::jlimit (0, 15, settings.inversion));
        randomPercent.store (juce::jlimit (0, 100, settings.randomPercent));
        octaves.store (juce::jlimit (1, 4, settings.octaves));
        latch.store (settings.latch);

        // Velocity 0 is a REST — the step passes on the grid and nothing sounds — which is
        // what turns the accent list into a drawable pattern rather than a loudness curve.
        const auto count = juce::jmin (maxPatternSteps, settings.velocityPattern.size());
        for (int i = 0; i < count; ++i)
            velocities[(size_t) i].store ((juce::uint8) juce::jlimit (0, 127,
                                                                       settings.velocityPattern[i]));
        velocityCount.store (count);

        // The drawn melody (Mode::pattern): per step, a grid row into the held pool or an
        // offset row around the ground note (patternSemitones decides), -1 rest.
        const auto drawn = juce::jmin (maxPatternSteps, settings.degreePattern.size());
        for (int i = 0; i < drawn; ++i)
            degrees[(size_t) i].store (juce::jlimit (-1, 63, settings.degreePattern[i]));
        degreeCount.store (drawn);
        semitoneRows.store (settings.patternSemitones);

        // The lane's other rows: repeats, ties, octave jumps and chance per step.
        const auto storeRow = [] (const juce::Array<int>& from, auto& into, auto& count, int low, int high)
        {
            const auto n = juce::jmin (maxPatternSteps, from.size());
            for (int i = 0; i < n; ++i)
                into[(size_t) i].store (juce::jlimit (low, high, from[i]));
            count.store (n);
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
    void setScaleMask (juce::uint16 newMask) noexcept   { mask.store (newMask); }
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
    void process (const juce::MidiBuffer& in, juce::MidiBuffer& out,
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
            out.addEvents (in, 0, -1, 0);
            localPpq = block.playing ? block.endPpq : localPpq;
            return;
        }

        // The arp swallows the notes it is arpeggiating and passes everything else.
        for (const auto metadata : in)
        {
            const auto message = metadata.getMessage();
            if (message.isNoteOn())
                addHeld (message.getNoteNumber(), message.getVelocity());
            else if (message.isNoteOff())
                removeHeld (message.getNoteNumber());
            else
                out.addEvent (message, metadata.samplePosition);
        }

        // Position: locked to the transport while it runs, free-counting from the same tempo
        // when it does not.
        const auto blockPpq = block.ppqPerSample * (numSamples - block.leadingSamples);
        const auto startPpq = block.playing ? block.startPpq : localPpq;
        const auto endPpq = startPpq + blockPpq;
        localPpq = endPpq;

        releaseDue (out, startPpq, endPpq, block, numSamples);

        if (heldCount == 0)
        {
            pendingCount = 0;   // the keys are up: the rest of a ratchet goes with them
            livePatternStep.store (-1);
            return;
        }

        const auto stepPpq = stepScale.load() / (double) stepsPerBeat.load();
        const auto swingAmount = (double) swing.load();

        // Which step indices could land in this window, swing included.
        const auto firstStep = (int) std::floor ((startPpq - stepPpq) / stepPpq);
        const auto lastStep = (int) std::ceil (endPpq / stepPpq);

        for (int step = firstStep; step <= lastStep; ++step)
        {
            if (step < 0)
                continue;

            auto stepTime = (double) step * stepPpq;
            if ((step % 2) == 1)
                stepTime += stepPpq * swingAmount * 0.5;

            if (stepTime < startPpq || stepTime >= endPpq)
                continue;

            const int bars=resetBars.load();
            if (bars>0)
            {
                const int period=(int)std::floor(stepTime/(bars*juce::jmax(.125,block.barPpq)));
                if(period!=resetPeriod) {stepCounter=walkStep=0;resetPeriod=period;}
            }
            emitStep (out, step, stepTime, stepPpq,
                      offsetFor (stepTime, startPpq, block, numSamples));
        }

        // Ratchet hits later in their step, as their time comes (this block or a later one).
        for (int i = 0; i < pendingCount;)
        {
            auto& hit = pending[(size_t) i];
            if (hit.ppq >= endPpq)
            {
                ++i;
                continue;
            }
            startNote (out, hit.note, hit.velocity, hit.releasePpq,
                       offsetFor (juce::jmax (hit.ppq, startPpq), startPpq, block, numSamples));
            pending[(size_t) i] = pending[(size_t) --pendingCount];
        }
    }

    /** Releases everything the arp is sounding and forgets the held set. */
    void allNotesOff (juce::MidiBuffer& out, int position)
    {
        pendingCount = 0;
        releaseAll (out, position);
        heldCount = 0;
        releasedAll = true;
        livePatternStep.store (-1);
    }

private:
    struct Held { int note = 0; juce::uint8 velocity = 100; int order = 0; };
    struct Sounding { bool active = false; int note = 0; double releasePpq = 0.0; };

    void addHeld (int note, juce::uint8 velocity) noexcept
    {
        // A fresh chord (nothing currently held, or latch has parked the last one) replaces
        // the set and restarts the sequence — the hardware behaviour players expect.
        if (releasedAll)
        {
            heldCount = 0;
            releasedAll = false;
            stepCounter = walkStep = 0;
            resetPeriod=-1;
            // A fresh chord restarts the SEQUENCE while the grid keeps running: the first
            // step of the new chord is the mode's first note, wherever the beat happens to
            // be. Timing stays locked to the transport; only the walk restarts.

        }

        ++keysPressed;

        for (int i = 0; i < heldCount; ++i)
            if (held[(size_t) i].note == note)
                return;

        if (heldCount >= maxHeld)
            return;

        held[(size_t) heldCount] = { note, velocity, orderCounter++ };
        ++heldCount;
        sortHeld();
    }

    void removeHeld (int note) noexcept
    {
        if (latch.load())
        {
            // Latched: the key going up does not take the note with it, but it does mean the
            // next key press starts a new chord.
            bool anyStillDown = false;
            for (int i = 0; i < heldCount; ++i)
                if (held[(size_t) i].note != note)
                    anyStillDown = true;
            keysDown = juce::jmax (0, keysDown - 1);
            if (keysDown == 0)
                releasedAll = true;
            juce::ignoreUnused (anyStillDown);
            return;
        }

        for (int i = 0; i < heldCount; ++i)
        {
            if (held[(size_t) i].note != note)
                continue;

            for (int j = i; j + 1 < heldCount; ++j)
                held[(size_t) j] = held[(size_t) (j + 1)];
            --heldCount;
            break;
        }

        if (heldCount == 0)
            releasedAll = true;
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
        keysDown = heldCount;
    }

    /** The note this step plays, by mode; also fills `chordAll` for chord mode. */
    int noteForStep (int step, juce::uint8& velocityOut, bool& chordAll) const noexcept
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
                const auto span = juce::jmax (1, total * 2 - 2);
                const auto position = step % span;
                index = position < total ? position : span - position;
                break;
            }

            case ArpSettings::Mode::downUp:
            {
                const auto span = juce::jmax (1, total * 2 - 2);
                const auto position = step % span;
                const auto up = position < total ? position : span - position;
                index = total - 1 - up;
                break;
            }

            case ArpSettings::Mode::order:
            {
                // As played: `order` remembers arrival even though the array is pitch-sorted.
                const auto slot = step % total;
                const auto octave = slot / count;
                const auto within = slot % count;
                int byArrival[maxHeld];
                for (int i = 0; i < count; ++i)
                    byArrival[i] = i;
                for (int i = 1; i < count; ++i)
                {
                    const auto value = byArrival[i];
                    int j = i - 1;
                    while (j >= 0 && held[(size_t) byArrival[j]].order > held[(size_t) value].order)
                    {
                        byArrival[j + 1] = byArrival[j];
                        --j;
                    }
                    byArrival[j + 1] = value;
                }
                index = octave * count + byArrival[within];
                break;
            }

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
                index = step % 2 != 0 ? total - 1 : (step / 2) % juce::jmax (1, total - 1);
                break;
            case ArpSettings::Mode::thumb:
                index = total == 1 || step % 2 == 0 ? 0 : 1 + (step / 2) % (total - 1);
                break;

            case ArpSettings::Mode::random:
                index = (int) (deterministicRandom (step) % (juce::uint32) total);
                break;

            case ArpSettings::Mode::chord:
                chordAll = true;
                index = 0;
                break;
        }

        if (! chordAll && randomPercent.load() > (int) (deterministicRandom (step + 32771) % 100u))
            index = (int) (deterministicRandom (step + 8191) % (unsigned) total);
        index = juce::jlimit (0, total - 1, index);
        const int order=octaveOrder.load();
        int octave=order==3 ? index%octaveCount : index/count;
        if(order==1 || (order==2 && (step/total)%2==1)) octave=octaveCount-1-octave;
        if(order==3) index=index/octaveCount;
        const auto shift = juce::jmin (inversion.load(), count - 1);
        const auto within = (index + shift) % count;
        const auto lifted = within < shift ? 12 : 0;
        velocityOut = held[(size_t) within].velocity;
        return held[(size_t) within].note + octave * 12 + lifted;
    }

    static int offsetFor (double ppq, double startPpq, const Transport::BlockTime& block,
                          int numSamples) noexcept
    {
        return block.playing ? block.sampleFor (ppq, numSamples)
                             : juce::jlimit (0, juce::jmax (0, numSamples - 1),
                                             (int) ((ppq - startPpq)
                                                     / juce::jmax (1.0e-9, block.ppqPerSample)));
    }

    /** Reads row `row` of the lane at `lane`, or `fallback` when the row is empty. */
    template <typename Row, typename Count>
    static int laneValue (const Row& row, const Count& count, int lane, int fallback) noexcept
    {
        const auto n = count.load();
        return n > 0 ? (int) row[(size_t) (lane % n)].load() : fallback;
    }

    void emitStep (juce::MidiBuffer& out, int step, double stepTime, double stepPpq, int offset)
    {

        // Where this step sits on the lane, read before anything below moves the counter.
        const auto lane = stepCounter;
        const int kind = laneValue (kinds, kindCount, lane, 0);
        if (kind == 3)
        {
            livePatternStep.store (lane % juce::jmax (1, kindCount.load()));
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
        const auto hitPpq = stepPpq / (double) hits;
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
                return stepTime + stepPpq + 0.02 * stepPpq;
            return stepTime + (double) hit * hitPpq + hitGate;
        };
        const auto releasePpq = releaseOf (0);

        const bool patternMode = (ArpSettings::Mode) mode.load() == ArpSettings::Mode::pattern
                                   && (noteCount.load()>0 || degreeCount.load()>0);

        juce::uint8 velocity = 100;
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
            const auto position=stepCounter%juce::jmax(1,placed?noteCount.load():degreeCount.load());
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
                note=juce::jlimit(0,127,degree+(follow.load()==0?0:held[0].note-root.load()));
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
                note = juce::jlimit (0, 127, held[0].note + (degree - 12));
            }
            else
            {
                const auto index = juce::jlimit (0, total - 1, degree);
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
        const auto laneLength = juce::jmax (velocityCount.load(), ratchetCount.load(), tieCount.load(),
                                            juce::jmax (octaveJumpCount.load(), chanceCount.load()));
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

        if(kind==1) velocity=(juce::uint8)juce::jmin(127,(int)velocity+accentAmount.load());
        if(kind==2) chordAll=true;
        if (kind != 2)
            ++walkStep;
        const auto scale = constrain.load() ? mask.load() : (juce::uint16) 0x0fff;
        const auto play = [&] (int n)
        {
            const auto pitch = juce::jlimit (0, 127, constrainNoteToScale (n + transpose.load(), scale) + jump);
            startNote (out, pitch, velocity, releasePpq, offset);
            for (int hit = 1; hit < hits; ++hit)
                if (pendingCount < maxPending)
                    pending[(size_t) pendingCount++] = { stepTime + (double) hit * hitPpq, pitch,
                                                         velocity, releaseOf (hit) };
        };

        if (chordAll)
        {
            const auto octaveCount = octaves.load();
            for (int octave = 0; octave < octaveCount; ++octave)
                for (int i = 0; i < heldCount; ++i)
                    play (held[(size_t) i].note + octave * 12 + (i < juce::jmin (inversion.load(), heldCount - 1) ? 12 : 0));
            return;
        }

        play (note);
    }

    juce::uint32 nextRandom() noexcept
    {
        randomState ^= randomState << 13;
        randomState ^= randomState >> 17;
        randomState ^= randomState << 5;
        return randomState;
    }

    void startNote (juce::MidiBuffer& out, int note, juce::uint8 velocity, double releasePpq,
                    int offset)
    {
        note = juce::jlimit (0, 127, note);

        for (auto& slot : sounding)
            if (slot.active && slot.note == note)
            {
                out.addEvent (juce::MidiMessage::noteOff (1, note), offset);
                slot.active = false;
                markNote (note, false);
            }

        for (auto& slot : sounding)
        {
            if (slot.active)
                continue;
            slot = { true, note, releasePpq };
            out.addEvent (juce::MidiMessage::noteOn (1, note, velocity), offset);
            markNote (note, true);
            return;
        }
    }

    void releaseDue (juce::MidiBuffer& out, double startPpq, double endPpq,
                     const Transport::BlockTime& block, int numSamples)
    {
        for (auto& slot : sounding)
        {
            if (! slot.active || slot.releasePpq >= endPpq)
                continue;

            const auto at = juce::jmax (slot.releasePpq, startPpq);
            const auto offset = block.playing
                                  ? block.sampleFor (at, numSamples)
                                  : juce::jlimit (0, juce::jmax (0, numSamples - 1),
                                                  (int) ((at - startPpq)
                                                          / juce::jmax (1.0e-9, block.ppqPerSample)));
            out.addEvent (juce::MidiMessage::noteOff (1, slot.note), offset);
            slot.active = false;
            markNote (slot.note, false);
        }
    }

    void releaseAll (juce::MidiBuffer& out, int position)
    {
        for (auto& slot : sounding)
        {
            if (! slot.active)
                continue;
            out.addEvent (juce::MidiMessage::noteOff (1, slot.note), position);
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

    juce::uint32 deterministicRandom (int step) const noexcept
    {
        juce::uint32 h = (juce::uint32) (step * 0x9e3779b9) ^ (juce::uint32) (heldCount * 0x85ebca6b);
        h ^= h >> 16; h *= 0x7feb352d;
        h ^= h >> 15; h *= 0x846ca68b;
        h ^= h >> 16;
        return h;
    }

    std::array<Held, maxHeld> held {};
    std::array<Sounding, maxSounding> sounding {};

    int heldCount = 0;
    int keysDown = 0;
    int keysPressed = 0;
    int orderCounter = 0;
    int stepCounter = 0, walkStep = 0, resetPeriod = -1;
    std::array<std::atomic<int>,maxPatternSteps> notes {}, kinds {};
    std::atomic<int> root{60},follow{1},accentAmount{20},octaveOrder{0},resetBars{0},noteCount{0},kindCount{0};
    bool releasedAll = true;
    double localPpq = 0.0;

    std::atomic<bool> enabled { false };
    std::atomic<int> mode { 0 };
    std::atomic<int> stepsPerBeat { 4 };
    std::atomic<float> gate { 0.5f };
    std::atomic<float> swing { 0.0f };
    std::atomic<int> octaves { 1 }, repeat { 1 }, transpose { 0 }, inversion { 0 }, randomPercent { 0 };
    std::atomic<bool> latch { false };
    std::atomic<bool> constrain { false };
    std::atomic<juce::uint16> mask { 0x0fff };
    std::array<std::atomic<juce::uint8>, maxPatternSteps> velocities {};
    std::atomic<int> velocityCount { 0 };
    std::array<std::atomic<int>, maxPatternSteps> degrees {};
    std::atomic<int> degreeCount { 0 };
    std::atomic<bool> semitoneRows { false };
    std::atomic<int> livePatternStep { -1 };
    std::array<std::atomic<std::uint64_t>, 2> liveNotes {}, startedNotes {};

    static constexpr int maxRatchet = 4;
    static constexpr int maxPending = 64;
    struct PendingHit { double ppq = 0.0; int note = 0; juce::uint8 velocity = 100; double releasePpq = 0.0; };
    std::array<PendingHit, maxPending> pending {};   // audio thread only
    int pendingCount = 0;
    juce::uint32 randomState = 0x2545f491u;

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

} // namespace ceditor::perf
