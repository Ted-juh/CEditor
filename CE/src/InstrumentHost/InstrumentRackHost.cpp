#include <bitset>
#include "InstrumentRackHost.h"
#include "PartDucker.h"
#include "PluginWorkerBoundary.h"
#include "EffectAnalysis.h"
#include "Performance/MidiRelease.h"

#include <atomic>
#include <exception>

namespace conspire::host
{

using IOProcessor = juce::AudioProcessorGraph::AudioGraphIOProcessor;
constexpr int midiChannel = juce::AudioProcessorGraph::midiChannelIndex;

namespace
{
/** A deliberately small exception boundary around vendor code. It cannot make an in-process
    access violation safe — only process isolation can do that — but it prevents ordinary C++
    exceptions from escaping the audio callback and gives the controlling thread a lock-free
    fault edge from which it can restore the last captured state into a fresh instance. */
class GuardedPluginProcessor final : public juce::AudioProcessor
{
    static BusesProperties busesOf (juce::AudioProcessor& processor)
    {
        BusesProperties buses;
        for (int i = 0; i < processor.getBusCount (true); ++i)
            if (const auto* bus = processor.getBus (true, i))
                buses = buses.withInput (bus->getName(), bus->getCurrentLayout(), bus->isEnabled());
        for (int i = 0; i < processor.getBusCount (false); ++i)
            if (const auto* bus = processor.getBus (false, i))
                buses = buses.withOutput (bus->getName(), bus->getCurrentLayout(), bus->isEnabled());
        return buses;
    }

public:
    GuardedPluginProcessor (std::unique_ptr<juce::AudioProcessor> processor, bool isEffect)
        : juce::AudioProcessor (busesOf (*processor)), inner (std::move (processor)), effect (isEffect)
    {
        if(effect) analysis=std::make_unique<EffectAnalysis>();
        setLatencySamples (inner->getLatencySamples());
    }

    std::unique_ptr<EffectAnalysis> analysis;
    juce::AudioProcessor* getInner() const noexcept { return inner.get(); }
    void setFailSilent (bool silent)
    {
        failSilent.store (silent);
        if (auto* worker = dynamic_cast<PluginWorkerBoundary*> (inner.get()))
            worker->setFailSilent (silent);
    }
    void setWet (float wet) noexcept { requestedWet.store (wet); }
    void setEffectBypass (bool bypass, bool initial = false)
    {
        requestedBypass.store (bypass);
        if (initial) wetFeed = bypass ? 0.0 : 1.0;
    }
    void retire (int transpose, bool generated)
    {
        retireTranspose = transpose;
        releaseGenerated = generated;
        retired.store(true);
    }
    bool isDisabled() const noexcept { return disabled.load (std::memory_order_acquire); }
    bool takeFailure() noexcept
    {
        if (! disabled.load (std::memory_order_acquire))
            if (const auto* worker = dynamic_cast<const PluginWorkerBoundary*> (inner.get());
                worker != nullptr && ! worker->workerIsRunning())
                trip();
        if (! failed.exchange (false, std::memory_order_acq_rel))
            return false;
        // This runs on the rack's controlling thread, never the audio callback. A disabled
        // automatic-retry policy must not leave a vendor process hung forever in the background.
        if (auto* worker = dynamic_cast<PluginWorkerBoundary*> (inner.get()))
            worker->terminateWorker();
        return true;
    }

    void prepareToPlay (double rate, int blockSize) override
    {
        if(analysis) analysis->prepare(rate);
        releaseMidi.ensureSize(2048);
        dryFloat.setSize (juce::jmax (1, getTotalNumInputChannels()), juce::jmax (1, blockSize),
                          false, false, true);
        dryDouble.setSize (juce::jmax (1, getTotalNumInputChannels()), juce::jmax (1, blockSize),
                           false, false, true);
        guarded ([&] { inner->setProcessingPrecision (getProcessingPrecision());
                       inner->setNonRealtime (isNonRealtime());
                       inner->setPlayHead (getPlayHead());
                       inner->setRateAndBufferSizeDetails (rate, blockSize);
                       inner->prepareToPlay (rate, blockSize);
                       setLatencySamples (inner->getLatencySamples()); });
        if (effect)
        {
            wetFeed = requestedBypass.load() ? 0.0 : 1.0;
            wetLevel = requestedWet.load();
            feedStep = 1.0 / juce::jmax (1.0,rate*.005);
            const auto seconds = getTailLengthSeconds();
            tailSamples = (juce::int64)(juce::jlimit (0.0,600.0,std::isnan(seconds) ? 0.0 : seconds)*rate);
            remainingTail = 0;
            const int channels = juce::jmax (1,getTotalNumInputChannels());
            const int latency = juce::jmax (1,getLatencySamples());
            dryDelay.setSize(channels,latency);
            dryDelay.clear();
            delayIndex = 0;
            bypassMix.setSize(channels,juce::jmax(1,blockSize));
            gains.resize((size_t)juce::jmax(1,blockSize));
        }
    }

    void releaseResources() override { guarded ([&] { inner->releaseResources(); }); }
    void reset() override { guarded ([&] { inner->reset(); }); }
    void setPlayHead (juce::AudioPlayHead* playHead) override
    {
        juce::AudioProcessor::setPlayHead (playHead);
        guarded ([&] { inner->setPlayHead (playHead); });
    }
    void setNonRealtime (bool nonRealtime) noexcept override
    {
        juce::AudioProcessor::setNonRealtime (nonRealtime);
        // JUCE declares this callback noexcept, so vendors must not throw from it. Keep the
        // inner processor's mode in step with the graph before its next process callback.
        if (! disabled.load (std::memory_order_acquire))
            inner->setNonRealtime (nonRealtime);
    }

    void processBlock (juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        if(analysis) analysis->before(audio);
        process (audio, midi, dryFloat);
        if(analysis) analysis->after(audio);
    }
    void processBlock (juce::AudioBuffer<double>& audio, juce::MidiBuffer& midi) override
    {
        if(analysis) analysis->before(audio);
        process (audio, midi, dryDouble);
        if(analysis) analysis->after(audio);
    }

    const juce::String getName() const override
    {
        return guardedResult (juce::String ("Failed plug-in"), [&] { return inner->getName(); });
    }
    bool acceptsMidi() const override { return guardedResult (false, [&] { return inner->acceptsMidi(); }); }
    bool producesMidi() const override { return guardedResult (false, [&] { return inner->producesMidi(); }); }
    bool isMidiEffect() const override { return guardedResult (false, [&] { return inner->isMidiEffect(); }); }
    bool supportsDoublePrecisionProcessing() const override
    {
        return guardedResult (false, [&] { return inner->supportsDoublePrecisionProcessing(); });
    }
    double getTailLengthSeconds() const override
    {
        return guardedResult (0.0, [&] { return inner->getTailLengthSeconds(); });
    }
    bool hasEditor() const override { return guardedResult (false, [&] { return inner->hasEditor(); }); }
    juce::AudioProcessorEditor* createEditor() override
    {
        return guardedResult<juce::AudioProcessorEditor*> (nullptr,
                                                           [&] { return inner->createEditor(); });
    }
    int getNumPrograms() override { return guardedResult (1, [&] { return inner->getNumPrograms(); }); }
    int getCurrentProgram() override { return guardedResult (0, [&] { return inner->getCurrentProgram(); }); }
    void setCurrentProgram (int index) override { guarded ([&] { inner->setCurrentProgram (index); }); }
    const juce::String getProgramName (int index) override
    {
        return guardedResult (juce::String(), [&] { return inner->getProgramName (index); });
    }
    void changeProgramName (int index, const juce::String& name) override
    {
        guarded ([&] { inner->changeProgramName (index, name); });
    }
    void getStateInformation (juce::MemoryBlock& state) override
    {
        guarded ([&] { inner->getStateInformation (state); });
    }
    void setStateInformation (const void* data, int size) override
    {
        guarded ([&] { inner->setStateInformation (data, size); });
    }

private:
    template <typename Value, typename Fn>
    Value guardedResult (Value fallback, Fn&& fn) const noexcept
    {
        if (disabled.load (std::memory_order_acquire))
            return fallback;
        try { return fn(); }
        catch (...) { const_cast<GuardedPluginProcessor*> (this)->trip(); }
        return fallback;
    }

    template <typename Fn>
    void guarded (Fn&& fn) noexcept
    {
        if (disabled.load (std::memory_order_acquire))
            return;
        try { fn(); }
        catch (...) { trip(); }
    }

    template <typename Sample>
    void process (juce::AudioBuffer<Sample>& audio, juce::MidiBuffer& midi,
                  juce::AudioBuffer<Sample>& dry) noexcept
    {
        if (!effect && !retired.load())
            for (auto event : midi)
            {
                const auto msg = event.getMessage();
                if (msg.isNoteOnOrOff())
                    heldKeys[(size_t)(msg.getChannel()-1)].set((size_t)msg.getNoteNumber(),msg.isNoteOn());
                if (msg.isAllNotesOff() || msg.isAllSoundOff()) heldKeys[(size_t)(msg.getChannel()-1)].reset();
            }
        if (retired.load())
        {
            releaseMidi.clear();
            if (releaseGenerated)
            {
                for(int ch=0; ch<16; ++ch)
                {
                    for (int pedal : {64, 66, 69})
                        releaseMidi.addEvent (juce::MidiMessage::controllerEvent (ch+1, pedal, 0), 0);
                    releaseMidi.addEvent(juce::MidiMessage::allNotesOff(ch+1),0);
                    heldKeys[(size_t)ch].reset();
                }
                releaseGenerated=false;
            }
            for (auto event : midi)
            {
                auto msg = event.getMessage();
                if (perf::isMidiRelease (msg.getRawData(), msg.getRawDataSize()))
                {
                    if (msg.isNoteOff())
                    {
                        const int n = juce::jlimit(0,127,msg.getNoteNumber()+retireTranspose);
                        auto& held = heldKeys[(size_t)(msg.getChannel()-1)];
                        if (!held.test((size_t)n)) continue;
                        held.reset((size_t)n);
                        msg.setNoteNumber(n);
                    }
                    releaseMidi.addEvent(msg,event.samplePosition);
                }
            }
            midi.swapWith(releaseMidi);
        }
        const bool bypass = requestedBypass.load();
        const bool dryOnFailure = effect && (bypass || ! failSilent.load (std::memory_order_relaxed))
            && audio.getNumSamples() <= dry.getNumSamples();
        if (dryOnFailure)
            for (int channel = 0; channel < juce::jmin (audio.getNumChannels(), dry.getNumChannels()); ++channel)
                dry.copyFrom (channel, 0, audio, channel, 0, audio.getNumSamples());

        const auto samples = audio.getNumSamples();
        if (effect && bypass && wetFeed == 0 && remainingTail == 0 && getLatencySamples() == 0)
            return;
        const double targetWet = requestedWet.load();
        const bool mix = effect && (bypass || wetFeed < 1 || targetWet < 1 || wetLevel < 1 || getLatencySamples()>0)
                         && samples <= bypassMix.getNumSamples() && !disabled.load();
        bool processWet = true;
        if (mix)
        {
            const int latency = getLatencySamples();
            const bool delayed = latency > 0 && latency == dryDelay.getNumSamples();
            const bool wasFeeding = wetFeed > 0;
            const auto channels = juce::jmin(audio.getNumChannels(),bypassMix.getNumChannels());
            for (int n=0; n<samples; ++n)
            {
                wetFeed = bypass ? juce::jmax(0.0,wetFeed-feedStep) : juce::jmin(1.0,wetFeed+feedStep);
                wetLevel += juce::jlimit (-feedStep, feedStep, targetWet - wetLevel);
                gains[(size_t)n] = wetLevel * ((tailSamples > 0 || delayed) ? 1.0 : wetFeed);
                for (int ch=0; ch<channels; ++ch)
                {
                    const double input = audio.getSample(ch,n);
                    double drySample = input * (1.0-wetFeed*wetLevel);
                    if (delayed)
                    {
                        const auto previous = dryDelay.getSample(ch,delayIndex);
                        dryDelay.setSample(ch,delayIndex,drySample);
                        drySample = previous;
                    }
                    bypassMix.setSample(ch,n,drySample);
                    if (tailSamples > 0 || delayed) audio.setSample(ch,n,(Sample)(input*wetFeed));
                }
                if (delayed && ++delayIndex == latency) delayIndex=0;
            }
            if (wasFeeding || wetFeed>0)
                remainingTail=tailSamples + latency;
            else
            {
                processWet = remainingTail > 0;
                remainingTail=juce::jmax((juce::int64)0,remainingTail-samples);
            }
            if (!processWet) audio.clear();
        }

        if (processWet && ! disabled.load (std::memory_order_acquire))
            try
            {
                // The graph owns the wrapper, so mirror the host context into the vendor
                // processor immediately before every callback. A guard that lost tempo or
                // offline-render state would keep audio alive by changing how it sounds.
                inner->setPlayHead (getPlayHead());
                inner->setNonRealtime (isNonRealtime());
                inner->processBlock (audio, midi);
            }
            catch (...) { trip(); }

        if (! disabled.load (std::memory_order_acquire))
        {
            if (mix)
                for (int ch=0; ch<juce::jmin(audio.getNumChannels(),bypassMix.getNumChannels()); ++ch)
                    for (int n=0; n<samples; ++n)
                    {
                        const auto gain = gains[(size_t)n];
                        audio.setSample(ch,n,(Sample)(audio.getSample(ch,n)*gain + bypassMix.getSample(ch,n)));
                    }
            return;
        }
        midi.clear();
        if (dryOnFailure)
        {
            for (int channel = 0; channel < audio.getNumChannels(); ++channel)
                if (channel < dry.getNumChannels())
                    audio.copyFrom (channel, 0, dry, channel, 0, audio.getNumSamples());
                else
                    audio.clear (channel, 0, audio.getNumSamples());
        }
        else
        {
            audio.clear();
        }
    }

    void trip() noexcept
    {
        disabled.store (true, std::memory_order_release);
        failed.store (true, std::memory_order_release);
    }

    std::unique_ptr<juce::AudioProcessor> inner;
    const bool effect;
    std::atomic<bool> retired {false};
    int retireTranspose = 0;
    bool releaseGenerated = false;
    std::array<std::bitset<128>,16> heldKeys {};
    juce::MidiBuffer releaseMidi;
    std::atomic<bool> requestedBypass { false };
    std::atomic<float> requestedWet { 1 };
    double wetLevel = 1;
    double wetFeed = 1.0, feedStep = 1.0;
    juce::int64 tailSamples = 0, remainingTail = 0;
    int delayIndex = 0;
    juce::AudioBuffer<double> dryDelay, bypassMix;
    std::vector<double> gains;
    std::atomic<bool> failSilent { false };
    std::atomic<bool> disabled { false };
    std::atomic<bool> failed { false };
    juce::AudioBuffer<float> dryFloat;
    juce::AudioBuffer<double> dryDouble;
};

juce::AudioProcessor* unwrap (juce::AudioProcessor* processor)
{
    if (auto* guarded = dynamic_cast<GuardedPluginProcessor*> (processor))
        return guarded->getInner();
    return processor;
}

juce::AudioProcessor* unwrapAvailable (juce::AudioProcessor* processor)
{
    if (auto* guarded = dynamic_cast<GuardedPluginProcessor*> (processor))
        return guarded->isDisabled() ? nullptr : guarded->getInner();
    return processor;
}
void captureBlob (juce::AudioProcessor& wrapper, juce::String& blob, juce::String* error, bool* incomplete = nullptr)
{
    auto* processor = unwrapAvailable (&wrapper);
    if (processor == nullptr)
    {
        if (error) *error = "A loaded plug-in is unavailable.";
        if (incomplete) *incomplete = true;
        return;
    }
    juce::MemoryBlock state;
    auto* worker = dynamic_cast<PluginWorkerBoundary*> (processor);
    if (error && worker)
    {
        juce::String workerError;
        if (! worker->readFreshState (state, workerError))
        {
            *error = processor->getName() + ": " + workerError;
            return;
        }
    }
    else
    {
        wrapper.getStateInformation (state);
        if (! unwrapAvailable (&wrapper))
        {
            if (error) *error = "A plug-in failed to return its state.";
            if (incomplete) *incomplete = true;
            return;
        }
    }
    if (incomplete && worker && worker->lastStateReadUsedCache())
        *incomplete = true;
    blob = juce::Base64::toBase64 (state.getData(), state.getSize());
}
} // namespace

InstrumentRackHost::InstrumentRackHost()
{
    model = Performance::create();
    midiInNode   = graph.addNode (std::make_unique<IOProcessor> (IOProcessor::midiInputNode));
    audioInNode  = graph.addNode (std::make_unique<IOProcessor> (IOProcessor::audioInputNode));
    audioOutNode = graph.addNode (std::make_unique<IOProcessor> (IOProcessor::audioOutputNode));

    // The engine sits between the MIDI input and every part, so the graph's own ordering
    // makes "the engine has already run" a structural fact rather than a convention.
    engineNode = graph.addNode (std::make_unique<PerformanceEngineProcessor> (engine, layerRouter));
    graph.addConnection ({ { midiInNode->nodeID, midiChannel },
                           { engineNode->nodeID, midiChannel } });

    // The Performance fader sits at the very end of the main pair, after the master chain:
    // it is the product's level, not another insert, so nothing on the master bus can be
    // driven by it and it cannot be bypassed by an effect that is.
    masterGainNode = graph.addNode (std::make_unique<GainPanProcessor> (true, &soundcheckMeter,false,true));

    // The audition preview. It exists from the start and is silent until something is played
    // through it, so no rewiring is needed to begin previewing — which matters, because the
    // whole point is that a click makes a sound now rather than after a graph rebuild.
    for (auto& stage : outputStages)
    {
        auto limiter = std::make_unique<GainPanProcessor> (true);
        limiter->enableOutputLimiter();
        stage = graph.addNode (std::move (limiter));
    }
    identOutputNode = graph.addNode (std::make_unique<AuditionPlayer>());
    listenTap = graph.addNode (std::make_unique<GainPanProcessor>());
    monitorMix = graph.addNode (std::make_unique<GainPanProcessor>());
    backingNode = graph.addNode (std::make_unique<BackingFilePlayer> (engine));
    graph.addConnection ({ { engineNode->nodeID, midiChannel }, { backingNode->nodeID, midiChannel } });
    practiceClickNode = graph.addNode (std::make_unique<AuditionPlayer>());
    auditionNode = graph.addNode (std::make_unique<AuditionPlayer>());
}

void InstrumentRackHost::stopFeedbackCapture()
{
    if (auto* tap = feedbackTap ("@master")) tap->listen (false);
    for (const auto& entry : returnLevelNodes)
        if (auto* tap = static_cast<GainPanProcessor*> (entry.second->getProcessor())->feedbackTap())
            tap->listen (false);
}

FeedbackTap* InstrumentRackHost::feedbackTap (const juce::String& target) const
{
    if (target=="@master") return static_cast<GainPanProcessor*>(masterGainNode->getProcessor())->feedbackTap();
    const auto* mix=model.findReturn(target);
    const auto found=returnLevelNodes.find(target);
    if (!mix || mix->outputPair<=0 || found==returnLevelNodes.end() || physicalOutputPair(mix->outputPair)<0
        || physicalOutputPair(mix->outputPair)==physicalOutputPair(0)
        || 2*physicalOutputPair(mix->outputPair)+1 >= graph.getTotalNumOutputChannels()) return nullptr;
    return static_cast<GainPanProcessor*>(found->second->getProcessor())->feedbackTap();
}

int InstrumentRackHost::feedbackNotch (const juce::String& target) const
{
    if (target=="@master") return model.masterNotchHz;
    const auto* mix=model.findReturn(target);
    return mix ? mix->feedbackNotchHz : 0;
}

bool InstrumentRackHost::setFeedbackNotch (const juce::String& target,int hz)
{
    auto* tap=feedbackTap(target);
    if (!tap || (hz != 0 && ! FeedbackTap::supportsNotch (hz, currentSampleRate))) return false;
    if (target=="@master") model.masterNotchHz=hz;
    else model.findReturn(target)->feedbackNotchHz=hz;
    tap->setNotch(hz);
    return true;
}

bool InstrumentRackHost::beginTalkback (int input, const juce::String& returnId)
{
    const auto* ret = model.findReturn (returnId);
    if (!prepared || !ret || ret->outputPair <= 0) return false;
    const int pair = physicalOutputPair (ret->outputPair);
    if (input < 0 || input >= graph.getTotalNumInputChannels() || pair < 0
        || pair == physicalOutputPair (0) || 2*pair+1 >= graph.getTotalNumOutputChannels()) return false;
    talkInput = input;
    talkPair = pair;
    talkReturn = returnId;
    rewireAudio();
    return true;
}

void InstrumentRackHost::endTalkback()
{
    if (talkReturn.isEmpty()) return;
    talkReturn.clear();
    rewireAudio();
}

void InstrumentRackHost::setListenPair (int pair,bool external)
{
    const auto next = pair >= 1 && pair <= 7 ? pair : -1;
    if (listenPair == next && externalListen==external) return;
    externalListen=external;
    static_cast<GainPanProcessor*>(listenTap->getProcessor())->sendExternalListen.store(external);
    listenIds.clear();
    listenPair = next;
    rewireAudio();
}

bool InstrumentRackHost::listenTo (const juce::String& strip, bool on)
{
    if (strip.isNotEmpty() && ((!externalListen && (listenPair < 1 || listenPair == physicalOutputPair(0))) || (strip != "@master" && ! model.findPart (strip)
        && ! model.findBus (strip) && ! model.findReturn (strip)))) return false;
    if (strip.isEmpty()) listenIds.clear();
    else if (on) listenIds.addIfNotAlreadyThere(strip);
    else listenIds.removeString(strip);
    rewireAudio();
    return true;
}

void InstrumentRackHost::setPracticeClickPair (int pair)
{
    const int next = pair >= 1 && pair < 8 ? pair : -1;
    if (practiceClickPair == next) return;
    static_cast<AuditionPlayer*> (practiceClickNode->getProcessor())->stop();
    practiceClickPair = next;
    rewireAudio();
}

void InstrumentRackHost::practiceClick (bool accent)
{
    if (practiceClickPair < 1 || practiceClickPair == physicalOutputPair(0) || graph.getTotalNumOutputChannels() < (practiceClickPair + 1) * 2)
        return;
    constexpr int samples = 640;
    juce::AudioBuffer<float> clip (1, samples);
    for (int i = 0; i < samples; ++i)
    {
        const double time = i / 32000.0;
        clip.setSample (0, i, (float) (0.18 * std::exp (-time * 240)
            * std::sin (time * juce::MathConstants<double>::twoPi * (accent ? 1500.0 : 1050.0))));
    }
    static_cast<AuditionPlayer*> (practiceClickNode->getProcessor())->start (std::move (clip), 32000);
}

AuditionPlayer& InstrumentRackHost::getAuditionPlayer() const
{
    return *static_cast<AuditionPlayer*> (auditionNode->getProcessor());
}

void InstrumentRackHost::setAuditionTarget (const juce::String& partId)
{
    if (auditionPartId == partId)
        return;
    auditionPartId = partId;
    rewireAudio();
}

InstrumentRackHost::~InstrumentRackHost() = default;

juce::Array<InstrumentRackHost::MeterReading> InstrumentRackHost::drainMeters()
{
    juce::Array<MeterReading> readings;
    const auto append = [&readings] (const juce::String& id, GainPanProcessor* processor)
    {
        if (processor == nullptr) return;
        const auto peak = processor->drainMeter();
        readings.add ({ id, peak.left, peak.right, processor->drainReductionDb() });
    };
    for (const auto& part : model.parts)
        if (auto* lp = findLive (part.partId))
        {
            append (part.partId, lp->gain);
            for (const auto& [returnId,node] : lp->sendNodes)
                if (const auto* r = model.findReturn (returnId); r && r->outputPair > 0)
                    append ("@send:" + part.partId + "/" + returnId,static_cast<GainPanProcessor*>(node->getProcessor()));
            if (lp->inputTrimNode != nullptr)
                append ("@input:" + part.partId, static_cast<GainPanProcessor*> (lp->inputTrimNode->getProcessor()));
        }
    for (const auto& [id, node] : busLevelNodes)
        append (id, static_cast<GainPanProcessor*> (node->getProcessor()));
    for (const auto& [id, node] : returnLevelNodes)
        append (id, static_cast<GainPanProcessor*> (node->getProcessor()));
    if (masterGainNode != nullptr)
        append ("@master", static_cast<GainPanProcessor*> (masterGainNode->getProcessor()));
    for (int i=0; i<juce::jmin (8,graph.getTotalNumOutputChannels()/2); ++i)
        append ("@output:" + juce::String (i), static_cast<GainPanProcessor*> (outputStages[(size_t)i]->getProcessor()));
    return readings;
}

void InstrumentRackHost::prepare (double sampleRate, int blockSize, int numInputChannels)
{
    talkReturn.clear();
    currentSampleRate = sampleRate;
    currentBlockSize = blockSize;
    graph.setPlayConfigDetails (juce::jmax (0, numInputChannels),
                                juce::jlimit (2, 16, 2 * requiredOutputPairs()), sampleRate, blockSize);
    graph.prepareToPlay (sampleRate, blockSize);
    engine.prepare (sampleRate, blockSize, perf::PerformanceEngine::maxParts);
    layerRouter.prepare (blockSize);
    prepared = true;

    // The input IO node only knows its channels once prepared, and a hardware part's return
    // wires against those channels — so the wiring is rebuilt on every prepare rather than
    // trusted to predate it.
    rewireAudio();
}

void InstrumentRackHost::release()
{
    clearSongTail();
    endTalkback();
    graph.releaseResources();
    prepared = false;
}

juce::String InstrumentRackHost::addPart()
{
    const auto partId = model.addPart();
    createLiveNodes (*model.findPart (partId));
    applyMixerState();
    syncEngineBindings();
    return partId;
}

juce::String InstrumentRackHost::addLiveInput()
{
    const auto id = model.addPart();
    auto& part = *model.findPart (id);
    part.liveInput = true;
    part.audioReturnChannel = 0;
    part.audioReturnStereo = false;
    part.mute = true;
    part.midiChain.clear();
    createLiveNodes (part);
    applyMixerState();
    syncEngineBindings();
    return id;
}

bool InstrumentRackHost::bindInputConnection (const juce::String& id, const juce::String& name, int channel)
{
    auto* part = model.findPart (id);
    if (!part || (!part->liveInput && !part->hardware) || name.trim().isEmpty() || name.length() > 96
        || channel < -1 || channel + (part->audioReturnStereo ? 1 : 0) > 63) return false;
    if (part->inputConnection == name && part->audioReturnChannel == channel) return true;
    part->inputConnection = name;
    part->audioReturnChannel = channel;
    rewireAudio();
    return true;
}

InputPerformanceTools* InstrumentRackHost::inputTools(const juce::String& id) const
{
    const auto* part=findLive(id);
    if(!part || !part->inputTrimNode) return nullptr;
    return static_cast<GainPanProcessor*>(part->inputTrimNode->getProcessor())->inputTools.get();
}

bool InstrumentRackHost::configureLiveInput (const juce::String& id, int channel, bool stereo, float trimDb)
{
    auto* part = model.findPart (id);
    if (part == nullptr || ! part->liveInput || channel < (part->inputConnection.isEmpty() ? 0 : -1) || channel > (stereo ? 62 : 63)
        || ! std::isfinite (trimDb) || trimDb < -24.0f || trimDb > 24.0f)
        return false;
    const bool reroute = part->audioReturnChannel != channel || part->audioReturnStereo != stereo;
    part->audioReturnChannel = channel;
    part->audioReturnStereo = stereo;
    part->inputTrimDb = trimDb;
    if (auto* lp = findLive (id); lp != nullptr && lp->inputTrimNode != nullptr)
        static_cast<GainPanProcessor*> (lp->inputTrimNode->getProcessor())
            ->setVolumePan (juce::Decibels::decibelsToGain (trimDb), 0.0f, true);
    if (reroute) rewireAudio();
    return true;
}

bool InstrumentRackHost::setInputChannelStrip (const juce::String& id, const juce::var& settings)
{
    auto* part = model.findPart (id);
    auto* lp = findLive (id);
    if (! part || ! lp || ! lp->inputTrimNode) return false;
    const auto trim = settings.getProperty ("trimDb", part->inputTrimDb);
    const double db = trim;
    if ((! trim.isInt() && ! trim.isDouble() && ! trim.isInt64()) || ! std::isfinite (db) || db < -24 || db > 24
        || ! part->channelStrip.update (settings)) return false;
    if (part->inputTrimDb != (float)db)
        configureLiveInput (id, part->audioReturnChannel, part->audioReturnStereo, (float)db);
    static_cast<GainPanProcessor*> (lp->inputTrimNode->getProcessor())->setChannelStrip (part->channelStrip);
    return true;
}

juce::String InstrumentRackHost::duplicatePart (RackPart copy)
{
    const auto index = model.indexOfPart (copy.partId);
    if (index < 0) return {};
    copy.partId = juce::Uuid().toDashedString();
    copy.editorOpen = false;
    copy.profileControlValues = copy.profileControlValues.clone();
    for (auto& insert : copy.effects) insert.effectId = juce::Uuid().toDashedString();
    for (auto& module : copy.midiChain) module.slotId = juce::Uuid().toDashedString();
    model.parts.insert (index + 1, copy);
    createLiveNodes (copy);
    applyMixerState();
    syncEngineBindings();
    return copy.partId;
}

int InstrumentRackHost::partIndexFor (const juce::String& partId) const
{
    const auto index = model.indexOfPart (partId);
    return index < perf::PerformanceEngine::maxParts ? index : -1;
}

void InstrumentRackHost::syncEngineBindings()
{
    // Slots follow document order, so reordering the rack re-binds rather than reassigning
    // identities — the same rule movePart has always kept for nodes and state.
    for (int i = 0; i < model.parts.size(); ++i)
    {
        const auto& part = model.parts.getReference (i);
        if (auto* lp = findLive (part.partId))
        {
            lp->filter->setEngine (&engine, i < perf::PerformanceEngine::maxParts ? i : -1);
            lp->filter->setLayerRouter (&layerRouter,
                                        i < LayerRouter::maxParts ? i : -1);
            lp->gain->setLayerRouter (&layerRouter,
                                      i < LayerRouter::maxParts ? i : -1);
            lp->filter->setMidiChain (perf::withSongKey (part.midiChain, part.keyScale, part.keyRoot));
        }
    }
    refreshLayerRouting();
}

void InstrumentRackHost::refreshLayerRouting()
{
    LayerRouter::Configuration config;

    for (const auto& stored : model.layerGroups)
    {
        if (! stored.enabled || config.groupCount >= LayerRouter::maxGroups)
            continue;

        LayerRouter::Group group;
        group.allocation = stored.allocation == "roundRobin" ? LayerRouter::Allocation::roundRobin
                         : stored.allocation == "leastBusy"  ? LayerRouter::Allocation::leastBusy
                                                               : LayerRouter::Allocation::all;
        group.source = stored.source == "key"        ? LayerRouter::Source::key
                     : stored.source == "cc"         ? LayerRouter::Source::cc
                     : stored.source == "expression" ? LayerRouter::Source::expression
                     : stored.source == "macro"      ? LayerRouter::Source::macro
                                                       : LayerRouter::Source::velocity;
        group.controller = juce::jlimit (0, 127, stored.controller);
        group.macroKey = LayerRouter::macroKeyFor (stored.macroId);
        if (group.source == LayerRouter::Source::macro)
            if (const auto* macro = model.findMacro (stored.macroId))
                group.initialSourceValue = macro->value;

        for (const auto& storedMember : stored.members)
        {
            if (group.memberCount >= LayerRouter::maxMembers)
                break;
            const auto* part = model.findPart (storedMember.partId);
            const auto partIndex = model.indexOfPart (storedMember.partId);
            if (part == nullptr || part->midiSourcePartId.isNotEmpty()
                || ! juce::isPositiveAndBelow (partIndex, LayerRouter::maxParts))
                continue;

            auto& member = group.members[(size_t) group.memberCount++];
            member.partIndex = partIndex;
            member.minimum = juce::jlimit (0.0f, 1.0f, storedMember.minimum);
            member.maximum = juce::jlimit (member.minimum, 1.0f, storedMember.maximum);
            member.crossfade = juce::jlimit (0.0f, 0.5f, storedMember.crossfade);
        }

        if (group.memberCount < 2)
            continue;
        for (int member = 0; member < group.memberCount; ++member)
            config.routed[(size_t) group.members[(size_t) member].partIndex] = true;
        config.groups[(size_t) config.groupCount++] = std::move (group);
    }

    // Changing the destination set while a chord is down must not strand its old voices.
    // An identical snapshot is common here (loading an instrument, changing a MIDI source,
    // removing an ungrouped part) and must not silence unrelated held notes.
    if (layerRouter.setConfiguration (std::move (config)))
    {
        engine.panic();
        for (auto& [partId, lp] : live)
        {
            juce::ignoreUnused (partId);
            lp.filter->requestPanic();
        }
    }
}

void InstrumentRackHost::setLayerMacroValue (const juce::String& macroId, float value)
{
    layerRouter.setMacroSourceValue (macroId, value);
}

void InstrumentRackHost::previewMidiModule(const juce::String& partId,const juce::String& type)
{
    for (const auto& part : model.parts)
        if (auto* live = findLive(part.partId))
        {
            juce::Array<perf::MidiSlot> slots;
            if (part.partId == partId && !part.liveInput && !type.isEmpty()
                && part.midiChain.size()<perf::MidiInsertRack::maxSlots && perf::MidiSlot::types().contains(type))
            {
                auto slot = perf::MidiSlot::audition(type,"preview");
                slot.fx.scaleRoot = part.midiFx.scaleRoot;
                slot.fx.scaleType = part.midiFx.scaleType;
                slots.add(std::move(slot));
                slots = perf::withSongKey(std::move(slots),part.keyScale,part.keyRoot);
            }
            live->filter->previewModule(slots);
        }
}

bool InstrumentRackHost::setPartMidiChain (const juce::String& partId,
                                           juce::Array<perf::MidiSlot> chain, bool commitAudition)
{
    auto* part = model.findPart (partId);
    auto* lp = findLive (partId);
    if (part == nullptr || part->liveInput || lp == nullptr)
        return false;

    while (chain.size() > perf::MidiInsertRack::maxSlots)
        chain.removeLast();

    part->midiChain = std::move (chain);
    lp->filter->setMidiChain (perf::withSongKey (part->midiChain, part->keyScale, part->keyRoot),commitAudition);
    return true;
}

bool InstrumentRackHost::setPartKey (const juce::String& partId, int root, const juce::String& scale)
{
    auto* part = model.findPart (partId);
    if (part == nullptr)
        return false;
    part->keyRoot = juce::jlimit (0, 11, root);
    part->keyScale = scale;
    if (auto* lp = findLive (partId))
        lp->filter->setMidiChain (perf::withSongKey (part->midiChain, part->keyScale, part->keyRoot));
    return true;
}

// The two legacy setters stay, and they are not deprecation theatre: the control pages,
// MIDI learn and every existing caller address "the part's arp" and "the part's note
// shaping", which in a chain means the first slot of that family. They write there, minting
// the slot when a chain does not carry one yet.
bool InstrumentRackHost::setPartMidiFx (const juce::String& partId,
                                        const perf::MidiFxSettings& settings)
{
    auto* part = model.findPart (partId);
    if (part == nullptr)
        return false;

    part->midiFx = settings;

    auto chain = part->midiChain;
    int target = -1;
    for (int i = 0; i < chain.size(); ++i)
        if (! chain.getReference (i).usesArpEngine())
        {
            target = i;
            break;
        }

    if (target < 0)
    {
        chain.insert (0, perf::MidiSlot::create ("fx", juce::Uuid().toDashedString()));
        target = 0;
    }
    chain.getReference (target).fx = settings;

    // The arp always took its scale from this block, so the mirror keeps that true: a scale
    // chosen here still folds the arpeggio, chain or no chain.
    for (auto& slot : chain)
        if (slot.usesArpEngine())
        {
            slot.fx.scaleType = settings.scaleType;
            slot.fx.scaleRoot = settings.scaleRoot;
        }

    return setPartMidiChain (partId, std::move (chain));
}

perf::ArpEngine::WalkSnapshot InstrumentRackHost::arpWalk (const juce::String& partId, const juce::String& slotId) const
{
    const auto* lp = findLive (partId);
    return lp ? lp->filter->getMidiInserts().arpWalk (slotId) : perf::ArpEngine::WalkSnapshot {};
}

int InstrumentRackHost::arpLiveStep (const juce::String& partId, const juce::String& slotId) const
{
    const auto* lp = findLive (partId);
    return lp != nullptr ? lp->filter->getMidiInserts().arpPatternStep(slotId) : -1;
}

std::array<std::uint64_t, 2> InstrumentRackHost::arpLiveNotes (const juce::String& partId, const juce::String& slotId) const
{
    const auto* lp = findLive (partId);
    return lp != nullptr ? lp->filter->getMidiInserts().arpNotes(slotId) : std::array<std::uint64_t, 2> {};
}

void InstrumentRackHost::selectArticulation (const juce::String& part, const juce::String& slot, const juce::String& entry)
{
    if (auto* lp = findLive (part))
        lp->filter->getArticulations().requestSelection (perf::ArticulationManagerEngine::identityOf (slot, entry));
}

perf::MidiModuleTrace::Snapshot InstrumentRackHost::moduleTrace (const juce::String& part, const juce::String& slot) const
{
    const auto* lp = findLive (part);
    return lp ? lp->filter->getMidiInserts().trace (slot, lp->filter->getSampleRate()) : perf::MidiModuleTrace::Snapshot {};
}

int InstrumentRackHost::lastModuleResponse (const juce::String& part, const juce::String& slot, bool expression) const
{
    const auto* lp = findLive (part);
    return lp ? lp->filter->getMidiInserts().lastResponse (slot, expression) : -1;
}

bool InstrumentRackHost::isArticulationSelected (const juce::String& part, const juce::String& slot,
                                                const juce::String& entry) const
{
    const auto* lp = findLive (part);
    return lp && lp->filter->getArticulations().selected (perf::ArticulationManagerEngine::identityOf (slot, entry));
}

bool InstrumentRackHost::triggerChordPad (const juce::String& partId, const juce::String& slotId,
                                          int pad, int velocity)
{
    auto* lp = findLive (partId);
    return lp != nullptr && lp->filter->getMidiInserts().triggerChordPad (slotId, pad, velocity);
}

bool InstrumentRackHost::moveChordProgression (const juce::String& partId, const juce::String& slotId,
                                               int value, bool absolute)
{
    auto* lp = findLive (partId);
    return lp != nullptr && lp->filter->getMidiInserts().moveChordProgression (slotId, value, absolute);
}

perf::MidiInsertRack::ChordsLive InstrumentRackHost::chordsLive (const juce::String& partId,
                                                                const juce::String& slotId) const
{
    const auto* lp = findLive (partId);
    return lp != nullptr ? lp->filter->getMidiInserts().chordsLive (slotId)
                         : perf::MidiInsertRack::ChordsLive {};
}

int InstrumentRackHost::moduleActivity (const juce::String& partId,
                                        std::array<perf::MidiInsertRack::ModuleActivity, perf::MidiInsertRack::maxSlots>& out) const
{
    const auto* lp = findLive (partId);
    return lp != nullptr ? lp->filter->getMidiInserts().moduleActivity (out) : 0;
}

bool InstrumentRackHost::setSlotAmount (const juce::String& partId, const juce::String& slotId, float amount)
{
    auto* part = model.findPart (partId);
    if (part == nullptr)
        return false;
    auto chain = part->midiChain;
    for (auto& slot : chain)
        if (slot.slotId == slotId)
        {
            slot.amount = juce::jlimit (0.0f, 1.0f, amount);
            return setPartMidiChain (partId, std::move (chain));
        }
    return false;
}

bool InstrumentRackHost::setPartArp (const juce::String& partId, const perf::ArpSettings& settings)
{
    auto* part = model.findPart (partId);
    if (part == nullptr)
        return false;

    part->arp = settings;

    auto chain = part->midiChain;
    int target = -1;
    for (int i = 0; i < chain.size(); ++i)
        if (chain.getReference (i).usesArpEngine())
        {
            target = i;
            break;
        }

    if (target < 0)
    {
        auto minted = perf::MidiSlot::create ("arp", juce::Uuid().toDashedString());
        minted.fx.scaleType = part->midiFx.scaleType;
        minted.fx.scaleRoot = part->midiFx.scaleRoot;
        chain.add (std::move (minted));
        target = chain.size() - 1;
    }
    chain.getReference (target).arp = settings;
    if (chain.getReference (target).type == "sequencer")
        chain.getReference (target).arp.mode = perf::ArpSettings::Mode::pattern;

    return setPartMidiChain (partId, std::move (chain));
}

juce::Array<EffectSlot>* InstrumentRackHost::chainFor (const juce::String& chainId)
{
    if (chainId == masterChainId)
        return &model.masterEffects;
    if (auto* part = model.findPart (chainId))
        return &part->effects;
    if (auto* ret = model.findReturn (chainId))
        return &ret->effects;
    if (auto* bus = model.findBus (chainId))
        return &bus->effects;
    return nullptr;
}

juce::String InstrumentRackHost::addEffectSlot (const juce::String& chainId)
{
    auto* chain = chainFor (chainId);
    if (chain == nullptr)
        return {};

    EffectSlot slot;
    slot.effectId = juce::Uuid().toDashedString();
    const auto effectId = slot.effectId;
    chain->add (std::move (slot));
    return effectId;
}

void InstrumentRackHost::destroyEffectNode (const juce::String& effectId)
{
    if (const auto it = liveEffects.find (effectId); it != liveEffects.end())
    {
        if (it->second.node != nullptr)
        {
            if (onInstrumentWillBeRemoved != nullptr)
                onInstrumentWillBeRemoved (effectId, *unwrap (it->second.node->getProcessor()));
            graph.removeNode (it->second.node->nodeID);
        }
        liveEffects.erase (it);
    }
}

juce::String InstrumentRackHost::transferEffectSlot (const juce::String& id, const juce::String& destination, bool copy)
{
    juce::String owner;
    const auto* slot = model.findEffect (id, &owner);
    auto* target = chainFor (destination);
    if (slot == nullptr || target == nullptr || (! copy && owner == destination)) return {};
    auto transferred = *slot;
    if (!model.findPart (destination)) transferred.laneB = false;
    if (copy)
    {
        if (getEffect (id) != nullptr)
        {
            auto blob = captureTargetBlob (id);
            if (! blob) return {};
            transferred.stateBlobBase64 = std::move (*blob);
        }
        transferred.effectId = juce::Uuid().toDashedString();
    }
    else chainFor (owner)->removeIf ([&] (const EffectSlot& effect) { return effect.effectId == id; });
    target->add (transferred);
    rewireAudio();
    return transferred.effectId;
}

bool InstrumentRackHost::removeEffectSlot (const juce::String& effectId)
{
    juce::String chainId;
    if (model.findEffect (effectId, &chainId) == nullptr)
        return false;

    destroyEffectNode (effectId);

    auto& chain = *chainFor (chainId);
    for (int i = 0; i < chain.size(); ++i)
        if (chain.getReference (i).effectId == effectId)
        {
            chain.remove (i);
            break;
        }

    rewireAudio();
    return true;
}

bool InstrumentRackHost::moveEffectSlot (const juce::String& effectId, int newIndex)
{
    juce::String chainId;
    if (model.findEffect (effectId, &chainId) == nullptr)
        return false;

    auto& chain = *chainFor (chainId);
    for (int i = 0; i < chain.size(); ++i)
        if (chain.getReference (i).effectId == effectId)
        {
            chain.move (i, juce::jlimit (0, chain.size() - 1, newIndex));
            break;
        }

    rewireAudio();
    return true;
}

bool InstrumentRackHost::setCanvasPosition (const juce::String& nodeId, int x, int y)
{
    const auto isNode = nodeId == "@master"
                          || model.findPart (nodeId) != nullptr
                          || model.findBus (nodeId) != nullptr
                          || model.findReturn (nodeId) != nullptr;
    if (! isNode)
        return false;

    const auto clampedX = juce::jlimit (0, 100000, x);
    const auto clampedY = juce::jlimit (0, 100000, y);

    for (auto& position : model.canvasPositions)
        if (position.nodeId == nodeId)
        {
            position.x = clampedX;
            position.y = clampedY;
            return true;
        }

    model.canvasPositions.add ({ nodeId, clampedX, clampedY });
    return true;
}

void InstrumentRackHost::clearCanvasPositions()
{
    model.canvasPositions.clear();
}

void InstrumentRackHost::setMasterEq (const juce::var& value)
{
    model.masterEq.update (value);
    if (masterGainNode != nullptr)
        static_cast<GainPanProcessor*> (masterGainNode->getProcessor())->setMasterEq (model.masterEq);
}

bool InstrumentRackHost::setMasterLevel (float level)
{
    model.masterLevel = juce::jlimit (0.0f, 2.0f, level);
    if (masterGainNode != nullptr)
        static_cast<GainPanProcessor*> (masterGainNode->getProcessor())
            ->setVolumePan (model.masterLevel, 0.0f, true);
    return true;
}

int InstrumentRackHost::physicalOutputPair (int slot) const
{
    if (slot < 0 || slot >= model.outputPairs) return -1;
    if (model.outputNames[(size_t)slot].isEmpty()) return slot;
    const int physical = physicalOutputs[(size_t)slot];
    return slot == 0 && physical < 0 ? 0 : physical;
}

int InstrumentRackHost::requiredOutputPairs() const
{
    int count = juce::jmax (1, practiceClickPair+1, listenPair+1);
    for (int slot=0;slot<model.outputPairs;++slot)
        count = juce::jmax (count,physicalOutputPair(slot)+1);
    return count;
}

bool InstrumentRackHost::bindOutputConnection (int slot, const juce::String& name, int physical)
{
    if (slot < 0 || slot >= model.outputPairs || name.isEmpty() || name.length()>96
        || physical < -1 || physical > 7) return false;
    if (model.outputNames[(size_t)slot] == name && physicalOutputs[(size_t)slot]==physical) return true;
    model.outputNames[(size_t)slot]=name;
    physicalOutputs[(size_t)slot]=physical;
    rewireAudio();
    return true;
}

void InstrumentRackHost::clearOutputIdent()
{
    if (identPair<0) return;
    identPair=-1;
    static_cast<AuditionPlayer*> (identOutputNode->getProcessor())->stop(0);
    rewireAudio();
}

bool InstrumentRackHost::identifyOutput (int physical)
{
    if (physical < 0 || physical >= graph.getTotalNumOutputChannels()/2 || physical > 7) return false;
    auto* player = static_cast<AuditionPlayer*> (identOutputNode->getProcessor());
    if (identPair != physical)
    {
        identPair=physical;
        rewireAudio();
    }
    constexpr int samples=12000, rate=32000;
    juce::AudioBuffer<float> clip (1,samples);
    for (int i=0;i<samples;++i)
    {
        const auto envelope = juce::jmin (1.0,i/320.0,(samples-1-i)/960.0);
        clip.setSample (0,i,(float)(0.032 * envelope * std::sin (juce::MathConstants<double>::twoPi * 660 * i/rate)));
    }
    player->start (std::move (clip),rate);
    return true;
}

void InstrumentRackHost::setStandbyOutputs(bool muted)
{
    static_cast<GainPanProcessor*>(listenTap->getProcessor())->setStandby(muted);
    for(auto& stage:outputStages)
        static_cast<GainPanProcessor*>(stage->getProcessor())->setStandby(muted);
}

bool InstrumentRackHost::setOutputLevel (int pair, float level)
{
    if (pair < 0 || pair >= 8 || !std::isfinite (level)) return false;
    const auto trim = juce::jlimit (0.0f, 2.0f, level);
    model.outputLevels[(size_t)pair] = trim;
    static_cast<GainPanProcessor*> (outputStages[(size_t)pair]->getProcessor())->setVolumePan (trim, 0, true);
    return true;
}

bool InstrumentRackHost::setOutputPairs (int pairs)
{
    model.outputPairs = juce::jlimit (1, 8, pairs);
    rewireAudio();
    return true;
}

bool InstrumentRackHost::setPartOutputPair (const juce::String& partId, int pair)
{
    auto* part = model.findPart (partId);
    if (part == nullptr)
        return false;

    part->outputPair = juce::jlimit (0, model.outputPairs - 1, pair);
    rewireAudio();
    return true;
}

double InstrumentRackHost::tailLengthSeconds() const
{
    // The longest tail anything in the rack claims: a DAW bounce has to keep rendering that
    // long after the last note or it truncates the reverb it can hear.
    double longest = 0.0;

    for (const auto& [partId, lp] : live)
    {
        juce::ignoreUnused (partId);
        if (lp.instrumentNode != nullptr)
            longest = juce::jmax (longest, lp.instrumentNode->getProcessor()->getTailLengthSeconds());
    }

    for (const auto& [effectId, effect] : liveEffects)
    {
        juce::ignoreUnused (effectId);
        if (effect.node != nullptr)
            longest = juce::jmax (longest, effect.node->getProcessor()->getTailLengthSeconds());
    }

    return longest;
}

bool InstrumentRackHost::setEffectFailSilent (const juce::String& effectId, bool silent)
{
    auto* slot = model.findEffect (effectId);
    if (slot == nullptr) return false;
    slot->failSilent = silent;
    const auto it = liveEffects.find (effectId);
    if (it != liveEffects.end() && it->second.node != nullptr)
        static_cast<GuardedPluginProcessor*> (it->second.node->getProcessor())->setFailSilent (silent);
    else
        rewireAudio();
    return true;
}

juce::var InstrumentRackHost::effectMeasurement(const juce::String& id) const
{
    if (const auto it=liveEffects.find(id);it!=liveEffects.end() && it->second.node)
        if (auto* tap=static_cast<GuardedPluginProcessor*>(it->second.node->getProcessor())->analysis.get())
            return tap->reading();
    return {};
}

juce::var InstrumentRackHost::effectMeasurements() const
{
    auto* result = new juce::DynamicObject();
    for (const auto& [id,live] : liveEffects)
        if (const auto reading=effectMeasurement(id);reading.isObject()) result->setProperty(id,reading);
    return juce::var(result);
}

bool InstrumentRackHost::setPartDucking (const juce::String& id, const juce::String& source, float depthDb)
{
    auto* part = model.findPart (id);
    if (!part || source == id || !std::isfinite (depthDb) || (source.isNotEmpty() && !model.findPart (source)))
        return false;
    const bool changed = source != part->duckSourcePartId;
    part->duckSourcePartId = source;
    part->duckDepthDb = juce::jlimit (0.f, 36.f, depthDb);
    if (changed) rewireAudio();
    else if (auto* lp = findLive (id); lp && lp->ducker)
        static_cast<PartDucker*>(lp->ducker->getProcessor())->setDepth (part->duckDepthDb);
    return true;
}

bool InstrumentRackHost::setInsertLane (const juce::String& id, bool laneB)
{
    juce::String owner;
    auto* slot = model.findEffect (id, &owner);
    if (!slot || !model.findPart (owner)) return false;
    if (slot->laneB != laneB)
    {
        slot->laneB = laneB;
        rewireAudio();
    }
    return true;
}

void InstrumentRackHost::setInsertBlend (const juce::String& id, float blend)
{
    auto* part = model.findPart (id);
    if (!part || !std::isfinite (blend)) return;
    part->insertBlend = juce::jlimit (0.f, 1.f, blend);
    if (auto* lp = findLive (id))
        for (int lane = 0; lane < 2; ++lane)
            if (auto* node = lp->laneOutputs[lane].get())
                static_cast<GainPanProcessor*>(node->getProcessor())->setVolumePan (
                    lane == 0 ? 1.f-part->insertBlend : part->insertBlend, 0.f, true);
}

bool InstrumentRackHost::setEffectMix (const juce::String& id, float wet)
{
    auto* slot = model.findEffect (id);
    if (!slot || !std::isfinite (wet)) return false;
    slot->mix = juce::jlimit (0.f, 1.f, wet);
    if (const auto it = liveEffects.find (id); it != liveEffects.end() && it->second.node)
        static_cast<GuardedPluginProcessor*> (it->second.node->getProcessor())->setWet (slot->mix);
    return true;
}

bool InstrumentRackHost::setEffectBypassed (const juce::String& effectId, bool bypassed)
{
    juce::String chainId;
    auto* slot = model.findEffect (effectId,&chainId);
    if (slot == nullptr)
        return false;

    slot->bypassed = bypassed;
    if (const auto it = liveEffects.find (effectId); it != liveEffects.end()
                                                     && it->second.node != nullptr)
        static_cast<GuardedPluginProcessor*>(it->second.node->getProcessor())->setEffectBypass(bypassed);
    const auto* owner=model.findPart(chainId);
    if (slot->failSilent || (owner && owner->liveInput)) rewireAudio();
    return true;
}

bool InstrumentRackHost::primeEffectSlot (const juce::String& effectId, const ClassInfo& info,
                                          const juce::String& stateBlobBase64)
{
    auto* slot = model.findEffect (effectId);
    if (slot == nullptr)
        return false;

    slot->pluginCeId       = info.ceId;
    slot->pluginModulePath = info.modulePath;
    slot->pluginName       = info.name;
    slot->pluginVendor     = info.vendor;
    slot->stateBlobBase64  = stateBlobBase64;
    return true;
}

int InstrumentRackHost::beginEffectLoad (const juce::String& effectId)
{
    if (model.findEffect (effectId) == nullptr)
        return 0;
    return ++liveEffects[effectId].loadGeneration;
}

bool InstrumentRackHost::commitEffectLoad (const juce::String& effectId, int generation,
                                           std::unique_ptr<juce::AudioProcessor> effect,
                                           const ClassInfo& info, bool statePrepared)
{
    auto* slot = model.findEffect (effectId);
    const auto it = liveEffects.find (effectId);
    if (slot == nullptr || it == liveEffects.end() || effect == nullptr)
        return false;
    if (generation == 0 || generation != it->second.loadGeneration)
        return false;

    auto guardedEffect = std::make_unique<GuardedPluginProcessor> (std::move (effect), true);
    guardedEffect->setFailSilent (slot->failSilent);
    guardedEffect->setWet (slot->mix);
    effect = std::move (guardedEffect);

    // Same restore rule as instruments: state only re-enters the same class identity.
    if (! statePrepared && info.ceId == slot->pluginCeId && slot->stateBlobBase64.isNotEmpty())
    {
        juce::MemoryOutputStream decoded;
        if (juce::Base64::convertFromBase64 (decoded, slot->stateBlobBase64))
            effect->setStateInformation (decoded.getData(), (int) decoded.getDataSize());
    }

    if (static_cast<GuardedPluginProcessor*> (effect.get())->isDisabled())
        return false;

    if (info.ceId != slot->pluginCeId)
        slot->stateBlobBase64 = {};

    if (it->second.node != nullptr)
    {
        if (onInstrumentWillBeRemoved != nullptr)
            onInstrumentWillBeRemoved (effectId, *unwrap (it->second.node->getProcessor()));
        graph.removeNode (it->second.node->nodeID);
    }

    static_cast<GuardedPluginProcessor*>(effect.get())->setEffectBypass(slot->bypassed,true);
    it->second.node = graph.addNode (std::move (effect));
    if (it->second.node == nullptr)
        return false;

    slot->pluginCeId       = info.ceId;
    slot->pluginModulePath = info.modulePath;
    slot->pluginName       = info.name;
    slot->pluginVendor     = info.vendor;

    rewireAudio();
    return true;
}

juce::AudioProcessor* InstrumentRackHost::getEffect (const juce::String& effectId) const
{
    const auto it = liveEffects.find (effectId);
    return it != liveEffects.end() && it->second.node != nullptr
             ? unwrapAvailable (it->second.node->getProcessor()) : nullptr;
}

bool InstrumentRackHost::effectHasProcessor (const juce::String& effectId) const
{
    return getEffect (effectId) != nullptr;
}

juce::Array<InstrumentRackHost::ProcessorFailure> InstrumentRackHost::takeProcessorFailures()
{
    juce::Array<ProcessorFailure> failures;
    bool generatorFailed=false;
    for (auto& [partId, livePart] : live)
        if (livePart.instrumentNode != nullptr)
            if (auto* guarded = dynamic_cast<GuardedPluginProcessor*> (
                    livePart.instrumentNode->getProcessor());
                guarded != nullptr && guarded->takeFailure())
            {
                const auto* part = model.findPart (partId);
                failures.add ({ partId, part != nullptr ? part->pluginName : juce::String(), false });
            }
    for (auto& [effectId, liveEffect] : liveEffects)
        if (liveEffect.node != nullptr)
            if (auto* guarded = dynamic_cast<GuardedPluginProcessor*> (liveEffect.node->getProcessor());
                guarded != nullptr && guarded->takeFailure())
            {
                generatorFailed |= std::any_of(live.begin(),live.end(),[&](const auto& part)
                    { return part.second.generatorId==liveEffect.node->nodeID.uid; });
                const auto* slot = model.findEffect (effectId);
                failures.add ({ effectId, slot != nullptr ? slot->pluginName : juce::String(), true });
            }
    if (generatorFailed) rewireAudio();
    return failures;
}

juce::String InstrumentRackHost::addBus (const juce::String& name)
{
    BusChain bus;
    bus.busId = juce::Uuid().toDashedString();
    bus.name = name;
    const auto busId = bus.busId;
    model.buses.add (std::move (bus));
    rewireAudio();
    return busId;
}

bool InstrumentRackHost::removeBus (const juce::String& busId)
{
    auto* bus = model.findBus (busId);
    if (bus == nullptr)
        return false;

    for (const auto& slot : juce::Array<EffectSlot> (bus->effects))
        destroyEffectNode (slot.effectId);

    for (int i = 0; i < model.buses.size(); ++i)
        if (model.buses.getReference (i).busId == busId)
        {
            model.buses.remove (i);
            break;
        }

    // Anything routed into a gone bus goes back to the master rather than to silence: a
    // removed group must never take its instruments off the desk with it.
    for (auto& part : model.parts)
        if (part.destinationBusId == busId)
            part.destinationBusId.clear();
    for (auto& owner:model.parts) for(auto& out:owner.extraOuts) if(out.destinationBusId==busId)out.destinationBusId.clear();
    for (auto& other : model.buses)
        if (other.destinationBusId == busId)
            other.destinationBusId.clear();

    rewireAudio();
    return true;
}

bool InstrumentRackHost::renameBus (const juce::String& busId, const juce::String& name)
{
    auto* bus = model.findBus (busId);
    if (bus == nullptr)
        return false;
    bus->name = name;
    return true;
}

bool InstrumentRackHost::setBusLevel (const juce::String& busId, float level)
{
    auto* bus = model.findBus (busId);
    if (bus == nullptr)
        return false;

    bus->level = juce::jlimit (0.0f, 2.0f, level);
    applyMixerState();
    return true;
}

bool InstrumentRackHost::setBusDestination (const juce::String& busId,
                                            const juce::String& destinationId)
{
    auto* bus = model.findBus (busId);
    if (bus == nullptr)
        return false;
    if (destinationId.isNotEmpty() && model.findBus (destinationId) == nullptr)
        return false;
    if (model.busRoutingWouldLoop (busId, destinationId))
        return false;

    bus->destinationBusId = destinationId;
    rewireAudio();
    return true;
}

bool InstrumentRackHost::setPartDestination (const juce::String& partId, const juce::String& busId)
{
    auto* part = model.findPart (partId);
    if (part == nullptr)
        return false;
    if (busId.isNotEmpty() && model.findBus (busId) == nullptr)
        return false;

    part->destinationBusId = busId;
    rewireAudio();
    return true;
}

juce::String InstrumentRackHost::addReturn (const juce::String& name)
{
    ReturnChain chain;
    chain.returnId = juce::Uuid().toDashedString();
    chain.name = name;
    const auto returnId = chain.returnId;
    model.returns.add (std::move (chain));
    rewireAudio();
    return returnId;
}

bool InstrumentRackHost::removeReturn (const juce::String& returnId)
{
    auto* chain = model.findReturn (returnId);
    if (chain == nullptr)
        return false;

    for (const auto& slot : juce::Array<EffectSlot> (chain->effects))
        destroyEffectNode (slot.effectId);

    for (int i = 0; i < model.returns.size(); ++i)
        if (model.returns.getReference (i).returnId == returnId)
        {
            model.returns.remove (i);
            break;
        }

    // Sends into a gone return are stranded, and stranded means dropped — the model never
    // keeps an address nothing can resolve.
    for (auto& part : model.parts)
        for (int i = part.sends.size(); --i >= 0;)
            if (part.sends.getReference (i).returnId == returnId)
                part.sends.remove (i);

    rewireAudio();
    return true;
}

bool InstrumentRackHost::renameReturn (const juce::String& returnId, const juce::String& name)
{
    if (auto* chain = model.findReturn (returnId))
    {
        chain->name = name;
        return true;
    }
    return false;
}

bool InstrumentRackHost::setReturnOutput (const juce::String& id, int pair)
{
    auto* chain = model.findReturn (id);
    if (! chain || pair < 0 || pair >= model.outputPairs) return false;
    chain->outputPair = pair;
    rewireAudio();
    return true;
}

bool InstrumentRackHost::setPreFaderSend (const juce::String& partId, const juce::String& id, bool pre)
{
    auto* part = model.findPart (partId);
    if (! part || ! model.findReturn (id)) return false;
    for (auto& send : part->sends)
        if (send.returnId == id)
        {
            if (send.preFader == pre) return true;
            send.preFader = pre;
            rewireAudio();
            return true;
        }
    part->sends.add ({ id, 0.0f, pre });
    rewireAudio();
    return true;
}

bool InstrumentRackHost::setReturnLevel (const juce::String& returnId, float level)
{
    auto* chain = model.findReturn (returnId);
    if (chain == nullptr)
        return false;

    chain->level = juce::jlimit (0.0f, 2.0f, level);
    applyMixerState();
    return true;
}

bool InstrumentRackHost::setMonitorPan (const juce::String& partId, const juce::String& returnId, float pan)
{
    const auto* ret = model.findReturn (returnId);
    if (!ret || ret->outputPair <= 0 || !std::isfinite (pan) || pan < -1 || pan > 1
        || !setPreFaderSend (partId,returnId,true)) return false;
    for (auto& send : model.findPart (partId)->sends)
        if (send.returnId == returnId)
        {
            send.pan = pan;
            return setSendLevel (partId,returnId,send.level);
        }
    return false;
}

bool InstrumentRackHost::setSendLevel (const juce::String& partId, const juce::String& returnId,
                                       float level)
{
    auto* part = model.findPart (partId);
    if (part == nullptr || model.findReturn (returnId) == nullptr)
        return false;

    PartSend* send = nullptr;
    for (auto& existing : part->sends)
        if (existing.returnId == returnId)
            send = &existing;

    if (send == nullptr)
    {
        part->sends.add ({ returnId, 0.0f });
        send = &part->sends.getReference (part->sends.size() - 1);
    }

    send->level = juce::jlimit (0.0f, 2.0f, level);

    // A send created just now needs its node and wire; an existing one only a new level.
    auto* lp = findLive (partId);
    if (lp != nullptr)
    {
        if (const auto it = lp->sendNodes.find (returnId); it != lp->sendNodes.end())
        {
            applyMixerState();
            return true;
        }
    }
    rewireAudio();
    return true;
}

bool InstrumentRackHost::splitKitOutputs(const juce::String& id)
{
    auto* part=model.findPart(id);
    auto* instrument=getInstrument(id);
    if(!part || !instrument || instrument->getTotalNumOutputChannels()<=2) return false;
    const int pairs=juce::jmin(16,(instrument->getTotalNumOutputChannels()+1)/2);
    auto ensureBus=[&](const juce::String& busId,const juce::String& name,const juce::String& parent){
        if(model.findBus(busId))return;
        BusChain bus;bus.busId=busId;bus.name=name;bus.destinationBusId=parent;model.buses.add(std::move(bus));
    };
    const auto group=id+"-kit-group";
    if(!model.findBus(group))
    {
        ensureBus(group,part->pluginName+" kit",part->destinationBusId);
        part->destinationBusId=group;
    }
    for(int i=1;i<pairs;++i)
    {
        const auto strip=id+"-kit-out-"+juce::String(i);
        ensureBus(strip,part->pluginName+" "+juce::String(2*i+1)+"/"+juce::String(2*i+2),group);
        auto found=std::find_if(part->extraOuts.begin(),part->extraOuts.end(),[&](const ExtraOut& x){return x.pairIndex==i;});
        if(found==part->extraOuts.end()) part->extraOuts.add({i,1.f,strip});
        else found->destinationBusId=strip;
    }
    rewireAudio();return true;
}

std::vector<std::pair<int,float>> InstrumentRackHost::readKitOutputs(const juce::String& part)
{
    std::vector<std::pair<int,float>> result;
    if(auto* livePart=findLive(part))
        for(const auto& [pair,node]:livePart->extraOutNodes)
        {
            auto peak=static_cast<GainPanProcessor*>(node->getProcessor())->drainMeter();
            result.emplace_back(pair,std::max(peak.left,peak.right));
        }
    return result;
}

bool InstrumentRackHost::setExtraOut (const juce::String& partId, int pairIndex, float gain,const juce::var& fields)
{
    auto* part = model.findPart (partId);
    if (part == nullptr || pairIndex < 1 || pairIndex > 15)
        return false;

    ExtraOut* extra = nullptr;
    for (auto& existing : part->extraOuts)
        if (existing.pairIndex == pairIndex)
            extra = &existing;

    const bool created = extra == nullptr;
    if (created)
    {
        part->extraOuts.add ({ pairIndex, 1.0f });
        extra = &part->extraOuts.getReference (part->extraOuts.size() - 1);
    }

    const auto previous=extra->sendReturn;
    extra->sendReturn=fields.getProperty("sendReturn",extra->sendReturn).toString();
    if(!model.findReturn(extra->sendReturn))extra->sendReturn.clear();
    extra->label=fields.getProperty("label",extra->label).toString().substring(0,80);
    if(fields.hasProperty("label") && extra->label.isNotEmpty())if(auto* bus=model.findBus(extra->destinationBusId))bus->name=extra->label;
    extra->pan=juce::jlimit(-1.f,1.f,(float)(double)fields.getProperty("pan",extra->pan));
    extra->sendLevel=juce::jlimit(0.f,2.f,(float)(double)fields.getProperty("sendLevel",extra->sendLevel));
    extra->gain = juce::jlimit (0.0f, 2.0f, gain);

    auto* lp = findLive (partId);
    if (! created && previous==extra->sendReturn && lp != nullptr)
        if (const auto it = lp->extraOutNodes.find (pairIndex); it != lp->extraOutNodes.end())
        {
            applyMixerState();
            return true;
        }
    rewireAudio();
    return true;
}

bool InstrumentRackHost::removeExtraOut (const juce::String& partId, int pairIndex)
{
    auto* part = model.findPart (partId);
    if (part == nullptr)
        return false;

    for (int i = 0; i < part->extraOuts.size(); ++i)
        if (part->extraOuts.getReference (i).pairIndex == pairIndex)
        {
            part->extraOuts.remove (i);
            rewireAudio();
            return true;
        }
    return false;
}

int InstrumentRackHost::instrumentOutputChannels (const juce::String& partId) const
{
    if (auto* instrument = getInstrument (partId))
        return instrument->getTotalNumOutputChannels();
    return 0;
}

bool InstrumentRackHost::bindMidiConnection (const juce::String& id, const juce::String& connection,
                                            const juce::String& portId, const juce::String& portName)
{
    auto* part=model.findPart(id);
    if (!part || !part->hardware || connection.isEmpty() || connection.length()>96) return false;
    part->midiConnection=connection;
    part->midiOutputId=portId;
    part->midiOutputName=portName;
    return true;
}

bool InstrumentRackHost::setHardwareConfig (const juce::String& partId, const HardwareConfig& config)
{
    auto* part = model.findPart (partId);
    if (part == nullptr)
        return false;

    if (part->liveInput) return false;
    // The two roles are exclusive live: a plug-in instrument leaves (its identity and blob
    // stay in the document for the day the part turns back to software).
    if (! part->hardware && partHasInstrument (partId))
        unloadInstrument (partId);

    part->hardware           = true;
    part->midiOutputId       = config.midiOutputId;
    part->midiOutputName     = config.midiOutputName;
    part->midiOutChannel     = juce::jlimit (1, 16, config.midiOutChannel);
    part->audioReturnChannel = juce::jlimit (-1, 63, config.audioReturnChannel);
    part->audioReturnStereo  = config.audioReturnStereo;
    part->programBank        = juce::jlimit (-1, 16383, config.programBank);
    part->programNumber      = juce::jlimit (-1, 127, config.programNumber);
    part->deviceProfileId    = config.deviceProfileId;

    rewireAudio();
    return true;
}

bool InstrumentRackHost::clearHardware (const juce::String& partId)
{
    auto* part = model.findPart (partId);
    if (part == nullptr || ! part->hardware)
        return false;

    part->hardware = false;
    rewireAudio();
    return true;
}

bool InstrumentRackHost::setPartMidiSource (const juce::String& partId, const juce::String& sourcePartId)
{
    auto* part = model.findPart (partId);
    if (part == nullptr)
        return false;
    if (sourcePartId.isNotEmpty())
    {
        const auto* source = model.findPart (sourcePartId);
        if (source == nullptr || (part->liveInput && source->liveInput)) return false;
    }
    if (model.midiRoutingWouldLoop (partId, sourcePartId))
        return false;
    if (sourcePartId.isNotEmpty())
        for (const auto& group : model.layerGroups)
            for (const auto& member : group.members)
                if (member.partId == partId)
                    return false;

    part->midiSourcePartId = sourcePartId;
    refreshLayerRouting();
    rewireAudio();
    return true;
}

bool InstrumentRackHost::setHardwareMidiSink (const juce::String& partId, MidiSendProcessor::Sink sink)
{
    auto* lp = findLive (partId);
    if (lp == nullptr || lp->midiSend == nullptr)
        return false;

    lp->midiSend->setSink (std::move (sink));
    return true;
}

bool InstrumentRackHost::sendHardwareProgram (const juce::String& partId)
{
    const auto* part = model.findPart (partId);
    auto* lp = findLive (partId);
    if (part == nullptr || ! part->hardware || lp == nullptr || lp->midiSend == nullptr)
        return false;
    if (part->programBank < 0 && part->programNumber < 0)
        return false;

    juce::MidiBuffer messages;
    int sample = 0;
    if (part->programBank >= 0)
    {
        messages.addEvent (juce::MidiMessage::controllerEvent (part->midiOutChannel, 0,
                                                               part->programBank >> 7), sample++);
        messages.addEvent (juce::MidiMessage::controllerEvent (part->midiOutChannel, 32,
                                                               part->programBank & 0x7f), sample++);
    }
    if (part->programNumber >= 0)
        messages.addEvent (juce::MidiMessage::programChange (part->midiOutChannel,
                                                             part->programNumber), sample);

    lp->midiSend->sendNow (messages);
    return true;
}

bool InstrumentRackHost::setHardwarePatch (const juce::String& partId,
                                           const juce::String& patchBase64,
                                           const juce::String& patchName)
{
    auto* part = model.findPart (partId);
    if (part == nullptr)
        return false;

    part->hardwarePatchBase64 = patchBase64;
    part->hardwarePatchName = patchBase64.isEmpty() ? juce::String() : patchName;
    return true;
}

bool InstrumentRackHost::setHardwareRestorePolicy (const juce::String& partId,
                                                   const juce::String& policy)
{
    if (policy != "ask" && policy != "always" && policy != "never")
        return false;

    auto* part = model.findPart (partId);
    if (part == nullptr)
        return false;

    part->hardwareRestore = policy;
    return true;
}

bool InstrumentRackHost::setHardwareHandshake (const juce::String& partId,
                                               const handshake::Setting& setting)
{
    auto* part = model.findPart (partId);
    if (part == nullptr)
        return false;

    part->hardwareHandshake = setting;
    return true;
}

bool InstrumentRackHost::sendHardwareMidi (const juce::String& partId,
                                           const juce::MidiBuffer& messages)
{
    const auto* part = model.findPart (partId);
    auto* lp = findLive (partId);
    if (part == nullptr || ! part->hardware || lp == nullptr || lp->midiSend == nullptr)
        return false;
    if (messages.isEmpty())
        return false;

    lp->midiSend->sendNow (messages);
    return true;
}

bool InstrumentRackHost::sendPartMidi (const juce::String& partId,
                                       const juce::MidiBuffer& messages)
{
    const auto* part = model.findPart (partId);
    auto* lp = findLive (partId);
    if (part == nullptr || lp == nullptr || messages.isEmpty())
        return false;
    if (part->hardware)
        return sendHardwareMidi (partId, messages);
    if (lp->instrumentNode == nullptr || lp->filter == nullptr)
        return false;
    lp->filter->queueMessages (messages);
    return true;
}

int InstrumentRackHost::partLatencySamples (const juce::String& partId) const
{
    const auto* part = model.findPart (partId);
    const auto* lp = findLive (partId);
    if (part == nullptr || lp == nullptr)
        return 0;

    const auto preFaderLatency = [this] (const RackPart& settings, const LivePart& nodes)
    {
        std::array<int, 2> lanes {};
        for (const auto& slot : settings.effects)
            if (auto* fx = getEffect (slot.effectId))
                lanes[slot.laneB ? 1 : 0] += fx->getLatencySamples();

        const int source = nodes.instrumentNode ? nodes.instrumentNode->getProcessor()->getLatencySamples() : 0;
        return source + std::max (lanes[0], lanes[1]);
    };

    int samples = preFaderLatency (*part, *lp);
    // The graph aligns the key and signal at the ducker. Both taps precede ducking.
    if (const auto* key = model.findPart (part->duckSourcePartId))
        if (const auto* keyNodes = findLive (key->partId))
            samples = std::max (samples, preFaderLatency (*key, *keyNodes));

    return samples + (part->outputPair == 0 ? busLatencySamples (part->destinationBusId) : 0);
}

int InstrumentRackHost::busLatencySamples (const juce::String& busId) const
{
    int total = 0;
    auto at = busId;
    for (int hops = 0; at.isNotEmpty() && hops <= model.buses.size(); ++hops)
    {
        const auto* bus = model.findBus (at);
        if (bus == nullptr)
            break;
        for (const auto& slot : bus->effects)
            if (auto* fx = getEffect (slot.effectId))
                total += fx->getLatencySamples();
        at = bus->destinationBusId;
    }
    return total;
}

int InstrumentRackHost::masterLatencySamples() const
{
    int total = 0;
    for (const auto& slot : model.masterEffects)
        if (auto* fx = getEffect (slot.effectId))
            total += fx->getLatencySamples();
    return total;
}

int InstrumentRackHost::graphLatencySamples() const
{
    return graph.getLatencySamples();
}

juce::String InstrumentRackHost::addMacro (const juce::String& name)
{
    Macro macro;
    macro.macroId = juce::Uuid().toDashedString();
    macro.name = name;
    const auto macroId = macro.macroId;
    model.macros.add (std::move (macro));
    return macroId;
}

bool InstrumentRackHost::removeMacro (const juce::String& macroId)
{
    for (int i = 0; i < model.macros.size(); ++i)
        if (model.macros.getReference (i).macroId == macroId)
        {
            model.macros.remove (i);
            return true;
        }
    return false;
}

juce::String InstrumentRackHost::addControlPage (const juce::String& name, bool envelopeLayout)
{
    auto page = ControlPage::create (name);
    page.envelopeLayout = envelopeLayout;
    const auto pageId = page.pageId;
    model.pages.add (std::move (page));
    return pageId;
}

bool InstrumentRackHost::removeControlPage (const juce::String& pageId)
{
    for (int i = 0; i < model.pages.size(); ++i)
        if (model.pages.getReference (i).pageId == pageId)
        {
            const auto slots=model.controlShortcuts();
            juce::Array<juce::var> navigation;
            juce::StringArray saved;
            if(const auto* rows=model.controllerNavigation.getArray())
                for(const auto& row:*rows)
                    if(row["id"].toString()!=pageId)
                    {
                        navigation.add(row);
                        saved.add(row["id"].toString());
                    }
            for(int n=0;n<model.pages.size();++n)
            {
                const auto& id=model.pages.getReference(n).pageId;
                if(id==pageId || saved.contains(id)) continue;
                auto* row=new juce::DynamicObject();
                row->setProperty("id",id);
                row->setProperty("shortcut",slots[n]);
                row->setProperty("sequential",true);
                navigation.add(row);
            }
            model.controllerNavigation=navigation;
            for(auto& scene:model.scenes) if(scene.pageId==pageId) scene.pageId.clear();
            for(auto& item:model.setlist.items) if(item.pageId==pageId) item.pageId.clear();
            model.pages.remove (i);
            return true;
        }
    return false;
}

bool InstrumentRackHost::renameControlPage (const juce::String& pageId, const juce::String& name)
{
    if (auto* page = model.findPage (pageId))
    {
        page->name = name;
        return true;
    }
    return false;
}

bool InstrumentRackHost::setSlotBinding (const juce::String& pageId, const juce::String& slotId,
                                         ControlBinding binding)
{
    auto* page = model.findPage (pageId);
    auto* slot = page != nullptr ? page->findSlot (slotId) : nullptr;
    if (slot == nullptr)
        return false;

    slot->binding = std::move (binding);
    return true;
}

bool InstrumentRackHost::setPagePreset (const juce::String& pageId, const juce::String& recordId,
                                        const juce::String& name)
{
    auto* page = model.findPage (pageId);
    if (page == nullptr)
        return false;
    page->presetRecordId = recordId;
    page->presetName = recordId.isEmpty() ? juce::String() : name;
    return true;
}

bool InstrumentRackHost::setPartLastPreset (const juce::String& partId, const juce::String& recordId,
                                            const juce::String& name)
{
    auto* part = model.findPart (partId);
    if (part == nullptr)
        return false;

    part->lastPresetRecordId = recordId;
    part->lastPresetName = name;
    return true;
}

bool InstrumentRackHost::setPartMorph (const juce::String& partId,
                                       const juce::String& recordIdA, const juce::String& nameA,
                                       const juce::String& recordIdB, const juce::String& nameB)
{
    auto* part = model.findPart (partId);
    if (part == nullptr)
        return false;

    if (recordIdB.isEmpty())
    {
        part->morphRecordIdA.clear();
        part->morphNameA.clear();
        part->morphRecordIdB.clear();
        part->morphNameB.clear();
        part->morphAmount = 0.0f;
        return true;
    }

    part->morphRecordIdA = recordIdA;
    part->morphNameA = nameA;
    part->morphRecordIdB = recordIdB;
    part->morphNameB = nameB;
    part->morphAmount = 0.0f;
    return true;
}

bool InstrumentRackHost::setPartMorphAmount (const juce::String& partId, float amount)
{
    auto* part = model.findPart (partId);
    if (part == nullptr || ! part->hasMorph())
        return false;
    part->morphAmount = juce::jlimit (0.0f, 1.0f, amount);
    return true;
}

bool InstrumentRackHost::setSlotMidi (const juce::String& pageId, const juce::String& slotId,
                                      int cc, int channel)
{
    auto* page = model.findPage (pageId);
    auto* slot = page != nullptr ? page->findSlot (slotId) : nullptr;
    if (slot == nullptr)
        return false;

    slot->midiCc = juce::jlimit (-1, 127, cc);
    slot->midiChannel = juce::jlimit (0, 16, channel);
    if (slot->midiCc >= 0)
        slot->midiNote = -1;   // one controller per slot
    return true;
}

bool InstrumentRackHost::setSlotMidiNote (const juce::String& pageId, const juce::String& slotId,
                                          int note, int channel)
{
    auto* page = model.findPage (pageId);
    auto* slot = page != nullptr ? page->findSlot (slotId) : nullptr;
    if (slot == nullptr)
        return false;

    slot->midiNote = juce::jlimit (-1, 127, note);
    slot->midiChannel = juce::jlimit (0, 16, channel);
    if (slot->midiNote >= 0)
        slot->midiCc = -1;
    return true;
}

bool InstrumentRackHost::setSlotMidiOptions (const juce::String& pageId, const juce::String& slotId,
                                            bool pickup, bool relative, int relativeFormat)
{
    auto* page = model.findPage (pageId);
    auto* slot = page != nullptr ? page->findSlot (slotId) : nullptr;
    if (slot == nullptr) return false;
    slot->midiPickup = pickup;
    slot->midiRelative = relative;
    slot->midiRelativeFormat = juce::jlimit (0, 2, relativeFormat);
    return true;
}

bool InstrumentRackHost::setSlotLatched (const juce::String& pageId, const juce::String& slotId,
                                         bool latched)
{
    auto* page = model.findPage (pageId);
    auto* slot = page != nullptr ? page->findSlot (slotId) : nullptr;
    if (slot == nullptr)
        return false;

    slot->latched = latched;
    return true;
}

juce::String InstrumentRackHost::ensureSurfaceSlot (const juce::String& pageId,
                                                    const juce::String& kind, int index, int layer)
{
    auto* page = model.findPage (pageId);
    if (page == nullptr || index < 0 || index > 127)
        return {};
    if (kind != "encoder" && kind != "fader" && kind != "pad" && kind != "button" && kind != "switch")
        return {};
    // Only pads and faders have layers, and only as many as they may have at most: minting a
    // slot on a layer above the current count is how you prepare one before raising it.
    if (layer < 0 || layer >= ControlPage::maxPadLayers
        || (layer > 0 && kind != "pad" && kind != "fader"))
        return {};

    if (auto* existing = page->findSurfaceSlot (kind, index, layer))
        return existing->slotId;
    if (page->slots.size() >= ControlPage::maxSlots)
        return {};

    ControlSlot slot;
    slot.kind = kind;
    slot.index = index;
    slot.layer = layer;
    // The first layer keeps the id every pad slot has always had, so a page written before
    // layers existed is layer 1 of the same pad without a rename.
    slot.slotId = kind + "-" + juce::String (index + 1)
                + (layer > 0 ? "-L" + juce::String (layer + 1) : juce::String());
    if (page->findSlot (slot.slotId) != nullptr)     // a hand-edited manifest got there first
        slot.slotId += "-" + juce::Uuid().toDashedString();
    page->slots.add (slot);
    return slot.slotId;
}

bool InstrumentRackHost::setSlotColour (const juce::String& pageId, const juce::String& slotId,
                                        int colour)
{
    auto* page = model.findPage (pageId);
    auto* slot = page != nullptr ? page->findSlot (slotId) : nullptr;
    if (slot == nullptr)
        return false;
    slot->colour = colour >= 0 ? (colour & 0xFFFFFF) : -1;
    return true;
}

bool InstrumentRackHost::setPadLayerCount (const juce::String& pageId, int padIndex, int count)
{
    auto* page = model.findPage (pageId);
    if (page == nullptr || padIndex < 0 || padIndex > 127)
        return false;
    page->setPadLayerCount (padIndex, count);
    return true;
}

bool InstrumentRackHost::setActivePadLayer (const juce::String& pageId, int padIndex, int layer)
{
    auto* page = model.findPage (pageId);
    return page != nullptr && padIndex >= 0 && padIndex <= 127
           && page->setActivePadLayer (padIndex, layer);
}

bool InstrumentRackHost::setFaderLayerCount (const juce::String& pageId, int count)
{
    auto* page = model.findPage (pageId);
    if (page == nullptr)
        return false;
    page->setFaderLayerCount (count);
    return true;
}

bool InstrumentRackHost::setActiveFaderLayer (const juce::String& pageId, int layer)
{
    auto* page = model.findPage (pageId);
    return page != nullptr && page->setActiveFaderLayer (layer);
}

int InstrumentRackHost::stepFaderLayer (const juce::String& pageId, int delta)
{
    auto* page = model.findPage (pageId);
    return page != nullptr ? page->stepFaderLayer (delta) : -1;
}

int InstrumentRackHost::cyclePadLayer (const juce::String& pageId, int padIndex)
{
    auto* page = model.findPage (pageId);
    if (page == nullptr || padIndex < 0 || padIndex > 127)
        return -1;
    return page->cyclePadLayer (padIndex);
}

bool InstrumentRackHost::removePart (const juce::String& partId)
{
    auto* lp = findLive (partId);
    if (lp == nullptr)
        return false;

    // The destinations are being destroyed, so forget rather than panic — and remove the
    // instrument first so a callback between rebuilds cannot route into a half-gone chain.
    lp->filter->clearNoteTracking();

    if (lp->instrumentNode != nullptr)
    {
        notifyInstrumentWillBeRemoved (partId, *lp);
        graph.removeNode (lp->instrumentNode->nodeID);
    }

    // The part's inserts die with it, each announced first (editor and registry teardown).
    if (const auto* part = model.findPart (partId))
        for (const auto& slot : juce::Array<EffectSlot> (part->effects))
            destroyEffectNode (slot.effectId);

    destroyAuxNodes (*lp);
    graph.removeNode (lp->filterNode->nodeID);
    graph.removeNode (lp->preFaderNode->nodeID);
    graph.removeNode (lp->gainNode->nodeID);

    live.erase (partId);
    model.removePart (partId);
    for (auto& other : model.parts)
        if (other.duckSourcePartId == partId) other.duckSourcePartId.clear();
    for (auto& other : model.parts)
        if (other.midiSourcePartId == partId)
            other.midiSourcePartId.clear();   // back to the keyboard, never wired to nothing
    applyMixerState();
    syncEngineBindings();   // slots follow document order, so removing one re-binds the rest
    rewireAudio();
    return true;
}

bool InstrumentRackHost::movePart (const juce::String& partId, int newIndex)
{
    // Presentation order only — nodes, connections and identities do not move with it. The
    // engine's slots DO follow the order, so they are re-bound; a lane addressed at a partId
    // still finds the same part.
    if (! model.movePart (partId, newIndex))
        return false;

    syncEngineBindings();
    return true;
}

bool InstrumentRackHost::focusPart (const juce::String& partId)
{
    if (model.findPart (partId) == nullptr)
        return false;

    model.focusedPartId = partId;
    return true;
}

bool InstrumentRackHost::setMidiRules (const juce::String& partId, const PartMidiRules& rules)
{
    auto* part = model.findPart (partId);
    auto* lp = findLive (partId);
    if (part == nullptr || part->liveInput || lp == nullptr)
        return false;

    PartMidiRules clamped;
    clamped.channel      = juce::jlimit (0, 16, rules.channel);
    clamped.keyLow       = juce::jlimit (0, 127, rules.keyLow);
    clamped.keyHigh      = juce::jlimit (0, 127, rules.keyHigh);
    clamped.velocityLow  = juce::jlimit (1, 127, rules.velocityLow);
    clamped.velocityHigh = juce::jlimit (1, 127, rules.velocityHigh);
    clamped.transpose    = juce::jlimit (-60, 60, rules.transpose);
    if (clamped.keyLow > clamped.keyHigh)
        std::swap (clamped.keyLow, clamped.keyHigh);
    if (clamped.velocityLow > clamped.velocityHigh)
        std::swap (clamped.velocityLow, clamped.velocityHigh);

    part->midi = clamped;
    lp->filter->getCore().setRules (clamped);
    lp->filter->setPartInputChannel (clamped.channel);
    return true;
}

bool InstrumentRackHost::setEnabled (const juce::String& partId, bool enabled)
{
    auto* part = model.findPart (partId);
    auto* lp = findLive (partId);
    if (part == nullptr || lp == nullptr)
        return false;

    part->enabled = enabled;
    lp->filter->setPartEnabled (enabled);   // disabling panics the part's notes
    if (part->liveInput) rewireAudio();
    applyMixerState();
    return true;
}

bool InstrumentRackHost::setMute (const juce::String& partId, bool mute)
{
    auto* part = model.findPart (partId);
    if (part == nullptr)
        return false;

    part->mute = mute;
    applyMixerState();
    return true;
}

void InstrumentRackHost::clearSolos()
{
    for (auto& bus:model.buses) bus.solo=false;
    for (auto& ret:model.returns) ret.solo=false;
    for (auto& part : model.parts) part.solo = false;
    applyMixerState();
}

bool InstrumentRackHost::setGroupSwitch (const juce::String& id,bool solo,bool on)
{
    if (auto* bus=model.findBus(id)) (solo ? bus->solo : bus->mute)=on;
    else if (auto* ret=model.findReturn(id)) (solo ? ret->solo : ret->mute)=on;
    else return false;
    applyMixerState();
    return true;
}

bool InstrumentRackHost::setSolo (const juce::String& partId, bool solo)
{
    auto* part = model.findPart (partId);
    if (part == nullptr)
        return false;

    part->solo = solo;
    applyMixerState();
    return true;
}

bool InstrumentRackHost::setVolume (const juce::String& partId, float volume)
{
    auto* part = model.findPart (partId);
    if (part == nullptr)
        return false;

    part->volume = juce::jlimit (0.0f, 2.0f, volume);
    applyMixerState();
    return true;
}

bool InstrumentRackHost::setPan (const juce::String& partId, float pan)
{
    auto* part = model.findPart (partId);
    if (part == nullptr)
        return false;

    part->pan = juce::jlimit (-1.0f, 1.0f, pan);
    applyMixerState();
    return true;
}

int InstrumentRackHost::beginLoad (const juce::String& partId)
{
    auto* lp = findLive (partId);
    if (lp == nullptr)
        return 0;

    return ++lp->loadGeneration;
}

bool InstrumentRackHost::commitLoad (const juce::String& partId, int generation,
                                     std::unique_ptr<juce::AudioProcessor> instrument,
                                     const ClassInfo& info,
                                     std::optional<juce::String> primedState, bool statePrepared)
{
    auto* part = model.findPart (partId);
    auto* lp = findLive (partId);
    if (part == nullptr || lp == nullptr || instrument == nullptr)
        return false;

    // The stale-callback rule: only the newest ticket may commit, and a ticket exists only
    // if beginLoad was called at all.
    if (generation == 0 || generation != lp->loadGeneration)
        return false;

    instrument = std::make_unique<GuardedPluginProcessor> (std::move (instrument), false);

    // Restore before insertion, and only into the same class identity — state blobs do not
    // transfer between different instruments. A primed state was chosen FOR this class, so
    // it is restored whatever the part held before.
    const auto restore = primedState.has_value() ? *primedState
                       : info.ceId == part->pluginCeId ? part->stateBlobBase64
                                                       : juce::String();
    if (! statePrepared && restore.isNotEmpty())
    {
        juce::MemoryOutputStream decoded;
        if (juce::Base64::convertFromBase64 (decoded, restore))
            instrument->setStateInformation (decoded.getData(), (int) decoded.getDataSize());
    }

    if (static_cast<GuardedPluginProcessor*> (instrument.get())->isDisabled())
        return false;

    // Nothing in the document changes before this point: a load that is refused above, or
    // never gets here, leaves the part exactly as it was.
    if (primedState.has_value())
        part->stateBlobBase64 = *primedState;
    else if (info.ceId != part->pluginCeId)
        part->stateBlobBase64 = {};

    // Replacement: the old destination is going away, so its tracked notes are forgotten,
    // not forwarded — the incoming instrument never played them.
    lp->filter->clearNoteTracking();

    if (lp->instrumentNode != nullptr)
    {
        notifyInstrumentWillBeRemoved (partId, *lp);
        graph.removeNode (lp->instrumentNode->nodeID);
    }

    lp->markedSound.reset();
    lp->workingSound.reset();
    lp->instrumentNode = graph.addNode (std::move (instrument));
    if (lp->instrumentNode == nullptr)
        return false;

    rewireAudio();

    part->pluginCeId       = info.ceId;
    part->pluginModulePath = info.modulePath;
    part->pluginName       = info.name;
    part->pluginVendor     = info.vendor;
    model.ensurePartBank(*part);
    return true;
}

bool InstrumentRackHost::unloadInstrument (const juce::String& partId)
{
    auto* part = model.findPart (partId);
    auto* lp = findLive (partId);
    if (part == nullptr || lp == nullptr || lp->instrumentNode == nullptr)
        return false;

    refreshStateBlob (*part);   // reloading the same class later resumes where it left off
    lp->filter->clearNoteTracking();
    notifyInstrumentWillBeRemoved (partId, *lp);
    graph.removeNode (lp->instrumentNode->nodeID);
    lp->instrumentNode = nullptr;
    rewireAudio();   // the part's chain idles until an instrument feeds it again
    return true;
}

bool InstrumentRackHost::partHasInstrument (const juce::String& partId) const
{
    return getInstrument (partId) != nullptr;
}

juce::AudioProcessor* InstrumentRackHost::getInstrument (const juce::String& partId) const
{
    const auto* lp = findLive (partId);
    return lp != nullptr && lp->instrumentNode != nullptr
             ? unwrapAvailable (lp->instrumentNode->getProcessor()) : nullptr;
}

bool InstrumentRackHost::hasPartSoundMark(const juce::String& id) const
{
    const auto* live = findLive(id);
    return live && live->markedSound.has_value() && getInstrument(id);
}

bool InstrumentRackHost::markPartSound(const juce::String& id)
{
    auto* live = findLive(id);
    if (!live || !getInstrument(id) || live->workingSound) return false;
    auto blob = captureTargetBlob(id);
    if (!blob || blob->isEmpty()) return false;
    live->markedSound = std::move(blob);
    return true;
}

bool InstrumentRackHost::holdPartSoundMark(const juce::String& id, bool held)
{
    auto* live = findLive(id);
    if (!live || !hasPartSoundMark(id)) return false;
    if (live->workingSound.has_value() == held) return true;
    if (held)
    {
        auto blob = captureTargetBlob(id);
        if (!blob || blob->isEmpty()) return false;
        live->workingSound = std::move(blob);
    }
    juce::MemoryOutputStream decoded;
    const auto& source = held ? live->markedSound : live->workingSound;
    if (!juce::Base64::convertFromBase64(decoded, *source)) return false;
    live->instrumentNode->getProcessor()->setStateInformation(decoded.getData(), (int)decoded.getDataSize());
    if (!held) live->workingSound.reset();
    return getInstrument(id) != nullptr;
}

std::optional<juce::String> InstrumentRackHost::captureTargetBlob(const juce::String& id)
{
    if (const auto* live = findLive(id); live && live->workingSound)
        return live->workingSound;
    juce::AudioProcessor* wrapper=nullptr;
    if(auto* live=findLive(id); live && live->instrumentNode)
        wrapper=live->instrumentNode->getProcessor();
    else if(auto it=liveEffects.find(id); it!=liveEffects.end() && it->second.node)
        wrapper=it->second.node->getProcessor();
    if(wrapper==nullptr) return std::nullopt;
    juce::String blob,error;
    captureBlob(*wrapper,blob,&error);
    if(error.isNotEmpty()) return std::nullopt;
    return blob;
}

InstrumentRackHost::ShowCapture InstrumentRackHost::prepareShowCapture()
{
    ShowCapture capture { model, {}, {} };
    const auto stage = [&] (auto node, const juce::String& id, bool effect, juce::String& blob)
    {
        if (!node) return;
        if (dynamic_cast<PluginWorkerBoundary*> (unwrapAvailable (node->getProcessor())))
            capture.workers.push_back ({ node, id, effect });
        else
            captureBlob (*node->getProcessor(), blob, &capture.error);
    };
    for (auto& part : capture.performance.parts)
        if (auto* live = findLive (part.partId))
        {
            if (live->workingSound) part.stateBlobBase64 = *live->workingSound;
            else stage (live->instrumentNode, part.partId, false, part.stateBlobBase64);
        }
    for (const auto& [id, live] : liveEffects)
        if (auto* slot = capture.performance.findEffect (id))
            stage (live.node, id, true, slot->stateBlobBase64);
    return capture;
}

void InstrumentRackHost::ShowCapture::readWorkers()
{
    for (const auto& worker : workers)
    {
        if (error.isNotEmpty()) break;
        auto& blob = worker.effect ? performance.findEffect (worker.id)->stateBlobBase64
                                   : performance.findPart (worker.id)->stateBlobBase64;
        captureBlob (*worker.node->getProcessor(), blob, &error);
    }
}

Performance InstrumentRackHost::captureState (juce::String* freshCaptureError, bool* incomplete)
{
    for (auto& part : model.parts)
    {
        refreshStateBlob (part, freshCaptureError, incomplete);
        refreshEffectBlobs (part.effects, freshCaptureError, incomplete);
    }
    refreshEffectBlobs (model.masterEffects, freshCaptureError, incomplete);
    for (auto& chain : model.returns)
        refreshEffectBlobs (chain.effects, freshCaptureError, incomplete);
    // Group buses carry inserts like everything else, and a capture that skipped them would
    // save a bus chain that comes back empty — found while building chain presets on top.
    for (auto& bus : model.buses)
        refreshEffectBlobs (bus.effects, freshCaptureError, incomplete);
    return model;
}

void InstrumentRackHost::refreshEffectBlobs (juce::Array<EffectSlot>& effects, juce::String* error, bool* incomplete)
{
    for (auto& slot : effects)
        if (const auto it = liveEffects.find (slot.effectId);
            it != liveEffects.end() && it->second.node != nullptr)
        {
            captureBlob (*it->second.node->getProcessor(), slot.stateBlobBase64, error, incomplete);
        }
}

void InstrumentRackHost::clearSongTail()
{
    if (tailNodes.empty()) return;
    for (auto id : tailNodes)
        graph.removeNode(juce::AudioProcessorGraph::NodeID(id),juce::AudioProcessorGraph::UpdateKind::none);
    tailNodes.clear();
    tailWires.clear();
    tailMeters.clear();
    graph.rebuild();
}

void InstrumentRackHost::collectSongTail()
{
    if(tailNodes.empty()) return;
    const auto now=juce::Time::getMillisecondCounterHiRes();
    for(const auto& meter:tailMeters)
    {
        const auto level=static_cast<GainPanProcessor*>(meter->getProcessor())->drainMeter();
        if(juce::jmax(level.left,level.right)>.0001f) tailLastSignal=now;
    }
    if(now-tailStarted>120000 || (now-tailStarted>tailMinimumMs && now-tailLastSignal>1000))
        clearSongTail();
}

void InstrumentRackHost::retireSong()
{
    using Graph = juce::AudioProcessorGraph;
    const auto remember = [&](const Graph::Node::Ptr& node) {if(node) tailNodes.insert(node->nodeID.uid);};
    const auto physicalWires=graph.getConnections();
    tailMinimumMs=1500;
    for(auto& [id,lp]:live)
    {
        const auto* part=model.findPart(id);
        if(lp.instrumentNode && part)
        {
            notifyInstrumentWillBeRemoved(id,lp);
            auto* wrapper=static_cast<GuardedPluginProcessor*>(lp.instrumentNode->getProcessor());
            int transpose = part->midi.transpose + model.setlist.playingTranspose();
            bool generated = part->midiSourcePartId.isNotEmpty();
            for (const auto& slot : part->midiChain)
            {
                if (slot.bypassed) continue;
                if (slot.usesArpEngine()) generated |= slot.arp.enabled;
                else if (slot.type == "fx" || slot.type == "key")
                {
                    transpose += slot.fx.transpose;
                    generated |= slot.fx.constrainToScale || slot.fx.chord!=perf::MidiFxSettings::ChordType::off
                              || slot.fx.chordKeyMap || slot.fx.chordPads || slot.fx.chordProgression;
                }
                else if (slot.type != "velocity") generated = true;
            }
            wrapper->retire(transpose,generated);
            remember(lp.instrumentNode);
            tailWires.push_back({{midiInNode->nodeID,midiChannel},{lp.instrumentNode->nodeID,midiChannel}});
        }
        // Audio inputs stop feeding the old song immediately. Its inserts may still have a tail.
        remember(lp.ducker);
        for (const auto& node : lp.laneOutputs) remember(node);
        remember(lp.preFaderNode); remember(lp.gainNode); remember(lp.dryGate);
        {
            const juce::ScopedLock lock(graph.getCallbackLock());
            lp.gain->freezeLayerGain();
        }
        for(const auto& [_,node]:lp.sendNodes) remember(node);
        for(const auto& [_,node]:lp.extraSendNodes) remember(node);
        for(const auto& [_,node]:lp.extraOutNodes) remember(node);
        if (lp.midiSendNode)
        {
            juce::MidiBuffer stop;
            for(int ch=1;ch<=16;++ch)
            {
                stop.addEvent(juce::MidiMessage::controllerEvent(ch,64,0),0);
                stop.addEvent(juce::MidiMessage::allNotesOff(ch),0);
            }
            sendHardwareMidi(id,stop);
        }
        for(const auto& node:{lp.filterNode,lp.chainOutputNode,lp.inputTrimNode,lp.midiSendNode})
            if(node) graph.removeNode(node->nodeID,Graph::UpdateKind::none);
    }
    live.clear();
    for(const auto& [id,fx]:liveEffects)
        if(fx.node)
        {
            if(onInstrumentWillBeRemoved) onInstrumentWillBeRemoved(id,*unwrap(fx.node->getProcessor()));
            remember(fx.node);
            auto seconds=fx.node->getProcessor()->getTailLengthSeconds();
            if (std::isfinite(seconds)) tailMinimumMs=juce::jmax(tailMinimumMs,juce::jmin(120000.0,seconds*1000));
        }
    liveEffects.clear();
    for(const auto& [_,node]:busLevelNodes) remember(node);
    for(const auto& [_,node]:returnLevelNodes) remember(node);
    for(const auto& [_,node]:missingSilentInserts) remember(node);
    missingSilentInserts.clear(); busLevelNodes.clear(); returnLevelNodes.clear();
    remember(masterGainNode);
    masterGainNode=graph.addNode(std::make_unique<GainPanProcessor>(true,&soundcheckMeter,false,true),{},Graph::UpdateKind::none);
    std::map<juce::uint32,Graph::Node::Ptr> gates;
    for(const auto& wire:physicalWires)
    {
        if(wire.source.channelIndex==midiChannel || !tailNodes.count(wire.source.nodeID.uid)) continue;
        if(tailNodes.count(wire.destination.nodeID.uid)) {tailWires.push_back(wire);continue;}
        auto output=std::find_if(outputStages.begin(),outputStages.end(),[&](const auto& n){return n && n->nodeID==wire.destination.nodeID;});
        if(output==outputStages.end()) continue;
        auto& gate=gates[wire.destination.nodeID.uid];
        if(!gate)
        {
            gate=graph.addNode(std::make_unique<GainPanProcessor>(true),{},Graph::UpdateKind::none);
            remember(gate); tailMeters.push_back(gate);
            for(int side=0;side<2;++side)
                tailWires.push_back({{gate->nodeID,side},{wire.destination.nodeID,side}});
        }
        tailWires.push_back({wire.source,{gate->nodeID,wire.destination.channelIndex}});
    }
    tailStarted=tailLastSignal=juce::Time::getMillisecondCounterHiRes();
}

juce::Array<InstrumentRackHost::UnresolvedPart> InstrumentRackHost::loadModel (Performance performance,bool keepSongTail)
{
    clearSongTail();
    if(keepSongTail && prepared && (!live.empty() || !liveEffects.empty()))
    {
        retireSong();
    }
    for (auto& [partId, lp] : live)
    {
        if (lp.instrumentNode != nullptr)
        {
            notifyInstrumentWillBeRemoved (partId, lp);
            graph.removeNode (lp.instrumentNode->nodeID);
        }
        destroyAuxNodes (lp);
        graph.removeNode (lp.filterNode->nodeID);
        graph.removeNode (lp.preFaderNode->nodeID);
        graph.removeNode (lp.gainNode->nodeID);
    }
    live.clear();
    listenIds.clear();
    talkReturn.clear();

    for (auto& [returnId, node] : returnLevelNodes)
    {
        juce::ignoreUnused (returnId);
        graph.removeNode (node->nodeID);
    }
    returnLevelNodes.clear();

    // Every live insert dies with the old rack, announced like the instruments.
    while (! liveEffects.empty())
        destroyEffectNode (liveEffects.begin()->first);

    physicalOutputs.fill (-1);
    identPair = -1;
    model = std::move (performance);

    juce::Array<UnresolvedPart> unresolved;
    for (const auto& part : model.parts)
    {
        createLiveNodes (part);
        // A hardware part's plug-in identity (if it ever had one) is dormant, not missing —
        // no instantiation is asked for while the part plays an external synth.
        if (part.pluginCeId.isNotEmpty() && ! part.hardware && ! part.liveInput)
            unresolved.add ({ part.partId, part.pluginCeId, part.pluginModulePath });
    }

    applyMixerState();
    syncEngineBindings();
    rewireAudio();
    return unresolved;
}

void InstrumentRackHost::panicPart (const juce::String& partId)
{
    if (auto* lp = findLive (partId))
        lp->filter->requestPanic();
}

void InstrumentRackHost::panicAll()
{
    clearSongTail();
    // The engine holds notes of its own, and so do the per-part FX and arps: one panic has to
    // reach all three or the "no orphan notes" rule is only true of the zone filter.
    engine.panic();

    for (auto& [partId, lp] : live)
    {
        juce::ignoreUnused (partId);
        lp.filter->requestPanic();
    }
}

InstrumentRackHost::LivePart* InstrumentRackHost::findLive (const juce::String& partId)
{
    const auto it = live.find (partId);
    return it != live.end() ? &it->second : nullptr;
}

const InstrumentRackHost::LivePart* InstrumentRackHost::findLive (const juce::String& partId) const
{
    const auto it = live.find (partId);
    return it != live.end() ? &it->second : nullptr;
}

void InstrumentRackHost::createLiveNodes (const RackPart& part)
{
    LivePart lp;

    if (part.liveInput)
    {
        auto trim = std::make_unique<GainPanProcessor> (true, nullptr, true);
        trim->inputTools=std::make_unique<InputPerformanceTools>();
        trim->setChannelStrip (part.channelStrip);
        trim->setVolumePan (juce::Decibels::decibelsToGain (part.inputTrimDb), 0.0f, true);
        lp.inputTrimNode = graph.addNode (std::move (trim));
    }
    auto filter = std::make_unique<PartMidiFilterProcessor>();
    lp.filter = filter.get();
    lp.filterNode = graph.addNode (std::move (filter));

    auto gain = std::make_unique<GainPanProcessor> (true);
    gain->duckEngine=&engine;
    lp.gain = gain.get();
    lp.dryGate=graph.addNode(std::make_unique<GainPanProcessor>());
    lp.preFaderNode = graph.addNode (std::make_unique<GainPanProcessor>());
    lp.gainNode = graph.addNode (std::move (gain));

    // Live MIDI reaches a part through the engine node, never around it: one path in means
    // the engine sees everything the rack hears (external clock included).
    graph.addConnection ({ { engineNode->nodeID, midiChannel },
                           { lp.filterNode->nodeID, midiChannel } });

    applyPartToLive (part, lp);
    live[part.partId] = lp;
    rewireAudio();
}

void InstrumentRackHost::connectAudio (juce::AudioProcessorGraph::Node* from,
                                       juce::AudioProcessorGraph::Node* to)
{
    connectAudioPair (from, 0, from->getProcessor()->getTotalNumOutputChannels() >= 2, to);
}

void InstrumentRackHost::connectAudioPair (juce::AudioProcessorGraph::Node* from, int firstChannel,
                                           bool stereo, juce::AudioProcessorGraph::Node* to)
{
    // One stereo pair remains the rack's currency: a mono source feeds both sides, a mono
    // destination sums both sides, several sources into one destination sum on its inputs.
    // The output IO node reports its channels only once the graph is prepared, and the rack
    // is always stereo out — so it is pinned rather than asked.
    const auto ins  = to == audioOutNode.get()
                        ? 2
                        : juce::jmax (1, to->getProcessor()->getTotalNumInputChannels());
    const auto sourceRight = stereo ? firstChannel + 1 : firstChannel;

    if (ins >= 2)
    {
        graph.addConnection ({ { from->nodeID, firstChannel }, { to->nodeID, 0 } },
                             juce::AudioProcessorGraph::UpdateKind::none);
        graph.addConnection ({ { from->nodeID, sourceRight },  { to->nodeID, 1 } },
                             juce::AudioProcessorGraph::UpdateKind::none);
    }
    else
    {
        graph.addConnection ({ { from->nodeID, firstChannel }, { to->nodeID, 0 } },
                             juce::AudioProcessorGraph::UpdateKind::none);
        if (sourceRight != firstChannel)
            graph.addConnection ({ { from->nodeID, sourceRight }, { to->nodeID, 0 } },
                                 juce::AudioProcessorGraph::UpdateKind::none);
    }
}

void InstrumentRackHost::connectAudioToOutputPair (juce::AudioProcessorGraph::Node* from, int pair)
{
    // The output IO node reports its channels only once the graph is prepared, so the pair
    // count comes from the model rather than from the node — the same reason connectAudio
    // pins the output at stereo.
    if (pair < 0 || pair > 7) return;
    if (pair == listenPair && pair != physicalOutputPair(0) && from != monitorMix.get() && from != listenTap.get() && from != practiceClickNode.get())
    {
        connectAudio (from, monitorMix.get());
        return;
    }
    if (pair >= 0 && pair < 8)
        connectAudio (from, outputStages[(size_t)pair].get());
}

void InstrumentRackHost::destroyAuxNodes (LivePart& lp)
{
    if (lp.ducker) graph.removeNode (lp.ducker->nodeID);
    for (const auto& node : lp.laneOutputs)
        if (node) graph.removeNode (node->nodeID);
    if (lp.dryGate != nullptr) graph.removeNode(lp.dryGate->nodeID);
    if (lp.chainOutputNode != nullptr) graph.removeNode(lp.chainOutputNode->nodeID);
    if (lp.inputTrimNode != nullptr)
        graph.removeNode (lp.inputTrimNode->nodeID);
    for (auto& [returnId, node] : lp.sendNodes)
    {
        juce::ignoreUnused (returnId);
        graph.removeNode (node->nodeID);
    }
    lp.sendNodes.clear();

    for (auto& [pairIndex, node] : lp.extraOutNodes)
    {
        juce::ignoreUnused (pairIndex);
        graph.removeNode (node->nodeID);
    }
    lp.extraOutNodes.clear();
    for(const auto& [_,node]:lp.extraSendNodes)graph.removeNode(node->nodeID);
    lp.extraSendNodes.clear();

    if (lp.midiSendNode != nullptr)
    {
        graph.removeNode (lp.midiSendNode->nodeID);
        lp.midiSendNode = nullptr;
        lp.midiSend = nullptr;
    }
}

void InstrumentRackHost::syncAuxNodes()
{
    // Return levels: one gain per chain, alive exactly as long as its chain.
    for (auto it = returnLevelNodes.begin(); it != returnLevelNodes.end();)
    {
        if (model.findReturn (it->first) == nullptr)
        {
            graph.removeNode (it->second->nodeID);
            it = returnLevelNodes.erase (it);
        }
        else
            ++it;
    }
    for (const auto& chain : model.returns)
    {
        auto& node = returnLevelNodes[chain.returnId];
        if (node == nullptr)
            node = graph.addNode (std::make_unique<GainPanProcessor> (true,nullptr,false,true));
        static_cast<GainPanProcessor*>(node->getProcessor())->feedbackTap()->setNotch (
            chain.outputPair>0 && physicalOutputPair(chain.outputPair)!=physicalOutputPair(0) ? chain.feedbackNotchHz : 0);
    }

    // Bus faders: the same life cycle, one per group bus.
    for (auto it = busLevelNodes.begin(); it != busLevelNodes.end();)
    {
        if (model.findBus (it->first) == nullptr)
        {
            graph.removeNode (it->second->nodeID);
            it = busLevelNodes.erase (it);
        }
        else
            ++it;
    }
    for (const auto& bus : model.buses)
    {
        auto& node = busLevelNodes[bus.busId];
        if (node == nullptr)
            node = graph.addNode (std::make_unique<GainPanProcessor> (true));
    }

    for (auto& [partId, lp] : live)
    {
        const auto* part = model.findPart (partId);
        if (part == nullptr)
            continue;

        // Send gains per (part, return) the model still names.
        for (auto it = lp.sendNodes.begin(); it != lp.sendNodes.end();)
        {
            bool wanted = false;
            for (const auto& send : part->sends)
                wanted = wanted || send.returnId == it->first;
            if (! wanted)
            {
                graph.removeNode (it->second->nodeID);
                it = lp.sendNodes.erase (it);
            }
            else
                ++it;
        }
        for (const auto& send : part->sends)
        {
            auto& node = lp.sendNodes[send.returnId];
            if (node == nullptr)
                node = graph.addNode (std::make_unique<GainPanProcessor>(true));
        }

        for(auto it=lp.extraSendNodes.begin();it!=lp.extraSendNodes.end();)
        {
            const bool wanted=std::any_of(part->extraOuts.begin(),part->extraOuts.end(),[&](const auto& x){
                return x.pairIndex==it->first && model.findReturn(x.sendReturn)!=nullptr;
            });
            if(wanted){++it;continue;}
            graph.removeNode(it->second->nodeID);it=lp.extraSendNodes.erase(it);
        }
        // Extra-out gains per routed pair.
        for (auto it = lp.extraOutNodes.begin(); it != lp.extraOutNodes.end();)
        {
            bool wanted = false;
            for (const auto& extra : part->extraOuts)
                wanted = wanted || extra.pairIndex == it->first;
            if (! wanted)
            {
                graph.removeNode (it->second->nodeID);
                it = lp.extraOutNodes.erase (it);
            }
            else
                ++it;
        }
        for (const auto& extra : part->extraOuts)
        {
            if(model.findReturn(extra.sendReturn) && !lp.extraSendNodes.count(extra.pairIndex))
                lp.extraSendNodes[extra.pairIndex]=graph.addNode(std::make_unique<GainPanProcessor>(true));
            auto& node = lp.extraOutNodes[extra.pairIndex];
            if (node == nullptr)
                node = graph.addNode (std::make_unique<GainPanProcessor>(true));
        }

        const bool publish=!part->liveInput && std::any_of(model.parts.begin(),model.parts.end(),
            [&](const auto& dest){return dest.midiSourcePartId==part->partId;});
        lp.filter->publishChainOutput(publish);
        if (publish && lp.chainOutputNode==nullptr)
        {
            lp.chainOutputNode=graph.addNode(std::make_unique<PartChainOutput>(lp.filterNode));
            graph.addConnection({{lp.filterNode->nodeID,midiChannel},{lp.chainOutputNode->nodeID,midiChannel}},
                                juce::AudioProcessorGraph::UpdateKind::none);
        }
        else if (!publish && lp.chainOutputNode!=nullptr)
        {
            graph.removeNode(lp.chainOutputNode->nodeID);
            lp.chainOutputNode=nullptr;
        }
        // The hardware MIDI sender comes and goes with the part's role.
        if (part->hardware && lp.midiSendNode == nullptr)
        {
            auto sender = std::make_unique<MidiSendProcessor>();
            lp.midiSend = sender.get();
            lp.midiSendNode = graph.addNode (std::move (sender));
        }
        else if (! part->hardware && lp.midiSendNode != nullptr)
        {
            graph.removeNode (lp.midiSendNode->nodeID);
            lp.midiSendNode = nullptr;
            lp.midiSend = nullptr;
        }
        if (lp.midiSend != nullptr)
            lp.midiSend->setOutChannel (part->midiOutChannel);
    }
}

juce::AudioProcessorGraph::Node* InstrumentRackHost::insertNode (const EffectSlot& slot)
{
    const auto liveEffect = liveEffects.find (slot.effectId);
    if (liveEffect != liveEffects.end() && liveEffect->second.node != nullptr)
        return liveEffect->second.node.get();
    if (!slot.failSilent || slot.bypassed) return nullptr;
    auto& node = missingSilentInserts[slot.effectId];
    if (node == nullptr)
    {
        auto silence = std::make_unique<GainPanProcessor>();
        silence->setVolumePan (0.0f, 0.0f, false);
        node = graph.addNode (std::move (silence));
    }
    return node.get();
}

void InstrumentRackHost::rewireAudio()
{
    syncAuxNodes();
    for (auto it = missingSilentInserts.begin(); it != missingSilentInserts.end();)
    {
        const auto* slot = model.findEffect (it->first);
        const auto loaded = liveEffects.find (it->first);
        if (slot && slot->failSilent && !slot->bypassed && (loaded == liveEffects.end() || loaded->second.node == nullptr))
        { ++it; continue; }
        graph.removeNode (it->second->nodeID);
        it = missingSilentInserts.erase (it);
    }

    // Every audio connection in this graph belongs to the one path this rebuilds (MIDI wires
    // ride the dedicated channel index), so drop-and-rebuild keeps the whole topology in one
    // readable place instead of tracking edits wire by wire.
    std::set<juce::uint32> effectNodes;
    for (const auto& [id, effect] : liveEffects)
        if (effect.node != nullptr) effectNodes.insert (effect.node->nodeID.uid);
    for (const auto& connection : graph.getConnections())
        if (connection.source.channelIndex != midiChannel || effectNodes.count (connection.destination.nodeID.uid) || effectNodes.count(connection.source.nodeID.uid))
            graph.removeConnection (connection, juce::AudioProcessorGraph::UpdateKind::none);

    // Master chain first, because everything downstream of the parts needs its head: part
    // gains, extra outs and return tails all sum there (or at the output while it is empty).
    juce::Array<juce::AudioProcessorGraph::Node*> masterNodes;
    for (const auto& slot : model.masterEffects)
        if (auto* node = insertNode (slot))
            masterNodes.add (node);

    // The master chain runs into the Performance fader, and the fader is pair 0's output.
    // Parts routed to another pair skip both, which is what "multi-output" means to a DAW.
    static_cast<GainPanProcessor*> (masterGainNode->getProcessor())
        ->setVolumePan (model.masterLevel, 0.0f, true);
    static_cast<GainPanProcessor*> (masterGainNode->getProcessor())->setMasterEq (model.masterEq);
    auto* masterSink = masterNodes.isEmpty() ? masterGainNode.get() : masterNodes.getFirst();

    static_cast<GainPanProcessor*>(masterGainNode->getProcessor())->feedbackTap()->setNotch (model.masterNotchHz);
    connectAudio (backingNode.get(), masterSink);

    // Group buses: every head exists before anything connects, so a bus feeding another bus
    // needs no ordering pass — the destinations are resolved once all the nodes are there.
    std::map<juce::String, juce::AudioProcessorGraph::Node*> busHeads;
    std::map<juce::String, juce::AudioProcessorGraph::Node*> busTails;
    for (const auto& bus : model.buses)
    {
        auto* levelNode = busLevelNodes[bus.busId].get();
        if (levelNode == nullptr)
            continue;

        juce::Array<juce::AudioProcessorGraph::Node*> fx;
        for (const auto& slot : bus.effects)
            if (auto* node = insertNode (slot))
                fx.add (node);

        busHeads[bus.busId] = fx.isEmpty() ? levelNode : fx.getFirst();
        busTails[bus.busId] = levelNode;

        for (int i = 0; i + 1 < fx.size(); ++i)
            connectAudio (fx[i], fx[i + 1]);
        if (! fx.isEmpty())
            connectAudio (fx.getLast(), levelNode);
    }

    // Where each bus lands: another bus's head, or the master. The model refuses cycles when
    // the routing is made, and this refuses them again — a manifest edited by hand must not
    // be able to build a feedback loop in an audio graph.
    for (const auto& bus : model.buses)
    {
        const auto tail = busTails.find (bus.busId);
        if (tail == busTails.end())
            continue;

        auto* destination = masterSink;
        if (bus.destinationBusId.isNotEmpty()
            && ! model.busRoutingWouldLoop (bus.busId, bus.destinationBusId))
            if (const auto head = busHeads.find (bus.destinationBusId); head != busHeads.end())
                destination = head->second;

        connectAudio (tail->second, destination);
    }

    // Return chains: sends sum into the chain's head (its first loaded effect, else its
    // level gain), run the effects in order, and the level gain rejoins the master path.
    std::map<juce::String, juce::AudioProcessorGraph::Node*> returnHeads;
    for (const auto& chain : model.returns)
    {
        auto* levelNode = returnLevelNodes[chain.returnId].get();

        juce::Array<juce::AudioProcessorGraph::Node*> fx;
        for (const auto& slot : chain.effects)
            if (auto* node = insertNode (slot))
                fx.add (node);

        returnHeads[chain.returnId] = fx.isEmpty() ? levelNode : fx.getFirst();
        for (int i = 0; i + 1 < fx.size(); ++i)
            connectAudio (fx[i], fx[i + 1]);
        if (! fx.isEmpty())
            connectAudio (fx.getLast(), levelNode);
        if (chain.outputPair == 0)
            connectAudio (levelNode, masterSink);
        else if (chain.outputPair < model.outputPairs)
            connectAudioToOutputPair (levelNode, physicalOutputPair(chain.outputPair));
    }

    // Per part: the audio source is the loaded instrument (software) or the configured
    // audio-return input channels (hardware) → inserts in slot order → the part's gain. A
    // part with neither leaves its chain idle rather than wiring effects to nothing.
    for (auto& [partId, lp] : live)
    {
        const auto* part = model.findPart (partId);
        if (part == nullptr)
            continue;

        // What feeds the part's filter: the keyboard through the engine, or another part's
        // chain output. MIDI wires survive the audio drop-and-rebuild above, so this one is
        // swapped by hand — every candidate feed removed, then the one that applies added.
        // A source that is not live (its part gone mid-rebuild) or would loop falls back to
        // the keyboard, which is the only feed that is always there.
        graph.removeConnection ({ { engineNode->nodeID, midiChannel },
                                  { lp.filterNode->nodeID, midiChannel } },
                                juce::AudioProcessorGraph::UpdateKind::none);
        for (const auto& [otherId, other] : live)
            if (otherId != partId && other.chainOutputNode!=nullptr)
                graph.removeConnection ({ { other.chainOutputNode->nodeID, midiChannel },
                                          { lp.filterNode->nodeID, midiChannel } },
                                        juce::AudioProcessorGraph::UpdateKind::none);

        const LivePart* source = nullptr;
        if (part->midiSourcePartId.isNotEmpty()
            && ! model.midiRoutingWouldLoop (partId, part->midiSourcePartId))
            source = findLive (part->midiSourcePartId);

        const auto* sourcePart=model.findPart(part->midiSourcePartId);
        juce::AudioProcessorGraph::Node* generator=nullptr;
        if (sourcePart && sourcePart->liveInput && sourcePart->enabled)
            for (const auto& fx : sourcePart->effects)
            {
                const auto it=liveEffects.find(fx.effectId);
                if (!fx.bypassed && it!=liveEffects.end() && it->second.node!=nullptr
                    && it->second.node->getProcessor()->producesMidi()) generator=it->second.node.get();
            }
        const auto generatorId=generator ? generator->nodeID.uid : 0;
        if (lp.generatorId!=0 && lp.generatorId!=generatorId) lp.filter->requestPanic();
        lp.generatorId=generatorId;
        auto* sourceOutput=source && source->chainOutputNode!=nullptr ? source->chainOutputNode.get() : generator;
        if (! part->liveInput && sourceOutput)
            graph.addConnection ({ { sourceOutput->nodeID, midiChannel },
                                   { lp.filterNode->nodeID, midiChannel } },
                                 juce::AudioProcessorGraph::UpdateKind::none);
        else if (! part->liveInput && (!sourcePart || !sourcePart->liveInput))
            graph.addConnection ({ { engineNode->nodeID, midiChannel },
                                   { lp.filterNode->nodeID, midiChannel } },
                                 juce::AudioProcessorGraph::UpdateKind::none);

        if (part->hardware)
        {
            if (lp.midiSendNode != nullptr)
                graph.addConnection ({ { lp.filterNode->nodeID, midiChannel },
                                       { lp.midiSendNode->nodeID, midiChannel } },
                                     juce::AudioProcessorGraph::UpdateKind::none);
        }
        else if (lp.instrumentNode != nullptr)
            graph.addConnection ({ { lp.filterNode->nodeID, midiChannel },
                                   { lp.instrumentNode->nodeID, midiChannel } },
                                 juce::AudioProcessorGraph::UpdateKind::none);

        std::array<juce::Array<juce::AudioProcessorGraph::Node*>,2> inserts;
        bool parallel = false;
        for (const auto& slot : part->effects)
        {
            parallel |= slot.laneB;
            if (auto* node = insertNode (slot))
            {
                inserts[slot.laneB ? 1 : 0].add (node);
                if (part->liveInput && source && source->chainOutputNode && node->getProcessor()->acceptsMidi())
                    graph.addConnection ({{source->chainOutputNode->nodeID, midiChannel}, {node->nodeID, midiChannel}},
                                         juce::AudioProcessorGraph::UpdateKind::none);
            }
        }

        // A missing or empty lane passes dry. Both paths meet before the fader and all its taps.
        const bool inputPart = part->hardware || part->liveInput;
        const bool inputAvailable = inputPart && part->audioReturnChannel >= 0
            && part->audioReturnChannel + int(part->audioReturnStereo) < audioInNode->getProcessor()->getTotalNumOutputChannels();
        const bool feeding = auditionPartId == partId || inputAvailable || (!inputPart && lp.instrumentNode);
        for (int lane = 0; lane < (parallel ? 2 : 1); ++lane)
        {
            auto* end = lp.preFaderNode.get();
            if (parallel)
            {
                auto& output = lp.laneOutputs[lane];
                if (!output) output = graph.addNode (std::make_unique<GainPanProcessor>(), {},
                                                     juce::AudioProcessorGraph::UpdateKind::none);
                end = output.get();
                static_cast<GainPanProcessor*>(end->getProcessor())->setVolumePan (
                    lane == 0 ? 1.f-part->insertBlend : part->insertBlend, 0.f, true);
                connectAudio (end, lp.preFaderNode.get());
            }
            const auto& path = inserts[lane];
            auto* head = path.isEmpty() ? end : path.getFirst();
            if (auditionPartId == partId) connectAudio (auditionNode.get(), head);
            if (inputAvailable)
            {
                if (lane == 0 || !lp.inputTrimNode)
                    connectAudioPair (audioInNode.get(), part->audioReturnChannel, part->audioReturnStereo,
                                      lp.inputTrimNode ? lp.inputTrimNode.get() : head);
                if (lp.inputTrimNode) connectAudio (lp.inputTrimNode.get(), head);
            }
            else if (!inputPart && lp.instrumentNode) connectAudio (lp.instrumentNode.get(), head);
            for (int n = 1; n < path.size(); ++n) connectAudio (path[n-1], path[n]);
            if (feeding && !path.isEmpty()) connectAudio (path.getLast(), end);
        }
        if (feeding)
        {
            auto* sourcePart = part->duckSourcePartId != partId ? findLive (part->duckSourcePartId) : nullptr;
            auto* main = lp.preFaderNode.get();
            if (sourcePart)
            {
                if (!lp.ducker) lp.ducker = graph.addNode (std::make_unique<PartDucker>(), {},
                                                            juce::AudioProcessorGraph::UpdateKind::none);
                static_cast<PartDucker*>(lp.ducker->getProcessor())->setDepth (part->duckDepthDb);
                connectAudio (main, lp.ducker.get());
                // Key from before either part's ducker. Reciprocal assignments are acyclic.
                for (int side = 0; side < 2; ++side)
                    graph.addConnection ({{sourcePart->preFaderNode->nodeID, side}, {lp.ducker->nodeID, 2+side}},
                                         juce::AudioProcessorGraph::UpdateKind::none);
                main = lp.ducker.get();
            }
            connectAudio (main, lp.gainNode.get());
        }

        // Pair 0 is the master path; any other pair leaves straight through the output node,
        // unprocessed by the master chain and untouched by the Performance fader. On the
        // main pair a part joins its group bus when it names one — that is the whole of
        // "these two instruments become one thing I then process".
        connectAudio(lp.gainNode.get(),lp.dryGate.get());
        const auto pair = part->outputPair;
        if (pair == 0)
        {
            auto* destination = masterSink;
            if (part->destinationBusId.isNotEmpty())
                if (const auto head = busHeads.find (part->destinationBusId); head != busHeads.end())
                    destination = head->second;
            connectAudio (lp.dryGate.get(), destination);
        }
        else if (pair < model.outputPairs)
        {
            connectAudioToOutputPair (lp.dryGate.get(), physicalOutputPair(pair));
        }

        // Post-fader sends: the part's gain output, scaled per send, into each return head.
        for (const auto& send : part->sends)
            if (const auto nodeIt = lp.sendNodes.find (send.returnId);
                nodeIt != lp.sendNodes.end())
                if (const auto headIt = returnHeads.find (send.returnId);
                    headIt != returnHeads.end())
                {
                    connectAudio (send.preFader ? lp.preFaderNode.get() : lp.gainNode.get(), nodeIt->second.get());
                    connectAudio (nodeIt->second.get(), headIt->second);
                }

        // Explicit multi-output pairs, straight to the master path with their own gain —
        // the main pair keeps the inserts and the fader.
        if (! part->hardware && lp.instrumentNode != nullptr)
        {
            const auto channels = lp.instrumentNode->getProcessor()->getTotalNumOutputChannels();
            for (const auto& extra : part->extraOuts)
                if (const auto it = lp.extraOutNodes.find (extra.pairIndex);
                    it != lp.extraOutNodes.end() && extra.pairIndex * 2 < channels)
                {
                    connectAudioPair (lp.instrumentNode.get(), extra.pairIndex * 2,
                                      extra.pairIndex * 2 + 1 < channels, it->second.get());
                    auto send=lp.extraSendNodes.find(extra.pairIndex);auto ret=returnHeads.find(extra.sendReturn);
                    if(send!=lp.extraSendNodes.end() && ret!=returnHeads.end()){
                        connectAudio(it->second.get(),send->second.get());connectAudio(send->second.get(),ret->second);
                    }
                    auto head=busHeads.find(extra.destinationBusId);
                    connectAudio (it->second.get(),head==busHeads.end()?masterSink:head->second);
                }
        }
    }

    // With no part named — or a named part that has since gone — the preview joins the master
    // chain instead. That is a preview rather than a rehearsal (no inserts, no fader, no sends
    // of the part it is destined for), and the difference is worth being honest about.
    if (auditionPartId.isEmpty() || findLive (auditionPartId) == nullptr)
        connectAudio (auditionNode.get(), masterSink);

    // Master serial hops, tail into the fader, fader into output pair 0.
    for (int i = 0; i + 1 < masterNodes.size(); ++i)
        connectAudio (masterNodes[i], masterNodes[i + 1]);
    if (! masterNodes.isEmpty())
        connectAudio (masterNodes.getLast(), masterGainNode.get());
    if (practiceClickPair >= 1 && practiceClickPair != physicalOutputPair(0) && graph.getTotalNumOutputChannels() >= (practiceClickPair + 1) * 2)
        connectAudioToOutputPair (practiceClickNode.get(), practiceClickPair);
    connectAudioToOutputPair (masterGainNode.get(), physicalOutputPair(0));
    if (identPair >= 0 && identPair < 8) connectAudio (identOutputNode.get(),outputStages[(size_t)identPair].get());
    if (externalListen || (listenPair > 0 && listenPair != physicalOutputPair(0) && graph.getTotalNumOutputChannels() >= 2 * (listenPair + 1)))
    {
        const auto sourceWires = graph.getConnections();
        for (int i=listenIds.size(); --i>=0;)
        {
            const auto& id = listenIds[i];
            juce::AudioProcessorGraph::Node* tap = nullptr;
            if (auto* lp = findLive(id)) tap = lp->preFaderNode.get();
            else if (id == "@master") tap = masterGainNode.get();
            else if (auto bus = busLevelNodes.find(id); bus != busLevelNodes.end()) tap = bus->second.get();
            else if (auto ret = returnLevelNodes.find(id); ret != returnLevelNodes.end()) tap = ret->second.get();
            if (!tap) { listenIds.remove(i); continue; }
            // Copy each selected strip's pre-fader input to the headphone summing node.
            for (const auto& wire : sourceWires)
                if (wire.destination.nodeID == tap->nodeID && wire.destination.channelIndex != midiChannel)
                    graph.addConnection ({wire.source, {listenTap->nodeID,wire.destination.channelIndex}},
                                         juce::AudioProcessorGraph::UpdateKind::none);
        }
        if (!externalListen && !listenIds.isEmpty()) connectAudioToOutputPair(listenTap.get(),listenPair);
        static_cast<GainPanProcessor*> (monitorMix->getProcessor())->setVolumePan(listenIds.isEmpty()?1.0f:0.25f,0,true);
        connectAudioToOutputPair (monitorMix.get(), listenPair);
    }

    // Attach after Listen has copied its taps. Speech goes only to this monitor's
    // gain and protected output. A changed route cancels a held press.
    if (talkReturn.isNotEmpty())
    {
        const auto* ret = model.findReturn (talkReturn);
        const auto node = returnLevelNodes.find (talkReturn);
        if (ret && node != returnLevelNodes.end() && ret->outputPair > 0
            && physicalOutputPair (ret->outputPair) == talkPair && physicalOutputPair (0) != talkPair
            && juce::isPositiveAndBelow (talkInput,graph.getTotalNumInputChannels())
            && 2*talkPair+1 < graph.getTotalNumOutputChannels())
            connectAudioPair (audioInNode.get(),talkInput,false,node->second.get());
        else talkReturn.clear();
    }

    for (int pair=0; pair<juce::jmin (8, graph.getTotalNumOutputChannels()/2); ++pair)
    {
        auto* stage = outputStages[(size_t)pair].get();
        static_cast<GainPanProcessor*> (stage->getProcessor())->setVolumePan (model.outputLevels[(size_t)pair], 0, true);
        for (int side=0; side<2; ++side)
            graph.addConnection ({{stage->nodeID,side},{audioOutNode->nodeID,2*pair+side}},
                                 juce::AudioProcessorGraph::UpdateKind::none);
    }
    for(const auto& wire:tailWires)
        graph.addConnection(wire,juce::AudioProcessorGraph::UpdateKind::none);
    applyMixerState();
    graph.rebuild();
}

void InstrumentRackHost::refreshShowTranspose()
{
    for (auto& entry : live)
        entry.second.filter->setShowTranspose (model.setlist.playingTranspose());
}

void InstrumentRackHost::applyPartToLive (const RackPart& part, LivePart& lp)
{
    lp.filter->setShowTranspose (model.setlist.playingTranspose());
    lp.filter->getCore().setRules (part.midi);
    lp.filter->setPartInputChannel (part.midi.channel);
    lp.filter->setPartEnabled (part.enabled);
}

void InstrumentRackHost::applyMixerState()
{
    const auto soloed=[](const auto& strips)
    { return std::any_of(strips.begin(),strips.end(),[](const auto& strip){return strip.solo;}); };
    const bool sourceSolo=soloed(model.parts) || soloed(model.buses);
    const bool returnSolo=soloed(model.returns);
    const bool anySolo=sourceSolo || returnSolo;
    std::set<juce::String> audibleBuses;
    const auto visitBusPath=[&](juce::String id,const auto& visit)
    {
        for (int depth=0;id.isNotEmpty() && depth<model.buses.size();++depth)
        {
            const auto* bus=model.findBus(id);
            if (!bus) break;
            visit(*bus);
            id=bus->destinationBusId;
        }
    };
    if (anySolo)
        for (const auto& bus:model.buses)
            if (bus.solo) visitBusPath(bus.busId,[&](const auto& parent){audibleBuses.insert(parent.busId);});
    for (const auto& part:model.parts)
    {
        auto* lp=findLive(part.partId);
        if (!lp) continue;
        const auto bus=part.outputPair==0 ? part.destinationBusId : juce::String();
        bool dry=!anySolo || part.solo;
        if (anySolo)
        {
            visitBusPath(bus,[&](const auto& parent){dry |= parent.solo;});
            if (dry) visitBusPath(bus,[&](const auto& parent){audibleBuses.insert(parent.busId);});
        }
        const bool enabled=part.enabled && !part.mute;
        const bool feeding=enabled && (dry || returnSolo);
        lp->gain->setVolumePan(part.volume,part.pan,feeding);
        static_cast<GainPanProcessor*>(lp->preFaderNode->getProcessor())->setVolumePan(1,0,feeding);
        static_cast<GainPanProcessor*>(lp->dryGate->getProcessor())->setVolumePan(1,0,dry);
        for (const auto& send:part.sends)
            if (auto node=lp->sendNodes.find(send.returnId);node!=lp->sendNodes.end())
            {
                const auto* ret=model.findReturn(send.returnId);
                static_cast<GainPanProcessor*>(node->second->getProcessor())->setVolumePan(send.level,send.pan,dry || (ret && ret->solo));
            }
        for (const auto& extra:part.extraOuts)
            if (auto node=lp->extraOutNodes.find(extra.pairIndex);node!=lp->extraOutNodes.end())
            {
                bool hears=!anySolo || part.solo;
                visitBusPath(extra.destinationBusId,[&](const auto& bus){hears|=bus.solo;});
                if(hears) visitBusPath(extra.destinationBusId,[&](const auto& bus){audibleBuses.insert(bus.busId);});
                static_cast<GainPanProcessor*>(node->second->getProcessor())->setVolumePan(extra.gain,extra.pan,enabled && hears);
                if(auto send=lp->extraSendNodes.find(extra.pairIndex);send!=lp->extraSendNodes.end())
                    static_cast<GainPanProcessor*>(send->second->getProcessor())->setVolumePan(extra.sendLevel,0,true);
            }
    }
    for (const auto& bus:model.buses)
        if (auto it=busLevelNodes.find(bus.busId);it!=busLevelNodes.end())
            static_cast<GainPanProcessor*>(it->second->getProcessor())->setVolumePan(bus.level,0,!bus.mute && (!anySolo || audibleBuses.count(bus.busId)));
    for (const auto& ret:model.returns)
        if (auto it=returnLevelNodes.find(ret.returnId);it!=returnLevelNodes.end())
            static_cast<GainPanProcessor*>(it->second->getProcessor())->setVolumePan(ret.level,0,!ret.mute && (!anySolo || sourceSolo || ret.solo));
}

void InstrumentRackHost::notifyInstrumentWillBeRemoved (const juce::String& partId, const LivePart& lp)
{
    if (onInstrumentWillBeRemoved != nullptr && lp.instrumentNode != nullptr)
        onInstrumentWillBeRemoved (partId, *unwrap (lp.instrumentNode->getProcessor()));
}

void InstrumentRackHost::refreshStateBlob (RackPart& part, juce::String* error, bool* incomplete)
{
    if (auto* live = findLive(part.partId); live && live->workingSound)
        part.stateBlobBase64 = *live->workingSound;
    else if (auto* lp = findLive (part.partId); lp != nullptr && lp->instrumentNode != nullptr)
        captureBlob (*lp->instrumentNode->getProcessor(), part.stateBlobBase64, error, incomplete);
}

} // namespace conspire::host
