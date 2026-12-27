#pragma once
#include "Performance/MidiRelease.h"
#include "ListenDevice.h"
#include "SoundcheckMeter.h"
#include "MasterEq.h"
#include "ChannelStrip.h"
#include "FeedbackTap.h"
#include "InputPerformanceTools.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include "LayerRouter.h"
#include "StereoPeakMeter.h"
#include "PartMidiFilterCore.h"
#include "Performance/PerformanceEngine.h"
#include "Performance/MidiClockOutput.h"
#include "Performance/MidiBacking.h"
#include "Performance/ArpEngine.h"
#include "Performance/ArticulationManager.h"
#include "Performance/MidiInsertRack.h"
#include "Performance/MidiFxChain.h"

// RackProcessors — the two per-part Hostage graph nodes around an instrument.
//
// The baseline's Stage 1 topology, literally:
//
//     MIDI input ── PartMidiFilterProcessor ── instrument ── GainPanProcessor ──┐
//                                                             (per part)        ├── stereo out
//                                                          ...other parts... ───┘
//
// Both shells are deliberately thin: the filter's behaviour lives in PartMidiFilterCore (where
// a juce_core+audio_basics test can drive it), and the gain node is a ramped stereo multiply.
// All host-facing setters are atomic; InstrumentRackHost owns policy (solo math, panic
// ordering) and calls down.

namespace conspire::host
{

// The head of one part's MIDI path. Stage 1 made it the zone filter; Stage 6 makes it the
// whole per-part event chain, in the order the baseline fixes (§18.8.5):
//
//     live MIDI ─ zone filter ─┬─ MIDI FX ─ arpeggiator ─ instrument
//     engine staging ──────────┘
//
// Sequenced events join AFTER the zone filter because they are already addressed to this
// part — a step written for this lane must not be re-gated by a key range meant for a
// keyboard — and BEFORE the FX and arp because a sequence should be transposable and
// arpeggiable like anything else a part plays.
class PartMidiFilterProcessor final : public juce::AudioProcessor
{
public:
    PartMidiFilterProcessor() = default;

    const juce::MidiBuffer& chainOutput() const { return unpitched; }
    void publishChainOutput(bool enabled) { publishOutput.store(enabled); }
    void setShowTranspose (int semitones)
    {
        PartMidiRules rules;
        rules.transpose = semitones;
        showPitch.setRules(rules);
    }
    void clearNoteTracking() { core.requestClear(); showPitch.requestClear(); }
    perf::MidiBackingPlayer backing;
    PartMidiFilterCore& getCore()                             { return core; }
    perf::MidiInsertRack& getMidiInserts()                    { return inserts; }

    perf::ArticulationManagerEngine& getArticulations() { return articulations; }

    /** Thread-safe panic request. The audio thread releases both the input filter and every
        MIDI insert on its next block. */
    void requestPanic() noexcept
    {
        core.requestPanic();
        eventChainPanicRequested.store (true);
    }

    /** Articulations are stored as MIDI slots but are a control stage around the musical
        chain. Keeping this one setter prevents the document, trigger decoder and inserts from
        ever receiving different versions of the chain. */
    void setMidiChain (const juce::Array<perf::MidiSlot>& slots, bool commitAudition=false)
    {
        const juce::ScopedLock lock(getCallbackLock());
        if (commitAudition && preview && !previewChanged && !slots.isEmpty()
            && inserts.appendAudition(*preview,slots.getLast()))
        {
            preview.reset();
            previewHeld=previewSounding;
        }
        else if(commitAudition && previewChanged)
        {
            // A click before the first audition block still owes the old dry releases.
            previewHeld={};
        }
        articulations.setSlots (slots);
        inserts.setSlots (slots);
    }

    // Called under the graph callback lock. The next block releases the previous output
    // and replays the still-held input into the replacement exactly once.
    void previewModule(const juce::Array<perf::MidiSlot>& slots)
    {
        std::unique_ptr<perf::MidiInsertRack> replacement;
        if (!slots.isEmpty())
        {
            replacement = std::make_unique<perf::MidiInsertRack>();
            replacement->prepare(previewBlockSize.load());
            replacement->setSlots(slots);
        }
        const juce::ScopedLock lock(getCallbackLock());
        if (!replacement && !preview) return;
        preview.swap(replacement);
        previewChanged = true;
    }

    void setPartInputChannel (int channel) noexcept
    {
        articulations.setPartInputChannel (channel);
    }

    void setPartEnabled (bool enabled) noexcept
    {
        if (core.isEnabled() && ! enabled)
            eventChainPanicRequested.store (true);
        articulations.setPartEnabled (enabled);
        core.setEnabled (enabled);
    }

    /** Controlling thread: injects system/configuration MIDI into this part's next audio
        block. Used for MTS tables; a try-lock in processBlock means audio never waits. */
    void queueMessages (const juce::MidiBuffer& messages)
    {
        const juce::SpinLock::ScopedLockType lock (queuedLock);
        queued.addEvents (messages, 0, -1, 0);
    }

    /** Where this part's sequenced events come from. Null (the default) is a part with no
        engine behind it, which is exactly how the Stage 1 tests still drive this. */
    void setEngine (perf::PerformanceEngine* engineToUse, int partIndexToUse) noexcept
    {
        engine = engineToUse;
        partIndex = partIndexToUse;
    }

    /** The shared router owns live-key allocation. A grouped part reads its private buffer;
        an ordinary part still reads the graph MIDI input exactly as before. */
    void setLayerRouter (LayerRouter* routerToUse, int partIndexToUse) noexcept
    {
        layerRouter = routerToUse;
        partIndex = partIndexToUse;
    }

    void prepareToPlay (double rate, int maximumExpectedSamplesPerBlock) override
    {
        articulations.resetTriggers();
        backingRate = rate;
        const auto size = (size_t) juce::jmax (256, maximumExpectedSamplesPerBlock * 4);
        unpitched.ensureSize(size);
        backingEvents.ensureSize(size);
        pitched.ensureSize (size);
        scratch.ensureSize (size);
        merged.ensureSize (size);
        afterFx.ensureSize (size);
        panicEvents.ensureSize (size);
        articulationInput.ensureSize (size);
        articulationStaging.ensureSize (size);
        articulationActions.ensureSize (size);
        stagingActions.ensureSize (size);
        {
            const juce::SpinLock::ScopedLockType lock (queuedLock);
            queued.ensureSize (size);
        }
        previewBlockSize = maximumExpectedSamplesPerBlock;
        previewIn.ensureSize(size);
        previewOut.ensureSize(size);
        if (preview) preview->prepare(previewBlockSize);
        inserts.prepare (maximumExpectedSamplesPerBlock);
    }

    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        const auto numSamples = audio.getNumSamples();

        // Trigger notes are controls, not playable notes. Decode them before the key zone so
        // C-2 can switch a violin part whose playable range starts at G3.
        const auto& liveInput = layerRouter != nullptr && layerRouter->routesPart (partIndex)
                              ? layerRouter->outputFor (partIndex) : midi;
        articulations.process (liveInput, articulationInput, articulationActions);
        if(engine && engine->steeringOnly(partIndex))
        {
            merged.clear();
            for(auto event:articulationInput)if(!event.getMessage().isNoteOn())merged.addEvent(event.getMessage(),event.samplePosition);
            articulationInput.swapWith(merged);
        }
        core.process (articulationInput, scratch);

        {
            const juce::SpinLock::ScopedTryLockType lock (queuedLock);
            if (lock.isLocked() && ! queued.isEmpty())
            {
                scratch.addEvents (queued, 0, -1, 0);
                queued.clear();
            }
        }

        // The engine node runs upstream in the same graph pass, so its staging for this part
        // is already written by the time we read it.
        if (engine != nullptr && partIndex >= 0)
        {
            articulations.process (engine->stagingFor (partIndex), articulationStaging,
                                   stagingActions, perf::ArticulationManagerEngine::Source::sequencer);
            merged.clear();
            merged.addEvents (scratch, 0, -1, 0);
            merged.addEvents (articulationStaging, 0, -1, 0);
            scratch.swapWith (merged);
        }
        else
        {
            stagingActions.clear();
        }

        // The part's MIDI inserts, in the order the player put them: what used to be one
        // welded block plus one arpeggiator is a chain now, and the chain decides.
        const auto block = engine != nullptr ? engine->lastBlockTime()
                                             : perf::Transport::BlockTime();
        panicEvents.clear();
        const bool panic = eventChainPanicRequested.exchange (false);
        {
            const juce::ScopedLock lock(getCallbackLock());
            if (panic) inserts.allNotesOff (panicEvents, 0);
            inserts.process (scratch, afterFx, block, numSamples);
            processPreview(block,numSamples,panic);
        }
        // Generated articulation messages bypass note processors. A keyswitch selected as C0
        // must reach C0 even when this part has transpose, scale and chorder modules enabled.
        // They are merged FIRST: when a sequenced switch and its first note share a sample, the
        // instrument must select the articulation before it sees the note.
        merged.clear();
        // A reconfiguration panic belongs to the state before this block. Emit its releases
        // before new notes at the same sample so the first note after a layer edit survives.
        scratch.clear();
        scratch.addEvents (panicEvents,0,-1,0);
        scratch.addEvents (afterFx,0,-1,0);
        if (engine != nullptr && partIndex >= 0)
            scratch.addEvents (engine->postFxStagingFor (partIndex),0,-1,0);
        if (panic) showPitch.requestPanic();
        showPitch.process (scratch,pitched);
        merged.addEvents (articulationActions, 0, -1, 0);
        merged.addEvents (stagingActions, 0, -1, 0);
        merged.addEvents (pitched,0,-1,0);
        backingEvents.clear();
        backing.render (backingEvents,block,numSamples,backingRate,panic,core.isEnabled());
        merged.addEvents (backingEvents,0,-1,0);
        if (publishOutput.load())
        {
            unpitched.clear();
            unpitched.addEvents (articulationActions,0,-1,0);
            unpitched.addEvents (stagingActions,0,-1,0);
            unpitched.addEvents (scratch,0,-1,0);
            unpitched.addEvents (backingEvents,0,-1,0);
        }
        midi.swapWith (merged);
    }

    const juce::String getName() const override               { return "CONspire Part MIDI Filter"; }
    bool acceptsMidi() const override                         { return true; }
    bool producesMidi() const override                        { return true; }
    bool isMidiEffect() const override                        { return true; }
    double getTailLengthSeconds() const override              { return 0.0; }
    juce::AudioProcessorEditor* createEditor() override       { return nullptr; }
    bool hasEditor() const override                           { return false; }
    int getNumPrograms() override                             { return 1; }
    int getCurrentProgram() override                          { return 0; }
    void setCurrentProgram (int) override                     {}
    const juce::String getProgramName (int) override          { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override    {}
    void setStateInformation (const void*, int) override      {}

private:
    using Notes = std::array<std::array<juce::uint8,128>,16>;
    Notes previewHeld {}, previewSounding {};
    juce::MidiBuffer previewIn, previewOut;
    std::unique_ptr<perf::MidiInsertRack> preview;
    std::atomic<int> previewBlockSize {512};
    bool previewChanged = false;

    static void trackNotes(Notes& notes, const juce::MidiBuffer& events)
    {
        for (const auto event : events)
        {
            // Read the short message in place. SysEx can also reach this point.
            if (event.numBytes < 3) continue;
            const auto* data = event.data;
            auto& channel = notes[data[0] & 15];
            const auto kind = data[0] & 0xf0;
            if (kind == 0x90 || kind == 0x80) channel[data[1]&127] = kind==0x90 ? data[2]&127 : 0;
            if (kind == 0xb0 && (data[1]==120 || data[1]==123)) channel.fill(0);
        }
    }

    void processPreview(const perf::Transport::BlockTime& block,int samples,bool panic)
    {
        previewIn.clear();
        if (previewChanged || panic)
        {
            if (panic && !preview && !previewChanged)
                previewSounding = {};
            if (panic)
            {
                previewHeld = {};
                if (preview) preview->allNotesOff(panicEvents,0);
            }
            for (int c=0;c<16;++c)
                for (int n=0;n<128;++n)
                {
                    if (previewSounding[c][n]) panicEvents.addEvent(juce::MidiMessage::noteOff(c+1,n),0);
                    if (previewHeld[c][n]) previewIn.addEvent(juce::MidiMessage::noteOn(c+1,n,previewHeld[c][n]),0);
                }
            previewSounding = {};
            previewChanged = false;
        }
        trackNotes(previewHeld,afterFx);
        if (!preview && previewIn.isEmpty())
        {
            trackNotes(previewSounding,afterFx);
            return;
        }
        previewIn.addEvents(afterFx,0,-1,0);
        if (preview)
        {
            preview->process(previewIn,previewOut,block,samples);
            afterFx.swapWith(previewOut);
        }
        else afterFx.swapWith(previewIn);
        trackNotes(previewSounding,afterFx);
    }

    double backingRate = 44100;
    PartMidiFilterCore core, showPitch;
    juce::MidiBuffer pitched,unpitched,backingEvents;
    std::atomic<bool> publishOutput {false};
    perf::ArticulationManagerEngine articulations;
    perf::MidiInsertRack inserts;
    perf::PerformanceEngine* engine = nullptr;
    LayerRouter* layerRouter = nullptr;
    int partIndex = -1;
    juce::MidiBuffer scratch, merged, afterFx, panicEvents;
    std::atomic<bool> eventChainPanicRequested { false };
    juce::MidiBuffer articulationInput, articulationStaging;
    juce::MidiBuffer articulationActions, stagingActions;
    juce::SpinLock queuedLock;
    juce::MidiBuffer queued;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PartMidiFilterProcessor)
};

// MIDI dependency from the source filter ensures its chain output is ready for
// this block. Owning the source node also covers an in-flight graph rebuild.
class PartChainOutput final : public juce::AudioProcessor
{
public:
    explicit PartChainOutput (juce::AudioProcessorGraph::Node::Ptr node) : source (std::move(node)) {}
    const juce::String getName() const override { return "HoSTage inter-part MIDI"; }
    void prepareToPlay(double,int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer& midi) override
    {
        midi.clear();
        midi.addEvents(static_cast<PartMidiFilterProcessor*>(source->getProcessor())->chainOutput(),0,-1,0);
    }
    bool acceptsMidi() const override                         { return true; }
    bool producesMidi() const override                        { return true; }
    bool isMidiEffect() const override                        { return true; }
    double getTailLengthSeconds() const override              { return 0.0; }
    juce::AudioProcessorEditor* createEditor() override       { return nullptr; }
    bool hasEditor() const override                           { return false; }
    int getNumPrograms() override                             { return 1; }
    int getCurrentProgram() override                          { return 0; }
    void setCurrentProgram (int) override                     {}
    const juce::String getProgramName (int) override          { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override    {}
    void setStateInformation (const void*, int) override      {}

private:
    juce::AudioProcessorGraph::Node::Ptr source;
};

// The single node that owns musical time. It sits between the MIDI input and every part's
// filter, so the graph's own topological order guarantees the engine has run — and written
// its per-part staging — before any part reads it. Live MIDI passes through untouched; the
// engine's own output never travels this wire.
class PerformanceEngineProcessor final : public juce::AudioProcessor
{
public:
    PerformanceEngineProcessor (perf::PerformanceEngine& engineToDrive,
                                LayerRouter& layerRouterToDrive)
        : engine (engineToDrive), layerRouter (layerRouterToDrive)
    {
    }

    void setClockOutput (perf::MidiClockOutput::Sink sink) { clockOutput.setDestination (std::move (sink)); }

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override
    {
        // A replay can legitimately put dense controller streams beside live input. Reserve
        // once here so merging them never grows storage on the audio thread.
        clockOutput.prepare (sampleRate, maximumExpectedSamplesPerBlock);
        combined.ensureSize ((size_t) juce::jmax (262144, maximumExpectedSamplesPerBlock * 32));
    }
    void releaseResources() override { clockOutput.release(); }

    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        combined.clear();
        combined.addEvents (midi, 0, -1, 0);
        engine.processBlock (juce::jmax (1, audio.getNumSamples()), combined);
        clockOutput.render (engine.lastBlockTime(), audio.getNumSamples(), engine.getTransport().isExternalClockEnabled());
        layerRouter.process (combined);
        midi.swapWith (combined);
    }

    const juce::String getName() const override               { return "CONspire Performance Engine"; }
    bool acceptsMidi() const override                         { return true; }
    bool producesMidi() const override                        { return true; }
    bool isMidiEffect() const override                        { return true; }
    double getTailLengthSeconds() const override              { return 0.0; }
    juce::AudioProcessorEditor* createEditor() override       { return nullptr; }
    bool hasEditor() const override                           { return false; }
    int getNumPrograms() override                             { return 1; }
    int getCurrentProgram() override                          { return 0; }
    void setCurrentProgram (int) override                     {}
    const juce::String getProgramName (int) override          { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override    {}
    void setStateInformation (const void*, int) override      {}

private:
    perf::PerformanceEngine& engine;
    LayerRouter& layerRouter;
    perf::MidiClockOutput clockOutput;
    juce::MidiBuffer combined;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PerformanceEngineProcessor)
};

// The terminal MIDI node of a hardware-instrument part (Stage 5): forwards the part's
// filtered MIDI to an injected sink — the opened MIDI output in the app, a capture lambda in
// tests — rechannelled to the external synth's listening channel. The sink is swapped under a
// spin lock the audio thread only try-locks. If a release lands while the sink is
// busy, the next delivery resets the affected channel before sending new notes.
class MidiSendProcessor final : public juce::AudioProcessor
{
public:
    using Sink = std::function<void (const juce::MidiBuffer&)>;

    MidiSendProcessor()
    {
        releases.ensureSize (16 * 5 * 16);
    }

    void setSink (Sink newSink)
    {
        const juce::SpinLock::ScopedLockType lock (sinkLock);
        flushReleases (missedReleases.exchange (0));
        sink = std::move (newSink);
    }

    void setOutChannel (int channel1to16) noexcept
    {
        outChannel.store (juce::jlimit (1, 16, channel1to16));
    }

    /** Controlling thread: pushes messages (bank select, program change) straight through the
        sink, outside any audio block. */
    void sendNow (const juce::MidiBuffer& messages)
    {
        const juce::SpinLock::ScopedLockType lock (sinkLock);
        if (sink != nullptr)
            sink (messages);
    }

    void prepareToPlay (double, int blockSize) override
    {
        rechannelled.ensureSize (static_cast<size_t> (juce::jmax (4096, blockSize * 16)));
    }
    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        juce::ignoreUnused (audio);

        const auto channel = outChannel.load();
        rechannelled.clear();
        for (const auto metadata : midi)
        {
            auto message = metadata.getMessage();
            if (message.getChannel() > 0)
                message.setChannel (channel);
            rechannelled.addEvent (message, metadata.samplePosition);
        }

        const juce::SpinLock::ScopedTryLockType lock (sinkLock);
        if (! lock.isLocked())
        {
            for (const auto event : rechannelled)
                if (perf::isMidiRelease (event.data, event.numBytes))
                {
                    missedReleases.fetch_or (1u << (channel - 1));
                    break;
                }
            return;
        }

        if (sink == nullptr)
            return;
        flushReleases (missedReleases.exchange (0));
        if (! rechannelled.isEmpty())
            sink (rechannelled);
    }

    const juce::String getName() const override               { return "CONspire Hardware MIDI Send"; }
    bool acceptsMidi() const override                         { return true; }
    bool producesMidi() const override                        { return false; }
    bool isMidiEffect() const override                        { return true; }
    double getTailLengthSeconds() const override              { return 0.0; }
    juce::AudioProcessorEditor* createEditor() override       { return nullptr; }
    bool hasEditor() const override                           { return false; }
    int getNumPrograms() override                             { return 1; }
    int getCurrentProgram() override                          { return 0; }
    void setCurrentProgram (int) override                     {}
    const juce::String getProgramName (int) override          { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override    {}
    void setStateInformation (const void*, int) override      {}

private:
    void flushReleases (unsigned channels)
    {
        if (sink == nullptr || channels == 0)
            return;
        releases.clear();
        for (int channel = 1; channel <= 16; ++channel)
            if ((channels & (1u << (channel - 1))) != 0)
                for (auto controller : { 120, 64, 66, 69, 123 })
                    releases.addEvent (juce::MidiMessage::controllerEvent (channel, controller, 0), 0);
        sink (releases);
    }

    juce::SpinLock sinkLock;
    Sink sink;
    std::atomic<int> outChannel { 1 };
    std::atomic<unsigned> missedReleases { 0 };
    juce::MidiBuffer rechannelled, releases;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiSendProcessor)
};

class GainPanProcessor final : public juce::AudioProcessor
{
public:
    explicit GainPanProcessor (bool meterOutput = false, SoundcheckMeter* soundcheckOutput = nullptr, bool meterBeforeTrim = false, bool feedbackOutput = false)
        : juce::AudioProcessor (BusesProperties()
                                    .withInput ("In", juce::AudioChannelSet::stereo(), true)
                                    .withOutput ("Out", juce::AudioChannelSet::stereo(), true)),
          strip (meterBeforeTrim ? std::make_unique<ChannelStripDSP>() : nullptr),
          feedback (feedbackOutput ? std::make_unique<FeedbackTap>() : nullptr),
          meterEnabled (meterOutput), meterInput (meterBeforeTrim), soundcheck (soundcheckOutput)
    {
    }

    perf::PerformanceEngine* duckEngine=nullptr;
    std::shared_ptr<ListenDevice> listenDevice;
    std::atomic<bool> sendExternalListen {false};
    std::unique_ptr<InputPerformanceTools> inputTools;
    void freezeLayerGain() noexcept
    {
        duckEngine=nullptr;
        if (layerRouter)
        {
            const auto gain=layerRouter->gainForPart(partIndex);
            targetLeft.store(targetLeft.load()*gain);
            targetRight.store(targetRight.load()*gain);
            layerRouter=nullptr;
        }
    }
    /** Any thread. `audible` folds enabled/mute/solo into one decision the host already made;
        the linear pan law keeps the centre at unity so volume alone predicts the level. */
    void setVolumePan (float volume, float pan, bool audible) noexcept
    {
        const float left  = audible ? volume * juce::jmin (1.0f, 1.0f - pan) : 0.0f;
        const float right = audible ? volume * juce::jmin (1.0f, 1.0f + pan) : 0.0f;
        targetLeft.store (left);
        targetRight.store (right);
    }

    void setLayerRouter (LayerRouter* routerToUse, int partIndexToUse) noexcept
    {
        layerRouter = routerToUse;
        partIndex = partIndexToUse;
    }

    void setMasterEq (const MasterEqSettings& settings) { eqActive = true; eq.set (settings); }

    void setChannelStrip (const ChannelStripSettings& settings)
    {
        if (strip) strip->set (settings);
    }
    FeedbackTap* feedbackTap() const { return feedback.get(); }
    void setStandby(bool muted) noexcept { standby.store(muted); }
    void enableOutputLimiter() noexcept { limitOutput = true; }
    float drainReductionDb() noexcept { return worstReduction.exchange (0.0f); }
    StereoPeakMeter::Reading drainMeter() noexcept { return meter.drain(); }

    void prepareToPlay (double sampleRate, int) override
    {
        // Snap on prepare: a restored mixer position must not fade in from silence.
        measurementRate = sampleRate;
        if(inputTools) inputTools->prepare(sampleRate);
        releaseStep = (float) -std::expm1 (-1.0 / (0.08 * juce::jmax (1.0, sampleRate)));
        limiterGain = 1.0f;
        eq.prepare (sampleRate);
        if (strip) strip->prepare (sampleRate);
        if (feedback) feedback->prepare (sampleRate);
        currentLeft  = targetLeft.load();
        currentRight = targetRight.load();
        meter.drain();
    }

    void releaseResources() override {}

    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer&) override
    {
        if(standby.load()){audio.clear();return;}
        if (meterInput) meter.capture (audio);
        if (eqActive) eq.process (audio);
        const auto numSamples = audio.getNumSamples();
        const auto layerGain = layerRouter != nullptr ? layerRouter->gainForPart (partIndex) : 1.0f;
        const float newLeft  = targetLeft.load() * layerGain;
        const float newRight = targetRight.load() * layerGain;
        if(duckEngine && juce::isPositiveAndBelow(partIndex,perf::PerformanceEngine::maxParts))
        {
            const auto& gates=duckEngine->gateFor(partIndex);
            if(!gates.count)gateTarget=1.f;
            if(gates.count || gateLevel<1.f)
            {
                const float ramp=(float)(1./juce::jmax(1.,measurementRate*.003));
                int edge=0;
                for(int i=0;i<numSamples;++i)
                {
                    while(edge<gates.count && gates.edges[(size_t)edge].offset<=i)
                        gateTarget=gates.edges[(size_t)edge++].open?1.f:0.f;
                    gateLevel+=juce::jlimit(-ramp,ramp,gateTarget-gateLevel);
                    for(int ch=0;ch<audio.getNumChannels();++ch)audio.getWritePointer(ch)[i]*=gateLevel;
                }
            }
            const auto& hits=duckEngine->duckFor(partIndex);
            if(hits.count || duckGain<0.99999f)
            {
                for(int i=0;i<numSamples;++i)
                {
                    for(int h=0;h<hits.count;++h) if(hits.hits[(size_t)h].offset==i)
                    {
                        const auto& hit=hits.hits[(size_t)h];
                        duckTarget=juce::Decibels::decibelsToGain(-(float)hit.depth);
                        attackSamples=juce::jmax(1,(int)(measurementRate*.001*hit.attack));
                        holdSamples=(int)(measurementRate*.001*hit.hold);
                        duckAttack=(duckTarget-duckGain)/attackSamples;
                        duckRelease=(1-duckTarget)/(float)juce::jmax(1.0,measurementRate*(hit.releaseMs?hit.releaseMs*.001:15.0*hit.release/duckEngine->getTransport().getTempo()));
                    }
                    if(attackSamples>0){duckGain+=duckAttack;--attackSamples;}
                    else if(holdSamples>0)--holdSamples;
                    else duckGain=juce::jmin(1.0f,duckGain+duckRelease);
                    for(int ch=0;ch<audio.getNumChannels();++ch)audio.getWritePointer(ch)[i]*=duckGain;
                }
            }
        }

        if (audio.getNumChannels() > 0)
            audio.applyGainRamp (0, 0, numSamples, currentLeft, newLeft);
        if (audio.getNumChannels() > 1)
            audio.applyGainRamp (1, 0, numSamples, currentRight, newRight);

        currentLeft  = newLeft;
        currentRight = newRight;
        if(inputTools) inputTools->process(audio);
        if (strip) recordReduction (strip->process (audio));
        if (limitOutput && numSamples > 0 && audio.getNumChannels() >= 2)
        {
            auto* left = audio.getWritePointer (0);
            auto* right = audio.getWritePointer (1);
            float lowest = 1.0f;
            for (int i = 0; i < numSamples; ++i)
            {
                if (!std::isfinite (left[i])) left[i] = 0;
                if (!std::isfinite (right[i])) right[i] = 0;
                const auto peak = juce::jmax (std::abs (left[i]), std::abs (right[i]));
                const auto ceilingGain = peak > 1.0f ? 1.0f / peak : 1.0f;
                limiterGain = juce::jmin (ceilingGain, limiterGain + releaseStep * (1.0f - limiterGain));
                left[i] *= limiterGain;
                right[i] *= limiterGain;
                lowest = juce::jmin (lowest, limiterGain);
            }
            const float reduction = -juce::Decibels::gainToDecibels (lowest);
            recordReduction (reduction);
        }
        if (sendExternalListen.load(std::memory_order_relaxed) && listenDevice && audio.getNumChannels()>=2)
            listenDevice->write(audio.getReadPointer(0),audio.getReadPointer(1),numSamples,(int)measurementRate);
        if (feedback) feedback->process (audio);
        if (meterEnabled && ! meterInput) meter.capture (audio);
        if (soundcheck != nullptr) soundcheck->capture (audio, measurementRate);
    }

    const juce::String getName() const override               { return "CONspire Part Gain/Pan"; }
    bool acceptsMidi() const override                         { return false; }
    bool producesMidi() const override                        { return false; }
    double getTailLengthSeconds() const override              { return 0.0; }
    juce::AudioProcessorEditor* createEditor() override       { return nullptr; }
    bool hasEditor() const override                           { return false; }
    int getNumPrograms() override                             { return 1; }
    int getCurrentProgram() override                          { return 0; }
    void setCurrentProgram (int) override                     {}
    const juce::String getProgramName (int) override          { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override    {}
    void setStateInformation (const void*, int) override      {}

private:
    std::atomic<float> targetLeft { 1.0f }, targetRight { 1.0f };
    float currentLeft = 1.0f, currentRight = 1.0f;
    LayerRouter* layerRouter = nullptr;
    int partIndex = -1;

    std::atomic<bool> standby {false};
    std::atomic<bool> eqActive { false };
    MasterEqDSP eq;
    void recordReduction (float reduction) noexcept
    {
        auto seen = worstReduction.load();
        while (seen < reduction && ! worstReduction.compare_exchange_weak (seen, reduction)) {}
    }
    std::unique_ptr<ChannelStripDSP> strip;
    std::unique_ptr<FeedbackTap> feedback;
    const bool meterEnabled, meterInput;
    bool limitOutput = false;
    float limiterGain = 1.0f, releaseStep = 1.0f;
    std::atomic<float> worstReduction { 0.0f };
    StereoPeakMeter meter;
    SoundcheckMeter* soundcheck = nullptr;
    float gateLevel=1.f,gateTarget=1.f;
    float duckGain=1.f,duckTarget=1.f,duckAttack=0.f,duckRelease=1.f;
    int attackSamples=0,holdSamples=0;
    double measurementRate = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GainPanProcessor)
};

} // namespace conspire::host
