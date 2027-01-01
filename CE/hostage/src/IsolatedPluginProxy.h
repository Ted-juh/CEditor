#pragma once
#include "ParameterGestures.h"
#include "PlaybackLabels.h"
#include "TimedParameterBlock.h"

#include "PluginWorkerBlockBridge.h"
#include "PluginWorkerBoundary.h"
#include "PluginWorkerControlChannel.h"
#include "PluginWorkerSharedMemory.h"
#include "ProcessorListener.h"
#include <cr/Parameter.h>
#include <cr/Processor.h>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <thread>
#include <vector>

namespace conspire::host
{

/** The rack's processor for one VST instance owned by HoSTagePluginWorker. The vendor editor
    is drawn by the worker, in a window that process creates as a CHILD of Hostage's own.

    ported: this was the old framework's audio processor; it is a cr::Processor now (with
    outOfProcess() true) and its parameters are cr::Parameters. The wire protocol, the shared
    mapping and the worker's command line are the same, byte for byte, so the worker as it is
    (not ported until step 14) runs under it unchanged. What changed around it:
      - The editor component that kept the worker's window over the pane is gone with the GUI
        toolkit. Its protocol is here, public: sendEditorOpen, sendEditorStatus and
        sendEditorClose, for whichever window code places the worker's editor next.
      - The play head is a callback (setTransportSource); the rack has none of its own yet.
      - Delayed and main-thread work goes through the `post` and `postAfter` a program gives
        launchAsync (the old framework's message loop did it before).
      - A parameter the worker reports changed (the plug-in's own window, its own automation, a
        program or state it loaded) or one set with setValueNotifyingHost is only MARKED where
        that happens, often the audio thread; the listeners hear of it on their own thread, from
        deliverPendingChanges (the service's parameter sync calls it as it drains). */
class IsolatedPluginProxy final : public cr::Processor, public cr::ParameterOwner, public PluginWorkerBoundary,
                                  public ListenableProcessor
{
public:
    std::shared_ptr<perf::TimedParameterBlock> timedParameters=std::make_shared<perf::TimedParameterBlock>();
    using Completion = std::function<void (std::unique_ptr<cr::Processor>,
                                           const std::string& error)>;
    /** Runs work after `ms` milliseconds on the controlling thread (the service's postAfter). */
    using PostAfter = std::function<void (int ms, std::function<void()> work)>;

    /** Starts a worker for `descriptionXml` on a thread of its own and hands the processor (or the
        reason there is none) to `completion`, through `post` when one is given (the controlling
        thread), else on that thread. */
    static void launchAsync (const fs::path& workerExecutable,
                             const fs::path& temporaryDirectory,
                             const std::string& descriptionXml,
                             double sampleRate, int blockSize,
                             Completion completion,
                             Post post = {}, PostAfter postAfter = {});

    /** The thread whose window messages must keep flowing while it waits on the worker (the
        program's main thread, which owns Hostage's windows). Windows only does anything with it:
        see receiveWhileAnsweringWindowMessages. (ported: was the old framework's message thread.) */
    static void setMessageThread (std::thread::id id) noexcept;

    ~IsolatedPluginProxy() override;

    // cr::Processor
    void prepare (double sampleRate, int maxFrames) override { prepareToPlay (sampleRate, maxFrames); }
    void process (cr::AudioBlock& audio, cr::MidiEvents& midi) override;
    bool processFailed() const noexcept override;
    void release() override { releaseResources(); }
    int latency() const override { return latencySamples.load (std::memory_order_acquire); }
    int inputChannels() const override { return metadata.inputs; }
    int outputChannels() const override { return metadata.outputs; }
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    const cr::MidiEvents* producedMidi() const noexcept override;
    bool producedMidiLost() const noexcept override;
    double tailSeconds() const override { return getTailLengthSeconds(); }
    std::string name() const override { return getName(); }
    std::vector<std::uint8_t> getState() override;
    void setState (const std::uint8_t* data, std::size_t size) override;
    bool trySetState (const std::uint8_t* data, std::size_t size) override;
    bool outOfProcess() const override { return true; }

    // cr::ParameterOwner
    std::vector<cr::Parameter*> getParameters() override;

    // ListenableProcessor. Listeners are added, removed and called on the controlling thread.
    void addListener (ProcessorListener*) override;
    void removeListener (ProcessorListener*) override;
    /** Tells the listeners which parameters changed since the last call (each once, however
        often it moved) and the gestures begun or ended. Costs one load when nothing changed,
        and one word per 64 parameters when something did. */
    void deliverPendingChanges() override;

    void prepareToPlay (double sampleRate, int blockSize);
    void releaseResources();
    void reset();
    void setNonRealtime (bool nonRealtime) noexcept;
    bool isNonRealtime() const noexcept { return nonRealtimeMode.load(); }

    std::string getName() const;
    bool isMidiEffect() const;
    bool supportsDoublePrecisionProcessing() const;
    double getTailLengthSeconds() const;
    bool hasEditor() const;
    bool floatingEditorOnly() const noexcept { return metadata.floatingEditorOnly; }
    /** Why the plug-in's own window cannot be shown here, when it has one HoSTage cannot show
        ("This plug-in's window needs Gtk, which HoSTage does not load"); empty otherwise. */
    const std::string& editorNote() const noexcept { return metadata.editorNote; }
    int getNumPrograms();
    int getCurrentProgram();
    void setCurrentProgram (int);
    std::string getProgramName (int);
    void changeProgramName (int, const std::string&);
    bool readFreshState (std::vector<std::uint8_t>&, std::string&) override;
    void getStateInformation (std::vector<std::uint8_t>&);
    bool lastStateReadUsedCache() const noexcept override { return lastStateFromCache.load(); }
    void setStateInformation (const void*, int);
    /** False when the plug-in refused the state and kept its own; throws as setState does. */
    bool applyStateInformation (const void*, int);

    /** Used by the vendor-preset loader without exposing worker details to the service. */
    bool applyVstPreset (const fs::path& presetFile);
    std::shared_ptr<std::atomic<float>> parameterMirror(int)const override;
    StringList drumNames() override;
    std::shared_ptr<perf::TimedParameterBlock> automationBlock()const override{return timedParameters;}
    bool refreshProgramList() override;

    /** Starts hidden editor construction after the control pipe has been quiet long enough. */
    bool prewarmEditorIfIdle (int quietMs) noexcept override;

    /** Called by the rack guard on its controlling thread after the audio thread reports a
        failure. This also releases a worker that is hung inside vendor code when retries are off. */
    void setFailSilent (bool silent) noexcept override;
    double workerLoadPercent() const noexcept override;
    bool workerIsRunning() const noexcept override;
    void terminateWorker() noexcept override;
    bool takeLatencyChanged() noexcept override { return latencyChanged.exchange (false, std::memory_order_acq_rel); }

    /** Where the host's transport is, read once a block on the audio thread (the old play head).
        Unset: no position, not playing. */
    void setTransportSource (std::function<plugin_worker::PluginWorkerBlockBridge::TransportState()> source);

    // The editor protocol, used by whatever places the worker's editor window. Message thread.
    // Open only STARTS the build in the worker; status reports whether it is there yet, where
    // and how big, and (resizableOut) whether the user may size it: a plug-in view that cannot
    // follow a new size wants a window of a fixed size around it.
    bool sendEditorOpen (std::int64_t hostWindow);
    bool sendEditorStatus (std::string& stateOut, std::int64_t& nativeHandleOut,
                           int& widthOut, int& heightOut, int& stallMsOut,
                           int& workerOpenMsOut, bool& reusedOut,
                           int& prewarmMsOut, bool& prewarmedOut, bool* resizableOut = nullptr);
    void sendEditorClose() noexcept;
    /** Forwards one input event to the editor (the macOS editor's path). */
    bool sendEditorInput (const cv::Value& event);
    /** The worker's own picture of its editor as PNG bytes (the macOS editor's path); empty
        when it has none. */
    plugin_worker::Bytes requestEditorSnapshotPng();

    void logDiagnostic (const std::string& event, const std::string& detail = {}) const;

private:
    struct ParameterMetadata
    {
        int index = 0;
        std::string id;
        std::string name;
        std::string label, group;
        float value = 0.0f;
        float defaultValue = 0.0f;
        int steps = defaultNumParameterSteps;
        bool discrete = false;
        bool automatable = true;
        bool hidden = false;     // the plug-in asks hosts not to show it (HostedPlugin.h)
    };

    struct Metadata
    {
        std::string name;
        int inputs = 0;
        int outputs = 0;
        bool acceptsMidi = false;
        bool producesMidi = false;
        bool midiEffect = false;
        bool instrument = false;
        bool hasEditor = false;
        bool floatingEditorOnly = false;
        std::string editorNote;
        bool supportsDouble = false;
        bool crashDumpsAvailable = false;
        std::string crashDumpError;
        std::string workerBuildSha256;
        int latencySamples = 0;
        double tailSeconds = 0.0;
        int currentProgram = 0;
        std::vector<std::string> programNames;
        std::vector<ParameterMetadata> parameters;
    };

    /** A parameter's steps when the worker does not say: as many as an int holds, which reads
        as continuous (ported: the old processor's default). */
    static constexpr int defaultNumParameterSteps = 0x7fffffff;

    class RemoteParameter;
    struct Connection;

    IsolatedPluginProxy (Metadata, std::unique_ptr<Connection>, int initialBlockSize, double initialRate);

    static Metadata parseMetadata (const cv::Value&, std::string& error);
    bool processIsAlive() const noexcept;
    /** Takes the plug-in's latency as the worker last left it in the shared header. True when it
        is another figure than before. The controlling thread calls it, after a prepare. */
    bool readWorkerLatency() noexcept;
    /** Audio thread, every block: true, once, when the worker's figure is another than the one
        taken and has stood still for latencySettleSeconds of blocks; it is taken then. Only
        loads and stores. */
    bool workerLatencySettled (int frames) noexcept;
    bool request (plugin_worker::MessageType type, const plugin_worker::Bytes& payload,
                  plugin_worker::MessageType expectedReply, plugin_worker::Bytes& reply,
                  int timeoutMs, std::string& error, bool retryBusy = true);
    bool applyParameterValues (const plugin_worker::Bytes& payload, std::string& error);
    bool flushParameterValues (int timeoutMs, std::string& error);
    bool requestAndSyncParameters (plugin_worker::MessageType type,
                                   const plugin_worker::Bytes& payload,
                                   int timeoutMs, std::string& error,
                                   plugin_worker::Bytes* replyOut = nullptr);
    void requestOrThrow (plugin_worker::MessageType type, const plugin_worker::Bytes& payload,
                         plugin_worker::MessageType expectedReply, int timeoutMs);

    plugin_worker::PluginWorkerBlockBridge::TransportState captureTransport() const noexcept;
    std::span<const plugin_worker::ParameterEvent> collectParameterEvents() noexcept;
    void applyWorkerParameterEvents (const plugin_worker::PluginWorkerBlockBridge::Result&) noexcept;
    std::string parameterText (int index, float value, int maximumLength);
    std::string fetchParameterText (int index, float value, int maximumLength, bool background = false);
    PlaybackLabels labels { [this] (int index, float value, int length)
    {
        return fetchParameterText (index, value, length, true);
    } };
    float parameterValueFromText (int index, const std::string& text);
    plugin_worker::DecodeResult
        receiveWhileAnsweringWindowMessages (int timeoutMs);
    void waitAnsweringWindowMessages (int milliseconds);
    void refreshStateCache() noexcept;
    /** Any thread, the audio thread included: no lock, no allocation. */
    void markParameterChanged (int index, bool playback = false) noexcept;
    void queueGesture (int index, bool begin);
    [[noreturn]] static void throwFailure (const std::string&);

    const Metadata metadata;
    std::unique_ptr<Connection> connection;
    std::unique_ptr<plugin_worker::PluginWorkerBlockBridge> blockBridge;
    std::vector<std::unique_ptr<RemoteParameter>> ownedParameters;
    std::vector<RemoteParameter*> remoteParameters; // owned by ownedParameters
    std::vector<std::string> programNames;
    std::atomic<int> currentProgram { 0 };
    std::mutex programLock;
    std::vector<std::uint32_t> sentParameterRevisions;
    // Audio thread: the block each parameter's newest write went out in, counted by blocksSent.
    std::vector<std::uint64_t> sentParameterBlocks;
    std::uint64_t blocksSent = 0;
    // Which parameters changed since deliverPendingChanges last ran: one bit each, set from any
    // thread, taken a word at a time; parametersChanged says whether to look at all.
    std::unique_ptr<std::atomic<std::uint64_t>[]> changedParameterWords;
    size_t changedParameterWordCount = 0;
    std::atomic<bool> parametersChanged { false };
    std::mutex listenerLock;   // never taken on the audio thread
    std::vector<ProcessorListener*> listeners;
    std::mutex gestureLock;    // nor this
    ParameterGestures workerGestures;
    std::atomic<bool> workerGesturesPending { false };
    std::vector<std::pair<int, bool>> pendingGestures;
    std::vector<plugin_worker::ParameterEvent> pendingParameterEvents;
    size_t parameterScanCursor = 0;
    std::atomic<std::int64_t> nextRequestId { 1 };
    std::atomic<std::int64_t> lastControlActivityMs { cb::nowMs() };
    std::atomic<bool> editorOpening { false };
    std::atomic<double> parameterTextRetryAtMs { 0.0 };   // no label requests before this
    std::atomic<double> bulkTextRetryAtMs { 0.0 }; // keep rack-wide scans cheap on a busy worker
    std::atomic<bool> controlFailed { false };
    // Audio thread only until workerFailed publishes the first failure to shutdown.
    struct BlockTiming { double sentMs = 0, periodMs = 0; };
    BlockTiming timings[plugin_worker::dataPlaneSlotCount] {};
    double streamRate = 0, failurePeriodMs = 0, failureAgeMs = 0;
    std::atomic<int> workerFailureReason { 0 };
    std::atomic<bool> workerFailed { false };
    std::recursive_mutex requestLock;
    // The last opaque state fetched from or applied to the worker. What getStateInformation
    // hands out when the worker is merely busy — building its editor — rather than throwing,
    // which the rack guard would read as a failure and answer by tearing the worker down.
    std::vector<std::uint8_t> lastKnownState;
    // Cleared in the destructor, so a delayed check scheduled on the message thread can tell
    // the proxy it was about to read is gone.
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    std::atomic<bool> hasLastKnownState { false };
    std::atomic<bool> lastStateFromCache { false };
    // What the worker was last told about realtime mode, so the rack guard's per-block
    // setNonRealtime is a no-op here and not a pipe round-trip on the audio thread.
    std::atomic<int> lastSentNonRealtime { -1 };
    std::atomic<bool> nonRealtimeMode { false };
    bool waitForBlockOut() noexcept;
    // latency() answers the plug-in's own latency and one prepared block (the pipeline's).
    std::atomic<int> latencySamples { 0 };
    std::atomic<int> pluginLatency { 0 }, preparedBlockSize { 0 };
    std::atomic<bool> latencyChanged { false };
    // The figure the worker has given that is not taken yet (-1: none), and the frames it has stood for.
    static constexpr double latencySettleSeconds = 0.1;
    std::atomic<int> latencyCandidate { -1 }, latencyCandidateFrames { 0 };
    std::function<plugin_worker::PluginWorkerBlockBridge::TransportState()> transportSource;

    IsolatedPluginProxy (const IsolatedPluginProxy&) = delete;
    IsolatedPluginProxy& operator= (const IsolatedPluginProxy&) = delete;
};

} // namespace conspire::host
