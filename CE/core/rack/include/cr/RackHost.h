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

#include "LayerRouter.h"
#include "Processor.h"
#include "RackModel.h"
#include "Stages.h"

#include <cv/Value.h>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace cr
{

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

    struct MeterReading { std::string id; float left = 0.0f, right = 0.0f, reductionDb = 0.0f; };
    /** Post-insert, post-fader peaks since the previous drain; ids are part, bus and return ids,
        "@master", "@send:<part>/<return>", "@input:<part>" and "@output:<n>". */
    std::vector<MeterReading> drainMeters();

    // -- rack structure -------------------------------------------------------------------------
    const Performance& getPerformance() const { return model; }
    std::string addPart();
    std::string addLiveInput();
    bool bindInputConnection (const std::string& partId, const std::string& name, int channel);
    bool setInputChannelStrip (const std::string& id, const cv::Value& settings);
    bool configureLiveInput (const std::string& partId, int channel, bool stereo, float trimDb);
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
    std::vector<ProcessorFailure> takeProcessorFailures();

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
    bool setHardwareMidiSink (const std::string& partId, MidiSend::Sink sink);
    bool sendHardwareProgram (const std::string& partId);
    bool setHardwarePatch (const std::string& partId, const std::string& patchBase64, const std::string& patchName);
    bool setHardwareRestorePolicy (const std::string& partId, const std::string& policy);
    /** The handshake setting as the session stores it (null = "auto"). */
    bool setHardwareHandshake (const std::string& partId, const cv::Value& setting);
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

    /** The part's slot in document order (what the layer router addresses); -1 if unknown. */
    int partIndexFor (const std::string& partId) const;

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

    struct UnresolvedPart
    {
        std::string partId;
        std::string ceId;
        std::string modulePath;
    };
    /** Replaces the whole rack. Structure and settings are live at once; instruments are not:
        the parts that name a plug-in class come back for the caller to load and commit. */
    std::vector<UnresolvedPart> loadModel (Performance performance);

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
    std::unique_ptr<Runtime> runtime;
    double currentSampleRate = 44100.0;
    int currentBlockSize = 512;
    int inputChannelCount = 0;
    bool prepared = false;
};

} // namespace cr
