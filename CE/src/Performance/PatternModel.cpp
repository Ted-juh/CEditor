#include "Osc/OscCodec.h"
#include "PatternModel.h"
#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace conspire::perf
{

namespace
{
    int intOf (const juce::var& parent, const char* key, int def, int lo, int hi)
    {
        return juce::jlimit (lo, hi, (int) parent.getProperty (key, def));
    }

    float floatOf (const juce::var& parent, const char* key, float def, float lo, float hi)
    {
        return juce::jlimit (lo, hi, (float) (double) parent.getProperty (key, def));
    }

    // The scale table. Intervals from the root, in semitones; the names are the ones a
    // keyboard player would look for rather than a theory catalogue.
    struct ScaleDefinition { const char* name; std::initializer_list<int> degrees; };

    const std::initializer_list<ScaleDefinition> scaleTable
    {
        { "chromatic",       { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } },
        { "major",           { 0, 2, 4, 5, 7, 9, 11 } },
        { "minor",           { 0, 2, 3, 5, 7, 8, 10 } },
        { "harmonic minor",  { 0, 2, 3, 5, 7, 8, 11 } },
        { "melodic minor",   { 0, 2, 3, 5, 7, 9, 11 } },
        { "dorian",          { 0, 2, 3, 5, 7, 9, 10 } },
        { "phrygian",        { 0, 1, 3, 5, 7, 8, 10 } },
        { "lydian",          { 0, 2, 4, 6, 7, 9, 11 } },
        { "mixolydian",      { 0, 2, 4, 5, 7, 9, 10 } },
        { "locrian",         { 0, 1, 3, 5, 6, 8, 10 } },
        { "pentatonic major",{ 0, 2, 4, 7, 9 } },
        { "pentatonic minor",{ 0, 3, 5, 7, 10 } },
        { "blues",           { 0, 3, 5, 6, 7, 10 } },
        { "whole tone",      { 0, 2, 4, 6, 8, 10 } },
    };
}

const char* laneTypeName (LaneType type) noexcept
{
    switch (type)
    {
        case LaneType::note:      return "note";
        case LaneType::chord:     return "chord";
        case LaneType::drum:      return "drum";
        case LaneType::cc:        return "cc";
        case LaneType::parameter: return "parameter";
    }
    return "note";
}

LaneType laneTypeFromName (const juce::String& name) noexcept
{
    for (int i = 0; i <= (int) LaneType::parameter; ++i)
        if (name == laneTypeName ((LaneType) i))
            return (LaneType) i;
    return LaneType::note;
}

const char* ArpSettings::modeName (Mode mode) noexcept
{
    switch (mode)
    {
        case Mode::up:     return "up";
        case Mode::down:   return "down";
        case Mode::upDown: return "up-down";
        case Mode::downUp: return "down-up";
        case Mode::order:  return "order";
        case Mode::random: return "random";
        case Mode::chord:   return "chord";
        case Mode::pattern: return "pattern";
        case Mode::upDownDouble: return "up+down";
        case Mode::converge: return "converge";
        case Mode::diverge: return "diverge";
        case Mode::pinky: return "pinky";
        case Mode::thumb: return "thumb";
    }
    return "up";
}

ArpSettings::Mode ArpSettings::modeFromName (const juce::String& name) noexcept
{
    for (int i = 0; i <= (int) Mode::thumb; ++i)
        if (name == modeName ((Mode) i))
            return (Mode) i;
    return Mode::up;
}

const char* MidiFxSettings::chordTypeName (ChordType type) noexcept
{
    switch (type)
    {
        case ChordType::off:                 return "off";
        case ChordType::powerFifth:          return "power fifth";
        case ChordType::triad:               return "triad";
        case ChordType::triadFirstInversion: return "triad (1st inv)";
        case ChordType::seventh:             return "seventh";
        case ChordType::octaveDouble:        return "octave";
        case ChordType::diatonic:            return "diatonic";
        case ChordType::diatonicSeventh:     return "diatonic 7th";
        case ChordType::keyChords:           return "custom keys";
        case ChordType::minor:               return "minor";
        case ChordType::major7:              return "maj7";
        case ChordType::minor7:              return "m7";
        case ChordType::sus2:                return "sus2";
        case ChordType::sus4:                return "sus4";
        case ChordType::sixth:               return "6";
        case ChordType::add9:                return "add9";
        case ChordType::ninth:               return "9";
        case ChordType::diminished:          return "dim";
        case ChordType::augmented:           return "aug";
        case ChordType::halfDiminished:      return "m7b5";
    }
    return "off";
}

MidiFxSettings::ChordType MidiFxSettings::chordTypeFromName (const juce::String& name) noexcept
{
    for (int i = 0; i <= (int) ChordType::halfDiminished; ++i)
        if (name == chordTypeName ((ChordType) i))
            return (ChordType) i;
    return ChordType::off;
}

juce::String MidiFxSettings::chordNameOf (const juce::Array<int>& notes)
{
    static const char* names[] { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    // Simplest first, so a plain triad is never called something exotic (as chordBuilder.js).
    struct Named { std::initializer_list<int> intervals; const char* suffix; };
    static const Named named[] {
        { { 0, 4, 7 }, "" }, { { 0, 3, 7 }, "m" }, { { 0, 7 }, "5" }, { { 0, 4, 7, 10 }, "7" },
        { { 0, 4, 7, 11 }, "maj7" }, { { 0, 3, 7, 10 }, "m7" }, { { 0, 2, 7 }, "sus2" },
        { { 0, 5, 7 }, "sus4" }, { { 0, 4, 7, 9 }, "6" }, { { 0, 3, 7, 9 }, "m6" },
        { { 0, 2, 4, 7 }, "add9" }, { { 0, 2, 3, 7 }, "madd9" }, { { 0, 2, 4, 7, 10 }, "9" },
        { { 0, 2, 4, 7, 11 }, "maj9" }, { { 0, 2, 3, 7, 10 }, "m9" }, { { 0, 3, 6 }, "dim" },
        { { 0, 4, 8 }, "aug" }, { { 0, 3, 6, 10 }, "m7b5" }, { { 0, 3, 6, 9 }, "dim7" },
        { { 0, 5, 7, 10 }, "7sus4" }, { { 0, 3, 7, 11 }, "m(maj7)" },
    };
    if (notes.isEmpty())
        return "-";
    auto lowest = notes[0];
    juce::uint16 classes = 0;
    for (const auto note : notes)
    {
        lowest = juce::jmin (lowest, note);
        classes |= (juce::uint16) (1 << (((note % 12) + 12) % 12));
    }
    const auto bass = ((lowest % 12) + 12) % 12;
    if ((classes & (classes - 1)) == 0)
        return names[bass];

    const auto rotated = [classes] (int root)
    {
        juce::uint16 set = 0;
        for (int c = 0; c < 12; ++c)
            if ((classes & (1 << c)) != 0)
                set |= (juce::uint16) (1 << ((c - root + 12) % 12));
        return set;
    };
    for (int attempt = 0; attempt < 13; ++attempt)
    {
        const auto root = attempt == 0 ? bass : attempt - 1;
        if ((attempt > 0 && root == bass) || (classes & (1 << root)) == 0)
            continue;
        const auto set = rotated (root);
        for (const auto& n : named)
        {
            juce::uint16 wanted = 0;
            for (const auto i : n.intervals)
                wanted |= (juce::uint16) (1 << (i % 12));
            if (wanted == set)
                return juce::String (names[root]) + n.suffix
                     + (root == bass ? juce::String() : "/" + juce::String (names[bass]));
        }
    }
    juce::StringArray parts;
    auto sorted = notes;
    sorted.sort();
    for (const auto note : sorted)
        parts.addIfNotAlreadyThere (names[((note % 12) + 12) % 12]);
    return parts.joinIntoString (".");
}

juce::String MidiFxSettings::setChordName (int index) const
{
    if (! juce::isPositiveAndBelow (index, chordSet.size()))
        return {};
    const auto& chord = chordSet.getReference (index);
    return chord.name.isNotEmpty() ? chord.name : chordNameOf (chord.notes);
}

int MidiFxSettings::findOrAddSetChord (juce::Array<int> notes)
{
    notes.sort();
    while (notes.size() > 6)
        notes.removeLast();
    for (int i = 0; i < chordSet.size(); ++i)
        if (chordSet.getReference (i).notes == notes)
            return i;
    if (chordSet.size() >= maxSetChords || notes.isEmpty())
        return -1;
    SetChord chord;
    chord.notes = std::move (notes);
    chordSet.add (std::move (chord));
    return chordSet.size() - 1;
}

void MidiFxSettings::mapKey (int key, int chordIndex)
{
    for (int i = keyMap.size(); --i >= 0;)
        if (keyMap.getReference (i).key == key)
            keyMap.remove (i);
    if (juce::isPositiveAndBelow (key, 128) && juce::isPositiveAndBelow (chordIndex, chordSet.size()))
        keyMap.add ({ key, chordIndex });
}

void MidiFxSettings::removeSetChord (int index)
{
    if (! juce::isPositiveAndBelow (index, chordSet.size()))
        return;
    chordSet.remove (index);
    for (int i = keyMap.size(); --i >= 0;)
    {
        auto& mapping = keyMap.getReference (i);
        if (mapping.chord == index)
            keyMap.remove (i);
        else if (mapping.chord > index)
            --mapping.chord;
    }
    for (auto& pad : padMap)
        pad = pad == index ? -1 : pad > index ? pad - 1 : pad;
    for (int i = progression.size(); --i >= 0;)
    {
        auto& step = progression.getReference (i);
        if (step == index)
            progression.remove (i);
        else if (step > index)
            --step;
    }
}

void MidiFxSettings::applyLegacyChord (ChordType type)
{
    if (type == ChordType::off)
    {
        chordFollow = false;
    }
    else if (type == ChordType::keyChords)
    {
        chordFollow = false;
        chordKeyMap = true;
    }
    else
    {
        chord = type;
        chordFollow = true;
    }
}

const char* MidiFxSettings::chordVoicingName (ChordVoicing voicing) noexcept
{
    switch (voicing)
    {
        case ChordVoicing::close: return "close";
        case ChordVoicing::open:  return "open";
        case ChordVoicing::drop2: return "drop 2";
        case ChordVoicing::wide:  return "wide";
    }
    return "close";
}

const char* MidiFxSettings::responseCurveName (ResponseCurve curve) noexcept
{
    switch (curve)
    {
        case ResponseCurve::soft:    return "soft";
        case ResponseCurve::hard:    return "hard";
        case ResponseCurve::sCurve:  return "s curve";
        case ResponseCurve::custom:  return "custom";
        case ResponseCurve::linear:
        default:                     return "linear";
    }
}

MidiFxSettings::ResponseCurve MidiFxSettings::responseCurveFromName (
    const juce::String& name) noexcept
{
    if (name == "soft")    return ResponseCurve::soft;
    if (name == "hard")    return ResponseCurve::hard;
    if (name == "s curve") return ResponseCurve::sCurve;
    if (name == "custom")  return ResponseCurve::custom;
    return ResponseCurve::linear;
}

MidiFxSettings::ChordVoicing MidiFxSettings::chordVoicingFromName (const juce::String& name) noexcept
{
    for (int i = 0; i <= (int) ChordVoicing::wide; ++i)
        if (name == chordVoicingName ((ChordVoicing) i))
            return (ChordVoicing) i;
    return ChordVoicing::close;
}

const char* NoteModuleSettings::strumPatternName (StrumPattern pattern) noexcept
{
    switch (pattern)
    {
        case StrumPattern::ascending:  return "ascending";
        case StrumPattern::descending: return "descending";
        case StrumPattern::alternate:  return "alternate";
        case StrumPattern::outsideIn:  return "outside in";
        case StrumPattern::insideOut:  return "inside out";
        case StrumPattern::random:     return "random";
        case StrumPattern::byVelocity: return "by velocity";
    }
    return "ascending";
}

NoteModuleSettings::StrumPattern NoteModuleSettings::strumPatternFromName (
    const juce::String& name) noexcept
{
    for (int i = 0; i <= (int) StrumPattern::byVelocity; ++i)
        if (name == strumPatternName ((StrumPattern) i))
            return (StrumPattern) i;
    return StrumPattern::ascending;
}

juce::StringArray scaleNames()
{
    juce::StringArray names;
    for (const auto& scale : scaleTable)
        names.add (scale.name);
    return names;
}

juce::uint16 scaleMask (const juce::String& scaleType, int root) noexcept
{
    const auto rootClass = ((root % 12) + 12) % 12;

    for (const auto& scale : scaleTable)
    {
        if (scaleType != scale.name)
            continue;

        juce::uint16 mask = 0;
        for (const auto degree : scale.degrees)
            mask |= (juce::uint16) (1 << ((degree + rootClass) % 12));
        return mask;
    }

    return 0x0fff;   // unknown name = chromatic; never silently mute a keyboard
}

int constrainNoteToScale (int note, juce::uint16 mask) noexcept
{
    if (mask == 0 || mask == 0x0fff)
        return note;

    const auto pitchClass = ((note % 12) + 12) % 12;
    if ((mask & (1 << pitchClass)) != 0)
        return note;

    // Nearest member, ties upward — a constrained note should move as little as possible.
    for (int distance = 1; distance <= 6; ++distance)
    {
        const auto up = (pitchClass + distance) % 12;
        if ((mask & (1 << up)) != 0)
            return juce::jlimit (0, 127, note + distance);

        const auto down = ((pitchClass - distance) % 12 + 12) % 12;
        if ((mask & (1 << down)) != 0)
            return juce::jlimit (0, 127, note - distance);
    }

    return note;
}

juce::Array<bool> euclideanPattern (int steps, int pulses, int rotation)
{
    juce::Array<bool> out;
    steps = juce::jlimit (1, 128, steps);
    pulses = juce::jlimit (0, steps, pulses);

    // Bresenham's line is Bjorklund's distribution with less ceremony, and it produces the
    // same canonical patterns (E(3,8) = x..x..x.) for every case this app can express.
    int bucket = 0;
    for (int i = 0; i < steps; ++i)
    {
        bucket += pulses;
        const bool hit = bucket >= steps;
        if (hit)
            bucket -= steps;
        out.add (hit);
    }

    if (rotation != 0 && steps > 0)
    {
        juce::Array<bool> rotated;
        for (int i = 0; i < steps; ++i)
            rotated.add (out[((i + rotation) % steps + steps) % steps]);
        return rotated;
    }

    return out;
}

void Lane::resizeSteps()
{
    stepCount = juce::jlimit (1, 128, stepCount);
    while (steps.size() < stepCount)
        steps.add (PatternStep());
    while (steps.size() > stepCount)
        steps.removeLast();
}

PatternStep* Lane::findStep (int index)
{
    return juce::isPositiveAndBelow (index, steps.size()) ? &steps.getReference (index) : nullptr;
}

const PatternStep* Lane::findStep (int index) const
{
    return const_cast<Lane*> (this)->findStep (index);
}

double Lane::lengthPpq() const noexcept
{
    const auto rate = juce::jmax (1, stepsPerBeat);
    return (double) juce::jmax (1, stepCount) / (double) rate;
}

Pattern Pattern::create (const juce::String& name)
{
    Pattern pattern;
    pattern.patternId = juce::Uuid().toDashedString();
    pattern.name = name;
    // A deterministic seed from the id: two patterns roll different dice, and the same
    // pattern rolls the same ones every time it is loaded (§18.8.13).
    pattern.seed = (juce::uint32) juce::jmax (1, std::abs (pattern.patternId.hashCode()));
    return pattern;
}

Lane* Pattern::findLane (const juce::String& laneId)
{
    for (auto& lane : lanes)
        if (lane.laneId == laneId)
            return &lane;
    return nullptr;
}

const Lane* Pattern::findLane (const juce::String& laneId) const
{
    return const_cast<Pattern*> (this)->findLane (laneId);
}

double Pattern::lengthPpq() const noexcept
{
    double longest = 0.0;
    for (const auto& lane : lanes)
        longest = juce::jmax (longest, lane.lengthPpq());
    return longest > 0.0 ? longest : 4.0;
}

juce::Array<GrooveTemplate> GrooveTemplate::factoryTemplates()
{
    const auto make = [] (const juce::String& id, const juce::String& name,
                          std::initializer_list<float> timing,
                          std::initializer_list<float> velocity)
    {
        GrooveTemplate groove;
        groove.grooveId = id;
        groove.name = name;
        groove.source = "factory";
        groove.stepsPerBeat = 4;
        groove.timingOffsets.addArray (timing.begin(), (int) timing.size());
        groove.velocityMultipliers.addArray (velocity.begin(), (int) velocity.size());
        return groove;
    };

    // These are authored MPC-style feels, not extracted proprietary groove files. The
    // percentages describe the long/short sixteenth relationship users already recognise.
    return {
        make ("@hostage-mpc54", "MPC-style 54%",
              { 0.0f, 0.08f, 0.0f, 0.08f, 0.0f, 0.08f, 0.0f, 0.08f,
                0.0f, 0.08f, 0.0f, 0.08f, 0.0f, 0.08f, 0.0f, 0.08f },
              { 1.08f, 0.94f, 1.00f, 0.92f, 1.05f, 0.94f, 0.99f, 0.92f,
                1.08f, 0.94f, 1.00f, 0.92f, 1.05f, 0.94f, 0.99f, 0.92f }),
        make ("@hostage-mpc62", "MPC-style 62%",
              { 0.0f, 0.24f, 0.0f, 0.24f, 0.0f, 0.24f, 0.0f, 0.24f,
                0.0f, 0.24f, 0.0f, 0.24f, 0.0f, 0.24f, 0.0f, 0.24f },
              { 1.10f, 0.90f, 1.01f, 0.88f, 1.07f, 0.91f, 0.98f, 0.88f,
                1.10f, 0.90f, 1.01f, 0.88f, 1.07f, 0.91f, 0.98f, 0.88f }),
        make ("@hostage-laidback", "Laid-back pocket",
              { 0.0f, 0.05f, -0.02f, 0.12f, 0.01f, 0.07f, -0.01f, 0.10f,
                0.0f, 0.06f, -0.03f, 0.13f, 0.02f, 0.08f, -0.01f, 0.11f },
              { 1.12f, 0.91f, 0.98f, 0.87f, 1.07f, 0.92f, 1.00f, 0.88f,
                1.10f, 0.90f, 0.97f, 0.86f, 1.06f, 0.91f, 0.99f, 0.87f })
    };
}

GrooveTemplate grooveFromLane (const Pattern& pattern,
                               const juce::String& laneId,
                               const juce::String& name)
{
    GrooveTemplate groove;
    groove.source = "imported";
    groove.name = name.trim().isNotEmpty() ? name.trim().substring (0, 80)
                                           : (pattern.name + " feel").substring (0, 80);

    const Lane* source = nullptr;
    for (const auto& lane : pattern.lanes)
    {
        if (laneId.isNotEmpty())
        {
            if (lane.laneId == laneId)
                source = &lane;
        }
        else if (lane.type == LaneType::note || lane.type == LaneType::chord
                   || lane.type == LaneType::drum)
        {
            source = &lane;
        }

        if (source != nullptr)
            break;
    }

    if (source == nullptr || source->steps.isEmpty())
        return groove;   // empty timingOffsets: nothing to read, and the caller can say so

    groove.stepsPerBeat = juce::jlimit (1, 16, source->stepsPerBeat);

    // The service caps a stored groove at 64 offsets, so stop there rather than build something
    // that would be silently truncated on the way in.
    const auto count = juce::jmin (64, source->steps.size());
    for (int i = 0; i < count; ++i)
        groove.timingOffsets.add (juce::jlimit (-0.5f, 0.5f, source->steps[i].microtiming));

    // Velocity is only meaningful where notes actually sound, and only relative to something.
    // One active step has no dynamics to describe — its own velocity IS the mean — so two is
    // the floor.
    int activeCount = 0;
    double velocitySum = 0.0;
    for (int i = 0; i < count; ++i)
        if (source->steps[i].active)
        {
            ++activeCount;
            velocitySum += (double) source->steps[i].velocity;
        }

    if (activeCount < 2)
        return groove;

    const auto mean = velocitySum / (double) activeCount;
    if (mean <= 0.0)
        return groove;

    for (int i = 0; i < count; ++i)
    {
        const auto& step = source->steps[i];
        // An inactive step keeps 1.0: it has no velocity of its own, and a zero here would
        // silence whatever step it later lands on.
        const auto multiplier = step.active ? (double) step.velocity / mean : 1.0;
        groove.velocityMultipliers.add (juce::jlimit (0.25f, 2.0f, (float) multiplier));
    }

    return groove;
}

float GestureShape::at (float phase) const
{
    if (points.isEmpty())
        return 0.0f;
    if (points.size() == 1)
        return points[0];

    // Wrapped, not clamped: a shape put on a lane longer than itself repeats. Running out and
    // holding the last value would turn a wobble into a wobble followed by silence.
    auto wrapped = std::fmod ((double) phase, 1.0);
    if (wrapped < 0.0)
        wrapped += 1.0;

    const auto scaled = wrapped * (double) points.size();
    const auto lower = (int) std::floor (scaled);
    const auto fraction = (float) (scaled - (double) lower);
    const auto a = points[lower % points.size()];
    const auto b = points[(lower + 1) % points.size()];
    return a + (b - a) * fraction;
}

juce::Array<GestureShape> GestureShape::factoryShapes()
{
    const auto make = [] (const juce::String& id, const juce::String& name,
                          const std::function<float (float)>& curve)
    {
        GestureShape shape;
        shape.gestureId = id;
        shape.name = name;
        shape.source = "factory";
        for (int i = 0; i < gestureShapePoints; ++i)
            shape.points.add (juce::jlimit (0.0f, 1.0f,
                                            curve ((float) i / (float) gestureShapePoints)));
        return shape;
    };

    // The four movements a hand actually makes, which is the point of shipping any: somebody
    // with an empty library still has something to put on a filter and hear what this does.
    return {
        make ("@hostage-rise", "Rise",   [] (float t) { return t; }),
        make ("@hostage-fall", "Fall",   [] (float t) { return 1.0f - t; }),
        // Up and back down inside one pass — the build-and-release every filter sweep is.
        make ("@hostage-swell", "Swell", [] (float t)
              { return t < 0.5f ? t * 2.0f : (1.0f - t) * 2.0f; }),
        // Four cycles around the middle: the wobble, deep enough to hear and not so deep that
        // it hits both ends and flattens there.
        make ("@hostage-wobble", "Wobble", [] (float t)
              { return 0.5f + 0.45f * std::sin (t * 4.0f * juce::MathConstants<float>::twoPi); }),
    };
}

GestureShape gestureFromLane (const Pattern& pattern,
                              const juce::String& laneId,
                              const juce::String& name)
{
    GestureShape shape;
    shape.source = "imported";
    shape.name = name.trim().isNotEmpty() ? name.trim().substring (0, 80)
                                          : (pattern.name + " move").substring (0, 80);

    const auto carriesACurve = [] (const Lane& lane)
    {
        // A note lane has velocities, not a curve. Only these two have a value per step.
        return lane.type == LaneType::parameter || lane.type == LaneType::cc;
    };

    const Lane* source = nullptr;
    for (const auto& lane : pattern.lanes)
    {
        if (laneId.isNotEmpty())
        {
            if (lane.laneId == laneId && carriesACurve (lane))
                source = &lane;
        }
        else if (carriesACurve (lane) && lane.lockSourceLaneId.isEmpty())
        {
            source = &lane;
        }

        if (source != nullptr)
            break;
    }

    if (source == nullptr || source->steps.isEmpty())
        return shape;   // empty points: nothing to read, and the caller can say so

    // Only active steps carry a value. The rest are what the lane's glide passes through, so
    // reading them would read zeroes that nobody ever heard.
    juce::Array<int> activeIndices;
    for (int i = 0; i < source->steps.size(); ++i)
        if (source->steps[i].active)
            activeIndices.add (i);

    // One value is a position, not a movement. Two is the least that can describe going
    // somewhere, which is the same floor grooveFromLane puts on dynamics.
    if (activeIndices.size() < 2)
        return shape;

    const auto steps = (double) source->steps.size();
    for (int i = 0; i < gestureShapePoints; ++i)
    {
        const auto position = ((double) i / (double) gestureShapePoints) * steps;

        // Between which two active steps does this position fall? Before the first and after
        // the last, hold the nearest — the lane had no movement out there to describe.
        int before = activeIndices.getFirst();
        int after = activeIndices.getLast();
        for (int k = 0; k < activeIndices.size(); ++k)
        {
            if ((double) activeIndices[k] <= position)
                before = activeIndices[k];
            if ((double) activeIndices[k] >= position)
            {
                after = activeIndices[k];
                break;
            }
        }

        const auto a = source->steps[before].value;
        const auto b = source->steps[after].value;
        const auto span = (double) (after - before);
        const auto fraction = span > 0.0 ? juce::jlimit (0.0, 1.0, (position - (double) before) / span)
                                         : 0.0;
        shape.points.add (juce::jlimit (0.0f, 1.0f, a + (b - a) * (float) fraction));
    }

    return shape;
}

bool applyGestureShape (Pattern& pattern, const GestureShape& shape,
                        const juce::String& laneId, float amount)
{
    if (shape.points.isEmpty())
        return false;

    Lane* target = nullptr;
    for (auto& lane : pattern.lanes)
        if (lane.laneId == laneId
            && (lane.type == LaneType::parameter || lane.type == LaneType::cc))
        {
            target = &lane;
            break;
        }

    if (target == nullptr || target->steps.isEmpty())
        return false;

    const auto depth = juce::jlimit (0.0f, 1.0f, amount);

    // The shape's own mean is its neutral. Scaling toward it keeps "the same wobble, gentler"
    // centred where the wobble was, instead of dragging it toward whatever the lane held — an
    // inactive step's value is not a value, and blending with it would make the result depend
    // on history nobody can see.
    double sum = 0.0;
    for (const auto point : shape.points)
        sum += (double) point;
    const auto mean = (float) (sum / (double) shape.points.size());

    const auto steps = target->steps.size();
    for (int i = 0; i < steps; ++i)
    {
        auto& step = target->steps.getReference (i);
        const auto sampled = shape.at ((float) i / (float) steps);
        step.value = juce::jlimit (0.0f, 1.0f, mean + (sampled - mean) * depth);
        // A gesture is a movement, so every step it writes sounds. A curve written into
        // inactive steps is a curve nothing plays.
        step.active = true;
    }

    // Without glide the lane steps between values, which is a staircase rather than a sweep —
    // and the gesture recorder sets it for the same reason on the lanes it writes.
    target->glide = true;
    return true;
}

void applyGrooveTemplate (Pattern& pattern, const GrooveTemplate& groove,
                          float amount, bool applyVelocity)
{
    if (groove.timingOffsets.isEmpty())
        return;

    const auto strength = juce::jlimit (0.0f, 1.0f, amount);
    const auto grooveRate = juce::jmax (1, groove.stepsPerBeat);
    for (auto& lane : pattern.lanes)
    {
        const auto laneRate = juce::jmax (1, lane.stepsPerBeat);
        for (int i = 0; i < lane.steps.size(); ++i)
        {
            auto& step = lane.steps.getReference (i);
            const auto phase = (double) i * (double) grooveRate / (double) laneRate;
            const auto grooveStep = ((int) std::round (phase)) % groove.timingOffsets.size();
            const auto laneRelativeOffset = groove.timingOffsets[grooveStep]
                                              * (float) laneRate / (float) grooveRate;
            step.microtiming = juce::jlimit (-0.5f, 0.5f, laneRelativeOffset * strength);

            const auto noteLane = lane.type == LaneType::note || lane.type == LaneType::chord
                                  || lane.type == LaneType::drum;
            if (applyVelocity && noteLane && step.active
                && ! groove.velocityMultipliers.isEmpty())
            {
                const auto multiplier = groove.velocityMultipliers[
                    grooveStep % groove.velocityMultipliers.size()];
                const auto blended = 1.0f + (multiplier - 1.0f) * strength;
                step.velocity = juce::jlimit (1, 127,
                                              juce::roundToInt ((float) step.velocity * blended));
            }
        }
    }

    pattern.appliedGrooveId = groove.grooveId;
    pattern.appliedGrooveAmount = strength;
}

namespace
{
    juce::uint32 variationHash (juce::uint32 value) noexcept
    {
        value ^= value >> 16;
        value *= 0x7feb352du;
        value ^= value >> 15;
        value *= 0x846ca68bu;
        return value ^ (value >> 16);
    }

    float variationUnit (juce::uint32 seed, int lane, int step, juce::uint32 salt) noexcept
    {
        const auto mixed = variationHash (seed ^ salt
                                          ^ ((juce::uint32) lane * 0x9e3779b9u)
                                          ^ ((juce::uint32) step * 0x85ebca6bu));
        return (float) (mixed & 0x00ffffffu) / (float) 0x01000000u;
    }

    bool isNoteLane (LaneType type) noexcept
    {
        return type == LaneType::note || type == LaneType::chord || type == LaneType::drum;
    }

    void makeFeelVariation (Lane& lane, juce::uint32 seed, int laneIndex, float amount)
    {
        for (int stepIndex = 0; stepIndex < lane.steps.size(); ++stepIndex)
        {
            auto& step = lane.steps.getReference (stepIndex);
            if (! step.active)
                continue;

            const auto random = variationUnit (seed, laneIndex, stepIndex, 0x42b1d5a7u);
            if (isNoteLane (lane.type))
            {
                const auto velocityDelta = (int) std::round ((random - 0.42f) * 28.0f * amount);
                step.velocity = juce::jlimit (1, 127, step.velocity + velocityDelta);
                step.gate = juce::jlimit (0.05f, 4.0f,
                                          step.gate + (random - 0.5f) * 0.22f * amount);
                step.microtiming = juce::jlimit (-0.5f, 0.5f,
                                                  step.microtiming
                                                    + ((stepIndex & 1) != 0 ? 0.045f : -0.018f) * amount);
            }
            else
            {
                step.value = juce::jlimit (0.0f, 1.0f,
                                           step.value + (random - 0.5f) * 0.24f * amount);
            }
        }
    }

    void makeSparseVariation (Lane& lane, juce::uint32 seed, int laneIndex, float amount)
    {
        int firstActive = -1;
        int remaining = 0;
        for (int stepIndex = 0; stepIndex < lane.steps.size(); ++stepIndex)
        {
            auto& step = lane.steps.getReference (stepIndex);
            if (! step.active)
                continue;

            if (firstActive < 0)
                firstActive = stepIndex;

            const auto random = variationUnit (seed, laneIndex, stepIndex, 0xc2b2ae35u);
            const auto removeChance = 0.18f + amount * 0.42f;
            if (random < removeChance)
            {
                step.active = false;
                step.tie = false;
                continue;
            }

            ++remaining;
            if (isNoteLane (lane.type)
                && variationUnit (seed, laneIndex, stepIndex, 0x27d4eb2fu) < amount * 0.24f)
            {
                const int octave = variationUnit (seed, laneIndex, stepIndex, 0x165667b1u) < 0.5f
                                     ? -12 : 12;
                step.note = juce::jlimit (0, 127, step.note + octave);
                for (int noteIndex = 0; noteIndex < step.chordNotes.size(); ++noteIndex)
                    step.chordNotes.set (noteIndex,
                                         juce::jlimit (0, 127, step.chordNotes[noteIndex] + octave));
            }
        }

        // A one-note phrase must remain a phrase; sparse never means accidentally empty.
        if (remaining == 0 && firstActive >= 0)
            lane.steps.getReference (firstActive).active = true;
    }

    void makeFillVariation (Lane& lane, juce::uint32 seed, int laneIndex, float amount)
    {
        const auto count = lane.steps.size();
        if (count == 0)
            return;

        const auto fillStart = juce::jmax (0, count * 3 / 4);
        if (! isNoteLane (lane.type))
        {
            for (int stepIndex = fillStart; stepIndex < count; ++stepIndex)
            {
                auto& step = lane.steps.getReference (stepIndex);
                if (step.active)
                {
                    const auto progress = (float) (stepIndex - fillStart + 1)
                                          / (float) juce::jmax (1, count - fillStart);
                    step.value = juce::jlimit (0.0f, 1.0f,
                                               step.value + progress * amount * 0.18f);
                }
            }
            return;
        }

        int lastActive = -1;
        for (int stepIndex = 0; stepIndex < count; ++stepIndex)
            if (lane.steps.getReference (stepIndex).active)
                lastActive = stepIndex;
        if (lastActive < 0)
            return;

        const auto stride = amount < 0.34f ? 4 : (amount < 0.67f ? 2 : 1);
        for (int stepIndex = fillStart; stepIndex < count; ++stepIndex)
        {
            auto& step = lane.steps.getReference (stepIndex);
            if (! step.active && ((stepIndex - fillStart) % stride) == stride - 1)
            {
                int templateIndex = stepIndex - 1;
                while (templateIndex >= 0 && ! lane.steps.getReference (templateIndex).active)
                    --templateIndex;
                if (templateIndex < 0)
                    templateIndex = lastActive;

                step = lane.steps.getReference (templateIndex);
                step.active = true;
                step.tie = false;
                step.probability = juce::jmax (step.probability, 85);
                step.ratchets = amount > 0.8f ? 3 : 2;
            }
            else if (step.active && stepIndex > fillStart
                     && variationUnit (seed, laneIndex, stepIndex, 0xd3a2646cu) < amount * 0.55f)
            {
                step.ratchets = juce::jmax (step.ratchets, amount > 0.8f ? 3 : 2);
            }
        }
    }
}

Pattern makePatternVariation (const Pattern& source, char label, float amount)
{
    const auto normalizedLabel = label == 'B' || label == 'C' || label == 'D' ? label : 'B';
    const auto intensity = juce::jlimit (0.0f, 1.0f, amount);
    const auto labelText = juce::String::charToString ((juce::juce_wchar) normalizedLabel);

    Pattern variation = source;
    variation.patternId = juce::Uuid().toDashedString();
    variation.name = source.name + " " + labelText;
    variation.seed = intensity == 0.0f ? source.seed : juce::jmax ((juce::uint32) 1,
                                 variationHash (source.seed ^ ((juce::uint32) normalizedLabel << 24)));
    variation.variationGroupId = source.variationGroupId.isNotEmpty()
                                   ? source.variationGroupId : source.patternId;
    variation.variationLabel = labelText;
    variation.variationSourcePatternId = source.variationSourcePatternId.isNotEmpty()
                                           ? source.variationSourcePatternId : source.patternId;
    variation.variationAmount = intensity;

    juce::StringArray oldLaneIds, newLaneIds;
    for (int laneIndex = 0; laneIndex < source.lanes.size(); ++laneIndex)
    {
        auto& lane = variation.lanes.getReference (laneIndex);
        oldLaneIds.add (lane.laneId);
        if (lane.variationSourceLaneId.isEmpty())
            lane.variationSourceLaneId = lane.laneId;
        lane.laneId = juce::Uuid().toDashedString();
        newLaneIds.add (lane.laneId);

        if (intensity > 0.0f && lane.lockSourceLaneId.isEmpty())
        {
            if (normalizedLabel == 'B') makeFeelVariation (lane, source.seed, laneIndex, intensity);
            if (normalizedLabel == 'C') makeSparseVariation (lane, source.seed, laneIndex, intensity);
            if (normalizedLabel == 'D') makeFillVariation (lane, source.seed, laneIndex, intensity);
        }
    }

    // Repoint each implementation lane at the generated visible lane. Its trigger timing
    // follows that lane, but a D fill never invents parameter locks for newly filled notes.
    for (int laneIndex = 0; laneIndex < variation.lanes.size(); ++laneIndex)
    {
        auto& lockLane = variation.lanes.getReference (laneIndex);
        if (lockLane.lockSourceLaneId.isEmpty())
            continue;

        const auto sourceIndex = oldLaneIds.indexOf (lockLane.lockSourceLaneId);
        if (! juce::isPositiveAndBelow (sourceIndex, newLaneIds.size()))
        {
            lockLane.lockSourceLaneId.clear();
            continue;
        }

        lockLane.lockSourceLaneId = newLaneIds[sourceIndex];
        const auto& triggerLane = variation.lanes.getReference (sourceIndex);
        const auto stepCount = juce::jmin (lockLane.steps.size(), triggerLane.steps.size());
        for (int stepIndex = 0; stepIndex < stepCount; ++stepIndex)
        {
            auto& lock = lockLane.steps.getReference (stepIndex);
            const auto& trigger = triggerLane.steps.getReference (stepIndex);
            lock.active = lock.active && trigger.active;
            if (lock.active)
            {
                lock.microtiming = trigger.microtiming;
                lock.probability = trigger.probability;
                lock.conditionEvery = trigger.conditionEvery;
                lock.conditionOffset = trigger.conditionOffset;
            }
        }
    }

    return variation;
}

namespace
{
    /** A deterministic signed nudge in -1..+1 for one named thing in one scene variation.
        Seeded from the scene, the label and the name, so asking for "B at 40%" twice gives the
        same scene — which is what makes a variation something you can rehearse. */
    float sceneNudge (const juce::String& sceneId, char label, const juce::String& key,
                      juce::uint32 salt) noexcept
    {
        const auto seed = (juce::uint32) juce::jmax (1, std::abs (sceneId.hashCode()))
                          ^ ((juce::uint32) label << 24);
        const auto mixed = variationHash (seed ^ salt
                                          ^ (juce::uint32) juce::jmax (1, std::abs (key.hashCode())));
        return 2.0f * ((float) (mixed & 0x00ffffffu) / (float) 0x01000000u) - 1.0f;
    }
}

void makeSceneVariation (const Scene& source, char label, float amount,
                         juce::Array<Pattern>& patterns, juce::Array<Clip>& clips,
                         Scene& out,
                         const SceneParameterIsContinuous& isContinuous, const Scene* previous)
{
    const auto normalizedLabel = label == 'B' || label == 'C' || label == 'D' ? label : 'B';
    const auto intensity = juce::jlimit (0.0f, 1.0f, amount);
    const auto labelText = juce::String::charToString ((juce::juce_wchar) normalizedLabel);

    out = source;
    out.sceneId = juce::Uuid().toDashedString();
    out.name = source.name + " " + labelText;
    out.variationGroupId = source.variationGroupId.isNotEmpty() ? source.variationGroupId
                                                                : source.sceneId;
    out.variationLabel = labelText;
    out.variationSourceSceneId = source.variationSourceSceneId.isNotEmpty()
                                   ? source.variationSourceSceneId : source.sceneId;
    out.variationAmount = intensity;
    out.clipIds.clear();

    // -- the clips ------------------------------------------------------------------------
    for (const auto& clipId : source.clipIds)
    {
        const Clip* sourceClip = nullptr;
        for (const auto& candidate : clips)
            if (candidate.clipId == clipId)
            {
                sourceClip = &candidate;
                break;
            }

        // A scene can name a clip that has since been removed. Skipping it is right: the
        // variation is of what the scene actually launches now.
        if (sourceClip == nullptr)
            continue;

        const Pattern* sourcePattern = nullptr;
        for (const auto& candidate : patterns)
            if (candidate.patternId == sourceClip->patternId)
            {
                sourcePattern = &candidate;
                break;
            }

        // A clip with no pattern still belongs to the scene — it is launchable and it plays
        // nothing — so it is carried across rather than dropped.
        if (sourcePattern == nullptr)
        {
            out.clipIds.add (clipId);
            continue;
        }

        // Reuse the pattern variation that already exists rather than minting a rival. This is
        // what makes a scene variation and createPatternVariations agree: both address a
        // variation by its group and its label, so B is B whichever of them made it.
        const auto groupId = sourcePattern->variationGroupId.isNotEmpty()
                               ? sourcePattern->variationGroupId : sourcePattern->patternId;
        juce::String variationPatternId;
        for (const auto& candidate : patterns)
            if (candidate.variationGroupId == groupId && candidate.variationLabel == labelText)
            {
                variationPatternId = candidate.patternId;
                break;
            }

        if (variationPatternId.isEmpty())
        {
            auto minted = makePatternVariation (*sourcePattern, normalizedLabel, intensity);
            minted.variationGroupId = groupId;
            minted.variationSourcePatternId = sourcePattern->patternId;
            variationPatternId = minted.patternId;
            patterns.add (std::move (minted));
        }

        // A clip is how a pattern is launched, so a varied pattern needs one of its own. It
        // inherits the source clip's launch behaviour — quantization, looping, fill — because
        // the B section of a set should start the way the A section does.
        if (previous != nullptr)
        {
            const auto existing = std::find_if (clips.begin(), clips.end(), [&] (const Clip& clip)
            {
                return clip.variationSourceClipId == clipId && clip.patternId == variationPatternId
                    && previous->clipIds.contains (clip.clipId);
            });
            if (existing != clips.end())
            {
                out.clipIds.add (existing->clipId);
                continue;
            }

            // Older scenes did not record the source clip. Adopt a unique match within
            // this scene only. Ambiguous or user-renamed legacy clips remain untouched.
            const auto generatedName = sourceClip->name + " " + labelText;
            const auto sameSource = [&] (const Clip& clip)
            {
                return clip.name == sourceClip->name && clip.patternId == sourceClip->patternId
                    && source.clipIds.contains (clip.clipId);
            };
            if (std::count_if (clips.begin(), clips.end(), sameSource) == 1)
            {
                Clip* legacy = nullptr;
                for (auto& candidate : clips)
                {
                    if (candidate.variationSourceClipId.isNotEmpty() || candidate.name != generatedName
                        || candidate.patternId != variationPatternId || !previous->clipIds.contains (candidate.clipId)
                        || source.clipIds.contains (candidate.clipId)) continue;
                    if (legacy != nullptr) { legacy = nullptr; break; }
                    legacy = &candidate;
                }
                if (legacy != nullptr)
                {
                    legacy->variationSourceClipId = clipId;
                    out.clipIds.add (legacy->clipId);
                    continue;
                }
            }
        }
        Clip variationClip = *sourceClip;
        variationClip.clipId = juce::Uuid().toDashedString();
        variationClip.name = sourceClip->name + " " + labelText;
        variationClip.patternId = variationPatternId;
        variationClip.variationSourceClipId = clipId;
        // Follow actions name clips by id, and the source's target is a clip in the SOURCE
        // scene. Carrying it over would make the variation hand off into the section it is a
        // variation of, which is never what was meant.
        variationClip.followClipId.clear();
        variationClip.followAction = "none";
        variationClip.followAfterLoops = 0;
        // Freeze is a rendering of the source clip's output, so it does not describe this one.
        variationClip.frozenMidi = false;
        variationClip.frozenFromClipId.clear();
        variationClip.frozenNoteCount = 0;

        out.clipIds.add (variationClip.clipId);
        clips.add (std::move (variationClip));
    }

    // -- the continuous half --------------------------------------------------------------
    // Levels move by up to a quarter of the scale at full intensity. A variation that swung a
    // fader end to end would not be a variation of the thing you are playing, it would be a
    // different mix.
    for (auto& slot : out.slots)
    {
        if (slot.applyVolume)
            slot.volume = juce::jlimit (0.0f, 2.0f,
                                        slot.volume + 0.5f * intensity
                                          * sceneNudge (source.sceneId, normalizedLabel,
                                                        slot.partId + "/vol", 0x51ed270bu));
        if (slot.applyPan)
            slot.pan = juce::jlimit (-1.0f, 1.0f,
                                     slot.pan + 0.35f * intensity
                                       * sceneNudge (source.sceneId, normalizedLabel,
                                                     slot.partId + "/pan", 0x2545f491u));
        // slot.mute and slot.enabled are deliberately untouched: there is no such thing as
        // forty per cent muted, and flipping one would be the program overruling a decision.
    }

    for (auto& macro : out.macros)
        macro.value = juce::jlimit (0.0f, 1.0f,
                                    macro.value + 0.4f * intensity
                                      * sceneNudge (source.sceneId, normalizedLabel,
                                                    macro.macroId, 0x9e3779b9u));

    for (auto& parameter : out.parameters)
    {
        // Unknown means hold. A parameter left where it was is never wrong; a five-way waveform
        // selector moved four tenths of the way to somewhere is a byte the synth cannot read.
        if (! isContinuous || ! isContinuous (parameter.targetId, parameter.parameterId))
            continue;

        parameter.value = juce::jlimit (0.0f, 1.0f,
                                        parameter.value + 0.4f * intensity
                                          * sceneNudge (source.sceneId, normalizedLabel,
                                                        parameter.targetId + "/" + parameter.parameterId,
                                                        0x85ebca6bu));
    }
}

// -- serialization ---------------------------------------------------------------------------

static juce::var stepToVar (const PatternStep& step)
{
    auto* s = new juce::DynamicObject();
    s->setProperty ("active",      step.active);
    s->setProperty ("note",        step.note);
    s->setProperty ("velocity",    step.velocity);
    s->setProperty ("value",       step.value);
    s->setProperty ("gate",        step.gate);
    s->setProperty ("microtiming", step.microtiming);
    s->setProperty ("probability", step.probability);
    s->setProperty ("ratchets",    step.ratchets);
    s->setProperty("accent",step.accent); s->setProperty("slide",step.slide);
    s->setProperty ("tie",         step.tie);
    s->setProperty ("every",       step.conditionEvery);
    s->setProperty ("offset",      step.conditionOffset);

    if (! step.chordNotes.isEmpty())
    {
        juce::Array<juce::var> notes;
        for (const auto note : step.chordNotes)
            notes.add (note);
        s->setProperty ("chord", notes);
    }

    return juce::var (s);
}

static PatternStep stepFromVar (const juce::var& stored)
{
    PatternStep step;
    step.active      = (bool) stored.getProperty ("active", false);
    step.note        = intOf (stored, "note", 60, 0, 127);
    step.velocity    = intOf (stored, "velocity", 100, 1, 127);
    step.value       = floatOf (stored, "value", 0.0f, 0.0f, 1.0f);
    step.gate        = floatOf (stored, "gate", 0.5f, 0.05f, 4.0f);
    step.microtiming = floatOf (stored, "microtiming", 0.0f, -0.5f, 0.5f);
    step.probability = intOf (stored, "probability", 100, 0, 100);
    step.ratchets    = intOf (stored, "ratchets", 1, 1, 8);
    step.accent=(bool)stored.getProperty("accent",false);step.slide=(bool)stored.getProperty("slide",false);
    step.tie         = (bool) stored.getProperty ("tie", false);
    step.conditionEvery  = intOf (stored, "every", 1, 1, 16);
    step.conditionOffset = intOf (stored, "offset", 0, 0, 15);

    if (const auto* chord = stored.getProperty ("chord", {}).getArray())
        for (const auto& note : *chord)
            step.chordNotes.add (juce::jlimit (0, 127, (int) note));

    return step;
}

juce::var patternToVar (const Pattern& pattern)
{
    juce::Array<juce::var> laneVars;
    for (const auto& lane : pattern.lanes)
    {
        juce::Array<juce::var> stepVars;
        for (const auto& step : lane.steps)
            stepVars.add (stepToVar (step));

        auto* l = new juce::DynamicObject();
        if (lane.variationSourceLaneId.isNotEmpty())
            l->setProperty ("variationSourceLaneId", lane.variationSourceLaneId);
        l->setProperty ("laneId",        lane.laneId);
        l->setProperty ("type",          laneTypeName (lane.type));
        l->setProperty ("name",          lane.name);
        l->setProperty ("targetPartId",  lane.targetPartId);
        l->setProperty ("targetId",      lane.targetId);
        l->setProperty ("parameterId",   lane.parameterId);
        l->setProperty ("targetCeId",    lane.targetCeId);
        l->setProperty ("channel",       lane.channel);
        l->setProperty ("ccNumber",      lane.ccNumber);
        l->setProperty("lineRoot",lane.lineRoot);l->setProperty("lineAccent",lane.lineAccent);l->setProperty("lineFollow",lane.lineFollow);l->setProperty("lineGlide",lane.lineGlide);l->setProperty("bendRange",lane.bendRange);
        l->setProperty("drumLevel",lane.drumLevel);
            l->setProperty("duckAttackMs",lane.duckAttackMs);
            l->setProperty("duckHoldMs",lane.duckHoldMs);
            l->setProperty("lineSource",lane.lineSource);l->setProperty("lineDiatonic",lane.lineDiatonic);l->setProperty("lineLatch",lane.lineLatch);l->setProperty("duckPads",lane.duckPads);
            l->setProperty("duckNotes",lane.duckNotes);l->setProperty("duckStrength",lane.duckStrength);l->setProperty("duckReleaseMs",lane.duckReleaseMs);
            juce::var depths(new juce::DynamicObject());for(auto& [id,db]:lane.duckLevels)depths.getDynamicObject()->setProperty(juce::Identifier(id),db);
            l->setProperty("duckLevels",depths);
            l->setProperty("duckExtra",juce::var(lane.duckExtra));
            l->setProperty("chokeGroup",lane.chokeGroup);
        l->setProperty("duckPartId",lane.duckPartId); l->setProperty("duckDepthDb",lane.duckDepthDb); l->setProperty("duckReleaseSteps",lane.duckReleaseSteps);
        l->setProperty ("drumNote",      lane.drumNote);
        l->setProperty ("stepCount",     lane.stepCount);
        l->setProperty ("stepsPerBeat",  lane.stepsPerBeat);
        l->setProperty ("muted",         lane.muted);
        l->setProperty("fxSharedPart",lane.fxSharedPart);
        l->setProperty("fxRelative",lane.fxRelative);l->setProperty("fxReturn",lane.fxReturn);l->setProperty("fxRange",lane.fxRange);
        l->setProperty ("glide",         lane.glide);
        l->setProperty ("lockSourceLaneId", lane.lockSourceLaneId);
        l->setProperty ("euclidPulses",  lane.euclidPulses);
        l->setProperty ("euclidRotation",lane.euclidRotation);
        l->setProperty ("steps",         stepVars);
        laneVars.add (juce::var (l));
    }

    auto* p = new juce::DynamicObject();
    p->setProperty ("patternId", pattern.patternId);
    p->setProperty ("name",      pattern.name);
    p->setProperty ("swing",     pattern.swing);
    p->setProperty ("seed",      (juce::int64) pattern.seed);
    p->setProperty ("variationGroupId", pattern.variationGroupId);
    p->setProperty ("variationLabel", pattern.variationLabel);
    p->setProperty ("variationSourcePatternId", pattern.variationSourcePatternId);
    p->setProperty ("kitRate",pattern.kitRate);
    p->setProperty ("kitMode", pattern.kitMode);
    p->setProperty ("kitDrum", pattern.kitDrum);
    p->setProperty ("kitFull", pattern.kitFull);
    p->setProperty ("kitVelocity", pattern.kitVelocity);
    p->setProperty("energyDonor",pattern.energyDonor);
    p->setProperty ("energy", pattern.energy);
    p->setProperty("energyLines",pattern.energyLines);
    p->setProperty("fixedKitVelocity",pattern.fixedKitVelocity);
    p->setProperty ("energyEnabled", pattern.energyEnabled);
    p->setProperty ("variationAmount", pattern.variationAmount);
    p->setProperty ("appliedGrooveId", pattern.appliedGrooveId);
    p->setProperty ("appliedGrooveAmount", pattern.appliedGrooveAmount);
    p->setProperty ("lanes",     laneVars);
    return juce::var (p);
}

bool patternFromVar (const juce::var& stored, Pattern& out)
{
    out = Pattern();
    out.patternId = stored.getProperty ("patternId", {}).toString();
    if (out.patternId.isEmpty())
        return false;

    out.name  = stored.getProperty ("name", {}).toString();
    out.swing = floatOf (stored, "swing", 0.0f, 0.0f, 0.75f);
    // Older sessions wrote the low 32 bits as a signed integer.
    const auto seed = (juce::int64) stored.getProperty ("seed", 1);
    out.seed = seed >= -2147483648LL && seed <= 0xffffffffLL && seed != 0 ? (juce::uint32) seed : 1u;
    out.variationGroupId = stored.getProperty ("variationGroupId", {}).toString();
    out.variationLabel = stored.getProperty ("variationLabel", {}).toString();
    if (! juce::StringArray { "", "A", "B", "C", "D" }.contains (out.variationLabel))
        out.variationLabel.clear();
    out.variationSourcePatternId = stored.getProperty ("variationSourcePatternId", {}).toString();
    out.kitRate = intOf(stored,"kitRate",4,2,12);
    out.kitMode = stored.getProperty ("kitMode","play").toString();
    out.kitDrum = intOf (stored,"kitDrum",0,0,127);
    out.kitVelocity = intOf (stored,"kitVelocity",96,1,127);
    out.kitFull = (bool) stored.getProperty ("kitFull",false);
    out.energyDonor=stored.getProperty("energyDonor",{}).toString();
    out.energy = intOf (stored, "energy", 0, -100, 100);
    out.energyLines=(bool)stored.getProperty("energyLines",false);
    out.fixedKitVelocity=(bool)stored.getProperty("fixedKitVelocity",false);
    out.energyEnabled = (bool) stored.getProperty ("energyEnabled", false);
    out.variationAmount = floatOf (stored, "variationAmount", 0.55f, 0.0f, 1.0f);
    out.appliedGrooveId = stored.getProperty ("appliedGrooveId", {}).toString();
    out.appliedGrooveAmount = floatOf (stored, "appliedGrooveAmount", 0.0f, 0.0f, 1.0f);

    juce::StringArray seenLaneIds;
    if (const auto* laneArray = stored.getProperty ("lanes", {}).getArray())
    {
        for (const auto& l : *laneArray)
        {
            Lane lane;
            lane.laneId = l.getProperty ("laneId", {}).toString();
            if (lane.laneId.isEmpty() || seenLaneIds.contains (lane.laneId))
                return false;
            seenLaneIds.add (lane.laneId);
            lane.variationSourceLaneId = l["variationSourceLaneId"].toString();

            lane.type          = laneTypeFromName (l.getProperty ("type", {}).toString());
            lane.name          = l.getProperty ("name", {}).toString();
            lane.targetPartId  = l.getProperty ("targetPartId", {}).toString();
            lane.targetId      = l.getProperty ("targetId", {}).toString();
            lane.parameterId   = l.getProperty ("parameterId", {}).toString();
            lane.targetCeId    = l.getProperty ("targetCeId", {}).toString();
            lane.channel       = intOf (l, "channel", 1, 1, 16);
            lane.ccNumber      = intOf (l, "ccNumber", 74, 0, 127);
            lane.bendRange=intOf(l,"bendRange",2,1,48);lane.lineRoot=intOf(l,"lineRoot",60,0,127);lane.lineAccent=intOf(l,"lineAccent",24,0,127);lane.lineFollow=l.getProperty("lineFollow","off").toString();lane.lineGlide=l.getProperty("lineGlide","synth").toString();
            lane.drumLevel=intOf(l,"drumLevel",100,0,200);
            lane.duckAttackMs=intOf(l,"duckAttackMs",1,1,200);
            lane.duckHoldMs=intOf(l,"duckHoldMs",0,0,500);
            lane.lineSource=l["lineSource"].toString();lane.lineLatch=(bool)l["lineLatch"];lane.lineDiatonic=(bool)l["lineDiatonic"];lane.duckPads=(bool)l.getProperty("duckPads",true);lane.duckNotes=(bool)l["duckNotes"];
            lane.duckReleaseMs=intOf(l,"duckReleaseMs",0,0,4000);lane.duckStrength=intOf(l,"duckStrength",0,0,100);
            if(auto* depths=l["duckLevels"].getDynamicObject())for(auto entry:depths->getProperties())lane.duckLevels[entry.name.toString()]=juce::jlimit(0,30,(int)entry.value);
            if(auto* ids=l["duckExtra"].getArray())for(auto& id:*ids)lane.duckExtra.addIfNotAlreadyThere(id.toString());
            lane.chokeGroup=intOf(l,"chokeGroup",0,0,8);
            lane.duckPartId=l.getProperty("duckPartId",{}).toString(); lane.duckDepthDb=intOf(l,"duckDepthDb",8,0,30); lane.duckReleaseSteps=intOf(l,"duckReleaseSteps",1,1,16);
            lane.drumNote      = intOf (l, "drumNote", 36, 0, 127);
            lane.stepCount     = intOf (l, "stepCount", 16, 1, 128);
            lane.stepsPerBeat  = intOf (l, "stepsPerBeat", 4, 1, 16);
            lane.muted         = (bool) l.getProperty ("muted", false);
            lane.fxSharedPart=l.getProperty("fxSharedPart",{}).toString();
            lane.fxRelative=(bool)l.getProperty("fxRelative",false);lane.fxReturn=(bool)l.getProperty("fxReturn",false);lane.fxRange=floatOf(l,"fxRange",.3f,0.f,1.f);
            lane.glide         = (bool) l.getProperty ("glide", false);
            lane.lockSourceLaneId = l.getProperty ("lockSourceLaneId", {}).toString();
            lane.euclidPulses  = intOf (l, "euclidPulses", 0, 0, 128);
            lane.euclidRotation= intOf (l, "euclidRotation", 0, -128, 128);

            if (const auto* stepArray = l.getProperty ("steps", {}).getArray())
                for (const auto& s : *stepArray)
                    lane.steps.add (stepFromVar (s));

            lane.resizeSteps();   // a short or long step array is a nit, not a bad document
            out.lanes.add (std::move (lane));
        }
    }

    return true;
}

juce::var grooveTemplateToVar (const GrooveTemplate& groove)
{
    juce::Array<juce::var> timing, velocity;
    for (const auto value : groove.timingOffsets)
        timing.add (value);
    for (const auto value : groove.velocityMultipliers)
        velocity.add (value);

    auto* g = new juce::DynamicObject();
    g->setProperty ("grooveId", groove.grooveId);
    g->setProperty ("name", groove.name);
    g->setProperty ("source", groove.source);
    g->setProperty ("stepsPerBeat", groove.stepsPerBeat);
    g->setProperty ("timingOffsets", timing);
    g->setProperty ("velocityMultipliers", velocity);
    return juce::var (g);
}

juce::var gestureShapeToVar (const GestureShape& shape)
{
    juce::Array<juce::var> points;
    for (const auto value : shape.points)
        points.add (value);

    auto* g = new juce::DynamicObject();
    g->setProperty ("gestureId", shape.gestureId);
    g->setProperty ("name",      shape.name);
    g->setProperty ("source",    shape.source);
    g->setProperty ("points",    points);
    return juce::var (g);
}

bool gestureShapeFromVar (const juce::var& stored, GestureShape& out)
{
    out = GestureShape();
    out.gestureId = stored.getProperty ("gestureId", {}).toString();
    out.name = stored.getProperty ("name", {}).toString().trim().substring (0, 80);
    if (out.gestureId.isEmpty())
        return false;

    out.source = stored.getProperty ("source", "imported").toString() == "factory" ? "factory"
                                                                                   : "imported";
    if (const auto* points = stored.getProperty ("points", {}).getArray())
        for (const auto& value : *points)
        {
            // A shape longer than the fixed table is truncated rather than refused: a file from
            // a build with more resolution should still be playable here, just coarser.
            if (out.points.size() >= gestureShapePoints)
                break;
            out.points.add (juce::jlimit (0.0f, 1.0f, (float) (double) value));
        }

    // One point is a position, not a movement — the same floor gestureFromLane applies.
    return out.points.size() >= 2;
}

bool grooveTemplateFromVar (const juce::var& stored, GrooveTemplate& out)
{
    out = GrooveTemplate();
    out.grooveId = stored.getProperty ("grooveId", {}).toString();
    out.name = stored.getProperty ("name", {}).toString().trim().substring (0, 80);
    if (out.grooveId.isEmpty() || out.name.isEmpty())
        return false;
    out.source = stored.getProperty ("source", "imported").toString() == "factory"
                   ? "factory" : "imported";
    out.stepsPerBeat = intOf (stored, "stepsPerBeat", 4, 1, 16);
    if (const auto* values = stored.getProperty ("timingOffsets", {}).getArray())
        for (const auto& value : *values)
        {
            if (out.timingOffsets.size() >= 64)
                break;
            out.timingOffsets.add (juce::jlimit (-0.5f, 0.5f, (float) (double) value));
        }
    if (out.timingOffsets.size() < 2)
        return false;
    if (const auto* values = stored.getProperty ("velocityMultipliers", {}).getArray())
        for (const auto& value : *values)
        {
            if (out.velocityMultipliers.size() >= 64)
                break;
            out.velocityMultipliers.add (juce::jlimit (0.25f, 2.0f, (float) (double) value));
        }
    return true;
}

juce::var clipToVar (const Clip& clip)
{
    auto* c = new juce::DynamicObject();
    c->setProperty ("clipId",           clip.clipId);
    c->setProperty ("name",             clip.name);
    c->setProperty ("patternId",        clip.patternId);
    c->setProperty ("launchQuantize",   quantizeName (clip.launchQuantize));
    c->setProperty ("loop",             clip.loop);
    c->setProperty ("followClipId",     clip.followClipId);
    c->setProperty ("followAfterLoops", clip.followAfterLoops);
    c->setProperty ("followAction",     clip.followAction);
    c->setProperty ("looperLayer",      clip.looperLayer);
    c->setProperty ("overdubPasses",    clip.overdubPasses);
    c->setProperty ("gestureClip",      clip.gestureClip);
    c->setProperty ("gesturePasses",    clip.gesturePasses);
    c->setProperty ("frozenMidi",       clip.frozenMidi);
    c->setProperty ("frozenFromClipId", clip.frozenFromClipId);
    c->setProperty ("frozenCycles",     clip.frozenCycles);
    c->setProperty ("frozenNoteCount",  clip.frozenNoteCount);
    c->setProperty ("fillPatternId",    clip.fillPatternId);
    c->setProperty ("fillQuantize",     quantizeName (clip.fillQuantize));
    c->setProperty ("fillCc",           clip.fillCc);
    if (clip.variationSourceClipId.isNotEmpty())
        c->setProperty ("variationSourceClipId", clip.variationSourceClipId);
    c->setProperty ("fillChannel",      clip.fillChannel);
    return juce::var (c);
}

bool clipFromVar (const juce::var& stored, Clip& out)
{
    out = Clip();
    out.clipId = stored.getProperty ("clipId", {}).toString();
    if (out.clipId.isEmpty())
        return false;

    out.name             = stored.getProperty ("name", {}).toString();
    out.patternId        = stored.getProperty ("patternId", {}).toString();
    out.launchQuantize   = quantizeFromName (stored.getProperty ("launchQuantize", {}).toString());
    out.loop             = (bool) stored.getProperty ("loop", true);
    out.followClipId     = stored.getProperty ("followClipId", {}).toString();
    out.followAfterLoops = intOf (stored, "followAfterLoops", 0, 0, 64);
    out.followAction     = stored.getProperty ("followAction", {}).toString();
    if (out.followAction.isEmpty())
        out.followAction = out.followClipId.isNotEmpty() ? "clip"
                           : out.followAfterLoops > 0 ? "stop" : "none";
    if (! juce::StringArray { "none", "clip", "next", "random", "stop" }
           .contains (out.followAction))
        out.followAction = "none";
    out.looperLayer      = (bool) stored.getProperty ("looperLayer", false);
    out.overdubPasses    = intOf (stored, "overdubPasses", 0, 0, 9999);
    out.gestureClip      = (bool) stored.getProperty ("gestureClip", false);
    out.gesturePasses    = intOf (stored, "gesturePasses", 0, 0, 9999);
    out.frozenMidi       = (bool) stored.getProperty ("frozenMidi", false);
    out.frozenFromClipId = stored.getProperty ("frozenFromClipId", {}).toString();
    out.frozenCycles     = intOf (stored, "frozenCycles", 1, 1, 8);
    out.frozenNoteCount  = intOf (stored, "frozenNoteCount", 0, 0, 1000000);
    out.fillPatternId    = stored.getProperty ("fillPatternId", {}).toString();
    out.fillQuantize     = quantizeFromName (stored.getProperty ("fillQuantize", "beat").toString());
    out.fillCc           = intOf (stored, "fillCc", -1, -1, 127);
    out.variationSourceClipId = stored["variationSourceClipId"].toString();
    out.fillChannel      = intOf (stored, "fillChannel", 0, 0, 16);
    return true;
}

juce::var oscCuesToVar (const juce::Array<ShowOscCue>& cues)
{
    juce::Array<juce::var> rows;
    for (const auto& cue : cues)
    {
        auto* row = new juce::DynamicObject();
        row->setProperty ("destination", cue.destination);
        row->setProperty ("address", cue.address);
        row->setProperty ("types", cue.types);
        row->setProperty ("args", cue.arguments);
        rows.add (juce::var (row));
    }
    return rows;
}

bool readOscCues (const juce::var& data, juce::Array<ShowOscCue>& result)
{
    const auto* rows = data.getArray();
    if (! rows || rows->size() > 128) return false;
    juce::Array<ShowOscCue> parsed;
    for (const auto& row : *rows)
    {
        ShowOscCue cue;
        cue.destination = row["destination"].toString().trim();
        cue.address = row["address"].toString().trim();
        cue.types = row["types"].toString();
        const auto* args = row["args"].getArray();
        if (cue.destination.isEmpty() || cue.destination.length() > 80 || cue.address.length() > 256
            || cue.address.containsAnyOf (" \t\n\r") || ! args || args->size() > 32) return false;
        cue.arguments = *args;
        juce::String error;
        cue.packet = osc::encodeMessage (cue.address, cue.arguments, cue.types, error);
        if (error.isNotEmpty() || cue.packet.isEmpty() || cue.packet.getSize() > 65507) return false;
        parsed.add (std::move (cue));
    }
    result.swapWith (parsed);
    return true;
}

juce::var midiCuesToVar (const juce::Array<ShowMidiCue>& cues)
{
    juce::Array<juce::var> rows;
    for (const auto& cue : cues)
    {
        auto* row = new juce::DynamicObject();
        row->setProperty ("portId", cue.portId);
        row->setProperty ("portName", cue.portName);
        row->setProperty ("kind", cue.program ? "program" : "cc");
        row->setProperty ("channel", cue.channel);
        row->setProperty ("number", cue.number);
        row->setProperty ("value", cue.value);
        rows.add (juce::var (row));
    }
    return rows;
}

bool readMidiCues (const juce::var& data, juce::Array<ShowMidiCue>& result)
{
    const auto* rows = data.getArray();
    if (! rows || rows->size() > 128) return false;
    juce::Array<ShowMidiCue> parsed;
    for (const auto& row : *rows)
    {
        const auto kind = row["kind"].toString();
        ShowMidiCue cue;
        cue.portId = row["portId"].toString();
        cue.portName = row["portName"].toString();
        cue.program = kind == "program";
        const auto integer = [&row] (const char* field, int low, int high, int& into)
        {
            const auto v = row.getProperty (field, {});
            if (! v.isInt() && ! v.isInt64() && ! v.isDouble()) return false;
            const double n = v;
            if (! std::isfinite (n) || n < low || n > high || n != std::floor (n)) return false;
            into = (int) n;
            return true;
        };
        if ((! cue.program && kind != "cc") || cue.portId.isEmpty() || cue.portId.length() > 1024
            || cue.portName.length() > 1024 || ! integer ("channel", 1, 16, cue.channel)
            || ! integer ("number", 0, 127, cue.number)
            || (! cue.program && ! integer ("value", 0, 127, cue.value))) return false;
        parsed.add (std::move (cue));
    }
    result.swapWith (parsed);
    return true;
}

juce::var sceneToVar (const Scene& scene)
{
    juce::Array<juce::var> clipVars;
    for (const auto& clipId : scene.clipIds)
        clipVars.add (clipId);

    juce::Array<juce::var> slotVars;
    for (const auto& slot : scene.slots)
    {
        auto* s = new juce::DynamicObject();
        s->setProperty ("partId",      slot.partId);
        s->setProperty ("enabled",     slot.enabled);
        s->setProperty ("mute",        slot.mute);
        s->setProperty ("volume",      slot.volume);
        s->setProperty ("applyVolume", slot.applyVolume);
        s->setProperty ("pan",         slot.pan);
        s->setProperty ("applyPan",    slot.applyPan);
        slotVars.add (juce::var (s));
    }

    juce::Array<juce::var> macroVars;
    for (const auto& macro : scene.macros)
    {
        auto* m = new juce::DynamicObject();
        m->setProperty ("macroId", macro.macroId);
        m->setProperty ("value",   macro.value);
        macroVars.add (juce::var (m));
    }

    juce::Array<juce::var> parameterVars;
    for (const auto& parameter : scene.parameters)
    {
        auto* p = new juce::DynamicObject();
        p->setProperty ("targetId",    parameter.targetId);
        p->setProperty ("targetCeId",  parameter.targetCeId);
        p->setProperty ("parameterId", parameter.parameterId);
        p->setProperty ("value",       parameter.value);
        parameterVars.add (juce::var (p));
    }

    auto* s = new juce::DynamicObject();
    s->setProperty ("sceneId",        scene.sceneId);
    s->setProperty ("name",           scene.name);
    s->setProperty ("clipIds",        clipVars);
    s->setProperty ("commandSteps", scene.commandSteps);
    s->setProperty ("midiCues", midiCuesToVar (scene.midiCues));
    s->setProperty ("oscCues", oscCuesToVar (scene.oscCues));
    s->setProperty ("slots",          slotVars);
    s->setProperty ("macros",         macroVars);
    s->setProperty ("parameters",     parameterVars);
    s->setProperty ("focusPartId",    scene.focusPartId);
    s->setProperty ("pageId",         scene.pageId);
    s->setProperty ("launchQuantize", quantizeName (scene.launchQuantize));
    s->setProperty ("stopOtherClips", scene.stopOtherClips);
    s->setProperty ("tempo",          scene.tempo);
    s->setProperty ("morphBeats",     scene.morphBeats);
    s->setProperty ("variationGroupId",       scene.variationGroupId);
    s->setProperty ("variationLabel",         scene.variationLabel);
    s->setProperty ("variationSourceSceneId", scene.variationSourceSceneId);
    s->setProperty ("variationAmount",        scene.variationAmount);
    return juce::var (s);
}

bool sceneFromVar (const juce::var& stored, Scene& out)
{
    out = Scene();
    out.sceneId = stored.getProperty ("sceneId", {}).toString();
    if (out.sceneId.isEmpty())
        return false;

    if (stored.hasProperty ("oscCues") && ! readOscCues (stored["oscCues"], out.oscCues)) return false;
    out.commandSteps = stored.getProperty ("commandSteps", {});
    if (stored.hasProperty ("midiCues") && ! readMidiCues (stored["midiCues"], out.midiCues)) return false;
    out.name           = stored.getProperty ("name", {}).toString();
    out.focusPartId    = stored.getProperty ("focusPartId", {}).toString();
    out.pageId         = stored.getProperty ("pageId", {}).toString();
    out.launchQuantize = quantizeFromName (stored.getProperty ("launchQuantize", {}).toString());
    out.stopOtherClips = (bool) stored.getProperty ("stopOtherClips", true);
    out.tempo          = juce::jlimit (0.0, 300.0, (double) stored.getProperty ("tempo", 0.0));
    out.morphBeats     = juce::jlimit (0.0, 32.0, (double) stored.getProperty ("morphBeats", 0.0));
    out.variationGroupId       = stored.getProperty ("variationGroupId", {}).toString();
    out.variationSourceSceneId = stored.getProperty ("variationSourceSceneId", {}).toString();
    out.variationAmount        = floatOf (stored, "variationAmount", 0.0f, 0.0f, 1.0f);
    // Only the four labels exist; anything else read back is a plain scene rather than a member
    // of a family nobody can find the rest of.
    out.variationLabel = stored.getProperty ("variationLabel", {}).toString().toUpperCase();
    if (! juce::StringArray { "A", "B", "C", "D" }.contains (out.variationLabel))
        out.variationLabel.clear();

    if (const auto* clips = stored.getProperty ("clipIds", {}).getArray())
        for (const auto& clipId : *clips)
            out.clipIds.addIfNotAlreadyThere (clipId.toString());

    if (const auto* slots = stored.getProperty ("slots", {}).getArray())
        for (const auto& s : *slots)
        {
            SceneSlot slot;
            slot.partId      = s.getProperty ("partId", {}).toString();
            if (slot.partId.isEmpty())
                continue;
            slot.enabled     = (bool) s.getProperty ("enabled", true);
            slot.mute        = (bool) s.getProperty ("mute", false);
            slot.volume      = floatOf (s, "volume", 1.0f, 0.0f, 2.0f);
            slot.applyVolume = (bool) s.getProperty ("applyVolume", false);
            slot.pan         = floatOf (s, "pan", 0.0f, -1.0f, 1.0f);
            slot.applyPan    = (bool) s.getProperty ("applyPan", false);
            out.slots.add (std::move (slot));
        }

    if (const auto* macros = stored.getProperty ("macros", {}).getArray())
        for (const auto& m : *macros)
        {
            SceneMacroValue macro;
            macro.macroId = m.getProperty ("macroId", {}).toString();
            if (macro.macroId.isEmpty())
                continue;
            macro.value = floatOf (m, "value", 0.0f, 0.0f, 1.0f);
            out.macros.add (std::move (macro));
        }

    if (const auto* parameters = stored.getProperty ("parameters", {}).getArray())
        for (const auto& p : *parameters)
        {
            SceneParameterValue parameter;
            parameter.targetId    = p.getProperty ("targetId", {}).toString();
            parameter.targetCeId  = p.getProperty ("targetCeId", {}).toString();
            parameter.parameterId = p.getProperty ("parameterId", {}).toString();
            if (parameter.targetId.isEmpty() || parameter.parameterId.isEmpty())
                continue;
            parameter.value = floatOf (p, "value", 0.0f, 0.0f, 1.0f);
            out.parameters.add (std::move (parameter));
        }

    return true;
}

juce::var backingStemsToVar (const juce::Array<BackingStem>& stems)
{
    juce::Array<juce::var> values;
    for (const auto& stem : stems)
    {
        auto* value = new juce::DynamicObject();
        value->setProperty ("asset", stem.asset);
        if (stem.isMidi())
        {
            value->setProperty ("trackNames", juce::var (stem.trackNames));
            value->setProperty ("trackParts", juce::var (stem.trackParts));
        }
        value->setProperty ("name", stem.name);
        value->setProperty ("start", stem.startSeconds);
        value->setProperty ("end", stem.endSeconds);
        value->setProperty ("loop", stem.loop);
        values.add (juce::var (value));
    }
    return values;
}

bool readBackingStems (const juce::var& value, juce::Array<BackingStem>& out)
{
    const auto* rows = value.getArray();
    if (! rows || rows->size() > 64) return false;
    juce::Array<BackingStem> stems;
    bool hasMidi = false;
    for (const auto& row : *rows)
    {
        BackingStem stem;
        stem.asset = row["asset"].toString();
        stem.name = row["name"].toString();
        const auto id = stem.asset.upToFirstOccurrenceOf (".", false, false);
        const auto ext = stem.asset.fromFirstOccurrenceOf (".", false, false);
        if (id.length() != 32 || ! id.containsOnly ("0123456789abcdef") || ext.isEmpty()
            || ext.length() > 8 || ! ext.containsOnly ("abcdefghijklmnopqrstuvwxyz0123456789"))
            return false;
        if (stem.isMidi())
        {
            const auto* names = row["trackNames"].getArray();
            const auto* parts = row["trackParts"].getArray();
            if (hasMidi || ! names || ! parts || names->isEmpty() || names->size() != parts->size()) return false;
            for (int i = 0; i < names->size(); ++i)
            {
                stem.trackNames.add ((*names)[i].toString());
                stem.trackParts.add ((*parts)[i].toString());
            }
            hasMidi = true;
        }
        stem.startSeconds = row.getProperty ("start", 0);
        stem.endSeconds = row.getProperty ("end", 0);
        stem.loop = (bool) row.getProperty ("loop", false);
        if (! std::isfinite (stem.startSeconds) || ! std::isfinite (stem.endSeconds)
            || stem.startSeconds < 0 || (stem.endSeconds != 0 && stem.endSeconds <= stem.startSeconds))
            return false;
        stems.add (std::move (stem));
    }
    out.swapWith (stems);
    return true;
}

juce::var setlistToVar (const Setlist& setlist)
{
    juce::Array<juce::var> itemVars;
    for (const auto& item : setlist.items)
    {
        auto* i = new juce::DynamicObject();
        i->setProperty ("itemId",  item.itemId);
        i->setProperty ("name",    item.name);
        i->setProperty ("sceneId", item.sceneId);
        i->setProperty ("rackRecordId", item.rackRecordId);
        i->setProperty ("pageId",       item.pageId);
        i->setProperty ("notes",   item.notes);
        i->setProperty ("tempo",   item.tempo);
        i->setProperty ("commandSteps", item.commandSteps);
        i->setProperty ("midiCues", midiCuesToVar (item.midiCues));
        i->setProperty ("oscCues", oscCuesToVar (item.oscCues));
        i->setProperty ("transpose", item.transpose);
        i->setProperty ("plannedSeconds", item.plannedSeconds);
        i->setProperty ("backing", backingStemsToVar (item.backing));
        i->setProperty ("sections", arrangementToVar (item.sections));
        itemVars.add (juce::var (i));
    }

    auto* s = new juce::DynamicObject();
    s->setProperty ("items",        itemVars);
    s->setProperty ("currentIndex", setlist.currentIndex);
    s->setProperty ("transpose",setlist.transpose);
    s->setProperty ("preloadAhead", setlist.preloadAhead);
    return juce::var (s);
}

bool setlistFromVar (const juce::var& stored, Setlist& out)
{
    out = Setlist();
    if (! stored.isObject())
        return true;   // absent = an older document, loads clean

    juce::StringArray seenIds;
    if (const auto* items = stored.getProperty ("items", {}).getArray())
        for (const auto& i : *items)
        {
            SetlistItem item;
            item.itemId = i.getProperty ("itemId", {}).toString();
            if (item.itemId.isEmpty() || seenIds.contains (item.itemId))
                return false;
            seenIds.add (item.itemId);

            item.name    = i.getProperty ("name", {}).toString();
            item.sceneId = i.getProperty ("sceneId", {}).toString();
            item.rackRecordId = i.getProperty ("rackRecordId", {}).toString();
            item.pageId       = i.getProperty ("pageId", {}).toString();
            item.notes   = i.getProperty ("notes", {}).toString();
            item.tempo   = juce::jlimit (0.0, 300.0, (double) i.getProperty ("tempo", 0.0));
            if (i.hasProperty ("oscCues") && ! readOscCues (i["oscCues"], item.oscCues)) return false;
            item.commandSteps = i.getProperty ("commandSteps", {});
            if (i.hasProperty ("midiCues") && ! readMidiCues (i["midiCues"], item.midiCues)) return false;
            item.transpose = juce::jlimit(-24,24,(int)i.getProperty("transpose",0));
            item.plannedSeconds = juce::jlimit (0, 3600, (int) i.getProperty ("plannedSeconds", 0));
            if (i.hasProperty ("backing") && ! readBackingStems (i["backing"], item.backing)) return false;
            if (! arrangementFromVar (i.getProperty ("sections", {}), item.sections))
                return false;
            out.items.add (std::move (item));
        }

    out.currentIndex = juce::jlimit (-1, out.items.size() - 1,
                                     (int) stored.getProperty ("currentIndex", -1));
    out.transpose = juce::jlimit(-24,24,(int)stored.getProperty("transpose",0));
    out.preloadAhead = juce::jlimit (0, 2, (int) stored.getProperty ("preloadAhead", 1));
    return true;
}

juce::var arrangementToVar (const Arrangement& arrangement)
{
    juce::Array<juce::var> itemVars;
    for (const auto& item : arrangement.items)
    {
        auto* i = new juce::DynamicObject();
        i->setProperty ("itemId",  item.itemId);
        i->setProperty ("name",    item.name);
        i->setProperty ("sceneId", item.sceneId);
        i->setProperty ("bars",    item.bars);
        i->setProperty ("commandSteps", item.commandSteps);
        i->setProperty ("chart",   item.chart);
        i->setProperty("useEnergy",item.useEnergy);i->setProperty("startEnergy",item.startEnergy);i->setProperty("endEnergy",item.endEnergy);i->setProperty("riseBars",item.riseBars);
        i->setProperty ("rehearsalNote",item.rehearsalNote);
        itemVars.add (juce::var (i));
    }

    auto* a = new juce::DynamicObject();
    a->setProperty ("items", itemVars);
    a->setProperty ("loop",  arrangement.loop);
    return juce::var (a);
}

bool arrangementFromVar (const juce::var& stored, Arrangement& out)
{
    out = Arrangement();
    if (! stored.isObject())
        return true;   // absent = an older document

    juce::StringArray seenIds;
    if (const auto* items = stored.getProperty ("items", {}).getArray())
        for (const auto& i : *items)
        {
            ArrangementItem item;
            item.itemId = i.getProperty ("itemId", {}).toString();
            if (item.itemId.isEmpty() || seenIds.contains (item.itemId))
                return false;
            seenIds.add (item.itemId);

            item.name    = i.getProperty ("name", {}).toString();
            item.sceneId = i.getProperty ("sceneId", {}).toString();
            item.bars    = intOf (i, "bars", 4, 1, 128);
            item.commandSteps = i.getProperty ("commandSteps", {});
            item.chart   = i.getProperty ("chart", {}).toString();
            item.useEnergy=(bool)i.getProperty("useEnergy",false);item.startEnergy=intOf(i,"startEnergy",0,-100,100);item.endEnergy=intOf(i,"endEnergy",0,-100,100);item.riseBars=intOf(i,"riseBars",0,0,8);
            item.rehearsalNote=i.getProperty("rehearsalNote",{}).toString();
            out.items.add (std::move (item));
        }

    out.loop = (bool) stored.getProperty ("loop", false);
    return true;
}

juce::var arpToVar (const ArpSettings& arp)
{
    juce::Array<juce::var> velocities;
    for (const auto velocity : arp.velocityPattern)
        velocities.add (velocity);

    juce::Array<juce::var> degrees;
    for (const auto degree : arp.degreePattern)
        degrees.add (degree);

    auto* a = new juce::DynamicObject();
    a->setProperty ("enabled",           arp.enabled);
    a->setProperty ("mode",              ArpSettings::modeName (arp.mode));
    a->setProperty ("stepsPerBeat",      arp.stepsPerBeat);
    a->setProperty ("gate",              arp.gate);
    a->setProperty ("swing",             arp.swing);
    a->setProperty ("repeat", arp.repeat);
    a->setProperty ("transpose", arp.transpose);
    a->setProperty ("inversion", arp.inversion);
    a->setProperty ("randomPercent", arp.randomPercent);
    a->setProperty ("octaves",           arp.octaves);
    a->setProperty ("latch",             arp.latch);
    a->setProperty ("constrainToScale",  arp.constrainToScale);
    {
        const auto list = [] (const juce::Array<int>& values)
        {
            juce::Array<juce::var> out;
            for (const auto value : values)
                out.add (value);
            return juce::var (out);
        };
        a->setProperty ("ratchetPattern", list (arp.ratchetPattern));
        a->setProperty ("tiePattern",     list (arp.tiePattern));
        a->setProperty ("octavePattern",  list (arp.octavePattern));
        a->setProperty ("chancePattern",  list (arp.chancePattern));
        a->setProperty ("notePattern",list(arp.notePattern));
        a->setProperty ("kindPattern",list(arp.kindPattern));
        a->setProperty ("rootNote",arp.rootNote);
        a->setProperty ("accent",arp.accent);
        a->setProperty ("resetBars",arp.resetBars);
        a->setProperty ("noteFollow",arp.noteFollow);
        a->setProperty ("octaveOrder",arp.octaveOrder);
        a->setProperty ("feel",           arp.feel);
    }
    a->setProperty ("velocityPattern",   velocities);
    a->setProperty ("degreePattern",     degrees);
    a->setProperty ("patternSemitones",  arp.patternSemitones);
    return juce::var (a);
}

void arpFromVar (const juce::var& stored, ArpSettings& out)
{
    out = ArpSettings();
    if (! stored.isObject())
        return;

    out.enabled          = (bool) stored.getProperty ("enabled", false);
    out.mode             = ArpSettings::modeFromName (stored.getProperty ("mode", {}).toString());
    out.stepsPerBeat     = intOf (stored, "stepsPerBeat", 4, 1, 16);
    out.gate             = floatOf (stored, "gate", 0.5f, 0.05f, 1.0f);
    out.swing            = floatOf (stored, "swing", 0.0f, 0.0f, 0.75f);
    out.repeat = intOf (stored, "repeat", 1, 1, 4);
    out.transpose = intOf (stored, "transpose", 0, -12, 12);
    out.inversion = intOf (stored, "inversion", 0, 0, 15);
    out.randomPercent = intOf (stored, "randomPercent", 0, 0, 100);
    out.octaves          = intOf (stored, "octaves", 1, 1, 4);
    out.latch            = (bool) stored.getProperty ("latch", false);
    out.constrainToScale = (bool) stored.getProperty ("constrainToScale", false);
    {
        const auto read = [&stored] (const char* key, int low, int high, juce::Array<int>& into)
        {
            into.clear();
            if (const auto* values = stored.getProperty (key, {}).getArray())
                for (const auto& value : *values)
                    if (into.size() < 32)
                        into.add (juce::jlimit (low, high, (int) value));
        };
        read ("ratchetPattern", 1, 4, out.ratchetPattern);
        read ("tiePattern", 0, 1, out.tiePattern);
        read ("octavePattern", -10, 10, out.octavePattern);
        read ("notePattern",-1,127,out.notePattern);
        read ("kindPattern",0,3,out.kindPattern);
        out.rootNote=intOf(stored,"rootNote",60,0,127);
        out.accent=intOf(stored,"accent",20,0,127);
        const auto bars=(int)stored.getProperty("resetBars",0);
        out.resetBars=bars==1 || bars==2 || bars==4 ? bars : 0;
        const auto follow=stored["noteFollow"].toString();
        out.noteFollow=follow=="off" || follow=="chord" ? follow : juce::String("key");
        const auto order=stored["octaveOrder"].toString();
        out.octaveOrder=juce::StringArray{"down","up-down","interleaved"}.contains(order) ? order : juce::String("up");
        read ("chancePattern", 0, 100, out.chancePattern);
        const auto feel = stored.getProperty ("feel", "straight").toString();
        out.feel = feel == "triplet" || feel == "dotted" ? feel : "straight";
    }

    if (const auto* velocities = stored.getProperty ("velocityPattern", {}).getArray())
        for (const auto& velocity : *velocities)
            out.velocityPattern.add (juce::jlimit (0, 127, (int) velocity));

    if (const auto* degrees = stored.getProperty ("degreePattern", {}).getArray())
        for (const auto& degree : *degrees)
            out.degreePattern.add (juce::jlimit (-1, 63, (int) degree));
    out.patternSemitones = (bool) stored.getProperty ("patternSemitones", false);
}

juce::var midiFxToVar (const MidiFxSettings& fx)
{
    auto* f = new juce::DynamicObject();
    if (!fx.drumNotes.isEmpty())
    {
        juce::Array<juce::var> notes;
        for (const auto n:fx.drumNotes) notes.add(n);
        f->setProperty("drumNotes",notes);
    }
    f->setProperty ("transpose",        fx.transpose);
    f->setProperty ("transposeMode",    fx.transposeMode);
    {
        juce::Array<juce::var> chords;
        for (const auto& chord : fx.chordSet)
        {
            juce::Array<juce::var> notes;
            for (const auto note : chord.notes)
                notes.add (note);
            auto* c = new juce::DynamicObject();
            c->setProperty ("name", chord.name);
            c->setProperty ("notes", notes);
            c->setProperty ("root", chord.root);
            c->setProperty ("quality", chord.quality);
            c->setProperty ("inversion", chord.inversion);
            c->setProperty ("voicing", chord.voicing);
            c->setProperty ("bass", chord.bass);
            chords.add (juce::var (c));
        }
        f->setProperty ("chordSet", chords);

        juce::Array<juce::var> keys;
        for (const auto& mapping : fx.keyMap)
        {
            auto* k = new juce::DynamicObject();
            k->setProperty ("key", mapping.key);
            k->setProperty ("chord", mapping.chord);
            keys.add (juce::var (k));
        }
        f->setProperty ("keyMap", keys);

        juce::Array<juce::var> pads, steps;
        for (const auto pad : fx.padMap)
            pads.add (pad);
        for (const auto step : fx.progression)
            steps.add (step);
        f->setProperty ("padMap", pads);
        f->setProperty ("progression", steps);
    }
    f->setProperty ("chordPads",          fx.chordPads);
    f->setProperty ("chordProgression",   fx.chordProgression);
    f->setProperty ("progressionAdvance", fx.progressionAdvance);
    f->setProperty ("progressionLow",     fx.progressionLow);
    f->setProperty ("progressionHigh",    fx.progressionHigh);
    f->setProperty ("constrainToScale", fx.constrainToScale);
    f->setProperty ("scaleFold",        fx.scaleFold);
    f->setProperty ("followSongKey",    fx.followSongKey);
    f->setProperty ("scaleRoot",        fx.scaleRoot);
    f->setProperty ("scaleType",        fx.scaleType);
    f->setProperty ("chord",            MidiFxSettings::chordTypeName (fx.chord));
    f->setProperty ("chordInversion",   fx.chordInversion);
    f->setProperty ("chordVoicing",     MidiFxSettings::chordVoicingName (fx.chordVoicing));
    f->setProperty ("chordVoiceLeading", fx.chordVoiceLeading);
    f->setProperty ("chordFollow",      fx.chordFollow);
    f->setProperty ("chordFollowLow",   fx.chordFollowLow);
    f->setProperty ("chordFollowHigh",  fx.chordFollowHigh);
    f->setProperty ("chordBass",        fx.chordBass);
    f->setProperty ("chordTopAccent",   fx.chordTopAccent);
    f->setProperty ("chordKeyMap",      fx.chordKeyMap);
    f->setProperty ("velocityFixed",    fx.velocityFixed);
    f->setProperty ("velocityScale",    fx.velocityScale);
    f->setProperty ("responseProfileName", fx.responseProfileName);
    f->setProperty ("velocityCurve", MidiFxSettings::responseCurveName (fx.velocityCurve));
    f->setProperty ("velocityInputMin",  fx.velocityInputMin);
    f->setProperty ("velocityInputMax",  fx.velocityInputMax);
    f->setProperty ("velocityOutputMin", fx.velocityOutputMin);
    f->setProperty ("velocityOutputMax", fx.velocityOutputMax);
    {
        juce::Array<juce::var> points;
        for (const auto value : fx.velocityCurveValues)
            points.add (value);
        f->setProperty ("velocityCurveValues", points);
    }
    f->setProperty ("expressionEnabled", fx.expressionEnabled);
    f->setProperty ("expressionSource",  fx.expressionSource);
    f->setProperty ("expressionCc",      fx.expressionCc);
    f->setProperty ("expressionCurve", MidiFxSettings::responseCurveName (fx.expressionCurve));
    f->setProperty ("expressionInputMin",  fx.expressionInputMin);
    f->setProperty ("expressionInputMax",  fx.expressionInputMax);
    f->setProperty ("expressionOutputMin", fx.expressionOutputMin);
    f->setProperty ("expressionOutputMax", fx.expressionOutputMax);
    {
        juce::Array<juce::var> points;
        for (const auto value : fx.expressionCurveValues)
            points.add (value);
        f->setProperty ("expressionCurveValues", points);
    }
    return juce::var (f);
}

void midiFxFromVar (const juce::var& stored, MidiFxSettings& out)
{
    out = MidiFxSettings();
    if (! stored.isObject())
        return;

    if(const auto* notes=stored["drumNotes"].getArray())
        for(int i=0;i<juce::jmin(128,notes->size());++i)
            out.drumNotes.add(juce::jlimit(0,127,(int)(*notes)[i]));
    out.transpose        = intOf (stored, "transpose", 0, -48, 48);
    out.transposeMode    = stored.getProperty ("transposeMode", "chromatic").toString();
    if (out.transposeMode != "diatonic")
        out.transposeMode = "chromatic";
    out.constrainToScale = (bool) stored.getProperty ("constrainToScale", false);
    out.scaleFold        = stored.getProperty ("scaleFold", "snap").toString() == "drop" ? "drop" : "snap";
    out.followSongKey    = (bool) stored.getProperty ("followSongKey", false);
    out.scaleRoot        = intOf (stored, "scaleRoot", 0, 0, 11);
    out.scaleType        = stored.getProperty ("scaleType", "major").toString();
    out.chord            = MidiFxSettings::chordTypeFromName (stored.getProperty ("chord", {}).toString());
    out.chordInversion   = intOf (stored, "chordInversion", 0, 0, 3);
    out.chordVoicing     = MidiFxSettings::chordVoicingFromName (
                              stored.getProperty ("chordVoicing", "close").toString());
    out.chordVoiceLeading = (bool) stored.getProperty ("chordVoiceLeading", false);
    out.chordFollowLow   = intOf (stored, "chordFollowLow", 0, 0, 127);
    out.chordFollowHigh  = intOf (stored, "chordFollowHigh", 127, 0, 127);
    if (out.chordFollowLow > out.chordFollowHigh)
        std::swap (out.chordFollowLow, out.chordFollowHigh);
    out.chordBass        = (bool) stored.getProperty ("chordBass", false);
    out.chordTopAccent   = intOf (stored, "chordTopAccent", 0, 0, 40);
    if (stored.hasProperty ("chordFollow"))
    {
        out.chordFollow  = (bool) stored.getProperty ("chordFollow", true);
        out.chordKeyMap  = (bool) stored.getProperty ("chordKeyMap", false);
    }
    else
    {
        // Saved before the layers: the one field said everything.
        out.chordFollow = true;
        out.chordKeyMap = false;
        out.applyLegacyChord (out.chord);
    }
    if (out.chord == MidiFxSettings::ChordType::keyChords)
        out.chord = MidiFxSettings::ChordType::triad;
    out.velocityFixed    = intOf (stored, "velocityFixed", 0, 0, 127);
    out.velocityScale    = floatOf (stored, "velocityScale", 1.0f, 0.1f, 2.0f);
    out.responseProfileName = stored.getProperty ("responseProfileName", {}).toString()
                                      .trim().substring (0, 80);
    out.velocityCurve    = MidiFxSettings::responseCurveFromName (
                               stored.getProperty ("velocityCurve", "linear").toString());
    out.velocityInputMin  = intOf (stored, "velocityInputMin", 1, 1, 127);
    out.velocityInputMax  = intOf (stored, "velocityInputMax", 127, 1, 127);
    out.velocityOutputMin = intOf (stored, "velocityOutputMin", 1, 1, 127);
    out.velocityOutputMax = intOf (stored, "velocityOutputMax", 127, 1, 127);
    if (out.velocityInputMin > out.velocityInputMax)
        std::swap (out.velocityInputMin, out.velocityInputMax);
    if (out.velocityOutputMin > out.velocityOutputMax)
        std::swap (out.velocityOutputMin, out.velocityOutputMax);
    if (const auto* points = stored.getProperty ("velocityCurveValues", {}).getArray())
        for (const auto& value : *points)
        {
            if (out.velocityCurveValues.size() >= MidiFxSettings::responseCurvePoints)
                break;
            out.velocityCurveValues.add (juce::jlimit (0, 127, (int) value));
        }

    out.expressionEnabled = (bool) stored.getProperty ("expressionEnabled", false);
    {
        const auto source = stored.getProperty ("expressionSource", "cc").toString();
        const juce::StringArray sources { "cc", "channel pressure", "poly aftertouch" };
        out.expressionSource = sources.contains (source) ? source : juce::String ("cc");
    }
    out.expressionCc = intOf (stored, "expressionCc", 11, 0, 127);
    out.expressionCurve = MidiFxSettings::responseCurveFromName (
                              stored.getProperty ("expressionCurve", "linear").toString());
    out.expressionInputMin  = intOf (stored, "expressionInputMin", 0, 0, 127);
    out.expressionInputMax  = intOf (stored, "expressionInputMax", 127, 0, 127);
    out.expressionOutputMin = intOf (stored, "expressionOutputMin", 0, 0, 127);
    out.expressionOutputMax = intOf (stored, "expressionOutputMax", 127, 0, 127);
    if (out.expressionInputMin > out.expressionInputMax)
        std::swap (out.expressionInputMin, out.expressionInputMax);
    if (out.expressionOutputMin > out.expressionOutputMax)
        std::swap (out.expressionOutputMin, out.expressionOutputMax);
    if (const auto* points = stored.getProperty ("expressionCurveValues", {}).getArray())
        for (const auto& value : *points)
        {
            if (out.expressionCurveValues.size() >= MidiFxSettings::responseCurvePoints)
                break;
            out.expressionCurveValues.add (juce::jlimit (0, 127, (int) value));
        }

    out.chordSet.clear();
    out.keyMap.clear();
    if (const auto* chords = stored.getProperty ("chordSet", {}).getArray())
        for (const auto& entry : *chords)
        {
            if (out.chordSet.size() >= MidiFxSettings::maxSetChords)
                break;
            MidiFxSettings::SetChord chord;
            chord.name = entry.getProperty ("name", {}).toString().substring (0, 40);
            if (const auto* notes = entry.getProperty ("notes", {}).getArray())
                for (const auto& note : *notes)
                    if (chord.notes.size() < 6)
                        chord.notes.add (juce::jlimit (0, 127, (int) note));
            chord.notes.sort();
            chord.root = intOf (entry, "root", -1, -1, 127);
            chord.quality = entry.getProperty ("quality", {}).toString();
            chord.inversion = intOf (entry, "inversion", 0, 0, 3);
            chord.voicing = entry.getProperty ("voicing", "close").toString();
            chord.bass = (bool) entry.getProperty ("bass", false);
            // An empty chord still holds its place: the key map counts by index.
            out.chordSet.add (std::move (chord));
        }
    if (const auto* keys = stored.getProperty ("keyMap", {}).getArray())
        for (const auto& entry : *keys)
            out.mapKey (intOf (entry, "key", -1, -1, 127), intOf (entry, "chord", -1, -1, 1000));

    // Pads keep their positions (an empty pad is -1, a pad past the set too); steps that
    // point past the set are dropped, since a progression has no gaps.
    out.padMap.clear();
    out.progression.clear();
    if (const auto* pads = stored.getProperty ("padMap", {}).getArray())
        for (const auto& pad : *pads)
            if (out.padMap.size() < MidiFxSettings::maxPads)
                out.padMap.add (juce::isPositiveAndBelow ((int) pad, out.chordSet.size()) ? (int) pad : -1);
    if (const auto* steps = stored.getProperty ("progression", {}).getArray())
        for (const auto& step : *steps)
            if (out.progression.size() < MidiFxSettings::maxProgression
                && juce::isPositiveAndBelow ((int) step, out.chordSet.size()))
                out.progression.add ((int) step);
    out.chordPads = (bool) stored.getProperty ("chordPads", false);
    out.chordProgression = (bool) stored.getProperty ("chordProgression", false);
    out.progressionAdvance = stored.getProperty ("progressionAdvance", "key").toString() == "pedal"
                               ? "pedal" : "key";
    out.progressionLow  = intOf (stored, "progressionLow", 0, 0, 127);
    out.progressionHigh = intOf (stored, "progressionHigh", 59, 0, 127);
    if (out.progressionLow > out.progressionHigh)
        std::swap (out.progressionLow, out.progressionHigh);

    // Saved before the set: each learned key chord (offsets from its key) becomes a set
    // chord of the notes it played, and the key points at it.
    if (const auto* chords = stored.getProperty ("keyChords", {}).getArray())
        for (const auto& entry : *chords)
        {
            const auto key = juce::jlimit (0, 127, (int) entry.getProperty ("key", 60));
            juce::Array<int> notes;
            if (const auto* offsets = entry.getProperty ("offsets", {}).getArray())
                for (const auto& offset : *offsets)
                    notes.add (juce::jlimit (0, 127, key + juce::jlimit (-60, 60, (int) offset)));
            if (notes.isEmpty())
                continue;
            const auto index = out.findOrAddSetChord (notes);
            if (index >= 0)
                out.mapKey (key, index);
        }
}

juce::StringArray MidiSlot::types()
{
    // Order is the order the UI offers them: the two that reorder or repeat what you play,
    // then the shapers, then the performance processors in the order somebody reaches for them.
    return { "arp", "sequencer", "key", "chord", "velocity", "fx", "drumMap",
             "echo", "strum", "humanize", "chance", "length", "latch", "mpe",
             "articulation" };
}

bool MidiSlot::isNoteModule (const juce::String& type)
{
    // The ones whose settings live in `mod` rather than `fx` or `arp`.
    return juce::StringArray { "echo", "strum", "humanize", "chance", "length", "latch", "mpe",
                               "articulation" }.contains (type);
}

juce::Array<MidiSlot> withSongKey (juce::Array<MidiSlot> chain, const juce::String& scaleType, int root)
{
    for (auto& slot : chain)
        if (slot.fx.followSongKey)
        {
            slot.fx.scaleType = scaleType;
            slot.fx.scaleRoot = juce::jlimit (0, 11, root);
        }
    return chain;
}

MidiSlot MidiSlot::create (const juce::String& type, const juce::String& slotId)
{
    MidiSlot slot;
    slot.slotId = slotId;
    slot.type = types().contains (canonicalType (type)) ? canonicalType (type) : juce::String ("arp");
    // A module added now reads the part's song key; one from before keeps its own scale.
    slot.fx.followSongKey = true;
    if (slot.type == "sequencer")
    {
        slot.arp.mode = ArpSettings::Mode::pattern;
        slot.arp.notePattern = {60, 62, 64, 67};
    }
    // Defaults are already transparent: ArpSettings starts disabled, MidiFxSettings starts
    // at no transpose, no scale, no chord, unity velocity. An inserted module must not
    // change the sound by existing — it changes it when you set it up.
    return slot;
}

MidiSlot MidiSlot::audition(const juce::String& type,const juce::String& id)
{
    auto slot=create(type,id);
    if(type=="arp" || type=="sequencer") slot.arp.enabled=true;
    else if(type=="strum") slot.mod.strumBeats=.25;
    else if(type=="echo") slot.mod.echoRepeats=3;
    else if(type=="key" || type=="fx") slot.fx.transpose=12;
    else if(type=="chord") slot.fx.chord=MidiFxSettings::ChordType::triad;
    else if(type=="velocity") slot.fx.velocityScale=.65f;
    else if(type=="latch") slot.mod.latchOn=true;
    else if(type=="chance") slot.mod.chance=.65f;
    else if(type=="length") slot.mod.lengthBeats=.5;
    else if(type=="humanize") slot.mod.humanizeTimingBeats=.04;
    return slot;
}

juce::var noteModuleToVar (const NoteModuleSettings& settings)
{
    auto* m = new juce::DynamicObject();
    m->setProperty ("echoRepeats",     settings.echoRepeats);
    m->setProperty ("echoStepBeats",   settings.echoStepBeats);
    m->setProperty ("echoFeedback",    settings.echoFeedback);
    m->setProperty ("echoTranspose",   settings.echoTranspose);
    m->setProperty ("echoFeel",        settings.echoFeel);
    m->setProperty ("echoScaleClimb",  settings.echoScaleClimb);
    m->setProperty ("echoShorter",     settings.echoShorter);
    m->setProperty ("echoFloor",       settings.echoFloor);
    m->setProperty ("strumBeats",      settings.strumBeats);
    m->setProperty ("strumDown",       settings.strumDown);
    m->setProperty ("strumPattern",    NoteModuleSettings::strumPatternName (settings.strumPattern));
    m->setProperty ("strumCurve",      settings.strumCurve);
    m->setProperty ("strumVelocityRamp", settings.strumVelocityRamp);
    m->setProperty ("strumGuitar",     settings.strumGuitar);
    m->setProperty ("strumHarderFaster", settings.strumHarderFaster);
    m->setProperty ("strumRepeatPerBeat", settings.strumRepeatPerBeat);
    m->setProperty ("humanizeLayBackBeats", settings.humanizeLayBackBeats);
    m->setProperty ("humanizeSwing",   settings.humanizeSwing);
    m->setProperty ("humanizeSwingGrid", settings.humanizeSwingGrid);
    m->setProperty ("humanizeAccent",  settings.humanizeAccent);
    m->setProperty ("humanizeFreeze",  settings.humanizeFreeze);
    m->setProperty ("humanizeSeed",    settings.humanizeSeed);
    m->setProperty ("humanizeTimingBeats", settings.humanizeTimingBeats);
    m->setProperty ("humanizeVelocity",    settings.humanizeVelocity);
    m->setProperty ("humanizeGatePercent", settings.humanizeGatePercent);
    m->setProperty ("humanizePreserveChords", settings.humanizePreserveChords);
    m->setProperty ("humanizeProtectBeats", settings.humanizeProtectBeats);
    m->setProperty ("chance",          settings.chance);
    m->setProperty ("chanceKeepDownbeats", settings.chanceKeepDownbeats);
    m->setProperty ("chanceSoftFirst", settings.chanceSoftFirst);
    m->setProperty ("lengthBeats",     settings.lengthBeats);
    m->setProperty ("legato",          settings.legato);
    m->setProperty ("latchOn",         settings.latchOn);
    m->setProperty ("lengthMode",      settings.lengthMode);
    m->setProperty ("latchMode",       settings.latchMode);
    m->setProperty ("latchPedalRelease", settings.latchPedalRelease);
    m->setProperty ("mpeEnabled",       settings.mpeEnabled);
    m->setProperty ("mpeInput",         settings.mpeInput);
    m->setProperty ("mpeOutput",        settings.mpeOutput);
    m->setProperty ("mpeInputAxis",     settings.mpeInputAxis);
    m->setProperty ("mpeOutputAxis",    settings.mpeOutputAxis);
    m->setProperty ("mpeInputCc",       settings.mpeInputCc);
    m->setProperty ("mpeOutputCc",      settings.mpeOutputCc);
    m->setProperty ("mpeOutputChannel", settings.mpeOutputChannel);
    m->setProperty ("mpeMemberFirst",   settings.mpeMemberFirst);
    m->setProperty ("mpeMemberLast",    settings.mpeMemberLast);
    m->setProperty ("mpeCollapse",      settings.mpeCollapse);
    m->setProperty ("articulationEnabled", settings.articulationEnabled);
    m->setProperty ("articulationMapName", settings.articulationMapName);
    juce::Array<juce::var> articulations;
    for (const auto& articulation : settings.articulations)
    {
        auto* a = new juce::DynamicObject();
        a->setProperty ("articulationId", articulation.articulationId);
        a->setProperty ("name", articulation.name);
        a->setProperty ("triggerNote", articulation.triggerNote);
        a->setProperty ("triggerChannel", articulation.triggerChannel);
        a->setProperty ("type", articulation.type);
        a->setProperty ("outputChannel", articulation.outputChannel);
        a->setProperty ("keyswitchNote", articulation.keyswitchNote);
        a->setProperty ("keyswitchVelocity", articulation.keyswitchVelocity);
        a->setProperty ("program", articulation.program);
        a->setProperty ("bankMsb", articulation.bankMsb);
        a->setProperty ("bankLsb", articulation.bankLsb);
        a->setProperty ("controller", articulation.controller);
        a->setProperty ("controllerValue", articulation.controllerValue);
        articulations.add (juce::var (a));
    }
    m->setProperty ("articulations", articulations);
    return juce::var (m);
}

void noteModuleFromVar (const juce::var& stored, NoteModuleSettings& out)
{
    // Absent reads as the defaults, which is how a session written before these modules
    // existed opens: it has no "mod" block and gains one that changes nothing.
    out = NoteModuleSettings();
    if (! stored.isObject())
        return;

    const auto intOf = [&stored] (const char* key, int fallback, int low, int high)
    {
        return juce::jlimit (low, high, (int) stored.getProperty (key, fallback));
    };
    const auto doubleOf = [&stored] (const char* key, double fallback, double low, double high)
    {
        return juce::jlimit (low, high, (double) stored.getProperty (key, fallback));
    };

    out.echoRepeats   = intOf ("echoRepeats", 0, 0, 8);
    out.echoStepBeats = doubleOf ("echoStepBeats", 0.5, 0.03125, 4.0);
    out.echoFeedback  = (float) doubleOf ("echoFeedback", 0.7, 0.1, 1.0);
    out.echoTranspose = intOf ("echoTranspose", 0, -12, 12);
    {
        const auto feel = stored.getProperty ("echoFeel", "straight").toString();
        out.echoFeel = feel == "dotted" || feel == "triplet" ? feel : "straight";
    }
    out.echoScaleClimb = (bool) stored.getProperty ("echoScaleClimb", false);
    out.echoShorter   = (bool) stored.getProperty ("echoShorter", false);
    out.echoFloor     = intOf ("echoFloor", 1, 1, 127);
    out.strumBeats    = doubleOf ("strumBeats", 0.0, 0.0, 1.0);
    out.strumDown     = (bool) stored.getProperty ("strumDown", false);
    const auto storedPattern = stored.getProperty ("strumPattern", {}).toString();
    out.strumPattern  = storedPattern.isNotEmpty()
        ? NoteModuleSettings::strumPatternFromName (storedPattern)
        : (out.strumDown ? NoteModuleSettings::StrumPattern::descending
                         : NoteModuleSettings::StrumPattern::ascending);
    out.strumDown     = out.strumPattern == NoteModuleSettings::StrumPattern::descending;
    out.strumCurve    = (float) doubleOf ("strumCurve", 0.0, -1.0, 1.0);
    out.strumVelocityRamp = intOf ("strumVelocityRamp", 0, -64, 64);
    out.strumGuitar   = (bool) stored.getProperty ("strumGuitar", false);
    out.strumHarderFaster = (bool) stored.getProperty ("strumHarderFaster", false);
    {
        const auto repeat = intOf ("strumRepeatPerBeat", 0, 0, 4);
        out.strumRepeatPerBeat = repeat == 1 ? 0 : repeat;
    }
    out.humanizeLayBackBeats = doubleOf ("humanizeLayBackBeats", 0.0, 0.0, 0.125);
    out.humanizeSwing = (float) doubleOf ("humanizeSwing", 0.0, 0.0, 0.75);
    out.humanizeSwingGrid = doubleOf ("humanizeSwingGrid", 0.25, 0.25, 0.5) >= 0.375 ? 0.5 : 0.25;
    out.humanizeAccent = intOf ("humanizeAccent", 0, 0, 40);
    out.humanizeFreeze = (bool) stored.getProperty ("humanizeFreeze", false);
    out.humanizeSeed = intOf ("humanizeSeed", 1, 1, 9999);
    out.humanizeTimingBeats = doubleOf ("humanizeTimingBeats", 0.0, 0.0, 0.25);
    out.humanizeVelocity    = intOf ("humanizeVelocity", 0, 0, 64);
    out.humanizeGatePercent = intOf ("humanizeGatePercent", 0, 0, 100);
    out.humanizePreserveChords = (bool) stored.getProperty ("humanizePreserveChords", false);
    out.humanizeProtectBeats = (bool) stored.getProperty ("humanizeProtectBeats", false);
    out.chance        = (float) doubleOf ("chance", 1.0, 0.0, 1.0);
    out.lengthBeats   = doubleOf ("lengthBeats", 0.0, 0.0, 8.0);
    out.legato        = (bool) stored.getProperty ("legato", false);
    out.latchOn       = (bool) stored.getProperty ("latchOn", false);
    out.chanceKeepDownbeats = (bool) stored.getProperty ("chanceKeepDownbeats", false);
    out.chanceSoftFirst = (bool) stored.getProperty ("chanceSoftFirst", false);
    {
        const auto mode = stored.getProperty ("lengthMode", "fixed").toString();
        out.lengthMode = mode == "at most" || mode == "at least" ? mode : "fixed";
        const auto latch = stored.getProperty ("latchMode", "replace").toString();
        out.latchMode = latch == "add" || latch == "toggle" ? latch : "replace";
    }
    out.latchPedalRelease = (bool) stored.getProperty ("latchPedalRelease", false);
    const juce::StringArray formats { "mpe", "poly aftertouch", "channel pressure", "cc" };
    const juce::StringArray axes { "pressure", "timbre", "pitch bend" };
    const juce::StringArray collapseModes { "latest", "highest", "average" };
    const auto format = [&stored, &formats] (const char* key, const char* fallback)
    {
        const auto value = stored.getProperty (key, fallback).toString();
        return formats.contains (value) ? value : juce::String (fallback);
    };
    const auto axis = [&stored, &axes] (const char* key, const char* fallback)
    {
        const auto value = stored.getProperty (key, fallback).toString();
        return axes.contains (value) ? value : juce::String (fallback);
    };
    out.mpeEnabled       = (bool) stored.getProperty ("mpeEnabled", false);
    out.mpeInput         = format ("mpeInput", "mpe");
    out.mpeOutput        = format ("mpeOutput", "poly aftertouch");
    out.mpeInputAxis     = axis ("mpeInputAxis", "pressure");
    out.mpeOutputAxis    = axis ("mpeOutputAxis", "pressure");
    out.mpeInputCc       = intOf ("mpeInputCc", 74, 0, 127);
    out.mpeOutputCc      = intOf ("mpeOutputCc", 74, 0, 127);
    out.mpeOutputChannel = intOf ("mpeOutputChannel", 1, 1, 16);
    out.mpeMemberFirst   = intOf ("mpeMemberFirst", 2, 1, 16);
    out.mpeMemberLast    = intOf ("mpeMemberLast", 16, 1, 16);
    if (out.mpeMemberFirst > out.mpeMemberLast)
        std::swap (out.mpeMemberFirst, out.mpeMemberLast);
    const auto collapse = stored.getProperty ("mpeCollapse", "latest").toString();
    out.mpeCollapse = collapseModes.contains (collapse) ? collapse : "latest";
    out.articulationEnabled = (bool) stored.getProperty ("articulationEnabled", false);
    out.articulationMapName = stored.getProperty ("articulationMapName", {}).toString().trim()
                                  .substring (0, 80);
    const juce::StringArray articulationTypes { "keyswitch", "program change", "cc" };
    if (const auto* articulations = stored.getProperty ("articulations", {}).getArray())
        for (const auto& entry : *articulations)
        {
            if (out.articulations.size() >= 32) break;
            if (!entry.isObject()) continue;
            NoteModuleSettings::Articulation articulation;
            articulation.articulationId = entry.getProperty ("articulationId", {}).toString();
            if (articulation.articulationId.isEmpty())
                articulation.articulationId = juce::Uuid().toDashedString();
            articulation.name = entry.getProperty ("name", "Articulation").toString().trim()
                                    .substring (0, 80);
            if (articulation.name.isEmpty())
                articulation.name = "Articulation";
            articulation.triggerNote = juce::jlimit (0, 127,
                (int) entry.getProperty ("triggerNote", 24));
            articulation.triggerChannel = juce::jlimit (0, 16,
                (int) entry.getProperty ("triggerChannel", 0));
            const auto type = entry.getProperty ("type", "keyswitch").toString();
            articulation.type = articulationTypes.contains (type) ? type : "keyswitch";
            articulation.outputChannel = juce::jlimit (0, 16,
                (int) entry.getProperty ("outputChannel", 0));
            articulation.keyswitchNote = juce::jlimit (0, 127,
                (int) entry.getProperty ("keyswitchNote", articulation.triggerNote));
            articulation.keyswitchVelocity = juce::jlimit (1, 127,
                (int) entry.getProperty ("keyswitchVelocity", 100));
            articulation.program = juce::jlimit (0, 127,
                (int) entry.getProperty ("program", 0));
            articulation.bankMsb = juce::jlimit (-1, 127,
                (int) entry.getProperty ("bankMsb", -1));
            articulation.bankLsb = juce::jlimit (-1, 127,
                (int) entry.getProperty ("bankLsb", -1));
            articulation.controller = juce::jlimit (0, 127,
                (int) entry.getProperty ("controller", 0));
            articulation.controllerValue = juce::jlimit (0, 127,
                (int) entry.getProperty ("controllerValue", 127));
            out.articulations.add (std::move (articulation));
        }
}

juce::var midiSlotToVar (const MidiSlot& slot)
{
    auto* s = new juce::DynamicObject();
    s->setProperty ("slotId",   slot.slotId);
    s->setProperty ("type",     slot.type);
    s->setProperty ("moduleVersion", 2);
    s->setProperty ("bypassed", slot.bypassed);
    s->setProperty ("amount",   slot.amount);
    s->setProperty ("arp",      arpToVar (slot.arp));
    s->setProperty ("fx",       midiFxToVar (slot.fx));
    s->setProperty ("mod",      noteModuleToVar (slot.mod));
    return juce::var (s);
}

void midiSlotFromVar (const juce::var& stored, MidiSlot& out)
{
    out = MidiSlot();
    if (! stored.isObject())
        return;

    out.slotId   = stored.getProperty ("slotId", {}).toString();
    const auto type = stored.getProperty ("type", {}).toString();
    // Transpose and Scale became one Key module, which does both jobs with the same fields.
    const auto migrated = MidiSlot::canonicalType (type);
    out.type     = MidiSlot::types().contains (migrated) ? migrated : juce::String ("arp");
    out.bypassed = (bool) stored.getProperty ("bypassed", false);
    out.amount   = juce::jlimit (0.0f, 1.0f, (float) (double) stored.getProperty ("amount", 1.0));
    arpFromVar (stored.getProperty ("arp", {}), out.arp);
    if (out.type == "arp" && ! stored.hasProperty ("moduleVersion") && out.arp.mode == ArpSettings::Mode::pattern)
        out.type = "sequencer";
    if (out.type == "sequencer")
        out.arp.mode = ArpSettings::Mode::pattern;
    midiFxFromVar (stored.getProperty ("fx", {}), out.fx);
    noteModuleFromVar (stored.getProperty ("mod", {}), out.mod);
}

juce::Array<MidiSlot> migrateLegacyEventChain (const MidiFxSettings& fx, const ArpSettings& arp)
{
    // Both slots always, even when neither does anything: the chain a person opens should
    // show what their rig actually contains, and an idle module is transparent. Order is
    // the order the welded chain ran in, which is what makes the migration inaudible.
    juce::Array<MidiSlot> chain;

    auto shaping = MidiSlot::create ("fx", juce::Uuid().toDashedString());
    shaping.fx = fx;
    chain.add (std::move (shaping));

    auto arpSlot = MidiSlot::create ("arp", juce::Uuid().toDashedString());
    arpSlot.arp = arp;
    if (arp.mode == ArpSettings::Mode::pattern) arpSlot.type = "sequencer";
    // The old arp took its scale from the shared note-shaping block, so the slot carries a
    // copy: constrain-to-scale keeps folding into the same scale it always did.
    arpSlot.fx = fx;
    chain.add (std::move (arpSlot));

    return chain;
}

juce::var transportSettingsToVar (const TransportSettings& settings)
{
    auto* t = new juce::DynamicObject();
    t->setProperty ("tempo",             settings.tempo);
    t->setProperty ("tsNumerator",       settings.timeSignatureNumerator);
    t->setProperty ("tsDenominator",     settings.timeSignatureDenominator);
    t->setProperty ("externalClock",     settings.externalClock);
    t->setProperty ("defaultQuantize",   quantizeName (settings.defaultQuantize));
    return juce::var (t);
}

void transportSettingsFromVar (const juce::var& stored, TransportSettings& out)
{
    out = TransportSettings();
    if (! stored.isObject())
        return;

    out.tempo                      = juce::jlimit (20.0, 300.0, (double) stored.getProperty ("tempo", 120.0));
    out.timeSignatureNumerator     = intOf (stored, "tsNumerator", 4, 1, 32);
    out.timeSignatureDenominator   = intOf (stored, "tsDenominator", 4, 2, 16);
    out.externalClock              = (bool) stored.getProperty ("externalClock", false);
    out.defaultQuantize            = quantizeFromName (stored.getProperty ("defaultQuantize", {}).toString());
}

} // namespace conspire::perf
