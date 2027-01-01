// cr/RackModel.h — HoSTage's saved and edited rack: Performance → parts, insert chains, sends,
// returns, buses, the master, layer groups, macros, control pages and canvas positions.
//
// This is the document side of the rack; RackHost owns one and keeps the audio engine matched
// to it. Its JSON is the one the old rack wrote, key for key and in the same order, so the page
// reads it unchanged.
//
// Every struct and field is the old one's, with standard types: the performance system
// (PatternModel.h: transport, grooves, gesture shapes, patterns, clips, scenes, setlist,
// arrangement), the modulation sources, the takes, the microtuning table, the audition and
// failover settings and each part's MIDI event chain are typed. cv::Value stands only where the
// old field was a free-form value, and for the keyboard screen's layout (ControlPage::screenLayout),
// whose widgets are the surface's (Ctrl49ScreenLayout.h, HoSTage's side), read and written
// there.
//
// Identity rules: a partId (effectId, busId, returnId, pageId...) is minted once and never
// changes; reordering reorders the list, not the identities. pluginCeId is the catalogue's
// class identity; an empty one is an empty or unresolved slot, whose state blob is kept for
// repair, never deleted.

#pragma once

#include "ChannelStrip.h"
#include "MasterEq.h"
#include "MidiFilter.h"
#include "Microtuning.h"
#include "PatternModel.h"
#include "SysexHandshake.h"

#include <cv/Value.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace cr
{
namespace perf = conspire::perf;
namespace handshake = conspire::handshake;

/** A fresh identity: a random (version 4) UUID, lower-case and dashed. */
std::string makeId();

/** The digest written beside a state blob, empty for an empty blob: 64-bit FNV-1a of the text in
    hex, "-", the length (SessionRecovery::hashState's, so the service and the rack agree). A blob
    that no longer matches its digest is reported rather than handed to a plug-in as if it were
    sound. A session saved by the old build carries another digest and reads as changed once. */
std::string stateHash (const std::string& base64State);
/** True when `storedHash` is empty (written before digests existed: "unchecked") or matches. */
bool stateHashMatches (const std::string& base64State, const std::string& storedHash);

struct EffectSlot
{
    std::string effectId;
    std::string pluginCeId;
    std::string pluginModulePath;
    std::string pluginName;
    std::string pluginVendor;
    std::string stateBlobBase64;
    std::string stateBlobHash;
    bool bypassed = false;
    bool failSilent = false;
    bool laneB = false;
    float mix = 1.0f;
};

/** A group bus: parts routed here go here and nowhere else; the bus feeds the master or
    another bus. Cycles are refused where they are made. */
struct BusChain
{
    std::string busId;
    std::string name;
    std::vector<EffectSlot> effects;
    float level = 1.0f;               // linear, 0..2
    std::string destinationBusId;     // empty = the master chain
    bool mute = false, solo = false;
};

/** A shared return: parts SEND a copy here by level and still reach the master themselves. */
struct ReturnChain
{
    std::string returnId;
    std::string name;
    std::vector<EffectSlot> effects;
    float level = 1.0f;               // linear, 0..2
    int outputPair = 0;
    int feedbackNotchHz = 0;
    bool mute = false, solo = false;
};

struct PartSend
{
    std::string returnId;
    float level = 0.0f;               // linear, 0..2
    bool preFader = false;
    float pan = 0.0f;
};

/** One extra stereo pair of a multi-output instrument (pair k is channels 2k, 2k+1); pair 0
    is the part's main pair, which takes the inserts and the fader, so it is never listed. */
struct ExtraOut
{
    int pairIndex = 1;
    float gain = 1.0f;                // linear, 0..2
    std::string destinationBusId;
    float pan = 0, sendLevel = 0;
    std::string sendReturn, label;
};

struct RackPart
{
    std::string partId;
    int outputPair = 0;               // 0 = the main pair, the only one through the master chain
    std::string pluginCeId;           // empty = empty/unresolved part
    std::string pluginModulePath;
    std::string pluginName;           // display cache; never identity
    std::string pluginVendor;
    std::string stateBlobBase64;
    std::string stateBlobHash;
    std::vector<EffectSlot> effects;  // serial inserts, pre-fader (lane A, or B when laneB)
    std::vector<PartSend> sends;
    std::vector<ExtraOut> extraOuts;
    PartMidiRules midi;
    perf::MidiFxSettings midiFx;      // legacy mirrors of the chain's first slot of each family
    perf::ArpSettings arp;
    /** The part's MIDI event chain, in order (perf::MidiSlot). A part read from a session
        before the chain becomes the two slots its midiFx and arp describe. */
    std::vector<perf::MidiSlot> midiChain;
    int keyRoot = 0;                  // 0..11, C..B
    std::string keyScale { "major" };
    bool enabled = true;
    bool mute = false;
    bool solo = false;                // a live mix choice: never saved
    std::string duckSourcePartId;
    float duckDepthDb = 12.f;
    float insertBlend = 0.5f;         // lane B's share when any insert is on lane B
    float volume = 1.0f;              // linear, 0..2
    float pan = 0.0f;                 // -1..+1
    bool editorOpen = false;
    std::string lastPresetRecordId;
    std::string lastPresetName;
    std::string morphRecordIdA, morphNameA, morphRecordIdB, morphNameB;
    float morphAmount = 0.0f;
    bool hasMorph() const { return ! morphRecordIdB.empty(); }
    bool microtuningEnabled = false;

    std::string destinationBusId;     // empty = the master path
    std::string midiSourcePartId;     // empty = the keyboard; else that part's chain output
    /** A software part's plug-in MIDI output (empty = off): only the MIDI the plug-in itself
        sends goes to this port, its channels and system exclusive as it sent them. */
    std::string pluginMidiOutputId, pluginMidiOutputName;

    bool liveInput = false;
    float inputTrimDb = 0.0f;
    ChannelStripSettings channelStrip;
    bool hardware = false;
    std::string midiOutputId;
    std::string midiOutputName;
    std::string midiConnection;
    int midiOutChannel = 1;           // 1..16
    std::string inputConnection;
    int audioReturnChannel = -1;      // first input channel of the managed return; -1 = none
    bool audioReturnStereo = true;
    int programBank = -1;             // -1 = never send bank select
    int programNumber = -1;           // -1 = never send program change
    cv::Value profileControlValues;
    std::string panelName, panelDocument, panelProfileName, panelProfileDocument;
    std::string deviceProfileId;
    std::string hardwarePatchBase64;
    std::string hardwarePatchName;
    std::string hardwareRestore { "ask" };   // "ask" | "always" | "never"
    /** How the synth answers the system-exclusive it is sent: "auto" until somebody says
        otherwise, which waits only for a synth its port name gives away. */
    handshake::Setting hardwareHandshake;
};

struct ControlBinding
{
    std::string partId;
    std::string pluginCeId;
    std::string parameterId;          // the plug-in's own stable id, never a display name
    std::string label;
    float rangeMin = 0.0f;
    float rangeMax = 1.0f;
    bool inverted = false;
    bool bipolar = false;
    bool toggle = false;
    int steps = 0;                    // >= 2: N evenly spaced positions

    bool isEmpty() const { return parameterId.empty(); }

    bool sameFaderMapping (const ControlBinding& other) const
    {
        return partId == other.partId && pluginCeId == other.pluginCeId && parameterId == other.parameterId
            && rangeMin == other.rangeMin && rangeMax == other.rangeMax
            && inverted == other.inverted && steps == other.steps;
    }

    bool stepped() const noexcept { return steps >= 2; }

    /** A 0..1 control position snapped to this binding's steps (unchanged when smooth). */
    float snap (float position) const noexcept
    {
        if (! stepped()) return position;
        const auto last = (float) (steps - 1);
        return std::round (std::clamp (position, 0.0f, 1.0f) * last) / last;
    }

    /** The position `detents` steps away from `position`, clamped to the ends. */
    float stepBy (float position, int detents) const noexcept
    {
        const auto last = steps - 1;
        const auto index = std::clamp ((int) std::lround (std::clamp (position, 0.0f, 1.0f) * (float) last) + detents, 0, last);
        return (float) index / (float) last;
    }
};

struct ControlSlot
{
    std::string slotId;
    ControlBinding binding;
    std::string kind { "encoder" };   // "encoder" | "fader" | "pad" | "button" | "switch"
    int index = -1;
    int midiCc = -1;
    int midiChannel = 0;
    int midiNote = -1;
    bool midiPickup = false;
    bool midiRelative = false;
    int midiRelativeFormat = 0;
    bool latched = false;
    int layer = 0;
    int colour = -1;
    cv::Value commandSteps;
};

int padLayerColour (int layer);

struct ControlPage
{
    std::string pageId;
    std::string name;
    std::vector<ControlSlot> slots;
    bool fromTouches = false;
    bool generated = false;
    std::string generatedForPartId;
    std::string presetRecordId;
    std::string presetName;
    cv::Value panelLayout, panelBindings;
    bool envelopeLayout = false;
    cv::Value screenLayout;           // the keyboard screen's widgets, carried as saved

    static ControlPage create (const std::string& name, int numSlots = 8);

    ControlSlot* findSlot (const std::string& slotId);
    const ControlSlot* findSlot (const std::string& slotId) const;
    ControlSlot* findSurfaceSlot (const std::string& kind, int index, int layer = 0);
    const ControlSlot* findSurfaceSlot (const std::string& kind, int index, int layer = 0) const;

    struct PadLayers { int count = 1; int active = 0; };
    std::map<int, PadLayers> padLayers;
    static constexpr int maxPadLayers = 4;
    int padLayerCount (int padIndex) const;
    int activePadLayer (int padIndex) const;
    void setPadLayerCount (int padIndex, int count);
    bool setActivePadLayer (int padIndex, int layer);
    int cyclePadLayer (int padIndex);

    struct FaderLayers { int count = 1; int active = 0; };
    FaderLayers faderLayers;
    void setFaderLayerCount (int count);
    bool setActiveFaderLayer (int layer);
    int stepFaderLayer (int delta);

    bool isLive (const ControlSlot& slot) const;
    static constexpr int maxSlots = 256;
};

struct Macro
{
    std::string macroId;
    std::string name;
    float value = 0.0f;
    std::vector<ControlBinding> targets;   // partId holds any target id
};

/** One modulation-matrix cable. `baseValue` is stored with the route: the destination may hold
    a modulated value, and removing the last cable must still recover what the player set. */
struct ModulationRoute
{
    std::string routeId;
    std::string sourceType;       // velocity, modWheel, expression, channelPressure, polyAftertouch,
                                  // pitchBend, midiCc, macro, lfo, envelope, mseg, random
    std::string sourceId;         // macro or generator id
    int sourceChannel = 0;        // 0 = omni, otherwise MIDI channel 1..16
    int sourceNumber = 0;         // CC number for midiCc
    std::string targetId;
    std::string targetCeId;       // class identity captured when the cable is made
    std::string parameterId;
    float amount = 0.25f;         // bipolar modulation depth, -1..1
    float baseValue = 0.0f;       // unmodulated normalized destination value, 0..1
    bool enabled = true;
};

/** One direct hardware destination of a MIDI LFO (a MIDI port, not a host parameter). SysEx
    templates are hex bytes with F0 and F7, and may use {value7}, {valueMSB} and {valueLSB}. */
struct MidiLfoOutput
{
    std::string outputId;
    std::string type = "cc";      // cc, nrpn, sysex
    std::string targetPartId;     // a hardware rack part
    int channel = 1;
    int number = 1;               // CC 0..127 or NRPN 0..16383
    std::string sysexTemplate = "F0 7D {value7} F7";
    bool enabled = false;         // opt-in: never transmits merely by being added
};

/** A control-rate oscillator. Its live phase and value are runtime state, not saved. */
struct MidiLfo
{
    std::string lfoId;
    std::string name;
    std::string shape = "sine";   // sine, triangle, sawUp, sawDown, square, sampleHold
    bool enabled = true;
    bool sync = true;
    double rateHz = 1.0;          // free-running cycles per second
    double syncBeats = 1.0;       // quarter-note beats per cycle
    float phaseOffset = 0.0f;     // 0..1 cycle
    float minimum = 0.0f;         // normalized output range
    float maximum = 1.0f;
    std::vector<MidiLfoOutput> outputs;
};

/** A host-level ADSR source, listening to the performance input before parts split. */
struct EnvelopeGenerator
{
    std::string envelopeId;
    std::string name;
    bool enabled = true;
    int channel = 0;              // 0 = omni, otherwise 1..16
    int noteLow = 0;
    int noteHigh = 127;
    bool retrigger = true;        // false = legato
    double attackMs = 20.0;
    double decayMs = 180.0;
    float sustain = 0.65f;
    double releaseMs = 350.0;
    float curve = 0.0f;           // -1..1: logarithmic through linear to exponential
    float velocityAmount = 0.0f;  // 0 = full range, 1 = peak follows note velocity
};

/** One breakpoint of a multi-segment curve; `curve` shapes the segment ending here. */
struct MsegPoint
{
    std::string pointId;
    float position = 0.0f;        // normalized cycle position, 0..1
    float value = 0.0f;           // normalized modulation value, 0..1
    float curve = 0.0f;           // -1..1
};

/** A looping arbitrary modulation curve, synced to the transport or free-running. */
struct MsegGenerator
{
    std::string msegId;
    std::string name;
    bool enabled = true;
    bool sync = true;
    double rateHz = 0.5;
    double syncBeats = 4.0;
    float phaseOffset = 0.0f;
    std::vector<MsegPoint> points;
};

/** A repeatable random source for the modulation matrix. */
struct RandomModulator
{
    std::string randomId;
    std::string name;
    std::string mode = "sampleHold";   // sampleHold, smoothRandom, chaos, randomWalk
    bool enabled = true;
    bool sync = true;
    double rateHz = 2.0;
    double syncBeats = 0.5;
    int seed = 1;                      // stable, positive 31-bit seed
    float probability = 1.0f;
    float smoothing = 1.0f;
    float stepSize = 0.2f;
    float chaos = 0.85f;
    float minimum = 0.0f;
    float maximum = 1.0f;
};

struct CanvasNodePosition
{
    std::string nodeId;               // partId, busId, returnId, or "@master"
    int x = 0;
    int y = 0;
};

/** The phrase played after a library preset has landed on its part. */
struct PresetAuditionSettings
{
    bool enabled = false;
    std::string phrase { "chord" };    // single | chord | scale | riff
    int rootNote = 60;
    int velocity = 100;
    int noteLengthMs = 360;
    int gapMs = 90;
};

/** Recoverable live fault policy: how often a failed plug-in is rebuilt before it is bypassed. */
struct AutomaticFailoverSettings
{
    bool enabled = true;
    int maxAttempts = 3;               // 1..5
    int retryDelayMs = 500;            // 100..10000, backed off per attempt
};

struct LayerMember
{
    std::string partId;
    float minimum = 0.0f;
    float maximum = 1.0f;
    float crossfade = 0.0f;
};

struct LayerGroup
{
    std::string layerGroupId;
    std::string name;
    bool enabled = true;
    std::string allocation { "all" };   // all | roundRobin | leastBusy
    std::string source { "velocity" };  // velocity | key | cc | expression | macro
    int controller = 11;
    std::string macroId;
    std::vector<LayerMember> members;
};

/** One action of a performance take: the command as the page sent it, at its sample. */
struct PerformanceTakeAction
{
    std::int64_t sampleOffset = 0;
    std::string commandJson;
};

/** A complete, repeatable performance: the rack as recording began, its MIDI, its actions. */
struct PerformanceTake
{
    bool rehearsal = false;
    std::string takeId;
    std::string name;
    std::string createdAt;
    double sampleRate = 44100.0;
    std::int64_t durationSamples = 0;
    double startPositionPpq = 0.0;
    bool transportWasPlaying = false;
    std::string initialStateJson;
    std::string midiDataBase64;
    int midiEventCount = 0;
    std::vector<PerformanceTakeAction> actions;
    bool truncated = false;
};

/** The file something was opened from or saved in, and what it was then. */
struct SavedAs { std::string kind, name, digest; };

struct Performance
{
    static constexpr int currentSchemaVersion = 2;

    std::string performanceId;
    std::string name;             // the rack's: what it was saved or opened as
    std::string rackRecordId;     // the saved rack it is, in the library
    std::string rackBaseline;     // a digest of it as it was then (HostService_9.cpp, refreshRackMark)
    bool rackTouched = false;     // and whether a sound in it was turned since
    std::map<std::string, SavedAs> savedAs;   // by the id of a song and the like (HostService_10.cpp)
    std::string focusedPartId;
    int schemaVersion = currentSchemaVersion;
    std::vector<RackPart> parts;
    std::vector<EffectSlot> masterEffects;
    std::vector<ReturnChain> returns;
    std::vector<BusChain> buses;
    std::vector<Macro> macros;
    std::vector<MidiLfo> midiLfos;
    std::vector<EnvelopeGenerator> envelopes;
    std::vector<MsegGenerator> msegs;
    std::vector<RandomModulator> randomModulators;
    std::vector<ModulationRoute> modulationRoutes;
    std::vector<ControlPage> pages;
    std::vector<CanvasNodePosition> canvasPositions;
    std::vector<LayerGroup> layerGroups;

    std::array<float, 8> outputLevels { 1, 1, 1, 1, 1, 1, 1, 1 };
    int masterNotchHz = 0;
    float masterLevel = 1.0f;
    MasterEqSettings masterEq;
    std::array<std::string, 8> outputNames {};
    int outputPairs = 1;

    cv::Value controllerNavigation;
    struct ShortcutBank { int index = 0; std::string partId, customName; };
    std::vector<ShortcutBank> shortcutBanks;
    std::vector<int> controlShortcuts() const;
    void ensurePartBank (const RackPart& part);
    std::string bankName (const ShortcutBank& bank) const;
    cv::Value bankState() const;

    perf::TransportSettings transport;
    std::vector<perf::GrooveTemplate> grooves;
    std::vector<perf::GestureShape> gestureShapes;   // not "gestures": that is the recorder's status
    std::vector<perf::Pattern> patterns;
    std::vector<perf::Clip> clips;
    std::vector<perf::Scene> scenes;
    perf::Setlist setlist;
    perf::Arrangement arrangement;
    perf::Microtuning microtuning = perf::Microtuning::equalTemperament();
    PresetAuditionSettings presetAudition;
    AutomaticFailoverSettings automaticFailover;
    std::vector<PerformanceTake> performanceTakes;

    perf::Pattern* findPattern (const std::string& patternId);
    const perf::Pattern* findPattern (const std::string& patternId) const;
    perf::Clip* findClip (const std::string& clipId);
    const perf::Clip* findClip (const std::string& clipId) const;
    perf::Scene* findScene (const std::string& sceneId);
    const perf::Scene* findScene (const std::string& sceneId) const;
    int indexOfClip (const std::string& clipId) const;

    /** A Performance with a fresh id, seeded with the factory grooves and gesture shapes. */
    static Performance create();

    /** Appends an empty part with a fresh id and returns it; the first part becomes focused. */
    std::string addPart();
    bool removePart (const std::string& partId);
    bool movePart (const std::string& partId, int newIndex);   // presentation only

    std::string focusedMidiPart() const;
    RackPart* findPart (const std::string& partId);
    const RackPart* findPart (const std::string& partId) const;
    int indexOfPart (const std::string& partId) const;

    ControlPage* findPage (const std::string& pageId);
    const ControlPage* findPage (const std::string& pageId) const;
    Macro* findMacro (const std::string& macroId);
    const Macro* findMacro (const std::string& macroId) const;
    MidiLfo* findMidiLfo (const std::string& lfoId);
    const MidiLfo* findMidiLfo (const std::string& lfoId) const;
    EnvelopeGenerator* findEnvelope (const std::string& envelopeId);
    const EnvelopeGenerator* findEnvelope (const std::string& envelopeId) const;
    MsegGenerator* findMseg (const std::string& msegId);
    const MsegGenerator* findMseg (const std::string& msegId) const;
    RandomModulator* findRandomModulator (const std::string& randomId);
    const RandomModulator* findRandomModulator (const std::string& randomId) const;
    ReturnChain* findReturn (const std::string& returnId);
    const ReturnChain* findReturn (const std::string& returnId) const;
    BusChain* findBus (const std::string& busId);
    const BusChain* findBus (const std::string& busId) const;

    bool midiRoutingWouldLoop (const std::string& partId, const std::string& sourcePartId) const;
    bool busRoutingWouldLoop (const std::string& busId, const std::string& destinationId) const;

    /** The slot, and (via chainIdOut) whose chain holds it: a partId, "master", a returnId or
        a busId. */
    EffectSlot* findEffect (const std::string& effectId, std::string* chainIdOut = nullptr);
    const EffectSlot* findEffect (const std::string& effectId, std::string* chainIdOut = nullptr) const;

    cv::Value toVar() const;

    /** Parses and validates. Structural damage (not an object, no id, duplicate or empty part,
        effect, return, bus, macro or page ids) returns false and leaves `out` empty; numbers out
        of range are clamped, an inverted key or velocity range is swapped, and a focusedPartId
        naming no part is cleared. */
    static bool fromVar (const cv::Value& stored, Performance& out);
};

} // namespace cr
