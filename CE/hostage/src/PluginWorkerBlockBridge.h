#pragma once

#include "PluginWorkerDataPlane.h"
#include <algorithm>
#include <atomic>
#include <cr/Audio.h>
#include <string>
#include <utility>
#include <vector>

// The proxy-side real-time bridge. It is intentionally unaware of processes and Windows
// handles: callbacks inject a zero-time output poll and an input signal. This keeps the audio
// policy independently testable and prevents an accidental blocking wait from being introduced
// into the processor's process().
//
// ported: the block is the rack's (cr::AudioBlock, float; the old framework's buffers came in
// float and double, and the double path had no caller left), and MIDI is cr::MidiEvents. The
// MIDI queued between blocks is kept in a byte pool sized once (it was a list of the old
// framework's MIDI messages), so nothing here allocates on the audio thread either.

namespace conspire::host::plugin_worker
{

class PluginWorkerBlockBridge
{
public:
    enum class FailureReason : int
    {
        none = 0,
        unavailableDataPlane,
        slotStillOwned,
        invalidInputBlock,
        inputSignalFailed,
        processorException,
        invalidWorkerBlock,
        missedDeadline,
        workerExited
    };

    static std::string failureReasonText (FailureReason reason)
    {
        switch (reason)
        {
            case FailureReason::workerExited:         return "worker_exited";
            case FailureReason::none:                 return "none";
            case FailureReason::unavailableDataPlane: return "unavailable_data_plane";
            case FailureReason::slotStillOwned:       return "slot_still_owned";
            case FailureReason::invalidInputBlock:    return "invalid_input_block";
            case FailureReason::inputSignalFailed:    return "input_signal_failed";
            case FailureReason::processorException:   return "processor_exception";
            case FailureReason::invalidWorkerBlock:   return "invalid_worker_block";
            case FailureReason::missedDeadline:       return "missed_deadline";
        }

        return "unknown";
    }

    struct ChannelCounts
    {
        std::uint32_t inputs = 0;
        std::uint32_t outputs = 0;
    };

    struct TransportState
    {
        std::uint32_t flags = 0;
        std::int64_t samplePosition = 0;
        double ppqPosition = 0.0;
        double bpm = 0.0;
        std::uint16_t timeSigNumerator = 4, timeSigDenominator = 4;   // with transportTimeSignatureValid
    };

    struct Result
    {
        std::uint64_t publishedSequence = 0;
        std::uint64_t renderedSequence = 0;
        bool workerOutputUsed = false;
        bool fallbackUsed = false;
        bool inputMidiOverflow = false;
        bool inputParameterOverflow = false;
        std::uint32_t outputParameterEvents = 0;
        bool workerFailed = false;
        FailureReason failureReason = FailureReason::none;
    };

    PluginWorkerBlockBridge (DataPlaneView planeToUse, bool effectToUse) noexcept
        : PluginWorkerBlockBridge (planeToUse, effectToUse, capacityOf (planeToUse))
    {
    }

    PluginWorkerBlockBridge (DataPlaneView planeToUse, bool effectToUse,
                             ChannelCounts activeChannelsToUse) noexcept
        : plane (planeToUse), effect (effectToUse)
    {
        if (plane)
        {
            const auto& config = plane.config();
            activeChannels.inputs = std::min (activeChannelsToUse.inputs,
                                               config.maxInputChannels);
            activeChannels.outputs = std::min (activeChannelsToUse.outputs,
                                                config.maxOutputChannels);
            fifoCapacity = config.maxFrames;
            fifoChannels = config.maxOutputChannels;
            audioFifo.assign (static_cast<size_t> (fifoCapacity) * fifoChannels, 0.0);
            queuedMidi.reserve (config.maxMidiBytes);
            // Every queued byte arrived in one decoded block or another, and at most one block
            // of latency plus one block in flight is queued: twice a block's MIDI is the most.
            queuedMidiBytes.reserve (static_cast<size_t> (config.maxMidiBytes) * 2);
            // A decoded event is at least nine bytes on the wire (eight of header, one of data).
            decodeScratch.reserve (static_cast<int> (config.maxMidiBytes / 9 + 1),
                                   static_cast<int> (config.maxMidiBytes));
            // At most what is queued, all of it the plug-in's.
            ownMidi.reserve (static_cast<int> (config.maxMidiBytes / 9 + 1) * 2,
                             static_cast<int> (config.maxMidiBytes) * 2);
            deferredParameters.reserve (config.maxParameterEvents);
            deferredReleases.reserve (static_cast<int> (config.maxMidiBytes / 11),
                                      static_cast<int> (config.maxMidiBytes));
            setPipelineLatency (fifoCapacity);
        }
    }

    /** Resets the bridge to one prepared-block of latency. Call only while audio processing is
        stopped, immediately after the worker accepts prepareToPlay. */
    void setFailSilent (bool silent) noexcept { failSilent.store (silent); }

    void setPipelineLatency (std::uint32_t frames, double sampleRate = 48000.0) noexcept
    {
        if (fifoCapacity == 0)
            return;

        frames = std::clamp<std::uint32_t> (frames, 1, fifoCapacity);
        std::fill (audioFifo.begin(), audioFifo.end(), 0.0);
        stallLimit = sampleRate > 0.0 && sampleRate <= 1.0e9
                   ? static_cast<std::uint64_t> (2.0 * sampleRate) : 96000;
        stalledFrames = 0;
        lastCompletion = plane.getHeader()->latestOutputSequence.load (std::memory_order_acquire);
        skipped = false;
        deferredReleases.clear();
        deferredParameters.clear();
        // The plug-in's queued MIDI goes with the queue: say so on the first block after it.
        const bool dropsOwnMidi = lossPosition >= 0
            || std::any_of (queuedMidi.begin(), queuedMidi.end(),
                            [] (const QueuedMidiEvent& event) { return event.fromPlugin; });
        lossPosition = dropsOwnMidi ? 0 : -1;
        laterLossPosition = -1;
        queuedMidi.clear();
        queuedMidiBytes.clear();
        fifoReadFrame = 0;
        fifoWriteFrame = frames % fifoCapacity;
        fifoFrames = frames;
        fifoReadPosition = 0;
        fifoWritePosition = frames;
    }

    // Sized once before processing. A late value must not undo a newer host write.
    void prepareParameterHistory (size_t count) { hostWrites.resize (count); }

    // Control threads report confirmed process death. Only the audio thread
    // trips the bridge, so the reason and the failure edge have one writer.
    void notifyWorkerExit() noexcept { exited.store (true, std::memory_order_release); }

    bool hasFailed() const noexcept { return failed.load (std::memory_order_acquire); }

    /** After process(): the part of the block's MIDI the plug-in itself sent. What a late or
        failed worker's block passed through (the input, handed back) is in the block's list and
        never here. */
    const cr::MidiEvents& producedMidi() const noexcept { return ownMidi; }
    /** After process(): true when some of what the plug-in sent never comes out. A worker block
        is dropped, never played late, when it did not come back in time (the `! rendered`
        fallback), or when the bridge skipped a publication because both slots were still the
        worker's (#229's `skipped` path: the block outstanding gets its fallback then, and its
        output is thrown away even if it comes back, as the silence after a skip does); a
        reset of the queue throws away what the plug-in had queued. Whatever the plug-in sent
        in it, a note-off or a pedal up, is gone, so a caller that holds notes for the plug-in
        lets them all go.

        The flag rises in the callback that plays the dropped block's place in the queue. With
        steady host blocks that is the callback that finds it missing; when the host's blocks
        shrink, the queue still holds the end of the block before it, and a note-on there whose
        note-off was in the dropped block goes out first, and is let go with the rest rather
        than left on.

        Nothing the plug-in sent is replayed late, so its releases are never sent twice by the
        bridge: `deferredReleases` are the host's input to the plug-in, carried to its next
        block, and `deliverLate` carries parameter values only. */
    bool producedMidiLost() const noexcept { return ownMidiLost; }

    bool takeFailure() noexcept
    {
        return failurePending.exchange (false, std::memory_order_acq_rel);
    }

    /** Processes exactly one host block without waiting. `pollOutput` MUST be a zero-time poll;
        when it returns true it also supplies the acquire barrier paired with the worker event.
        `signalInput` publishes the slot after a release fence. */
    template <typename PollOutput, typename SignalInput>
    Result process (const cr::AudioBlock& audio, cr::MidiEvents& midi,
                    PollOutput&& pollOutput, SignalInput&& signalInput) noexcept
    {
        return process (audio, midi, std::span<const ParameterEvent>(),
                        TransportState {},
                        std::forward<PollOutput> (pollOutput),
                        std::forward<SignalInput> (signalInput));
    }

    template <typename PollOutput, typename SignalInput, typename Late = void (*) (const Result&)>
    Result process (const cr::AudioBlock& audio, cr::MidiEvents& midi,
                    std::span<const ParameterEvent> parameterEvents,
                    const TransportState& transport,
                    PollOutput&& pollOutput, SignalInput&& signalInput,
                    Late deliverLate = [] (const Result&) {}) noexcept
    {
        Result result;
        ownMidi.clear();
        ownMidiLost = false;
        if (! plane)
        {
            trip (FailureReason::unavailableDataPlane);
            applyImmediateFailure (audio, midi);
            result.fallbackUsed = true;
            result.workerFailed = true;
            result.failureReason = currentFailureReason();
            return result;
        }

        if (exited.load (std::memory_order_acquire))
            trip (FailureReason::workerExited);
        if (failed.load (std::memory_order_acquire))
        {
            applyImmediateFailure (audio, midi);
            result.fallbackUsed = true;
            result.workerFailed = true;
            result.failureReason = currentFailureReason();
            return result;
        }

        // Poll BEFORE waking the worker for this block. Otherwise an exceptionally fast worker
        // could make one auto-reset event acknowledge block N while we are still rendering N-1.
        const bool outputSignal = static_cast<bool> (pollOutput());
        if (outputSignal)
            std::atomic_thread_fence (std::memory_order_acquire);

        // Count only audio callbacks with outstanding work. Once both slots
        // fill, publication stops, but the device keeps asking for frames.
        // A stopped device spends no budget. Any completion starts a new one.
        const auto completed = plane.getHeader()->latestOutputSequence.load (std::memory_order_acquire);
        if (completed != lastCompletion || completed == nextSequence)
        {
            lastCompletion = completed;
            stalledFrames = 0;
        }
        else if ((stalledFrames += static_cast<std::uint32_t> (audio.frames())) >= stallLimit)
        {
            trip (FailureReason::missedDeadline);
            applyImmediateFailure (audio, midi);
            result.fallbackUsed = result.workerFailed = true;
            result.failureReason = currentFailureReason();
            return result;
        }

        const auto sequence = nextSequence + 1;
        for (const auto& event : parameterEvents)
            if (event.parameterIndex < hostWrites.size())
                hostWrites[event.parameterIndex] = { sequence, event.normalizedValue };
        const auto current = plane.slotForSequence (sequence);
        // The view's own copy: the one in the shared header is the worker's to overwrite.
        const auto& config = plane.config();

        // The worker processes one block at a time and reads latestInputSequence.
        // Two wakes can coalesce. Completion of a newer block also retires an
        // older skipped input, which will never receive its own outputSequence.
        if (const auto* reused = current.getHeader())
        {
            const auto oldInput = reused->inputSequence.load (std::memory_order_acquire);
            const auto oldOutput = reused->outputSequence.load (std::memory_order_acquire);
            if (oldInput != oldOutput && completed <= oldInput)
            {
                // Leave both slots intact. Advance the audio timeline, but retry
                // this publication sequence once the worker has made progress.
                if (! skipped)
                {
                    // The block outstanding is dropped here for good (below, a skip throws
                    // its output away even if it comes back), and with it its MIDI.
                    markLoss();
                    queueDelayedFallback (nextSequence, config);
                }
                else queueSilence (skippedFrames);
                // The proxy already marked these writes sent. Keep them and
                // note/pedal releases for frame zero of the next publication.
                for (auto event : parameterEvents)
                {
                    if (deferredParameters.size() >= config.maxParameterEvents)
                    {
                        result.inputParameterOverflow = true;
                        break;
                    }
                    event.sampleOffset = 0;
                    deferredParameters.push_back (event);
                }
                for (auto event : midi)
                    if (perf::isMidiRelease (event.data, event.size)
                        && ! deferredReleases.add (0, event.data, event.size))
                        result.inputMidiOverflow = true;
                skipped = true;
                skippedFrames = static_cast<std::uint32_t> (audio.frames());
                result.fallbackUsed = true;
                popQueuedOutput (audio, midi);
                return result;
            }
            if (oldInput != 0 && oldOutput == oldInput)
                checkWorkerStatus (*reused);
            if (hasFailed())
            {
                applyImmediateFailure (audio, midi);
                result.fallbackUsed = result.workerFailed = true;
                result.failureReason = currentFailureReason();
                return result;
            }
            // This slot is about to be overwritten. Its audio deadline has passed,
            // but the worker only reports a changed parameter once. Consume that
            // bounded list before the next (newer) result, never replay audio/MIDI.
            if (oldOutput == oldInput && oldOutput > lastParameters)
            {
                const auto status = static_cast<BlockStatus> (reused->status.load (std::memory_order_acquire));
                if (status == BlockStatus::processed || status == BlockStatus::processedMidiOverflow)
                {
                    lastParameters = oldOutput;
                    Result late;
                    late.renderedSequence = oldOutput;
                    late.workerOutputUsed = true;
                    late.outputParameterEvents = std::min (reused->outputParameterEvents, config.maxParameterEvents);
                    // Keep gesture flags even when the host already replaced the value.
                    // The index is read once: the worker can change it between a test and a use.
                    for (auto& event : current.outputParameterCapacity().first (late.outputParameterEvents))
                        if (const auto index = event.parameterIndex; index < hostWrites.size())
                            if (const auto& write = hostWrites[index]; write.sequence > oldOutput)
                                event.normalizedValue = write.value;
                    if (late.outputParameterEvents != 0) deliverLate (late);
                }
            }
        }
        nextSequence = result.publishedSequence = sequence;
        if (! current.beginInput (sequence, static_cast<std::uint32_t> (audio.frames()),
                                  activeChannels.inputs, activeChannels.outputs))
        {
            trip (FailureReason::invalidInputBlock);
            applyImmediateFailure (audio, midi);
            result.fallbackUsed = true;
            result.workerFailed = true;
            result.failureReason = currentFailureReason();
            return result;
        }

        copyInputAudio (audio, current);
        auto bytes = current.inputMidiCapacity();
        const auto releases = encodeMidi (deferredReleases, bytes);
        deferredReleases.clear();
        const auto encodedMidi = encodeMidiKeepingReleases (midi, bytes.subspan (releases.bytes));
        current.getHeader()->inputMidiBytes = releases.bytes + encodedMidi.bytes;
        result.inputMidiOverflow = releases.overflow || encodedMidi.overflow;

        auto parameters = current.inputParameterCapacity();
        const auto count = std::min (parameters.size(), parameterEvents.size());
        const auto deferred = std::min (parameters.size() - count, deferredParameters.size());
        std::copy_n (deferredParameters.end() - deferred, deferred, parameters.begin());
        std::copy_n (parameterEvents.begin(), count, parameters.begin() + deferred);
        current.getHeader()->inputParameterEvents = static_cast<std::uint32_t> (deferred + count);
        result.inputParameterOverflow = count != parameterEvents.size() || deferred != deferredParameters.size();
        deferredParameters.clear();
        current.getHeader()->transportFlags = transport.flags;
        current.getHeader()->timeSignature = static_cast<std::uint32_t> (transport.timeSigNumerator)
                                           | (static_cast<std::uint32_t> (transport.timeSigDenominator) << 16);
        current.getHeader()->samplePosition = transport.samplePosition;
        current.getHeader()->ppqPosition = transport.ppqPosition;
        current.getHeader()->bpm = transport.bpm;

        plane.getHeader()->latestInputSequence.store (sequence, std::memory_order_release);
        std::atomic_thread_fence (std::memory_order_release);
        if (! static_cast<bool> (signalInput()))
        {
            trip (FailureReason::inputSignalFailed);
            applyImmediateFailure (audio, midi);
            result.fallbackUsed = true;
            result.workerFailed = true;
            result.failureReason = currentFailureReason();
            return result;
        }

        const auto expected = sequence - 1;
        bool rendered = false;
        if (expected != 0 && outputSignal)
        {
            const auto previous = plane.slotForSequence (expected);
            const auto* header = previous.getHeader();
            if (header != nullptr
                && header->inputSequence.load (std::memory_order_acquire) == expected
                && header->outputSequence.load (std::memory_order_acquire) == expected)
            {
                const auto status = static_cast<BlockStatus> (
                    header->status.load (std::memory_order_acquire));
                if (status == BlockStatus::processed
                    || status == BlockStatus::processedMidiOverflow
                    || status == BlockStatus::processedPassThrough)
                {
                    rendered = ! skipped
                            && queueWorkerOutput (previous, config,
                                                  status != BlockStatus::processedPassThrough);
                    if (rendered)
                    {
                        lastParameters = result.renderedSequence = expected;
                        result.workerOutputUsed = true;
                        result.outputParameterEvents = std::min (
                            header->outputParameterEvents, config.maxParameterEvents);
                    }
                }
                else checkWorkerStatus (*header);
            }
        }

        if (skipped)
        {
            // The last submitted block already got its fallback. Never replay
            // late audio, MIDI or parameter changes in a later callback. Its MIDI
            // was reported lost when that fallback was queued.
            queueSilence (skippedFrames);
            result.fallbackUsed = true;
            skipped = false;
        }
        else if (! rendered)
        {
            if (expected != 0)
                markLoss();
            queueDelayedFallback (expected, config);
            lastParameters = result.renderedSequence = expected;
            result.fallbackUsed = true;
        }

        popQueuedOutput (audio, midi);

        result.workerFailed = failed.load (std::memory_order_acquire);
        result.failureReason = currentFailureReason();
        return result;
    }

private:
    static void copyInputAudio (const cr::AudioBlock& audio,
                                const BlockView& block) noexcept
    {
        const auto frames = static_cast<size_t> (audio.frames());
        const auto activeInputs = block.getHeader() != nullptr
                                ? block.getHeader()->numInputChannels : 0;
        for (std::uint32_t channel = 0; channel < activeInputs; ++channel)
        {
            auto* destination = block.inputChannel (channel);
            // The count was written a moment ago, but into memory the worker shares: one that
            // has since become more channels than the block holds ends the copy.
            if (destination == nullptr)
                break;
            if (channel < static_cast<std::uint32_t> (audio.channels()))
                for (size_t frame = 0; frame < frames; ++frame)
                    destination[frame] = static_cast<double> (audio.channel (
                        static_cast<int> (channel))[frame]);
            else
                std::fill_n (destination, frames, 0.0);
        }
    }

    bool queueWorkerOutput (const BlockView& block, const DataPlaneConfig& config,
                            bool fromPlugin) noexcept
    {
        const auto* header = block.getHeader();
        if (header == nullptr)
            return false;
        // Each count is read once, and the copy is what is checked and used: the worker can
        // write the header again at any moment, between a test and the read after it too.
        const auto frames = header->numFrames;
        const auto channels = header->numOutputChannels;
        const auto midiBytes = static_cast<size_t> (header->outputMidiBytes);
        if (frames > config.maxFrames || channels > config.maxOutputChannels
            || midiBytes > config.maxMidiBytes)
            return false;

        auto& decoded = decodeScratch;
        if (! decodeMidi ({ block.outputMidiCapacity().data(), midiBytes }, decoded, frames))
            return false;

        return queueFrames (frames, channels,
                            [&] (std::uint32_t channel, std::uint32_t frame)
                            {
                                return block.outputChannel (channel)[frame];
                            }, decoded, fromPlugin);
    }

    void queueDelayedFallback (std::uint64_t expected,
                               const DataPlaneConfig& config) noexcept
    {
        if (expected == 0)
            return;

        const auto previous = plane.slotForSequence (expected);
        const auto* header = previous.getHeader();
        if (header == nullptr
            || header->inputSequence.load (std::memory_order_acquire) != expected)
            return;
        // Read once and held to the block's sizes, as in queueWorkerOutput: this is the host's
        // own input, but it has lain in memory the worker can write since it was put there.
        const auto frames = header->numFrames;
        if (frames > config.maxFrames)
            return;

        if (! effect || failSilent.load (std::memory_order_relaxed))
        {
            queueSilence (frames);
            return;
        }

        const auto channels = std::min (header->numInputChannels, config.maxInputChannels);
        const auto midiBytes = std::min (header->inputMidiBytes, config.maxMidiBytes);
        auto& decoded = decodeScratch;
        if (! decodeMidi ({ previous.inputMidiCapacity().data(), midiBytes }, decoded, frames))
            decoded.clear();

        if (! queueFrames (frames, channels,
                           [&] (std::uint32_t channel, std::uint32_t frame)
                           {
                               return previous.inputChannel (channel)[frame];
                           }, decoded, false))
            queueSilence (frames);
    }

    template <typename ReadSample>
    bool queueFrames (std::uint32_t frames, std::uint32_t channels,
                      ReadSample&& readSample, const cr::MidiEvents& midi,
                      bool fromPlugin) noexcept
    {
        if (frames > fifoCapacity || fifoFrames + frames > fifoCapacity)
            return false;

        for (std::uint32_t frame = 0; frame < frames; ++frame)
        {
            for (std::uint32_t channel = 0; channel < fifoChannels; ++channel)
                audioFifo[static_cast<size_t> (channel) * fifoCapacity + fifoWriteFrame]
                    = channel < channels ? readSample (channel, frame) : 0.0;
            fifoWriteFrame = (fifoWriteFrame + 1) % fifoCapacity;
        }

        for (const auto metadata : midi)
        {
            if (queuedMidi.size() == queuedMidi.capacity()
                || queuedMidiBytes.size() + static_cast<size_t> (metadata.size) > queuedMidiBytes.capacity())
                break;  // never grow on the audio thread; a full queue drops the rest of this block's MIDI
            queuedMidi.push_back ({ fifoWritePosition + metadata.time,
                                    static_cast<std::uint32_t> (queuedMidiBytes.size()),
                                    static_cast<std::uint32_t> (metadata.size), fromPlugin });
            queuedMidiBytes.insert (queuedMidiBytes.end(), metadata.data, metadata.data + metadata.size);
        }
        fifoWritePosition += frames;
        fifoFrames += frames;
        return true;
    }

    void queueSilence (std::uint32_t frames) noexcept
    {
        static const cr::MidiEvents noMidi;
        queueFrames (frames, 0, [] (std::uint32_t, std::uint32_t) { return 0.0; }, noMidi, false);
    }

    /** A dropped block's place in the queue: where its fallback starts. The first one waiting
        is kept, and the latest after it, which letting go also covers any between. */
    void markLoss() noexcept
    {
        (lossPosition < 0 ? lossPosition : laterLossPosition) = fifoWritePosition;
    }

    void popQueuedOutput (const cr::AudioBlock& audio, cr::MidiEvents& midi) noexcept
    {
        const auto frames = static_cast<std::uint32_t> (audio.frames());
        midi.clear();
        // Every event queued before the dropped block has gone out in an earlier callback.
        if (lossPosition >= 0 && fifoReadPosition >= lossPosition)
        {
            ownMidiLost = true;
            lossPosition = laterLossPosition >= 0 && fifoReadPosition < laterLossPosition
                         ? laterLossPosition : -1;
            laterLossPosition = -1;
        }
        for (std::uint32_t frame = 0; frame < frames; ++frame)
        {
            const bool available = fifoFrames > 0;
            for (int channel = 0; channel < audio.channels(); ++channel)
            {
                const auto value = available && channel < static_cast<int> (fifoChannels)
                    ? audioFifo[static_cast<size_t> (channel) * fifoCapacity + fifoReadFrame]
                    : 0.0;
                audio.channel (channel)[frame] = static_cast<float> (value);
            }
            if (available)
            {
                fifoReadFrame = (fifoReadFrame + 1) % fifoCapacity;
                --fifoFrames;
            }
        }

        const auto endPosition = fifoReadPosition + frames;
        size_t consumedMidi = 0;
        while (consumedMidi < queuedMidi.size()
               && queuedMidi[consumedMidi].position < endPosition)
        {
            const auto& event = queuedMidi[consumedMidi++];
            if (event.position >= fifoReadPosition)
            {
                const auto time = static_cast<int> (event.position - fifoReadPosition);
                midi.add (time, queuedMidiBytes.data() + event.offset, static_cast<int> (event.size));
                if (event.fromPlugin)
                    ownMidi.add (time, queuedMidiBytes.data() + event.offset, static_cast<int> (event.size));
            }
        }
        if (consumedMidi != 0)
        {
            // The pool is in queue order, so the consumed events' bytes are its front.
            const auto consumedBytes = consumedMidi < queuedMidi.size()
                                         ? static_cast<size_t> (queuedMidi[consumedMidi].offset)
                                         : queuedMidiBytes.size();
            queuedMidi.erase (queuedMidi.begin(),
                              queuedMidi.begin() + static_cast<std::ptrdiff_t> (consumedMidi));
            queuedMidiBytes.erase (queuedMidiBytes.begin(),
                                   queuedMidiBytes.begin() + static_cast<std::ptrdiff_t> (consumedBytes));
            for (auto& remaining : queuedMidi)
                remaining.offset -= static_cast<std::uint32_t> (consumedBytes);
        }
        fifoReadPosition = endPosition;
    }

    void applyImmediateFailure (const cr::AudioBlock& audio, cr::MidiEvents& midi) const noexcept
    {
        if (! effect || failSilent.load (std::memory_order_relaxed))
        {
            audio.clear();
            midi.clear();
        }
        // An effect that has crossed the failure threshold is removed from the pipeline
        // immediately: its current input is already the correct dry/bypassed block.
    }

    FailureReason currentFailureReason() const noexcept
    {
        return static_cast<FailureReason> (failureReason.load (std::memory_order_acquire));
    }

    void checkWorkerStatus (const BlockHeader& header) noexcept
    {
        const auto status = static_cast<BlockStatus> (header.status.load (std::memory_order_acquire));
        if (status == BlockStatus::processorException) trip (FailureReason::processorException);
        if (status == BlockStatus::invalidBlock) trip (FailureReason::invalidWorkerBlock);
    }

    void trip (FailureReason reason) noexcept
    {
        bool expected = false;
        if (failed.compare_exchange_strong (expected, true, std::memory_order_acq_rel))
        {
            failureReason.store (static_cast<int> (reason), std::memory_order_release);
            failurePending.store (true, std::memory_order_release);
        }
    }

    static ChannelCounts capacityOf (DataPlaneView source) noexcept
    {
        if (! source)
            return {};
        const auto& config = source.config();
        return { config.maxInputChannels, config.maxOutputChannels };
    }

    DataPlaneView plane;
    const bool effect = false;
    std::atomic<bool> failSilent { false };
    ChannelCounts activeChannels;
    struct QueuedMidiEvent
    {
        std::int64_t position = 0;
        std::uint32_t offset = 0;   // into queuedMidiBytes
        std::uint32_t size = 0;
        bool fromPlugin = false;    // the plug-in's own output, not input handed back
    };
    std::vector<double> audioFifo;
    std::vector<QueuedMidiEvent> queuedMidi;
    std::vector<std::uint8_t> queuedMidiBytes;
    cr::MidiEvents decodeScratch;
    cr::MidiEvents ownMidi;
    bool ownMidiLost = false;
    // Queue positions of dropped blocks not yet reported: the first, and the latest after it.
    std::int64_t lossPosition = -1, laterLossPosition = -1;
    std::uint32_t fifoCapacity = 0;
    std::uint32_t fifoChannels = 0;
    std::uint32_t fifoReadFrame = 0;
    std::uint32_t fifoWriteFrame = 0;
    std::uint32_t fifoFrames = 0;
    std::int64_t fifoReadPosition = 0;
    std::int64_t fifoWritePosition = 0;
    struct HostWrite { std::uint64_t sequence = 0; float value = 0; };
    std::vector<HostWrite> hostWrites;
    std::uint64_t lastParameters = 0;
    std::uint64_t nextSequence = 0;
    std::uint64_t lastCompletion = 0, stalledFrames = 0, stallLimit = 0;
    cr::MidiEvents deferredReleases;
    std::vector<ParameterEvent> deferredParameters;
    bool skipped = false;
    std::uint32_t skippedFrames = 0;
    std::atomic<bool> failed { false };
    std::atomic<int> failureReason { static_cast<int> (FailureReason::none) };
    std::atomic<bool> exited { false };
    std::atomic<bool> failurePending { false };
};

} // namespace conspire::host::plugin_worker
