// cr/RackModel.h — HoSTage's saved and edited rack: Performance → parts, insert chains, sends,
// returns, buses, the master, layer groups, macros, control pages and canvas positions.
//
// This is the document side of the rack; RackHost owns one and keeps the audio engine matched
// to it. Its JSON is the one the old rack wrote, key for key and in the same order, so the page
// reads it unchanged.
//
// What the rack does not use itself is carried through untouched as cv::Value: the performance
// system (transport, grooves, gesture shapes, patterns, clips, scenes, setlist, arrangement,
// takes), the modulation sources (LFOs, envelopes, MSEGs, random modulators, routes), the
// microtuning table, the preset audition and failover settings, and each part's MIDI event
// chain (midiFx, arp, midiChain). Those keep whatever value they were read with, in their
// place, and are written back as they came. They become typed when the code that plays them
// leaves the old framework.
//
// Identity rules: a partId (effectId, busId, returnId, pageId...) is minted once and never
// changes; reordering reorders the list, not the identities. pluginCeId is the catalogue's
// class identity; an empty one is an empty or unresolved slot, whose state blob is kept for
// repair, never deleted.

#pragma once

#include "ChannelStrip.h"
#include "MasterEq.h"
#include "MidiFilter.h"

#include <cv/Value.h>

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace cr
{

/** A fresh identity: a random (version 4) UUID, lower-case and dashed. */
std::string makeId();

/** The digest written beside a state blob ("fnv1a:<16 hex>-<length>"), empty for an empty
    blob. A blob that no longer matches its digest is reported rather than handed to a plug-in
    as if it were sound. */
std::string stateHash (const std::string& base64State);
/** True when `storedHash` vouches for the blob or cannot speak for it: empty, or written by the
    old rack in its own digest, which reads as "unchecked", never as "damaged". */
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
    cv::Value hardwareHandshake;              // null = "auto" (SysexHandshake.h's Setting)

    /** The part's MIDI event chain as saved (midiFx, arp, midiChain), carried untouched. */
    cv::Object eventChain;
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
    bool stepped() const noexcept { return steps >= 2; }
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

struct CanvasNodePosition
{
    std::string nodeId;               // partId, busId, returnId, or "@master"
    int x = 0;
    int y = 0;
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

struct Performance
{
    static constexpr int currentSchemaVersion = 2;

    std::string performanceId;
    std::string name;
    std::string focusedPartId;
    int schemaVersion = currentSchemaVersion;
    std::vector<RackPart> parts;
    std::vector<EffectSlot> masterEffects;
    std::vector<ReturnChain> returns;
    std::vector<BusChain> buses;
    std::vector<Macro> macros;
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

    /** Everything at the top level the rack does not type, by key, carried as saved. */
    cv::Object carried;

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
