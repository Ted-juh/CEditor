#include "IsolatedPluginProxy.h"
#include "HostedParameterGroups.h"
#include "ChildProcess.h"
#include "AutomationTouch.h"
#include "LiveWorkerDiagnostics.h"
#include "MiniXml.h"
#include "PluginWorkerJob.h"
#include "WorkerHash.h"
#include <cl/Sha256.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <random>
#include <stdexcept>
#include <thread>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <unistd.h>
#endif

namespace conspire::host
{
using namespace plugin_worker;

namespace
{
std::uint32_t currentProcessId() noexcept
{
#if defined (_WIN32)
    return static_cast<std::uint32_t> (GetCurrentProcessId());
#else
    return static_cast<std::uint32_t> (::getpid());
#endif
}

Bytes jsonPayload (const cv::Value& value)
{
    return jsonBytes (value);
}

std::atomic<std::thread::id>& messageThreadId()
{
    static std::atomic<std::thread::id> id {};
    return id;
}

/** True on the thread setMessageThread named. */
[[maybe_unused]] bool isThisTheMessageThread() noexcept
{
    const auto id = messageThreadId().load();
    return id != std::thread::id() && id == std::this_thread::get_id();
}

/** The old string's reading of a number: the leading number in the text, 0 when there is none. */
float floatValueOf (const std::string& text)
{
    return static_cast<float> (txt::doubleValue (text));
}

/** The old way a float became text with six decimals, then its trailing zeros and point cut. */
std::string compactNumber (float value)
{
    char buffer[64];
    std::snprintf (buffer, sizeof (buffer), "%.6f", static_cast<double> (value));
    std::string text (buffer);
    while (! text.empty() && text.back() == '0') text.pop_back();
    while (! text.empty() && text.back() == '.') text.pop_back();
    return text;
}
} // namespace

struct IsolatedPluginProxy::Connection
{
    ~Connection()
    {
        if (process != nullptr && process->isRunning())
        {
            LiveWorkerDiagnostics::append (diagnosticLog, "worker_forced_stop", generation,
                                           pluginName, "proxy connection was destroyed");
            process->kill();
        }
    }

    std::uint32_t generation = 0;
    SharedMemoryNames names;
    std::unique_ptr<SharedDataPlaneMapping> mapping;
    std::unique_ptr<PluginWorkerControlChannel> control;
    std::unique_ptr<PluginWorkerJob> job;
    std::unique_ptr<ChildProcess> process;
    fs::path diagnosticLog;
    std::string pluginName;
    PostAfter postAfter;
};

/** One of the worker plug-in's parameters. It answers HostedParameter and HostedParameterGroup with
    what the worker read from the plug-in (its own ID, automatable flag and group: a VST3 ParamID and
    unit path, a CLAP id and module, an LV2 port symbol and port group, an Audio Unit parameter ID and
    clump), so describeParameters keys it by that ID, not by where this build lists it. */
class IsolatedPluginProxy::RemoteParameter final : public cr::Parameter, public HostedParameter,
                                                   public HostedParameterGroup, public HiddenParameter
{
public:
    RemoteParameter (IsolatedPluginProxy& ownerToUse, ParameterMetadata metadataToUse)
        : owner (ownerToUse),
          metadata (std::move (metadataToUse)),
          value (std::make_shared<std::atomic<float>>(metadata.value))
    {
    }

    std::shared_ptr<std::atomic<float>> mirror()const{return value;}
    float getValue() const override { return value->load (std::memory_order_acquire); }
    void setValue (float newValue) override
    {
        const auto normal = std::clamp (newValue, 0.0f, 1.0f);
        // Keep the host command separate from the display mirror, which worker feedback
        // updates too. Both delivery paths must see the same value for a given revision.
        // The command is published before the mirror: a worker reading that took its snapshot
        // of the mirror before this store then fails its exchange (fromWorkerBlock), and one
        // that checks the revision after the publish skips the reading.
        auto previous = hostEdit.load();
        std::uint64_t next;
        do {
            next = ((previous + (std::uint64_t { 1 } << 32)) & 0xffffffff00000000ULL)
                 | std::bit_cast<std::uint32_t> (normal);
        } while (! hostEdit.compare_exchange_weak (previous, next));
        value->store (normal, std::memory_order_release);
    }
    // Published with the dirty bit. The last writer determines whether this
    // tick should refresh just the display or also report an edit.
    std::atomic<bool> playback { false };
    AutomationTouch touch;
    std::atomic<bool> handLabel { false };

    /** The page, a hardware control, a macro: a write the listeners hear of, as the old
        parameter's did. Plain setValue updates the mirror without notifying listeners. */
    void setValueNotifyingHost (float newValue) override
    {
        touch.hostEdit (cb::counterMs());
        owner.timedParameters->requestRefresh (index);
        handLabel.store (true);
        setValue (newValue);
        owner.markParameterChanged (index);
    }
    void beginChangeGesture() override { touch.hostGesture (true, cb::counterMs()); owner.queueGesture (index, true); }
    void endChangeGesture() override   { touch.hostGesture (false, cb::counterMs()); owner.queueGesture (index, false); }
    float getDefaultValue() const override { return metadata.defaultValue; }
    std::string getName (int maximumLength) const override
    {
        return firstCharacters (metadata.name, maximumLength);
    }
    std::string getLabel() const override { return metadata.label; }
    /** The parameter's group, "Outer / Inner"; empty when the plug-in gives none. */
    std::string groupPath() const override { return metadata.group; }
    std::string getText (float normalisedValue, int maximumLength) const override
    {
        return owner.parameterText (index, normalisedValue, maximumLength);
    }
    int getNumSteps() const override { return metadata.steps; }
    bool isDiscrete() const override { return metadata.discrete; }
    bool isBoolean() const override { return metadata.discrete && metadata.steps == 2; }
    bool isAutomatable() const override { return metadata.automatable; }
    bool isHidden() const override { return metadata.hidden; }
    float getValueForText (const std::string& text) const override
    {
        return owner.parameterValueFromText (metadata.index, text);
    }
    std::string getParameterID() const override { return metadata.id; }

    ParameterEvent hostCommand() const noexcept
    {
        const auto edit = hostEdit.load();
        return { static_cast<std::uint32_t> (metadata.index), 0,
                 std::bit_cast<float> (static_cast<std::uint32_t> (edit)), parameterValue,
                 static_cast<std::uint32_t> (edit >> 32) };
    }
    std::uint32_t flushedRevision = 0; // serialized by requestLock

    /** A value the worker returned with a block (audio thread). Taken only if no write of ours
        is newer than what the worker had seen (`sentRevision`, and not sent in this very block),
        and only if the mirror has not been written since the reading began. */
    void fromWorkerBlock (float newValue, std::uint32_t sentRevision, bool sentThisBlock) noexcept
    {
        const auto normal = std::clamp (newValue, 0.0f, 1.0f);
        auto snapshot = value->load (std::memory_order_acquire);
        if (sentThisBlock || static_cast<std::uint32_t> (hostEdit.load() >> 32) != sentRevision || snapshot == normal)
            return;
        if (value->compare_exchange_strong (snapshot, normal, std::memory_order_acq_rel))
            owner.markParameterChanged (index);
    }

    /** A value read back from the worker outside the audio path (a state or program load). */
    void setFromWorker (float newValue) noexcept
    {
        // As the old parameter did, tell the listeners when this changed the value; on the
        // audio thread that is a mark, and they hear of it from deliverPendingChanges.
        const auto normal = std::clamp (newValue, 0.0f, 1.0f);
        if (value->exchange (normal, std::memory_order_acq_rel) != normal)
            owner.markParameterChanged (index);
    }

private:
    IsolatedPluginProxy& owner;
    const ParameterMetadata metadata;
    std::shared_ptr<std::atomic<float>> value;
    std::atomic<std::uint64_t> hostEdit { 0 };
};

// ported: the vendor editor's host component (RemoteEditor) was here: a GUI component the worker
// parented its editor window into, kept over the pane, polled for the editor's size and state.
// It belonged to the old GUI toolkit and is not carried over; its protocol (sendEditorOpen,
// sendEditorStatus, sendEditorClose, sendEditorInput, requestEditorSnapshotPng) is public on the
// proxy for the window code that comes next.

void IsolatedPluginProxy::setMessageThread (std::thread::id id) noexcept
{
    messageThreadId().store (id);
}

IsolatedPluginProxy::Metadata IsolatedPluginProxy::parseMetadata (const cv::Value& value,
                                                                  std::string& error)
{
    Metadata result;
    error.clear();
    if (! value.isObject() || ! boolOf (propOr (value, "ok", false)))
    {
        error = textOf (propOr (value, "error", "worker returned invalid metadata"));
        return result;
    }
    result.name = textOf (propOr (value, "name", "Isolated plug-in"));
    result.inputs = std::clamp (intOf (propOr (value, "inputs", 0)), 0, static_cast<int> (maxSupportedChannels));
    result.outputs = std::clamp (intOf (propOr (value, "outputs", 0)), 0, static_cast<int> (maxSupportedChannels));
    result.acceptsMidi = boolOf (propOr (value, "acceptsMidi", false));
    result.producesMidi = boolOf (propOr (value, "producesMidi", false));
    result.midiEffect = boolOf (propOr (value, "midiEffect", false));
    result.hasEditor = boolOf (propOr (value, "hasEditor", false));
    result.floatingEditorOnly = boolOf (propOr (value, "floatingEditorOnly", false));
    result.editorNote = firstCharacters (textOf (prop (value, "editorNote")), 512);
    result.supportsDouble = boolOf (propOr (value, "doublePrecision", false));
    result.crashDumpsAvailable = boolOf (propOr (value, "crashDumpsAvailable", false));
    result.crashDumpError = firstCharacters (textOf (prop (value, "crashDumpError")), 512);
    result.workerBuildSha256 = txt::toLowerCase (textOf (prop (value, "workerBuildSha256")));
    result.latencySamples = std::max (0, intOf (propOr (value, "latencySamples", 0)));
    result.tailSeconds = std::max (0.0, doubleOf (propOr (value, "tailSeconds", 0.0)));

    if (const auto* programs = arrayOf (prop (value, "programNames")))
        for (const auto& program : *programs)
            result.programNames.push_back (firstCharacters (textOf (program), 256));
    if (result.programNames.empty())
        result.programNames.emplace_back ("Default");
    result.currentProgram = std::clamp (intOf (propOr (value, "currentProgram", 0)),
                                        0, static_cast<int> (result.programNames.size()) - 1);

    if (const auto* parameters = arrayOf (prop (value, "parameters")))
        for (const auto& item : *parameters)
        {
            ParameterMetadata parameter;
            parameter.index = intOf (propOr (item, "index", (int) result.parameters.size()));
            parameter.id = textOf (prop (item, "id"));   // empty: describeParameters makes it "#<index>"
            parameter.name = textOf (propOr (item, "name", parameter.id));
            parameter.group = textOf (prop (item, "group"));
            parameter.label = textOf (prop (item, "label"));
            parameter.value = std::clamp ((float) doubleOf (propOr (item, "value", 0.0)), 0.0f, 1.0f);
            parameter.defaultValue = std::clamp ((float) doubleOf (propOr (item, "defaultValue", 0.0)), 0.0f, 1.0f);
            parameter.steps = std::max (2, intOf (propOr (item, "steps", defaultNumParameterSteps)));
            parameter.discrete = boolOf (propOr (item, "discrete", false));
            parameter.automatable = boolOf (propOr (item, "automatable", true));
            parameter.hidden = boolOf (propOr (item, "hidden", false));
            result.parameters.push_back (std::move (parameter));
        }

    if (result.outputs == 0 && ! result.midiEffect)
        error = "isolated plug-in exposes neither audio output nor MIDI-effect output";
    return result;
}

IsolatedPluginProxy::IsolatedPluginProxy (Metadata metadataToUse,
                                          std::unique_ptr<Connection> connectionToUse,
                                          int initialBlockSize, double initialRate)
    : metadata (std::move (metadataToUse)),
      connection (std::move (connectionToUse)), programNames (metadata.programNames),
      currentProgram (metadata.currentProgram)
{
    // "Effect" here means pass the preceding block through when the worker is late. MIDI-only
    // effects need that policy just as much as audio inserts do; only instruments must fail
    // silent, including instruments that expose a sidechain input.
    const auto effect = ! metadata.instrument;
    blockBridge = std::make_unique<PluginWorkerBlockBridge> (
        connection->mapping->dataPlane(), effect,
        PluginWorkerBlockBridge::ChannelCounts {
            static_cast<std::uint32_t> (metadata.inputs),
            static_cast<std::uint32_t> (metadata.outputs) });
    blockBridge->prepareParameterHistory (metadata.parameters.size());
    blockBridge->setPipelineLatency (static_cast<std::uint32_t> (initialBlockSize), initialRate);
    remoteParameters.reserve (metadata.parameters.size());
    sentParameterRevisions.resize (metadata.parameters.size());
    sentParameterBlocks.resize (metadata.parameters.size());
    pendingParameterEvents.resize (maxParameterEventsPerBlock);
    timedParameters->prepare (metadata.parameters.size());
    workerGestures.prepare (metadata.parameters.size());
    changedParameterWordCount = (metadata.parameters.size() + 63) / 64;
    changedParameterWords = std::make_unique<std::atomic<std::uint64_t>[]> (changedParameterWordCount);
    for (const auto& parameter : metadata.parameters)
    {
        auto remote = std::make_unique<RemoteParameter> (*this, parameter);
        remote->index = static_cast<int> (remoteParameters.size());   // ported: was addParameter's
        remoteParameters.push_back (remote.get());
        ownedParameters.push_back (std::move (remote));
    }
    streamRate = initialRate;
    pluginLatency.store (metadata.latencySamples);
    preparedBlockSize.store (initialBlockSize);
    latencySamples.store (metadata.latencySamples + initialBlockSize);
}

IsolatedPluginProxy::~IsolatedPluginProxy()
{
    labels.stop();
    alive->store (false);
    if (connection == nullptr)
        return;
    if (processFailed())
    {
        const auto reason = static_cast<PluginWorkerBlockBridge::FailureReason> (workerFailureReason.load());
        auto detail = PluginWorkerBlockBridge::failureReasonText (reason)
                    + " period_ms=" + std::to_string (failurePeriodMs);
        // The worker may still be running. This is a lower bound at detection.
        if (failureAgeMs > 0)
            detail += " outstanding_ms=" + std::to_string (failureAgeMs)
                    + " late_by_at_least_ms=" + std::to_string (std::max (0.0, failureAgeMs - failurePeriodMs));
        logDiagnostic ("audio_block_failed", detail);
    }
    logDiagnostic ("shutdown_requested");
    try
    {
        Bytes ignored;
        std::string error;
        request (MessageType::shutdown, {}, MessageType::shutdown, ignored, 300, error);
    }
    catch (...) {}
    if (connection->process != nullptr && ! connection->process->waitForProcessToFinish (500))
        connection->process->kill();
}

void IsolatedPluginProxy::terminateWorker() noexcept
{
    controlFailed.store (true, std::memory_order_release);
    if (connection == nullptr || connection->process == nullptr)
        return;
    if (connection->process->isRunning())
    {
        const auto reason = static_cast<PluginWorkerBlockBridge::FailureReason> (
            workerFailureReason.load (std::memory_order_acquire));
        logDiagnostic ("failed_worker_terminated",
                       "the rack consumed this worker's failure edge; "
                           + PluginWorkerBlockBridge::failureReasonText (reason));
        connection->process->kill();
    }
    else
    {
        logDiagnostic ("worker_exited",
                       "exit code " + std::to_string (connection->process->getExitCode()));
    }
}

void IsolatedPluginProxy::setFailSilent (bool silent) noexcept
{
    blockBridge->setFailSilent (silent);
}

double IsolatedPluginProxy::workerLoadPercent() const noexcept
{
    if (connection == nullptr || connection->mapping == nullptr || ! workerIsRunning()) return -1.0;
    const auto value = connection->mapping->dataPlane().getHeader()->processorLoad.load (std::memory_order_relaxed);
    return value == 0 ? -1.0 : (value - 1) * 0.1;
}

bool IsolatedPluginProxy::workerIsRunning() const noexcept
{
    return processIsAlive() && ! controlFailed.load (std::memory_order_acquire);
}

bool IsolatedPluginProxy::processIsAlive() const noexcept
{
    if (connection == nullptr || connection->process == nullptr || ! connection->process->isRunning())
    {
        blockBridge->notifyWorkerExit();
        return false;
    }
    return true;
}

void IsolatedPluginProxy::launchAsync (const fs::path& workerExecutable,
                                       const fs::path& temporaryDirectory,
                                       const std::string& descriptionXml,
                                       double sampleRate, int blockSize,
                                       Completion completion,
                                       Post post, PostAfter postAfter)
{
    auto completionHolder = std::make_shared<Completion> (std::move (completion));
    const auto generation = []
    {
        std::random_device device;
        std::uniform_int_distribution<std::uint32_t> pick (1, 0x7fffffff - 1);
        return pick (device);
    }();
    const auto diagnosticLog = LiveWorkerDiagnostics::currentFile (
        temporaryDirectory.parent_path());
    const auto deliver = [post, completionHolder] (std::unique_ptr<cr::Processor> result, std::string error)
    {
        // ported: was the old framework's callAsync onto the message thread.
        auto shared = std::make_shared<std::unique_ptr<cr::Processor>> (std::move (result));
        auto call = [completionHolder, shared, error]() mutable
        {
            (*completionHolder) (std::move (*shared), error);
        };
        if (post) post (std::move (call));
        else call();
    };
    try
    {
        std::thread ([workerExecutable, temporaryDirectory, descriptionXml, sampleRate, blockSize,
                      generation, diagnosticLog, deliver, postAfter]() mutable
        {
            std::string error;
            std::unique_ptr<cr::Processor> result;
            std::string pluginName;
            LiveWorkerDiagnostics::append (diagnosticLog, "launch_requested", generation);
            std::error_code fileError;
            if (! std::isfinite (sampleRate) || sampleRate <= 0.0 || blockSize <= 0
                || blockSize > static_cast<int> (maxSupportedFrames))
                error = "invalid live plug-in worker audio configuration";
            else if (! fs::is_regular_file (workerExecutable, fileError))
                error = "live plug-in worker not found: " + pathText (workerExecutable);
            else if (auto workerBytes = cb::readFile (workerExecutable); ! workerBytes.has_value())
                error = "live plug-in worker could not be fingerprinted";
            else
            {
                const auto workerBuildSha256 = cl::sha256Hex (*workerBytes);
                workerBytes.reset();
                // ported: the old framework read the whole description; the launch needs only its
                // name, whether it is an instrument and its channel counts, read here from the
                // PLUGIN element's attributes. The XML itself goes to the worker as it came.
                const auto xmlDescription = xml::parse (descriptionXml);
                if (! xmlDescription.has_value() || ! xmlDescription->hasTagName ("PLUGIN"))
                    error = "unreadable plug-in description";
                else
                {
                    const auto& description = *xmlDescription;
                    const auto isInstrument = description.getBoolAttribute ("isInstrument");
                    const auto numInputChannels = description.getIntAttribute ("numInputs");
                    const auto numOutputChannels = description.getIntAttribute ("numOutputs");
                    pluginName = description.getStringAttribute ("name");
                    DataPlaneConfig config;
                    // A DAW or audio device may re-prepare an existing graph with a larger block.
                    // Shared mappings cannot grow safely under a live worker, so reserve the
                    // protocol's declared ceiling once instead of turning that routine change
                    // into a false processor crash above the launch-time block size.
                    config.maxFrames = maxSupportedFrames;
                    config.maxInputChannels = static_cast<std::uint32_t> (std::clamp (
                        std::max (numInputChannels, isInstrument ? 0 : 2),
                        0, static_cast<int> (maxSupportedChannels)));
                    config.maxOutputChannels = static_cast<std::uint32_t> (std::clamp (
                        std::max (numOutputChannels, 2),
                        1, static_cast<int> (maxSupportedChannels)));
                    config.maxParameterEvents = maxParameterEventsPerBlock;
                    config.maxMidiBytes = maxSupportedMidiBytes;

                    auto connection = std::make_unique<Connection>();
                    connection->generation = generation;
                    connection->names = SharedMemoryNames::createUnique();
                    connection->mapping = std::make_unique<SharedDataPlaneMapping>();
                    connection->control = std::make_unique<PluginWorkerControlChannel>();
                    connection->job = std::make_unique<PluginWorkerJob>();
                    connection->process = std::make_unique<ChildProcess>();
                    connection->diagnosticLog = diagnosticLog;
                    connection->pluginName = pluginName;
                    connection->postAfter = postAfter;
                    const auto jobName = connection->names.mapping + "-job";
                    const auto ipcReady =
                       #if defined (_WIN32)
                        connection->job->createHost (jobName, error) &&
                       #endif
                        connection->mapping->createHost (
                            connection->names, config, generation, error)
                        && connection->control->createHost (connection->names.controlPipe, error);
                    if (ipcReady)
                    {
                        std::error_code directoryError;
                        fs::create_directories (temporaryDirectory, directoryError);
                        if (! fs::is_directory (temporaryDirectory, directoryError))
                            error = "could not create the plug-in worker staging directory";
                        else
                        {
                            const auto descriptionFile = temporaryDirectory / (
                                "worker-description-" + cb::uuid() + ".xml");
                            if (! writeTextAtomically (descriptionFile, descriptionXml))
                                error = "could not stage the plug-in description for its worker";
                            else
                            {
                                char rateText[64];
                                std::snprintf (rateText, sizeof (rateText), "%.8f", sampleRate);
                                StringList arguments;
                                arguments.push_back (pathText (workerExecutable));
                                arguments.push_back ("--run");
                                arguments.push_back (std::to_string (generation));
                                arguments.push_back (connection->names.mapping);
                                arguments.push_back (connection->names.inputReady);
                                arguments.push_back (connection->names.outputReady);
                                arguments.push_back (connection->names.controlPipe);
                                arguments.push_back (pathText (descriptionFile));
                                arguments.push_back ("-");
                                arguments.push_back (rateText);
                                arguments.push_back (std::to_string (blockSize));
                                arguments.push_back (jobName);
                                arguments.push_back (pathText (temporaryDirectory.parent_path() / "crash-dumps"));
                                arguments.push_back (workerBuildSha256);
                                arguments.push_back (std::to_string (currentProcessId()));

                                if (! connection->process->start (arguments, false))
                                    error = "could not launch the live plug-in worker";
                                else
                                {
                                    LiveWorkerDiagnostics::append (
                                        diagnosticLog, "process_started", generation, pluginName);
                                    // Waited for in short turns, so a worker that has died
                                    // (a plug-in crashing as it loads) is noticed at once and
                                    // not after the whole fifteen seconds. A turn that ran out
                                    // keeps what it had read of the frame.
                                    DecodeResult hello;
                                    const auto helloDeadline = cb::counterMs() + 15'000.0;
                                    bool workerGone = false;
                                    for (;;)
                                    {
                                        const int turnMs = workerGone ? 50 : 200;
                                        const auto turnBegan = cb::counterMs();
                                        hello = connection->control->receive (turnMs);
                                        // Only a wait that ran out is worth another turn; a
                                        // frame that is wrong is an answer.
                                        if (hello || workerGone || cb::counterMs() >= helloDeadline
                                            || (hello.error.find ("timed out") == std::string::npos
                                                && hello.error.find ("incomplete") == std::string::npos))
                                            break;
                                        // A pipe that refuses or has broken answers as a wait that
                                        // ran out, and at once: with nothing waited between, the
                                        // turns took a whole core until the worker was seen gone
                                        // or the fifteen seconds were up.
                                        if (cb::counterMs() - turnBegan < turnMs / 2)
                                            std::this_thread::sleep_for (std::chrono::milliseconds (10));
                                        // Gone: one more short read, for the reason it may have
                                        // written on its way out.
                                        workerGone = ! connection->process->isRunning();
                                    }
                                    if (! hello && workerGone)
                                        error = "the plug-in worker ended before it answered (exit code "
                                                    + std::to_string (connection->process->getExitCode()) + ")";
                                    else if (! hello)
                                        error = ! hello.error.empty() ? hello.error
                                                                      : "invalid worker handshake";
                                    else if (hello.message.type == MessageType::error)
                                    {
                                        std::string jsonError;
                                        const auto json = decodeJsonPayload (hello.message, jsonError);
                                        error = ! jsonError.empty() ? jsonError
                                            : textOf (propOr (json, "error", "worker could not create plug-in"));
                                    }
                                    else if (hello.message.type != MessageType::createReply
                                             || ! belongsToGeneration (hello.message, generation))
                                        error = "invalid worker handshake";
                                    else
                                    {
                                        std::string jsonError;
                                        const auto json = decodeJsonPayload (hello.message, jsonError);
                                        auto metadata = parseMetadata (json, jsonError);
                                        if (jsonError.empty()
                                            && metadata.workerBuildSha256 != workerBuildSha256)
                                            jsonError = "live-worker build fingerprint mismatch";
                                        if (! jsonError.empty())
                                            error = jsonError;
                                        else
                                        {
                                            metadata.instrument = isInstrument;
                                            LiveWorkerDiagnostics::append (
                                                diagnosticLog, "worker_ready", generation,
                                                pluginName,
                                               #if defined (_WIN32)
                                                "Windows job limit "
                                                    + std::to_string (PluginWorkerJob::
                                                        maximumAssociatedProcesses)
                                                    + " processes; minidumps "
                                               #else
                                                std::string ("Linux process isolation; minidumps ")
                                               #endif
                                                    + (metadata.crashDumpsAvailable
                                                         ? std::string ("ready")
                                                         : std::string ("unavailable: ")
                                                             + metadata.crashDumpError)
                                                    + "; build "
                                                    + metadata.workerBuildSha256.substr (0, 12)
                                                    + "; "
                                                    + std::to_string (metadata.inputs) + " inputs, "
                                                    + std::to_string (metadata.outputs) + " outputs, "
                                                    + std::to_string (static_cast<int> (
                                                        metadata.parameters.size()))
                                                    + " parameters");
                                            result.reset (new IsolatedPluginProxy (
                                                std::move (metadata), std::move (connection), blockSize, sampleRate));
                                        }
                                    }
                                }
                            }
                            std::error_code removeError;
                            fs::remove (descriptionFile, removeError);
                        }
                    }
                }
            }
            if (result == nullptr && ! error.empty())
                LiveWorkerDiagnostics::append (diagnosticLog, "launch_failed", generation,
                                               pluginName, error);
            deliver (std::move (result), error);
        }).detach();
    }
    catch (const std::exception&)
    {
        LiveWorkerDiagnostics::append (diagnosticLog, "launch_thread_failed", generation,
                                       {}, "could not start the launch thread");
        deliver (nullptr, "could not start the plug-in worker launch thread");
    }
}

bool IsolatedPluginProxy::request (MessageType type, const Bytes& payload,
                                   MessageType expectedReply, Bytes& reply,
                                   int timeoutMs, std::string& error, bool retryBusy)
{
    if (processFailed())
    {
        error = "plug-in worker failed during audio processing";
        return false;
    }
    const std::scoped_lock lock (requestLock);
    struct ActivityEndStamp
    {
        std::atomic<std::int64_t>& destination;
        ~ActivityEndStamp()
        {
            destination.store (cb::nowMs(), std::memory_order_release);
        }
    } activityEndStamp { lastControlActivityMs };
    lastControlActivityMs.store (cb::nowMs(), std::memory_order_release);
    error.clear();
    const auto deadline = cb::counterMs() + timeoutMs;
    const auto remaining = [deadline]
    {
        return static_cast<int> (std::ceil (deadline - cb::counterMs()));
    };
    constexpr int busyRetryDelayMs = 100;
    bool loggedBusy = false;

    // The whole of `timeoutMs` is a budget, not one wait: a "busy:" reply spends a little of
    // it and tries again with a fresh request, and a reply to a request this side had already
    // given up on is discarded rather than mistaken for this one. Both are the worker being
    // slow, which is not the worker being dead — and only the deadline decides dead.
    for (;;)
    {
        if (processFailed())
        {
            error = "plug-in worker failed during audio processing";
            return false;
        }
        if (! processIsAlive() || connection->control == nullptr)
        {
            controlFailed.store (true, std::memory_order_release);
            error = "plug-in worker is not running";
            logDiagnostic ("control_unavailable", error);
            return false;
        }
        Message requestMessage;
        requestMessage.type = type;
        requestMessage.generation = connection->generation;
        requestMessage.requestId = nextRequestId.fetch_add (1, std::memory_order_relaxed);
        requestMessage.payload = payload;
        if (! connection->control->send (requestMessage, std::max (1, remaining()), error,
                                         [this] { return processFailed() || ! processIsAlive(); }))
        {
            controlFailed.store (true, std::memory_order_release);
            processIsAlive();  // A disconnected pipe may have failed before its first timeout.
            logDiagnostic ("control_send_failed", error);
            return false;
        }

        DecodeResult response;
        for (;;)
        {
            response = receiveWhileAnsweringWindowMessages (std::max (1, remaining()));
            if (! response)
            {
                controlFailed.store (true, std::memory_order_release);
                error = response.error;
                logDiagnostic ("control_receive_failed",
                               error + " (message type " + std::to_string ((int) type) + ", budget "
                                   + std::to_string (timeoutMs) + " ms)");
                return false;
            }
            if (! belongsToGeneration (response.message, connection->generation))
            {
                controlFailed.store (true, std::memory_order_release);
                error = "stale or mismatched plug-in worker reply";
                logDiagnostic ("control_reply_mismatch", error + " (wrong generation)");
                return false;
            }
            if (response.message.requestId == requestMessage.requestId)
                break;
            if (response.message.requestId < requestMessage.requestId)
            {
                // Answered after its deadline. Nobody is waiting for it any more; the one
                // being waited for is still coming.
                logDiagnostic ("stale_reply_discarded",
                               "request " + std::to_string (response.message.requestId)
                                   + " answered after its deadline");
                continue;
            }
            controlFailed.store (true, std::memory_order_release);
            error = "stale or mismatched plug-in worker reply";
            logDiagnostic ("control_reply_mismatch", error);
            return false;
        }

        if (response.message.type == MessageType::error)
        {
            std::string jsonError;
            const auto json = decodeJsonPayload (response.message, jsonError);
            error = ! jsonError.empty() ? jsonError
                                        : textOf (propOr (json, "error", "worker operation failed"));
            if (retryBusy && txt::startsWith (error, "busy:")
                && remaining() > busyRetryDelayMs * 2)
            {
                if (! loggedBusy)
                {
                    loggedBusy = true;
                    logDiagnostic ("worker_busy_retrying",
                                   error + " (message type " + std::to_string ((int) type) + ")");
                }
                waitAnsweringWindowMessages (busyRetryDelayMs);
                continue;
            }
            if (type == MessageType::parameterText && txt::startsWith (error, "busy:")) return false;
            logDiagnostic ("worker_operation_failed",
                           error + " (message type " + std::to_string ((int) type) + ")");
            return false;
        }
        if (response.message.type != expectedReply)
        {
            controlFailed.store (true, std::memory_order_release);
            error = "unexpected plug-in worker reply";
            logDiagnostic ("control_reply_unexpected", error);
            return false;
        }
        reply = response.message.payload;
        return true;
    }
}

void IsolatedPluginProxy::logDiagnostic (const std::string& event,
                                         const std::string& detail) const
{
    if (connection != nullptr)
        LiveWorkerDiagnostics::append (connection->diagnosticLog, event,
                                       connection->generation, connection->pluginName, detail);
}

bool IsolatedPluginProxy::applyParameterValues (const Bytes& payload,
                                                 std::string& error)
{
    Message message;
    message.payload = payload;
    const auto json = decodeJsonPayload (message, error);
    const auto& programValue = prop (json, "currentProgram");
    const auto& valuesValue = prop (json, "parameters");
    const auto* values = arrayOf (valuesValue);
    if (! error.empty() || ! json.isObject() || values == nullptr
        || ! programValue.isInt()
        || values->size() != remoteParameters.size())
    {
        if (error.empty())
            error = "plug-in worker returned an invalid parameter snapshot";
        return false;
    }

    for (const auto& value : *values)
    {
        if (! value.isInt() && ! value.isDouble() && ! value.isBool())
        {
            error = "plug-in worker returned a non-numeric parameter value";
            return false;
        }
    }

    for (size_t index = 0; index < values->size(); ++index)
    {
        auto* parameter = remoteParameters[index];
        parameter->setFromWorker (static_cast<float> (doubleOf ((*values)[index])));
    }
    currentProgram.store (std::clamp (intOf (programValue), 0, static_cast<int> (programNames.size()) - 1),
                          std::memory_order_release);
    return true;
}

bool IsolatedPluginProxy::flushParameterValues (int timeoutMs, std::string& error)
{
    const std::scoped_lock stateGuard (requestLock);
    cv::Array edits;
    std::vector<ParameterEvent> pending;
    for (auto* parameter : remoteParameters)
    {
        const auto command = parameter->hostCommand();
        if (command.revision == parameter->flushedRevision)
            continue;
        pending.push_back (command);
        cv::Array entry { static_cast<int> (command.parameterIndex),
                          static_cast<long long> (command.revision),
                          static_cast<double> (command.normalizedValue) };
        edits.push_back (cv::Value (std::move (entry)));
    }
    if (pending.empty())
        return true;

    cv::Object object;
    object.set ("edits", std::move (edits));
    Bytes reply;
    if (! request (MessageType::setParameter, jsonPayload (cv::Value (std::move (object))),
                   MessageType::setParameter, reply, timeoutMs, error))
        return false;
    for (const auto& edit : pending)
        remoteParameters[edit.parameterIndex]->flushedRevision = edit.revision;
    return true;
}

bool IsolatedPluginProxy::requestAndSyncParameters (MessageType type,
                                                     const Bytes& payload,
                                                     int timeoutMs, std::string& error,
                                                     Bytes* replyOut)
{
    Bytes reply;
    if (! flushParameterValues (timeoutMs, error)
        || ! request (type, payload, type, reply, timeoutMs, error))
        return false;
    if (! applyParameterValues (reply, error))
        return false;
    if (replyOut != nullptr) *replyOut = std::move (reply);
    return true;
}

void IsolatedPluginProxy::requestOrThrow (MessageType type, const Bytes& payload,
                                          MessageType expectedReply, int timeoutMs)
{
    Bytes ignored;
    std::string error;
    if (! request (type, payload, expectedReply, ignored, timeoutMs, error))
        throwFailure (error);
}

void IsolatedPluginProxy::prepareToPlay (double sampleRate, int blockSize)
{
    if (! std::isfinite (sampleRate) || sampleRate <= 0.0 || blockSize <= 0
        || blockSize > static_cast<int> (
            connection->mapping->dataPlane().config().maxFrames))
        throwFailure ("audio block exceeds the live-worker mapping");
    cv::Object object;
    object.set ("sampleRate", sampleRate);
    object.set ("blockSize", blockSize);
    requestOrThrow (MessageType::prepare, jsonPayload (cv::Value (std::move (object))),
                    MessageType::prepare, 5000);
    streamRate = sampleRate;
    blockBridge->setPipelineLatency (static_cast<std::uint32_t> (blockSize), sampleRate);
    // The worker read the plug-in's latency again as it prepared: another rate or block can
    // give another figure than the one in the handshake.
    readWorkerLatency();
    preparedBlockSize.store (blockSize, std::memory_order_release);
    latencySamples.store (pluginLatency.load (std::memory_order_acquire) + blockSize, std::memory_order_release);
    latencyChanged.store (false, std::memory_order_release);   // the rack asks latency() after a prepare
    // Seed the fallback now, while the worker's message thread is certainly free: the first
    // session save can otherwise land while an editor is being built, with nothing to hand
    // it but a failure.
    if (! hasLastKnownState)
        refreshStateCache();
}

void IsolatedPluginProxy::releaseResources()
{
    Bytes reply;
    std::string error;
    request (MessageType::release, {}, MessageType::release, reply, 1000, error);
}

void IsolatedPluginProxy::reset()
{
    std::string error;
    if (! requestAndSyncParameters (MessageType::reset, {}, 1000, error))
        throwFailure (error);
}

void IsolatedPluginProxy::setNonRealtime (bool nonRealtime) noexcept
{
    nonRealtimeMode.store (nonRealtime);

    // The rack guard calls this before EVERY audio block, to keep the vendor processor's
    // mode in step with the graph. For an in-process plug-in that is a flag write. For
    // this proxy it was a synchronous pipe round-trip on the audio thread, every block,
    // with a 500 ms budget — invisible while the worker's message thread was idle, and the
    // whole of the "slow motion" once that thread had a plug-in window to draw: each block
    // waited for the worker to say it was busy, the audio thread stalled, and everything
    // behind the request lock stalled with it. The worker is told once, and again only when
    // the answer changes, which is a render-mode switch and never per block.
    const int wanted = nonRealtime ? 1 : 0;
    if (lastSentNonRealtime.exchange (wanted, std::memory_order_acq_rel) == wanted)
        return;
    try
    {
        Bytes payload (1, static_cast<std::uint8_t> (wanted));
        Bytes reply;
        std::string error;
        request (MessageType::setNonRealtime, payload, MessageType::setNonRealtime,
                 reply, 500, error);
    }
    catch (...) {}
}

std::span<const ParameterEvent> IsolatedPluginProxy::collectParameterEvents() noexcept
{
    if (remoteParameters.empty() || pendingParameterEvents.empty())
        return {};

    size_t count = 0;
    size_t inspected = 0;
    while (inspected < std::min (remoteParameters.size(), maxParameterInspectionsPerBlock)
           && count < pendingParameterEvents.size())
    {
        const auto index = parameterScanCursor;
        parameterScanCursor = (parameterScanCursor + 1) % remoteParameters.size();
        ++inspected;
        const auto command = remoteParameters[index]->hostCommand();
        if (command.revision == sentParameterRevisions[index])
            continue;
        auto outgoing = command;
        if (remoteParameters[index]->playback.load()) outgoing.flags |= parameterAutomation;
        pendingParameterEvents[count++] = outgoing;
        // Mark only events that fit this block as sent. The round-robin cursor resumes after
        // the last emitted parameter, so an inventory larger than the shared-memory capacity
        // is delivered over later blocks without losing or starving its high indexes.
        sentParameterRevisions[index] = command.revision;
        sentParameterBlocks[index] = blocksSent;
    }
    const auto now = cb::counterMs();
    for (const auto& point : timedParameters->finish())
    {
        auto& parameter = *remoteParameters[static_cast<size_t> (point.parameter)];
        if (parameter.touch.suspended (now))
        {
            timedParameters->requestRefresh (point.parameter);
            continue;
        }
        const auto before = parameter.getValue();
        parameter.setValue (point.value);
        if (before != parameter.getValue())
            markParameterChanged (point.parameter, true);
        // If even the worker's wire limit is exhausted, the ordinary revision
        // scan delivers the final value on a later block.
        if (count == pendingParameterEvents.size())
            continue;
        auto event = parameter.hostCommand();
        event.flags |= parameterAutomation;
        event.sampleOffset = static_cast<std::uint32_t> (point.offset);
        pendingParameterEvents[count++] = event;
        sentParameterRevisions[static_cast<size_t> (point.parameter)] = event.revision;
        sentParameterBlocks[static_cast<size_t> (point.parameter)] = blocksSent;
    }
    std::sort(pendingParameterEvents.begin(),pendingParameterEvents.begin()+(std::ptrdiff_t)count,[](const auto& a,const auto& b){
        if(a.sampleOffset!=b.sampleOffset)return a.sampleOffset<b.sampleOffset;
        if(a.parameterIndex!=b.parameterIndex)return a.parameterIndex<b.parameterIndex;
        return a.revision<b.revision;
    });
    return { pendingParameterEvents.data(), count };
}

void IsolatedPluginProxy::setTransportSource (std::function<PluginWorkerBlockBridge::TransportState()> source)
{
    transportSource = std::move (source);
}

PluginWorkerBlockBridge::TransportState IsolatedPluginProxy::captureTransport() const noexcept
{
    // ported: the old processor asked its play head for the time in samples, the position in
    // quarter notes, the tempo and the play, record and loop states, and set the matching
    // transport flags; the transport source answers all of that at once now.
    if (transportSource)
    {
        try { return transportSource(); }
        catch (...) {}
    }
    return {};
}

void IsolatedPluginProxy::applyWorkerParameterEvents (const PluginWorkerBlockBridge::Result& result) noexcept
{
    if (! result.workerOutputUsed || result.outputParameterEvents == 0)
        return;
    const auto block = connection->mapping->dataPlane().slotForSequence (result.renderedSequence);
    const auto events = block.outputParameterCapacity();
    for (std::uint32_t index = 0; index < result.outputParameterEvents; ++index)
    {
        // A copy: the worker can write here, so what is checked must be what is used.
        const auto event = events[index];
        if (event.parameterIndex >= remoteParameters.size())
            continue;
        // A host write can supersede the value without cancelling the editor's touch.
        if (event.flags & (parameterGestureBegin | parameterGestureEnd))
        {
            if (event.flags & parameterGestureBegin) workerGestures.mark (event.parameterIndex, true);
            if (event.flags & parameterGestureEnd)   workerGestures.mark (event.parameterIndex, false);
            workerGesturesPending.store (true, std::memory_order_release);
        }
        auto& parameter = *remoteParameters[event.parameterIndex];
        const auto now = cb::counterMs();
        if (event.flags & parameterGestureBegin) parameter.touch.editorGesture (true, now);
        if (event.flags & parameterGestureEnd) parameter.touch.editorGesture (false, now);
        const bool overrideLane = (event.flags & parameterEditorOverride) && parameter.playback.load();
        if (overrideLane || (result.outputParameterEvents == 1 && parameter.getValue() != event.normalizedValue
                             && sentParameterBlocks[event.parameterIndex] != blocksSent))
        {
            parameter.touch.editorEdit (now);
            parameter.handLabel.store (true);
            timedParameters->requestRefresh (static_cast<int> (event.parameterIndex));
        }
        if (event.flags & (parameterGestureBegin | parameterGestureEnd))
        {
            parameter.handLabel.store (true);
            timedParameters->requestRefresh (static_cast<int> (event.parameterIndex));
        }
        // The worker reports every value that moved, ours included, as it was at the end of
        // the block sent the call before this one. Unless our newest write went out in that
        // block or earlier, the reading is from before it (the page's slider or a modulation
        // moving faster than blocks come back) and holds a value we have already replaced:
        // taking it would put the parameter back for a block, and tell the listeners the
        // plug-in's window moved it. Measured on Dragonfly Hall with a write every 2 ms: 375
        // of 960 writes were put back, and 24 of 60 drains reported such a value.
        parameter.fromWorkerBlock (event.normalizedValue, sentParameterRevisions[event.parameterIndex],
                                   ! overrideLane && sentParameterBlocks[event.parameterIndex] == blocksSent);
    }
}

void IsolatedPluginProxy::markParameterChanged (int index, bool playback) noexcept
{
    if (index < 0 || static_cast<size_t> (index) >= remoteParameters.size())
        return;
    remoteParameters[static_cast<size_t> (index)]->playback.store (playback, std::memory_order_release);
    changedParameterWords[static_cast<size_t> (index) / 64].fetch_or (
        std::uint64_t { 1 } << (index % 64), std::memory_order_release);   // the value stored before it travels with the bit
    parametersChanged.store (true, std::memory_order_release);
}

void IsolatedPluginProxy::queueGesture (int index, bool begin)
{
    timedParameters->requestRefresh (index);
    // Bounded for a proxy nobody drains: a gesture is a hint, a value change is not lost.
    const std::scoped_lock lock (gestureLock);
    if (pendingGestures.size() < 4096)
        pendingGestures.emplace_back (index, begin);
}

void IsolatedPluginProxy::addListener (ProcessorListener* listener)
{
    const std::scoped_lock lock (listenerLock);
    if (listener != nullptr && std::find (listeners.begin(), listeners.end(), listener) == listeners.end())
        listeners.push_back (listener);
}

void IsolatedPluginProxy::removeListener (ProcessorListener* listener)
{
    const std::scoped_lock lock (listenerLock);
    std::erase (listeners, listener);
}

void IsolatedPluginProxy::deliverPendingChanges()
{
    std::vector<std::pair<int, bool>> gestures;
    {
        const std::scoped_lock lock (gestureLock);
        gestures.swap (pendingGestures);
    }
    // Take one edge per parameter per tick so a short drag brackets the coalesced
    // value even when both edges arrived before this tick. Only the UI allocates.
    if (workerGesturesPending.exchange (false, std::memory_order_acq_rel))
        for (size_t i = 0; i < remoteParameters.size(); ++i)
            if (const auto edge = workerGestures.take (i); edge != ParameterGestures::none)
            {
                gestures.emplace_back (static_cast<int> (i), edge == ParameterGestures::began);
                workerGesturesPending.store (true, std::memory_order_release);
            }
    const auto changed = parametersChanged.exchange (false, std::memory_order_acq_rel);
    const auto refreshed = labels.takeReady();
    if (! changed && gestures.empty() && refreshed.empty())
        return;

    const std::scoped_lock lock (listenerLock);
    for (const auto& [index, begin] : gestures)
        for (auto* listener : listeners)
        {
            if (begin) listener->processorParameterChangeGestureBegin (this, index);
            else       listener->processorParameterChangeGestureEnd (this, index);
        }
    for (const auto index : refreshed)
        for (auto* listener : listeners)
            listener->processorParameterLabelChanged (this, index);
    if (! changed)
        return;
    // A bit set after its word is taken here stays for the next call, and so does the flag
    // set with it.
    for (size_t word = 0; word < changedParameterWordCount; ++word)
        for (auto bits = changedParameterWords[word].exchange (0, std::memory_order_acq_rel); bits != 0;
             bits &= bits - 1)
        {
            const auto index = static_cast<int> (word * 64 + static_cast<size_t> (std::countr_zero (bits)));
            const auto& parameter = *remoteParameters[static_cast<size_t> (index)];
            const auto playback = parameter.playback.load (std::memory_order_acquire);
            const auto value = parameter.getValue();
            for (auto* listener : listeners)
            {
                if (playback) listener->processorParameterPlayback (this, index);
                else          listener->processorParameterChanged (this, index, value);
            }
        }
}

// A bounce runs faster than the plug-in may play: the block it still has is waited for, or it
// would be missing from the file. A worker that hangs costs this once; then it is given up on.
bool IsolatedPluginProxy::waitForBlockOut() noexcept
{
    const auto* shared = connection->mapping->dataPlane().getHeader();
    const auto sent = shared->latestInputSequence.load (std::memory_order_acquire);
    bool came = false;
    for (int waited = 0; waited < 5000; waited += 20)
    {
        came = connection->mapping->waitForOutput (20) == WaitResult::signalled || came;
        if (shared->latestOutputSequence.load (std::memory_order_acquire) == sent)
            return came || sent != 0;
        if (processFailed())
            break;
    }
    return came;
}

void IsolatedPluginProxy::process (cr::AudioBlock& audio, cr::MidiEvents& midi)
{
    ++blocksSent;
    const auto result = blockBridge->process (
        audio, midi, collectParameterEvents(), captureTransport(),
        [this] { return nonRealtimeMode.load (std::memory_order_relaxed) ? waitForBlockOut() : connection->mapping->waitForOutput (0) == WaitResult::signalled; },
        [this] { return connection->mapping->signalInputReady(); },
        [this] (const PluginWorkerBlockBridge::Result& late) { applyWorkerParameterEvents (late); });
    applyWorkerParameterEvents (result);
    // A plug-in whose latency changed while it plays (a look-ahead switched on): latency() answers
    // the new figure from here, and the controlling thread hears of it from takeLatencyChanged.
    if (workerLatencySettled (audio.frames()))
    {
        latencySamples.store (pluginLatency.load (std::memory_order_acquire)
                                  + preparedBlockSize.load (std::memory_order_acquire), std::memory_order_release);
        latencyChanged.store (true, std::memory_order_release);
    }
    const auto now = cb::counterMs();
    const auto period = 1000.0 * audio.frames() / streamRate;
    auto& slot = timings[result.publishedSequence % plugin_worker::dataPlaneSlotCount];
    if (! result.workerFailed)
        slot = { now, period };
    else if (! processFailed())
    {
        failurePeriodMs = period;
        if (result.failureReason == PluginWorkerBlockBridge::FailureReason::slotStillOwned && slot.periodMs > 0)
        {
            failurePeriodMs = slot.periodMs;
            failureAgeMs = now - slot.sentMs;
        }
        // The audio thread builds no string and throws nothing: the reason is kept, and the rack
        // reads processFailed() and bypasses the part (as it did on the old throw).
        workerFailureReason.store (static_cast<int> (result.failureReason),
                                   std::memory_order_release);
        workerFailed.store (true, std::memory_order_release);
    }
}

bool IsolatedPluginProxy::readWorkerLatency() noexcept
{
    const auto word = connection->mapping->dataPlane().getHeader()->pluginLatency.load (std::memory_order_acquire);
    // Whatever was being waited on is the prepare's to settle.
    latencyCandidate.store (-1, std::memory_order_relaxed);
    if (word == 0)
        return false;   // the worker has not said
    // The plug-in can write this word too: held to the most a worker reports.
    const auto latency = static_cast<int> (std::min (word - 1, maxPluginLatencySamples));
    return pluginLatency.exchange (latency, std::memory_order_acq_rel) != latency;
}

/*  Audio thread. A figure the worker gives while the plug-in plays is taken only once it has
    stood for about a tenth of a second of blocks. A plug-in whose latency keeps moving (an LV2
    latency port written every block, a look-ahead being dragged) had every figure passed on, and
    the rack lined its paths up afresh each time; now it hears of the one the plug-in comes to
    rest on. Atomics only: nothing here waits or allocates. */
bool IsolatedPluginProxy::workerLatencySettled (int frames) noexcept
{
    const auto word = connection->mapping->dataPlane().getHeader()->pluginLatency.load (std::memory_order_acquire);
    if (word == 0)
        return false;   // the worker has not said
    const auto latency = static_cast<int> (std::min (word - 1, maxPluginLatencySamples));
    if (latency == pluginLatency.load (std::memory_order_acquire))
    {
        latencyCandidate.store (-1, std::memory_order_relaxed);   // back where it was: nothing to tell
        return false;
    }
    if (latencyCandidate.load (std::memory_order_relaxed) != latency)
    {
        latencyCandidate.store (latency, std::memory_order_relaxed);
        latencyCandidateFrames.store (0, std::memory_order_relaxed);
        return false;
    }
    const auto held = latencyCandidateFrames.load (std::memory_order_relaxed) + std::max (0, frames);
    if (static_cast<double> (held) < latencySettleSeconds * streamRate)
    {
        latencyCandidateFrames.store (held, std::memory_order_relaxed);
        return false;
    }
    latencyCandidate.store (-1, std::memory_order_relaxed);
    pluginLatency.store (latency, std::memory_order_release);
    return true;
}

bool IsolatedPluginProxy::processFailed() const noexcept
{
    return workerFailed.load (std::memory_order_acquire);
}

std::string IsolatedPluginProxy::getName() const { return metadata.name; }
bool IsolatedPluginProxy::acceptsMidi() const { return metadata.acceptsMidi; }
bool IsolatedPluginProxy::producesMidi() const { return metadata.producesMidi; }
const cr::MidiEvents* IsolatedPluginProxy::producedMidi() const noexcept { return &blockBridge->producedMidi(); }
bool IsolatedPluginProxy::producedMidiLost() const noexcept { return blockBridge->producedMidiLost(); }
bool IsolatedPluginProxy::isMidiEffect() const { return metadata.midiEffect; }
bool IsolatedPluginProxy::supportsDoublePrecisionProcessing() const { return metadata.supportsDouble; }
double IsolatedPluginProxy::getTailLengthSeconds() const { return metadata.tailSeconds; }
bool IsolatedPluginProxy::hasEditor() const { return metadata.hasEditor; }

std::vector<cr::Parameter*> IsolatedPluginProxy::getParameters()
{
    return { remoteParameters.begin(), remoteParameters.end() };
}

int IsolatedPluginProxy::getNumPrograms()
{
    const std::scoped_lock lock (programLock);
    return static_cast<int> (programNames.size());
}

int IsolatedPluginProxy::getCurrentProgram()
{
    return currentProgram.load (std::memory_order_acquire);
}

void IsolatedPluginProxy::setCurrentProgram (int index)
{
    if (! isPositiveAndBelow (index, getNumPrograms()))
        return;
    cv::Object object;
    object.set ("index", index);
    std::string error;
    if (! requestAndSyncParameters (MessageType::setProgram, jsonPayload (cv::Value (std::move (object))),
                                    3000, error))
        throwFailure (error);
}

std::string IsolatedPluginProxy::getProgramName (int index)
{
    const std::scoped_lock lock (programLock);
    return isPositiveAndBelow (index, static_cast<int> (programNames.size()))
         ? programNames[static_cast<size_t> (index)] : std::string();
}

void IsolatedPluginProxy::changeProgramName (int index, const std::string& name)
{
    if (! isPositiveAndBelow (index, getNumPrograms()))
        return;
    cv::Object object;
    object.set ("index", index);
    object.set ("name", firstCharacters (name, 256));
    requestOrThrow (MessageType::changeProgramName, jsonPayload (cv::Value (std::move (object))),
                    MessageType::changeProgramName, 3000);
    const std::scoped_lock lock (programLock);
    programNames[static_cast<size_t> (index)] = firstCharacters (name, 256);
}

std::string IsolatedPluginProxy::parameterText (int index, float value, int maximumLength)
{
    auto& parameter = *remoteParameters[static_cast<size_t> (index)];
    const bool hand = parameter.handLabel.exchange (false);
    const auto text = hand || parameter.playback.load() || labels.tracking (index, value)
        ? labels.request (index, value, maximumLength, hand)
        : labels.remember (index, fetchParameterText (index, value, maximumLength));
    return text.empty() ? compactNumber (value) : firstCharacters (text, maximumLength);
}

std::string IsolatedPluginProxy::fetchParameterText (int index, float value, int maximumLength, bool background)
{
    cv::Object object;
    object.set ("index", index);
    object.set ("value", static_cast<double> (std::clamp (value, 0.0f, 1.0f)));
    object.set ("maximumLength", std::clamp (maximumLength, 1, 4096));
    if (! background && cb::counterMs() < bulkTextRetryAtMs.load (std::memory_order_relaxed))
        return {};
    // A label is decoration. The worker is told to wait almost no time for its message
    // thread — a busy plug-in costs a blank label, not the 400 ms per label that froze the
    // host in bursts of five while Spire's window was working — and the budget here is
    // short for the same reason.
    object.set ("pickUpMs", 40);
    Bytes reply;
    std::string error;
    // One label is short, but a rack asks for hundreds in a row: with Surge XT's window busy,
    // 250 ms of retries for each froze the host for over a minute. So a busy plug-in is not
    // asked again at once.

    const auto now = cb::counterMs();
    // Open is acknowledged before the GUI thread starts building. Do not
    // queue label lookups behind that build during the subsequent page refresh.
    const bool asking = ! editorOpening.load() && now >= parameterTextRetryAtMs.load (std::memory_order_relaxed);
    const bool answered = asking
        && request (MessageType::parameterText, jsonPayload (cv::Value (std::move (object))),
                    MessageType::parameterText, reply, 250, error, false);
    if (asking && ! answered)
    {
        parameterTextRetryAtMs.store (cb::counterMs() + 20.0, std::memory_order_relaxed);
        bulkTextRetryAtMs.store (cb::counterMs() + 1000.0, std::memory_order_relaxed);
    }
    if (answered)
    {
        Message message;
        message.payload = reply;
        std::string jsonError;
        const auto json = decodeJsonPayload (message, jsonError);
        if (jsonError.empty())
            return firstCharacters (textOf (prop (json, "text")), std::clamp (maximumLength, 1, 4096));
    }
    return {};
}

float IsolatedPluginProxy::parameterValueFromText (int index, const std::string& text)
{
    cv::Object object;
    object.set ("index", index);
    object.set ("text", firstCharacters (text, 4096));
    object.set ("pickUpMs", 40);
    Bytes reply;
    std::string error;
    if (request (MessageType::parameterValueFromText, jsonPayload (cv::Value (std::move (object))),
                 MessageType::parameterValueFromText, reply, 300, error))
    {
        Message message;
        message.payload = reply;
        std::string jsonError;
        const auto json = decodeJsonPayload (message, jsonError);
        if (jsonError.empty())
            return std::clamp ((float) doubleOf (propOr (json, "value", 0.0)), 0.0f, 1.0f);
    }
    return std::clamp (floatValueOf (text), 0.0f, 1.0f);
}

bool IsolatedPluginProxy::prewarmEditorIfIdle (int quietMs) noexcept
{
    if (! metadata.hasEditor || metadata.floatingEditorOnly)
        return true;
    try
    {
        // Re-check under the same recursive lock used by request(). If another control call was
        // in flight while the timer fired, its completion stamp wins and this attempt backs off.
        const std::scoped_lock lock (requestLock);
        if (cb::nowMs()
                - lastControlActivityMs.load (std::memory_order_acquire)
            < std::max (0, quietMs))
            return false;

        Bytes reply;
        std::string error;
        return request (MessageType::editorPrewarm, {}, MessageType::editorPrewarm,
                        reply, 1000, error);
    }
    catch (...) { return true; }
}

bool IsolatedPluginProxy::sendEditorOpen (std::int64_t hostWindow)
{
    cv::Object object;
    object.set ("hostWindow", static_cast<long long> (hostWindow));
    Bytes reply;
    std::string error;
    // Acknowledged the moment the worker has STARTED; the build itself is not waited for.
    editorOpening.store (true);
    const auto accepted = request (MessageType::editorOpen, jsonPayload (cv::Value (std::move (object))),
                                   MessageType::editorOpen, reply, 3000, error);
    if (accepted)
        logDiagnostic ("editor_open_requested", "worker accepted the editor request");
    else
        editorOpening.store (false);
    return accepted;
}

bool IsolatedPluginProxy::sendEditorStatus (std::string& stateOut, std::int64_t& nativeHandleOut,
                                            int& widthOut, int& heightOut, int& stallMsOut,
                                            int& workerOpenMsOut, bool& reusedOut,
                                            int& prewarmMsOut, bool& prewarmedOut, bool* resizableOut)
{
    stateOut.clear();
    nativeHandleOut = 0;
    widthOut = heightOut = stallMsOut = workerOpenMsOut = prewarmMsOut = 0;
    reusedOut = false;
    prewarmedOut = false;
    if (resizableOut != nullptr) *resizableOut = false;
    Bytes reply;
    std::string error;
    if (! request (MessageType::editorResize, {}, MessageType::editorResize, reply, 1000, error))
        return false;
    Message message;
    message.payload = reply;
    std::string jsonError;
    const auto json = decodeJsonPayload (message, jsonError);
    if (! jsonError.empty() || ! json.isObject())
        return false;
    stateOut = textOf (propOr (json, "state", "idle"));
    if (stateOut != "opening") editorOpening.store (false);
    nativeHandleOut = int64Of (propOr (json, "hwnd", 0));
    widthOut = intOf (propOr (json, "width", 0));
    heightOut = intOf (propOr (json, "height", 0));
    stallMsOut = intOf (propOr (json, "stallMs", 0));
    workerOpenMsOut = intOf (propOr (json, "openDurationMs", 0));
    reusedOut = boolOf (propOr (json, "reused", false));
    prewarmMsOut = intOf (propOr (json, "prewarmDurationMs", 0));
    prewarmedOut = boolOf (propOr (json, "prewarmed", false));
    if (resizableOut != nullptr) *resizableOut = boolOf (propOr (json, "resizable", false));
    return true;
}

bool IsolatedPluginProxy::sendEditorInput (const cv::Value& event)
{
    Bytes reply;
    std::string error;
    return request (MessageType::editorInput, jsonPayload (event), MessageType::editorInput,
                    reply, 100, error, false);
}

Bytes IsolatedPluginProxy::requestEditorSnapshotPng()
{
    Bytes png;
    std::string error;
    if (request (MessageType::editorSnapshot, {}, MessageType::editorSnapshot,
                 png, 1500, error, false))
        return png;
    return {};
}

void IsolatedPluginProxy::waitAnsweringWindowMessages (int milliseconds)
{
   #if defined (_WIN32)
    // The same discipline as the receive below, for a plain delay: on the message thread,
    // sent window messages are answered the moment they arrive; nothing queued runs.
    if (isThisTheMessageThread())
    {
        const auto until = cb::counterMs() + milliseconds;
        for (;;)
        {
            const auto left = static_cast<int> (std::ceil (until - cb::counterMs()));
            if (left <= 0)
                return;
            if (MsgWaitForMultipleObjectsEx (0, nullptr, static_cast<DWORD> (left), QS_SENDMESSAGE, 0)
                    != WAIT_OBJECT_0)
                return;
            MSG message;
            PeekMessageW (&message, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
        }
    }
   #endif
    std::this_thread::sleep_for (std::chrono::milliseconds (milliseconds));
}

DecodeResult
IsolatedPluginProxy::receiveWhileAnsweringWindowMessages (int timeoutMs)
{
    const auto receive = [this, timeoutMs]
    {
        auto reply = connection->control->receive (timeoutMs, [this]
        {
            return processFailed() || ! processIsAlive();
        });
        if (! reply) processIsAlive();
        return reply;
    };
   #if defined (_WIN32)
    // The worker's editor is a child of a Hostage window, and Windows delivers some messages
    // about a child to its ancestors SYNCHRONOUSLY — WM_PARENTNOTIFY as it is created,
    // WM_MOUSEACTIVATE and WM_SETCURSOR as the user reaches it — blocking the worker's
    // thread until Hostage's message thread answers. If that thread is the one waiting here,
    // it must keep answering or the two block each other until this times out and a
    // healthy worker is declared dead. So on the message thread the pipe is read by a helper
    // thread while this one waits with MsgWaitForMultipleObjectsEx for EITHER the reply or a
    // pending sent message, and answers the latter with PeekMessage(PM_QS_SENDMESSAGE |
    // PM_NOREMOVE): sent messages only, delivered the instant they arrive, nothing queued —
    // no timers, no paint, no re-entry into another request. Other threads read directly.
    if (isThisTheMessageThread())
    {
        DecodeResult result;
        HANDLE done = CreateEventW (nullptr, TRUE, FALSE, nullptr);
        if (done != nullptr)
        {
            std::thread reader ([&]
            {
                result = receive();
                SetEvent (done);
            });
            for (;;)
            {
                const auto wait = MsgWaitForMultipleObjectsEx (1, &done, INFINITE, QS_SENDMESSAGE, 0);
                if (wait == WAIT_OBJECT_0 + 1)
                {
                    MSG message;
                    PeekMessageW (&message, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
                    continue;
                }
                break;      // the reply, or a wait failure — either way the reader ends by itself
            }
            reader.join();
            CloseHandle (done);
            return result;
        }
    }
   #endif
    return receive();
}

void IsolatedPluginProxy::sendEditorClose() noexcept
{
    editorOpening.store (false);
    try
    {
        Bytes reply;
        std::string error;
        if (! request (MessageType::editorClose, {}, MessageType::editorClose,
                       reply, 3000, error))
            logDiagnostic ("editor_close_failed", error);
    }
    catch (...) {}
}

bool IsolatedPluginProxy::readFreshState (std::vector<std::uint8_t>& state, std::string& error)
{
    const std::scoped_lock stateGuard (requestLock);
    if (! flushParameterValues (3000, error)
        || ! request (MessageType::getState, {}, MessageType::stateReply, state, 3000, error))
        return false;
    lastKnownState = state;
    hasLastKnownState = true;
    return true;
}

std::vector<std::uint8_t> IsolatedPluginProxy::getState()
{
    std::vector<std::uint8_t> state;
    getStateInformation (state);
    return state;
}

void IsolatedPluginProxy::setState (const std::uint8_t* data, std::size_t size)
{
    setStateInformation (data, static_cast<int> (size));
}

bool IsolatedPluginProxy::trySetState (const std::uint8_t* data, std::size_t size)
{
    return applyStateInformation (data, static_cast<int> (size));
}

void IsolatedPluginProxy::getStateInformation (std::vector<std::uint8_t>& state)
{
    const std::scoped_lock stateGuard (requestLock);
    lastStateFromCache.store (false);
    std::string error;
    Bytes getStatePayload;
    if (hasLastKnownState)
    {
        cv::Object object;
        object.set ("pickUpMs", 40);
        getStatePayload = jsonPayload (cv::Value (std::move (object)));
    }
    // Deliver outstanding host edits. The worker owns everything changed in its editor.
    if (flushParameterValues (3000, error)
        && request (MessageType::getState, getStatePayload, MessageType::stateReply,
                    state, 3000, error, ! hasLastKnownState))
    {
        lastKnownState = state;
        hasLastKnownState = true;
        return;
    }
    // A worker whose message thread is busy — building its editor, which can take longer
    // than this budget — is not a dead worker, and throwing here would tell the rack guard
    // it was. The session save that asked gets the last state this side saw; the next save
    // gets the real one.
    if (txt::startsWith (error, "busy:") && hasLastKnownState)
    {
        state = lastKnownState;
        lastStateFromCache.store (true);
        logDiagnostic ("state_from_cache", error);
        return;
    }
    throwFailure (error);
}

void IsolatedPluginProxy::setStateInformation (const void* data, int size)
{
    applyStateInformation (data, size);
}

bool IsolatedPluginProxy::applyStateInformation (const void* data, int size)
{
    const std::scoped_lock stateGuard (requestLock);
    Bytes payload;
    if (data != nullptr && size > 0)
        payload.assign (static_cast<const std::uint8_t*> (data),
                        static_cast<const std::uint8_t*> (data) + size);
    std::string error;
    Bytes reply;
    if (! requestAndSyncParameters (MessageType::setState, payload, 3000, error, &reply))
        throwFailure (error);
    Message message;
    message.payload = reply;
    std::string jsonError;
    if (boolOf (propOr (decodeJsonPayload (message, jsonError), "stateRefused", false)))
        return false;   // the plug-in kept its own state, so the cached one still stands
    lastKnownState = payload;
    hasLastKnownState = true;
    return true;
}

void IsolatedPluginProxy::refreshStateCache() noexcept
{
    const std::scoped_lock stateGuard (requestLock);
    try
    {
        Bytes state;
        std::string error;
        if (request (MessageType::getState, {}, MessageType::stateReply, state, 3000, error))
        {
            lastKnownState = state;
            hasLastKnownState = true;
        }
    }
    catch (...) {}
}

std::shared_ptr<std::atomic<float>> IsolatedPluginProxy::parameterMirror(int index)const
{
    return isPositiveAndBelow(index,(int)remoteParameters.size())?remoteParameters[(size_t)index]->mirror():nullptr;
}

StringList IsolatedPluginProxy::drumNames()
{
    Bytes reply;std::string error;
    StringList result;
    if(request(MessageType::getDrumNames,{},MessageType::getDrumNames,reply,800,error))
    {
        Message msg;msg.payload=reply;
        const auto names=decodeJsonPayload(msg,error);
        if(auto* array=arrayOf(names))for(const auto& name:*array)result.push_back(textOf(name));
    }
    return result;
}

bool IsolatedPluginProxy::refreshProgramList()
{
    Bytes reply;
    std::string error;
    if (! request (MessageType::getPrograms, {}, MessageType::getPrograms, reply, 5000, error))
        return false;
    Message message;
    message.payload = reply;
    const auto json = decodeJsonPayload (message, error);
    const auto* names = arrayOf (prop (json, "programNames"));
    if (! error.empty() || names == nullptr || names->empty()) return false;
    std::vector<std::string> refreshed;
    for (const auto& name : *names)
    {
        if (! name.isString()) return false;
        refreshed.push_back (firstCharacters (name.asString(), 256));
    }
    const std::scoped_lock lock (programLock);
    programNames = std::move (refreshed);
    currentProgram.store (std::clamp (intOf (propOr (json, "currentProgram", 0)),
                                      0, static_cast<int> (programNames.size()) - 1));
    return true;
}

bool IsolatedPluginProxy::applyVstPreset (const fs::path& presetFile)
{
    std::error_code fileError;
    if (! fs::is_regular_file (presetFile, fileError))
        return false;
    const auto values = [this]
    {
        std::vector<float> out;
        for (auto* parameter : getParameters()) out.push_back (parameter->getValue());
        return out;
    };
    const auto differing = [] (const std::vector<float>& a, const std::vector<float>& b)
    {
        int count = 0;
        for (size_t i = 0; i < std::min (a.size(), b.size()); ++i)
            count += std::abs (a[i] - b[i]) > 1.0e-5f ? 1 : 0;
        return count;
    };
    const auto started = cb::counterMs();
    const auto before = values();
    cv::Object object;
    object.set ("path", pathText (presetFile));
    std::string error;
    const auto applied = requestAndSyncParameters (MessageType::applyVstPreset,
                                                   jsonPayload (cv::Value (std::move (object))), 5000, error);
    if (applied)
        refreshStateCache();    // the cached state just went stale; best effort, never fatal

    // A preset the host reports as loaded while the plug-in keeps playing the old sound is
    // invisible from here unless it is written down: what changed at once, and whether it
    // stayed changed a few seconds later (a plug-in's own editor can write its sound back).
    const auto after = values();
    const auto changed = differing (before, after);
    const auto fileName = pathText (presetFile.filename());
    logDiagnostic (applied ? "preset_applied" : "preset_refused",
                   fileName + "; " + std::to_string (roundToInt (cb::counterMs() - started))
                     + " ms; " + std::to_string (changed) + " of " + std::to_string ((int) after.size())
                     + " parameters changed" + (! error.empty() ? "; " + error : std::string()));
    if (applied && connection != nullptr && connection->postAfter)
        connection->postAfter (3000, [this, flag = alive, before, after, values, differing,
                                      name = fileName]
        {
            if (! flag->load()) return;
            const auto now = values();
            int reverted = 0;
            for (size_t i = 0; i < std::min (now.size(), std::min (before.size(), after.size())); ++i)
                reverted += std::abs (after[i] - before[i]) > 1.0e-5f && std::abs (now[i] - before[i]) <= 1.0e-5f ? 1 : 0;
            logDiagnostic ("preset_followup", name + ": 3 s later " + std::to_string (differing (after, now))
                             + " parameters moved since the load, " + std::to_string (reverted)
                             + " of them back to the previous sound");
        });
    return applied;
}

[[noreturn]] void IsolatedPluginProxy::throwFailure (const std::string& error)
{
    throw std::runtime_error (error);
}

} // namespace conspire::host
