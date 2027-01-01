#pragma once
#include <map>

#include "Quantize.h"

#include <cb/Text.h>
#include <cv/Value.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// PatternModel — the editable half of the Stage 6 event engine (baseline §18.8.4, §18.8.6).
//
// Everything a person edits lives here: patterns, their lanes and steps, the clips that
// launch them, the scenes that recall whole rig states, and the setlist that walks them. It
// is plain data plus a Quantize enum, serializes through cv::Value like the rest of the
// Performance manifest, and is NEVER touched by the audio thread — PatternCompiler turns it
// into the flat, preallocated form the scheduler reads (CompiledPattern.h). That split is the
// baseline's rule about not parsing JSON or allocating during playback, made structural
// rather than remembered.
//
// ONE PATTERN OBJECT, MANY LANE TYPES (§18.8.6). A drum lane is not a different engine from a
// melody lane or an automation lane; it is a lane whose type says how its steps are read.
// Lanes carry their own step count and rate, which is polymeter for free: a 7-step lane and a
// 16-step lane in one pattern simply come back into phase when they do.
//
// IDENTITY, as everywhere else in this codebase: ids are minted once and never reused, a
// target is remembered as (targetId, parameterId) with the class captured beside it, and a
// target that no longer resolves is SHOWN unresolved rather than silently retargeted.

namespace conspire::perf
{

enum class LaneType
{
    note = 0,     // one note per step, monophonic per lane
    chord,        // a stack of notes per step
    drum,         // one fixed note per lane, steps are hits (velocity/probability vary)
    cc,           // continuous controller values
    parameter,    // a Stage 2 parameter address or a Stage 5 macro
};

const char* laneTypeName (LaneType type) noexcept;
LaneType laneTypeFromName (const std::string& name) noexcept;

/** One step of one lane. The fields are the full Section 14 vocabulary — the architecture
    carries all of it once, and the product tier decides which editors expose which (§18.8.6). */
struct PatternStep
{
    bool active = false;
    int note = 60;                  // note/chord/drum lanes: the pitch (drum lanes use the lane's)
    std::vector<int> chordNotes;    // chord lane: absolute note numbers, played together
    int velocity = 100;             // 1..127
    float value = 0.0f;             // cc/parameter lanes: normalized 0..1
    float gate = 0.5f;              // note length as a fraction of the step (0.05..4.0 with ties)
    float microtiming = 0.0f;       // -0.5..+0.5 of a step, the humanizing nudge
    int probability = 100;          // 0..100, rolled against a deterministic seed
    int ratchets = 1;               // 1..8 retriggers inside the step
    bool accent = false, slide = false;
    bool tie = false;               // hold the previous step through this one instead of retriggering
    int conditionEvery = 1;         // play only on every Nth loop (1 = always)
    int conditionOffset = 0;        // which loop of the N (0-based)

    bool isEmpty() const noexcept   { return ! active; }
};

struct Lane
{
    std::string laneId;
    LaneType type = LaneType::note;
    std::string name;
    std::string targetPartId;      // which rack part hears it (note/chord/drum/cc lanes)
    std::string targetId;          // parameter lanes: part, effect or macro id
    std::string parameterId;       // parameter lanes: the address ("cutoff", "@gain", "@macro")
    std::string targetCeId;        // the class captured at assignment — identity honesty
    int channel = 1;                // 1..16, the channel the events carry
    int ccNumber = 74;              // cc lanes
    std::string lineFollow = "off", lineGlide = "synth";
    int bendRange=2;
    int lineRoot = 60, lineAccent = 24;
    int chokeGroup=0,drumLevel=100,duckAttackMs=1,duckHoldMs=0;
    std::vector<std::string> duckExtra;
    int duckStrength=0,duckReleaseMs=0;bool duckNotes=false;
    std::map<std::string,int> duckLevels;
    bool duckPads=true,lineLatch=false,lineDiatonic=false;std::string lineSource;
    std::string duckPartId;
    int duckDepthDb = 8, duckReleaseSteps = 1;
    int drumNote = 36;              // drum lanes: the one note every hit uses
    int stepCount = 16;             // lane length in steps — polymeter lives here
    int stepsPerBeat = 4;           // rate: 4 = sixteenths, 6 = sextuplets, 2 = eighths
    bool muted = false;
    std::string fxSharedPart;
    bool fxRelative=false, fxReturn=false;
    float fxRange=0.3f;
    bool glide = false;             // cc/parameter lanes: interpolate between steps
    std::string lockSourceLaneId;  // non-empty: hidden lane carrying per-step parameter locks
    std::vector<PatternStep> steps;

    // Euclidean generation is a fill button, not a mode: it writes real steps the user can
    // then edit, so nothing downstream has to know a lane was generated.
    int euclidPulses = 0;
    int euclidRotation = 0;

    std::string variationSourceLaneId; // stable input to probability rolls across regeneration

    /** Grows/shrinks `steps` to stepCount, keeping what is there. */
    void resizeSteps();
    PatternStep* findStep (int index);
    const PatternStep* findStep (int index) const;
    /** Lane loop length in quarter notes. */
    double lengthPpq() const noexcept;
};

/** A reusable groove cycle. Timing values are fractions of the template's own step and
    velocity values are multipliers, so the same feel can be mapped onto lanes at different
    rates without assuming every pattern is a sixteenth-note drum grid. */
struct GrooveTemplate
{
    std::string grooveId;
    std::string name;
    std::string source { "imported" }; // factory | imported
    int stepsPerBeat = 4;
    std::vector<float> timingOffsets;    // -0.5..+0.5 template steps
    std::vector<float> velocityMultipliers; // 0.25..2.0; empty keeps dynamics

    static std::vector<GrooveTemplate> factoryTemplates();
};

/** How many points a stored gesture shape carries. Fixed, and that is the point: a shape read
    off a sixteen-step lane has to land on a thirty-two-step one, so it is stored as a curve over
    normalised time rather than as steps. */
constexpr int gestureShapePoints = 32;

/** A reusable hand movement, the way a GrooveTemplate is a reusable feel.

    The two are the same kind of artefact and the product only had one of them: a groove library
    for the timing of notes, and nothing for the shape of a gesture — the sweep you do at the end
    of a build, the wobble you always put on the filter. A gesture clip records one; this is what
    makes it something you can keep and put somewhere else.

    `points` are values 0..1, evenly spaced across ONE pass of whatever the shape is applied to.
    Storing it against normalised time rather than steps is what lets a gesture read off a
    one-bar lane land on a four-bar one without meaning something different. */
struct GestureShape
{
    std::string gestureId;
    std::string name;
    std::string source { "imported" };   // factory | imported
    std::vector<float> points;            // gestureShapePoints values, 0..1

    /** The value this shape has at `phase` (0..1 of one pass), interpolated between points.
        Out-of-range phases wrap, because a shape applied to a longer lane repeats rather than
        running out. */
    float at (float phase) const;

    static std::vector<GestureShape> factoryShapes();
};

struct Pattern
{
    std::string patternId;
    std::string name;
    std::vector<Lane> lanes;
    std::string kitMode = "play";
    std::string energyDonor;
    int kitRate = 4;
    int kitVelocity = 96, kitDrum = 0;
    bool kitFull = false;
    int energy = 0;
    bool fixedKitVelocity=false;
    bool energyEnabled = false, energyLines=false;
    float swing = 0.0f;             // 0..0.75: how late every second step lands
    std::uint32_t seed = 1;          // deterministic randomness (§18.8.13)

    // Pattern Variations. A is the authored source; B/C/D are generated, editable patterns
    // with their own stable ids. The group/source fields make regeneration explicit and let
    // the service replace generated contents without invalidating clips which reference them.
    std::string variationGroupId;
    std::string variationLabel;    // empty for an ordinary pattern, otherwise A | B | C | D
    std::string variationSourcePatternId;
    float variationAmount = 0.55f;  // 0..1, the intensity used for the last generation

    // The last groove committed to the editable steps. Informational only: playback reads
    // the real microtiming/velocity fields, so later hand edits remain authoritative.
    std::string appliedGrooveId;
    float appliedGrooveAmount = 0.0f;

    static Pattern create (const std::string& name);
    Lane* findLane (const std::string& laneId);
    const Lane* findLane (const std::string& laneId) const;
    /** The pattern's own loop: the longest lane. Shorter lanes repeat inside it. */
    double lengthPpq() const noexcept;
};

/** Creates one deterministic, musically related B/C/D pattern. It remints lane ids and
    rewrites parameter-lock links so the result is a self-contained editable pattern. */
Pattern makePatternVariation (const Pattern& source, char label, float amount = 0.55f);

/** Commits a reusable groove into the pattern's real step data. Timing is replaced; optional
    velocity accents are blended into active note/chord/drum steps. */
void applyGrooveTemplate (Pattern& pattern, const GrooveTemplate& groove,
                          float amount = 1.0f, bool applyVelocity = true);

/** The other direction: read the feel back OUT of a lane that already has one.

    `laneId` empty takes the first note, chord or drum lane, because those are the lanes a feel
    is heard in; a cc or parameter lane has microtiming but nobody means it when they say groove.

    The template takes the LANE'S OWN `stepsPerBeat`, which is what makes it exact: applying the
    result to a lane at that rate scales by laneRate/grooveRate == 1, so the microtiming that
    comes back is the microtiming that went in.

    VELOCITY IS NOT SYMMETRIC and cannot be. Multipliers are read as each active step's velocity
    over the mean of the active steps, because that is what a multiplier means — but
    `applyGrooveTemplate` MULTIPLIES, so feeding this straight back into the same pattern squares
    each velocity about that mean rather than reproducing it. That is correct for what a groove
    is for (wearing one pattern's feel on a different pattern) and wrong for anything that
    expects a round trip, so it is stated here rather than discovered. Fewer than two active
    steps yields no multipliers at all, which the struct already defines as "keep dynamics".

    Returns a template with empty `timingOffsets` when there is nothing to read — no such lane,
    or a lane with no steps — so a caller can refuse instead of storing a groove that does
    nothing. `grooveId` is left empty for the caller to mint. */
GrooveTemplate grooveFromLane (const Pattern& pattern,
                               const std::string& laneId = {},
                               const std::string& name = {});

/** Reads the shape of a hand movement out of a lane, so a gesture becomes something reusable.

    The counterpart of `grooveFromLane`, and it answers the same way: with an EMPTY shape when
    there was nothing to read, so a caller can refuse rather than store a gesture that does
    nothing. Nothing to read means a lane that is not a parameter or cc lane — a note lane has
    velocities, not a curve — or one with fewer than two active steps, because a single value is
    a position and not a movement.

    Only ACTIVE steps carry a value; the rest are what the lane's glide passes through. So the
    curve is built by interpolating between the active steps and sampling that at
    `gestureShapePoints` even positions. */
GestureShape gestureFromLane (const Pattern& pattern,
                              const std::string& laneId = {},
                              const std::string& name = {});

/** Writes a gesture shape onto one parameter or cc lane, at any length.

    The lane's own step count decides the resolution: the shape is sampled at each step's
    position, so a one-bar wobble put on a four-bar lane is one wobble across four bars rather
    than a wobble that stops after a quarter of it. Point-sampled rather than averaged over each
    step's span, which is right for a hand movement — they are smooth — and means a deliberately
    jagged shape on a coarse lane loses the detail between its steps.

    `amount` scales the shape's deviation from ITS OWN MEAN, not a blend with whatever the lane
    held. A gesture at half depth is the same movement, half as deep, centred where the movement
    was centred — which is what "the same wobble but gentler" means. Blending toward the lane's
    existing values would make the result depend on what happened to be there, and an inactive
    step's value is not a value at all.

    Every step it writes becomes active and the lane is set to glide, because a gesture is a
    continuous movement: left stepping, it is a staircase rather than a sweep. Returns false when
    the lane is not one a gesture can live on, or the shape is empty. */
bool applyGestureShape (Pattern& pattern, const GestureShape& shape,
                        const std::string& laneId, float amount = 1.0f);

/** A clip is a launchable reference to a pattern (§18.8.8): what plays, when it may start,
    whether it loops, and what follows it. */
struct Clip
{
    std::string clipId;
    std::string name;
    std::string patternId;
    Quantize launchQuantize = Quantize::bar;
    bool loop = true;
    std::string followClipId;      // what to launch when this one has run its course
    int followAfterLoops = 0;       // 0 = never follow
    std::string followAction { "none" }; // none | clip | next | random | stop
    bool looperLayer = false;       // created as one independently looping performance layer
    int overdubPasses = 0;          // completed additions after the first recorded pass
    bool gestureClip = false;       // created by the gesture recorder as an automation performance
    int gesturePasses = 0;          // completed gesture takes written into this clip

    // MIDI Freeze/Bounce. The stored steps are the already-rendered output of the source
    // clip's per-part MIDI chain, so replay joins after that chain instead of applying its
    // chorder, arpeggiator or echo a second time.
    bool frozenMidi = false;
    std::string frozenFromClipId;
    int frozenCycles = 1;
    int frozenNoteCount = 0;

    // Held Fill System. The clip keeps playing and keeps its phase; the engine temporarily
    // renders this related pattern until the button/pedal is released.
    std::string fillPatternId;
    Quantize fillQuantize = Quantize::beat;
    int fillCc = -1;                // -1 = no pedal/controller assigned
    int fillChannel = 0;            // 0 = any channel, otherwise 1..16
    std::string variationSourceClipId;
    std::string trackId;            // a block of a song: the SongTrack it stands on; empty = an ordinary clip
};

/** One part's state inside a scene — the same fields the mixer already owns, recalled
    through the rack rather than through a second snapshot engine (§18.8.8). */
struct SceneSlot
{
    std::string partId;
    bool enabled = true;
    bool mute = false;
    float volume = 1.0f;
    bool applyVolume = false;       // a scene may recall mute without touching levels
    float pan = 0.0f;
    bool applyPan = false;
};

struct SceneMacroValue
{
    std::string macroId;
    float value = 0.0f;
};

/** A parameter exposed on a control page when a scene was captured. Keeping the class
    identity beside the address makes an old snapshot refuse a replacement plug-in rather
    than moving an unrelated parameter that happens to reuse the same id. */
struct SceneParameterValue
{
    std::string targetId;
    std::string targetCeId;
    std::string parameterId;
    float value = 0.0f;
};

struct ShowOscCue
{
    std::string destination, address, types;
    std::vector<cv::Value> arguments;
    std::vector<std::uint8_t> packet;
};

cv::Value oscCuesToVar (const std::vector<ShowOscCue>&);
bool readOscCues (const cv::Value&, std::vector<ShowOscCue>&);

struct ShowMidiCue
{
    std::string portId, portName;
    bool program = true;
    int channel = 1, number = 0, value = 0;
};

cv::Value midiCuesToVar (const std::vector<ShowMidiCue>&);
bool readMidiCues (const cv::Value&, std::vector<ShowMidiCue>&);

struct Scene
{
    std::string sceneId;
    std::string name;
    std::vector<ShowMidiCue> midiCues;
    std::vector<ShowOscCue> oscCues;
    std::vector<std::string> clipIds;      // launched together, on the scene's quantization
    std::vector<SceneSlot> slots;
    std::vector<SceneMacroValue> macros;
    std::vector<SceneParameterValue> parameters; // resolved control-page destinations
    std::string focusPartId;       // hardware/editor focus travels with the scene
    std::string pageId;            // the control page the surface should show
    Quantize launchQuantize = Quantize::bar;
    bool stopOtherClips = true;     // a scene is a state, so by default it silences what it omits
    double tempo = 0.0;             // 0 = keep the current tempo
    double morphBeats = 0.0;        // 0 = cut; continuous values may morph for up to 32 beats

    // Scene Variations, the same bookkeeping Pattern carries: A is the authored source, B/C/D
    // are generated and then editable, and the group is what makes the family traceable after
    // somebody has renamed all four.
    std::string variationGroupId;
    std::string variationLabel;         // "A" | "B" | "C" | "D"; empty on a plain scene
    std::string variationSourceSceneId;
    float variationAmount = 0.0f;
    cv::Value commandSteps;
    std::string songId;                 // made as a section of this song; gone with its last use there
};

/** Whether a scene parameter's value has a midpoint at all — the question `morphPolicyFor` in
    `CE/web/src/CE_Application/utils/snapshotModel.js` answers for panel parameters, asked here
    for a plug-in's own. A `SceneParameterValue` is a bare normalized float with no kind beside
    it, so only the caller (which can reach the parameter inventory) knows.

    Returning false is always safe: a parameter left where it was is never wrong, and a
    five-way waveform selector moved four tenths of the way to somewhere is a byte the synth
    does not recognise. So an unknown parameter is held, not nudged. */
using SceneParameterIsContinuous = std::function<bool (const std::string& targetId,
                                                       const std::string& parameterId)>;

/** A B / C / D version of a whole scene, at a given intensity.

    `makePatternVariation` does this for one pattern; what a performer wants on stage is a
    variation of the THING THEY ARE PLAYING, which is heterogeneous — clips, mixer levels, macro
    values and plug-in parameters — so "forty per cent different" has to mean something
    different per kind, and does:

      - **Clips** get the matching variation of their pattern. An existing B/C/D in the
        pattern's own variation group is reused rather than regenerated, so a scene variation
        and `createPatternVariations` agree instead of minting rival patterns; the new clips are
        appended to `clips`, since a clip is how a pattern is launched.
      - **Continuous values** — macro values, slot volume and pan — are nudged deterministically,
        seeded from the scene and the label so the same request twice is the same scene.
      - **Booleans are not touched at all.** There is no such thing as forty per cent muted. A
        mute is a decision somebody made and a variation that silently flipped it would be the
        program overruling them, which is the same rule `snapshotModel.js` states for a stepped
        parameter: a midpoint that does not exist must not be invented.
      - **Plug-in parameters** are nudged only where `isContinuous` says they have a midpoint.
        Anything it cannot classify is held.
      - **Tempo, quantization, focus and the page** are the scene's structure, not its sound,
        and are copied unchanged.

    The source scene keeps its clips; nothing is moved out from under a set that is playing.
    `out` receives the new scene, and any patterns and clips it had to mint are appended to
    `patterns` and `clips`. */
void makeSceneVariation (const Scene& source, char label, float amount,
                         std::vector<Pattern>& patterns, std::vector<Clip>& clips,
                         Scene& out,
                         const SceneParameterIsContinuous& isContinuous = {},
                         const Scene* previous = nullptr);

/** One block in the deliberately small song arranger. It sequences existing scenes for an
    integer number of bars; it does not duplicate clips or introduce a DAW-style timeline. */
struct ArrangementItem
{
    std::string itemId;
    std::string name;
    std::string sceneId;
    int bars = 4;                   // 1..128 bars before the following scene
    std::string chart;             // lyrics and chords, retaining line breaks and spacing
    cv::Value commandSteps;
    std::string rehearsalNote;
    bool useEnergy=false;int startEnergy=0,endEnergy=0,riseBars=0;
};

struct Arrangement
{
    std::vector<ArrangementItem> items;
    bool loop = false;
};

struct BackingStem
{
    std::string asset, name;
    bool isMidi() const { return txt::endsWith (asset, ".mid") || txt::endsWith (asset, ".midi"); }
    double startSeconds = 0, endSeconds = 0;
    bool loop = false;
    std::vector<std::string> trackNames, trackParts;
};

cv::Value backingStemsToVar (const std::vector<BackingStem>&);
bool readBackingStems (const cv::Value&, std::vector<BackingStem>&);

/** A row of a song: a name of its own ("Bass") for what one part plays in it. Its blocks are the
    clips that carry its trackId, at most one in each section's scene. */
struct SongTrack
{
    std::string trackId, name, partId;
    std::string kind { "notes" };       // notes | chords | drums
    // The song's first chords track leads. A notes track can go along with it: "nearest" plays the
    // chord note closest to what is written, "root" reads what is written as if the chord were C.
    std::string follow { "off" };       // off | nearest | root
    bool silent = false;                // chords: lead the others without being heard
    bool byHand = false;                // the song leaves it to whoever plays
};

struct SetlistItem
{
    std::string itemId;
    std::string name;               // song / performance name shown on stage
    std::string sceneId;            // the scene this item recalls
    std::string rackRecordId;       // optional full-rack Library capture for another song
    std::string pageId;             // CTRL49 control page recalled with the song
    std::string notes;              // what the player needs to read on stage
    double tempo = 0.0;              // 0 = the scene's or the current tempo
    int plannedSeconds = 0;          // how long the song should take on stage; 0 = not planned
    // The song's own structure: its sections, each a scene held for a number of bars. Played
    // on bar boundaries while this song is the current one; empty = the song stays on sceneId.
    Arrangement sections;
    std::vector<SongTrack> tracks;
    std::vector<BackingStem> backing;
    std::vector<ShowMidiCue> midiCues;
    std::vector<ShowOscCue> oscCues;
    int transpose = 0;
    cv::Value commandSteps;
};

struct Setlist
{
    std::vector<SetlistItem> items;
    int currentIndex = -1;          // -1 = nothing recalled yet
    int preloadAhead = 1;            // 0=off, 1=next song, 2=next two songs
    int transpose = 0;
    int playingTranspose() const
    {
        return transpose + (currentIndex >= 0 && (std::size_t) currentIndex < items.size() ? items[(std::size_t) currentIndex].transpose : 0);
    }
};

/** Per-part arpeggiator settings (§18.8.5). The arp is a mode over the shared engine, not a
    second clock: rate is in steps per beat, exactly like a lane's. */
struct ArpSettings
{
    enum class Mode { up = 0, down, upDown, downUp, order, random, chord, pattern,
                      upDownDouble, converge, diverge, pinky, thumb };

    bool enabled = false;
    Mode mode = Mode::up;
    int stepsPerBeat = 4;
    float gate = 0.5f;              // 0.05..1.0 of a step
    float swing = 0.0f;
    int octaves = 1;                // 1..4
    int repeat = 1;
    int transpose = 0;
    int inversion = 0;
    int randomPercent = 0;
    bool latch = false;             // held after release until the next fresh chord
    std::vector<int> velocityPattern;   // accents, cycled; empty = play what was played
    // The drawn melody for Mode::pattern: per step, a GRID ROW or -1 for a rest. What a
    // row means is patternSemitones' choice. Degrees (false): the row indexes the
    // pitch-sorted held chord extended across `octaves` — 0 is the lowest held note, past
    // the pool clamps to the top; the drawing re-voices with whatever chord is held.
    // Semitones (true): the row is an offset from the GROUND note (the lowest held key),
    // row 12 = the ground itself, spanning -12..+12 — the drawing transposes chromatically
    // with one finger and can hold notes the chord does not. Ignored by the walk modes.
    std::vector<int> notePattern, kindPattern; // absolute MIDI key (-1 rest), step kind (plain, accent, chord, tie)
    int rootNote = 60, accent = 20, resetBars = 0;
    std::string noteFollow = "key", octaveOrder = "up";
    std::vector<int> degreePattern;
    bool patternSemitones = false;
    bool constrainToScale = false;

    // The step lane's other rows, each cycled on its own length like the velocities (the UI
    // keeps them all the lane's length). Empty means the plain behaviour for every step.
    std::vector<int> ratchetPattern;    // 1..4 hits inside the step
    std::vector<int> tiePattern;        // 1 = hold into the next step (legato), 0 = gate
    std::vector<int> octavePattern;     // -10..+10 octaves added to the step's note(s)
    std::vector<int> chancePattern;     // 0..100 % that the step plays at all
    std::string feel = "straight";     // straight | triplet (2/3 step) | dotted (1.5 step)

    static const char* modeName (Mode mode) noexcept;
    static Mode modeFromName (const std::string& name) noexcept;
};

/** Per-part MIDI FX (§18.8.5): a defined chain before the instrument, in this order —
    transpose, scale constrain, chord generate, velocity. Not a scripting hook on the RT
    path; four named, bounded operations. */
struct MidiFxSettings
{
    // keyChords is the old "custom keys" mode, kept only so a stored name can be read and
    // turned into the key-map layer; nothing sets it any more. New shapes append, so the
    // stored numbers of the old ones never move.
    enum class ChordType { off = 0, powerFifth, triad, triadFirstInversion, seventh,
                           octaveDouble, diatonic, diatonicSeventh, keyChords,
                           minor, major7, minor7, sus2, sus4, sixth, add9, ninth,
                           diminished, augmented, halfDiminished };
    enum class ChordVoicing { close = 0, open, drop2, wide };
    enum class ResponseCurve { linear = 0, soft, hard, sCurve, custom };
    static constexpr int responseCurvePoints = 9;

    /** One chord in the module's set: the notes it plays, exactly. How the builder made it
        (root, quality, inversion, voicing, bass) rides along so it can be edited again; a
        learned chord has no quality and is just its notes. The key map, and later the pads
        and the progression, point at these by index. */
    struct SetChord
    {
        std::string name;              // the user's own label; empty = named from the notes
        std::vector<int> notes;         // absolute MIDI notes, sorted, at most maxVoices
        int root = -1;                  // builder root note, -1 for a learned chord
        std::string quality;           // builder shape name, empty for a learned chord
        int inversion = 0;
        std::string voicing = "close";
        bool bass = false;
    };

    /** A key of the key-map layer: pressing `key` plays chord `chord` of the set. */
    struct KeyMapping
    {
        int key = 60;
        int chord = 0;
    };

    static constexpr int maxSetChords = 32;

    std::vector<int> drumNotes; // source index to destination, missing entries pass through
    int transpose = 0;              // semitones or scale steps, -48..48
    std::string transposeMode = "chromatic"; // chromatic | diatonic
    bool constrainToScale = false;
    std::string scaleFold = "snap"; // what constraining does to a note outside the scale:
                                     // snap = move it to the nearest scale note, drop = silence it
    int scaleRoot = 0;              // 0..11, C..B
    std::string scaleType = "major";
    // Take the scale from the part's song key (RackPart::keyRoot/keyScale) instead of this
    // module's own. On for a module added now; a module from before the song key keeps the
    // scale it had (midiFxFromVar reads a missing field as false).
    bool followSongKey = false;
    // The Chords module: one set of chords and the layers that trigger them. A layer has its
    // own on/off so switching it off keeps what it was set to.
    //   Follow key — every key plays `chord` built on itself (the old chorder), inside
    //                chordFollowLow..High; outside the range keys pass through plain.
    //   Key map    — a mapped key plays its set chord exactly, and wins over everything.
    //   Pads       — pad N of bank B plays set chord padMap[B*8+N], hit from the app or from
    //                a CTRL49 pad that has nothing else to do on a control page.
    //   Progression— keys in its range play the progression's chords in order: each press
    //                the next one, or the sustain pedal steps and the keys play the current.
    //                It wins over following.
    ChordType chord = ChordType::off;   // the follow shape; off = following plays nothing extra
    bool chordFollow = true;            // the layer's light: off keeps the shape but mutes it
    int chordFollowLow = 0;
    int chordFollowHigh = 127;
    int chordInversion = 0;         // 0 = root position, then rotate bottom voices upward
    ChordVoicing chordVoicing = ChordVoicing::close;
    bool chordVoiceLeading = false; // choose the nearest inversion/octave to the last chord
    bool chordBass = false;         // follow: add the chord's root an octave below
    int chordTopAccent = 0;         // 0..40, velocity added to the top voice of any chord
    bool chordKeyMap = false;
    std::vector<SetChord> chordSet;
    std::vector<KeyMapping> keyMap;
    bool chordPads = false;
    std::vector<int> padMap;            // maxPads set-chord indexes, -1 = an empty pad
    bool chordProgression = false;
    std::vector<int> progression;       // set-chord indexes in playing order
    std::string progressionAdvance = "key";   // "key": each press plays the next step
                                               // "pedal": the sustain pedal steps instead
    int progressionLow = 0;
    int progressionHigh = 59;           // below middle C: the left hand steps, the right is free
    static constexpr int maxPads = 32;          // 8 pads x 4 banks, the CTRL49's own banks
    static constexpr int maxProgression = 32;
    int velocityFixed = 0;          // 0 = keep played velocity, else 1..127
    float velocityScale = 1.0f;     // 0.1..2.0 applied before the fixed override

    // Velocity / Expression Designer. The input window is the measured useful range of the
    // named controller; the output window is the range this instrument responds to well.
    // Nine evenly spaced Y points make a custom response curve without putting arbitrary
    // scripts on the real-time path. Empty custom arrays read as an identity line.
    std::string responseProfileName;  // e.g. "CTRL49 studio"; identity/documentation only
    ResponseCurve velocityCurve = ResponseCurve::linear;
    int velocityInputMin = 1;
    int velocityInputMax = 127;
    int velocityOutputMin = 1;
    int velocityOutputMax = 127;
    std::vector<int> velocityCurveValues;

    bool expressionEnabled = false;
    std::string expressionSource = "cc";  // cc | channel pressure | poly aftertouch
    int expressionCc = 11;
    ResponseCurve expressionCurve = ResponseCurve::linear;
    int expressionInputMin = 0;
    int expressionInputMax = 127;
    int expressionOutputMin = 0;
    int expressionOutputMax = 127;
    std::vector<int> expressionCurveValues;

    /** The set chord that plays exactly `notes` (sorted, capped at six), added when none
        does. -1 when the set is full. */
    int findOrAddSetChord (std::vector<int> notes);
    /** Points `key` at set chord `chordIndex`, replacing what it pointed at; -1 unmaps it. */
    void mapKey (int key, int chordIndex);
    /** Removes set chord `index`: keys, pads and progression steps that played it let go of
        it, and everything pointing further along is renumbered. */
    void removeSetChord (int index);
    /** The one-field meaning `chord` had before the layers: "off" switches following off,
        "custom keys" means the key map alone, any shape means following with that shape.
        What the part-level setter and old saves still speak. */
    void applyLegacyChord (ChordType type);

    /** A chord's name from its notes — "Cm7", "F/C", or the note names when it is no chord
        we know. ASCII (b and #), because the CTRL49 screen is. chordBuilder.js is the
        browser's copy and names the same notes the same way. */
    static std::string chordNameOf (const std::vector<int>& notes);
    /** The root of that chord, 0 (C) to 11; the lowest note's when it is no chord we know. */
    static int chordRootOf (const std::vector<int>& notes);
    /** The set chord's own label, else the name of its notes. */
    std::string setChordName (int index) const;

    static const char* chordTypeName (ChordType type) noexcept;
    static ChordType chordTypeFromName (const std::string& name) noexcept;
    static const char* chordVoicingName (ChordVoicing voicing) noexcept;
    static ChordVoicing chordVoicingFromName (const std::string& name) noexcept;
    static const char* responseCurveName (ResponseCurve curve) noexcept;
    static ResponseCurve responseCurveFromName (const std::string& name) noexcept;
};

/** What the later MIDI note modules need, all in one block for the same reason MidiFxSettings
    is one: a slot carries one settings object per family, and a struct per module would mean
    separate fields on every slot, separate serializers, and more things to forget.

    EVERY TIME HERE IS IN BEATS, not milliseconds. The obvious alternative needs a sample rate
    this layer does not have, and would make a strum that is right at 90bpm wrong at 160 —
    while beats put every module on the same grid the arpeggiator and the pattern lanes already
    share, which is the one timing authority the baseline insists on. */
struct NoteModuleSettings
{
    enum class StrumPattern { ascending = 0, descending, alternate,
                              outsideIn, insideOut, random, byVelocity };

    /** One named articulation selected by an incoming trigger note. The output channel is
        zero when the message should follow the trigger channel; bank values are -1 when that
        half of bank select is intentionally omitted. */
    struct Articulation
    {
        std::string articulationId;
        std::string name { "Articulation" };
        int triggerNote = 24;
        int triggerChannel = 0;       // 0 = the part's input channel (or any when the part is omni)
        std::string type { "keyswitch" }; // keyswitch | program change | cc
        int outputChannel = 0;        // 0 = same as the incoming trigger
        int keyswitchNote = 24;
        int keyswitchVelocity = 100;
        int program = 0;              // MIDI value 0..127 (shown as 1..128 in the editor)
        int bankMsb = -1;             // -1 = do not send CC 0
        int bankLsb = -1;             // -1 = do not send CC 32
        int controller = 0;
        int controllerValue = 127;
    };

    // EVERY DEFAULT HERE IS TRANSPARENT, which is a rule this file already had and these
    // modules nearly broke: an inserted module must not change the sound by existing. So a
    // fresh echo repeats nothing, a fresh strum spreads nothing, a fresh latch latches
    // nothing. They change the sound when you set them up, which is when you meant to.

    // Echo: each note repeats, quieter each time, optionally climbing. 0 repeats = off.
    int echoRepeats = 0;             // 0..8 repeats after the original
    double echoStepBeats = 0.5;      // 1/32 note .. 4 beats
    float echoFeedback = 0.7f;       // velocity multiplier per repeat, 0.1..1
    int echoTranspose = 0;           // semitones (or scale steps) added per repeat, -12..12
    std::string echoFeel = "straight";  // straight | dotted (1.5 x) | triplet (2/3 x)
    bool echoScaleClimb = false;     // climb in steps of the part's scale, not semitones
    bool echoShorter = false;        // each repeat three quarters as long as the one before
    int echoFloor = 1;               // repeats stop getting quieter at this velocity, 1..127

    // Strum: a chord spread in pitch order. 0 = off, and off means the collection window is
    // skipped too — a strum of nothing must not cost the latency of one.
    double strumBeats = 0.0;         // total spread, 0 .. one beat
    bool strumDown = false;          // legacy session/command compatibility
    StrumPattern strumPattern = StrumPattern::ascending;
    float strumCurve = 0.0f;         // -1 slow start, 0 even, +1 quick start
    int strumVelocityRamp = 0;       // velocity change from first to last note, -64..64
    bool strumGuitar = false;        // re-voice each chord onto six strings before strumming
    bool strumHarderFaster = false;  // a hard hit strums tighter, a soft one spreads out
    int strumRepeatPerBeat = 0;      // 0 = off, else re-strum the held chord 2, 3 or 4 times a beat

    // Humanize: bounded jitter. Notes move LATER only — earlier would need the future.
    double humanizeTimingBeats = 0.0;
    int humanizeVelocity = 0;        // +/- this much, 0..64
    int humanizeGatePercent = 0;     // +/- percentage of the played duration, 0..100
    bool humanizePreserveChords = false; // simultaneous notes share one timing offset
    bool humanizeProtectBeats = false;   // whole-beat attacks remain on the grid
    double humanizeLayBackBeats = 0.0;   // a steady late feel on every note, 0..0.125 beat
    float humanizeSwing = 0.0f;          // 0..0.75: how far the off-beat of the swing grid moves late
    double humanizeSwingGrid = 0.25;     // 0.5 = swung eighths, 0.25 = swung sixteenths
    int humanizeAccent = 0;              // velocity added to notes on the beat, 0..40
    bool humanizeFreeze = false;         // the same notes in the same places vary the same way
    int humanizeSeed = 1;                // which frozen roll, 1..9999

    // Chance: the probability a note passes at all. 1 = everything does.
    float chance = 1.0f;
    bool chanceKeepDownbeats = false;   // a note on a whole beat always passes
    bool chanceSoftFirst = false;       // soft notes are likelier to drop than loud ones

    // Length: a fixed note length, or hold each note until the next arrives. 0 and no legato
    // leaves the length you played alone.
    double lengthBeats = 0.0;
    bool legato = false;
    // With a length: "fixed" plays every note exactly that long, "at most" cuts notes held
    // longer and leaves shorter ones alone, "at least" stretches short taps and leaves longer
    // notes alone. (A percentage of the played length cannot shorten a note live: its length
    // is only known when the key comes up.)
    std::string lengthMode = "fixed";  // fixed | at most | at least

    // Latch: the only module that cannot be transparent by doing its job, so it has a switch
    // of its own and starts off.
    bool latchOn = false;
    std::string latchMode = "replace"; // replace: a new phrase replaces what is held
                                        // add: new notes join it
                                        // toggle: a held note played again lets go of it
    bool latchPedalRelease = false;     // the sustain pedal lets go of everything held

    // MPE transformer: one chosen expression stream enters, one leaves. MPE uses the
    // standard member-channel axes (bend, CC74 timbre, channel pressure); non-MPE formats
    // make the lossy poly-to-mono choice explicit through mpeCollapse.
    bool mpeEnabled = false;
    std::string mpeInput = "mpe";              // mpe | poly aftertouch | channel pressure | cc
    std::string mpeOutput = "poly aftertouch";
    std::string mpeInputAxis = "pressure";     // pressure | timbre | pitch bend
    std::string mpeOutputAxis = "pressure";
    int mpeInputCc = 74;
    int mpeOutputCc = 74;
    int mpeOutputChannel = 1;                   // base/manager channel
    int mpeMemberFirst = 2;
    int mpeMemberLast = 16;
    std::string mpeCollapse = "latest";        // latest | highest | average

    // Articulation manager. It is represented beside the other MIDI modules in the document,
    // but runs as a control stage around the note chain: triggers are consumed before the zone
    // and generated messages bypass transpose/chord/scale processors on their way out.
    bool articulationEnabled = false;
    std::string articulationMapName;
    std::vector<Articulation> articulations;

    static const char* strumPatternName (StrumPattern pattern) noexcept;
    static StrumPattern strumPatternFromName (const std::string& name) noexcept;
};

// One insert in a part's MIDI chain (the Stage 8 decoupling). The event chain used to be
// welded to the part — zone filter, then transpose, scale, chorder and velocity in that
// fixed order, then exactly one arpeggiator — so chord-before-arp was a decision the code
// had made for every rig ever built. A chain of slots hands that decision back: modules in
// any order, several of a kind, each bypassable, exactly as the audio inserts already work.
//
// A slot carries BOTH settings blocks and uses the one its type needs; the note-shaping
// types are configurations of the same proven MidiFxChain (transpose sets only transpose,
// chord only the chorder), which is why every module inherits its note-off bookkeeping
// instead of re-implementing the invariant per type.
struct MidiSlot
{
    std::string slotId;
    /** "arp" | "key" | "chord" | "velocity" | "fx" (the combined legacy block, which is what
        a pre-chain session migrates into) | "echo" | "strum" | "humanize" | "chance" |
        "length" | "latch" | "mpe" | "articulation". "transpose" and "scale" read as "key". */
    std::string type { "arp" };
    bool bypassed = false;
    /** How much of its effect the module applies, 0..1: strum spread, the humanize amounts,
        the echo repeats, how much chance thins. Scaled where the chain is built, so the
        settings keep their values; a control-page knob rides it as "@amount:<slotId>". */
    float amount = 1.0f;
    static bool hasAmount (const std::string& type)
    {
        return type == "strum" || type == "humanize" || type == "echo" || type == "chance";
    }
    ArpSettings arp;
    MidiFxSettings fx;
    NoteModuleSettings mod;

    /** The module kinds this build understands, in the order the UI offers them. */
    bool hasControllerEditor() const { return type != "fx"; }
    bool usesArpEngine() const { return type == "arp" || type == "sequencer"; }
    static std::vector<std::string> types();
    /** A slot of `type` with its settings defaulted so it is audibly transparent until
        configured — an inserted module must never change the sound by existing. */
    static MidiSlot audition(const std::string& type,const std::string& slotId);
    static MidiSlot create (const std::string& type, const std::string& slotId);
    /** True for the modules whose settings are `mod` (echo, strum, humanize, chance, length,
        latch, mpe, articulation). */
    static bool isNoteModule (const std::string& type);
    /** Old names still say what they mean: "transpose" and "scale" are the Key module now. */
    static std::string canonicalType (const std::string& type)
    {
        return type == "transpose" || type == "scale" ? std::string ("key") : type;
    }
};

/** The two slots a pre-chain part's welded settings describe, in the order the old code
    ran them. Public because the migration is a fact worth testing directly. */
std::vector<MidiSlot> migrateLegacyEventChain (const MidiFxSettings& fx, const ArpSettings& arp);

/** The chain with every module that follows the song key reading this scale and root. Done
    where the chain reaches the engine, so the stored modules keep what they had of their own. */
std::vector<MidiSlot> withSongKey (std::vector<MidiSlot> chain, const std::string& scaleType, int root);
cv::Value noteModuleToVar (const NoteModuleSettings& settings);
void noteModuleFromVar (const cv::Value& stored, NoteModuleSettings& out);

cv::Value midiSlotToVar (const MidiSlot& slot);
void midiSlotFromVar (const cv::Value& stored, MidiSlot& out);

/** Transport defaults saved with the Performance (§18.8.12). */
struct TransportSettings
{
    double tempo = 120.0;
    int timeSignatureNumerator = 4;
    int timeSignatureDenominator = 4;
    bool externalClock = false;
    Quantize defaultQuantize = Quantize::bar;
};

// -- scales, shared by the MIDI FX chain and the arp -----------------------------------------

/** The scale names this build understands; the first is always "chromatic". */
std::vector<std::string> scaleNames();

/** The pitch classes of `scaleType` rooted at `root` (0..11), as a 12-bit mask. An unknown
    name is chromatic — a wrong name must not silently mute a keyboard. */
std::uint16_t scaleMask (const std::string& scaleType, int root) noexcept;

/** Moves `note` to the nearest member of the mask (ties resolve upward); chromatic returns
    the note unchanged. */
int constrainNoteToScale (int note, std::uint16_t mask) noexcept;

/** The classic Bjorklund distribution: `pulses` hits spread as evenly as possible over
    `steps`, rotated. Returns a bool per step. */
std::vector<bool> euclideanPattern (int steps, int pulses, int rotation);

// -- serialization ---------------------------------------------------------------------------

cv::Value patternToVar (const Pattern& pattern);
bool patternFromVar (const cv::Value& stored, Pattern& out);

cv::Value grooveTemplateToVar (const GrooveTemplate& groove);
bool grooveTemplateFromVar (const cv::Value& stored, GrooveTemplate& out);

cv::Value gestureShapeToVar (const GestureShape& shape);
bool gestureShapeFromVar (const cv::Value& stored, GestureShape& out);

cv::Value clipToVar (const Clip& clip);
bool clipFromVar (const cv::Value& stored, Clip& out);

cv::Value sceneToVar (const Scene& scene);
bool sceneFromVar (const cv::Value& stored, Scene& out);

cv::Value setlistToVar (const Setlist& setlist);
bool setlistFromVar (const cv::Value& stored, Setlist& out);

cv::Value arrangementToVar (const Arrangement& arrangement);
bool arrangementFromVar (const cv::Value& stored, Arrangement& out);

cv::Value arpToVar (const ArpSettings& arp);
void arpFromVar (const cv::Value& stored, ArpSettings& out);

cv::Value midiFxToVar (const MidiFxSettings& fx);
void midiFxFromVar (const cv::Value& stored, MidiFxSettings& out);

cv::Value transportSettingsToVar (const TransportSettings& settings);
void transportSettingsFromVar (const cv::Value& stored, TransportSettings& out);

} // namespace conspire::perf
