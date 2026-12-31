// cr/RackHost.h — HoSTage's live multi-part rack: the Performance document (RackModel.h) and the
// audio engine that plays it.
//
// The public methods keep the names and meanings InstrumentRackHost had, with std types and
// cv::Value in place of the old framework's, so the service moves over by changing types.
//
// THE AUDIO PATH, per part (the order the old rack's graph had):
//
//   MIDI in ─ layer router ─ zone filter ─┬─ instrument (or the hardware MIDI sender)
//            (or another part's chain out) └─ chain output, for parts that take it
//
//   instrument (or the audio input, through its trim and channel strip)
//     ─ inserts, lane A [and lane B, blended] ─ pre-fader ─ [ducker, keyed by another part's
//     pre-fader] ─ fader (volume, pan, layer gain) ─ dry gate ─┬─ its bus, or the master sink
//                                                               └─ or straight to an output pair
//     pre- or post-fader ─ send gain ─ a return's head
//     extra instrument pairs ─ their own gain ─ a bus or the master sink [─ a send]
//
//   buses: head ─ inserts ─ level ─ another bus or the master sink
//   returns: head ─ inserts ─ level ─ the master sink, or an output pair
//   master sink ─ master inserts ─ master fader (with the master EQ) ─ output pair 0
//   each output pair ─ its trim and limiter ─ the device outputs
//
// Parallel paths are lined up by the latency their processors report: a shorter path into a
// sum is delayed to meet the longest.
//
// THREADS. Every method except process() runs on one controlling thread (the main thread).
// process() runs on the audio thread and takes no lock: the main thread builds the whole
// routing as one immutable plan and hands it over through one atomic pointer; the audio thread
// picks it up at the top of its next block and hands the old plan back, and the main thread
// frees it (collectGarbage(), which every edit also does). Levels, pans, mutes and solos are
// atomic stores into stages that are already playing, so they need no new plan.
//
// prepare() and release() must not run while process() can: stop the audio callback first, as
// with any plug-in.
//
// LOAD TRANSACTIONS. Instantiation is slow and asynchronous, so a part (or an effect slot) hands
// out a generation ticket: beginLoad() invalidates every earlier ticket, commitLoad() refuses a
// stale one. A failed load never commits, and the previous instrument plays on.

#pragma once

#include "InputTools.h"
#include "LayerRouter.h"
#include "Processor.h"
#include "RackModel.h"
#include "Stages.h"
#include "Taps.h"

#include <cv/Value.h>

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace conspire::perf { class PerformanceEngine; }

namespace cr
{

class RackHost;

/** What the old framework's graph was to its wrappers: the rack's render, for the standalone's
    device callback and the outer plug-in to drive (RackHost::getGraph()). */
class Graph
{
public:
    explicit Graph (RackHost& rackToUse) : rack (rackToUse) {}
    void prepareToPlay (double sampleRate, int blockSize, int numInputChannels = 0);
    void releaseResources();
    void process (const float* const* inputs, int numInputs, float* const* outputs, int numOutputs,
                  const MidiEvents& midi, int frames) noexcept;
    int getTotalNumOutputChannels() const;
    int getTotalNumInputChannels() const;
    int getLatencySamples() const;
    double getTailLengthSeconds() const;
    double getSampleRate() const;

private:
    RackHost& rack;
};

/** The performance system's share of the audio thread, run once per block ahead of every part
    (the old graph's engine node): the transport, patterns, scenes, the clock. The performance
    port implements it; the rack only calls it. */
class PerformanceHook
{
public:
    virtual ~PerformanceHook() = default;
    virtual void prepare (double sampleRate, int maxFrames) { (void) sampleRate; (void) maxFrames; }
    /** Audio thread, before the layer router and any part: the block's keyboard MIDI. The engine
        may add to it (an audition phrase, replayed capture), which every part then sees as played,
        as the old engine node's output was the layer router's input. */
    virtual void process (int frames, MidiEvents& keyboard) noexcept = 0;
};

/** The performance system's share of one part's MIDI, after its key zone and the queued events
    (the old part filter's articulations, engine staging, MIDI insert chain, show transpose and
    MIDI backing). The performance port implements it, one per part (setPartMidiStages). Every
    reading has a default for "not live". */
class PartMidiStage : public PartAudioShaper
{
public:
    virtual ~PartMidiStage() = default;
    virtual void prepare (double sampleRate, int maxFrames) { (void) sampleRate; (void) maxFrames; }
    /** Audio thread: rewrites the part's events for this block in place. */
    virtual void process (MidiEvents& events, int frames) noexcept = 0;
    /** Audio thread, before the key zone: the part's input (articulation triggers are decoded
        here, so a trigger below the playable range still switches). Nothing by default. */
    virtual void processInput (MidiEvents& events, int frames) noexcept { (void) events; (void) frames; }
    // processAudio (PartAudioShaper): in the part's fader after its EQ and before its gain,
    // what the engine's gate and duck lanes do to the part's sound. Nothing by default.

    /** Main thread: where the part sits (the engine's staging slot; -1 none), whether it is on,
        and its input channel (what articulation triggers listen on). */
    virtual void setPartIndex (int index) { (void) index; }
    virtual void setPartEnabled (bool enabled) { (void) enabled; }
    virtual void setPartInputChannel (int channel) { (void) channel; }

    // Main thread.
    virtual void setMidiChain (const std::vector<perf::MidiSlot>& chainInSongKey, bool commitAudition) { (void) chainInSongKey; (void) commitAudition; }
    virtual void previewModule (const std::vector<perf::MidiSlot>& slots) { (void) slots; }
    virtual void setShowTranspose (int semitones) { (void) semitones; }
    virtual void requestPanic() {}
    virtual cv::Value arpWalk (const std::string& slotId) const { (void) slotId; return {}; }
    virtual int arpPatternStep (const std::string& slotId) const { (void) slotId; return -1; }
    virtual std::array<std::uint64_t, 2> arpNotes (const std::string& slotId) const { (void) slotId; return {}; }
    virtual void selectArticulation (const std::string& slotId, const std::string& entry) { (void) slotId; (void) entry; }
    virtual bool isArticulationSelected (const std::string& slotId, const std::string& entry) const { (void) slotId; (void) entry; return false; }
    virtual cv::Value moduleTrace (const std::string& slotId) const { (void) slotId; return {}; }
    virtual int lastModuleResponse (const std::string& slotId, bool expression) const { (void) slotId; (void) expression; return -1; }
    virtual bool triggerChordPad (const std::string& slotId, int pad, int velocity) { (void) slotId; (void) pad; (void) velocity; return false; }
    virtual bool moveChordProgression (const std::string& slotId, int value, bool absolute) { (void) slotId; (void) value; (void) absolute; return false; }
    virtual cv::Value chordsLive (const std::string& slotId) const { (void) slotId; return {}; }
    virtual cv::Value moduleActivity() const { return cv::Array {}; }
};

/** A whole-show capture made in two steps: prepareShowCapture() on the main thread copies the
    document and captures every in-process state; readWorkers() then asks the out-of-process
    plug-ins for theirs, on any thread, without holding the main thread up (was
    InstrumentRackHost::ShowCapture). */
struct RackShowCapture
{
    struct Worker
    {
        std::shared_ptr<void> keepAlive;   // the processor stays alive while it is read
        Processor* processor = nullptr;
        std::string id;
        bool effect = false;
    };
    Performance performance;
    std::vector<Worker> workers;
    std::string error;
    void readWorkers();
};

class RackHost
{
public:
    RackHost();
    ~RackHost();

    RackHost (const RackHost&) = delete;
    RackHost& operator= (const RackHost&) = delete;

    struct ClassInfo
    {
        std::string ceId;
        std::string modulePath;
        std::string name;
        std::string vendor;
    };

    using ShowCapture = RackShowCapture;
    /** The most MIDI modules a part's chain holds (the old MidiInsertRack::maxSlots). */
    static constexpr std::size_t maxMidiSlots = 8;

    // -- engine lifecycle -----------------------------------------------------------------------
    /** `numInputChannels` is the device's input side, for hardware and live-input parts. */
    void prepare (double sampleRate, int blockSize, int numInputChannels = 0);
    void release();
    double getSampleRate() const { return currentSampleRate; }
    /** How many output channels the rack renders: two per output pair it needs. */
    int outputChannels() const;

    /** The audio thread. Renders `frames` frames from the device inputs and the block's MIDI
        into the device outputs (every output channel is written). Takes no lock, allocates
        nothing. A block longer than the prepared size is rendered in pieces. */
    void process (const float* const* inputs, int numInputs, float* const* outputs, int numOutputs,
                  const MidiEvents& midiIn, int frames) noexcept;

    /** Main thread: frees routing plans the audio thread has finished with. */
    void collectGarbage();

    /** The wrappers drive this (the standalone's device callback, the outer plug-in). */
    Graph& getGraph() { return *graph; }

    struct MeterReading { std::string id; float left = 0.0f, right = 0.0f, reductionDb = 0.0f; };
    /** Post-insert, post-fader peaks since the previous drain; ids are part, bus and return ids,
        "@master", "@send:<part>/<return>", "@input:<part>" and "@output:<n>". */
    std::vector<MeterReading> drainMeters();
    SoundcheckMeter soundcheckMeter;   // tapped after the main output's master fader

    // -- instant audition ---------------------------------------------------------------------
    /** Plays a rendered snapshot at exactly the point the target part's instrument feeds (its
        inserts, fader, pan and sends), or into the master chain when no live part is named. */
    AuditionPlayer& getAuditionPlayer() const;
    void setAuditionTarget (const std::string& partId);
    const std::string& getAuditionTarget() const { return auditionPartId; }

    /** The backing-file player (no inputs, a stereo output), summed into the master chain (the
        old BackingFilePlayer node). Decoding files is the player's business, not the rack's. */
    struct BackingFileRegion
    {
        std::string path;
        double startSeconds = 0.0, endSeconds = 0.0;   // zero end means the entire file
        bool loop = false;
    };
    class BackingPlayer : public Processor
    {
    public:
        int inputChannels() const override { return 0; }
        bool acceptsMidi() const override  { return false; }
        /** Main thread; the error, or empty when every region is ready. */
        virtual std::string select (const std::vector<BackingFileRegion>& regions) = 0;
    };
    void setBackingPlayer (std::unique_ptr<BackingPlayer> player);
    /** Was selectBackingFiles (regions, midiRoutes), returning a result: the error, or empty. MIDI
        backing belongs to each part's MIDI stage and is not taken here. */
    std::string selectBackingFiles (const std::vector<BackingFileRegion>& regions);

    // -- monitoring: listen, talkback, feedback, practice click, ident ----------------------------
    /** Pair 1..7 becomes the headphone mix (-1 = none); `external` sends it to the listen sink. */
    void setListenPair (int pair, bool external = false);
    /** Was attachListenDevice (std::shared_ptr<ListenDevice>): HoSTage's ListenDevice derives
        from ListenSink. */
    void attachListenDevice (std::shared_ptr<ListenSink> device);
    bool listenTo (const std::string& strip, bool on = true);
    const std::vector<std::string>& listenedStrips() const { return listenIds; }
    bool beginTalkback (int input, const std::string& returnId);
    void endTalkback();
    const std::string& talkbackMix() const { return talkReturn; }
    void stopFeedbackCapture();
    FeedbackTap* feedbackTap (const std::string& target) const;
    bool setFeedbackNotch (const std::string& target, int hz);
    int feedbackNotch (const std::string& target) const;
    void setPracticeClickPair (int pair);
    void practiceClick (bool accent);
    bool identifyOutput (int physical);
    void clearOutputIdent();
    /** The show transpose (the setlist's playing transpose) into every part's MIDI stage. */
    void refreshShowTranspose();

    // -- rack structure -------------------------------------------------------------------------
    const Performance& getPerformance() const { return model; }
    std::string addPart();
    std::string addLiveInput();
    bool bindInputConnection (const std::string& partId, const std::string& name, int channel);
    bool setInputChannelStrip (const std::string& id, const cv::Value& settings);
    bool configureLiveInput (const std::string& partId, int channel, bool stereo, float trimDb);
    /** A live input's looper, tuner and beatbox capture; null for anything else. */
    InputPerformanceTools* inputTools (const std::string& id) const;
    bool removePart (const std::string& partId);
    std::string duplicatePart (RackPart copy);
    bool movePart (const std::string& partId, int newIndex);
    bool focusPart (const std::string& partId);

    // -- insert chains --------------------------------------------------------------------------
    static constexpr const char* masterChainId = "master";

    /** Appends an empty slot to a chain (a partId, "master", a returnId or a busId) and returns
        its minted effectId; empty for an unknown chain. */
    std::string addEffectSlot (const std::string& chainId);
    std::string transferEffectSlot (const std::string& id, const std::string& destination, bool copy);
    bool removeEffectSlot (const std::string& effectId);
    bool moveEffectSlot (const std::string& effectId, int newIndex);
    bool setEffectFailSilent (const std::string& effectId, bool silent);
    /** What an effect's analysis tap last read; the rack has no analysis tap yet: null. */
    cv::Value effectMeasurement (const std::string& effectId) const;
    cv::Value effectMeasurements() const;
    bool setPartDucking (const std::string& id, const std::string& source, float depthDb);
    bool setInsertLane (const std::string& effectId, bool laneB);
    void setInsertBlend (const std::string& partId, float blend);
    bool setEffectMix (const std::string& effectId, float wet);
    bool setEffectBypassed (const std::string& effectId, bool bypassed);
    /** Writes an effect's identity and state blob into the slot's document only. */
    bool primeEffectSlot (const std::string& effectId, const ClassInfo& info, const std::string& stateBlobBase64);
    int beginEffectLoad (const std::string& effectId);
    bool commitEffectLoad (const std::string& effectId, int generation, std::unique_ptr<Processor> effect,
                           const ClassInfo& info, bool statePrepared = false);
    Processor* getEffect (const std::string& effectId) const;
    bool effectHasProcessor (const std::string& effectId) const;

    struct ProcessorFailure
    {
        std::string targetId;
        std::string name;
        bool effect = false;
    };
    /** Processors that threw, each delivered once; they stay silent (or dry) until replaced
        through the normal load transaction. */
    std::vector<ProcessorFailure> takeProcessorFailures (void (*onFailure) (Processor&) noexcept = nullptr);

    // -- returns ----------------------------------------------------------------------------------
    std::string addReturn (const std::string& name);
    bool removeReturn (const std::string& returnId);
    bool renameReturn (const std::string& returnId, const std::string& name);
    bool setReturnOutput (const std::string& returnId, int pair);
    bool setPreFaderSend (const std::string& partId, const std::string& returnId, bool pre);
    bool setReturnLevel (const std::string& returnId, float level);

    // -- buses ------------------------------------------------------------------------------------
    bool splitKitOutputs (const std::string& partId);
    std::string addBus (const std::string& name);
    bool removeBus (const std::string& busId);
    bool renameBus (const std::string& busId, const std::string& name);
    bool setBusLevel (const std::string& busId, float level);
    bool setBusDestination (const std::string& busId, const std::string& destinationId);
    bool setPartDestination (const std::string& partId, const std::string& busId);
    bool setMonitorPan (const std::string& partId, const std::string& returnId, float pan);
    bool setSendLevel (const std::string& partId, const std::string& returnId, float level);

    // -- multi-output ---------------------------------------------------------------------------
    std::vector<std::pair<int, float>> readKitOutputs (const std::string& partId);
    bool setExtraOut (const std::string& partId, int pairIndex, float gain, const cv::Value& fields = {});
    bool removeExtraOut (const std::string& partId, int pairIndex);
    int instrumentOutputChannels (const std::string& partId) const;

    // -- hardware parts ---------------------------------------------------------------------------
    struct HardwareConfig
    {
        std::string midiOutputId;
        std::string midiOutputName;
        int midiOutChannel = 1;
        int audioReturnChannel = -1;
        bool audioReturnStereo = true;
        int programBank = -1;
        int programNumber = -1;
        std::string deviceProfileId;
    };

    bool bindMidiConnection (const std::string& partId, const std::string& connection,
                             const std::string& portId, const std::string& portName);
    bool setHardwareConfig (const std::string& partId, const HardwareConfig& config);
    bool clearHardware (const std::string& partId);
    bool setPartMidiSource (const std::string& partId, const std::string& sourcePartId);
    void refreshLayerRouting();
    LayerRouter::PlayedNote lastLayerNote() const { return layerRouter.lastPlayed(); }
    void setLayerMacroValue (const std::string& macroId, float value);
    bool setHardwareMidiSink (const std::string& partId, MidiSend::Sink sink,
                              MidiSend::Handover handover = MidiSend::Handover::release);

    // -- a software part's plug-in MIDI output ---------------------------------------------------
    /** The port the part's plug-in MIDI output goes to ("" and "" = off); saved with the rack. */
    bool setPluginMidiOutput (const std::string& partId, const std::string& portId, const std::string& portName);
    /** Where it goes now (the opened port, or a capture in a test); none = nowhere. The notes the
        plug-in left on the sink it replaces are released there first. */
    bool setPluginMidiSink (const std::string& partId, MidiSend::Sink sink,
                            MidiSend::Handover handover = MidiSend::Handover::release);
    /** True when the part's loaded plug-in says it sends MIDI. */
    bool instrumentProducesMidi (const std::string& partId) const;
    bool sendHardwareProgram (const std::string& partId);
    bool setHardwarePatch (const std::string& partId, const std::string& patchBase64, const std::string& patchName);
    bool setHardwareRestorePolicy (const std::string& partId, const std::string& policy);
    /** The handshake setting as the session stores it (null = "auto"). */
    bool setHardwareHandshake (const std::string& partId, const handshake::Setting& setting);
    bool sendHardwareMidi (const std::string& partId, const MidiEvents& messages);
    bool sendPartMidi (const std::string& partId, const MidiEvents& messages);

    // -- master and output pairs ----------------------------------------------------------------
    bool setMasterLevel (float level);
    bool renameShortcutBank (int index, const std::string& partId, const std::string& name);
    void setControllerNavigation (const cv::Value& rows) { model.controllerNavigation = rows; }
    void setMasterEq (const cv::Value& value);
    bool bindOutputConnection (int slot, const std::string& name, int physical);
    int physicalOutputPair (int slot) const;
    int requiredOutputPairs() const;
    bool setOutputLevel (int pair, float level);
    bool setOutputPairs (int pairs);
    void setStandbyOutputs (bool muted);
    bool setPartOutputPair (const std::string& partId, int pair);
    double tailLengthSeconds() const;

    // -- latency ------------------------------------------------------------------------------------
    int partLatencySamples (const std::string& partId) const;
    int busLatencySamples (const std::string& busId) const;
    int masterLatencySamples() const;
    /** What the routing costs end to end, compensation included; 0 before prepare(). */
    int graphLatencySamples() const;
    /** Main thread: a plug-in said its latency changed (a lookahead switched on, say). Asks every
        processor for its latency again and lines the parallel paths up by the answers, while
        playing. Every other routing change does the same on its way. */
    void refreshLatency();

    /** The part's slot in document order (what the layer router addresses); -1 if unknown. */
    int partIndexFor (const std::string& partId) const;
    int inputChannelCountForGraph() const { return inputChannelCount; }

    // -- the performance engine ------------------------------------------------------------------
    /** The performance port attaches its engine, and the hook that runs it on the audio thread
        ahead of every part. Main thread, at start-up. */
    void setEngine (std::shared_ptr<conspire::perf::PerformanceEngine> engine, std::shared_ptr<PerformanceHook> hook);
    /** The attached engine; only valid after setEngine (as the old rack's member always was). */
    conspire::perf::PerformanceEngine& getEngine() noexcept { return *engine; }
    const conspire::perf::PerformanceEngine& getEngine() const noexcept { return *engine; }
    bool hasEngine() const noexcept { return engine != nullptr; }
    /** Was setClockOutput (perf::MidiClockOutput::Sink): the clock the engine sends, kept here
        for the engine to read (clockOutput()). */
    using ClockSink = std::function<void (const MidiEvents&, double sampleRate, int blockSamples)>;
    void setClockOutput (ClockSink sink) { clockSink = std::move (sink); }
    const ClockSink& clockOutput() const { return clockSink; }
    /** Makes each part's MIDI stage. Set before parts are created (at start-up): a part created
        after gets one; parts that already exist are rebuilt with one. */
    void setPartMidiStages (std::function<std::shared_ptr<PartMidiStage> (const RackPart&)> factory);
    PartMidiStage* partMidiStage (const std::string& partId) const;

    /** A part's MIDI event chain (the first slot of each family for the two legacy setters,
        minted when the chain has none). The chain goes to the part's MIDI stage in its key. */
    bool setPartMidiFx (const std::string& partId, const perf::MidiFxSettings& settings);
    bool setPartArp (const std::string& partId, const perf::ArpSettings& settings);
    void previewMidiModule (const std::string& partId, const std::string& type);
    bool setPartMidiChain (const std::string& partId, std::vector<perf::MidiSlot> chain, bool commitAudition = false);
    bool setPartKey (const std::string& partId, int root, const std::string& scale);
    bool setSlotAmount (const std::string& partId, const std::string& slotId, float amount);
    /** Live readings of a part's MIDI stage. Where the old rack returned a performance-engine
        type (ArpEngine::WalkSnapshot, MidiModuleTrace::Snapshot, MidiInsertRack::ChordsLive,
        ModuleActivity), this returns it as cv::Value. */
    cv::Value arpWalk (const std::string& partId, const std::string& slotId) const;
    int arpLiveStep (const std::string& partId, const std::string& slotId = {}) const;
    std::array<std::uint64_t, 2> arpLiveNotes (const std::string& partId, const std::string& slotId = {}) const;
    void selectArticulation (const std::string& part, const std::string& slot, const std::string& entry);
    cv::Value moduleTrace (const std::string& part, const std::string& slot) const;
    int lastModuleResponse (const std::string& part, const std::string& slot, bool expression) const;
    bool isArticulationSelected (const std::string& part, const std::string& slot, const std::string& entry) const;
    bool triggerChordPad (const std::string& partId, const std::string& slotId, int pad, int velocity);
    bool moveChordProgression (const std::string& partId, const std::string& slotId, int value, bool absolute);
    cv::Value chordsLive (const std::string& partId, const std::string& slotId = {}) const;
    /** The number of modules reported; `out` gets one entry per module. */
    int moduleActivity (const std::string& partId, cv::Value& out) const;

    // -- macros and control pages (model only) -------------------------------------------------
    std::string addMacro (const std::string& name);
    bool removeMacro (const std::string& macroId);
    Macro* findMutableMacro (const std::string& macroId) { return model.findMacro (macroId); }

    std::string addControlPage (const std::string& name, bool envelopeLayout = false);
    void adoptControlPage (ControlPage page) { model.pages.push_back (std::move (page)); }
    bool removeControlPage (const std::string& pageId);
    bool renameControlPage (const std::string& pageId, const std::string& name);
    bool setPagePreset (const std::string& pageId, const std::string& recordId, const std::string& name);
    bool setSlotBinding (const std::string& pageId, const std::string& slotId, ControlBinding binding);
    bool setSlotMidi (const std::string& pageId, const std::string& slotId, int cc, int channel);
    bool setSlotMidiOptions (const std::string& pageId, const std::string& slotId, bool pickup, bool relative,
                             int relativeFormat = 0);
    bool setSlotMidiNote (const std::string& pageId, const std::string& slotId, int note, int channel);
    bool setSlotLatched (const std::string& pageId, const std::string& slotId, bool latched);
    std::string ensureSurfaceSlot (const std::string& pageId, const std::string& kind, int index, int layer = 0);
    bool setSlotColour (const std::string& pageId, const std::string& slotId, int colour);
    bool setPadLayerCount (const std::string& pageId, int padIndex, int count);
    bool setActivePadLayer (const std::string& pageId, int padIndex, int layer);
    int cyclePadLayer (const std::string& pageId, int padIndex);
    bool setFaderLayerCount (const std::string& pageId, int count);
    bool setActiveFaderLayer (const std::string& pageId, int layer);
    int stepFaderLayer (const std::string& pageId, int delta);
    bool setPartLastPreset (const std::string& partId, const std::string& recordId, const std::string& name);
    bool setPartMorph (const std::string& partId, const std::string& recordIdA, const std::string& nameA,
                       const std::string& recordIdB, const std::string& nameB);
    bool setPartMorphAmount (const std::string& partId, float amount);
    bool setCanvasPosition (const std::string& nodeId, int x, int y);
    void clearCanvasPositions();

    // -- per-part rules and mixer ---------------------------------------------------------------
    bool setMidiRules (const std::string& partId, const PartMidiRules& rules);
    bool setEnabled (const std::string& partId, bool enabled);
    bool setMute (const std::string& partId, bool mute);
    void clearSolos();
    bool setGroupSwitch (const std::string& id, bool solo, bool on);
    bool setSolo (const std::string& partId, bool solo);
    bool setVolume (const std::string& partId, float volume);
    bool setPan (const std::string& partId, float pan);

    // -- instrument load transaction ------------------------------------------------------------
    /** The new generation ticket, or 0 for an unknown part. */
    int beginLoad (const std::string& partId);
    /** Commits a constructed instrument. Refuses a stale generation and an unknown part.
        Restores the part's saved state when the class identity matches; `primedState`, when
        given, is the state the instrument starts from instead (empty = its defaults) and
        becomes the part's blob. */
    bool commitLoad (const std::string& partId, int generation, std::unique_ptr<Processor> instrument,
                     const ClassInfo& info, std::optional<std::string> primedState = std::nullopt,
                     bool statePrepared = false);
    bool unloadInstrument (const std::string& partId);
    bool partHasInstrument (const std::string& partId) const;
    Processor* getInstrument (const std::string& partId) const;

    /** Fires just BEFORE a live instrument or effect leaves the rack, on every path that takes
        one out: an editor must be gone before its processor is. The processor itself is freed
        later, on the main thread, once the audio thread has let go of it. */
    std::function<void (const std::string& id, Processor&)> onInstrumentWillBeRemoved;

    // -- state ------------------------------------------------------------------------------------
    bool markPartSound (const std::string& id);
    bool hasPartSoundMark (const std::string& id) const;
    bool holdPartSoundMark (const std::string& id, bool held);
    std::optional<std::string> captureTargetBlob (const std::string& id);
    /** The document with every live processor's state freshly captured into its blob. */
    Performance captureState (std::string* freshCaptureError = nullptr, bool* incomplete = nullptr);
    ShowCapture prepareShowCapture();

    struct UnresolvedPart
    {
        std::string partId;
        std::string ceId;
        std::string modulePath;
    };
    /** Replaces the whole rack. Structure and settings are live at once; instruments are not:
        the parts that name a plug-in class come back for the caller to load and commit. */
    /** `keepSongTail`: the old rack let the previous song ring out; this one does not yet (the
        flag is accepted and the old song stops). */
    /** `keepLive`: a loaded instrument or effect that the new document keeps in the same part or
        slot, as the same class, stays loaded and takes the document's state in place (no
        relaunch, and onInstrumentWillBeRemoved is not called for it); its id goes into
        `keepLive` and it is not returned as unresolved. One with no state in the document (an
        empty blob), or that refuses its state, is reloaded as usual. Null replaces every
        processor. */
    std::vector<UnresolvedPart> loadModel (Performance performance, bool keepSongTail = false,
                                           std::vector<std::string>* keepLive = nullptr);
    void collectSongTail() {}

    // -- panic ------------------------------------------------------------------------------------
    void panicPart (const std::string& partId);
    void panicAll();

    struct Runtime;   // the live engine: stages, processors, plans (RackHost.cpp)

private:
    std::vector<EffectSlot>* chainFor (const std::string& chainId);
    void createLiveNodes (const RackPart& part);
    void destroyEffectNode (const std::string& effectId);
    void applyPartToLive (const RackPart& part);
    void applyMixerState();
    void syncEngineBindings();
    void rewireAudio();
    void refreshStateBlob (RackPart& part, std::string* error = nullptr, bool* incomplete = nullptr);
    void refreshEffectBlobs (std::vector<EffectSlot>& effects, std::string* error, bool* incomplete);

    Performance model;
    LayerRouter layerRouter;
    std::unique_ptr<Graph> graph;
    std::shared_ptr<conspire::perf::PerformanceEngine> engine;
    ClockSink clockSink;
    std::function<std::shared_ptr<PartMidiStage> (const RackPart&)> stageFactory;
    std::string auditionPartId, talkReturn;
    std::vector<std::string> listenIds;
    int listenPair = -1, practiceClickPair = -1, identPair = -1, talkInput = -1, talkPair = -1;
    bool externalListen = false;
    BackingPlayer* backingPlayer = nullptr;
    std::unique_ptr<Runtime> runtime;
    double currentSampleRate = 44100.0;
    int currentBlockSize = 512;
    int inputChannelCount = 0;
    bool prepared = false;
};

} // namespace cr
