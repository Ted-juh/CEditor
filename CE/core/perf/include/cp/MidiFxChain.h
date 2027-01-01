#pragma once

#include "PerfSupport.h"
#include <array>
#include <atomic>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <cr/PatternModel.h>

// MidiFxChain — the per-part MIDI processors that sit between the rack's zone filter and the
// instrument (Hostage performance system).
//
// Four named operations in a fixed order — transpose, scale constrain, chord generate,
// velocity — because the baseline is explicit that this is a defined chain and NOT arbitrary
// script on the real-time path. Order is not a preference: transposing after constraining
// would walk notes back out of the scale, and generating a chord before constraining would
// leave the added voices outside it.
//
// THE NOTE-OFF INVARIANT, again. Every stage here can change which note number leaves for a
// given note that arrived, and the rules can change while a key is held. So the chain tracks
// what it actually emitted per (channel, incoming note) and releases exactly that — the same
// discipline PartMidiFilterCore keeps for zones, for the same reason: a note-off must reach
// the note that is sounding, not the note today's settings would produce.
//
// THREADING. Settings arrive from the message thread through one atomic packed word plus an
// atomic scale mask; the audio thread reads them once per block. Nothing allocates.

namespace conspire::perf
{

class MidiFxChain
{
public:
    static constexpr int maxVoices = 6;

    void setSettings (const MidiFxSettings& settings) noexcept
    {
        const auto drumCount = std::min (settings.drumNotes.size(), drumNotes.size());
        for (std::size_t i = 0; i < drumCount; ++i)
            drumNotes[i].store (static_cast<std::uint8_t> (settings.drumNotes[i]));
        drumNoteCount.store (static_cast<int> (drumCount));
        transpose.store (clampTo (-48, 48, settings.transpose));
        transposeDiatonic.store (settings.transposeMode == "diatonic");
        chordType.store (settings.chordFollow && settings.chord != MidiFxSettings::ChordType::keyChords
                           ? (int) settings.chord : (int) MidiFxSettings::ChordType::off);
        chordInversion.store (clampTo (0, 3, settings.chordInversion));
        chordVoicing.store ((int) settings.chordVoicing);
        chordVoiceLeading.store (settings.chordVoiceLeading);
        followLow.store (clampTo (0, 127, std::min (settings.chordFollowLow, settings.chordFollowHigh)));
        followHigh.store (clampTo (0, 127, std::max (settings.chordFollowLow, settings.chordFollowHigh)));
        chordBass.store (settings.chordBass);
        topAccent.store (clampTo (0, 40, settings.chordTopAccent));
        velocityFixed.store (clampTo (0, 127, settings.velocityFixed));
        velocityScale.store (clampTo (0.1f, 2.0f, settings.velocityScale));
        velocityCurve.store ((int) settings.velocityCurve);
        velocityInputMin.store (clampTo (1, 127, settings.velocityInputMin));
        velocityInputMax.store (clampTo (1, 127, settings.velocityInputMax));
        velocityOutputMin.store (clampTo (1, 127, settings.velocityOutputMin));
        velocityOutputMax.store (clampTo (1, 127, settings.velocityOutputMax));
        expressionEnabled.store (settings.expressionEnabled);
        expressionSource.store (settings.expressionSource == "channel pressure" ? 1
                              : settings.expressionSource == "poly aftertouch" ? 2 : 0);
        expressionCc.store (clampTo (0, 127, settings.expressionCc));
        expressionCurve.store ((int) settings.expressionCurve);
        expressionInputMin.store (clampTo (0, 127, settings.expressionInputMin));
        expressionInputMax.store (clampTo (0, 127, settings.expressionInputMax));
        expressionOutputMin.store (clampTo (0, 127, settings.expressionOutputMin));
        expressionOutputMax.store (clampTo (0, 127, settings.expressionOutputMax));
        const auto velocityPointsComplete =
            settings.velocityCurveValues.size() == MidiFxSettings::responseCurvePoints;
        const auto expressionPointsComplete =
            settings.expressionCurveValues.size() == MidiFxSettings::responseCurvePoints;
        for (int i = 0; i < MidiFxSettings::responseCurvePoints; ++i)
        {
            const auto identity = roundToInt (
                127.0f * (float) i / (float) (MidiFxSettings::responseCurvePoints - 1));
            velocityCurveValues[(size_t) i].store (velocityPointsComplete
                ? clampTo (0, 127, settings.velocityCurveValues[i]) : identity);
            expressionCurveValues[(size_t) i].store (expressionPointsComplete
                ? clampTo (0, 127, settings.expressionCurveValues[i]) : identity);
        }
        mask.store (settings.constrainToScale
                      ? scaleMask (settings.scaleType, settings.scaleRoot)
                      : (std::uint16_t) 0x0fff);
        dropOutOfScale.store (settings.constrainToScale && settings.scaleFold == "drop");
        // Diatonic stacking needs the REAL scale even when constrain is off — a chromatic
        // mask would stack minor thirds and call them chords.
        diatonicMask.store (scaleMask (settings.scaleType, settings.scaleRoot));

        // The key map, flattened: each key holds its set chord's notes directly, so the
        // audio thread never looks at the set. A count of 0 means the key is not mapped
        // (or the layer is off) and falls through to following, or plays plain.
        auto anyMapped = false;
        for (int key = 0; key < 128; ++key)
            mappedCount[(size_t) key].store (0);
        if (settings.chordKeyMap)
            for (const auto& mapping : settings.keyMap)
            {
                if (! isPositiveAndBelow (mapping.key, 128)
                    || ! isPositiveAndBelow (mapping.chord, settings.chordSet.size()))
                    continue;
                const auto& notes = settings.chordSet[(size_t) (mapping.chord)].notes;
                const auto count = std::min (maxVoices, (int) notes.size());
                for (int i = 0; i < count; ++i)
                    mappedNotes[(size_t) mapping.key][(size_t) i].store (
                        (std::uint8_t) clampTo (0, 127, notes[i]));
                mappedCount[(size_t) mapping.key].store ((std::uint8_t) count);
                anyMapped = anyMapped || count > 0;
            }
        keyMapActive.store (anyMapped);

        // Pads and progression steps, flattened the same way: each holds its chord's notes
        // and which set chord it is (for the screen and the lights).
        const auto flatten = [&settings] (int chord, auto& notes, auto& count, auto& index)
        {
            count.store (0);
            index.store (-1);
            if (! isPositiveAndBelow (chord, settings.chordSet.size()))
                return;
            const auto& source = settings.chordSet[(size_t) (chord)].notes;
            const auto n = std::min (maxVoices, (int) source.size());
            for (int i = 0; i < n; ++i)
                notes[(size_t) i].store ((std::uint8_t) clampTo (0, 127, source[i]));
            count.store ((std::uint8_t) n);
            index.store (chord);
        };
        for (int pad = 0; pad < MidiFxSettings::maxPads; ++pad)
            flatten (settings.chordPads && pad < (int) settings.padMap.size() ? settings.padMap[pad] : -1,
                     padNotes[(size_t) pad], padCount[(size_t) pad], padChord[(size_t) pad]);
        auto steps = 0;
        if (settings.chordProgression)
            for (const auto chord : settings.progression)
                if (steps < MidiFxSettings::maxProgression
                    && isPositiveAndBelow (chord, settings.chordSet.size()))
                {
                    flatten (chord, stepNotes[(size_t) steps], stepCount[(size_t) steps],
                             stepChord[(size_t) steps]);
                    ++steps;
                }
        progressionLength.store (steps);
        progressionPedal.store (settings.progressionAdvance == "pedal");
        progressionLow.store (clampTo (0, 127, std::min (settings.progressionLow, settings.progressionHigh)));
        progressionHigh.store (clampTo (0, 127, std::max (settings.progressionLow, settings.progressionHigh)));
        for (int i = 0; i < 128; ++i)
            mappedChord[(size_t) i].store (-1);
        if (settings.chordKeyMap)
            for (const auto& mapping : settings.keyMap)
                if (isPositiveAndBelow (mapping.key, 128))
                    mappedChord[(size_t) mapping.key].store (mapping.chord);
    }

    // --- triggers from the message thread (the app's pads, the CTRL49's pads, step buttons)

    /** Message thread: a pad of the Pads layer, 0..maxPads-1 (bank * 8 + pad). Velocity 0
        releases it. Returns false when the queue is full or the pad is out of range. */
    bool triggerPad (int pad, int velocity) noexcept
    {
        if (! isPositiveAndBelow (pad, MidiFxSettings::maxPads))
            return false;
        if (pushTrigger ({ velocity > 0 ? Trigger::padOn : Trigger::padOff, pad,
                           clampTo (0, 127, velocity) }))
            return true;
        if (velocity > 0)
            return false;
        // A release must not be lost to a full queue: the pad would sound until it is hit
        // again. It is left as a bit, taken after the queue has been played.
        padsToRelease.fetch_or (1u << pad);
        return true;
    }

    /** Message thread: move the progression by `delta` steps, or to `step` when absolute. */
    bool moveProgression (int value, bool absolute) noexcept
    {
        return pushTrigger ({ absolute ? Trigger::stepTo : Trigger::stepBy, value, 0 });
    }

    /** What the module last played from the set (-1 for a followed shape or nothing yet),
        which progression step plays next, and which pads are sounding — read by the UI and
        the CTRL49, never by the audio path. */
    int likelyNextChord() const noexcept
    {
        const int current=livePlayedChord.load();
        if(!isPositiveAndBelow(current,MidiFxSettings::maxSetChords)) return -1;
        int best=-1, count=1;
        for(int i=0;i<MidiFxSettings::maxSetChords;++i)
        {
            const int hits=chordTransitions[(size_t)current][(size_t)i].load(std::memory_order_relaxed);
            if(hits>count){best=i;count=hits;}
        }
        return best;
    }
    int lastSetChord() const noexcept         { return livePlayedChord.load(); }
    int progressionStep() const noexcept      { return liveStep.load(); }
    std::uint32_t soundingPads() const noexcept { return livePads.load(); }
    /** Which set chord a pad plays, -1 for an empty pad or pads off. */
    int padSetChord (int pad) const noexcept
    {
        return isPositiveAndBelow (pad, MidiFxSettings::maxPads) ? padChord[(size_t) pad].load() : -1;
    }

    /** True when nothing in the chain would change a note — the caller can skip the copy. */
    bool isTransparent() const noexcept
    {
        return drumNoteCount.load()==0 && transpose.load() == 0
            && ! dropOutOfScale.load()
            && chordType.load() == (int) MidiFxSettings::ChordType::off
            && ! keyMapActive.load()
            && progressionLength.load() == 0
            && livePads.load() == 0 && triggerFifo.getNumReady() == 0
            && velocityFixed.load() == 0
            && approximatelyEqual (velocityScale.load(), 1.0f)
            && velocityCurve.load() == (int) MidiFxSettings::ResponseCurve::linear
            && velocityInputMin.load() == 1 && velocityInputMax.load() == 127
            && velocityOutputMin.load() == 1 && velocityOutputMax.load() == 127
            && ! expressionEnabled.load()
            && mask.load() == (std::uint16_t) 0x0fff;
    }

    /** Audio thread: reads `in`, writes the processed stream to `out` (which is cleared). */
    void process (const MidiBuffer& in, MidiBuffer& out)
    {
        out.clear();

        const auto semitones = transpose.load();
        const auto useDiatonicTranspose = transposeDiatonic.load();
        const auto scale = mask.load();
        const auto chord = (MidiFxSettings::ChordType) chordType.load();
        const auto inversion = chordInversion.load();
        const auto voicing = (MidiFxSettings::ChordVoicing) chordVoicing.load();
        const auto voiceLeading = chordVoiceLeading.load();
        const auto rangeLow = followLow.load();
        const auto rangeHigh = followHigh.load();
        const auto addBass = chordBass.load();
        const auto accent = topAccent.load();
        const auto keyMapOn = keyMapActive.load();
        const auto steps = progressionLength.load();
        const auto stepByPedal = progressionPedal.load();
        const auto stepLow = progressionLow.load();
        const auto stepHigh = progressionHigh.load();
        if (steps > 0)
            progressionAt = ((progressionAt % steps) + steps) % steps;
        drainTriggers (out, accent);
        const auto fixed = velocityFixed.load();
        const auto scaleVelocity = velocityScale.load();
        const auto velocityCurveType = (MidiFxSettings::ResponseCurve) velocityCurve.load();
        const auto velocityInLow = velocityInputMin.load();
        const auto velocityInHigh = velocityInputMax.load();
        const auto velocityOutLow = velocityOutputMin.load();
        const auto velocityOutHigh = velocityOutputMax.load();
        const auto mapExpression = expressionEnabled.load();
        const auto expressionKind = expressionSource.load();
        const auto mappedCc = expressionCc.load();
        const auto expressionCurveType = (MidiFxSettings::ResponseCurve) expressionCurve.load();
        const auto expressionInLow = expressionInputMin.load();
        const auto expressionInHigh = expressionInputMax.load();
        const auto expressionOutLow = expressionOutputMin.load();
        const auto expressionOutHigh = expressionOutputMax.load();
        int velocityPoints[MidiFxSettings::responseCurvePoints] {};
        int expressionPoints[MidiFxSettings::responseCurvePoints] {};
        for (int i = 0; i < MidiFxSettings::responseCurvePoints; ++i)
        {
            velocityPoints[i] = velocityCurveValues[(size_t) i].load();
            expressionPoints[i] = expressionCurveValues[(size_t) i].load();
        }

        for (const auto metadata : in)
        {
            const auto message = metadata.getMessage();
            const auto position = metadata.samplePosition;

            if (message.isNoteOn())
            {
                const auto channel = message.getChannel();
                const auto sourceNote = message.getNoteNumber();

                auto velocity = shape7Bit ((int) message.getVelocity(), velocityInLow,
                                           velocityInHigh, velocityOutLow, velocityOutHigh,
                                           velocityCurveType, velocityPoints, true);
                velocity = clampTo (1, 127,
                                         roundToInt ((float) velocity * scaleVelocity));
                if (fixed > 0)
                    velocity = fixed;

                lastVelocity.store ((int (message.getVelocity()) << 8) | velocity, std::memory_order_relaxed);
                const auto mappedNote=sourceNote<drumNoteCount.load() ? (int)drumNotes[sourceNote].load() : sourceNote;
                const auto transposed = useDiatonicTranspose
                    ? scaleSteps (mappedNote, semitones, diatonicMask.load())
                    : clampTo (0, 127, mappedNote + semitones);
                // Dropping instead of snapping: a note outside the scale is not played at all,
                // and since nothing is tracked for it, its note-off ends nothing either.
                if (dropOutOfScale.load() && (scale & (std::uint16_t) (1 << (transposed % 12))) == 0)
                {
                    releaseTracked (channel, sourceNote, out, position);
                    continue;
                }
                const auto root = constrainNoteToScale (transposed, scale);

                // Retrigger without an off: release what is sounding for this source note
                // before the table forgets it.
                releaseTracked (channel, sourceNote, out, position);

                lastChannel = channel;
                int notes[maxVoices];
                auto count = 0;
                const auto mapped = keyMapOn ? (int) mappedCount[(size_t) sourceNote].load() : 0;
                if (mapped == 0 && steps > 0 && sourceNote >= stepLow && sourceNote <= stepHigh)
                {
                    // Progression: this key plays the current step, moved by what transpose
                    // and scale did to the key (as the key map is); pressing on moves on,
                    // unless the pedal does the stepping.
                    const auto step = progressionAt;
                    count = (int) stepCount[(size_t) step].load();
                    for (int i = 0; i < count; ++i)
                        notes[i] = clampTo (0, 127, (int) stepNotes[(size_t) step][(size_t) i].load()
                                                            + root - sourceNote);
                    rememberChord (stepChord[(size_t) step].load());
                    if (! stepByPedal)
                        progressionAt = (step + 1) % steps;
                    liveStep.store (progressionAt);
                    clearVoiceHistory (channel - 1);
                    if (count == 0)
                    {
                        notes[0] = root;
                        count = 1;
                    }
                }
                else if (mapped > 0)
                {
                    rememberChord (mappedChord[(size_t) sourceNote].load());
                    // Key map: exactly the set chord, moved by whatever transpose and scale
                    // did to the key itself. It wins over following and is never re-voiced.
                    for (int i = 0; i < mapped; ++i)
                        notes[i] = clampTo (0, 127, (int) mappedNotes[(size_t) sourceNote][(size_t) i].load()
                                                            + root - sourceNote);
                    count = mapped;
                    clearVoiceHistory (channel - 1);
                }
                else
                {
                    const auto follows = chord != MidiFxSettings::ChordType::off
                                      && sourceNote >= rangeLow && sourceNote <= rangeHigh;
                    count = chordNotes (follows ? chord : MidiFxSettings::ChordType::off,
                                        root, scale, diatonicMask.load(), notes);
                    if (follows && count > 1)
                    {
                        const auto bassNote = notes[0] - 12;
                        // With all three Smart Chorder controls at their defaults, retain the
                        // exact legacy ordering too (not merely the same pitch set).
                        if (inversion != 0 || voicing != MidiFxSettings::ChordVoicing::close
                            || voiceLeading)
                            applyVoicing (notes, count, inversion, voicing);
                        if (voiceLeading)
                            chooseNearestVoicing (channel - 1, notes, count);
                        rememberVoicing (channel - 1, notes, count);
                        // The bass sits under the chord after voice leading has chosen it,
                        // so it anchors the root instead of dragging the voices around.
                        if (addBass && count < maxVoices && bassNote >= 0)
                            notes[count++] = bassNote;
                    }
                    else
                    {
                        clearVoiceHistory (channel - 1);
                    }
                }

                auto top = 0;
                for (int i = 1; i < count; ++i)
                    if (notes[i] > notes[top])
                        top = i;
                for (int i = 0; i < count; ++i)
                {
                    const auto noteVelocity = count > 1 && i == top
                        ? std::min (127, velocity + accent) : velocity;
                    // A pitch another held key is already sounding is struck again: ended,
                    // then started, so every note-on still has one note-off.
                    if (isPositiveAndBelow (notes[i], 128)
                        && holders[(size_t) (channel - 1)][(size_t) notes[i]] > 0)
                        out.addEvent (MidiMessage::noteOff (channel, notes[i]), position);
                    out.addEvent (MidiMessage::noteOn (channel, notes[i],
                                                             (std::uint8_t) noteVelocity), position);
                    track (channel, sourceNote, i, notes[i]);
                }
            }
            else if (message.isNoteOff())
            {
                releaseTracked (message.getChannel(), message.getNoteNumber(), out, position);
            }
            else if (steps > 0 && stepByPedal && message.isController()
                     && message.getControllerNumber() == 64)
            {
                // The pedal is the progression's step button here, not a sustain: consumed,
                // and one step per press.
                const auto down = message.getControllerValue() >= 64;
                if (down && ! pedalDown)
                {
                    progressionAt = (progressionAt + 1) % steps;
                    liveStep.store (progressionAt);
                }
                pedalDown = down;
            }
            else if (mapExpression && expressionMatches (message, expressionKind, mappedCc))
            {
                const auto value = shape7Bit (expressionValue (message), expressionInLow,
                                              expressionInHigh, expressionOutLow,
                                              expressionOutHigh, expressionCurveType,
                                              expressionPoints, false);
                lastExpression.store ((expressionValue (message) << 8) | value, std::memory_order_relaxed);
                if (message.isController())
                    out.addEvent (MidiMessage::controllerEvent (
                                      message.getChannel(), message.getControllerNumber(), value), position);
                else if (message.isChannelPressure())
                    out.addEvent (MidiMessage::channelPressureChange (
                                      message.getChannel(), value), position);
                else
                    out.addEvent (MidiMessage::aftertouchChange (
                                      message.getChannel(), message.getNoteNumber(), value), position);
            }
            else
            {
                out.addEvent (message, position);
            }
        }
    }

    /** Emits an off for everything this chain is holding, then forgets. */
    void allNotesOff (MidiBuffer& out, int position)
    {
        for (int channel = 0; channel < 16; ++channel)
            for (int note = 0; note < 128; ++note)
                releaseTracked (channel + 1, note, out, position);
        for (int pad = 0; pad < MidiFxSettings::maxPads; ++pad)
            releasePad (pad, out, position);
        clearVoiceHistory();
    }

    static std::vector<int> buildSetChord (const MidiFxSettings::SetChord& shape)
    {
        int notes[maxVoices] {};
        const int root=clampTo(0,127,shape.root);
        int size=chordNotes(MidiFxSettings::chordTypeFromName(shape.quality),root,0x0fff,0x0fff,notes);
        applyVoicing(notes,size,shape.inversion,MidiFxSettings::chordVoicingFromName(shape.voicing));
        if(shape.bass && root>=12 && size<maxVoices) notes[size++]=root-12;
        std::vector<int> result(notes,notes+size);
        std::sort(result.begin(),result.end());
        return result;
    }

    int lastResponse (bool expression) const noexcept
    {
        return (expression ? lastExpression : lastVelocity).load (std::memory_order_relaxed);
    }

    static std::array<uint8_t,33> responsePlot (const MidiFxSettings& fx, bool expression)
    {
        std::array<uint8_t,33> plot;
        int points[MidiFxSettings::responseCurvePoints];
        const auto& curve = expression ? fx.expressionCurveValues : fx.velocityCurveValues;
        for (int i = 0; i < MidiFxSettings::responseCurvePoints; ++i)
            points[i] = curve.size() == MidiFxSettings::responseCurvePoints ? curve[i]
                : roundToInt (127.f * i / (MidiFxSettings::responseCurvePoints - 1));
        for (size_t i = 0; i < plot.size(); ++i)
        {
            const int input = roundToInt (127.0 * i / (plot.size()-1));
            int output;
            if (expression)
                output = fx.expressionEnabled ? shape7Bit (input, fx.expressionInputMin, fx.expressionInputMax,
                    fx.expressionOutputMin, fx.expressionOutputMax, fx.expressionCurve, points, false) : input;
            else
            {
                const int shaped = shape7Bit (input, fx.velocityInputMin, fx.velocityInputMax,
                    fx.velocityOutputMin, fx.velocityOutputMax, fx.velocityCurve, points, true);
                output = fx.velocityFixed > 0 ? fx.velocityFixed : roundToInt (shaped * fx.velocityScale);
            }
            plot[i] = static_cast<uint8_t> (clampTo (expression ? 0 : 1, 127, output));
        }
        return plot;
    }

private:
    static float responseAt (float input, MidiFxSettings::ResponseCurve curve,
                             const int* custom) noexcept
    {
        const auto x = clampTo (0.0f, 1.0f, input);
        switch (curve)
        {
            case MidiFxSettings::ResponseCurve::soft:
                return std::sqrt (x);
            case MidiFxSettings::ResponseCurve::hard:
                return x * x;
            case MidiFxSettings::ResponseCurve::sCurve:
                return x * x * (3.0f - 2.0f * x);
            case MidiFxSettings::ResponseCurve::custom:
            {
                const auto scaled = x * (float) (MidiFxSettings::responseCurvePoints - 1);
                const auto left = clampTo (0, MidiFxSettings::responseCurvePoints - 1,
                                                (int) std::floor (scaled));
                const auto right = std::min (MidiFxSettings::responseCurvePoints - 1, left + 1);
                const auto fraction = scaled - (float) left;
                const auto a = (float) custom[left] / 127.0f;
                const auto b = (float) custom[right] / 127.0f;
                return a + (b - a) * fraction;
            }
            case MidiFxSettings::ResponseCurve::linear:
            default:
                return x;
        }
    }

    static int shape7Bit (int value, int inputMin, int inputMax, int outputMin,
                          int outputMax, MidiFxSettings::ResponseCurve curve,
                          const int* custom, bool noteVelocity) noexcept
    {
        const auto inLow = std::min (inputMin, inputMax);
        const auto inHigh = std::max (inputMin, inputMax);
        const auto outLow = std::min (outputMin, outputMax);
        const auto outHigh = std::max (outputMin, outputMax);
        const auto normalized = inHigh == inLow ? (value >= inHigh ? 1.0f : 0.0f)
            : (float) (clampTo (inLow, inHigh, value) - inLow) / (float) (inHigh - inLow);
        const auto shaped = responseAt (normalized, curve, custom);
        const auto mapped = roundToInt ((float) outLow + shaped * (float) (outHigh - outLow));
        return clampTo (noteVelocity ? 1 : 0, 127, mapped);
    }

    static bool expressionMatches (const MidiMessage& message, int kind,
                                   int cc) noexcept
    {
        if (kind == 1) return message.isChannelPressure();
        if (kind == 2) return message.isAftertouch();
        return message.isController() && message.getControllerNumber() == cc;
    }

    static int expressionValue (const MidiMessage& message) noexcept
    {
        if (message.isController())
            return message.getControllerValue();
        if (message.isChannelPressure())
            return message.getChannelPressureValue();
        return message.getAfterTouchValue();
    }

    static void sortNotes (int* notes, int count) noexcept
    {
        for (int i = 1; i < count; ++i)
        {
            const auto value = notes[i];
            auto j = i;
            while (j > 0 && notes[j - 1] > value)
            {
                notes[j] = notes[j - 1];
                --j;
            }
            notes[j] = value;
        }
    }

    /** Keeps a transformed chord inside MIDI note range without crushing its intervals. */
    static void fitToMidi (int* notes, int count) noexcept
    {
        sortNotes (notes, count);
        while (count > 0 && notes[0] < 0)
            for (int i = 0; i < count; ++i)
                notes[i] += 12;
        while (count > 0 && notes[count - 1] > 127)
            for (int i = 0; i < count; ++i)
                notes[i] -= 12;
        for (int i = 0; i < count; ++i)
            notes[i] = clampTo (0, 127, notes[i]);
    }

    /** Applies the player's requested inversion and register shape before automatic motion. */
    static void applyVoicing (int* notes, int count, int inversion,
                              MidiFxSettings::ChordVoicing voicing) noexcept
    {
        sortNotes (notes, count);

        const auto rotations = count > 0 ? clampTo (0, 3, inversion) % count : 0;
        for (int turn = 0; turn < rotations; ++turn)
        {
            const auto raised = notes[0] + 12;
            for (int i = 1; i < count; ++i)
                notes[i - 1] = notes[i];
            notes[count - 1] = raised;
        }

        switch (voicing)
        {
            case MidiFxSettings::ChordVoicing::close:
                break;
            case MidiFxSettings::ChordVoicing::open:
                if (count >= 3)
                    notes[1] += 12;
                break;
            case MidiFxSettings::ChordVoicing::drop2:
                if (count >= 3)
                    notes[count - 2] -= 12;
                break;
            case MidiFxSettings::ChordVoicing::wide:
                if (count >= 2)
                {
                    notes[0] -= 12;
                    notes[count - 1] += 12;
                }
                break;
        }

        fitToMidi (notes, count);
    }

    /** Picks the cyclic inversion and octave whose voices travel least from the last chord.
        The previous and current chord may have different voice counts; their low-to-high
        positions are then compared proportionally. This is still bounded stack work: no
        allocation and at most 6 * 6 * 21 comparisons per note-on. */
    void chooseNearestVoicing (int channel, int* notes, int count) noexcept
    {
        if (! isPositiveAndBelow (channel, 16)
            || count < 2 || previousVoicingCount[channel] == 0)
            return;

        const auto previousCount = (int) previousVoicingCount[channel];
        int best[maxVoices] {};
        auto bestCost = std::numeric_limits<int>::max();

        for (int rotation = 0; rotation < count; ++rotation)
        {
            int base[maxVoices] {};
            for (int i = 0; i < count; ++i)
            {
                base[i] = notes[(rotation + i) % count];
                if (i > 0)
                    while (base[i] <= base[i - 1])
                        base[i] += 12;
            }

            for (int octave = -10; octave <= 10; ++octave)
            {
                const auto shift = octave * 12;
                if (base[0] + shift < 0 || base[count - 1] + shift > 127)
                    continue;

                auto cost = 0;
                for (int i = 0; i < count; ++i)
                {
                    const auto previousIndex = count == 1 || previousCount == 1 ? 0
                        : roundToInt ((double) i * (double) (previousCount - 1)
                                            / (double) (count - 1));
                    cost += std::abs (base[i] + shift
                                     - previousVoicing[channel][previousIndex]);
                }

                if (cost < bestCost)
                {
                    bestCost = cost;
                    for (int i = 0; i < count; ++i)
                        best[i] = base[i] + shift;
                }
            }
        }

        if (bestCost != std::numeric_limits<int>::max())
            for (int i = 0; i < count; ++i)
                notes[i] = best[i];
    }

    void rememberVoicing (int channel, const int* notes, int count) noexcept
    {
        if (! isPositiveAndBelow (channel, 16))
            return;
        previousVoicingCount[channel] = (std::uint8_t) clampTo (0, maxVoices, count);
        for (int i = 0; i < count && i < maxVoices; ++i)
            previousVoicing[channel][i] = notes[i];
        sortNotes (previousVoicing[channel], count);
    }

    void clearVoiceHistory (int channel = -1) noexcept
    {
        if (channel >= 0 && channel < 16)
        {
            previousVoicingCount[channel] = 0;
            return;
        }
        for (auto& count : previousVoicingCount)
            count = 0;
    }

    /** Moves a note up `steps` scale tones within `mask`. The diatonic walk. */
    static int scaleStepsUp (int note, int steps, std::uint16_t mask) noexcept
    {
        auto n = note;
        for (int s = 0; s < steps; ++s)
            for (int i = 1; i <= 12; ++i)
                if (n + i <= 127 && (mask & (std::uint16_t) (1 << ((n + i) % 12))) != 0)
                {
                    n += i;
                    break;
                }
        return n;
    }

    /** Diatonic transpose: first place an accidental on the nearest scale tone (ties up),
        then walk the requested number of scale degrees in either direction. Unknown scales
        fall back to chromatic movement, so a damaged name never silences the keyboard. */
    static int scaleSteps (int note, int steps, std::uint16_t mask) noexcept
    {
        if (steps == 0)
            return note;
        if (mask == 0 || mask == (std::uint16_t) 0x0fff)
            return clampTo (0, 127, note + steps);

        auto current = constrainNoteToScale (note, mask);
        const auto direction = steps > 0 ? 1 : -1;
        for (int step = 0; step < std::abs (steps); ++step)
        {
            bool moved = false;
            for (int distance = 1; distance <= 12; ++distance)
            {
                const auto candidate = current + direction * distance;
                if (candidate < 0 || candidate > 127)
                    break;
                if ((mask & (std::uint16_t) (1 << (candidate % 12))) != 0)
                {
                    current = candidate;
                    moved = true;
                    break;
                }
            }
            if (! moved)
                break;
        }
        return current;
    }

    /** The notes one incoming note produces. `out` must hold maxVoices. */
    static int chordNotes (MidiFxSettings::ChordType type, int root, std::uint16_t scale,
                    std::uint16_t diatonic, int (&out)[maxVoices]) noexcept
    {
        const auto add = [&scale] (int note) { return constrainNoteToScale (clampTo (0, 127, note), scale); };

        switch (type)
        {
            case MidiFxSettings::ChordType::off:
                out[0] = root;
                return 1;

            case MidiFxSettings::ChordType::powerFifth:
                out[0] = root; out[1] = add (root + 7);
                return 2;

            case MidiFxSettings::ChordType::triad:
                out[0] = root; out[1] = add (root + 4); out[2] = add (root + 7);
                return 3;

            case MidiFxSettings::ChordType::triadFirstInversion:
                out[0] = root; out[1] = add (root + 3); out[2] = add (root - 5);
                return 3;

            case MidiFxSettings::ChordType::seventh:
                out[0] = root; out[1] = add (root + 4); out[2] = add (root + 7); out[3] = add (root + 10);
                return 4;

            case MidiFxSettings::ChordType::octaveDouble:
                out[0] = root; out[1] = clampTo (0, 127, root + 12);
                return 2;

            case MidiFxSettings::ChordType::diatonic:
            case MidiFxSettings::ChordType::diatonicSeventh:
            {
                // Stacked scale thirds: the chord OF this degree — C major's D plays D-F-A,
                // its B plays B-D-F — which is what one-finger harmony means. Over a
                // chromatic scale (none selected) the stack degenerates, so fall back to
                // the plain shapes rather than emit diminished mush.
                if (diatonic == (std::uint16_t) 0x0fff)
                {
                    out[0] = root; out[1] = add (root + 4); out[2] = add (root + 7);
                    if (type == MidiFxSettings::ChordType::diatonicSeventh)
                    {
                        out[3] = add (root + 10);
                        return 4;
                    }
                    return 3;
                }

                const auto degreeRoot = constrainNoteToScale (root, diatonic);
                out[0] = degreeRoot;
                out[1] = scaleStepsUp (degreeRoot, 2, diatonic);
                out[2] = scaleStepsUp (degreeRoot, 4, diatonic);
                if (type == MidiFxSettings::ChordType::diatonicSeventh)
                {
                    out[3] = scaleStepsUp (degreeRoot, 6, diatonic);
                    return 4;
                }
                return 3;
            }

            case MidiFxSettings::ChordType::keyChords:
                break;   // the key map is its own layer now; never a follow shape

            case MidiFxSettings::ChordType::minor:          return shape (root, { 0, 3, 7 }, add, out);
            case MidiFxSettings::ChordType::major7:         return shape (root, { 0, 4, 7, 11 }, add, out);
            case MidiFxSettings::ChordType::minor7:         return shape (root, { 0, 3, 7, 10 }, add, out);
            case MidiFxSettings::ChordType::sus2:           return shape (root, { 0, 2, 7 }, add, out);
            case MidiFxSettings::ChordType::sus4:           return shape (root, { 0, 5, 7 }, add, out);
            case MidiFxSettings::ChordType::sixth:          return shape (root, { 0, 4, 7, 9 }, add, out);
            case MidiFxSettings::ChordType::add9:           return shape (root, { 0, 4, 7, 14 }, add, out);
            case MidiFxSettings::ChordType::ninth:          return shape (root, { 0, 4, 7, 10, 14 }, add, out);
            case MidiFxSettings::ChordType::diminished:     return shape (root, { 0, 3, 6 }, add, out);
            case MidiFxSettings::ChordType::augmented:      return shape (root, { 0, 4, 8 }, add, out);
            case MidiFxSettings::ChordType::halfDiminished: return shape (root, { 0, 3, 6, 10 }, add, out);
        }

        out[0] = root;
        return 1;
    }

    struct Trigger
    {
        enum Kind { padOn, padOff, stepTo, stepBy };
        int kind = padOn;
        int a = 0;
        int b = 0;
    };

    bool pushTrigger (Trigger trigger) noexcept
    {
        const auto scope = triggerFifo.write (1);
        if (scope.blockSize1 > 0)
            triggers[(size_t) scope.startIndex1] = trigger;
        else if (scope.blockSize2 > 0)
            triggers[(size_t) scope.startIndex2] = trigger;
        else
            return false;
        return true;
    }

    /** Audio thread: plays and releases the queued pad hits at the top of the block. */
    void drainTriggers (MidiBuffer& out, int accent) noexcept
    {
        const auto ready = triggerFifo.getNumReady();
        // Releases that found the queue full (triggerPad). They came after everything in it.
        const auto late = padsToRelease.exchange (0);
        if (ready == 0)
        {
            releasePads (late, out);
            return;
        }
        const auto scope = triggerFifo.read (ready);
        const auto run = [&] (int start, int size)
        {
            for (int i = start; i < start + size; ++i)
            {
                const auto& t = triggers[(size_t) i];
                if (t.kind == Trigger::padOff)
                    releasePad (t.a, out, 0);
                else if (t.kind == Trigger::padOn)
                    playPad (t.a, t.b, accent, out);
                else if (const auto steps = progressionLength.load(); steps > 0)
                {
                    const auto to = t.kind == Trigger::stepTo ? t.a : progressionAt + t.a;
                    progressionAt = ((to % steps) + steps) % steps;
                    liveStep.store (progressionAt);
                }
            }
        };
        run (scope.startIndex1, scope.blockSize1);
        run (scope.startIndex2, scope.blockSize2);
        releasePads (late, out);
    }

    void releasePads (std::uint32_t pads, MidiBuffer& out) noexcept
    {
        for (int pad = 0; pads != 0 && pad < MidiFxSettings::maxPads; ++pad)
            if ((pads & (1u << pad)) != 0)
                releasePad (pad, out, 0);
    }

    void playPad (int pad, int velocity, int accent, MidiBuffer& out) noexcept
    {
        releasePad (pad, out, 0);   // a pad hit again restrikes rather than stacking
        const auto count = (int) padCount[(size_t) pad].load();
        if (count == 0)
            return;
        auto top = 0;
        for (int i = 0; i < count; ++i)
        {
            const auto note = (int) padNotes[(size_t) pad][(size_t) i].load();
            if (note > (int) padNotes[(size_t) pad][(size_t) top].load())
                top = i;
        }
        for (int i = 0; i < count; ++i)
        {
            const auto note = (int) padNotes[(size_t) pad][(size_t) i].load();
            const auto v = count > 1 && i == top ? std::min (127, velocity + accent) : velocity;
            out.addEvent (MidiMessage::noteOn (lastChannel, note, (std::uint8_t) std::max (1, v)), 0);
            padSounding[(size_t) pad][(size_t) i] = (std::uint8_t) (note + 1);
        }
        padChannel[(size_t) pad] = lastChannel;
        livePads.store (livePads.load() | (1u << pad));
        rememberChord (padChord[(size_t) pad].load());
    }

    void releasePad (int pad, MidiBuffer& out, int position) noexcept
    {
        for (auto& slot : padSounding[(size_t) pad])
        {
            if (slot == 0)
                continue;
            out.addEvent (MidiMessage::noteOff (padChannel[(size_t) pad], (int) slot - 1), position);
            slot = 0;
        }
        livePads.store (livePads.load() & ~(1u << pad));
    }

    /** A plain interval shape on `root`, each tone after the root folded by `add`. */
    template <typename Add>
    static int shape (int root, std::initializer_list<int> intervals, const Add& add,
                      int (&out)[maxVoices]) noexcept
    {
        auto count = 0;
        for (const auto interval : intervals)
        {
            if (count >= maxVoices)
                break;
            out[count] = count == 0 ? root : add (root + interval);
            ++count;
        }
        return count;
    }

    void track (int channel, int sourceNote, int voice, int emittedNote) noexcept
    {
        if (channel < 1 || channel > 16 || ! isPositiveAndBelow (sourceNote, 128)
            || ! isPositiveAndBelow (voice, maxVoices) || ! isPositiveAndBelow (emittedNote, 128))
            return;
        emitted[(size_t) (channel - 1)][(size_t) sourceNote][(size_t) voice] =
            (std::uint8_t) (emittedNote + 1);
        auto& held = holders[(size_t) (channel - 1)][(size_t) emittedNote];
        if (held < 255)
            ++held;
    }

    void releaseTracked (int channel, int sourceNote, MidiBuffer& out, int position)
    {
        if (channel < 1 || channel > 16 || ! isPositiveAndBelow (sourceNote, 128))
            return;

        auto& voices = emitted[(size_t) (channel - 1)][(size_t) sourceNote];
        for (auto& slot : voices)
        {
            if (slot == 0)
                continue;
            // Two held keys can sound the same pitch (a chord tone shared, a transposed key
            // meeting a plain one). It ends when the last of them lets go, not the first.
            auto& held = holders[(size_t) (channel - 1)][(size_t) slot - 1];
            if (held > 0)
                --held;
            if (held == 0)
                out.addEvent (MidiMessage::noteOff (channel, (int) slot - 1), position);
            slot = 0;
        }
    }

    // How many held keys are sounding each (channel, emitted pitch).
    std::uint8_t holders[16][128] = {};
    // (channel, source note) -> up to maxVoices emitted notes + 1; 0 = not sounding.
    std::uint8_t emitted[16][128][maxVoices] = {};
    int previousVoicing[16][maxVoices] = {};
    std::uint8_t previousVoicingCount[16] = {};

    std::array<std::atomic<std::uint8_t>,128> drumNotes {};
    std::atomic<int> drumNoteCount {0};
    std::atomic<int> transpose { 0 };
    std::atomic<bool> transposeDiatonic { false };
    std::atomic<int> chordType { 0 };
    std::atomic<int> chordInversion { 0 };
    std::atomic<int> chordVoicing { 0 };
    std::atomic<bool> chordVoiceLeading { false };
    std::atomic<int> followLow { 0 }, followHigh { 127 };
    std::atomic<bool> chordBass { false };
    std::atomic<int> topAccent { 0 };
    std::atomic<bool> keyMapActive { false };
    std::atomic<int> lastVelocity {-1}, lastExpression {-1};
    std::atomic<int> velocityFixed { 0 };
    std::atomic<float> velocityScale { 1.0f };
    std::atomic<int> velocityCurve { (int) MidiFxSettings::ResponseCurve::linear };
    std::atomic<int> velocityInputMin { 1 }, velocityInputMax { 127 };
    std::atomic<int> velocityOutputMin { 1 }, velocityOutputMax { 127 };
    std::array<std::atomic<int>, MidiFxSettings::responseCurvePoints> velocityCurveValues {};
    std::atomic<bool> expressionEnabled { false };
    std::atomic<int> expressionSource { 0 };
    std::atomic<int> expressionCc { 11 };
    std::atomic<int> expressionCurve { (int) MidiFxSettings::ResponseCurve::linear };
    std::atomic<int> expressionInputMin { 0 }, expressionInputMax { 127 };
    std::atomic<int> expressionOutputMin { 0 }, expressionOutputMax { 127 };
    std::array<std::atomic<int>, MidiFxSettings::responseCurvePoints> expressionCurveValues {};
    std::atomic<std::uint16_t> mask { 0x0fff };
    std::atomic<std::uint16_t> diatonicMask { 0x0fff };
    std::atomic<bool> dropOutOfScale { false };
    std::array<std::array<std::atomic<std::uint8_t>, 6>, 128> mappedNotes {};
    std::array<std::atomic<std::uint8_t>, 128> mappedCount {};
    std::array<std::atomic<int>, 128> mappedChord {};

    std::array<std::array<std::atomic<std::uint8_t>, 6>, MidiFxSettings::maxPads> padNotes {};
    std::array<std::atomic<std::uint8_t>, MidiFxSettings::maxPads> padCount {};
    std::array<std::atomic<int>, MidiFxSettings::maxPads> padChord {};
    std::array<std::array<std::atomic<std::uint8_t>, 6>, MidiFxSettings::maxProgression> stepNotes {};
    std::array<std::atomic<std::uint8_t>, MidiFxSettings::maxProgression> stepCount {};
    std::array<std::atomic<int>, MidiFxSettings::maxProgression> stepChord {};
    std::atomic<int> progressionLength { 0 };
    std::atomic<bool> progressionPedal { false };
    std::atomic<int> progressionLow { 0 }, progressionHigh { 59 };

    // Audio thread only.
    std::uint8_t padSounding[MidiFxSettings::maxPads][maxVoices] = {};
    int padChannel[MidiFxSettings::maxPads] = {};
    int lastChannel = 1;
    int progressionAt = 0;
    bool pedalDown = false;

    // Written by the audio thread, read by the message thread.
    std::atomic<int> livePlayedChord { -1 };
    std::array<std::array<std::atomic<uint16_t>, MidiFxSettings::maxSetChords>, MidiFxSettings::maxSetChords> chordTransitions {};
    void rememberChord(int next) noexcept
    {
        const int current=livePlayedChord.exchange(next);
        if(current==next || !isPositiveAndBelow(current,MidiFxSettings::maxSetChords)
                         || !isPositiveAndBelow(next,MidiFxSettings::maxSetChords)) return;
        auto& hits=chordTransitions[(size_t)current][(size_t)next];
        const auto count=hits.load(std::memory_order_relaxed);
        if(count<65535) hits.store(static_cast<uint16_t>(count+1),std::memory_order_relaxed);
    }
    std::atomic<int> liveStep { 0 };
    std::atomic<std::uint32_t> livePads { 0 };

    std::atomic<std::uint32_t> padsToRelease { 0 };
    IndexFifo triggerFifo { 64 };
    std::array<Trigger, 64> triggers {};
};

} // namespace conspire::perf
