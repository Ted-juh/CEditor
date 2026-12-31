// HoSTagePluginWorker — one live plug-in instance in one disposable process.
//
// Audio/MIDI uses the fixed shared-memory pipeline; this process may wait, allocate, crash or be
// terminated without ever making Hostage's audio callback wait. State/editor lifecycle uses the
// named control pipe. One worker per instance makes every death attributable and restartable.
//
// ported (Modus Operandi plan, step 14): the program is our own code now. The plug-in is a
// HostedPlugin (VST3 on the format's interface headers, CLAP and LV2 on their own), the message thread is
// MessageLoop, the threads are std::thread, the editor's frame is a native window this process
// makes (EditorFrame). The command line, the control pipe's messages and the shared mapping are
// the same, byte for byte, as the proxy (IsolatedPluginProxy) speaks. What changed in kind:
//   - A VST3 plug-in's state is the .vstpreset chunk layout (component and controller), not the
//     old framework's XML wrapper; a state saved by the old worker does not load here.
//   - The editor's input and picture (editorInput, editorSnapshot) were macOS only; they are
//     answered on Linux (X11) and Windows now, and macOS has no editor yet.

#include "WorkerArguments.h"
#include "AutomationTouch.h"
#include "EditorFrame.h"
#include "HostedPlugin.h"
#include "MessageLoop.h"
#include "PluginWorkerCrashReporter.h"
#include "WorkerCommon.h"

#include "EditorSnapshot.h"
#include "PluginWorkerControlChannel.h"
#include "PluginWorkerJob.h"
#include "PluginWorkerSharedMemory.h"
#include "MiniXml.h"
#include "WorkerHash.h"

#include <cb/Files.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#elif defined (__APPLE__)
 #include <sys/event.h>
 #include <fcntl.h>
 #include <unistd.h>
#elif defined (__linux__)
 #include <poll.h>
 #include <sys/syscall.h>
 #include <unistd.h>
#endif

namespace
{
using namespace conspire::host;
using namespace conspire::host::plugin_worker;
using conspire::host::worker::HostedPlugin;
using conspire::host::worker::MessageLoop;

double counterMs()
{
    using namespace std::chrono;
    return duration<double, std::milli> (steady_clock::now().time_since_epoch()).count();
}

void sleepMs (int ms) { std::this_thread::sleep_for (std::chrono::milliseconds (ms)); }

/** A thread with the old one's shape: a flag it reads to know it should stop, and a join. */
class WorkerThread
{
public:
    virtual ~WorkerThread() { stopThread (0); }

    bool startThread()
    {
        try { thread = std::thread ([this] { run(); finished.store (true); }); }
        catch (...) { return false; }
        started = true;
        return true;
    }
    void signalThreadShouldExit() noexcept { exitRequested.store (true, std::memory_order_release); }
    bool threadShouldExit() const noexcept { return exitRequested.load (std::memory_order_acquire); }
    bool isThreadRunning() const noexcept { return thread.joinable() && ! finished.load(); }
    /** True when it was started and its run() has not returned, joined or let go. */
    bool stillInRun() const noexcept { return started && ! finished.load(); }
    /** Asks it to stop and waits up to `ms` (then lets it go: the process is ending). */
    void stopThread (int ms)
    {
        signalThreadShouldExit();
        if (! thread.joinable()) return;
        const auto until = counterMs() + ms;
        while (! finished.load() && counterMs() < until) sleepMs (1);
        if (finished.load()) thread.join();
        else thread.detach();
    }

protected:
    virtual void run() = 0;

private:
    std::thread thread;
    bool started = false;   // the starting thread's
    std::atomic<bool> exitRequested { false }, finished { false };
};

/** One-shot signal between threads (the old framework's waitable event, as used here). */
class Signal
{
public:
    void signal()
    {
        { const std::scoped_lock lock (mutex); set = true; }
        condition.notify_all();
    }
    bool wait (int ms = -1)
    {
        std::unique_lock lock (mutex);
        if (ms < 0) { condition.wait (lock, [this] { return set; }); return true; }
        return condition.wait_for (lock, std::chrono::milliseconds (ms), [this] { return set; });
    }

private:
    std::mutex mutex;
    std::condition_variable condition;
    bool set = false;
};

cv::Value parameterMetadata (HostedPlugin& processor)
{
    cv::Array result;
    const auto& parameters = processor.parameters();
    for (size_t index = 0; index < parameters.size(); ++index)
    {
        const auto& parameter = parameters[index];
        cv::Object object;
        object.set ("index", static_cast<long long> (index));
        object.set ("id", parameter.id.empty() ? "#" + std::to_string (index) : parameter.id);
        object.set ("name", firstCharacters (parameter.name, 128));
        object.set ("group", parameter.group);
        object.set ("label", parameter.label);
        object.set ("value", static_cast<double> (processor.getValue (index)));
        object.set ("defaultValue", static_cast<double> (parameter.defaultValue));
        object.set ("steps", parameter.steps);
        object.set ("discrete", parameter.discrete);
        object.set ("automatable", parameter.automatable);
        if (parameter.hidden) object.set ("hidden", true);
        result.push_back (cv::Value (std::move (object)));
    }
    return cv::Value (std::move (result));
}

cv::Value createMetadata (HostedPlugin& processor, bool crashDumpsAvailable,
                          const std::string& crashDumpError,
                          const std::string& workerBuildSha256)
{
    cv::Array programNames;
    const auto programCount = std::max (1, processor.numPrograms());
    for (int index = 0; index < programCount; ++index)
        programNames.push_back (cv::Value (firstCharacters (processor.programName (index), 256)));

    cv::Object object;
    object.set ("ok", true);
    object.set ("name", processor.name());
    object.set ("inputs", processor.totalInputs());
    object.set ("outputs", processor.totalOutputs());
    object.set ("acceptsMidi", processor.acceptsMidi());
    object.set ("producesMidi", processor.producesMidi());
    object.set ("midiEffect", processor.isMidiEffect());
    object.set ("hasEditor", processor.hasEditor());
    object.set ("floatingEditorOnly", processor.floatingEditorOnly());
    object.set ("editorNote", firstCharacters (processor.editorUnavailableReason(), 512));
    object.set ("latencySamples", processor.latencySamples());
    object.set ("tailSeconds", processor.tailSeconds());
    object.set ("doublePrecision", processor.supportsDouble());
    object.set ("currentProgram", std::clamp (processor.currentProgram(), 0, programCount - 1));
    object.set ("crashDumpsAvailable", crashDumpsAvailable);
    object.set ("crashDumpError", firstCharacters (crashDumpError, 512));
    object.set ("workerBuildSha256", workerBuildSha256);
    object.set ("programNames", cv::Value (std::move (programNames)));
    object.set ("parameters", parameterMetadata (processor));
    return cv::Value (std::move (object));
}

/** Message thread: the plug-in's latency, read again and left in the shared header, where the
    proxy finds it as its blocks come back (after a prepare, a restart, or the plug-in saying
    that it changed). */
void publishLatency (HostedPlugin& processor, SharedDataPlaneMapping& mapping)
{
    const auto samples = std::clamp (processor.latencySamples(), 0, static_cast<int> (maxPluginLatencySamples));
    mapping.dataPlane().getHeader()->pluginLatency.store (1u + static_cast<std::uint32_t> (samples),
                                                          std::memory_order_release);
}

Message errorReply (std::uint32_t generation, std::int64_t requestId,
                    const std::string& detail)
{
    cv::Object object;
    object.set ("ok", false);
    object.set ("error", detail);
    return makeJsonMessage (MessageType::error, generation, requestId, cv::Value (std::move (object)));
}

cv::Value parameterValues (HostedPlugin& processor)
{
    cv::Array result;
    const auto count = processor.parameters().size();
    result.reserve (count);
    for (size_t index = 0; index < count; ++index)
        result.push_back (cv::Value (static_cast<double> (processor.getValue (index))));
    return cv::Value (std::move (result));
}

cv::Value processorSnapshot (HostedPlugin& processor)
{
    cv::Object result;
    const auto programs = std::max (1, processor.numPrograms());
    result.set ("currentProgram", std::clamp (processor.currentProgram(), 0, programs - 1));
    result.set ("parameters", parameterValues (processor));
    return cv::Value (std::move (result));
}

worker::TransportInfo transportOf (const BlockHeader& block, int offset = 0, double rate = 0)
{
    worker::TransportInfo next;
    const auto flags = block.transportFlags;
    if ((flags & transportSamplePositionValid) != 0)
    {
        next.hasSamplePosition = true;
        next.samplePosition = block.samplePosition + offset;
    }
    if ((flags & transportPpqValid) != 0)
    {
        next.hasPpq = true;
        next.ppqPosition = block.ppqPosition + (rate > 0 ? offset * block.bpm / (60. * rate) : 0);
    }
    if ((flags & transportBpmValid) != 0)
    {
        next.hasBpm = true;
        next.bpm = block.bpm;
    }
    if ((flags & transportTimeSignatureValid) != 0)
    {
        const auto numerator = static_cast<int> (block.timeSignature & 0xffffu);
        const auto denominator = static_cast<int> (block.timeSignature >> 16);
        if (numerator > 0 && denominator > 0)
        {
            next.hasTimeSignature = true;
            next.timeSigNumerator = numerator;
            next.timeSigDenominator = denominator;
        }
    }
    next.playing = (flags & transportPlaying) != 0;
    next.recording = (flags & transportRecording) != 0;
    next.looping = (flags & transportLooping) != 0;
    return next;
}

// Accessed under the processor callback lock. Audio and control may carry the
// same host edit: a late duplicate must never undo an edit made inside the VST.
class HostParameterRevisions
{
public:
    explicit HostParameterRevisions (size_t count) : applied (count) {}
    bool accept (size_t index, std::uint32_t revision)
    {
        if (static_cast<std::int32_t> (revision - applied[index]) <= 0)
            return false;
        applied[index] = revision;
        return true;
    }
private:
    std::vector<std::uint32_t> applied;
};

/** The lock process() runs under; control and message-thread work on the plug-in take it too.
    (ported: was the old framework processor's callback lock.) */
std::mutex callbackLock;

// Take the lock only for the hand-off. A slow editor build or state change must
// leave the audio thread free to publish dry effects or silent instruments.
struct ProcessorControl
{
    explicit ProcessorControl (std::atomic<bool>& flag) : active (flag)
    {
        const std::scoped_lock lock (callbackLock);
        previous = active.exchange (true, std::memory_order_acq_rel);
    }

    ~ProcessorControl()
    {
        const std::scoped_lock lock (callbackLock);
        active.store (previous, std::memory_order_release);
    }

    std::atomic<bool>& active;
    bool previous;
};

class WorkerAudioThread final : public WorkerThread
{
public:
    WorkerAudioThread (HostedPlugin& processorToUse, SharedDataPlaneMapping& mappingToUse,
                       std::atomic<bool>& processorControlActiveToUse, HostParameterRevisions& revisions)
        : processor (processorToUse), mapping (mappingToUse), config (mapping.dataPlane().getHeader()->config),
          hostRevisions (revisions), processorControlActive (processorControlActiveToUse),
          passThroughWhileSuspended (processor.totalInputs() > 0 || processor.isMidiEffect())
    {
        const auto channels = static_cast<size_t> (std::max (config.maxInputChannels, config.maxOutputChannels));
        floatStorage.assign (channels, std::vector<float> (config.maxFrames));
        doubleStorage.assign (channels, std::vector<double> (config.maxFrames));
        for (auto& row : floatStorage) floatRows.push_back (row.data());
        for (auto& row : doubleStorage) doubleRows.push_back (row.data());
        midi.reserve (4096, static_cast<int> (config.maxMidiBytes + 512));
        releases.reserve (4096, 4096 * 3);
        resumed.reserve (8192, midi.byteCapacity() + releases.byteCapacity());
        midiOut.reserve (4096, static_cast<int> (config.maxMidiBytes + 512));
        changes.reserve (config.maxParameterEvents);
        const auto& parameters = processor.parameters();
        editorOverrides.resize (parameters.size());
        lastParameterValues.reserve (parameters.size());
        midiControllerParameters.reserve (parameters.size());
        for (size_t index = 0; index < parameters.size(); ++index)
        {
            lastParameterValues.push_back (processor.getValue (index));
            midiControllerParameters.push_back (parameters[index].midiController);   // not asked on the audio thread
        }
    }

    bool processorFailed() const noexcept { return failed.load (std::memory_order_acquire); }
    /** Message thread: the plug-in failed outside a block (it would not start again after a
        restart it asked for). The worker ends as it does for a block that failed. */
    void processorFailedOutsideBlock() noexcept { failed.store (true, std::memory_order_release); }

protected:
    void run() override
    {
        worker::nameThisThread ("Hostage audio");
        worker::raiseToAudioPriority();
        while (! threadShouldExit())
        {
            const auto wait = mapping.waitForInput (100);
            if (wait == WaitResult::timedOut)
                continue;
            if (wait != WaitResult::signalled)
            {
                failed.store (true, std::memory_order_release);
                break;
            }
            if (threadShouldExit())
                break;

            std::atomic_thread_fence (std::memory_order_acquire);
            const auto plane = mapping.dataPlane();
            const auto sequence = plane.getHeader()->latestInputSequence.load (
                std::memory_order_acquire);
            if (sequence == 0 || sequence <= lastProcessedSequence)
                continue;

            const auto block = plane.slotForSequence (sequence);
            auto* header = block.getHeader();
            if (header == nullptr
                || header->inputSequence.load (std::memory_order_acquire) != sequence
                || header->status.load (std::memory_order_acquire)
                       != static_cast<std::uint32_t> (BlockStatus::ready)
                || header->numFrames > config.maxFrames
                || header->numInputChannels > config.maxInputChannels
                || header->numOutputChannels > config.maxOutputChannels
                || header->inputMidiBytes > config.maxMidiBytes
                || header->inputParameterEvents > config.maxParameterEvents)
            {
                publishFailure (block, sequence, BlockStatus::invalidBlock);
                break;
            }

            lastProcessedSequence = sequence;
            if (processorControlActive.load (std::memory_order_acquire))
            {
                publishSuspended (block, *header, sequence);
                continue;
            }

            const std::scoped_lock lock (callbackLock);
            // A control operation may have begun after the first check while this thread waited
            // for a block already inside processBlock to finish.
            if (processorControlActive.load (std::memory_order_acquire))
            {
                publishSuspended (block, *header, sequence);
                continue;
            }
            try
            {
                if (! decodeMidi ({ block.inputMidiCapacity().data(), header->inputMidiBytes },
                                  midi, header->numFrames))
                {
                    publishFailure (block, sequence, BlockStatus::invalidBlock);
                    break;
                }

                {
                    worker::ScopedNoDenormals noDenormals;
                    processTimed (block, *header);
                }

                captureParameterChanges (block, *header);
                const auto encoded = encodeMidiKeepingReleases (midiOut, block.outputMidiCapacity());
                publish (block, sequence, encoded.bytes,
                         encoded.overflow ? BlockStatus::processedMidiOverflow
                                          : BlockStatus::processed);
            }
            catch (...)
            {
                publishFailure (block, sequence, BlockStatus::processorException);
                break;
            }
        }
    }

private:
    /** The block's host edits, as the plug-in will apply them at their samples. ported: the old
        worker cut the block at each edit and set the parameter between the pieces; both formats
        take an edit at its sample, so the block goes in whole with the edits beside it. */
    void collectParameterEvents (const BlockView& block, const BlockHeader& header)
    {
        changes.clear();
        const auto& parameters = processor.parameters();
        const auto events = block.inputParameterCapacity();
        for (std::uint32_t index = 0; index < header.inputParameterEvents; ++index)
        {
            const auto& event = events[index];
            if (event.parameterIndex >= parameters.size()
                || event.sampleOffset >= header.numFrames)
                continue;
            if (! hostRevisions.accept (event.parameterIndex, event.revision)) continue;
            // A lane point can already be in flight when the user grabs a knob.
            // Do not overwrite the editor before the proxy sees its first edit.
            const auto param = event.parameterIndex;
            if ((event.flags & parameterAutomation) && editorOverrides[param].suppress (
                lastProcessedSequence, processor.editorTouch (param)
                || processor.getValue (param) != lastParameterValues[param]))
                continue;
            const auto value = std::clamp (event.normalizedValue, 0.0f, 1.0f);
            // A MIDI-controller parameter written with the value it has is a controller sent for
            // nothing: a morph blends every parameter, these too.
            if (midiControllerParameters[event.parameterIndex]
                && std::abs (processor.getValue (event.parameterIndex) - value) <= 1.0e-6f)
                continue;
            changes.push_back ({ event.parameterIndex, event.sampleOffset, value });
        }
    }

    void processTimed (const BlockView& block, const BlockHeader& header)
    {
        const auto start = counterMs();
        const auto frames = static_cast<int> (header.numFrames);
        const auto channels = static_cast<int> (std::max (header.numInputChannels, header.numOutputChannels));
        const auto useDouble = processor.usesDouble();
        for (int channel = 0; channel < channels; ++channel)
        {
            const auto* input = channel < static_cast<int> (header.numInputChannels)
                                    ? block.inputChannel (static_cast<std::uint32_t> (channel)) : nullptr;
            if (useDouble)
            {
                if (input != nullptr) std::copy_n (input, frames, doubleRows[static_cast<size_t> (channel)]);
                else std::fill_n (doubleRows[static_cast<size_t> (channel)], frames, 0.0);
            }
            else
            {
                auto* row = floatRows[static_cast<size_t> (channel)];
                if (input != nullptr) for (int f = 0; f < frames; ++f) row[f] = static_cast<float> (input[f]);
                else std::fill_n (row, frames, 0.0f);
            }
        }

        collectParameterEvents (block, header);
        worker::ProcessCall call;
        call.frames = frames;
        call.channels = channels;
        if (useDouble) call.f64 = doubleRows.data();
        else call.f32 = floatRows.data();
        call.midiIn = &midi;
        if (! releases.empty())
        {
            resumed.clear();
            if (releases.overflowed())
            {
                for (int channel = 1; channel <= 16; ++channel)
                    for (int cc : { 120, 64, 66, 69, 123 })
                        resumed.controller (0, channel, cc, 0);
            }
            else
                resumed.addAll (releases);
            resumed.addAll (midi);
            releases.clear();
            call.midiIn = &resumed;
        }
        call.midiOut = &midiOut;
        call.parameters = { changes.data(), changes.size() };
        call.transport = transportOf (header);
        midiOut.clear();
        processor.process (call);

        for (std::uint32_t channel = 0; channel < header.numOutputChannels; ++channel)
        {
            auto* output = block.outputChannel (channel);
            if (static_cast<int> (channel) >= channels) { std::fill_n (output, header.numFrames, 0.0); continue; }
            if (useDouble) std::copy_n (doubleRows[channel], frames, output);
            else for (int f = 0; f < frames; ++f) output[f] = static_cast<double> (floatRows[channel][f]);
        }

        const auto elapsed = (counterMs() - start) / 1000.0;
        const auto rate = processor.sampleRate();
        if (rate <= 0.0 || frames == 0) return;
        const auto duration = frames / rate;
        const auto load = elapsed / duration;
        const auto weight = std::min (1.0, duration / 0.25);
        smoothedLoad = smoothedLoad < 0.0 ? load : smoothedLoad + weight * (load - smoothedLoad);
        mapping.dataPlane().getHeader()->processorLoad.store (
            1u + static_cast<std::uint32_t> (std::lround (std::clamp (smoothedLoad, 0.0, 1000.0) * 1000.0)),
            std::memory_order_relaxed);
    }

    void captureParameterChanges (const BlockView& block, BlockHeader& header)
    {
        const auto count = processor.parameters().size();
        auto output = block.outputParameterCapacity();
        std::uint32_t written = 0;
        size_t inspected = 0;
        while (count > 0 && inspected < std::min (count, maxParameterInspectionsPerBlock)
               && written < static_cast<std::uint32_t> (output.size()))
        {
            const auto index = parameterScanCursor;
            parameterScanCursor = (parameterScanCursor + 1) % count;
            ++inspected;
            const auto gesture = processor.takeGesture (index);
            const auto value = processor.getValue (index);
            if (editorOverrides[index].pending || gesture != ParameterGestures::none || value != lastParameterValues[index])
            {
                const auto flags = gesture == ParameterGestures::began ? parameterGestureBegin
                                 : gesture == ParameterGestures::ended ? parameterGestureEnd : parameterValue;
                output[written++] = { static_cast<std::uint32_t> (index), 0, value,
                                      flags | (editorOverrides[index].pending ? parameterEditorOverride : parameterValue) };
                if (editorOverrides[index].pending) editorOverrides[index].reported (lastProcessedSequence);
                if (index < lastParameterValues.size())
                    lastParameterValues[index] = value;
            }
        }
        header.outputParameterEvents = written;
    }

    void publish (const BlockView& block, std::uint64_t sequence, std::uint32_t midiBytes,
                  BlockStatus status)
    {
        block.finishOutput (sequence, midiBytes, status);
        mapping.dataPlane().getHeader()->latestOutputSequence.store (
            sequence, std::memory_order_release);
        std::atomic_thread_fence (std::memory_order_release);
        if (! mapping.signalOutputReady())
            failed.store (true, std::memory_order_release);
    }

    void publishFailure (const BlockView& block, std::uint64_t sequence, BlockStatus status)
    {
        publish (block, sequence, 0, status);
        failed.store (true, std::memory_order_release);
    }

    void publishSuspended (const BlockView& block, BlockHeader& header, std::uint64_t sequence)
    {
        // A key or pedal released while the editor opens must not stick.
        // Deliver releases before any new attacks in the first resumed block.
        if (header.inputMidiBytes != 0
            && decodeMidi ({ block.inputMidiCapacity().data(), header.inputMidiBytes }, midi, header.numFrames))
            for (const auto event : midi)
                if (conspire::perf::isMidiRelease (event.data, event.size))
                    releases.add (0, event.data, event.size);

        for (std::uint32_t channel = 0; channel < header.numOutputChannels; ++channel)
        {
            auto* output = block.outputChannel (channel);
            if (passThroughWhileSuspended && channel < header.numInputChannels)
                std::copy_n (block.inputChannel (channel), header.numFrames, output);
            else
                std::fill_n (output, header.numFrames, 0.0);
        }

        header.outputParameterEvents = 0;
        std::uint32_t midiBytes = 0;
        if (passThroughWhileSuspended && header.inputMidiBytes <= block.outputMidiCapacity().size())
        {
            std::copy_n (block.inputMidiCapacity().data(), header.inputMidiBytes,
                         block.outputMidiCapacity().data());
            midiBytes = header.inputMidiBytes;
        }
        publish (block, sequence, midiBytes, BlockStatus::processedPassThrough);
    }

    double smoothedLoad = -1.0;
    HostedPlugin& processor;
    SharedDataPlaneMapping& mapping;
    const DataPlaneConfig config;
    std::vector<std::vector<float>> floatStorage;
    std::vector<std::vector<double>> doubleStorage;
    std::vector<float*> floatRows;
    std::vector<double*> doubleRows;
    cr::MidiEvents midi, midiOut, releases, resumed;
    std::vector<worker::ParameterChange> changes;
    std::vector<float> lastParameterValues;
    std::vector<conspire::host::EditorOverride> editorOverrides;
    std::vector<bool> midiControllerParameters;
    size_t parameterScanCursor = 0;
    std::uint64_t lastProcessedSequence = 0;
    std::atomic<bool> failed { false };
    HostParameterRevisions& hostRevisions;
    std::atomic<bool>& processorControlActive;
    const bool passThroughWhileSuspended = false;
};

class WorkerEditorController
{
public:
    WorkerEditorController (HostedPlugin& processorToUse, std::atomic<bool>& active)
        : processor (processorToUse), processorControlActive (active) {}

    enum class State : int { idle = 0, opening, ready, failed };

    /** Control thread, after Hostage has finished preparing and restoring the processor.
        Construct the expensive vendor GUI under a message-only window before Hostage asks
        to see it. The first visible open can then use the same cheap reparent path as every
        later open, without putting a window on screen. */
    void prewarm()
    {
       #if defined (_WIN32)
        if (processor.hasEditor() && ! processor.floatingEditorOnly())
            MessageLoop::instance().post ([this] { prewarmOnMessageThread(); });
       #endif
    }

    /** Control thread. Starts building the vendor editor inside `hostWindow` — a Hostage
        window, which the editor's own window becomes a CHILD of — and returns at once;
        status() says how it went.

        Nothing here waits for the message thread, and that is the design, not a shortcut.
        Building a vendor GUI can take seconds, and while it is being built inside Hostage's
        window it sends Hostage synchronous window messages that Hostage can only answer if
        its own message thread is free. The first version did the build inside the control
        request, so Hostage's thread was blocked on the pipe for the whole of it: every
        editor open took longer than the request's deadline, the late reply landed on the
        next request as "stale", and the worker was torn down for it — an editor that
        flashed on screen and a part marked Missing. So the request only STARTS the build;
        the message thread publishes progress into atomics; status() reads those from the
        control thread; and Hostage polls with requests that return in under a millisecond. */
    bool open (std::int64_t hostWindow)
    {
        if (hostWindow == 0 && ! processor.floatingEditorOnly())
            return false;
        // Always posted, never short-circuited on "already ready": the pane's editor closes
        // and a floating one opens in the same instant, and the close is a posted message
        // still in flight. Answering "ready" from here handed Hostage the OLD window, which
        // the close then destroyed — "Opening…" for ever, the first time. Posting the open
        // behind the close, and publishing nothing until it has run, makes the sequence the
        // message thread's, in order.
        handle.store (0, std::memory_order_release);
        state.store (State::opening, std::memory_order_release);
        MessageLoop::instance().post ([this, hostWindow] { openOnMessageThread (hostWindow); });
        return true;
    }

    /** Control thread. Reads what the message thread last published; never blocks. */
    void status (State& stateOut, std::int64_t& handleOut, int& widthOut, int& heightOut,
                 bool& resizableOut, int& openDurationOut, bool& reusedOut, int& prewarmDurationOut,
                 bool& prewarmedOut) const noexcept
    {
        stateOut = state.load (std::memory_order_acquire);
        handleOut = handle.load (std::memory_order_acquire);
        widthOut = width.load (std::memory_order_acquire);
        heightOut = height.load (std::memory_order_acquire);
        resizableOut = resizable.load (std::memory_order_acquire);
        openDurationOut = openDurationMs.load (std::memory_order_acquire);
        reusedOut = reused.load (std::memory_order_acquire);
        prewarmDurationOut = prewarmDurationMs.load (std::memory_order_acquire);
        prewarmedOut = prewarmed.load (std::memory_order_acquire);
    }

    // Spire reads its preset label when it constructs its view. Keep the host's
    // native frame and live processor, and replace just the vendor view. Post this
    // after the control reply so the host can service native window messages.
    void refreshSpireView()
    {
        MessageLoop::instance().post ([this]
        {
            if (frame == nullptr)
                return;
            if (frameHostWindow == 0)
            {
                destroyNow(); // Parked editor: the next open builds the current preset's view.
                return;
            }
            try
            {
                if (frame->recreateEditor())
                    return;
            }
            catch (...) {}
            destroyNow();
            state.store (State::failed, std::memory_order_release);
        });
    }

    void closeNow() { closeOnMessageThread(); }

    /** Message thread, either side of a prepare that replaces the plug-in's instance
        (HostedPlugin::prepareReplacesInstance). A view may hold the instance it was made on
        (LV2's instance-access), and one left open over a rate change called into an instance
        that had been freed. The frame stays, so HoSTage keeps the window it has; a window of
        the plug-in's own is closed, as if by the user. */
    void closeViewForNewInstance()
    {
        if (floating) destroyNow();
        else if (frame != nullptr) frame->editor.reset();
    }

    void reopenViewOnNewInstance()
    {
        if (frame == nullptr || frame->editor != nullptr)
            return;
        try
        {
            if (frame->recreateEditor())
                return;
        }
        catch (...) {}
        destroyNow();
        state.store (State::failed, std::memory_order_release);
    }

    void checkFloatingClose()
    {
        if (floating && floating->startupFailed())
        {
            floating.reset();
            state.store (State::failed, std::memory_order_release);
        }
        else if (floating && floating->closedByUser()) destroyNow();
        else if (floating && state.load() == State::opening && ! floating->startupPending())
        {
            openDurationMs.store (static_cast<int> (counterMs() - floatingStarted));
            state.store (State::ready, std::memory_order_release);
        }
    }

    void destroyNow()
    {
        floating.reset();
        frame.reset();
        frameHostWindow = 0;
        handle.store (0, std::memory_order_release);
        state.store (State::idle, std::memory_order_release);
    }

    /** Message thread: the editor's own pixels as a PNG thumbnail, or nothing. */
    Bytes snapshotPng()
    {
        if (frame == nullptr || state.load() != State::ready)
            return {};
        const auto image = editorSnapshot::captureWindowHandle (static_cast<std::int64_t> (frame->window.handle()));
        if (! image.isValid() || editorSnapshot::isBlank (image))
            return {};
        const auto png = editorSnapshot::encodePng (editorSnapshot::downscaled (image, editorSnapshot::thumbnailMaxEdge));
        return Bytes (png.begin(), png.end());
    }

    /** Message thread: one input event, delivered inside the editor. */
    void input (const worker::EditorInputEvent& event)
    {
        if (frame != nullptr && state.load() == State::ready)
            frame->window.sendInput (event);
    }

private:
    // The editor's frame, sized both ways. A vendor GUI that resizes itself takes the frame with
    // it, and the new size is published for HoSTage's next poll. A frame sized by someone else
    // (the user dragging it, or HoSTage sizing the window it sits in) gives that size to a view
    // that can follow it (HostedEditor::followFrameSize); when the view chooses a size of its own
    // from it, the frame snaps to that. A view that cannot follow has a frame of a fixed size,
    // and one sized all the same goes back to the view's size.
    // ported: was a GUI component of the old framework holding the editor component; it is a
    // native window of ours (EditorFrame) holding the plug-in's view now.
    struct Frame
    {
        explicit Frame (WorkerEditorController& ownerToUse) : owner (ownerToUse) {}
        ~Frame()
        {
            // The view dies before the frame it sits in, and before the processor that
            // created it — the same ordering the host's own editor windows keep.
            editor.reset();
            window.destroy();
        }

        bool build (std::uintptr_t parent)
        {
            editor = owner.processor.createEditor ([this] (int w, int h) { resized (w, h); });
            if (editor == nullptr)
                return false;
            int w = 0, h = 0;
            editor->size (w, h);
            if (! window.create (parent, w, h, owner.processor.name()))
                return false;
            window.onResized = [this] (int width, int height) { hostResized (width, height); };
            if (! editor->attach (window.handle()))
                return false;
            editor->size (w, h);
            takeResizable();
            resized (w, h);
            return true;
        }

        bool recreateEditor()
        {
            editor.reset();
            editor = owner.processor.createEditor ([this] (int w, int h) { resized (w, h); });
            if (editor == nullptr || ! editor->attach (window.handle()))
                return false;
            int w = 0, h = 0;
            editor->size (w, h);
            takeResizable();
            resized (w, h);
            return true;
        }

        /** Whether the user may size the frame: the view's word, asked once it is attached. */
        void takeResizable()
        {
            const bool canResize = editor != nullptr && editor->resizable();
            window.setResizable (canResize);
            owner.resizable.store (canResize, std::memory_order_release);
        }

        // The view asked for a size (VST3's resizeView, CLAP's request_resize, LV2's ui:resize):
        // the frame takes it. Its own event for that size is not reported back (EditorFrame).
        void resized (int w, int h)
        {
            contentWidth = std::max (1, w);
            contentHeight = std::max (1, h);
            window.setSize (contentWidth, contentHeight);
            owner.publishSize();
        }

        // The frame was given a size by someone else: the user dragged it, or HoSTage sized the
        // window it sits in. A view that can follow is given it, and the frame snaps to the size
        // it chose when that is another; a view that cannot keeps its own, and the frame goes
        // back to it.
        void hostResized (int w, int h)
        {
            if (editor == nullptr || following || (w == contentWidth && h == contentHeight))
                return;
            const int beforeWidth = contentWidth, beforeHeight = contentHeight;
            int takenWidth = w, takenHeight = h;
            following = true;
            const bool follows = window.isResizable() && editor->followFrameSize (takenWidth, takenHeight);
            following = false;
            // A view that asked for a size of its own while it took this one (resized() above, from
            // inside onSize or set_size) has had the frame sized to it already; that one stands.
            if (contentWidth != beforeWidth || contentHeight != beforeHeight)
                return;
            if (! follows)
            {
                takenWidth = contentWidth;
                takenHeight = contentHeight;
            }
            contentWidth = std::max (1, takenWidth);
            contentHeight = std::max (1, takenHeight);
            if (contentWidth != w || contentHeight != h)
                window.setSize (contentWidth, contentHeight);   // snapped to the view's choice
            owner.publishSize();
        }

        WorkerEditorController& owner;
        worker::EditorFrame window;
        std::unique_ptr<worker::HostedEditor> editor;
        int contentWidth = 1, contentHeight = 1;
        bool following = false;   // inside followFrameSize: a size reported then is the view's own doing
    };

    void prewarmOnMessageThread()
    {
       #if defined (_WIN32)
        if (frame != nullptr)
            return;
        const auto started = counterMs();
        try
        {
            if (! createFrame (reinterpret_cast<std::uintptr_t> (HWND_MESSAGE)))
                return;
            frameHostWindow = 0;  // parked, not owned by any Hostage peer
            prewarmDurationMs.store (static_cast<int> (counterMs() - started), std::memory_order_release);
            prewarmed.store (true, std::memory_order_release);
        }
        catch (...)
        {
            frame.reset();
        }
       #endif
    }

    bool createFrame (std::uintptr_t parentWindow)
    {
        if (! processor.hasEditor())
            return false;
        // On the prewarm path the parent is HWND_MESSAGE; on a cold explicit open it is
        // the Hostage peer. Both make a child with no taskbar button or foreground claim.
        frame = std::make_unique<Frame> (*this);
        const ProcessorControl control (processorControlActive);
        if (! frame->build (parentWindow))
        {
            frame.reset();
            return false;
        }
       #if defined (__linux__)
        // The plug-in has now attached its XEmbed child and published its visibility.
        frame->window.setVisible (true);
       #endif
        // Off-screen until Hostage places it: the window exists at the plug-in's size
        // the moment it is created, and without this it appeared at the host window's
        // origin for up to a poll tick before jumping to where it belonged.
        frame->window.moveOffscreen();
        publishSize();
        return true;
    }

    double floatingStarted = 0; // message thread only

    void openOnMessageThread (std::int64_t hostWindow)
    {
        const auto started = counterMs();
        if (processor.floatingEditorOnly())
        {
            try
            {
                const ProcessorControl control (processorControlActive);
                floating = processor.createEditor ([] (int, int) {});
                if (! floating || ! floating->attach (0)) floating.reset();
            }
            catch (...) { floating.reset(); }
            openDurationMs.store (static_cast<int> (counterMs() - started), std::memory_order_release);
            floatingStarted = started;
            if (! floating || ! floating->startupPending())
                state.store (floating ? State::ready : State::failed, std::memory_order_release);
            return;
        }
        const auto parent = static_cast<std::uintptr_t> (hostWindow);
        if (frame != nullptr && ! frame->window.isValid())
            frame.reset();
       #if defined (_WIN32)
        if (frame != nullptr && frameHostWindow != hostWindow && ! frame->window.setParent (parent))
            frame.reset();
       #else
        if (frame != nullptr && frameHostWindow != hostWindow)
            frame.reset();
       #endif
        if (frame != nullptr)
        {
            frameHostWindow = hostWindow;
            frame->window.moveOffscreen();
            frame->window.setVisible (true);
            publishHandle();
            publishSize();
            openDurationMs.store (static_cast<int> (counterMs() - started), std::memory_order_release);
            reused.store (true, std::memory_order_release);
            state.store (State::ready, std::memory_order_release);
            return;
        }
        try
        {
            if (! createFrame (parent))
            {
                state.store (State::failed, std::memory_order_release);
                return;
            }
            frameHostWindow = hostWindow;
            publishHandle();
            openDurationMs.store (static_cast<int> (counterMs() - started), std::memory_order_release);
            reused.store (false, std::memory_order_release);
            state.store (State::ready, std::memory_order_release);   // last: it gates the rest
        }
        catch (...)
        {
            frame.reset();
            state.store (State::failed, std::memory_order_release);
        }
    }

    void closeOnMessageThread()
    {
        floating.reset();
        if (frame != nullptr)
        {
            frame->window.setVisible (false);
           #if defined (_WIN32)
            // Keep the vendor editor alive while Hostage destroys the pane or floating parent.
            // HWND_MESSAGE is process-neutral parking: the same child can later be reparented
            // into the next Hostage peer without building the editor again.
            if (! frame->window.setParent (0))
                frame.reset();
           #else
            frame.reset();
           #endif
        }
        frameHostWindow = 0;
        handle.store (0, std::memory_order_release);
        state.store (State::idle, std::memory_order_release);
    }

    void publishHandle()
    {
        handle.store (frame != nullptr ? static_cast<std::int64_t> (frame->window.handle()) : 0,
                      std::memory_order_release);
    }

    void publishSize()
    {
        if (frame == nullptr)
            return;
        width.store (frame->contentWidth, std::memory_order_release);
        height.store (frame->contentHeight, std::memory_order_release);
    }

    HostedPlugin& processor;
    std::atomic<bool>& processorControlActive;
    std::unique_ptr<worker::HostedEditor> floating;
    std::unique_ptr<Frame> frame;            // message thread only
    std::int64_t frameHostWindow = 0;        // message thread only: which Hostage window it is in
    std::atomic<State> state { State::idle };
    std::atomic<std::int64_t> handle { 0 };
    std::atomic<int> width { 0 };
    std::atomic<int> height { 0 };
    std::atomic<bool> resizable { false };
    std::atomic<int> openDurationMs { 0 };
    std::atomic<bool> reused { false };
    std::atomic<int> prewarmDurationMs { 0 };
    std::atomic<bool> prewarmed { false };
};

/** The longest single turn of the message loop, in milliseconds, since the last time it was
    read. Reported to Hostage with the editor status and logged there: when a plug-in's window
    hogs this thread, the log names the length of the hog instead of leaving it to be inferred
    from "busy" replies. Reset on read, so each report is the worst since the last. */
static std::atomic<int> longestDispatchMs { 0 };

/** Thrown by invokeProcessor when the message thread did not pick the job up in time. It is
    a reply, not a failure: the control loop answers it with a "busy:" error and carries on,
    and Hostage retries. Everything else thrown from a handler still stops the worker. */
struct WorkerBusy final : public std::runtime_error
{
    using std::runtime_error::runtime_error;
};

class WorkerControlThread final : public WorkerThread
{
public:
    WorkerControlThread (HostedPlugin& processorToUse,
                         PluginWorkerControlChannel& channelToUse,
                         WorkerEditorController& editorToUse,
                         std::uint32_t generationToUse, std::uint32_t maxFramesToUse,
                         std::atomic<bool>& quitToUse,
                         std::atomic<bool>& processorControlActiveToUse, HostParameterRevisions& revisions,
                         SharedDataPlaneMapping& mappingToUse)
        : processor (processorToUse), mapping (mappingToUse),
          channel (channelToUse), editor (editorToUse), generation (generationToUse),
          maxFrames (maxFramesToUse), quit (quitToUse),
          processorControlActive (processorControlActiveToUse), hostRevisions (revisions)
    {
    }

    void waitForDeferredState (const Bytes& beforeState)
    {
        // These vendors acknowledge state before all engine/controller updates commit. Keep the message
        // thread free and wait for changed state to settle before publishing parameters.
        Bytes previous;
        int stable = 0;
        for (int attempt = 0; attempt < 60 && ! threadShouldExit(); ++attempt)
        {
            sleepMs (25);
            Bytes current;
            invokeExclusiveProcessor ([&] { processor.getState (current); });
            if (! current.empty() && current != beforeState && current == previous)
            {
                if (++stable >= 4) break;
            }
            else stable = 0;
            previous = std::move (current);
        }
    }

protected:
    void run() override
    {
        worker::nameThisThread ("Hostage control");
        while (! threadShouldExit() && ! quit.load (std::memory_order_acquire))
        {
            const auto received = channel.receive (100);
            if (! received)
                continue;
            if (! belongsToGeneration (received.message, generation))
            {
                send (errorReply (generation, received.message.requestId,
                                  "stale plug-in worker generation"));
                continue;
            }

            Message reply;
            reply.type = received.message.type;
            reply.generation = generation;
            reply.requestId = received.message.requestId;
            try
            {
                handle (received.message, reply);
            }
            catch (const WorkerBusy& busy)
            {
                // Not a failure and not a reason to stop: the worker is fine, its message
                // thread is busy, and Hostage retries a "busy:" reply.
                reply = errorReply (generation, received.message.requestId, busy.what());
            }
            catch (...)
            {
                reply = errorReply (generation, received.message.requestId,
                                    "plug-in threw during a control operation");
                quit.store (true, std::memory_order_release);
            }
            send (reply);
        }
    }

private:
    void handle (const Message& message, Message& reply)
    {
        const auto requestId = message.requestId;
        if (message.type == MessageType::getState)
        {
            int pickUpMs = 400;
            bool valid = true;
            if (! message.payload.empty())
            {
                std::string jsonError;
                const auto json = decodeJsonPayload (message, jsonError);
                valid = jsonError.empty() && json.isObject();
                if (valid)
                    pickUpMs = std::clamp (intOf (propOr (json, "pickUpMs", 400)), 10, 2000);
            }
            if (! valid)
                reply = errorReply (generation, requestId, "invalid worker state request");
            else
            {
                invokeExclusiveProcessor ([&] { processor.getState (reply.payload); }, pickUpMs);
                if (reply.payload.size() > maxPayloadBytes)
                    reply = errorReply (generation, requestId,
                                        "plug-in state exceeds the 64 MiB worker limit");
                else
                    reply.type = MessageType::stateReply;
            }
        }
        else if (message.type == MessageType::setParameter)
        {
            std::string jsonError;
            const auto json = decodeJsonPayload (message, jsonError);
            const auto editsValue = prop (json, "edits");
            const auto* edits = arrayOf (editsValue);
            const auto parameterCount = processor.parameters().size();
            std::vector<ParameterEvent> commands;
            bool valid = jsonError.empty() && edits != nullptr;
            if (valid)
                for (const auto& edit : *edits)
                {
                    const auto* fields = arrayOf (edit);
                    if (fields == nullptr || fields->size() != 3 || ! (*fields)[0].isInt()
                        || ! (*fields)[1].isInt() || ! (*fields)[2].isNumber())
                    {
                        valid = false;
                        break;
                    }
                    const auto index = (*fields)[0].asInt();
                    const auto revision = (*fields)[1].asInt();
                    const auto value = static_cast<float> ((*fields)[2].asDouble());
                    if (index < 0 || static_cast<std::uint64_t> (index) >= parameterCount
                        || revision < 0 || revision > 0xffffffffLL || ! std::isfinite (value))
                    {
                        valid = false;
                        break;
                    }
                    commands.push_back ({ static_cast<std::uint32_t> (index), 0,
                        std::clamp (value, 0.0f, 1.0f), parameterValue,
                        static_cast<std::uint32_t> (revision) });
                }
            if (! valid)
                reply = errorReply (generation, requestId, "invalid host parameter edits");
            else
                invokeProcessor ([&]
                {
                    for (const auto& edit : commands)
                        if (hostRevisions.accept (edit.parameterIndex, edit.revision)
                            && std::abs (processor.getValue (edit.parameterIndex) - edit.normalizedValue) > 1.0e-6f)
                            processor.setValueFromHost (edit.parameterIndex, edit.normalizedValue);
                });
        }
        else if (message.type == MessageType::parameterText)
        {
            std::string jsonError;
            const auto json = decodeJsonPayload (message, jsonError);
            const auto index = intOf (propOr (json, "index", -1));
            const auto value = std::clamp ((float) doubleOf (propOr (json, "value", 0.0)), 0.0f, 1.0f);
            const auto maximumLength = std::clamp (intOf (propOr (json, "maximumLength", 128)), 1, 4096);
            if (! jsonError.empty() || index < 0 || static_cast<size_t> (index) >= processor.parameters().size())
                reply = errorReply (generation, requestId, "invalid worker parameter-text request");
            else
            {
                std::string formatted;
                // Hostage says how long a label is worth waiting for: almost nothing.
                invokeProcessor ([&]
                {
                    formatted = processor.valueText (static_cast<size_t> (index), value, maximumLength);
                }, std::clamp (intOf (propOr (json, "pickUpMs", 400)), 10, 2000));
                cv::Object object;
                object.set ("text", formatted);
                reply = makeJsonMessage (MessageType::parameterText, generation, requestId, cv::Value (std::move (object)));
            }
        }
        else if (message.type == MessageType::parameterValueFromText)
        {
            std::string jsonError;
            const auto json = decodeJsonPayload (message, jsonError);
            const auto index = intOf (propOr (json, "index", -1));
            const auto text = firstCharacters (textOf (prop (json, "text")), 4096);
            if (! jsonError.empty() || index < 0 || static_cast<size_t> (index) >= processor.parameters().size())
                reply = errorReply (generation, requestId, "invalid worker parameter parse request");
            else
            {
                float parsed = 0.0f;
                invokeProcessor ([&]
                {
                    parsed = processor.valueFromText (static_cast<size_t> (index), text);
                }, std::clamp (intOf (propOr (json, "pickUpMs", 400)), 10, 2000));
                cv::Object object;
                object.set ("value", static_cast<double> (std::clamp (parsed, 0.0f, 1.0f)));
                reply = makeJsonMessage (MessageType::parameterValueFromText, generation, requestId, cv::Value (std::move (object)));
            }
        }
        else if (message.type == MessageType::setState)
        {
            // The state is the plug-in's own and nothing else. Vanguard's used to travel with
            // a copy of every parameter beside it, written back after the restore because
            // "its bank blob did not bring the sound back". It does: what silenced a restored
            // Vanguard was Hostage itself, writing its MIDI-controller parameters
            // during save, and that copy was one more place it did so. A
            // state saved with the copy still loads; the copy is ignored.
            Bytes beforeState;
            bool deferredState = false, taken = false;
            invokeExclusiveProcessor ([&]
            {
                deferredState = processor.name() == "Massive X" || processor.name() == "Vanguard";
                if (deferredState) processor.getState (beforeState);
                taken = processor.setState (message.payload.data(), message.payload.size());
            });
            if (deferredState && taken) waitForDeferredState (beforeState);
            invokeExclusiveProcessor ([&]
            {
                // A refusal is the plug-in's answer, not a failure: the snapshot still goes back
                // (its parameters are as they were), marked so the host knows.
                auto snapshot = processorSnapshot (processor);
                if (! taken) snapshot.asObject().set ("stateRefused", true);
                reply = makeJsonMessage (MessageType::setState, generation, requestId, snapshot);
            });
        }
        else if (message.type == MessageType::reset)
        {
            invokeProcessor ([&]
            {
                processor.reset();
                reply = makeJsonMessage (MessageType::reset, generation, requestId, processorSnapshot (processor));
            });
        }
        else if (message.type == MessageType::prepare)
        {
            std::string jsonError;
            const auto json = decodeJsonPayload (message, jsonError);
            const auto sampleRate = doubleOf (propOr (json, "sampleRate", 0.0));
            const auto blockSize = intOf (propOr (json, "blockSize", 0));
            if (! jsonError.empty() || ! std::isfinite (sampleRate)
                || sampleRate <= 0.0 || blockSize <= 0
                || blockSize > static_cast<int> (maxFrames))
                reply = errorReply (generation, requestId, "invalid worker prepare request");
            else
            {
                bool prepared = false;
                invokeExclusiveProcessor ([&]
                {
                    const bool newInstance = processor.prepareReplacesInstance (sampleRate, blockSize);
                    if (newInstance) editor.closeViewForNewInstance();
                    try
                    {
                        processor.release();
                        prepared = processor.prepare (sampleRate, blockSize, processor.usesDouble());
                    }
                    catch (...)
                    {
                        // The frame's view was closed for this and there is no instance to open
                        // one on: the frame goes too, so nothing is left that says "ready" with
                        // no view in it while the worker winds down.
                        if (newInstance) editor.destroyNow();
                        throw;
                    }
                    if (newInstance) editor.reopenViewOnNewInstance();
                    if (prepared) publishLatency (processor, mapping);
                });
                // A plug-in that would not start at the new rate or block is silent from here on.
                // That was answered as a success; the host is told, as it is at the first prepare.
                if (! prepared)
                    reply = errorReply (generation, requestId, "the plug-in would not prepare to play");
            }
        }
        else if (message.type == MessageType::release)
        {
            invokeExclusiveProcessor ([&] { processor.release(); });
        }
        else if (message.type == MessageType::setNonRealtime)
        {
            const auto nonRealtime = ! message.payload.empty() && message.payload[0] != 0;
            // A mode hint: not worth holding the control thread for a busy plug-in.
            invokeProcessor ([&] { processor.setNonRealtime (nonRealtime); }, 40);
        }
        else if (message.type == MessageType::getDrumNames)
        {
            cv::Array names;
            invokeProcessor ([&]
            {
                for (int pitch = 0; pitch < 128; ++pitch)
                    names.push_back (cv::Value (processor.noteName (pitch, 10).value_or (std::string())));
            }, 500);
            reply = makeJsonMessage (MessageType::getDrumNames, generation, requestId, cv::Value (std::move (names)));
        }
        else if (message.type == MessageType::getPrograms)
        {
            invokeExclusiveProcessor ([&]
            {
                cv::Array names;
                const auto count = std::max (1, processor.numPrograms());
                for (int index = 0; index < count; ++index)
                    names.push_back (cv::Value (firstCharacters (processor.programName (index), 256)));
                cv::Object object;
                object.set ("programNames", cv::Value (std::move (names)));
                object.set ("currentProgram", processor.currentProgram());
                reply = makeJsonMessage (MessageType::getPrograms, generation, requestId, cv::Value (std::move (object)));
            });
        }
        else if (message.type == MessageType::setProgram)
        {
            std::string jsonError;
            const auto json = decodeJsonPayload (message, jsonError);
            const auto index = intOf (propOr (json, "index", -1));
            int programCount = 0;
            invokeExclusiveProcessor ([&] { programCount = processor.numPrograms(); });
            if (! jsonError.empty() || index < 0 || index >= programCount)
                reply = errorReply (generation, requestId, "invalid worker program index");
            else
                invokeExclusiveProcessor ([&]
                {
                    processor.setCurrentProgram (index);
                    reply = makeJsonMessage (MessageType::setProgram, generation, requestId, processorSnapshot (processor));
                });
        }
        else if (message.type == MessageType::changeProgramName)
        {
            std::string jsonError;
            const auto json = decodeJsonPayload (message, jsonError);
            const auto index = intOf (propOr (json, "index", -1));
            const auto name = firstCharacters (textOf (prop (json, "name")), 256);
            int programCount = 0;
            invokeExclusiveProcessor ([&] { programCount = processor.numPrograms(); });
            if (! jsonError.empty() || index < 0 || index >= programCount)
                reply = errorReply (generation, requestId, "invalid worker program rename");
            else
                invokeExclusiveProcessor ([&] { processor.changeProgramName (index, name); });
        }
        else if (message.type == MessageType::applyVstPreset)
        {
            std::string jsonError;
            const auto json = decodeJsonPayload (message, jsonError);
            const auto preset = cb::pathFromUtf8 (textOf (prop (json, "path")));
            std::error_code fileError;
            if (! jsonError.empty() || ! fs::is_regular_file (preset, fileError))
                reply = errorReply (generation, requestId, "worker could not apply the vendor preset");
            else
            {
                bool applied = false;
                Bytes beforeState;
                // Raw saved state is applied the way NKS and FXP are, and the plug-ins that
                // take it (Transfigure, Vanguard) settle it after acknowledging.
                const auto extension = cb::lowerExtension (preset);
                const bool deferredState = extension != "vstpreset" && extension != "spf2" && extension != "h2p";
                invokeExclusiveProcessor ([&]
                {
                    if (deferredState) processor.getState (beforeState);
                    applied = worker::applyVendorPresetInWorker (processor, preset);
                });
                if (applied && deferredState) waitForDeferredState (beforeState);
                if (applied)
                    invokeExclusiveProcessor ([&]
                    {
                        reply = makeJsonMessage (MessageType::applyVstPreset, generation, requestId, processorSnapshot (processor));
                    });
                if (applied && extension == "spf2")
                    editor.refreshSpireView();
                if (! applied)
                    reply = errorReply (generation, requestId, "worker could not apply the vendor preset");
            }
        }
        else if (message.type == MessageType::editorOpen)
        {
            std::string jsonError;
            const auto json = decodeJsonPayload (message, jsonError);
            const auto hostWindow = jsonError.empty() && json.isObject()
                ? int64Of (propOr (json, "hostWindow", 0)) : (std::int64_t) 0;
            // The bare acknowledgement means "started"; editorResize reports the outcome.
            if (! processor.hasEditor())
            {
                const auto note = processor.editorUnavailableReason();
                reply = errorReply (generation, requestId, ! note.empty() ? note : "This plug-in has no window of its own");
            }
            else if (! editor.open (hostWindow))
                reply = errorReply (generation, requestId, "no host window to show the editor in");
        }
        else if (message.type == MessageType::editorPrewarm)
        {
            // Acknowledge the scheduling, never the construction. Like editorOpen,
            // the expensive work belongs to the message thread after this reply.
            editor.prewarm();
        }
        else if (message.type == MessageType::editorResize)
        {
            // Hostage asking, not telling: is the editor there yet, where, how big.
            // Answered from the control thread without touching the message thread,
            // which may be busy building the very thing being asked about.
            WorkerEditorController::State state {};
            std::int64_t handle = 0;
            int width = 0, height = 0, openDurationMs = 0, prewarmDurationMs = 0;
            bool resizable = false, reused = false, prewarmed = false;
            editor.status (state, handle, width, height, resizable, openDurationMs, reused,
                           prewarmDurationMs, prewarmed);
            cv::Object object;
            object.set ("state", state == WorkerEditorController::State::ready   ? "ready"
                               : state == WorkerEditorController::State::opening ? "opening"
                               : state == WorkerEditorController::State::failed  ? "failed"
                                                                                  : "idle");
            object.set ("hwnd", static_cast<long long> (handle));
            object.set ("width", width);
            object.set ("height", height);
            object.set ("resizable", resizable);
            object.set ("openDurationMs", openDurationMs);
            object.set ("reused", reused);
            object.set ("prewarmDurationMs", prewarmDurationMs);
            object.set ("prewarmed", prewarmed);
            object.set ("stallMs", longestDispatchMs.exchange (0, std::memory_order_acq_rel));
            reply = makeJsonMessage (MessageType::editorResize, generation, requestId, cv::Value (std::move (object)));
        }
        else if (message.type == MessageType::editorSnapshot)
        {
            // ported: was the macOS remote editor's picture; the frame's own pixels now.
            invokeMessageThread ([&] { reply.payload = editor.snapshotPng(); }, 100, false);
        }
        else if (message.type == MessageType::editorInput)
        {
            std::string inputError;
            const auto input = decodeJsonPayload (message, inputError);
            if (inputError.empty() && input.isObject())
            {
                worker::EditorInputEvent event;
                event.kind = textOf (prop (input, "kind"));
                event.x = doubleOf (propOr (input, "x", 0.0));
                event.y = doubleOf (propOr (input, "y", 0.0));
                event.dx = doubleOf (propOr (input, "dx", 0.0));
                event.dy = doubleOf (propOr (input, "dy", 0.0));
                event.right = boolOf (propOr (input, "right", false));
                event.clicks = intOf (propOr (input, "clicks", 1));
                event.text = textOf (prop (input, "text"));
                event.keyCode = intOf (propOr (input, "keyCode", 0));
                // Posted, not waited for: a vendor tracking loop must be able to receive the
                // drag and the release that follow without blocking the pipe.
                MessageLoop::instance().post ([this, event] { editor.input (event); });
            }
        }
        else if (message.type == MessageType::editorClose)
        {
            // The acknowledgement means the native child is no longer owned by the
            // Hostage window. This must complete before that parent is destroyed.
            invokeMessageThread ([&] { editor.closeNow(); }, 400, false);
        }
        else if (message.type == MessageType::ping)
        {
            reply.type = MessageType::pong;
        }
        else if (message.type == MessageType::shutdown)
        {
            quit.store (true, std::memory_order_release);
        }
        else
        {
            reply = errorReply (generation, requestId, "unsupported plug-in worker control command");
        }
    }

    /** Runs `function` on the message thread, optionally under the processor's callback lock,
        waiting a BOUNDED time for that thread to pick it up.

        The bound is the point. The message thread can be busy for seconds — building the
        vendor editor is the case that found this — and while it is, every control request
        that needs it used to queue behind it here, unbounded, so the control thread answered
        nothing at all: Hostage's requests timed out one after another and a worker that was
        merely busy was torn down as dead. Now a job the message thread has not STARTED
        within `pickUpMs` is abandoned and reported as WorkerBusy, which the control loop
        turns into a "busy:" reply Hostage knows to retry. A job that has started is waited
        for however long it takes: `function` refers to this thread's stack, so it must never
        run once this call has returned — the lock below is what guarantees that. */
    template <typename Function>
    void invokeMessageThread (Function&& function, int pickUpMs, bool lockProcessor)
    {
        struct Job
        {
            std::mutex lock;
            bool started = false;
            bool abandoned = false;
            Signal done;
            std::exception_ptr thrown;
        };
        auto job = std::make_shared<Job>();
        MessageLoop::instance().post ([job, &function, lockProcessor]
        {
            {
                const std::scoped_lock lock (job->lock);
                if (job->abandoned)
                    return;
                job->started = true;
            }
            try
            {
                if (lockProcessor)
                {
                    const std::scoped_lock lock (callbackLock);
                    function();
                }
                else
                {
                    function();
                }
            }
            catch (...)
            {
                job->thrown = std::current_exception();
            }
            job->done.signal();
        });

        if (! job->done.wait (pickUpMs))
        {
            {
                const std::scoped_lock lock (job->lock);
                if (! job->started)
                {
                    job->abandoned = true;
                    throw WorkerBusy ("busy: the plug-in's message thread is occupied"
                                      " (building its editor, most likely)");
                }
            }
            job->done.wait();       // it started: let it finish, whatever it takes
        }
        if (job->thrown)
            std::rethrow_exception (job->thrown);
    }

    template <typename Function>
    void invokeProcessor (Function&& function, int pickUpMs = 400)
    {
        invokeMessageThread (std::forward<Function> (function), pickUpMs, true);
    }

    /** Runs a potentially slow state/program operation without holding the callback lock for its
        duration. The lock is used only to establish and clear the hand-off. While the flag is set,
        the audio worker publishes dry effect blocks or silent instrument blocks, so the host keeps
        receiving on-time output and does not mistake a healthy worker for a hang. */
    template <typename Function>
    void invokeExclusiveProcessor (Function&& function, int pickUpMs = 400)
    {
        invokeMessageThread ([&]
        {
            const ProcessorControl control (processorControlActive);
            function();
        }, pickUpMs, false);
    }

    void send (const Message& message)
    {
        std::string ignored;
        // Opaque state replies can be many megabytes. Keep this bounded, but do not impose a
        // shorter deadline than the proxy waiting for the same state round-trip.
        if (! channel.send (message, 3000, ignored))
            quit.store (true, std::memory_order_release);
    }

    HostedPlugin& processor;
    SharedDataPlaneMapping& mapping;
    PluginWorkerControlChannel& channel;
    WorkerEditorController& editor;
    const std::uint32_t generation;
    const std::uint32_t maxFrames;
    std::atomic<bool>& quit;
    std::atomic<bool>& processorControlActive;
    HostParameterRevisions& hostRevisions;
};

#if defined (_WIN32)
class ParentProcessHandle
{
public:
    explicit ParentProcessHandle (std::uint32_t processId)
        : handle (OpenProcess (SYNCHRONIZE, FALSE, static_cast<DWORD> (processId))) {}
    ~ParentProcessHandle() { if (handle != nullptr) CloseHandle (handle); }
    bool isValid() const noexcept { return handle != nullptr; }
    bool isAlive() const noexcept { return handle != nullptr
        && WaitForSingleObject (handle, 0) == WAIT_TIMEOUT; }
private:
    HANDLE handle = nullptr;
};

#elif defined (__APPLE__)
class ParentProcessHandle
{
public:
    explicit ParentProcessHandle (std::uint32_t processId) : pid (processId)
    {
        if (pid != static_cast<std::uint32_t> (::getppid())) return;
        fd = ::kqueue();
        if (fd < 0) return;
        ::fcntl (fd, F_SETFD, FD_CLOEXEC);
        struct kevent event {};
        EV_SET (&event, pid, EVFILT_PROC, EV_ADD | EV_ENABLE, NOTE_EXIT, 0, nullptr);
        if (::kevent (fd, &event, 1, nullptr, 0, nullptr) < 0
            || pid != static_cast<std::uint32_t> (::getppid()))
        {
            ::close (fd);
            fd = -1;
        }
    }
    ~ParentProcessHandle() { if (fd >= 0) ::close (fd); }
    bool isValid() const noexcept { return fd >= 0; }
    bool isAlive() const noexcept
    {
        if (fd < 0 || pid != static_cast<std::uint32_t> (::getppid())) return false;
        struct kevent event {};
        const timespec immediately {};
        int result;
        do { result = ::kevent (fd, nullptr, 0, &event, 1, &immediately); }
        while (result < 0 && errno == EINTR);
        return result == 0;
    }
private:
    std::uint32_t pid;
    int fd = -1;
};
#else
class ParentProcessHandle
{
public:
    explicit ParentProcessHandle (std::uint32_t processId)
        : fd (processId == static_cast<std::uint32_t> (::getppid())
              ? static_cast<int> (::syscall (SYS_pidfd_open, processId, 0)) : -1) {}
    ~ParentProcessHandle() { if (fd >= 0) ::close (fd); }
    bool isValid() const noexcept { return fd >= 0; }
    bool isAlive() const noexcept
    {
        pollfd event { fd, POLLIN, 0 };
        if (fd < 0) return false;
        int status;
        do { status = ::poll (&event, 1, 0); } while (status < 0 && errno == EINTR);
        return status == 0;
    }
private:
    int fd;
};
#endif

class ParentProcessWatchdog final : public WorkerThread
{
public:
    explicit ParentProcessWatchdog (std::uint32_t processId, const SharedMemoryNames& names)
        : parent (processId), resourceNames (names) {}

    ~ParentProcessWatchdog() override { stopThread (1000); }

    bool isValid() const noexcept { return parent.isValid(); }

protected:
    void run() override
    {
        worker::nameThisThread ("Hostage watchdog");
        while (! threadShouldExit())
        {
            if (! parent.isAlive())
            {
               #if defined (__APPLE__)
                // The host can no longer remove its private endpoints. Names were
                // validated by openWorker before this watchdog was started.
                ::unlink (resourceNames.inputReady.c_str());
                ::unlink (resourceNames.outputReady.c_str());
                ::unlink ((resourceNames.controlPipe + "_in").c_str());
                ::unlink ((resourceNames.controlPipe + "_out").c_str());
                ::rmdir (fs::path (resourceNames.inputReady).parent_path().c_str());
               #endif
                // This thread is deliberately independent of the message loop and the audio
                // worker. If vendor construction, state code, or an editor has wedged either of
                // those, a dead Hostage parent must still reap this orphan and its OS handles.
               #if defined (_WIN32)
                if (TerminateProcess (GetCurrentProcess(), 73) == FALSE)
               #endif
                    std::_Exit (73);
                return;
            }
            for (int i = 0; i < 25 && ! threadShouldExit(); ++i) sleepMs (10);
        }
    }

private:
    ParentProcessHandle parent;
    const SharedMemoryNames resourceNames;
};

std::optional<Bytes> readBytes (const fs::path& file)
{
    std::ifstream input (file, std::ios::binary);
    if (! input) return std::nullopt;
    return Bytes ((std::istreambuf_iterator<char> (input)), std::istreambuf_iterator<char>());
}
} // namespace

#ifdef _WIN32
int wmain (int argc, wchar_t** wide)
{
    const auto argv = conspire::host::workerArguments (argc, wide);
#else
int main (int argc, char* argv[])
{
#endif
    if (argc != 15 || std::string (argv[1]) != "--run")
        return 64;

    // ported: the old framework had to be told this was an application before it would make the
    // process per-monitor-DPI aware, or a child editor at 125% drew at 100% with a black margin.
    // Ours says so directly.
   #if defined (_WIN32)
    SetProcessDpiAwarenessContext (DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
   #elif defined (__linux__)
    // Plug-ins draw with Xlib from threads of their own; the library must know before anything.
    if (auto* initThreads = reinterpret_cast<int (*)()> (::dlsym (RTLD_DEFAULT, "XInitThreads"))) initThreads();
   #endif
    worker::keepWindowSystemErrorsQuiet();

    const auto parseInt = [] (const std::string& text) -> long long
    {
        try { return std::stoll (text); } catch (...) { return 0; }
    };
    const auto generation = static_cast<std::uint32_t> (parseInt (argv[2]));
    SharedMemoryNames names { argv[3], argv[4], argv[5], argv[6] };
    const auto descriptionFile = cb::pathFromUtf8 (argv[7]);
    const std::string statePath = argv[8];
    const auto sampleRate = [&] { try { return std::stod (argv[9]); } catch (...) { return 0.0; } }();
    const auto blockSize = static_cast<int> (parseInt (argv[10]));
    const std::string workerJobName = argv[11];
    const auto crashDumpDirectory = cb::pathFromUtf8 (argv[12]);
    const auto workerBuildSha256 = conspire::txt::toLowerCase (argv[13]);
    const auto parentProcessId = static_cast<std::uint32_t> (parseInt (argv[14]));
    ParentProcessHandle parent (parentProcessId);
    ParentProcessWatchdog parentWatchdog (parentProcessId, names);

    SharedDataPlaneMapping mapping;
    PluginWorkerControlChannel control;
    std::string error;
    if (generation == 0 || ! std::isfinite (sampleRate) || sampleRate <= 0.0
        || blockSize <= 0 || ! parent.isValid() || ! parentWatchdog.isValid()
        || ! mapping.openWorker (names, error) || ! control.openWorker (names.controlPipe, error)
        || mapping.dataPlane().getHeader()->workerGeneration != generation)
        return 65;
   #if defined (_WIN32)
    if (! PluginWorkerJob::joinCurrentProcess (workerJobName, error))
    {
        control.send (errorReply (generation, 0, error), 1000, error);
        return 65;
    }
   #else
    (void) workerJobName;
   #endif
    if (! parentWatchdog.startThread())
        return 65;

    const auto descriptionXml = cb::readFile (descriptionFile);
    const auto description = descriptionXml ? xml::parse (*descriptionXml) : std::nullopt;
    if (! description.has_value() || ! description->hasTagName ("PLUGIN"))
    {
        control.send (errorReply (generation, 0, "unreadable plug-in description"), 1000, error);
        return 66;
    }

    PluginWorkerCrashReporter crashReporter;
    std::string crashDumpError;
    const auto crashDumpsAvailable = crashReporter.install (
        crashDumpDirectory, generation, description->getStringAttribute ("name"), workerBuildSha256, crashDumpError);

    std::unique_ptr<HostedPlugin> processor;
    try
    {
        processor = worker::loadFromDescription (*descriptionXml, error);
        // A vendor constructor is allowed to install its own top-level filter. Put the worker's
        // boundary back before any state, prepare or processing callback can enter vendor code.
        crashReporter.reinstall();
    }
    catch (const std::exception& exception)
    {
        error = std::string ("plug-in constructor failed: ") + exception.what();
    }
    catch (...)
    {
        error = "plug-in constructor failed";
    }

    if (processor == nullptr)
    {
        const auto message = ! error.empty() ? error : std::string ("plug-in could not be created");
        control.send (errorReply (generation, 0, message), 1000, error);
        return 67;
    }

    const auto config = mapping.dataPlane().getHeader()->config;
    try
    {
        if (blockSize > static_cast<int> (config.maxFrames))
            throw std::runtime_error ("initial plug-in block exceeds shared memory");
        // Preserve the bus state negotiated by the format at construction. Enabling every
        // optional sidechain and auxiliary output here changes the plug-in's topology and can
        // make an otherwise ordinary stereo instance exceed the shared-memory channel budget.
        if (processor->totalInputs() > static_cast<int> (config.maxInputChannels)
            || processor->totalOutputs() > static_cast<int> (config.maxOutputChannels))
            throw std::runtime_error ("plug-in bus layout exceeds shared memory");

        if (statePath != "-")
        {
            const auto state = readBytes (cb::pathFromUtf8 (statePath));
            if (! state)
                throw std::runtime_error ("could not read initial plug-in state");
            processor->setState (state->data(), state->size());
        }

        if (! processor->prepare (sampleRate, blockSize, processor->supportsDouble()))
            throw std::runtime_error ("the plug-in would not prepare to play");
        crashReporter.reinstall();
        publishLatency (*processor, mapping);

        if (! control.send (makeJsonMessage (MessageType::createReply, generation, 0,
                                             createMetadata (*processor, crashDumpsAvailable,
                                                             crashDumpError,
                                                             workerBuildSha256)), 5000, error))
            return 70;
    }
    catch (const std::exception& exception)
    {
        control.send (errorReply (generation, 0,
                                  std::string ("plug-in failed during worker startup: ") + exception.what()),
                      1000, error);
        return 69;
    }
    catch (...)
    {
        control.send (errorReply (generation, 0, "plug-in failed during worker startup"),
                      1000, error);
        return 69;
    }

    std::atomic<bool> quit { false };
    std::atomic<bool> processorControlActive { false };
    WorkerEditorController editor (*processor, processorControlActive);
    HostParameterRevisions hostRevisions (processor->parameters().size());
    WorkerAudioThread audio (*processor, mapping, processorControlActive, hostRevisions);
    WorkerControlThread commands (*processor, control, editor, generation,
                                  config.maxFrames, quit, processorControlActive, hostRevisions, mapping);
    const auto audioStarted = audio.startThread();
    const auto commandsStarted = audioStarted && commands.startThread();
    if (! commandsStarted)
    {
        // A half-started worker must not destroy the processor/mapping underneath the audio
        // thread while unwinding startup.
        quit.store (true, std::memory_order_release);
        commands.signalThreadShouldExit();
        audio.signalThreadShouldExit();
        mapping.signalInputReady();
        commands.stopThread (500);
        audio.stopThread (1500);
        return 71;
    }

    auto& loop = MessageLoop::instance();
    while (! quit.load (std::memory_order_acquire) && ! audio.processorFailed()
           && parent.isAlive())
    {
        // One turn is meant to be about 20 ms. A turn that takes much longer is one message
        // handler — a plug-in window painting, most likely — holding the thread, and its
        // length is what Hostage's log needs to know.
        const auto started = counterMs();
        loop.runFor (20);
        processor->idle();
        bool readLatency = processor->latencyMayHaveChanged();
        // A restart the plug-in asked for stops it and frees its buffers, so it is kept out of
        // idle(), which runs beside process(): the audio thread is held off as for any prepare.
        if (processor->restartWanted())
        {
            const ProcessorControl control (processorControlActive);
            // A plug-in that will not start again plays nothing from here on, and no request is
            // open to answer with an error as a failed prepare is. The worker ends instead, with
            // the exit code of a processor that failed: the host's next block finds it gone,
            // bypasses the part and says so. (The answer was dropped, and the part stayed in
            // the rack, silent.)
            if (! processor->restart())
            {
                audio.processorFailedOutsideBlock();
                break;
            }
            readLatency = true;
        }
        if (readLatency) publishLatency (*processor, mapping);
        editor.checkFloatingClose();
        const auto took = static_cast<int> (counterMs() - started);
        if (took > longestDispatchMs.load (std::memory_order_relaxed))
            longestDispatchMs.store (took, std::memory_order_relaxed);
    }

    quit.store (true, std::memory_order_release);
    commands.signalThreadShouldExit();
    audio.signalThreadShouldExit();
    mapping.signalInputReady();

    // A control request may already be waiting on the message thread when audio failure or parent
    // death starts shutdown. Keep the loop turning briefly so that request can unwind while all
    // of its referenced objects still exist; stopping dispatch first would strand the control
    // thread inside a synchronous message-thread call.
    const auto controlDeadline = counterMs() + 1500.0;
    while (commands.isThreadRunning() && counterMs() < controlDeadline)
        loop.runFor (10);

    commands.stopThread (100);
    audio.stopThread (1500);
    if (commands.stillInRun() || audio.stillInRun())
    {
        // A thread that missed its deadline is still inside the plug-in, or waiting on it.
        // Destroying the plug-in under it crashed at exit, and the crash was put down to the
        // plug-in. The process ends here instead, as the watchdog ends it; the host removes
        // the pipe and the mapping.
        const int code = audio.processorFailed() ? 72 : 0;
       #if defined (_WIN32)
        if (TerminateProcess (GetCurrentProcess(), static_cast<UINT> (code)) == FALSE)
       #endif
            std::_Exit (code);
    }
    editor.destroyNow();    // message thread, and the loop is over: release the parked editor
    {
        const std::scoped_lock lock (callbackLock);
        processor->release();
    }
    const auto failed = audio.processorFailed();
    processor.reset();
    return failed ? 72 : 0;
}
