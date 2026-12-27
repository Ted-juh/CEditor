#pragma once
#include "../Performance/TimedParameterBlock.h"

#include "PluginWorkerBlockBridge.h"
#include "PluginWorkerBoundary.h"
#include "PluginWorkerControlChannel.h"
#include "PluginWorkerSharedMemory.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <functional>
#include <memory>
#include <span>
#include <vector>

namespace conspire::host
{

/** AudioProcessor façade for one VST instance owned by HoSTagePluginWorker. The vendor editor
    is drawn by the worker, in a window that process creates as a CHILD of Hostage's own; the
    editor this façade hands out is the component that window sits in. JUCE's generic editor
    keeps working through the mirrored parameters. */
class IsolatedPluginProxy final : public juce::AudioProcessor, public PluginWorkerBoundary
{
public:
    std::shared_ptr<perf::TimedParameterBlock> timedParameters=std::make_shared<perf::TimedParameterBlock>();
    using Completion = std::function<void (std::unique_ptr<juce::AudioProcessor>,
                                           const juce::String& error)>;

    static void launchAsync (const juce::File& workerExecutable,
                             const juce::File& temporaryDirectory,
                             const juce::String& descriptionXml,
                             double sampleRate, int blockSize,
                             Completion completion);

    ~IsolatedPluginProxy() override;

    void prepareToPlay (double sampleRate, int blockSize) override;
    void releaseResources() override;
    void reset() override;
    void setNonRealtime (bool nonRealtime) noexcept override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;

    const juce::String getName() const override;
    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    bool supportsDoublePrecisionProcessing() const override;
    double getTailLengthSeconds() const override;
    bool hasEditor() const override;
    juce::AudioProcessorEditor* createEditor() override;
    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;
    void changeProgramName (int, const juce::String&) override;
    bool readFreshState (juce::MemoryBlock&, juce::String&) override;
    void getStateInformation (juce::MemoryBlock&) override;
    bool lastStateReadUsedCache() const noexcept override { return lastStateFromCache.load(); }
    void setStateInformation (const void*, int) override;

    /** Used by the vendor-preset loader without exposing worker details to the service. */
    bool applyVstPreset (const juce::File& presetFile);
    std::shared_ptr<std::atomic<float>> parameterMirror(int)const override;
    juce::StringArray drumNames() override;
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

private:
    struct ParameterMetadata
    {
        int index = 0;
        juce::String id;
        juce::String name;
        juce::String label, group;
        float value = 0.0f;
        float defaultValue = 0.0f;
        int steps = juce::AudioProcessor::getDefaultNumParameterSteps();
        bool discrete = false;
        bool automatable = true;
    };

    struct Metadata
    {
        juce::String name;
        int inputs = 0;
        int outputs = 0;
        bool acceptsMidi = false;
        bool producesMidi = false;
        bool midiEffect = false;
        bool instrument = false;
        bool hasEditor = false;
        bool supportsDouble = false;
        bool crashDumpsAvailable = false;
        juce::String crashDumpError;
        juce::String workerBuildSha256;
        int latencySamples = 0;
        double tailSeconds = 0.0;
        int currentProgram = 0;
        std::vector<juce::String> programNames;
        std::vector<ParameterMetadata> parameters;
    };

    class RemoteParameter;
    class RemoteEditor;
    struct Connection;

    IsolatedPluginProxy (Metadata, std::unique_ptr<Connection>, int initialBlockSize);

    static Metadata parseMetadata (const juce::var&, juce::String& error);
    static BusesProperties busesFor (const Metadata&);
    bool request (plugin_worker::MessageType type, const juce::MemoryBlock& payload,
                  plugin_worker::MessageType expectedReply, juce::MemoryBlock& reply,
                  int timeoutMs, juce::String& error, bool retryBusy = true);
    bool applyParameterValues (const juce::MemoryBlock& payload, juce::String& error);
    bool flushParameterValues (int timeoutMs, juce::String& error);
    bool requestAndSyncParameters (plugin_worker::MessageType type,
                                   const juce::MemoryBlock& payload,
                                   int timeoutMs, juce::String& error);
    void requestOrThrow (plugin_worker::MessageType type, const juce::MemoryBlock& payload,
                         plugin_worker::MessageType expectedReply, int timeoutMs);

    template <typename Sample>
    void process (juce::AudioBuffer<Sample>&, juce::MidiBuffer&);

    plugin_worker::PluginWorkerBlockBridge::TransportState captureTransport() const noexcept;
    std::span<const plugin_worker::ParameterEvent> collectParameterEvents() noexcept;
    void applyWorkerParameterEvents (const plugin_worker::PluginWorkerBlockBridge::Result&) noexcept;
    juce::String parameterText (int index, float value, int maximumLength);
    float parameterValueFromText (int index, const juce::String& text);
    // The editor protocol, used by RemoteEditor only. Message thread. Open only STARTS the
    // build in the worker; status reports whether it is there yet, where and how big.
    bool sendEditorOpen (juce::int64 hostWindow);
    bool sendEditorStatus (juce::String& stateOut, juce::int64& nativeHandleOut,
                           int& widthOut, int& heightOut, int& stallMsOut,
                           int& workerOpenMsOut, bool& reusedOut,
                           int& prewarmMsOut, bool& prewarmedOut);
    void sendEditorClose() noexcept;
    plugin_worker::DecodeResult
        receiveWhileAnsweringWindowMessages (int timeoutMs);
    void waitAnsweringWindowMessages (int milliseconds);
    void refreshStateCache() noexcept;
    void logDiagnostic (const juce::String& event, const juce::String& detail = {}) const;
    [[noreturn]] static void throwFailure (const juce::String&);

    const Metadata metadata;
    std::unique_ptr<Connection> connection;
    std::unique_ptr<plugin_worker::PluginWorkerBlockBridge> blockBridge;
    std::vector<RemoteParameter*> remoteParameters; // owned by AudioProcessor::addParameter
    std::vector<juce::String> programNames;
    std::atomic<int> currentProgram { 0 };
    juce::CriticalSection programLock;
    std::vector<juce::uint32> sentParameterRevisions;
    std::vector<plugin_worker::ParameterEvent> pendingParameterEvents;
    size_t parameterScanCursor = 0;
    std::atomic<juce::int64> nextRequestId { 1 };
    std::atomic<juce::int64> lastControlActivityMs { juce::Time::currentTimeMillis() };
    std::atomic<double> parameterTextRetryAtMs { 0.0 };   // no label requests before this
    std::atomic<bool> controlFailed { false };
    std::atomic<int> workerFailureReason { 0 };
    juce::CriticalSection requestLock;
    // The last opaque state fetched from or applied to the worker. What getStateInformation
    // hands out when the worker is merely busy — building its editor — rather than throwing,
    // which the rack guard would read as a failure and answer by tearing the worker down.
    juce::MemoryBlock lastKnownState;
    // Cleared in the destructor, so a delayed check scheduled on the message thread can tell
    // the proxy it was about to read is gone.
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    std::atomic<bool> hasLastKnownState { false };
    std::atomic<bool> lastStateFromCache { false };
    // What the worker was last told about realtime mode, so the rack guard's per-block
    // setNonRealtime is a no-op here and not a pipe round-trip on the audio thread.
    std::atomic<int> lastSentNonRealtime { -1 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (IsolatedPluginProxy)
};

} // namespace conspire::host
