#pragma once
#include "PerfSupport.h"
#include "TimedParameterBlock.h"

#include <cr/PatternModel.h>

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// CompiledPattern — the real-time half of the Stage 6 event engine (baseline §18.8.4).
//
// The editable model (PatternModel.h) is convenient for people and hostile to an audio
// thread: strings, arrays that grow, conditions expressed as intent. This is what the
// scheduler actually reads — flat vectors of plain structs, everything pre-resolved, sorted
// by musical position, allocated once on the message thread and thereafter read-only.
//
// WHAT THE COMPILER DECIDES, so the audio thread never has to:
//   ties        fold into the previous event's duration
//   ratchets    expand into that many shorter events
//   microtiming and swing are already in the event's ppq
//   targets     are already an index (a part slot, a parameter-target row) — no string lookup
//
// WHAT STAYS FOR PLAYBACK, because it depends on which loop we are in:
//   probability and conditions, rolled from the pattern's seed with the loop index — so the
//   same seed reproduces the same performance (§18.8.13) rather than being merely random.
//
// POLYMETER IS FREE HERE. Each lane keeps its own loop length and wraps independently; a
// 7-step lane against a 16-step lane is not a special case, it is two lanes with different
// lengthPpq.

namespace conspire::perf
{

enum class CompiledEventType : std::uint8_t
{
    note = 0,     // data1 = note, data2 = velocity, durationPpq = how long it holds
    pitchBend,
    controller,   // data1 = cc number, data2 = value
    parameter,    // targetIndex + value: leaves through the parameter FIFO, not MIDI
};

struct CompiledEvent
{
    double ppq = 0.0;             // position inside the lane's own loop
    double durationPpq = 0.0;     // notes only
    CompiledEventType type = CompiledEventType::note;
    std::uint8_t channel = 1;
    std::uint8_t data1 = 60;
    std::uint8_t data2 = 100;
    int sourceStep=-1;
    int portamento = -1; // -1 leaves CC65 alone; positive is the incoming slide time
    int minimumEnergy = -100;
    float value = 0.0f;           // parameter events
    std::uint8_t probability = 100;
    std::uint8_t conditionEvery = 1;
    std::uint8_t conditionOffset = 0;
    std::uint32_t seed = 1;        // per-event, already mixed with the pattern's seed
};

struct CompiledLane
{
    LaneType type = LaneType::note;
    double lengthPpq = 4.0;
    int stepCount = 16;           // kept so capture can snap a played note to this lane's grid
    int stepsPerBeat = 4;
    std::shared_ptr<std::atomic<uint64_t>> erased;
    std::shared_ptr<std::atomic<bool>> liveMuted;
    bool isMuted()const {return muted || (liveMuted && liveMuted->load(std::memory_order_relaxed));}
    int chokeGroup=0;
    int pitch=36, channel=1;
    std::array<float,64> repeatNudge{};float swing=0;
    int gatePart=-1;double advanceMs=0;
    bool duckPads=true,lineLatch=false,ownSteering=true,lineDiatonic=false,minorScale=false;int scaleRoot=0;int sourceLow=0,sourceHigh=127,sourceChannel=0;
    int follow = 0, lineRoot = 60;
    std::vector<int> duckTargets,duckLevels;
    bool duckNotes=false;int duckStrength=0,duckReleaseMs=0;
    int duckAttackMs=1,duckHoldMs=0,drumLevel=100;
    int duckPart = -1, duckDepth = 0, duckRelease = 1;
    bool muted = false;
    bool glide = false;
    int lockTriggerIndex = -1;    // use the visible lane's probability roll
    int partIndex = -1;           // resolved rack slot for MIDI lanes; -1 = unresolved
    int targetIndex = -1;         // resolved row in CompiledSong::parameterTargets; -1 = unresolved
    std::vector<CompiledEvent> events;   // sorted by ppq
};

/** One chord of a chords block, on the grid it was written on: which notes it has, and its root. */
struct CompiledChord
{
    double ppq = 0.0;
    std::uint16_t classes = 0;    // bit 0 = C
    int root = 0;                 // 0 = C
};

/** What a clip's track is to its song: whose song, whether it leads, whether it follows. */
struct SongRole
{
    enum class Follow : std::uint8_t { off = 0, nearest, root };
    int song = -1;                // -1 = the clip belongs to no song
    bool leads = false, silent = false;
    Follow follow = Follow::off;
    std::shared_ptr<std::atomic<bool>> byHand;   // set while it plays: the song leaves the track out
};

/** A written note as it sounds over `chord`. nearest: the closest note of the chord, the lower of
    two. root: written as if the chord were C, so C is its root, E its third and G its fifth. */
int followedNote (int note, SongRole::Follow follow, const CompiledChord& chord) noexcept;

struct CompiledPattern
{
    std::vector<CompiledChord> chords;   // its first chord lane, for the tracks that follow it
    double chordsLengthPpq = 0.0;
    std::shared_ptr<std::atomic<int>> energy;
    std::string patternId;
    double lengthPpq = 4.0;       // the longest lane: what "one loop of this clip" means
    std::vector<CompiledLane> lanes;
    std::vector<cv::Value> energyPreviews;
};

struct CompiledClip
{
    enum class FollowAction : std::uint8_t { none = 0, clip, next, random, stop };

    std::string clipId;
    int patternIndex = -1;        // -1 = the clip names a pattern that is gone
    int fillPatternIndex = -1;    // related pattern rendered only while the fill is held
    Quantize launchQuantize = Quantize::bar;
    bool loop = true;
    int followClipIndex = -1;
    int followAfterLoops = 0;
    FollowAction followAction = FollowAction::none;
    std::uint32_t followSeed = 1;
    SongRole role;
    bool bypassMidiFx = false;     // rendered/frozen events join after the part's MIDI chain
};

/** One resolved automation destination. The strings stay here for the message thread to read
    back when it drains events; the audio thread only ever handles the index. */
struct CompiledParameterTarget
{
    // Scope and range for step-effect lanes. Ordinary automation retains its value.

    std::string targetId;
    std::string parameterId;
    bool relative=false, restore=false;float range=.3f;
    std::shared_ptr<TimedParameterBlock> timed;
    int parameter=-1;
    float base=0;
    std::shared_ptr<std::atomic<float>> mirror,playBase;
    void schedule(int offset,float value)const noexcept
    {
        if(!timed)return;
        float start=base;
        if(playBase && mirror)
        {
            start=playBase->load(std::memory_order_relaxed);
            if(start<0){start=mirror->load(std::memory_order_relaxed);playBase->store(start,std::memory_order_relaxed);}
        }
        timed->append(parameter,offset,relative?clampTo(0.f,1.f,start+(2*value-1)*range):value);
    }
};

/** Everything the scheduler needs for one Performance, built as a unit so a swap is atomic.
    Immutable once published: the compiler builds a new one and hands the pointer over. */
struct CompiledSong
{
    std::vector<CompiledPattern> patterns;
    std::vector<std::pair<int,int>> noteDucks;
    std::vector<CompiledClip> clips;
    std::vector<CompiledParameterTarget> parameterTargets;

    int indexOfClip (const std::string& clipId) const
    {
        for (size_t i = 0; i < clips.size(); ++i)
            if (clips[i].clipId == clipId)
                return (int) i;
        return -1;
    }

    int indexOfPattern (const std::string& patternId) const
    {
        for (size_t i = 0; i < patterns.size(); ++i)
            if (patterns[i].patternId == patternId)
                return (int) i;
        return -1;
    }
};

/** How the compiler turns document ids into the indices the audio thread uses. Both run on
    the message thread, during compilation only. */
struct CompileContext
{
    /** Rack slot for a partId, or -1 when the part is gone. */
    std::function<int (const std::string&)> partIndexFor;
    /** True when (targetId, parameterId) resolves right now AND still carries the class the
        lane was authored against — the Stage 2 honesty rule, applied to automation
        (§18.8.7): an unresolved lane is marked, never retargeted by name. */
    std::function<bool (const std::string& targetId, const std::string& parameterId,
                        const std::string& expectedCeId)> parameterResolves;
    /** What the track a clip stands on is to its song. */
    std::function<SongRole (const std::string& trackId)> songRoleFor;
};

/** Compiles patterns and clips into the real-time form. Never called from the audio thread. */
std::unique_ptr<CompiledSong> compileSong (const std::vector<Pattern>& patterns,
                                           const std::vector<Clip>& clips,
                                           const CompileContext& context);

/** The deterministic roll behind probability and conditions: pure, seeded, and stable across
    runs and machines, so "seed 42" is a performance you can rehearse. */
inline std::uint32_t deterministicRoll (std::uint32_t seed, int loopIndex, int salt) noexcept
{
    // A small integer hash (Wang/Jenkins style): cheap, allocation-free, well distributed.
    std::uint32_t h = seed ^ (std::uint32_t) (loopIndex * 0x9e3779b9) ^ (std::uint32_t) (salt * 0x85ebca6b);
    h ^= h >> 16; h *= 0x7feb352d;
    h ^= h >> 15; h *= 0x846ca68b;
    h ^= h >> 16;
    return h;
}

/** True when an event with this probability and condition plays on `loopIndex`. */
inline bool eventPlaysOnLoop (const CompiledEvent& event, int loopIndex, int salt) noexcept
{
    if (event.conditionEvery > 1)
    {
        const auto every = (int) event.conditionEvery;
        const auto offset = (int) event.conditionOffset % every;
        if (((loopIndex % every) + every) % every != offset)
            return false;
    }

    if (event.probability >= 100)
        return true;
    if (event.probability == 0)
        return false;

    return (deterministicRoll (event.seed, loopIndex, salt) % 100u) < (std::uint32_t) event.probability;
}

} // namespace conspire::perf
