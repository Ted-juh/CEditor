// HoSTagePluginWorker — one live VST3 instance in one disposable process.
//
// Audio/MIDI uses the fixed shared-memory pipeline; this process may wait, allocate, crash or be
// terminated without ever making Hostage's audio callback wait. State/editor lifecycle uses the
// named control pipe. One worker per instance makes every death attributable and restartable.

#include "HostedPluginFormats.h"
#include "HostedParameterGroups.h"
#include "PluginWorkerControlChannel.h"
#include "PluginWorkerCrashReporter.h"
#include "PluginWorkerJob.h"
#include "PluginWorkerSharedMemory.h"
#include "VendorPresetLoader.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <stdexcept>
#include <utility>
#include <vector>
#if JUCE_MAC
 #include "MacRemoteEditor.h"
 #include <sys/event.h>
 #include <fcntl.h>
 #include <unistd.h>
#endif

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#elif JUCE_LINUX
 #include <poll.h>
 #include <sys/syscall.h>
 #include <unistd.h>
#endif

namespace
{
using namespace conspire::host::plugin_worker;

/** Whether this is one of the parameters a VST3 built with JUCE lists for MIDI controllers.

    Such a plug-in has, after its own parameters, one for every controller on every channel
    ("MIDI CC 0|7": 16 x 130 of them, ids from 'mcm\0' up), because that is how a VST3 is sent
    controllers at all. Setting one IS sending that controller, pitch bend and channel pressure
    included, whether or not the value is new. */
bool isMidiControllerParameter (const juce::AudioProcessorParameter& parameter)
{
    constexpr juce::int64 first = 0x6d636d00, count = 16 * 130;
    if (const auto* hosted = dynamic_cast<const juce::HostedAudioProcessorParameter*> (&parameter))
    {
        const auto id = hosted->getParameterID().getLargeIntValue();
        return id >= first && id < first + count;
    }
    return false;
}

juce::var parameterMetadata (juce::AudioProcessor& processor)
{
    juce::Array<juce::var> result;
    std::map<const juce::AudioProcessorParameter*, juce::String> groups;
    conspire::host::collectGroups(processor.getParameterTree(),{},groups);
    const auto parameters = processor.getParameters();
    for (int index = 0; index < parameters.size(); ++index)
    {
        const auto* parameter = parameters[index];
        auto* object = new juce::DynamicObject();
        const auto* hosted = dynamic_cast<const juce::HostedAudioProcessorParameter*> (parameter);
        object->setProperty ("index", index);
        object->setProperty ("id", hosted != nullptr ? hosted->getParameterID()
                                                   : "#" + juce::String (index));
        object->setProperty ("name", parameter->getName (128));
        const auto* group = dynamic_cast<const conspire::host::HostedParameterGroup*> (parameter);
        object->setProperty ("group", group ? group->groupPath() : groups[parameter]);
        object->setProperty ("label", parameter->getLabel());
        object->setProperty ("value", parameter->getValue());
        object->setProperty ("defaultValue", parameter->getDefaultValue());
        object->setProperty ("steps", parameter->getNumSteps());
        object->setProperty ("discrete", parameter->isDiscrete());
        object->setProperty ("automatable", parameter->isAutomatable());
        result.add (juce::var (object));
    }
    return result;
}

juce::var createMetadata (juce::AudioProcessor& processor, bool crashDumpsAvailable,
                          const juce::String& crashDumpError,
                          const juce::String& workerBuildSha256)
{
    juce::Array<juce::var> programNames;
    const auto programCount = juce::jmax (1, processor.getNumPrograms());
    for (int index = 0; index < programCount; ++index)
        programNames.add (processor.getProgramName (index).substring (0, 256));

    auto* object = new juce::DynamicObject();
    object->setProperty ("ok", true);
    object->setProperty ("name", processor.getName());
    object->setProperty ("inputs", processor.getTotalNumInputChannels());
    object->setProperty ("outputs", processor.getTotalNumOutputChannels());
    object->setProperty ("acceptsMidi", processor.acceptsMidi());
    object->setProperty ("producesMidi", processor.producesMidi());
    object->setProperty ("midiEffect", processor.isMidiEffect());
    object->setProperty ("hasEditor", processor.hasEditor());
    object->setProperty ("latencySamples", processor.getLatencySamples());
    object->setProperty ("tailSeconds", processor.getTailLengthSeconds());
    object->setProperty ("doublePrecision", processor.supportsDoublePrecisionProcessing());
    object->setProperty ("currentProgram", juce::jlimit (
        0, programCount - 1, processor.getCurrentProgram()));
    object->setProperty ("crashDumpsAvailable", crashDumpsAvailable);
    object->setProperty ("crashDumpError", crashDumpError.substring (0, 512));
    object->setProperty ("workerBuildSha256", workerBuildSha256);
    object->setProperty ("programNames", programNames);
    object->setProperty ("parameters", parameterMetadata (processor));
    return juce::var (object);
}

Message errorReply (juce::uint32 generation, juce::int64 requestId,
                    const juce::String& detail)
{
    auto* object = new juce::DynamicObject();
    object->setProperty ("ok", false);
    object->setProperty ("error", detail);
    return makeJsonMessage (MessageType::error, generation, requestId, juce::var (object));
}

juce::var parameterValues (juce::AudioProcessor& processor)
{
    juce::Array<juce::var> result;
    const auto parameters = processor.getParameters();
    result.ensureStorageAllocated (parameters.size());
    for (const auto* parameter : parameters)
        result.add (parameter->getValue());
    return juce::var (result);
}

juce::var processorSnapshot (juce::AudioProcessor& processor)
{
    auto* result = new juce::DynamicObject();
    const auto programs = juce::jmax (1, processor.getNumPrograms());
    result->setProperty ("currentProgram", juce::jlimit (
        0, programs - 1, processor.getCurrentProgram()));
    result->setProperty ("parameters", parameterValues (processor));
    return juce::var (result);
}

class WorkerPlayHead final : public juce::AudioPlayHead
{
public:
    void update (const BlockHeader& block,int offset=0,double rate=0)
    {
        PositionInfo next;
        const auto flags = block.transportFlags;
        if ((flags & transportSamplePositionValid) != 0)
            next.setTimeInSamples (block.samplePosition+offset);
        if ((flags & transportPpqValid) != 0)
            next.setPpqPosition (block.ppqPosition+(rate>0?offset*block.bpm/(60.*rate):0));
        if ((flags & transportBpmValid) != 0)
            next.setBpm (block.bpm);
        next.setIsPlaying ((flags & transportPlaying) != 0);
        next.setIsRecording ((flags & transportRecording) != 0);
        next.setIsLooping ((flags & transportLooping) != 0);
        position = next;
    }

    juce::Optional<PositionInfo> getPosition() const override { return position; }

private:
    PositionInfo position;
};

// Accessed under the processor callback lock. Audio and control may carry the
// same host edit: a late duplicate must never undo an edit made inside the VST.
class HostParameterRevisions
{
public:
    explicit HostParameterRevisions (int count) : applied (static_cast<size_t> (count)) {}
    bool accept (size_t index, juce::uint32 revision)
    {
        if (static_cast<juce::int32> (revision - applied[index]) <= 0)
            return false;
        applied[index] = revision;
        return true;
    }
private:
    std::vector<juce::uint32> applied;
};

class WorkerAudioThread final : public juce::Thread
{
public:
    WorkerAudioThread (juce::AudioProcessor& processorToUse, SharedDataPlaneMapping& mappingToUse,
                       std::atomic<bool>& processorControlActiveToUse, HostParameterRevisions& revisions)
        : juce::Thread ("Hostage plug-in audio worker"), processor (processorToUse),
          mapping (mappingToUse), config (mapping.dataPlane().getHeader()->config),
          floatBuffer (static_cast<int> (juce::jmax (config.maxInputChannels,
                                                     config.maxOutputChannels)),
                       static_cast<int> (config.maxFrames)),
          doubleBuffer (floatBuffer.getNumChannels(), floatBuffer.getNumSamples()),
          hostRevisions (revisions), processorControlActive (processorControlActiveToUse),
          passThroughWhileSuspended (processor.getTotalNumInputChannels() > 0
                                     || processor.isMidiEffect())
    {
        midi.ensureSize (config.maxMidiBytes + 512);
        segmentMidi.ensureSize(config.maxMidiBytes+512);segmentedMidi.ensureSize(config.maxMidiBytes+512);
        processor.setPlayHead (&playHead);
        const auto parameters = processor.getParameters();
        lastParameterValues.reserve (static_cast<size_t> (parameters.size()));
        midiControllerParameters.reserve (static_cast<size_t> (parameters.size()));
        for (auto* parameter : parameters)
        {
            lastParameterValues.push_back (parameter->getValue());
            midiControllerParameters.push_back (isMidiControllerParameter (*parameter));   // not asked on the audio thread
        }
    }

    ~WorkerAudioThread() override { processor.setPlayHead (nullptr); }

    bool processorFailed() const noexcept { return failed.load (std::memory_order_acquire); }

    void run() override
    {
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
                       != static_cast<juce::uint32> (BlockStatus::ready)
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

            const juce::ScopedLock callbackLock (processor.getCallbackLock());
            // A control operation may have begun after the first check while this thread waited
            // for a block already inside processBlock to finish.
            if (processorControlActive.load (std::memory_order_acquire))
            {
                publishSuspended (block, *header, sequence);
                continue;
            }
            try
            {

                playHead.update (*header);
                if (! decodeMidi ({ block.inputMidiCapacity().data(), header->inputMidiBytes },
                                  midi, header->numFrames))
                {
                    publishFailure (block, sequence, BlockStatus::invalidBlock);
                    break;
                }

                const auto useDouble = processor.getProcessingPrecision()
                                     == juce::AudioProcessor::doublePrecision;
                if (useDouble)
                {
                    prepareAudio (doubleBuffer, block, *header);
                    juce::ScopedNoDenormals noDenormals;
                    processTimed (doubleBuffer,block,*header);
                    copyOutput (doubleBuffer, block, *header);
                }
                else
                {
                    prepareAudio (floatBuffer, block, *header);
                    juce::ScopedNoDenormals noDenormals;
                    processTimed (floatBuffer,block,*header);
                    copyOutput (floatBuffer, block, *header);
                }

                captureParameterChanges (block, *header);
                const auto encoded = encodeMidiKeepingReleases (midi, block.outputMidiCapacity());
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
    void applyParameterEvents (const BlockView& block, const BlockHeader& header,int first,int last)
    {
        const auto& parameters = processor.getParameters();
        const auto events = block.inputParameterCapacity();
        for(int index=first;index<last;++index)
        {
            const auto& event = events[index];
            if (event.parameterIndex >= static_cast<juce::uint32> (parameters.size())
                || event.sampleOffset >= header.numFrames)
                continue;
            if (! hostRevisions.accept (event.parameterIndex, event.revision)) continue;
            auto* parameter = parameters[static_cast<int> (event.parameterIndex)];
            const auto value = juce::jlimit (0.0f, 1.0f, event.normalizedValue);
            // A MIDI-controller parameter written with the value it has is a controller sent for
            // nothing: a morph blends every parameter, these too.
            if (midiControllerParameters[event.parameterIndex] && std::abs (parameter->getValue() - value) <= 1.0e-6f)
                continue;
            if ((event.flags & parameterGestureBegin) != 0)
                parameter->beginChangeGesture();
            parameter->setValue (value);
            if ((event.flags & parameterGestureEnd) != 0)
                parameter->endChangeGesture();
        }
    }

    template <typename Sample>
    static void prepareAudio (juce::AudioBuffer<Sample>& audio, const BlockView& block,
                              const BlockHeader& header)
    {
        audio.setSize (static_cast<int> (juce::jmax (header.numInputChannels,
                                                     header.numOutputChannels)),
                       static_cast<int> (header.numFrames), false, false, true);
        for (int channel = 0; channel < audio.getNumChannels(); ++channel)
            if (channel < static_cast<int> (header.numInputChannels))
                for (int frame = 0; frame < audio.getNumSamples(); ++frame)
                    audio.setSample (channel, frame, static_cast<Sample> (
                        block.inputChannel (static_cast<juce::uint32> (channel))[frame]));
            else
                audio.clear (channel, 0, audio.getNumSamples());
    }

    template <typename Sample>
    static void copyOutput (const juce::AudioBuffer<Sample>& audio, const BlockView& block,
                            const BlockHeader& header)
    {
        for (juce::uint32 channel = 0; channel < header.numOutputChannels; ++channel)
            if (channel < static_cast<juce::uint32> (audio.getNumChannels()))
                for (juce::uint32 frame = 0; frame < header.numFrames; ++frame)
                    block.outputChannel (channel)[frame]
                        = static_cast<double> (audio.getSample (static_cast<int> (channel),
                                                               static_cast<int> (frame)));
            else
                std::fill_n (block.outputChannel (channel), header.numFrames, 0.0);
    }

    void captureParameterChanges (const BlockView& block, BlockHeader& header)
    {
        const auto parameters = processor.getParameters();
        auto output = block.outputParameterCapacity();
        juce::uint32 count = 0;
        size_t inspected = 0;
        while (inspected < juce::jmin (static_cast<size_t> (parameters.size()),
                                      maxParameterInspectionsPerBlock)
               && count < static_cast<juce::uint32> (output.size()))
        {
            const auto index = parameterScanCursor;
            parameterScanCursor = (parameterScanCursor + 1)
                                % static_cast<size_t> (parameters.size());
            ++inspected;
            const auto value = parameters[index]->getValue();
            if (index >= lastParameterValues.size() || value != lastParameterValues[index])
            {
                output[count++] = { static_cast<juce::uint32> (index), 0, value, parameterValue };
                if (index < lastParameterValues.size())
                    lastParameterValues[index] = value;
            }
        }
        header.outputParameterEvents = count;
    }

    void publish (const BlockView& block, juce::uint64 sequence, juce::uint32 midiBytes,
                  BlockStatus status)
    {
        block.finishOutput (sequence, midiBytes, status);
        mapping.dataPlane().getHeader()->latestOutputSequence.store (
            sequence, std::memory_order_release);
        std::atomic_thread_fence (std::memory_order_release);
        if (! mapping.signalOutputReady())
            failed.store (true, std::memory_order_release);
    }

    void publishFailure (const BlockView& block, juce::uint64 sequence, BlockStatus status)
    {
        publish (block, sequence, 0, status);
        failed.store (true, std::memory_order_release);
    }

    void publishSuspended (const BlockView& block, BlockHeader& header, juce::uint64 sequence)
    {
        for (juce::uint32 channel = 0; channel < header.numOutputChannels; ++channel)
        {
            auto* output = block.outputChannel (channel);
            if (passThroughWhileSuspended && channel < header.numInputChannels)
                std::copy_n (block.inputChannel (channel), header.numFrames, output);
            else
                std::fill_n (output, header.numFrames, 0.0);
        }

        header.outputParameterEvents = 0;
        juce::uint32 midiBytes = 0;
        if (passThroughWhileSuspended && header.inputMidiBytes <= block.outputMidiCapacity().size())
        {
            std::copy_n (block.inputMidiCapacity().data(), header.inputMidiBytes,
                         block.outputMidiCapacity().data());
            midiBytes = header.inputMidiBytes;
        }
        publish (block, sequence, midiBytes, BlockStatus::processed);
    }

    template <typename Sample>
    void processTimed (juce::AudioBuffer<Sample>& buffer,const BlockView& block,const BlockHeader& header)
    {
        const auto start = juce::Time::getHighResolutionTicks();
        const auto events=block.inputParameterCapacity();
        const int total=(int)header.inputParameterEvents;
        int index=0,first=0;
        segmentedMidi.clear();
        while(first<buffer.getNumSamples())
        {
            const int begin=index;
            while(index<total && (int)events[(size_t)index].sampleOffset<=first)++index;
            applyParameterEvents(block,header,begin,index);
            const int end=index<total?juce::jlimit(first+1,buffer.getNumSamples(),(int)events[(size_t)index].sampleOffset):buffer.getNumSamples();
            if(first==0 && end==buffer.getNumSamples()){processor.processBlock(buffer,midi);break;}
            juce::AudioBuffer<Sample> slice(buffer.getArrayOfWritePointers(),buffer.getNumChannels(),first,end-first);
            playHead.update(header,first,processor.getSampleRate());
            segmentMidi.clear();segmentMidi.addEvents(midi,first,end-first,-first);
            processor.processBlock(slice,segmentMidi);segmentedMidi.addEvents(segmentMidi,0,end-first,first);
            first=end;
            if(first==buffer.getNumSamples())midi.swapWith(segmentedMidi);
        }
        const auto elapsed = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - start);
        const auto rate = processor.getSampleRate();
        if (rate <= 0.0 || buffer.getNumSamples() == 0) return;
        const auto duration = buffer.getNumSamples() / rate;
        const auto load = elapsed / duration;
        const auto weight = juce::jmin (1.0, duration / 0.25);
        smoothedLoad = smoothedLoad < 0.0 ? load : smoothedLoad + weight * (load - smoothedLoad);
        mapping.dataPlane().getHeader()->processorLoad.store (
            1u + (juce::uint32) juce::roundToInt (juce::jlimit (0.0, 1000.0, smoothedLoad) * 1000.0),
            std::memory_order_relaxed);
    }

    double smoothedLoad = -1.0;
    juce::AudioProcessor& processor;
    SharedDataPlaneMapping& mapping;
    const DataPlaneConfig config;
    juce::AudioBuffer<float> floatBuffer;
    juce::AudioBuffer<double> doubleBuffer;
    juce::MidiBuffer midi,segmentMidi,segmentedMidi;
    WorkerPlayHead playHead;
    std::vector<float> lastParameterValues;
    std::vector<bool> midiControllerParameters;
    size_t parameterScanCursor = 0;
    juce::uint64 lastProcessedSequence = 0;
    std::atomic<bool> failed { false };
    HostParameterRevisions& hostRevisions;
    std::atomic<bool>& processorControlActive;
    const bool passThroughWhileSuspended = false;
};

class WorkerEditorController
{
public:
    explicit WorkerEditorController (juce::AudioProcessor& processorToUse)
        : processor (processorToUse) {}

    enum class State : int { idle = 0, opening, ready, failed };

    /** Control thread, after Hostage has finished preparing and restoring the processor.
        Construct the expensive vendor GUI under a message-only window before Hostage asks
        to see it. The first visible open can then use the same cheap reparent path as every
        later open, without putting a window on screen. */
    void prewarm()
    {
       #if JUCE_WINDOWS
        if (processor.hasEditor())
            juce::MessageManager::callAsync ([this] { prewarmOnMessageThread(); });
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
    bool open (juce::int64 hostWindow)
    {
        if (hostWindow == 0)
            return false;
        // Always posted, never short-circuited on "already ready": the pane's editor closes
        // and a floating one opens in the same instant, and the close is a posted message
        // still in flight. Answering "ready" from here handed Hostage the OLD window, which
        // the close then destroyed — "Opening…" for ever, the first time. Posting the open
        // behind the close, and publishing nothing until it has run, makes the sequence the
        // message thread's, in order.
        handle.store (0, std::memory_order_release);
        state.store (State::opening, std::memory_order_release);
        juce::MessageManager::callAsync ([this, hostWindow] { openOnMessageThread (hostWindow); });
        return true;
    }

    /** Control thread. Reads what the message thread last published; never blocks. */
    void status (State& stateOut, juce::int64& handleOut, int& widthOut, int& heightOut,
                 int& openDurationOut, bool& reusedOut, int& prewarmDurationOut,
                 bool& prewarmedOut) const noexcept
    {
        stateOut = state.load (std::memory_order_acquire);
        handleOut = handle.load (std::memory_order_acquire);
        widthOut = width.load (std::memory_order_acquire);
        heightOut = height.load (std::memory_order_acquire);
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
        juce::MessageManager::callAsync ([this]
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
                if (frame->recreateEditor (processor))
                    return;
            }
            catch (...) {}
            destroyNow();
            state.store (State::failed, std::memory_order_release);
        });
    }

    void closeNow() { closeOnMessageThread(); }
   #if JUCE_MAC
    void closeRemote()
    {
        handle.store (0, std::memory_order_release);
        state.store (State::idle, std::memory_order_release);
        juce::MessageManager::callAsync ([this] { closeOnMessageThread(); });
    }
   #endif
    void destroyNow()
    {
       #if JUCE_MAC
        macPublisher.stop();
       #endif
        frame.reset();
        frameHostWindow = 0;
        handle.store (0, std::memory_order_release);
        state.store (State::idle, std::memory_order_release);
    }

private:
    void prewarmOnMessageThread()
    {
       #if JUCE_WINDOWS
        if (frame != nullptr)
            return;
        const auto started = juce::Time::getMillisecondCounterHiRes();
        try
        {
            const auto parkingWindow = static_cast<juce::int64> (
                reinterpret_cast<juce::pointer_sized_int> (HWND_MESSAGE));
            if (! createFrame (parkingWindow))
                return;
            frameHostWindow = 0;  // parked, not owned by any Hostage peer
            prewarmDurationMs.store (static_cast<int> (
                juce::Time::getMillisecondCounterHiRes() - started), std::memory_order_release);
            prewarmed.store (true, std::memory_order_release);
        }
        catch (...)
        {
            frame.reset();
        }
       #endif
    }

    bool createFrame (juce::int64 parentWindow)
    {
        auto* editor = processor.createEditorIfNeeded();
        if (editor == nullptr)
            return false;
        frame = std::make_unique<Frame> (*this, editor);
        // Off-screen until Hostage places it: the window exists at the plug-in's size
        // the moment it is created, and without this it appeared at the host window's
        // origin for up to a poll tick before jumping to where it belonged.
        #if JUCE_WINDOWS
        frame->setTopLeftPosition (-32000, -32000);
        #endif
        // On the prewarm path the parent is HWND_MESSAGE; on a cold explicit open it is
        // the Hostage peer. Both make a child with no taskbar button or foreground claim.
       #if JUCE_MAC
        juce::ignoreUnused (parentWindow);
        // A hidden worker view renders into the remote layer embedded by the host.
        frame->setName (processor.getName());
        frame->addToDesktop (0);
        if (auto* peer = frame->getPeer())
            ((NSView*) peer->getNativeHandle()).window.alphaValue = 0;
       #else
        frame->addToDesktop (0, reinterpret_cast<void*> (
            static_cast<juce::pointer_sized_int> (parentWindow)));
       #endif
        frame->setVisible (true);
        if (frame->getPeer() == nullptr)
        {
            frame.reset();
            return false;
        }
       #if JUCE_MAC
        if (macPublisher.start (frame->getPeer()->getNativeHandle()) == 0)
        {
            macPublisher.stop();
            frame.reset();
            return false;
        }
       #endif
        publishSize();
        return true;
    }

    void openOnMessageThread (juce::int64 hostWindow)
    {
        const auto started = juce::Time::getMillisecondCounterHiRes();
       #if JUCE_WINDOWS
        if (frame != nullptr && ! hasValidNativeWindow())
            frame.reset();
        if (frame != nullptr && frameHostWindow != hostWindow
            && ! setNativeParent (reinterpret_cast<HWND> (
                static_cast<juce::pointer_sized_int> (hostWindow))))
            frame.reset();
       #elif ! JUCE_MAC
        if (frame != nullptr && frameHostWindow != hostWindow)
            frame.reset();
       #endif
        if (frame != nullptr)
        {
            frameHostWindow = hostWindow;
            #if JUCE_WINDOWS
            frame->setTopLeftPosition (-32000, -32000);
            #endif
            frame->setVisible (true);
           #if JUCE_MAC
            macPublisher.start (frame->getPeer()->getNativeHandle());
           #endif
            publishHandle();
            publishSize();
            openDurationMs.store (static_cast<int> (
                juce::Time::getMillisecondCounterHiRes() - started), std::memory_order_release);
            reused.store (true, std::memory_order_release);
            state.store (State::ready, std::memory_order_release);
            return;
        }
        try
        {
            if (! createFrame (hostWindow))
            {
                state.store (State::failed, std::memory_order_release);
                return;
            }
            frameHostWindow = hostWindow;
            publishHandle();
            openDurationMs.store (static_cast<int> (
                juce::Time::getMillisecondCounterHiRes() - started), std::memory_order_release);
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
       #if JUCE_MAC
        macPublisher.stop();
       #endif
        if (frame != nullptr)
        {
            frame->setVisible (false);
           #if JUCE_WINDOWS
            // Keep the vendor editor alive while Hostage destroys the pane or floating parent.
            // HWND_MESSAGE is process-neutral parking: the same child can later be reparented
            // into the next Hostage peer without re-running createEditorIfNeeded().
            if (! setNativeParent (HWND_MESSAGE))
                frame.reset();
           #elif ! JUCE_MAC
            frame.reset();
           #endif
            // Mac retains its invisible local editor, like Windows parking. No
            // native parent belongs to the host; reconnect the layer on reopen.
        }
        frameHostWindow = 0;
        handle.store (0, std::memory_order_release);
        state.store (State::idle, std::memory_order_release);
    }

   #if JUCE_WINDOWS
    bool hasValidNativeWindow() const
    {
        const auto* peer = frame != nullptr ? frame->getPeer() : nullptr;
        return peer != nullptr && IsWindow (static_cast<HWND> (peer->getNativeHandle())) != FALSE;
    }

    bool setNativeParent (HWND parent)
    {
        if (! hasValidNativeWindow())
            return false;
        auto* peer = frame->getPeer();
        auto hwnd = static_cast<HWND> (peer->getNativeHandle());
        SetLastError (ERROR_SUCCESS);
        const auto previous = SetParent (hwnd, parent);
        return previous != nullptr || GetLastError() == ERROR_SUCCESS;
    }
   #endif

    void publishHandle()
    {
        auto* peer = frame != nullptr ? frame->getPeer() : nullptr;
       #if JUCE_MAC
        handle.store (peer != nullptr ? macPublisher.contextId() : 0, std::memory_order_release);
       #else
        handle.store (peer != nullptr
                          ? static_cast<juce::int64> (reinterpret_cast<juce::pointer_sized_int> (peer->getNativeHandle()))
                          : (juce::int64) 0,
                      std::memory_order_release);
       #endif
    }

    void publishSize()
    {
        if (frame == nullptr)
            return;
        const auto content = frame->contentSize();
        width.store (content.x, std::memory_order_release);
        height.store (content.y, std::memory_order_release);
    }

    // The editor's frame: sized BY the editor, never the other way round. A vendor GUI that
    // resizes itself takes the frame with it and the new size is published for Hostage's
    // next poll. Hostage may also size the child window directly, which reaches here as a
    // resize; the editor is left at its own size and clipped rather than squeezed.
    class Frame final : public juce::Component, private juce::ComponentListener
    {
    public:
        Frame (WorkerEditorController& ownerToUse, juce::AudioProcessorEditor* editorToOwn)
            : owner (ownerToUse), editor (editorToOwn)
        {
            setOpaque (true);
            addAndMakeVisible (*editor);
            setSize (juce::jmax (1, editor->getWidth()), juce::jmax (1, editor->getHeight()));
            editor->addComponentListener (this);
        }

        ~Frame() override
        {
            // The editor dies before the frame it sits in, and before the processor that
            // created it — the same ordering the host's own editor windows keep.
            detachEditor();
        }

        bool recreateEditor (juce::AudioProcessor& processor)
        {
            detachEditor();
            editor.reset (processor.createEditorIfNeeded());
            if (editor == nullptr)
                return false;
            addAndMakeVisible (*editor);
            editor->addComponentListener (this);
            setSize (editor->getWidth(), editor->getHeight());
            owner.publishSize();
            return true;
        }

       #if JUCE_MAC
        void userTriedToCloseWindow() override
        {
            setVisible (false);
            owner.handle.store (0, std::memory_order_release);
            owner.state.store (State::idle, std::memory_order_release);
        }
       #endif
        void paint (juce::Graphics& graphics) override { graphics.fillAll (juce::Colours::black); }
        void resized() override { if (editor != nullptr) editor->setTopLeftPosition (0, 0); }

        juce::Point<int> contentSize() const noexcept
        {
            if (editor == nullptr) return { getWidth(), getHeight() };
            return { juce::jmax (1, editor->getWidth()),
                     juce::jmax (1, editor->getHeight()) };
        }

    private:
        void detachEditor()
        {
            if (editor == nullptr) return;
            editor->removeComponentListener (this);
            removeChildComponent (editor.get());
            editor.reset();
        }

        void componentMovedOrResized (juce::Component&, bool, bool wasResized) override
        {
            if (wasResized)
            {
                setSize (juce::jmax (1, editor->getWidth()), juce::jmax (1, editor->getHeight()));
                owner.publishSize();
            }
        }

        WorkerEditorController& owner;
        std::unique_ptr<juce::AudioProcessorEditor> editor;
    };

    juce::AudioProcessor& processor;
   #if JUCE_MAC
public:
    void remoteInput (juce::var event)
    {
        juce::MessageManager::callAsync ([this, event] { macPublisher.input (event); });
    }
    juce::MemoryBlock remoteSnapshot() { return macPublisher.thumbnail(); }
private:
    conspire::host::macEditor::Publisher macPublisher;
   #endif
    std::unique_ptr<Frame> frame;            // message thread only
    juce::int64 frameHostWindow = 0;         // message thread only: which Hostage window it is in
    std::atomic<State> state { State::idle };
    std::atomic<juce::int64> handle { 0 };
    std::atomic<int> width { 0 };
    std::atomic<int> height { 0 };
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

class WorkerControlThread final : public juce::Thread
{
public:
    WorkerControlThread (juce::AudioProcessor& processorToUse,
                         PluginWorkerControlChannel& channelToUse,
                         WorkerEditorController& editorToUse,
                         juce::uint32 generationToUse, juce::uint32 maxFramesToUse,
                         std::atomic<bool>& quitToUse,
                         std::atomic<bool>& processorControlActiveToUse, HostParameterRevisions& revisions)
        : juce::Thread ("Hostage plug-in control worker"), processor (processorToUse),
          channel (channelToUse), editor (editorToUse), generation (generationToUse),
          maxFrames (maxFramesToUse), quit (quitToUse),
          processorControlActive (processorControlActiveToUse), hostRevisions (revisions)
    {
    }

    void waitForDeferredState (const juce::MemoryBlock& beforeState)
    {
        // These vendors acknowledge state before all engine/controller updates commit. Keep the message
        // thread free and wait for changed state to settle before publishing parameters.
        juce::MemoryBlock previous;
        int stable = 0;
        for (int attempt = 0; attempt < 60 && ! threadShouldExit(); ++attempt)
        {
            juce::Thread::sleep (25);
            juce::MemoryBlock current;
            invokeExclusiveProcessor ([&] { processor.getStateInformation (current); });
            if (! current.isEmpty() && current != beforeState && current == previous)
            {
                if (++stable >= 4) break;
            }
            else stable = 0;
            previous = std::move (current);
        }
    }

    void run() override
    {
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
                if (received.message.type == MessageType::getState)
                {
                    int pickUpMs = 400;
                    bool valid = true;
                    if (! received.message.payload.isEmpty())
                    {
                        juce::String jsonError;
                        const auto json = decodeJsonPayload (received.message, jsonError);
                        valid = jsonError.isEmpty() && json.isObject();
                        if (valid)
                            pickUpMs = juce::jlimit (
                                10, 2000, (int) json.getProperty ("pickUpMs", 400));
                    }
                    if (! valid)
                        reply = errorReply (generation, received.message.requestId,
                                            "invalid worker state request");
                    else
                    {
                        invokeExclusiveProcessor ([&] { processor.getStateInformation (reply.payload); },
                                                  pickUpMs);
                        if (reply.payload.getSize() > maxPayloadBytes)
                            reply = errorReply (generation, received.message.requestId,
                                                "plug-in state exceeds the 64 MiB worker limit");
                        else
                            reply.type = MessageType::stateReply;
                    }
                }
                else if (received.message.type == MessageType::setParameter)
                {
                    juce::String jsonError;
                    const auto json = decodeJsonPayload (received.message, jsonError);
                    const auto editsValue = json.getProperty ("edits", {});
                    const auto* edits = editsValue.getArray();
                    const auto parameters = processor.getParameters();
                    std::vector<ParameterEvent> commands;
                    bool valid = jsonError.isEmpty() && edits != nullptr;
                    if (valid)
                        for (const auto& edit : *edits)
                        {
                            const auto* fields = edit.getArray();
                            if (fields == nullptr || fields->size() != 3 || ! (*fields)[0].isInt()
                                || ! ((*fields)[1].isInt() || (*fields)[1].isInt64())
                                || ! ((*fields)[2].isInt() || (*fields)[2].isDouble()))
                            {
                                valid = false;
                                break;
                            }
                            const auto index = static_cast<int> ((*fields)[0]);
                            const auto revision = static_cast<juce::int64> ((*fields)[1]);
                            const auto value = static_cast<float> ((*fields)[2]);
                            if (! juce::isPositiveAndBelow (index, parameters.size())
                                || revision < 0 || revision > 0xffffffffLL || ! std::isfinite (value))
                            {
                                valid = false;
                                break;
                            }
                            commands.push_back ({ static_cast<juce::uint32> (index), 0,
                                juce::jlimit (0.0f, 1.0f, value), parameterValue,
                                static_cast<juce::uint32> (revision) });
                        }
                    if (! valid)
                        reply = errorReply (generation, received.message.requestId, "invalid host parameter edits");
                    else
                        invokeProcessor ([&]
                        {
                            for (const auto& edit : commands)
                            {
                                auto* parameter = parameters[static_cast<int> (edit.parameterIndex)];
                                if (hostRevisions.accept (edit.parameterIndex, edit.revision)
                                    && std::abs (parameter->getValue() - edit.normalizedValue) > 1.0e-6f)
                                    parameter->setValue (edit.normalizedValue);
                            }
                        });
                }
                else if (received.message.type == MessageType::parameterText)
                {
                    juce::String jsonError;
                    const auto json = decodeJsonPayload (received.message, jsonError);
                    const auto index = (int) json.getProperty ("index", -1);
                    const auto value = juce::jlimit (0.0f, 1.0f,
                        (float) json.getProperty ("value", 0.0));
                    const auto maximumLength = juce::jlimit (
                        1, 4096, (int) json.getProperty ("maximumLength", 128));
                    const auto parameters = processor.getParameters();
                    if (jsonError.isNotEmpty() || ! juce::isPositiveAndBelow (index, parameters.size()))
                        reply = errorReply (generation, received.message.requestId,
                                            "invalid worker parameter-text request");
                    else
                    {
                        juce::String formatted;
                        // Hostage says how long a label is worth waiting for: almost nothing.
                        invokeProcessor ([&]
                        {
                            formatted = parameters[index]->getText (value, maximumLength);
                        }, juce::jlimit (10, 2000, (int) json.getProperty ("pickUpMs", 400)));
                        auto* object = new juce::DynamicObject();
                        object->setProperty ("text", formatted);
                        reply = makeJsonMessage (MessageType::parameterText, generation,
                                                 received.message.requestId, juce::var (object));
                    }
                }
                else if (received.message.type == MessageType::parameterValueFromText)
                {
                    juce::String jsonError;
                    const auto json = decodeJsonPayload (received.message, jsonError);
                    const auto index = (int) json.getProperty ("index", -1);
                    const auto text = json.getProperty ("text", {}).toString().substring (0, 4096);
                    const auto parameters = processor.getParameters();
                    if (jsonError.isNotEmpty() || ! juce::isPositiveAndBelow (index, parameters.size()))
                        reply = errorReply (generation, received.message.requestId,
                                            "invalid worker parameter parse request");
                    else
                    {
                        float parsed = 0.0f;
                        invokeProcessor ([&]
                        {
                            parsed = parameters[index]->getValueForText (text);
                        }, juce::jlimit (10, 2000, (int) json.getProperty ("pickUpMs", 400)));
                        auto* object = new juce::DynamicObject();
                        object->setProperty ("value", juce::jlimit (0.0f, 1.0f, parsed));
                        reply = makeJsonMessage (MessageType::parameterValueFromText, generation,
                                                 received.message.requestId, juce::var (object));
                    }
                }
                else if (received.message.type == MessageType::setState)
                {
                    // The state is the plug-in's own and nothing else. Vanguard's used to travel with
                    // a copy of every parameter beside it, written back after the restore because
                    // "its bank blob did not bring the sound back". It does: what silenced a restored
                    // Vanguard was Hostage itself, writing its MIDI-controller parameters
                    // during save, and that copy was one more place it did so. A
                    // state saved with the copy still loads; the copy is ignored.
                    juce::MemoryBlock beforeState;
                    bool deferredState = false;
                    invokeExclusiveProcessor ([&]
                    {
                        deferredState = processor.getName() == "Massive X" || processor.getName() == "Vanguard";
                        if (deferredState) processor.getStateInformation (beforeState);
                        processor.setStateInformation (
                            received.message.payload.getData(),
                            static_cast<int> (received.message.payload.getSize()));
                    });
                    if (deferredState) waitForDeferredState (beforeState);
                    invokeExclusiveProcessor ([&]
                    {
                        reply = makeJsonMessage (MessageType::setState, generation,
                            received.message.requestId, processorSnapshot (processor));
                    });
                }
                else if (received.message.type == MessageType::reset)
                {
                    invokeProcessor ([&]
                    {
                        processor.reset();
                        reply = makeJsonMessage (MessageType::reset, generation,
                            received.message.requestId, processorSnapshot (processor));
                    });
                }
                else if (received.message.type == MessageType::prepare)
                {
                    juce::String jsonError;
                    const auto json = decodeJsonPayload (received.message, jsonError);
                    const auto sampleRate = (double) json.getProperty ("sampleRate", 0.0);
                    const auto blockSize = (int) json.getProperty ("blockSize", 0);
                    if (jsonError.isNotEmpty() || ! std::isfinite (sampleRate)
                        || sampleRate <= 0.0 || blockSize <= 0
                        || blockSize > static_cast<int> (maxFrames))
                        reply = errorReply (generation, received.message.requestId,
                                            "invalid worker prepare request");
                    else
                    {
                        invokeExclusiveProcessor ([&]
                        {
                            processor.releaseResources();
                            processor.setRateAndBufferSizeDetails (sampleRate, blockSize);
                            processor.prepareToPlay (sampleRate, blockSize);
                        });
                    }
                }
                else if (received.message.type == MessageType::release)
                {
                    invokeExclusiveProcessor ([&] { processor.releaseResources(); });
                }
                else if (received.message.type == MessageType::setNonRealtime)
                {
                    const auto nonRealtime = ! received.message.payload.isEmpty()
                        && *static_cast<const juce::uint8*> (received.message.payload.getData()) != 0;
                    // A mode hint: not worth holding the control thread for a busy plug-in.
                    invokeProcessor ([&] { processor.setNonRealtime (nonRealtime); }, 40);
                }
                else if(received.message.type==MessageType::getDrumNames)
                {
                    juce::Array<juce::var> names;
                    invokeProcessor([&]{
                        for(int pitch=0;pitch<128;++pitch)
                            names.add(processor.getNameForMidiNoteNumber(pitch,10).value_or(juce::String()));
                    },500);
                    reply=makeJsonMessage(MessageType::getDrumNames,generation,received.message.requestId,names);
                }
                else if (received.message.type == MessageType::getPrograms)
                {
                    invokeExclusiveProcessor ([&]
                    {
                        juce::Array<juce::var> names;
                        const auto count = juce::jmax (1, processor.getNumPrograms());
                        for (int index = 0; index < count; ++index)
                            names.add (processor.getProgramName (index).substring (0, 256));
                        auto* object = new juce::DynamicObject();
                        object->setProperty ("programNames", names);
                        object->setProperty ("currentProgram", processor.getCurrentProgram());
                        reply = makeJsonMessage (MessageType::getPrograms, generation,
                            received.message.requestId, juce::var (object));
                    });
                }
                else if (received.message.type == MessageType::setProgram)
                {
                    juce::String jsonError;
                    const auto json = decodeJsonPayload (received.message, jsonError);
                    const auto index = (int) json.getProperty ("index", -1);
                    int programCount = 0;
                    invokeExclusiveProcessor ([&] { programCount = processor.getNumPrograms(); });
                    if (jsonError.isNotEmpty()
                        || ! juce::isPositiveAndBelow (index, programCount))
                        reply = errorReply (generation, received.message.requestId,
                                            "invalid worker program index");
                    else
                        invokeExclusiveProcessor ([&]
                        {
                            processor.setCurrentProgram (index);
                            reply = makeJsonMessage (MessageType::setProgram, generation,
                                received.message.requestId, processorSnapshot (processor));
                        });
                }
                else if (received.message.type == MessageType::changeProgramName)
                {
                    juce::String jsonError;
                    const auto json = decodeJsonPayload (received.message, jsonError);
                    const auto index = (int) json.getProperty ("index", -1);
                    const auto name = json.getProperty ("name", {}).toString().substring (0, 256);
                    int programCount = 0;
                    invokeExclusiveProcessor ([&] { programCount = processor.getNumPrograms(); });
                    if (jsonError.isNotEmpty()
                        || ! juce::isPositiveAndBelow (index, programCount))
                        reply = errorReply (generation, received.message.requestId,
                                            "invalid worker program rename");
                    else
                        invokeExclusiveProcessor ([&] { processor.changeProgramName (index, name); });
                }
                else if (received.message.type == MessageType::applyVstPreset)
                {
                    juce::String jsonError;
                    const auto json = decodeJsonPayload (received.message, jsonError);
                    const juce::File preset (json.getProperty ("path", {}).toString());
                    auto* instance = dynamic_cast<juce::AudioPluginInstance*> (&processor);
                    if (jsonError.isNotEmpty() || instance == nullptr
                        || ! preset.existsAsFile())
                        reply = errorReply (generation, received.message.requestId,
                                            "worker could not apply the vendor preset");
                    else
                    {
                        bool applied = false;
                        juce::MemoryBlock beforeState;
                        // Raw saved state is applied the way NKS and FXP are, and the plug-ins that
                        // take it (Transfigure, Vanguard) settle it after acknowledging.
                        const bool deferredState = ! preset.hasFileExtension ("vstpreset;spf2;h2p");
                        invokeExclusiveProcessor ([&]
                        {
                            if (deferredState) processor.getStateInformation (beforeState);
                            applied = conspire::host::applyVendorPresetInWorker (*instance, preset);
                        });
                        if (applied && deferredState) waitForDeferredState (beforeState);
                        if (applied)
                            invokeExclusiveProcessor ([&]
                            {
                                reply = makeJsonMessage (MessageType::applyVstPreset, generation,
                                    received.message.requestId, processorSnapshot (processor));
                            });
                        if (applied && preset.hasFileExtension ("spf2"))
                            editor.refreshSpireView();
                        if (! applied)
                            reply = errorReply (generation, received.message.requestId,
                                                "worker could not apply the vendor preset");
                    }
                }
                else if (received.message.type == MessageType::editorOpen)
                {
                    juce::String jsonError;
                    const auto json = decodeJsonPayload (received.message, jsonError);
                    const auto hostWindow = jsonError.isEmpty() && json.isObject()
                        ? (juce::int64) json.getProperty ("hostWindow", 0) : (juce::int64) 0;
                    // The bare acknowledgement means "started"; editorResize reports the outcome.
                    if (! editor.open (hostWindow))
                        reply = errorReply (generation, received.message.requestId,
                                            "no host window to show the editor in");
                }
                else if (received.message.type == MessageType::editorPrewarm)
                {
                    // Acknowledge the scheduling, never the construction. Like editorOpen,
                    // the expensive work belongs to the message thread after this reply.
                    editor.prewarm();
                }
                else if (received.message.type == MessageType::editorResize)
                {
                    // Hostage asking, not telling: is the editor there yet, where, how big.
                    // Answered from the control thread without touching the message thread,
                    // which may be busy building the very thing being asked about.
                    WorkerEditorController::State state {};
                    juce::int64 handle = 0;
                    int width = 0, height = 0, openDurationMs = 0, prewarmDurationMs = 0;
                    bool reused = false, prewarmed = false;
                    editor.status (state, handle, width, height, openDurationMs, reused,
                                   prewarmDurationMs, prewarmed);
                    auto* object = new juce::DynamicObject();
                    object->setProperty ("state", state == WorkerEditorController::State::ready   ? "ready"
                                                : state == WorkerEditorController::State::opening ? "opening"
                                                : state == WorkerEditorController::State::failed  ? "failed"
                                                                                                   : "idle");
                    object->setProperty ("hwnd", handle);
                    object->setProperty ("width", width);
                    object->setProperty ("height", height);
                    object->setProperty ("openDurationMs", openDurationMs);
                    object->setProperty ("reused", reused);
                    object->setProperty ("prewarmDurationMs", prewarmDurationMs);
                    object->setProperty ("prewarmed", prewarmed);
                    object->setProperty ("stallMs", longestDispatchMs.exchange (0, std::memory_order_acq_rel));
                    reply = makeJsonMessage (MessageType::editorResize, generation,
                                             received.message.requestId, juce::var (object));
                }
               #if JUCE_MAC
                else if (received.message.type == MessageType::editorSnapshot)
                {
                    invokeMessageThread ([&] { reply.payload = editor.remoteSnapshot(); }, 100, false);
                }
                else if (received.message.type == MessageType::editorInput)
                {
                    juce::String inputError;
                    const auto input = decodeJsonPayload (received.message, inputError);
                    if (inputError.isEmpty() && input.isObject()) editor.remoteInput (input);
                }
               #endif
                else if (received.message.type == MessageType::editorClose)
                {
                    // The acknowledgement means the native child is no longer owned by the
                    // Hostage window. This must complete before that parent is destroyed.
                   #if JUCE_MAC
                    // The host owns only a remote layer, not the worker NSView. Reply
                    // before AppKit tears down that view; teardown can synchronously
                    // contact the host application. Subsequent opens queue behind it.
                    editor.closeRemote();
                   #else
                    invokeMessageThread ([&] { editor.closeNow(); }, 400, false);
                   #endif
                }
                else if (received.message.type == MessageType::ping)
                {
                    reply.type = MessageType::pong;
                }
                else if (received.message.type == MessageType::shutdown)
                {
                    quit.store (true, std::memory_order_release);
                }
                else
                {
                    reply = errorReply (generation, received.message.requestId,
                                        "unsupported plug-in worker control command");
                }
            }
            catch (const WorkerBusy& busy)
            {
                // Not a failure and not a reason to stop: the worker is fine, its message
                // thread is busy, and Hostage retries a "busy:" reply.
                reply = errorReply (generation, received.message.requestId,
                                    juce::String::fromUTF8 (busy.what()));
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
            juce::CriticalSection lock;
            bool started = false;
            bool abandoned = false;
            juce::WaitableEvent done;
            std::exception_ptr thrown;
        };
        auto job = std::make_shared<Job>();
        juce::MessageManager::callAsync ([this, job, &function, lockProcessor]
        {
            {
                const juce::ScopedLock lock (job->lock);
                if (job->abandoned)
                    return;
                job->started = true;
            }
            try
            {
                if (lockProcessor)
                {
                    const juce::ScopedLock lock (processor.getCallbackLock());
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
                const juce::ScopedLock lock (job->lock);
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
            {
                const juce::ScopedLock lock (processor.getCallbackLock());
                processorControlActive.store (true, std::memory_order_release);
            }
            const juce::ScopeGuard resumeAudio { [this]
            {
                const juce::ScopedLock lock (processor.getCallbackLock());
                processorControlActive.store (false, std::memory_order_release);
            } };
            function();
        }, pickUpMs, false);
    }

    void send (const Message& message)
    {
        juce::String ignored;
        // Opaque state replies can be many megabytes. Keep this bounded, but do not impose a
        // shorter deadline than the proxy waiting for the same state round-trip.
        if (! channel.send (message, 3000, ignored))
            quit.store (true, std::memory_order_release);
    }

    juce::AudioProcessor& processor;
    PluginWorkerControlChannel& channel;
    WorkerEditorController& editor;
    const juce::uint32 generation;
    const juce::uint32 maxFrames;
    std::atomic<bool>& quit;
    std::atomic<bool>& processorControlActive;
    HostParameterRevisions& hostRevisions;
};

#if JUCE_WINDOWS
class ParentProcessHandle
{
public:
    explicit ParentProcessHandle (juce::uint32 processId)
        : handle (OpenProcess (SYNCHRONIZE, FALSE, static_cast<DWORD> (processId))) {}
    ~ParentProcessHandle() { if (handle != nullptr) CloseHandle (handle); }
    bool isValid() const noexcept { return handle != nullptr; }
    bool isAlive() const noexcept { return handle != nullptr
        && WaitForSingleObject (handle, 0) == WAIT_TIMEOUT; }
private:
    HANDLE handle = nullptr;
};

#elif JUCE_MAC
class ParentProcessHandle
{
public:
    explicit ParentProcessHandle (juce::uint32 processId) : pid (processId)
    {
        if (pid != static_cast<juce::uint32> (::getppid())) return;
        fd = ::kqueue();
        if (fd < 0) return;
        ::fcntl (fd, F_SETFD, FD_CLOEXEC);
        struct kevent event {};
        EV_SET (&event, pid, EVFILT_PROC, EV_ADD | EV_ENABLE, NOTE_EXIT, 0, nullptr);
        if (::kevent (fd, &event, 1, nullptr, 0, nullptr) < 0
            || pid != static_cast<juce::uint32> (::getppid()))
        {
            ::close (fd);
            fd = -1;
        }
    }
    ~ParentProcessHandle() { if (fd >= 0) ::close (fd); }
    bool isValid() const noexcept { return fd >= 0; }
    bool isAlive() const noexcept
    {
        if (fd < 0 || pid != static_cast<juce::uint32> (::getppid())) return false;
        struct kevent event {};
        const timespec immediately {};
        int result;
        do { result = ::kevent (fd, nullptr, 0, &event, 1, &immediately); }
        while (result < 0 && errno == EINTR);
        return result == 0;
    }
private:
    juce::uint32 pid;
    int fd = -1;
};
#elif JUCE_LINUX
class ParentProcessHandle
{
public:
    explicit ParentProcessHandle (juce::uint32 processId)
        : fd (processId == static_cast<juce::uint32> (::getppid())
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

#if JUCE_WINDOWS || JUCE_LINUX || JUCE_MAC
class ParentProcessWatchdog final : public juce::Thread
{
public:
    explicit ParentProcessWatchdog (juce::uint32 processId, const SharedMemoryNames& names)
        : juce::Thread ("Hostage parent-process watchdog"), parent (processId), resourceNames (names) {}

    ~ParentProcessWatchdog() override
    {
        signalThreadShouldExit();
        notify();
        stopThread (1000);
    }

    bool isValid() const noexcept { return parent.isValid(); }

    void run() override
    {
        while (! threadShouldExit())
        {
            if (! parent.isAlive())
            {
               #if JUCE_MAC
                // The host can no longer remove its private endpoints. Names were
                // validated by openWorker before this watchdog was started.
                ::unlink (resourceNames.inputReady.toRawUTF8());
                ::unlink (resourceNames.outputReady.toRawUTF8());
                ::unlink ((resourceNames.controlPipe + "_in").toRawUTF8());
                ::unlink ((resourceNames.controlPipe + "_out").toRawUTF8());
                ::rmdir (juce::File (resourceNames.inputReady).getParentDirectory().getFullPathName().toRawUTF8());
               #endif
                // This thread is deliberately independent of JUCE's message loop and the audio
                // worker. If vendor construction, state code, or an editor has wedged either of
                // those, a dead Hostage parent must still reap this orphan and its OS handles.
               #if JUCE_WINDOWS
                if (TerminateProcess (GetCurrentProcess(), 73) == FALSE)
               #endif
                    std::_Exit (73);
                return;
            }
            wait (250);
        }
    }

private:
    ParentProcessHandle parent;
    const SharedMemoryNames resourceNames;
};
#else
class ParentProcessHandle
{
public:
    explicit ParentProcessHandle (juce::uint32) {}
    bool isValid() const noexcept { return false; }
    bool isAlive() const noexcept { return false; }
};

class ParentProcessWatchdog final : public juce::Thread
{
public:
    explicit ParentProcessWatchdog (juce::uint32, const SharedMemoryNames&)
        : juce::Thread ("Hostage parent-process watchdog") {}
    bool isValid() const noexcept { return false; }
    void run() override {}
};
#endif
} // namespace

int main (int argc, char* argv[])
{
    if (argc != 15 || juce::String (argv[1]) != "--run")
        return 64;

    // JUCE makes a process per-monitor-DPI aware only when it believes it is a standalone
    // application, and the test for that is "has a JUCEApplication instance function", not
    // any compile-time define. This process has a plain main(), so without this line it stays
    // DPI-unaware, every JUCE scale factor in it is 1.0, and its editor window — a child of a
    // Hostage window at 125% — draws the plug-in at 100% in the top-left of a frame that
    // Hostage sized for 125%: the black margin. The function is never called; its being
    // non-null is the whole effect, and it must be set before ScopedJuceInitialiser_GUI, which
    // is when JUCE decides.
    juce::JUCEApplicationBase::createInstance = [] () -> juce::JUCEApplicationBase* { return nullptr; };

    juce::ScopedJuceInitialiser_GUI juceInitialiser;
   #if JUCE_MAC
    // Workers may activate vendor menus and editors but are not separate Dock apps.
    [[NSApplication sharedApplication] setActivationPolicy:NSApplicationActivationPolicyAccessory];
    // Audio and remote editor work continue while the worker has no visible
    // windows. App Nap must not throttle its message/audio threads.
    juce::ScopedLowPowerModeDisabler preventAppNap;
   #endif
    const auto generation = static_cast<juce::uint32> (juce::String (argv[2]).getLargeIntValue());
    SharedMemoryNames names { juce::String::fromUTF8 (argv[3]),
                              juce::String::fromUTF8 (argv[4]),
                              juce::String::fromUTF8 (argv[5]),
                              juce::String::fromUTF8 (argv[6]) };
    const juce::File descriptionFile (juce::String::fromUTF8 (argv[7]));
    const juce::String statePath = juce::String::fromUTF8 (argv[8]);
    const auto sampleRate = juce::String (argv[9]).getDoubleValue();
    const auto blockSize = juce::String (argv[10]).getIntValue();
    const auto workerJobName = juce::String::fromUTF8 (argv[11]);
    const juce::File crashDumpDirectory (juce::String::fromUTF8 (argv[12]));
    const auto workerBuildSha256 = juce::String::fromUTF8 (argv[13]).toLowerCase();
    const auto parentProcessId = static_cast<juce::uint32> (
        juce::String (argv[14]).getLargeIntValue());
    ParentProcessHandle parent (parentProcessId);
    ParentProcessWatchdog parentWatchdog (parentProcessId, names);

    SharedDataPlaneMapping mapping;
    PluginWorkerControlChannel control;
    juce::String error;
    if (generation == 0 || ! std::isfinite (sampleRate) || sampleRate <= 0.0
        || blockSize <= 0 || ! parent.isValid() || ! parentWatchdog.isValid()
        || ! mapping.openWorker (names, error) || ! control.openWorker (names.controlPipe, error)
        || mapping.dataPlane().getHeader()->workerGeneration != generation)
        return 65;
   #if JUCE_WINDOWS
    if (! PluginWorkerJob::joinCurrentProcess (workerJobName, error))
    {
        control.send (errorReply (generation, 0, error), 1000, error);
        return 65;
    }
   #endif
    if (! parentWatchdog.startThread (juce::Thread::Priority::normal))
        return 65;

    juce::PluginDescription description;
    const auto xml = juce::XmlDocument::parse (descriptionFile.loadFileAsString());
    if (xml == nullptr || ! description.loadFromXml (*xml))
    {
        control.send (errorReply (generation, 0, "unreadable plug-in description"), 1000, error);
        return 66;
    }

    PluginWorkerCrashReporter crashReporter;
    juce::String crashDumpError;
    const auto crashDumpsAvailable = crashReporter.install (
        crashDumpDirectory, generation, description.name, workerBuildSha256, crashDumpError);

    juce::AudioPluginFormatManager manager;
    std::unique_ptr<juce::AudioPluginInstance> processor;
    try
    {
        processor = conspire::host::createWorkerInstance (manager, description, *xml, sampleRate, blockSize, error);
        // A vendor constructor is allowed to install its own top-level filter. Put the worker's
        // boundary back before any state, prepare or processing callback can enter vendor code.
        crashReporter.reinstall();
    }
    catch (const std::exception& exception)
    {
        error = juce::String ("plug-in constructor failed: ")
              + juce::String::fromUTF8 (exception.what());
    }
    catch (...)
    {
        error = "plug-in constructor failed";
    }

    if (processor == nullptr)
    {
        const auto message = error.isNotEmpty() ? error : juce::String ("plug-in could not be created");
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
        if (processor->getTotalNumInputChannels() > static_cast<int> (config.maxInputChannels)
            || processor->getTotalNumOutputChannels() > static_cast<int> (config.maxOutputChannels))
            throw std::runtime_error ("plug-in bus layout exceeds shared memory");

        if (statePath != "-")
        {
            juce::MemoryBlock state;
            if (! juce::File (statePath).loadFileAsData (state))
                throw std::runtime_error ("could not read initial plug-in state");
            processor->setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        }

        if (processor->supportsDoublePrecisionProcessing())
            processor->setProcessingPrecision (juce::AudioProcessor::doublePrecision);
        processor->setRateAndBufferSizeDetails (sampleRate, blockSize);
        processor->prepareToPlay (sampleRate, blockSize);
        crashReporter.reinstall();

        if (! control.send (makeJsonMessage (MessageType::createReply, generation, 0,
                                             createMetadata (*processor, crashDumpsAvailable,
                                                             crashDumpError,
                                                             workerBuildSha256)), 5000, error))
            return 70;
    }
    catch (const std::exception& exception)
    {
        control.send (errorReply (generation, 0,
                                  juce::String ("plug-in failed during worker startup: ")
                                      + juce::String::fromUTF8 (exception.what())),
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
    WorkerEditorController editor (*processor);
    HostParameterRevisions hostRevisions (processor->getParameters().size());
    WorkerAudioThread audio (*processor, mapping, processorControlActive, hostRevisions);
    WorkerControlThread commands (*processor, control, editor, generation,
                                  config.maxFrames, quit, processorControlActive, hostRevisions);
    const auto audioStarted = audio.startThread (juce::Thread::Priority::highest);
    const auto commandsStarted = audioStarted
        && commands.startThread (juce::Thread::Priority::normal);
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

    while (! quit.load (std::memory_order_acquire) && ! audio.processorFailed()
           && parent.isAlive())
    {
        // One turn is meant to be about 20 ms. A turn that takes much longer is one message
        // handler — a plug-in window painting, most likely — holding the thread, and its
        // length is what Hostage's log needs to know.
        const auto started = juce::Time::getMillisecondCounterHiRes();
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        const auto took = static_cast<int> (juce::Time::getMillisecondCounterHiRes() - started);
        if (took > longestDispatchMs.load (std::memory_order_relaxed))
            longestDispatchMs.store (took, std::memory_order_relaxed);
    }

    quit.store (true, std::memory_order_release);
    commands.signalThreadShouldExit();
    audio.signalThreadShouldExit();
    mapping.signalInputReady();

    // A control request may already be waiting in callSync when audio failure or parent death
    // starts shutdown. Keep the message queue alive briefly so that request can unwind while all
    // of its referenced objects still exist; stopping dispatch first would strand the control
    // thread inside a synchronous message-thread call.
    const auto controlDeadline = juce::Time::getMillisecondCounterHiRes() + 1500.0;
    while (commands.isThreadRunning()
           && juce::Time::getMillisecondCounterHiRes() < controlDeadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (10);

    commands.stopThread (100);
    audio.stopThread (1500);
    editor.destroyNow();    // message thread, and the loop is over: release the parked editor
    {
        const juce::ScopedLock lock (processor->getCallbackLock());
        processor->releaseResources();
    }
    return audio.processorFailed() ? 72 : 0;
}
