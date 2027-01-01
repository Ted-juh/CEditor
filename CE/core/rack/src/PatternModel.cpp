#include "Compat.h"

#include <cr/PatternModel.h>

#include <co/OscCodec.h>
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <numbers>

namespace conspire::perf
{
using namespace conspire::compat;

namespace
{
    /** A 32-bit FNV-1a of the text: the seed a pattern or scene variation starts from. */
    int hashCode (const std::string& s)
    {
        std::uint32_t h = 2166136261u;
        for (const unsigned char ch : s) { h ^= ch; h *= 16777619u; }
        return (int) h;
    }
}

namespace
{
    int intOf (const cv::Value& parent, const char* key, int def, int lo, int hi)
    {
        return clampTo (lo, hi, (int) getProp (parent, key, def));
    }

    float floatOf (const cv::Value& parent, const char* key, float def, float lo, float hi)
    {
        return clampTo (lo, hi, (float) (double) getProp (parent, key, def));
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

LaneType laneTypeFromName (const std::string& name) noexcept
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

ArpSettings::Mode ArpSettings::modeFromName (const std::string& name) noexcept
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

MidiFxSettings::ChordType MidiFxSettings::chordTypeFromName (const std::string& name) noexcept
{
    for (int i = 0; i <= (int) ChordType::halfDiminished; ++i)
        if (name == chordTypeName ((ChordType) i))
            return (ChordType) i;
    return ChordType::off;
}

namespace
{
    /** What a set of notes is as a chord: its root, and what stands behind it in the name.
        suffix is null when it is no chord we know. */
    struct FoundChord { int root = 0, bass = 0; const char* suffix = nullptr; };

    FoundChord findChord (const std::vector<int>& notes)
    {
        // Simplest first, so a plain triad is never called something exotic (as chordNames.js).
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
        if (notes.empty())
            return {};
        auto lowest = notes[0];
        std::uint16_t classes = 0;
        for (const auto note : notes)
        {
            lowest = std::min (lowest, note);
            classes |= (std::uint16_t) (1 << (((note % 12) + 12) % 12));
        }
        const auto bass = ((lowest % 12) + 12) % 12;
        if ((classes & (classes - 1)) == 0)
            return { bass, bass, "" };

        const auto rotated = [classes] (int root)
        {
            std::uint16_t set = 0;
            for (int c = 0; c < 12; ++c)
                if ((classes & (1 << c)) != 0)
                    set |= (std::uint16_t) (1 << ((c - root + 12) % 12));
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
                std::uint16_t wanted = 0;
                for (const auto i : n.intervals)
                    wanted |= (std::uint16_t) (1 << (i % 12));
                if (wanted == set)
                    return { root, bass, n.suffix };
            }
        }
        return { bass, bass, nullptr };
    }
}

std::string MidiFxSettings::chordNameOf (const std::vector<int>& notes)
{
    static const char* names[] { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    if (notes.empty())
        return "-";
    const auto found = findChord (notes);
    if (found.suffix != nullptr)
        return std::string (names[found.root]) + found.suffix
             + (found.root == found.bass ? std::string() : "/" + std::string (names[found.bass]));
    std::vector<std::string> parts;
    auto sorted = notes;
    std::sort (sorted.begin(), sorted.end());
    for (const auto note : sorted)
        addIfNotAlreadyThere (parts, names[((note % 12) + 12) % 12]);
    return txt::join (parts, ".");
}

int MidiFxSettings::chordRootOf (const std::vector<int>& notes)
{
    return findChord (notes).root;
}

std::string MidiFxSettings::setChordName (int index) const
{
    if (! isPositiveAndBelow (index, chordSet.size()))
        return {};
    const auto& named = chordSet[index];
    return ! named.name.empty() ? named.name : chordNameOf (named.notes);
}

int MidiFxSettings::findOrAddSetChord (std::vector<int> notes)
{
    std::sort (notes.begin(), notes.end());
    while (notes.size() > 6)
        notes.pop_back();
    for (int i = 0; i < (int) chordSet.size(); ++i)
        if (chordSet[i].notes == notes)
            return i;
    if (chordSet.size() >= maxSetChords || notes.empty())
        return -1;
    SetChord added;
    added.notes = std::move (notes);
    chordSet.push_back (std::move (added));
    return (int) chordSet.size() - 1;
}

void MidiFxSettings::mapKey (int key, int chordIndex)
{
    for (int i = (int) keyMap.size(); --i >= 0;)
        if (keyMap[i].key == key)
            removeAt (keyMap, i);
    if (isPositiveAndBelow (key, 128) && isPositiveAndBelow (chordIndex, chordSet.size()))
        keyMap.push_back ({ key, chordIndex });
}

void MidiFxSettings::removeSetChord (int index)
{
    if (! isPositiveAndBelow (index, chordSet.size()))
        return;
    removeAt (chordSet, index);
    for (int i = (int) keyMap.size(); --i >= 0;)
    {
        auto& mapping = keyMap[i];
        if (mapping.chord == index)
            removeAt (keyMap, i);
        else if (mapping.chord > index)
            --mapping.chord;
    }
    for (auto& pad : padMap)
        pad = pad == index ? -1 : pad > index ? pad - 1 : pad;
    for (int i = (int) progression.size(); --i >= 0;)
    {
        auto& step = progression[i];
        if (step == index)
            removeAt (progression, i);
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
    const std::string& name) noexcept
{
    if (name == "soft")    return ResponseCurve::soft;
    if (name == "hard")    return ResponseCurve::hard;
    if (name == "s curve") return ResponseCurve::sCurve;
    if (name == "custom")  return ResponseCurve::custom;
    return ResponseCurve::linear;
}

MidiFxSettings::ChordVoicing MidiFxSettings::chordVoicingFromName (const std::string& name) noexcept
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
    const std::string& name) noexcept
{
    for (int i = 0; i <= (int) StrumPattern::byVelocity; ++i)
        if (name == strumPatternName ((StrumPattern) i))
            return (StrumPattern) i;
    return StrumPattern::ascending;
}

std::vector<std::string> scaleNames()
{
    std::vector<std::string> names;
    for (const auto& scale : scaleTable)
        names.push_back (scale.name);
    return names;
}

std::uint16_t scaleMask (const std::string& scaleType, int root) noexcept
{
    const auto rootClass = ((root % 12) + 12) % 12;

    for (const auto& scale : scaleTable)
    {
        if (scaleType != scale.name)
            continue;

        std::uint16_t mask = 0;
        for (const auto degree : scale.degrees)
            mask |= (std::uint16_t) (1 << ((degree + rootClass) % 12));
        return mask;
    }

    return 0x0fff;   // unknown name = chromatic; never silently mute a keyboard
}

int constrainNoteToScale (int note, std::uint16_t mask) noexcept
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
            return clampTo (0, 127, note + distance);

        const auto down = ((pitchClass - distance) % 12 + 12) % 12;
        if ((mask & (1 << down)) != 0)
            return clampTo (0, 127, note - distance);
    }

    return note;
}

std::vector<bool> euclideanPattern (int steps, int pulses, int rotation)
{
    std::vector<bool> out;
    steps = clampTo (1, 128, steps);
    pulses = clampTo (0, steps, pulses);

    // Bresenham's line is Bjorklund's distribution with less ceremony, and it produces the
    // same canonical patterns (E(3,8) = x..x..x.) for every case this app can express.
    int bucket = 0;
    for (int i = 0; i < steps; ++i)
    {
        bucket += pulses;
        const bool hit = bucket >= steps;
        if (hit)
            bucket -= steps;
        out.push_back (hit);
    }

    if (rotation != 0 && steps > 0)
    {
        std::vector<bool> rotated;
        for (int i = 0; i < steps; ++i)
            rotated.push_back (out[((i + rotation) % steps + steps) % steps]);
        return rotated;
    }

    return out;
}

void Lane::resizeSteps()
{
    stepCount = clampTo (1, 128, stepCount);
    while ((int) steps.size() < stepCount)
        steps.push_back (PatternStep());
    while ((int) steps.size() > stepCount)
        steps.pop_back();
}

PatternStep* Lane::findStep (int index)
{
    return isPositiveAndBelow (index, steps.size()) ? &steps[index] : nullptr;
}

const PatternStep* Lane::findStep (int index) const
{
    return const_cast<Lane*> (this)->findStep (index);
}

double Lane::lengthPpq() const noexcept
{
    const auto rate = std::max (1, stepsPerBeat);
    return (double) std::max (1, stepCount) / (double) asProp (rate);
}

Pattern Pattern::create (const std::string& name)
{
    Pattern pattern;
    pattern.patternId = cb::uuid();
    pattern.name = name;
    // A deterministic seed from the id: two patterns roll different dice, and the same
    // pattern rolls the same ones every time it is loaded (§18.8.13).
    pattern.seed = (std::uint32_t) std::max (1, std::abs (hashCode (pattern.patternId)));
    return pattern;
}

Lane* Pattern::findLane (const std::string& laneId)
{
    for (auto& lane : lanes)
        if (lane.laneId == laneId)
            return &lane;
    return nullptr;
}

const Lane* Pattern::findLane (const std::string& laneId) const
{
    return const_cast<Pattern*> (this)->findLane (laneId);
}

double Pattern::lengthPpq() const noexcept
{
    double longest = 0.0;
    for (const auto& lane : lanes)
        longest = std::max (longest, lane.lengthPpq());
    return longest > 0.0 ? longest : 4.0;
}

std::vector<GrooveTemplate> GrooveTemplate::factoryTemplates()
{
    const auto make = [] (const std::string& id, const std::string& name,
                          std::initializer_list<float> timing,
                          std::initializer_list<float> velocity)
    {
        GrooveTemplate groove;
        groove.grooveId = id;
        groove.name = name;
        groove.source = "factory";
        groove.stepsPerBeat = 4;
        groove.timingOffsets.insert (groove.timingOffsets.end(), timing.begin(), timing.end());
        groove.velocityMultipliers.insert (groove.velocityMultipliers.end(), velocity.begin(), velocity.end());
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
                               const std::string& laneId,
                               const std::string& name)
{
    GrooveTemplate groove;
    groove.source = "imported";
    groove.name = ! txt::trim (name).empty() ? txt::substring (txt::trim (name), 0, 80)
                                           : txt::substring (pattern.name + " feel", 0, 80);

    const Lane* source = nullptr;
    for (const auto& lane : pattern.lanes)
    {
        if (! laneId.empty())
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

    if (source == nullptr || source->steps.empty())
        return groove;   // empty timingOffsets: nothing to read, and the caller can say so

    groove.stepsPerBeat = clampTo (1, 16, source->stepsPerBeat);

    // The service caps a stored groove at 64 offsets, so stop there rather than build something
    // that would be silently truncated on the way in.
    const auto count = std::min (64, (int) source->steps.size());
    for (int i = 0; i < count; ++i)
        groove.timingOffsets.push_back (clampTo (-0.5f, 0.5f, source->steps[i].microtiming));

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

    const auto mean = velocitySum / (double) asProp (activeCount);
    if (mean <= 0.0)
        return groove;

    for (int i = 0; i < count; ++i)
    {
        const auto& step = source->steps[i];
        // An inactive step keeps 1.0: it has no velocity of its own, and a zero here would
        // silence whatever step it later lands on.
        const auto multiplier = step.active ? (double) step.velocity / mean : 1.0;
        groove.velocityMultipliers.push_back (clampTo (0.25f, 2.0f, (float) asProp (multiplier)));
    }

    return groove;
}

float GestureShape::at (float phase) const
{
    if (points.empty())
        return 0.0f;
    if (points.size() == 1)
        return points[0];

    // Wrapped, not clamped: a shape put on a lane longer than itself repeats. Running out and
    // holding the last value would turn a wobble into a wobble followed by silence.
    auto wrapped = std::fmod ((double) asProp (phase), 1.0);
    if (wrapped < 0.0)
        wrapped += 1.0;

    const auto scaled = wrapped * (double) points.size();
    const auto lower = (int) std::floor (scaled);
    const auto fraction = (float) (scaled - (double) asProp (lower));
    const auto a = points[lower % points.size()];
    const auto b = points[(lower + 1) % points.size()];
    return a + (b - a) * fraction;
}

std::vector<GestureShape> GestureShape::factoryShapes()
{
    const auto make = [] (const std::string& id, const std::string& name,
                          const std::function<float (float)>& curve)
    {
        GestureShape shape;
        shape.gestureId = id;
        shape.name = name;
        shape.source = "factory";
        for (int i = 0; i < gestureShapePoints; ++i)
            shape.points.push_back (clampTo (0.0f, 1.0f,
                                            curve ((float) asProp (i) / (float) asProp (gestureShapePoints))));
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
              { return 0.5f + 0.45f * std::sin (t * 4.0f * (2 * std::numbers::pi_v<float>)); }),
    };
}

GestureShape gestureFromLane (const Pattern& pattern,
                              const std::string& laneId,
                              const std::string& name)
{
    GestureShape shape;
    shape.source = "imported";
    shape.name = ! txt::trim (name).empty() ? txt::substring (txt::trim (name), 0, 80)
                                          : txt::substring (pattern.name + " move", 0, 80);

    const auto carriesACurve = [] (const Lane& lane)
    {
        // A note lane has velocities, not a curve. Only these two have a value per step.
        return lane.type == LaneType::parameter || lane.type == LaneType::cc;
    };

    const Lane* source = nullptr;
    for (const auto& lane : pattern.lanes)
    {
        if (! laneId.empty())
        {
            if (lane.laneId == laneId && carriesACurve (lane))
                source = &lane;
        }
        else if (carriesACurve (lane) && lane.lockSourceLaneId.empty())
        {
            source = &lane;
        }

        if (source != nullptr)
            break;
    }

    if (source == nullptr || source->steps.empty())
        return shape;   // empty points: nothing to read, and the caller can say so

    // Only active steps carry a value. The rest are what the lane's glide passes through, so
    // reading them would read zeroes that nobody ever heard.
    std::vector<int> activeIndices;
    for (int i = 0; i < (int) source->steps.size(); ++i)
        if (source->steps[i].active)
            activeIndices.push_back (i);

    // One value is a position, not a movement. Two is the least that can describe going
    // somewhere, which is the same floor grooveFromLane puts on dynamics.
    if (activeIndices.size() < 2)
        return shape;

    const auto steps = (double) source->steps.size();
    for (int i = 0; i < gestureShapePoints; ++i)
    {
        const auto position = ((double) asProp (i) / (double) asProp (gestureShapePoints)) * steps;

        // Between which two active steps does this position fall? Before the first and after
        // the last, hold the nearest — the lane had no movement out there to describe.
        int before = activeIndices.front();
        int after = activeIndices.back();
        for (int k = 0; k < (int) activeIndices.size(); ++k)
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
        const auto fraction = span > 0.0 ? clampTo (0.0, 1.0, (position - (double) asProp (before)) / span)
                                         : 0.0;
        shape.points.push_back (clampTo (0.0f, 1.0f, a + (b - a) * (float) asProp (fraction)));
    }

    return shape;
}

bool applyGestureShape (Pattern& pattern, const GestureShape& shape,
                        const std::string& laneId, float amount)
{
    if (shape.points.empty())
        return false;

    Lane* target = nullptr;
    for (auto& lane : pattern.lanes)
        if (lane.laneId == laneId
            && (lane.type == LaneType::parameter || lane.type == LaneType::cc))
        {
            target = &lane;
            break;
        }

    if (target == nullptr || target->steps.empty())
        return false;

    const auto depth = clampTo (0.0f, 1.0f, amount);

    // The shape's own mean is its neutral. Scaling toward it keeps "the same wobble, gentler"
    // centred where the wobble was, instead of dragging it toward whatever the lane held — an
    // inactive step's value is not a value, and blending with it would make the result depend
    // on history nobody can see.
    double sum = 0.0;
    for (const auto point : shape.points)
        sum += (double) asProp (point);
    const auto mean = (float) (sum / (double) shape.points.size());

    const auto steps = (int) target->steps.size();
    for (int i = 0; i < steps; ++i)
    {
        auto& step = target->steps[i];
        const auto sampled = shape.at ((float) asProp (i) / (float) asProp (steps));
        step.value = clampTo (0.0f, 1.0f, mean + (sampled - mean) * depth);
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
    if (groove.timingOffsets.empty())
        return;

    const auto strength = clampTo (0.0f, 1.0f, amount);
    const auto grooveRate = std::max (1, groove.stepsPerBeat);
    for (auto& lane : pattern.lanes)
    {
        const auto laneRate = std::max (1, lane.stepsPerBeat);
        for (int i = 0; i < (int) lane.steps.size(); ++i)
        {
            auto& step = lane.steps[i];
            const auto phase = (double) asProp (i) * (double) asProp (grooveRate) / (double) asProp (laneRate);
            const auto grooveStep = ((int) std::round (phase)) % groove.timingOffsets.size();
            const auto laneRelativeOffset = groove.timingOffsets[grooveStep]
                                              * (float) asProp (laneRate) / (float) asProp (grooveRate);
            step.microtiming = clampTo (-0.5f, 0.5f, laneRelativeOffset * strength);

            const auto noteLane = lane.type == LaneType::note || lane.type == LaneType::chord
                                  || lane.type == LaneType::drum;
            if (applyVelocity && noteLane && step.active
                && ! groove.velocityMultipliers.empty())
            {
                const auto multiplier = groove.velocityMultipliers[
                    grooveStep % groove.velocityMultipliers.size()];
                const auto blended = 1.0f + (multiplier - 1.0f) * strength;
                step.velocity = clampTo (1, 127,
                                              roundToInt ((float) step.velocity * blended));
            }
        }
    }

    pattern.appliedGrooveId = groove.grooveId;
    pattern.appliedGrooveAmount = strength;
}

namespace
{
    std::uint32_t variationHash (std::uint32_t value) noexcept
    {
        value ^= value >> 16;
        value *= 0x7feb352du;
        value ^= value >> 15;
        value *= 0x846ca68bu;
        return value ^ (value >> 16);
    }

    float variationUnit (std::uint32_t seed, int lane, int step, std::uint32_t salt) noexcept
    {
        const auto mixed = variationHash (seed ^ salt
                                          ^ ((std::uint32_t) lane * 0x9e3779b9u)
                                          ^ ((std::uint32_t) step * 0x85ebca6bu));
        return (float) (mixed & 0x00ffffffu) / (float) 0x01000000u;
    }

    bool isNoteLane (LaneType type) noexcept
    {
        return type == LaneType::note || type == LaneType::chord || type == LaneType::drum;
    }

    void makeFeelVariation (Lane& lane, std::uint32_t seed, int laneIndex, float amount)
    {
        for (int stepIndex = 0; stepIndex < (int) lane.steps.size(); ++stepIndex)
        {
            auto& step = lane.steps[stepIndex];
            if (! step.active)
                continue;

            const auto random = variationUnit (seed, laneIndex, stepIndex, 0x42b1d5a7u);
            if (isNoteLane (lane.type))
            {
                const auto velocityDelta = (int) std::round ((random - 0.42f) * 28.0f * amount);
                step.velocity = clampTo (1, 127, step.velocity + velocityDelta);
                step.gate = clampTo (0.05f, 4.0f,
                                          step.gate + (random - 0.5f) * 0.22f * amount);
                step.microtiming = clampTo (-0.5f, 0.5f,
                                                  step.microtiming
                                                    + ((stepIndex & 1) != 0 ? 0.045f : -0.018f) * amount);
            }
            else
            {
                step.value = clampTo (0.0f, 1.0f,
                                           step.value + (random - 0.5f) * 0.24f * amount);
            }
        }
    }

    void makeSparseVariation (Lane& lane, std::uint32_t seed, int laneIndex, float amount)
    {
        int firstActive = -1;
        int remaining = 0;
        for (int stepIndex = 0; stepIndex < (int) lane.steps.size(); ++stepIndex)
        {
            auto& step = lane.steps[stepIndex];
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
                step.note = clampTo (0, 127, step.note + octave);
                for (int noteIndex = 0; noteIndex < (int) step.chordNotes.size(); ++noteIndex)
                    step.chordNotes[(size_t) noteIndex] = clampTo (0, 127, step.chordNotes[(size_t) noteIndex] + octave);
            }
        }

        // A one-note phrase must remain a phrase; sparse never means accidentally empty.
        if (remaining == 0 && firstActive >= 0)
            lane.steps[firstActive].active = true;
    }

    void makeFillVariation (Lane& lane, std::uint32_t seed, int laneIndex, float amount)
    {
        const auto count = (int) lane.steps.size();
        if (count == 0)
            return;

        const auto fillStart = std::max (0, count * 3 / 4);
        if (! isNoteLane (lane.type))
        {
            for (int stepIndex = fillStart; stepIndex < count; ++stepIndex)
            {
                auto& step = lane.steps[stepIndex];
                if (step.active)
                {
                    const auto progress = (float) (stepIndex - fillStart + 1)
                                          / (float) std::max (1, count - fillStart);
                    step.value = clampTo (0.0f, 1.0f,
                                               step.value + progress * amount * 0.18f);
                }
            }
            return;
        }

        int lastActive = -1;
        for (int stepIndex = 0; stepIndex < count; ++stepIndex)
            if (lane.steps[stepIndex].active)
                lastActive = stepIndex;
        if (lastActive < 0)
            return;

        const auto stride = amount < 0.34f ? 4 : (amount < 0.67f ? 2 : 1);
        for (int stepIndex = fillStart; stepIndex < count; ++stepIndex)
        {
            auto& step = lane.steps[stepIndex];
            if (! step.active && ((stepIndex - fillStart) % stride) == stride - 1)
            {
                int templateIndex = stepIndex - 1;
                while (templateIndex >= 0 && ! lane.steps[templateIndex].active)
                    --templateIndex;
                if (templateIndex < 0)
                    templateIndex = lastActive;

                step = lane.steps[templateIndex];
                step.active = true;
                step.tie = false;
                step.probability = std::max (step.probability, 85);
                step.ratchets = amount > 0.8f ? 3 : 2;
            }
            else if (step.active && stepIndex > fillStart
                     && variationUnit (seed, laneIndex, stepIndex, 0xd3a2646cu) < amount * 0.55f)
            {
                step.ratchets = std::max (step.ratchets, amount > 0.8f ? 3 : 2);
            }
        }
    }
}

Pattern makePatternVariation (const Pattern& source, char label, float amount)
{
    const auto normalizedLabel = label == 'B' || label == 'C' || label == 'D' ? label : 'B';
    const auto intensity = clampTo (0.0f, 1.0f, amount);
    const auto labelText = txt::charToString ((std::uint32_t) normalizedLabel);

    Pattern variation = source;
    variation.patternId = cb::uuid();
    variation.name = source.name + " " + labelText;
    variation.seed = intensity == 0.0f ? source.seed : std::max ((std::uint32_t) 1,
                                 variationHash (source.seed ^ ((std::uint32_t) normalizedLabel << 24)));
    variation.variationGroupId = ! source.variationGroupId.empty()
                                   ? source.variationGroupId : source.patternId;
    variation.variationLabel = labelText;
    variation.variationSourcePatternId = ! source.variationSourcePatternId.empty()
                                           ? source.variationSourcePatternId : source.patternId;
    variation.variationAmount = intensity;

    std::vector<std::string> oldLaneIds, newLaneIds;
    for (int laneIndex = 0; laneIndex < (int) source.lanes.size(); ++laneIndex)
    {
        auto& lane = variation.lanes[laneIndex];
        oldLaneIds.push_back (lane.laneId);
        if (lane.variationSourceLaneId.empty())
            lane.variationSourceLaneId = lane.laneId;
        lane.laneId = cb::uuid();
        newLaneIds.push_back (lane.laneId);

        if (intensity > 0.0f && lane.lockSourceLaneId.empty())
        {
            if (normalizedLabel == 'B') makeFeelVariation (lane, source.seed, laneIndex, intensity);
            if (normalizedLabel == 'C') makeSparseVariation (lane, source.seed, laneIndex, intensity);
            if (normalizedLabel == 'D') makeFillVariation (lane, source.seed, laneIndex, intensity);
        }
    }

    // Repoint each implementation lane at the generated visible lane. Its trigger timing
    // follows that lane, but a D fill never invents parameter locks for newly filled notes.
    for (int laneIndex = 0; laneIndex < (int) variation.lanes.size(); ++laneIndex)
    {
        auto& lockLane = variation.lanes[laneIndex];
        if (lockLane.lockSourceLaneId.empty())
            continue;

        const auto sourceIndex = indexOfIn (oldLaneIds, lockLane.lockSourceLaneId);
        if (! isPositiveAndBelow (sourceIndex, newLaneIds.size()))
        {
            lockLane.lockSourceLaneId.clear();
            continue;
        }

        lockLane.lockSourceLaneId = newLaneIds[sourceIndex];
        const auto& triggerLane = variation.lanes[sourceIndex];
        const auto stepCount = (int) std::min (lockLane.steps.size(), triggerLane.steps.size());
        for (int stepIndex = 0; stepIndex < stepCount; ++stepIndex)
        {
            auto& lock = lockLane.steps[stepIndex];
            const auto& trigger = triggerLane.steps[stepIndex];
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
    float sceneNudge (const std::string& sceneId, char label, const std::string& key,
                      std::uint32_t salt) noexcept
    {
        const auto seed = (std::uint32_t) std::max (1, std::abs (hashCode (sceneId)))
                          ^ ((std::uint32_t) label << 24);
        const auto mixed = variationHash (seed ^ salt
                                          ^ (std::uint32_t) std::max (1, std::abs (hashCode (key))));
        return 2.0f * ((float) (mixed & 0x00ffffffu) / (float) 0x01000000u) - 1.0f;
    }
}

void makeSceneVariation (const Scene& source, char label, float amount,
                         std::vector<Pattern>& patterns, std::vector<Clip>& clips,
                         Scene& out,
                         const SceneParameterIsContinuous& isContinuous, const Scene* previous)
{
    const auto normalizedLabel = label == 'B' || label == 'C' || label == 'D' ? label : 'B';
    const auto intensity = clampTo (0.0f, 1.0f, amount);
    const auto labelText = txt::charToString ((std::uint32_t) normalizedLabel);

    out = source;
    out.sceneId = cb::uuid();
    out.name = source.name + " " + labelText;
    out.variationGroupId = ! source.variationGroupId.empty() ? source.variationGroupId
                                                                : source.sceneId;
    out.variationLabel = labelText;
    out.variationSourceSceneId = ! source.variationSourceSceneId.empty()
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
            out.clipIds.push_back (clipId);
            continue;
        }

        // Reuse the pattern variation that already exists rather than minting a rival. This is
        // what makes a scene variation and createPatternVariations agree: both address a
        // variation by its group and its label, so B is B whichever of them made it.
        const auto groupId = ! sourcePattern->variationGroupId.empty()
                               ? sourcePattern->variationGroupId : sourcePattern->patternId;
        std::string variationPatternId;
        for (const auto& candidate : patterns)
            if (candidate.variationGroupId == groupId && candidate.variationLabel == labelText)
            {
                variationPatternId = candidate.patternId;
                break;
            }

        if (variationPatternId.empty())
        {
            auto minted = makePatternVariation (*sourcePattern, normalizedLabel, intensity);
            minted.variationGroupId = groupId;
            minted.variationSourcePatternId = sourcePattern->patternId;
            variationPatternId = minted.patternId;
            patterns.push_back (std::move (minted));
        }

        // A clip is how a pattern is launched, so a varied pattern needs one of its own. It
        // inherits the source clip's launch behaviour — quantization, looping, fill — because
        // the B section of a set should start the way the A section does.
        if (previous != nullptr)
        {
            const auto existing = std::find_if (clips.begin(), clips.end(), [&] (const Clip& clip)
            {
                return clip.variationSourceClipId == clipId && clip.patternId == variationPatternId
                    && containsOf (previous->clipIds, clip.clipId);
            });
            if (existing != clips.end())
            {
                out.clipIds.push_back (existing->clipId);
                continue;
            }

            // Older scenes did not record the source clip. Adopt a unique match within
            // this scene only. Ambiguous or user-renamed legacy clips remain untouched.
            const auto generatedName = sourceClip->name + " " + labelText;
            const auto sameSource = [&] (const Clip& clip)
            {
                return clip.name == sourceClip->name && clip.patternId == sourceClip->patternId
                    && containsOf (source.clipIds, clip.clipId);
            };
            if (std::count_if (clips.begin(), clips.end(), sameSource) == 1)
            {
                Clip* legacy = nullptr;
                for (auto& candidate : clips)
                {
                    if (! candidate.variationSourceClipId.empty() || candidate.name != generatedName
                        || candidate.patternId != variationPatternId || !containsOf (previous->clipIds, candidate.clipId)
                        || containsOf (source.clipIds, candidate.clipId)) continue;
                    if (legacy != nullptr) { legacy = nullptr; break; }
                    legacy = &candidate;
                }
                if (legacy != nullptr)
                {
                    legacy->variationSourceClipId = clipId;
                    out.clipIds.push_back (legacy->clipId);
                    continue;
                }
            }
        }
        Clip variationClip = *sourceClip;
        variationClip.clipId = cb::uuid();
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

        out.clipIds.push_back (variationClip.clipId);
        clips.push_back (std::move (variationClip));
    }

    // -- the continuous half --------------------------------------------------------------
    // Levels move by up to a quarter of the scale at full intensity. A variation that swung a
    // fader end to end would not be a variation of the thing you are playing, it would be a
    // different mix.
    for (auto& slot : out.slots)
    {
        if (slot.applyVolume)
            slot.volume = clampTo (0.0f, 2.0f,
                                        slot.volume + 0.5f * intensity
                                          * sceneNudge (source.sceneId, normalizedLabel,
                                                        slot.partId + "/vol", 0x51ed270bu));
        if (slot.applyPan)
            slot.pan = clampTo (-1.0f, 1.0f,
                                     slot.pan + 0.35f * intensity
                                       * sceneNudge (source.sceneId, normalizedLabel,
                                                     slot.partId + "/pan", 0x2545f491u));
        // slot.mute and slot.enabled are deliberately untouched: there is no such thing as
        // forty per cent muted, and flipping one would be the program overruling a decision.
    }

    for (auto& macro : out.macros)
        macro.value = clampTo (0.0f, 1.0f,
                                    macro.value + 0.4f * intensity
                                      * sceneNudge (source.sceneId, normalizedLabel,
                                                    macro.macroId, 0x9e3779b9u));

    for (auto& parameter : out.parameters)
    {
        // Unknown means hold. A parameter left where it was is never wrong; a five-way waveform
        // selector moved four tenths of the way to somewhere is a byte the synth cannot read.
        if (! isContinuous || ! isContinuous (parameter.targetId, parameter.parameterId))
            continue;

        parameter.value = clampTo (0.0f, 1.0f,
                                        parameter.value + 0.4f * intensity
                                          * sceneNudge (source.sceneId, normalizedLabel,
                                                        parameter.targetId + "/" + parameter.parameterId,
                                                        0x85ebca6bu));
    }
}

// -- serialization ---------------------------------------------------------------------------

static cv::Value stepToVar (const PatternStep& step)
{
    auto* s = new Obj();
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

    if (! step.chordNotes.empty())
    {
        std::vector<cv::Value> notes;
        for (const auto note : step.chordNotes)
            notes.push_back (note);
        s->setProperty ("chord", notes);
    }

    return toValue (s);
}

static PatternStep stepFromVar (const cv::Value& stored)
{
    PatternStep step;
    step.active      = (bool) getProp (stored, "active", false);
    step.note        = intOf (stored, "note", 60, 0, 127);
    step.velocity    = intOf (stored, "velocity", 100, 1, 127);
    step.value       = floatOf (stored, "value", 0.0f, 0.0f, 1.0f);
    step.gate        = floatOf (stored, "gate", 0.5f, 0.05f, 4.0f);
    step.microtiming = floatOf (stored, "microtiming", 0.0f, -0.5f, 0.5f);
    step.probability = intOf (stored, "probability", 100, 0, 100);
    step.ratchets    = intOf (stored, "ratchets", 1, 1, 8);
    step.accent=(bool)getProp (stored, "accent",false);step.slide=(bool)getProp (stored, "slide",false);
    step.tie         = (bool) getProp (stored, "tie", false);
    step.conditionEvery  = intOf (stored, "every", 1, 1, 16);
    step.conditionOffset = intOf (stored, "offset", 0, 0, 15);

    if (const auto* chord = getProp (stored, "chord", {}).getArray())
        for (const auto& note : *chord)
            step.chordNotes.push_back (clampTo (0, 127, (int) asProp (note)));

    return step;
}

cv::Value patternToVar (const Pattern& pattern)
{
    std::vector<cv::Value> laneVars;
    for (const auto& lane : pattern.lanes)
    {
        std::vector<cv::Value> stepVars;
        for (const auto& step : lane.steps)
            stepVars.push_back (stepToVar (step));

        auto* l = new Obj();
        if (! lane.variationSourceLaneId.empty())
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
            auto* depths = new Obj(); for (auto& [id, db] : lane.duckLevels) depths->setProperty (id, db);
            l->setProperty("duckLevels",depths);
            l->setProperty("duckExtra",lane.duckExtra);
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
        laneVars.push_back (toValue (l));
    }

    auto* p = new Obj();
    p->setProperty ("patternId", pattern.patternId);
    p->setProperty ("name",      pattern.name);
    p->setProperty ("swing",     pattern.swing);
    p->setProperty ("seed",      (std::int64_t) pattern.seed);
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
    return toValue (p);
}

bool patternFromVar (const cv::Value& stored, Pattern& out)
{
    out = Pattern();
    out.patternId = getProp (stored, "patternId", {}).toString();
    if (out.patternId.empty())
        return false;

    out.name  = getProp (stored, "name", {}).toString();
    out.swing = floatOf (stored, "swing", 0.0f, 0.0f, 0.75f);
    // Older sessions wrote the low 32 bits as a signed integer.
    const auto seed = (std::int64_t) getProp (stored, "seed", 1);
    out.seed = seed >= -2147483648LL && seed <= 0xffffffffLL && seed != 0 ? (std::uint32_t) seed : 1u;
    out.variationGroupId = getProp (stored, "variationGroupId", {}).toString();
    out.variationLabel = getProp (stored, "variationLabel", {}).toString();
    if (! containsOf (std::vector<std::string> { "", "A", "B", "C", "D" }, out.variationLabel))
        out.variationLabel.clear();
    out.variationSourcePatternId = getProp (stored, "variationSourcePatternId", {}).toString();
    out.kitRate = intOf(stored,"kitRate",4,2,12);
    out.kitMode = getProp (stored, "kitMode","play").toString();
    out.kitDrum = intOf (stored,"kitDrum",0,0,127);
    out.kitVelocity = intOf (stored,"kitVelocity",96,1,127);
    out.kitFull = (bool) getProp (stored, "kitFull",false);
    out.energyDonor=getProp (stored, "energyDonor",{}).toString();
    out.energy = intOf (stored, "energy", 0, -100, 100);
    out.energyLines=(bool)getProp (stored, "energyLines",false);
    out.fixedKitVelocity=(bool)getProp (stored, "fixedKitVelocity",false);
    out.energyEnabled = (bool) getProp (stored, "energyEnabled", false);
    out.variationAmount = floatOf (stored, "variationAmount", 0.55f, 0.0f, 1.0f);
    out.appliedGrooveId = getProp (stored, "appliedGrooveId", {}).toString();
    out.appliedGrooveAmount = floatOf (stored, "appliedGrooveAmount", 0.0f, 0.0f, 1.0f);

    std::vector<std::string> seenLaneIds;
    if (const auto* laneArray = getProp (stored, "lanes", {}).getArray())
    {
        for (const auto& l : *laneArray)
        {
            Lane lane;
            lane.laneId = getProp (l, "laneId", {}).toString();
            if (lane.laneId.empty() || containsOf (seenLaneIds, lane.laneId))
                return false;
            seenLaneIds.push_back (lane.laneId);
            lane.variationSourceLaneId = getProp (l, "variationSourceLaneId").toString();

            lane.type          = laneTypeFromName (getProp (l, "type", {}).toString());
            lane.name          = getProp (l, "name", {}).toString();
            lane.targetPartId  = getProp (l, "targetPartId", {}).toString();
            lane.targetId      = getProp (l, "targetId", {}).toString();
            lane.parameterId   = getProp (l, "parameterId", {}).toString();
            lane.targetCeId    = getProp (l, "targetCeId", {}).toString();
            lane.channel       = intOf (l, "channel", 1, 1, 16);
            lane.ccNumber      = intOf (l, "ccNumber", 74, 0, 127);
            lane.bendRange=intOf(l,"bendRange",2,1,48);lane.lineRoot=intOf(l,"lineRoot",60,0,127);lane.lineAccent=intOf(l,"lineAccent",24,0,127);lane.lineFollow=getProp (l, "lineFollow","off").toString();lane.lineGlide=getProp (l, "lineGlide","synth").toString();
            lane.drumLevel=intOf(l,"drumLevel",100,0,200);
            lane.duckAttackMs=intOf(l,"duckAttackMs",1,1,200);
            lane.duckHoldMs=intOf(l,"duckHoldMs",0,0,500);
            lane.lineSource=getProp (l, "lineSource").toString();lane.lineLatch=(bool)getProp (l, "lineLatch");lane.lineDiatonic=(bool)getProp (l, "lineDiatonic");lane.duckPads=(bool)getProp (l, "duckPads",true);lane.duckNotes=(bool)getProp (l, "duckNotes");
            lane.duckReleaseMs=intOf(l,"duckReleaseMs",0,0,4000);lane.duckStrength=intOf(l,"duckStrength",0,0,100);
            if(auto* depths=getProp (l, "duckLevels").getDynamicObject())for(const auto& [name, value]:*depths)lane.duckLevels[name]=clampTo(0,30,values::intOf (value));
            if(auto* ids=getProp (l, "duckExtra").getArray())for(auto& id:*ids)addIfNotAlreadyThere (lane.duckExtra, textStr (id));
            lane.chokeGroup=intOf(l,"chokeGroup",0,0,8);
            lane.duckPartId=getProp (l, "duckPartId",{}).toString(); lane.duckDepthDb=intOf(l,"duckDepthDb",8,0,30); lane.duckReleaseSteps=intOf(l,"duckReleaseSteps",1,1,16);
            lane.drumNote      = intOf (l, "drumNote", 36, 0, 127);
            lane.stepCount     = intOf (l, "stepCount", 16, 1, 128);
            lane.stepsPerBeat  = intOf (l, "stepsPerBeat", 4, 1, 16);
            lane.muted         = (bool) getProp (l, "muted", false);
            lane.fxSharedPart=getProp (l, "fxSharedPart",{}).toString();
            lane.fxRelative=(bool)getProp (l, "fxRelative",false);lane.fxReturn=(bool)getProp (l, "fxReturn",false);lane.fxRange=floatOf(l,"fxRange",.3f,0.f,1.f);
            lane.glide         = (bool) getProp (l, "glide", false);
            lane.lockSourceLaneId = getProp (l, "lockSourceLaneId", {}).toString();
            lane.euclidPulses  = intOf (l, "euclidPulses", 0, 0, 128);
            lane.euclidRotation= intOf (l, "euclidRotation", 0, -128, 128);

            if (const auto* stepArray = getProp (l, "steps", {}).getArray())
                for (const auto& s : *stepArray)
                    lane.steps.push_back (stepFromVar (s));

            lane.resizeSteps();   // a short or long step array is a nit, not a bad document
            out.lanes.push_back (std::move (lane));
        }
    }

    return true;
}

cv::Value grooveTemplateToVar (const GrooveTemplate& groove)
{
    std::vector<cv::Value> timing, velocity;
    for (const auto value : groove.timingOffsets)
        timing.push_back (value);
    for (const auto value : groove.velocityMultipliers)
        velocity.push_back (value);

    auto* g = new Obj();
    g->setProperty ("grooveId", groove.grooveId);
    g->setProperty ("name", groove.name);
    g->setProperty ("source", groove.source);
    g->setProperty ("stepsPerBeat", groove.stepsPerBeat);
    g->setProperty ("timingOffsets", timing);
    g->setProperty ("velocityMultipliers", velocity);
    return toValue (g);
}

cv::Value gestureShapeToVar (const GestureShape& shape)
{
    std::vector<cv::Value> points;
    for (const auto value : shape.points)
        points.push_back (value);

    auto* g = new Obj();
    g->setProperty ("gestureId", shape.gestureId);
    g->setProperty ("name",      shape.name);
    g->setProperty ("source",    shape.source);
    g->setProperty ("points",    points);
    return toValue (g);
}

bool gestureShapeFromVar (const cv::Value& stored, GestureShape& out)
{
    out = GestureShape();
    out.gestureId = getProp (stored, "gestureId", {}).toString();
    out.name = getProp (stored, "name", {}).toString().trim().substring (0, 80);
    if (out.gestureId.empty())
        return false;

    out.source = getProp (stored, "source", "imported").toString() == "factory" ? "factory"
                                                                                   : "imported";
    if (const auto* points = getProp (stored, "points", {}).getArray())
        for (const auto& value : *points)
        {
            // A shape longer than the fixed table is truncated rather than refused: a file from
            // a build with more resolution should still be playable here, just coarser.
            if (out.points.size() >= gestureShapePoints)
                break;
            out.points.push_back (clampTo (0.0f, 1.0f, (float) (double) asProp (value)));
        }

    // One point is a position, not a movement — the same floor gestureFromLane applies.
    return out.points.size() >= 2;
}

bool grooveTemplateFromVar (const cv::Value& stored, GrooveTemplate& out)
{
    out = GrooveTemplate();
    out.grooveId = getProp (stored, "grooveId", {}).toString();
    out.name = getProp (stored, "name", {}).toString().trim().substring (0, 80);
    if (out.grooveId.empty() || out.name.empty())
        return false;
    out.source = getProp (stored, "source", "imported").toString() == "factory"
                   ? "factory" : "imported";
    out.stepsPerBeat = intOf (stored, "stepsPerBeat", 4, 1, 16);
    if (const auto* values = getProp (stored, "timingOffsets", {}).getArray())
        for (const auto& value : *values)
        {
            if (out.timingOffsets.size() >= 64)
                break;
            out.timingOffsets.push_back (clampTo (-0.5f, 0.5f, (float) (double) asProp (value)));
        }
    if (out.timingOffsets.size() < 2)
        return false;
    if (const auto* values = getProp (stored, "velocityMultipliers", {}).getArray())
        for (const auto& value : *values)
        {
            if (out.velocityMultipliers.size() >= 64)
                break;
            out.velocityMultipliers.push_back (clampTo (0.25f, 2.0f, (float) (double) asProp (value)));
        }
    return true;
}

cv::Value clipToVar (const Clip& clip)
{
    auto* c = new Obj();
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
    if (! clip.variationSourceClipId.empty())
        c->setProperty ("variationSourceClipId", clip.variationSourceClipId);
    c->setProperty ("fillChannel",      clip.fillChannel);
    c->setProperty ("trackId",          clip.trackId);
    return toValue (c);
}

bool clipFromVar (const cv::Value& stored, Clip& out)
{
    out = Clip();
    out.clipId = getProp (stored, "clipId", {}).toString();
    if (out.clipId.empty())
        return false;

    out.name             = getProp (stored, "name", {}).toString();
    out.patternId        = getProp (stored, "patternId", {}).toString();
    out.launchQuantize   = quantizeFromName (getProp (stored, "launchQuantize", {}).toString());
    out.loop             = (bool) getProp (stored, "loop", true);
    out.followClipId     = getProp (stored, "followClipId", {}).toString();
    out.followAfterLoops = intOf (stored, "followAfterLoops", 0, 0, 64);
    out.followAction     = getProp (stored, "followAction", {}).toString();
    if (out.followAction.empty())
        out.followAction = ! out.followClipId.empty() ? "clip"
                           : out.followAfterLoops > 0 ? "stop" : "none";
    if (! containsOf (std::vector<std::string> { "none", "clip", "next", "random", "stop" }, out.followAction))
        out.followAction = "none";
    out.looperLayer      = (bool) getProp (stored, "looperLayer", false);
    out.overdubPasses    = intOf (stored, "overdubPasses", 0, 0, 9999);
    out.gestureClip      = (bool) getProp (stored, "gestureClip", false);
    out.gesturePasses    = intOf (stored, "gesturePasses", 0, 0, 9999);
    out.frozenMidi       = (bool) getProp (stored, "frozenMidi", false);
    out.frozenFromClipId = getProp (stored, "frozenFromClipId", {}).toString();
    out.frozenCycles     = intOf (stored, "frozenCycles", 1, 1, 8);
    out.frozenNoteCount  = intOf (stored, "frozenNoteCount", 0, 0, 1000000);
    out.fillPatternId    = getProp (stored, "fillPatternId", {}).toString();
    out.fillQuantize     = quantizeFromName (getProp (stored, "fillQuantize", "beat").toString());
    out.fillCc           = intOf (stored, "fillCc", -1, -1, 127);
    out.variationSourceClipId = getProp (stored, "variationSourceClipId").toString();
    out.fillChannel      = intOf (stored, "fillChannel", 0, 0, 16);
    out.trackId          = getProp (stored, "trackId", {}).toString();
    return true;
}

cv::Value oscCuesToVar (const std::vector<ShowOscCue>& cues)
{
    std::vector<cv::Value> rows;
    for (const auto& cue : cues)
    {
        auto* row = new Obj();
        row->setProperty ("destination", cue.destination);
        row->setProperty ("address", cue.address);
        row->setProperty ("types", cue.types);
        row->setProperty ("args", cue.arguments);
        rows.push_back (toValue (row));
    }
    return rows;
}

bool readOscCues (const cv::Value& data, std::vector<ShowOscCue>& result)
{
    const auto* rows = arrayOf (data);
    if (! rows || rows->size() > 128) return false;
    std::vector<ShowOscCue> parsed;
    for (const auto& row : *rows)
    {
        ShowOscCue cue;
        cue.destination = getProp (row, "destination").toString().trim();
        cue.address = getProp (row, "address").toString().trim();
        cue.types = getProp (row, "types").toString();
        const auto* args = getProp (row, "args").getArray();
        if (cue.destination.empty() || cue.destination.length() > 80 || cue.address.length() > 256
            || txt::containsAnyOf (cue.address, " \t\n\r") || ! args || args->size() > 32) return false;
        cue.arguments = *args;
        std::string error;
        cue.packet = co::encodeMessage (cue.address, cue.arguments, cue.types, error);
        if (! error.empty() || cue.packet.empty() || cue.packet.size() > 65507) return false;
        parsed.push_back (std::move (cue));
    }
    std::swap (result, parsed);
    return true;
}

cv::Value midiCuesToVar (const std::vector<ShowMidiCue>& cues)
{
    std::vector<cv::Value> rows;
    for (const auto& cue : cues)
    {
        auto* row = new Obj();
        row->setProperty ("portId", cue.portId);
        row->setProperty ("portName", cue.portName);
        row->setProperty ("kind", cue.program ? "program" : "cc");
        row->setProperty ("channel", cue.channel);
        row->setProperty ("number", cue.number);
        row->setProperty ("value", cue.value);
        rows.push_back (toValue (row));
    }
    return rows;
}

bool readMidiCues (const cv::Value& data, std::vector<ShowMidiCue>& result)
{
    const auto* rows = arrayOf (data);
    if (! rows || rows->size() > 128) return false;
    std::vector<ShowMidiCue> parsed;
    for (const auto& row : *rows)
    {
        const auto kind = getProp (row, "kind").toString();
        ShowMidiCue cue;
        cue.portId = getProp (row, "portId").toString();
        cue.portName = getProp (row, "portName").toString();
        cue.program = kind == "program";
        const auto integer = [&row] (const char* field, int low, int high, int& into)
        {
            const auto v = getProp (row, field, {});
            if (! v.isInt() && ! v.isInt64() && ! v.isDouble()) return false;
            const double n = (double) v;
            if (! std::isfinite (n) || n < low || n > high || n != std::floor (n)) return false;
            into = (int) asProp (n);
            return true;
        };
        if ((! cue.program && kind != "cc") || cue.portId.empty() || cue.portId.length() > 1024
            || cue.portName.length() > 1024 || ! integer ("channel", 1, 16, cue.channel)
            || ! integer ("number", 0, 127, cue.number)
            || (! cue.program && ! integer ("value", 0, 127, cue.value))) return false;
        parsed.push_back (std::move (cue));
    }
    std::swap (result, parsed);
    return true;
}

cv::Value sceneToVar (const Scene& scene)
{
    std::vector<cv::Value> clipVars;
    for (const auto& clipId : scene.clipIds)
        clipVars.push_back (clipId);

    std::vector<cv::Value> slotVars;
    for (const auto& slot : scene.slots)
    {
        auto* s = new Obj();
        s->setProperty ("partId",      slot.partId);
        s->setProperty ("enabled",     slot.enabled);
        s->setProperty ("mute",        slot.mute);
        s->setProperty ("volume",      slot.volume);
        s->setProperty ("applyVolume", slot.applyVolume);
        s->setProperty ("pan",         slot.pan);
        s->setProperty ("applyPan",    slot.applyPan);
        slotVars.push_back (toValue (s));
    }

    std::vector<cv::Value> macroVars;
    for (const auto& macro : scene.macros)
    {
        auto* m = new Obj();
        m->setProperty ("macroId", macro.macroId);
        m->setProperty ("value",   macro.value);
        macroVars.push_back (toValue (m));
    }

    std::vector<cv::Value> parameterVars;
    for (const auto& parameter : scene.parameters)
    {
        auto* p = new Obj();
        p->setProperty ("targetId",    parameter.targetId);
        p->setProperty ("targetCeId",  parameter.targetCeId);
        p->setProperty ("parameterId", parameter.parameterId);
        p->setProperty ("value",       parameter.value);
        parameterVars.push_back (toValue (p));
    }

    auto* s = new Obj();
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
    s->setProperty ("songId",                 scene.songId);
    return toValue (s);
}

bool sceneFromVar (const cv::Value& stored, Scene& out)
{
    out = Scene();
    out.sceneId = getProp (stored, "sceneId", {}).toString();
    if (out.sceneId.empty())
        return false;

    if (hasProp (stored, "oscCues") && ! readOscCues (getProp (stored, "oscCues"), out.oscCues)) return false;
    out.commandSteps = getProp (stored, "commandSteps", {});
    if (hasProp (stored, "midiCues") && ! readMidiCues (getProp (stored, "midiCues"), out.midiCues)) return false;
    out.name           = getProp (stored, "name", {}).toString();
    out.focusPartId    = getProp (stored, "focusPartId", {}).toString();
    out.pageId         = getProp (stored, "pageId", {}).toString();
    out.launchQuantize = quantizeFromName (getProp (stored, "launchQuantize", {}).toString());
    out.stopOtherClips = (bool) getProp (stored, "stopOtherClips", true);
    out.tempo          = clampTo (0.0, 300.0, (double) getProp (stored, "tempo", 0.0));
    out.morphBeats     = clampTo (0.0, 32.0, (double) getProp (stored, "morphBeats", 0.0));
    out.variationGroupId       = getProp (stored, "variationGroupId", {}).toString();
    out.variationSourceSceneId = getProp (stored, "variationSourceSceneId", {}).toString();
    out.songId                 = getProp (stored, "songId", {}).toString();
    out.variationAmount        = floatOf (stored, "variationAmount", 0.0f, 0.0f, 1.0f);
    // Only the four labels exist; anything else read back is a plain scene rather than a member
    // of a family nobody can find the rest of.
    out.variationLabel = getProp (stored, "variationLabel", {}).toString().toUpperCase();
    if (! containsOf (std::vector<std::string> { "A", "B", "C", "D" }, out.variationLabel))
        out.variationLabel.clear();

    if (const auto* clips = getProp (stored, "clipIds", {}).getArray())
        for (const auto& clipId : *clips)
            addIfNotAlreadyThere (out.clipIds, textStr (clipId));

    if (const auto* slots = getProp (stored, "slots", {}).getArray())
        for (const auto& s : *slots)
        {
            SceneSlot slot;
            slot.partId      = getProp (s, "partId", {}).toString();
            if (slot.partId.empty())
                continue;
            slot.enabled     = (bool) getProp (s, "enabled", true);
            slot.mute        = (bool) getProp (s, "mute", false);
            slot.volume      = floatOf (s, "volume", 1.0f, 0.0f, 2.0f);
            slot.applyVolume = (bool) getProp (s, "applyVolume", false);
            slot.pan         = floatOf (s, "pan", 0.0f, -1.0f, 1.0f);
            slot.applyPan    = (bool) getProp (s, "applyPan", false);
            out.slots.push_back (std::move (slot));
        }

    if (const auto* macros = getProp (stored, "macros", {}).getArray())
        for (const auto& m : *macros)
        {
            SceneMacroValue macro;
            macro.macroId = getProp (m, "macroId", {}).toString();
            if (macro.macroId.empty())
                continue;
            macro.value = floatOf (m, "value", 0.0f, 0.0f, 1.0f);
            out.macros.push_back (std::move (macro));
        }

    if (const auto* parameters = getProp (stored, "parameters", {}).getArray())
        for (const auto& p : *parameters)
        {
            SceneParameterValue parameter;
            parameter.targetId    = getProp (p, "targetId", {}).toString();
            parameter.targetCeId  = getProp (p, "targetCeId", {}).toString();
            parameter.parameterId = getProp (p, "parameterId", {}).toString();
            if (parameter.targetId.empty() || parameter.parameterId.empty())
                continue;
            parameter.value = floatOf (p, "value", 0.0f, 0.0f, 1.0f);
            out.parameters.push_back (std::move (parameter));
        }

    return true;
}

cv::Value backingStemsToVar (const std::vector<BackingStem>& stems)
{
    std::vector<cv::Value> values;
    for (const auto& stem : stems)
    {
        auto* value = new Obj();
        value->setProperty ("asset", stem.asset);
        if (stem.isMidi())
        {
            value->setProperty ("trackNames", stem.trackNames);
            value->setProperty ("trackParts", stem.trackParts);
        }
        value->setProperty ("name", stem.name);
        value->setProperty ("start", stem.startSeconds);
        value->setProperty ("end", stem.endSeconds);
        value->setProperty ("loop", stem.loop);
        values.push_back (toValue (value));
    }
    return values;
}

bool readBackingStems (const cv::Value& value, std::vector<BackingStem>& out)
{
    const auto* rows = arrayOf (value);
    if (! rows || rows->size() > 64) return false;
    std::vector<BackingStem> stems;
    bool hasMidi = false;
    for (const auto& row : *rows)
    {
        BackingStem stem;
        stem.asset = getProp (row, "asset").toString();
        stem.name = getProp (row, "name").toString();
        const auto id = txt::upToFirstOccurrenceOf (stem.asset, ".", false, false);
        const auto ext = txt::fromFirstOccurrenceOf (stem.asset, ".", false, false);
        if (id.length() != 32 || ! txt::containsOnly (id, "0123456789abcdef") || ext.empty()
            || ext.length() > 8 || ! txt::containsOnly (ext, "abcdefghijklmnopqrstuvwxyz0123456789"))
            return false;
        if (stem.isMidi())
        {
            const auto* names = getProp (row, "trackNames").getArray();
            const auto* parts = getProp (row, "trackParts").getArray();
            if (hasMidi || ! names || ! parts || names->empty() || names->size() != parts->size()) return false;
            for (int i = 0; i < (int) names->size(); ++i)
            {
                stem.trackNames.push_back (textStr ((*names)[i]));
                stem.trackParts.push_back (textStr ((*parts)[i]));
            }
            hasMidi = true;
        }
        stem.startSeconds = (double) getProp (row, "start", 0);
        stem.endSeconds = (double) getProp (row, "end", 0);
        stem.loop = (bool) getProp (row, "loop", false);
        if (! std::isfinite (stem.startSeconds) || ! std::isfinite (stem.endSeconds)
            || stem.startSeconds < 0 || (stem.endSeconds != 0 && stem.endSeconds <= stem.startSeconds))
            return false;
        stems.push_back (std::move (stem));
    }
    std::swap (out, stems);
    return true;
}

cv::Value setlistToVar (const Setlist& setlist)
{
    std::vector<cv::Value> itemVars;
    for (const auto& item : setlist.items)
    {
        auto* i = new Obj();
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
        std::vector<cv::Value> tracks;
        for (const auto& track : item.tracks)
        {
            auto* t = new Obj();
            t->setProperty ("trackId", track.trackId);
            t->setProperty ("name",    track.name);
            t->setProperty ("partId",  track.partId);
            t->setProperty ("kind",    track.kind);
            t->setProperty ("follow",  track.follow);
            t->setProperty ("silent",  track.silent);
            t->setProperty ("byHand",  track.byHand);
            tracks.push_back (toValue (t));
        }
        i->setProperty ("tracks", tracks);
        itemVars.push_back (toValue (i));
    }

    auto* s = new Obj();
    s->setProperty ("items",        itemVars);
    s->setProperty ("currentIndex", setlist.currentIndex);
    s->setProperty ("transpose",setlist.transpose);
    s->setProperty ("preloadAhead", setlist.preloadAhead);
    return toValue (s);
}

bool setlistFromVar (const cv::Value& stored, Setlist& out)
{
    out = Setlist();
    if (! stored.isObject())
        return true;   // absent = an older document, loads clean

    std::vector<std::string> seenIds;
    if (const auto* items = getProp (stored, "items", {}).getArray())
        for (const auto& i : *items)
        {
            SetlistItem item;
            item.itemId = getProp (i, "itemId", {}).toString();
            if (item.itemId.empty() || containsOf (seenIds, item.itemId))
                return false;
            seenIds.push_back (item.itemId);

            item.name    = getProp (i, "name", {}).toString();
            item.sceneId = getProp (i, "sceneId", {}).toString();
            item.rackRecordId = getProp (i, "rackRecordId", {}).toString();
            item.pageId       = getProp (i, "pageId", {}).toString();
            item.notes   = getProp (i, "notes", {}).toString();
            item.tempo   = clampTo (0.0, 300.0, (double) getProp (i, "tempo", 0.0));
            if (hasProp (i, "oscCues") && ! readOscCues (getProp (i, "oscCues"), item.oscCues)) return false;
            item.commandSteps = getProp (i, "commandSteps", {});
            if (hasProp (i, "midiCues") && ! readMidiCues (getProp (i, "midiCues"), item.midiCues)) return false;
            item.transpose = clampTo(-24,24,(int)getProp (i, "transpose",0));
            item.plannedSeconds = clampTo (0, 3600, (int) getProp (i, "plannedSeconds", 0));
            if (hasProp (i, "backing") && ! readBackingStems (getProp (i, "backing"), item.backing)) return false;
            if (! arrangementFromVar (getProp (i, "sections", {}), item.sections))
                return false;
            if (const auto* tracks = getProp (i, "tracks", {}).getArray())
                for (const auto& t : *tracks)
                {
                    SongTrack track { getProp (t, "trackId", {}).toString(), getProp (t, "name", {}).toString(),
                                      getProp (t, "partId", {}).toString(), getProp (t, "kind", {}).toString(),
                                      getProp (t, "follow", {}).toString(), (bool) getProp (t, "silent", false), (bool) getProp (t, "byHand", false) };
                    if (track.trackId.empty()) continue;
                    if (track.kind != "chords" && track.kind != "drums") track.kind = "notes";
                    if (track.follow != "nearest" && track.follow != "root") track.follow = "off";
                    item.tracks.push_back (std::move (track));
                }
            out.items.push_back (std::move (item));
        }

    out.currentIndex = clampTo (-1, (int) out.items.size() - 1,
                                     (int) getProp (stored, "currentIndex", -1));
    out.transpose = clampTo(-24,24,(int)getProp (stored, "transpose",0));
    out.preloadAhead = clampTo (0, 2, (int) getProp (stored, "preloadAhead", 1));
    return true;
}

cv::Value arrangementToVar (const Arrangement& arrangement)
{
    std::vector<cv::Value> itemVars;
    for (const auto& item : arrangement.items)
    {
        auto* i = new Obj();
        i->setProperty ("itemId",  item.itemId);
        i->setProperty ("name",    item.name);
        i->setProperty ("sceneId", item.sceneId);
        i->setProperty ("bars",    item.bars);
        i->setProperty ("commandSteps", item.commandSteps);
        i->setProperty ("chart",   item.chart);
        i->setProperty("useEnergy",item.useEnergy);i->setProperty("startEnergy",item.startEnergy);i->setProperty("endEnergy",item.endEnergy);i->setProperty("riseBars",item.riseBars);
        i->setProperty ("rehearsalNote",item.rehearsalNote);
        itemVars.push_back (toValue (i));
    }

    auto* a = new Obj();
    a->setProperty ("items", itemVars);
    a->setProperty ("loop",  arrangement.loop);
    return toValue (a);
}

bool arrangementFromVar (const cv::Value& stored, Arrangement& out)
{
    out = Arrangement();
    if (! stored.isObject())
        return true;   // absent = an older document

    std::vector<std::string> seenIds;
    if (const auto* items = getProp (stored, "items", {}).getArray())
        for (const auto& i : *items)
        {
            ArrangementItem item;
            item.itemId = getProp (i, "itemId", {}).toString();
            if (item.itemId.empty() || containsOf (seenIds, item.itemId))
                return false;
            seenIds.push_back (item.itemId);

            item.name    = getProp (i, "name", {}).toString();
            item.sceneId = getProp (i, "sceneId", {}).toString();
            item.bars    = intOf (i, "bars", 4, 1, 128);
            item.commandSteps = getProp (i, "commandSteps", {});
            item.chart   = getProp (i, "chart", {}).toString();
            item.useEnergy=(bool)getProp (i, "useEnergy",false);item.startEnergy=intOf(i,"startEnergy",0,-100,100);item.endEnergy=intOf(i,"endEnergy",0,-100,100);item.riseBars=intOf(i,"riseBars",0,0,8);
            item.rehearsalNote=getProp (i, "rehearsalNote",{}).toString();
            out.items.push_back (std::move (item));
        }

    out.loop = (bool) getProp (stored, "loop", false);
    return true;
}

cv::Value arpToVar (const ArpSettings& arp)
{
    std::vector<cv::Value> velocities;
    for (const auto velocity : arp.velocityPattern)
        velocities.push_back (velocity);

    std::vector<cv::Value> degrees;
    for (const auto degree : arp.degreePattern)
        degrees.push_back (degree);

    auto* a = new Obj();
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
        const auto list = [] (const std::vector<int>& values)
        {
            std::vector<cv::Value> out;
            for (const auto value : values)
                out.push_back (value);
            return toValue (out);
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
    return toValue (a);
}

void arpFromVar (const cv::Value& stored, ArpSettings& out)
{
    out = ArpSettings();
    if (! stored.isObject())
        return;

    out.enabled          = (bool) getProp (stored, "enabled", false);
    out.mode             = ArpSettings::modeFromName (getProp (stored, "mode", {}).toString());
    out.stepsPerBeat     = intOf (stored, "stepsPerBeat", 4, 1, 16);
    out.gate             = floatOf (stored, "gate", 0.5f, 0.05f, 1.0f);
    out.swing            = floatOf (stored, "swing", 0.0f, 0.0f, 0.75f);
    out.repeat = intOf (stored, "repeat", 1, 1, 4);
    out.transpose = intOf (stored, "transpose", 0, -12, 12);
    out.inversion = intOf (stored, "inversion", 0, 0, 15);
    out.randomPercent = intOf (stored, "randomPercent", 0, 0, 100);
    out.octaves          = intOf (stored, "octaves", 1, 1, 4);
    out.latch            = (bool) getProp (stored, "latch", false);
    out.constrainToScale = (bool) getProp (stored, "constrainToScale", false);
    {
        const auto read = [&stored] (const char* key, int low, int high, std::vector<int>& into)
        {
            into.clear();
            if (const auto* values = getProp (stored, key, {}).getArray())
                for (const auto& value : *values)
                    if (into.size() < 32)
                        into.push_back (clampTo (low, high, (int) asProp (value)));
        };
        read ("ratchetPattern", 1, 4, out.ratchetPattern);
        read ("tiePattern", 0, 1, out.tiePattern);
        read ("octavePattern", -10, 10, out.octavePattern);
        read ("notePattern",-1,127,out.notePattern);
        read ("kindPattern",0,3,out.kindPattern);
        out.rootNote=intOf(stored,"rootNote",60,0,127);
        out.accent=intOf(stored,"accent",20,0,127);
        const auto bars=(int)getProp (stored, "resetBars",0);
        out.resetBars=bars==1 || bars==2 || bars==4 ? bars : 0;
        const auto follow=getProp (stored, "noteFollow").toString();
        out.noteFollow=follow=="off" || follow=="chord" ? follow : Str("key");
        const auto order=getProp (stored, "octaveOrder").toString();
        out.octaveOrder=containsOf (std::vector<std::string>{"down","up-down","interleaved"}, order) ? order : Str("up");
        read ("chancePattern", 0, 100, out.chancePattern);
        const auto feel = getProp (stored, "feel", "straight").toString();
        out.feel = feel == "triplet" || feel == "dotted" ? feel : "straight";
    }

    if (const auto* velocities = getProp (stored, "velocityPattern", {}).getArray())
        for (const auto& velocity : *velocities)
            out.velocityPattern.push_back (clampTo (0, 127, (int) asProp (velocity)));

    if (const auto* degrees = getProp (stored, "degreePattern", {}).getArray())
        for (const auto& degree : *degrees)
            out.degreePattern.push_back (clampTo (-1, 63, (int) asProp (degree)));
    out.patternSemitones = (bool) getProp (stored, "patternSemitones", false);
}

cv::Value midiFxToVar (const MidiFxSettings& fx)
{
    auto* f = new Obj();
    if (!fx.drumNotes.empty())
    {
        std::vector<cv::Value> notes;
        for (const auto n:fx.drumNotes) notes.push_back (n);
        f->setProperty("drumNotes",notes);
    }
    f->setProperty ("transpose",        fx.transpose);
    f->setProperty ("transposeMode",    fx.transposeMode);
    {
        std::vector<cv::Value> chords;
        for (const auto& chord : fx.chordSet)
        {
            std::vector<cv::Value> notes;
            for (const auto note : chord.notes)
                notes.push_back (note);
            auto* c = new Obj();
            c->setProperty ("name", chord.name);
            c->setProperty ("notes", notes);
            c->setProperty ("root", chord.root);
            c->setProperty ("quality", chord.quality);
            c->setProperty ("inversion", chord.inversion);
            c->setProperty ("voicing", chord.voicing);
            c->setProperty ("bass", chord.bass);
            chords.push_back (toValue (c));
        }
        f->setProperty ("chordSet", chords);

        std::vector<cv::Value> keys;
        for (const auto& mapping : fx.keyMap)
        {
            auto* k = new Obj();
            k->setProperty ("key", mapping.key);
            k->setProperty ("chord", mapping.chord);
            keys.push_back (toValue (k));
        }
        f->setProperty ("keyMap", keys);

        std::vector<cv::Value> pads, steps;
        for (const auto pad : fx.padMap)
            pads.push_back (pad);
        for (const auto step : fx.progression)
            steps.push_back (step);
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
        std::vector<cv::Value> points;
        for (const auto value : fx.velocityCurveValues)
            points.push_back (value);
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
        std::vector<cv::Value> points;
        for (const auto value : fx.expressionCurveValues)
            points.push_back (value);
        f->setProperty ("expressionCurveValues", points);
    }
    return toValue (f);
}

void midiFxFromVar (const cv::Value& stored, MidiFxSettings& out)
{
    out = MidiFxSettings();
    if (! stored.isObject())
        return;

    if(const auto* notes=getProp (stored, "drumNotes").getArray())
        for(int i=0;i<std::min(128,(int) notes->size());++i)
            out.drumNotes.push_back (clampTo(0,127,values::intOf ((*notes)[i])));
    out.transpose        = intOf (stored, "transpose", 0, -48, 48);
    out.transposeMode    = getProp (stored, "transposeMode", "chromatic").toString();
    if (out.transposeMode != "diatonic")
        out.transposeMode = "chromatic";
    out.constrainToScale = (bool) getProp (stored, "constrainToScale", false);
    out.scaleFold        = getProp (stored, "scaleFold", "snap").toString() == "drop" ? "drop" : "snap";
    out.followSongKey    = (bool) getProp (stored, "followSongKey", false);
    out.scaleRoot        = intOf (stored, "scaleRoot", 0, 0, 11);
    out.scaleType        = getProp (stored, "scaleType", "major").toString();
    out.chord            = MidiFxSettings::chordTypeFromName (getProp (stored, "chord", {}).toString());
    out.chordInversion   = intOf (stored, "chordInversion", 0, 0, 3);
    out.chordVoicing     = MidiFxSettings::chordVoicingFromName (
                              getProp (stored, "chordVoicing", "close").toString());
    out.chordVoiceLeading = (bool) getProp (stored, "chordVoiceLeading", false);
    out.chordFollowLow   = intOf (stored, "chordFollowLow", 0, 0, 127);
    out.chordFollowHigh  = intOf (stored, "chordFollowHigh", 127, 0, 127);
    if (out.chordFollowLow > out.chordFollowHigh)
        std::swap (out.chordFollowLow, out.chordFollowHigh);
    out.chordBass        = (bool) getProp (stored, "chordBass", false);
    out.chordTopAccent   = intOf (stored, "chordTopAccent", 0, 0, 40);
    if (hasProp (stored, "chordFollow"))
    {
        out.chordFollow  = (bool) getProp (stored, "chordFollow", true);
        out.chordKeyMap  = (bool) getProp (stored, "chordKeyMap", false);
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
    out.responseProfileName = getProp (stored, "responseProfileName", {}).toString()
                                      .trim().substring (0, 80);
    out.velocityCurve    = MidiFxSettings::responseCurveFromName (
                               getProp (stored, "velocityCurve", "linear").toString());
    out.velocityInputMin  = intOf (stored, "velocityInputMin", 1, 1, 127);
    out.velocityInputMax  = intOf (stored, "velocityInputMax", 127, 1, 127);
    out.velocityOutputMin = intOf (stored, "velocityOutputMin", 1, 1, 127);
    out.velocityOutputMax = intOf (stored, "velocityOutputMax", 127, 1, 127);
    if (out.velocityInputMin > out.velocityInputMax)
        std::swap (out.velocityInputMin, out.velocityInputMax);
    if (out.velocityOutputMin > out.velocityOutputMax)
        std::swap (out.velocityOutputMin, out.velocityOutputMax);
    if (const auto* points = getProp (stored, "velocityCurveValues", {}).getArray())
        for (const auto& value : *points)
        {
            if (out.velocityCurveValues.size() >= MidiFxSettings::responseCurvePoints)
                break;
            out.velocityCurveValues.push_back (clampTo (0, 127, (int) asProp (value)));
        }

    out.expressionEnabled = (bool) getProp (stored, "expressionEnabled", false);
    {
        const auto source = getProp (stored, "expressionSource", "cc").toString();
        const std::vector<std::string> sources { "cc", "channel pressure", "poly aftertouch" };
        out.expressionSource = containsOf (sources, source) ? source : Str ("cc");
    }
    out.expressionCc = intOf (stored, "expressionCc", 11, 0, 127);
    out.expressionCurve = MidiFxSettings::responseCurveFromName (
                              getProp (stored, "expressionCurve", "linear").toString());
    out.expressionInputMin  = intOf (stored, "expressionInputMin", 0, 0, 127);
    out.expressionInputMax  = intOf (stored, "expressionInputMax", 127, 0, 127);
    out.expressionOutputMin = intOf (stored, "expressionOutputMin", 0, 0, 127);
    out.expressionOutputMax = intOf (stored, "expressionOutputMax", 127, 0, 127);
    if (out.expressionInputMin > out.expressionInputMax)
        std::swap (out.expressionInputMin, out.expressionInputMax);
    if (out.expressionOutputMin > out.expressionOutputMax)
        std::swap (out.expressionOutputMin, out.expressionOutputMax);
    if (const auto* points = getProp (stored, "expressionCurveValues", {}).getArray())
        for (const auto& value : *points)
        {
            if (out.expressionCurveValues.size() >= MidiFxSettings::responseCurvePoints)
                break;
            out.expressionCurveValues.push_back (clampTo (0, 127, (int) asProp (value)));
        }

    out.chordSet.clear();
    out.keyMap.clear();
    if (const auto* chords = getProp (stored, "chordSet", {}).getArray())
        for (const auto& entry : *chords)
        {
            if (out.chordSet.size() >= MidiFxSettings::maxSetChords)
                break;
            MidiFxSettings::SetChord chord;
            chord.name = getProp (entry, "name", {}).toString().substring (0, 40);
            if (const auto* notes = getProp (entry, "notes", {}).getArray())
                for (const auto& note : *notes)
                    if (chord.notes.size() < 6)
                        chord.notes.push_back (clampTo (0, 127, (int) asProp (note)));
            std::sort (chord.notes.begin(), chord.notes.end());
            chord.root = intOf (entry, "root", -1, -1, 127);
            chord.quality = getProp (entry, "quality", {}).toString();
            chord.inversion = intOf (entry, "inversion", 0, 0, 3);
            chord.voicing = getProp (entry, "voicing", "close").toString();
            chord.bass = (bool) getProp (entry, "bass", false);
            // An empty chord still holds its place: the key map counts by index.
            out.chordSet.push_back (std::move (chord));
        }
    if (const auto* keys = getProp (stored, "keyMap", {}).getArray())
        for (const auto& entry : *keys)
            out.mapKey (intOf (entry, "key", -1, -1, 127), intOf (entry, "chord", -1, -1, 1000));

    // Pads keep their positions (an empty pad is -1, a pad past the set too); steps that
    // point past the set are dropped, since a progression has no gaps.
    out.padMap.clear();
    out.progression.clear();
    if (const auto* pads = getProp (stored, "padMap", {}).getArray())
        for (const auto& pad : *pads)
            if (out.padMap.size() < MidiFxSettings::maxPads)
                out.padMap.push_back (isPositiveAndBelow ((int) asProp (pad), out.chordSet.size()) ? (int) asProp (pad) : -1);
    if (const auto* steps = getProp (stored, "progression", {}).getArray())
        for (const auto& step : *steps)
            if (out.progression.size() < MidiFxSettings::maxProgression
                && isPositiveAndBelow ((int) asProp (step), out.chordSet.size()))
                out.progression.push_back ((int) asProp (step));
    out.chordPads = (bool) getProp (stored, "chordPads", false);
    out.chordProgression = (bool) getProp (stored, "chordProgression", false);
    out.progressionAdvance = getProp (stored, "progressionAdvance", "key").toString() == "pedal"
                               ? "pedal" : "key";
    out.progressionLow  = intOf (stored, "progressionLow", 0, 0, 127);
    out.progressionHigh = intOf (stored, "progressionHigh", 59, 0, 127);
    if (out.progressionLow > out.progressionHigh)
        std::swap (out.progressionLow, out.progressionHigh);

    // Saved before the set: each learned key chord (offsets from its key) becomes a set
    // chord of the notes it played, and the key points at it.
    if (const auto* chords = getProp (stored, "keyChords", {}).getArray())
        for (const auto& entry : *chords)
        {
            const auto key = clampTo (0, 127, (int) getProp (entry, "key", 60));
            std::vector<int> notes;
            if (const auto* offsets = getProp (entry, "offsets", {}).getArray())
                for (const auto& offset : *offsets)
                    notes.push_back (clampTo (0, 127, key + clampTo (-60, 60, (int) asProp (offset))));
            if (notes.empty())
                continue;
            const auto index = out.findOrAddSetChord (notes);
            if (index >= 0)
                out.mapKey (key, index);
        }
}

std::vector<std::string> MidiSlot::types()
{
    // Order is the order the UI offers them: the two that reorder or repeat what you play,
    // then the shapers, then the performance processors in the order somebody reaches for them.
    return { "arp", "sequencer", "key", "chord", "velocity", "fx", "drumMap",
             "echo", "strum", "humanize", "chance", "length", "latch", "mpe",
             "articulation" };
}

bool MidiSlot::isNoteModule (const std::string& type)
{
    // The ones whose settings live in `mod` rather than `fx` or `arp`.
    return containsOf (std::vector<std::string> { "echo", "strum", "humanize", "chance", "length", "latch", "mpe",
                               "articulation" }, type);
}

std::vector<MidiSlot> withSongKey (std::vector<MidiSlot> chain, const std::string& scaleType, int root)
{
    for (auto& slot : chain)
        if (slot.fx.followSongKey)
        {
            slot.fx.scaleType = scaleType;
            slot.fx.scaleRoot = clampTo (0, 11, root);
        }
    return chain;
}

MidiSlot MidiSlot::create (const std::string& type, const std::string& slotId)
{
    MidiSlot slot;
    slot.slotId = slotId;
    slot.type = containsOf (types(), canonicalType (type)) ? canonicalType (type) : std::string ("arp");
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

MidiSlot MidiSlot::audition(const std::string& type,const std::string& id)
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

cv::Value noteModuleToVar (const NoteModuleSettings& settings)
{
    auto* m = new Obj();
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
    std::vector<cv::Value> articulations;
    for (const auto& articulation : settings.articulations)
    {
        auto* a = new Obj();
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
        articulations.push_back (toValue (a));
    }
    m->setProperty ("articulations", articulations);
    return toValue (m);
}

void noteModuleFromVar (const cv::Value& stored, NoteModuleSettings& out)
{
    // Absent reads as the defaults, which is how a session written before these modules
    // existed opens: it has no "mod" block and gains one that changes nothing.
    out = NoteModuleSettings();
    if (! stored.isObject())
        return;

    const auto intOf = [&stored] (const char* key, int fallback, int low, int high)
    {
        return clampTo (low, high, (int) getProp (stored, key, fallback));
    };
    const auto doubleOf = [&stored] (const char* key, double fallback, double low, double high)
    {
        return clampTo (low, high, (double) getProp (stored, key, fallback));
    };

    out.echoRepeats   = intOf ("echoRepeats", 0, 0, 8);
    out.echoStepBeats = doubleOf ("echoStepBeats", 0.5, 0.03125, 4.0);
    out.echoFeedback  = (float) doubleOf ("echoFeedback", 0.7, 0.1, 1.0);
    out.echoTranspose = intOf ("echoTranspose", 0, -12, 12);
    {
        const auto feel = getProp (stored, "echoFeel", "straight").toString();
        out.echoFeel = feel == "dotted" || feel == "triplet" ? feel : "straight";
    }
    out.echoScaleClimb = (bool) getProp (stored, "echoScaleClimb", false);
    out.echoShorter   = (bool) getProp (stored, "echoShorter", false);
    out.echoFloor     = intOf ("echoFloor", 1, 1, 127);
    out.strumBeats    = doubleOf ("strumBeats", 0.0, 0.0, 1.0);
    out.strumDown     = (bool) getProp (stored, "strumDown", false);
    const auto storedPattern = getProp (stored, "strumPattern", {}).toString();
    out.strumPattern  = ! storedPattern.empty()
        ? NoteModuleSettings::strumPatternFromName (storedPattern)
        : (out.strumDown ? NoteModuleSettings::StrumPattern::descending
                         : NoteModuleSettings::StrumPattern::ascending);
    out.strumDown     = out.strumPattern == NoteModuleSettings::StrumPattern::descending;
    out.strumCurve    = (float) doubleOf ("strumCurve", 0.0, -1.0, 1.0);
    out.strumVelocityRamp = intOf ("strumVelocityRamp", 0, -64, 64);
    out.strumGuitar   = (bool) getProp (stored, "strumGuitar", false);
    out.strumHarderFaster = (bool) getProp (stored, "strumHarderFaster", false);
    {
        const auto repeat = intOf ("strumRepeatPerBeat", 0, 0, 4);
        out.strumRepeatPerBeat = repeat == 1 ? 0 : repeat;
    }
    out.humanizeLayBackBeats = doubleOf ("humanizeLayBackBeats", 0.0, 0.0, 0.125);
    out.humanizeSwing = (float) doubleOf ("humanizeSwing", 0.0, 0.0, 0.75);
    out.humanizeSwingGrid = doubleOf ("humanizeSwingGrid", 0.25, 0.25, 0.5) >= 0.375 ? 0.5 : 0.25;
    out.humanizeAccent = intOf ("humanizeAccent", 0, 0, 40);
    out.humanizeFreeze = (bool) getProp (stored, "humanizeFreeze", false);
    out.humanizeSeed = intOf ("humanizeSeed", 1, 1, 9999);
    out.humanizeTimingBeats = doubleOf ("humanizeTimingBeats", 0.0, 0.0, 0.25);
    out.humanizeVelocity    = intOf ("humanizeVelocity", 0, 0, 64);
    out.humanizeGatePercent = intOf ("humanizeGatePercent", 0, 0, 100);
    out.humanizePreserveChords = (bool) getProp (stored, "humanizePreserveChords", false);
    out.humanizeProtectBeats = (bool) getProp (stored, "humanizeProtectBeats", false);
    out.chance        = (float) doubleOf ("chance", 1.0, 0.0, 1.0);
    out.lengthBeats   = doubleOf ("lengthBeats", 0.0, 0.0, 8.0);
    out.legato        = (bool) getProp (stored, "legato", false);
    out.latchOn       = (bool) getProp (stored, "latchOn", false);
    out.chanceKeepDownbeats = (bool) getProp (stored, "chanceKeepDownbeats", false);
    out.chanceSoftFirst = (bool) getProp (stored, "chanceSoftFirst", false);
    {
        const auto mode = getProp (stored, "lengthMode", "fixed").toString();
        out.lengthMode = mode == "at most" || mode == "at least" ? mode : "fixed";
        const auto latch = getProp (stored, "latchMode", "replace").toString();
        out.latchMode = latch == "add" || latch == "toggle" ? latch : "replace";
    }
    out.latchPedalRelease = (bool) getProp (stored, "latchPedalRelease", false);
    const std::vector<std::string> formats { "mpe", "poly aftertouch", "channel pressure", "cc" };
    const std::vector<std::string> axes { "pressure", "timbre", "pitch bend" };
    const std::vector<std::string> collapseModes { "latest", "highest", "average" };
    const auto format = [&stored, &formats] (const char* key, const char* fallback)
    {
        const auto value = getProp (stored, key, fallback).toString();
        return containsOf (formats, value) ? value : Str (fallback);
    };
    const auto axis = [&stored, &axes] (const char* key, const char* fallback)
    {
        const auto value = getProp (stored, key, fallback).toString();
        return containsOf (axes, value) ? value : Str (fallback);
    };
    out.mpeEnabled       = (bool) getProp (stored, "mpeEnabled", false);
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
    const auto collapse = getProp (stored, "mpeCollapse", "latest").toString();
    out.mpeCollapse = containsOf (collapseModes, collapse) ? collapse : "latest";
    out.articulationEnabled = (bool) getProp (stored, "articulationEnabled", false);
    out.articulationMapName = getProp (stored, "articulationMapName", {}).toString().trim()
                                  .substring (0, 80);
    const std::vector<std::string> articulationTypes { "keyswitch", "program change", "cc" };
    if (const auto* articulations = getProp (stored, "articulations", {}).getArray())
        for (const auto& entry : *articulations)
        {
            if (out.articulations.size() >= 32) break;
            if (!entry.isObject()) continue;
            NoteModuleSettings::Articulation articulation;
            articulation.articulationId = getProp (entry, "articulationId", {}).toString();
            if (articulation.articulationId.empty())
                articulation.articulationId = cb::uuid();
            articulation.name = getProp (entry, "name", "Articulation").toString().trim()
                                    .substring (0, 80);
            if (articulation.name.empty())
                articulation.name = "Articulation";
            articulation.triggerNote = clampTo (0, 127,
                (int) getProp (entry, "triggerNote", 24));
            articulation.triggerChannel = clampTo (0, 16,
                (int) getProp (entry, "triggerChannel", 0));
            const auto type = getProp (entry, "type", "keyswitch").toString();
            articulation.type = containsOf (articulationTypes, type) ? type : "keyswitch";
            articulation.outputChannel = clampTo (0, 16,
                (int) getProp (entry, "outputChannel", 0));
            articulation.keyswitchNote = clampTo (0, 127,
                (int) getProp (entry, "keyswitchNote", articulation.triggerNote));
            articulation.keyswitchVelocity = clampTo (1, 127,
                (int) getProp (entry, "keyswitchVelocity", 100));
            articulation.program = clampTo (0, 127,
                (int) getProp (entry, "program", 0));
            articulation.bankMsb = clampTo (-1, 127,
                (int) getProp (entry, "bankMsb", -1));
            articulation.bankLsb = clampTo (-1, 127,
                (int) getProp (entry, "bankLsb", -1));
            articulation.controller = clampTo (0, 127,
                (int) getProp (entry, "controller", 0));
            articulation.controllerValue = clampTo (0, 127,
                (int) getProp (entry, "controllerValue", 127));
            out.articulations.push_back (std::move (articulation));
        }
}

cv::Value midiSlotToVar (const MidiSlot& slot)
{
    auto* s = new Obj();
    s->setProperty ("slotId",   slot.slotId);
    s->setProperty ("type",     slot.type);
    s->setProperty ("moduleVersion", 2);
    s->setProperty ("bypassed", slot.bypassed);
    s->setProperty ("amount",   slot.amount);
    s->setProperty ("arp",      arpToVar (slot.arp));
    s->setProperty ("fx",       midiFxToVar (slot.fx));
    s->setProperty ("mod",      noteModuleToVar (slot.mod));
    return toValue (s);
}

void midiSlotFromVar (const cv::Value& stored, MidiSlot& out)
{
    out = MidiSlot();
    if (! stored.isObject())
        return;

    out.slotId   = getProp (stored, "slotId", {}).toString();
    const auto type = getProp (stored, "type", {}).toString();
    // Transpose and Scale became one Key module, which does both jobs with the same fields.
    const auto migrated = MidiSlot::canonicalType (type);
    out.type     = containsOf (MidiSlot::types(), migrated) ? std::string (migrated) : std::string ("arp");
    out.bypassed = (bool) getProp (stored, "bypassed", false);
    out.amount   = clampTo (0.0f, 1.0f, (float) (double) getProp (stored, "amount", 1.0));
    arpFromVar (getProp (stored, "arp", {}), out.arp);
    if (out.type == "arp" && ! hasProp (stored, "moduleVersion") && out.arp.mode == ArpSettings::Mode::pattern)
        out.type = "sequencer";
    if (out.type == "sequencer")
        out.arp.mode = ArpSettings::Mode::pattern;
    midiFxFromVar (getProp (stored, "fx", {}), out.fx);
    noteModuleFromVar (getProp (stored, "mod", {}), out.mod);
}

std::vector<MidiSlot> migrateLegacyEventChain (const MidiFxSettings& fx, const ArpSettings& arp)
{
    // Both slots always, even when neither does anything: the chain a person opens should
    // show what their rig actually contains, and an idle module is transparent. Order is
    // the order the welded chain ran in, which is what makes the migration inaudible.
    std::vector<MidiSlot> chain;

    auto shaping = MidiSlot::create ("fx", cb::uuid());
    shaping.fx = fx;
    chain.push_back (std::move (shaping));

    auto arpSlot = MidiSlot::create ("arp", cb::uuid());
    arpSlot.arp = arp;
    if (arp.mode == ArpSettings::Mode::pattern) arpSlot.type = "sequencer";
    // The old arp took its scale from the shared note-shaping block, so the slot carries a
    // copy: constrain-to-scale keeps folding into the same scale it always did.
    arpSlot.fx = fx;
    chain.push_back (std::move (arpSlot));

    return chain;
}

cv::Value transportSettingsToVar (const TransportSettings& settings)
{
    auto* t = new Obj();
    t->setProperty ("tempo",             settings.tempo);
    t->setProperty ("tsNumerator",       settings.timeSignatureNumerator);
    t->setProperty ("tsDenominator",     settings.timeSignatureDenominator);
    t->setProperty ("externalClock",     settings.externalClock);
    t->setProperty ("defaultQuantize",   quantizeName (settings.defaultQuantize));
    return toValue (t);
}

void transportSettingsFromVar (const cv::Value& stored, TransportSettings& out)
{
    out = TransportSettings();
    if (! stored.isObject())
        return;

    out.tempo                      = clampTo (20.0, 300.0, (double) getProp (stored, "tempo", 120.0));
    out.timeSignatureNumerator     = intOf (stored, "tsNumerator", 4, 1, 32);
    out.timeSignatureDenominator   = intOf (stored, "tsDenominator", 4, 2, 16);
    out.externalClock              = (bool) getProp (stored, "externalClock", false);
    out.defaultQuantize            = quantizeFromName (getProp (stored, "defaultQuantize", {}).toString());
}

} // namespace conspire::perf
