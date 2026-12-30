// The live rack: the document's edits, kept matched by an engine of units and render plans.

#include "Engine.h"
#include "Read.h"

#include <cr/RackHost.h>

#include <cb/Files.h>

#include <algorithm>
#include <set>
#include <tuple>

namespace cr
{

using namespace engine;

namespace
{
    std::shared_ptr<GainUnit> gainUnit (bool meter = false)
    {
        GainStage::Options options;
        options.meter = meter;
        return std::make_shared<GainUnit> (options);
    }

    std::string trimmedName (const std::string& name, std::size_t length)
    {
        return read::trimmed (name, length);
    }

    /** A processor's state as base64; on failure the blob is left as it was. */
    void captureBlob (ProcessorUnit& unit, std::string& blob, std::string* error, bool* incomplete = nullptr)
    {
        auto* processor = unit.available();
        if (processor == nullptr)
        {
            if (error) *error = "A loaded plug-in is unavailable.";
            if (incomplete) *incomplete = true;
            return;
        }
        std::vector<std::uint8_t> state;
        unit.guarded ([&] { state = processor->getState(); });
        if (unit.available() == nullptr)
        {
            if (error) *error = "A plug-in failed to return its state.";
            if (incomplete) *incomplete = true;
            return;
        }
        blob = cb::toBase64 (std::string_view (reinterpret_cast<const char*> (state.data()), state.size()));
    }

    /** Hands a saved state to a processor; false when it cannot be decoded, the processor refused
        it, or the processor threw. */
    bool restoreBlob (ProcessorUnit& unit, const std::string& base64)
    {
        const auto decoded = cb::fromBase64 (base64);
        if (! decoded) return false;
        bool taken = false;
        unit.guarded ([&] { taken = unit.processor->trySetState (reinterpret_cast<const std::uint8_t*> (decoded->data()), decoded->size()); });
        return taken && ! unit.isDisabled();
    }
}

// -- the live side ---------------------------------------------------------------------------------

struct RackHost::Runtime
{
    struct LivePart
    {
        std::shared_ptr<PartMidiUnit> midi = std::make_shared<PartMidiUnit>();
        std::shared_ptr<PartMidiStage> stage;
        std::shared_ptr<GainUnit> inputTrim;
        std::shared_ptr<GainUnit> preFader = gainUnit(), gain = gainUnit (true), dryGate = gainUnit();
        std::shared_ptr<DuckerUnit> ducker;
        std::array<std::shared_ptr<GainUnit>, 2> laneOutputs;
        std::shared_ptr<InstrumentUnit> instrument;
        std::shared_ptr<MidiSendUnit> midiSend;
        // The plug-in's own MIDI out, to the port the part names. Kept while the part lives, so
        // its sink outlasts a reload; wired only while the instrument says it sends MIDI.
        std::shared_ptr<MidiSendUnit> pluginMidiSend = std::make_shared<MidiSendUnit> (MidiSend::Mode::asSent);
        const Unit* pluginMidiFrom = nullptr;
        std::map<std::string, std::shared_ptr<GainUnit>> sendNodes;
        std::map<int, std::shared_ptr<GainUnit>> extraOutNodes, extraSendNodes;
        const Unit* generator = nullptr;
        int loadGeneration = 0;
        std::optional<std::string> markedSound, workingSound;
    };

    struct LiveEffect
    {
        std::shared_ptr<EffectUnit> node;
        int loadGeneration = 0;
    };

    std::map<std::string, LivePart> live;
    std::map<std::string, LiveEffect> liveEffects;
    std::map<std::string, std::shared_ptr<GainUnit>> missingSilentInserts, returnLevelNodes, busLevelNodes;
    std::shared_ptr<GainUnit> masterGain;
    std::shared_ptr<PlayerUnit> audition = std::make_shared<PlayerUnit>(), practiceClick = std::make_shared<PlayerUnit>(),
                                identOutput = std::make_shared<PlayerUnit>();
    std::shared_ptr<GainUnit> listenTap = std::make_shared<GainUnit>(), monitorMix = std::make_shared<GainUnit>();
    std::shared_ptr<InstrumentUnit> backing;
    // The engine hook and listen sinks, once given, live as long as the rack: the audio thread
    // reads them through raw pointers.
    std::atomic<PerformanceHook*> hook { nullptr };
    std::vector<std::shared_ptr<PerformanceHook>> hooks;
    std::vector<std::shared_ptr<ListenSink>> sinks;
    std::array<std::shared_ptr<GainUnit>, 8> outputStages;
    std::array<int, 8> physicalOutputs;
    int graphLatency = 0;
    // The delay lines of the plan published last, which the next plan carries over (DelayLines).
    DelayLines delayLines;
    bool standby = false;
    // Only while loadModel runs: the instruments it keeps, which createLiveNodes puts straight
    // back into their parts (with their load tickets), so no plan is ever built without them.
    std::map<std::string, std::pair<std::shared_ptr<InstrumentUnit>, int>> carried;
    unsigned prepareGeneration = 0;

    // Plans: the main thread publishes into `next`; the audio thread takes it, and hands the
    // plan it was playing back through `retired`, which the main thread empties.
    std::atomic<Plan*> next { nullptr };
    Plan* current = nullptr;
    static constexpr unsigned ringSize = 64;
    std::array<Plan*, ringSize> retired {};
    std::atomic<unsigned> retiredWritten { 0 }, retiredRead { 0 };

    Runtime()
    {
        physicalOutputs.fill (-1);
        GainStage::Options master;
        master.meter = true;
        masterGain = std::make_shared<GainUnit> (master);
        for (auto& stage : outputStages)
        {
            GainStage::Options options;
            options.meter = true;
            options.limiter = true;
            stage = std::make_shared<GainUnit> (options);
        }
    }

    ~Runtime()
    {
        collect();
        delete next.exchange (nullptr);
        delete current;
    }

    LivePart* find (const std::string& id)
    {
        const auto it = live.find (id);
        return it != live.end() ? &it->second : nullptr;
    }

    const LivePart* find (const std::string& id) const
    {
        const auto it = live.find (id);
        return it != live.end() ? &it->second : nullptr;
    }

    void collect()
    {
        const auto written = retiredWritten.load (std::memory_order_acquire);
        for (auto r = retiredRead.load (std::memory_order_relaxed); r != written; ++r)
        {
            delete retired[r % ringSize];
            retired[r % ringSize] = nullptr;
        }
        retiredRead.store (written, std::memory_order_release);
    }

    /** Audio thread, at the top of a block. */
    void takeNextPlan() noexcept
    {
        if (next.load (std::memory_order_acquire) == nullptr) return;
        const auto written = retiredWritten.load (std::memory_order_relaxed);
        if (current != nullptr && written - retiredRead.load (std::memory_order_acquire) >= ringSize)
            return;   // the main thread is behind: play on with what we have
        auto* plan = next.exchange (nullptr, std::memory_order_acq_rel);
        if (plan == nullptr) return;
        if (current != nullptr)
        {
            retired[written % ringSize] = current;
            retiredWritten.store (written + 1, std::memory_order_release);
        }
        current = plan;
    }
};

RackHost::RackHost() : graph (std::make_unique<Graph> (*this)), runtime (std::make_unique<Runtime>())
{
    GainStage::Options master;
    master.meter = true;
    master.feedback = true;
    master.soundcheck = &soundcheckMeter;
    runtime->masterGain = std::make_shared<GainUnit> (master);
    model = Performance::create();
}

RackHost::~RackHost() = default;

// -- lifecycle ---------------------------------------------------------------------------------------

void RackHost::prepare (double sampleRate, int blockSize, int numInputChannels)
{
    prepared = false;
    collectGarbage();
    delete runtime->next.exchange (nullptr);
    delete runtime->current;
    runtime->current = nullptr;

    currentSampleRate = sampleRate > 0 ? sampleRate : 44100.0;
    currentBlockSize = std::max (1, blockSize);
    inputChannelCount = std::max (0, numInputChannels);
    ++runtime->prepareGeneration;
    runtime->delayLines.clear();   // a new start: nothing in flight is carried into it
    layerRouter.prepare (currentBlockSize);
    if (auto* hook = runtime->hook.load()) hook->prepare (currentSampleRate, currentBlockSize);
    prepared = true;

    // The input side only now knows its channels, and a hardware part's return wires against
    // them, so the routing is rebuilt on every prepare rather than trusted to predate it.
    rewireAudio();
}

void RackHost::release()
{
    prepared = false;
    collectGarbage();
    delete runtime->next.exchange (nullptr);
    delete runtime->current;
    runtime->current = nullptr;
    for (auto& [id, lp] : runtime->live)
        if (lp.instrument) lp.instrument->releaseProcessor();
    for (auto& [id, effect] : runtime->liveEffects)
        if (effect.node) effect.node->releaseProcessor();
}

int RackHost::outputChannels() const
{
    return std::clamp (2 * requiredOutputPairs(), 2, 16);
}

void RackHost::collectGarbage()
{
    runtime->collect();
}

void RackHost::process (const float* const* inputs, int numInputs, float* const* outputs, int numOutputs,
                        const MidiEvents& midiIn, int frames) noexcept
{
    auto& rt = *runtime;
    rt.takeNextPlan();
    auto* plan = rt.current;
    if (plan == nullptr || plan->maxFrames <= 0)
    {
        for (int c = 0; c < numOutputs; ++c)
            if (outputs[c] != nullptr) std::fill (outputs[c], outputs[c] + frames, 0.0f);
        return;
    }

    for (int offset = 0; offset < frames;)
    {
        const int n = std::min (plan->maxFrames, frames - offset);
        plan->blockMidi.clear();
        for (const auto event : midiIn)
        {
            // An event stamped outside the block (late, or before it) is played at the block's
            // nearest edge: dropped, a note-off would leave its note sounding.
            const int time = std::clamp (event.time, 0, frames - 1);
            if (time >= offset && time < offset + n)
                plan->blockMidi.add (time - offset, event.data, event.size);
        }
        if (auto* hook = rt.hook.load (std::memory_order_acquire)) hook->process (n, plan->blockMidi);
        layerRouter.process (plan->blockMidi, plan->layers, plan->layerRevision);
        render (*plan, inputs, numInputs, outputs, numOutputs, offset, n);
        offset += n;
    }
}

std::vector<RackHost::MeterReading> RackHost::drainMeters()
{
    std::vector<MeterReading> readings;
    const auto append = [&readings] (const std::string& id, const std::shared_ptr<GainUnit>& unit)
    {
        if (unit == nullptr) return;
        const auto peak = unit->stage.drainMeter();
        readings.push_back ({ id, peak.left, peak.right, unit->stage.drainReductionDb() });
    };
    for (const auto& part : model.parts)
        if (auto* lp = runtime->find (part.partId))
        {
            append (part.partId, lp->gain);
            for (const auto& [returnId, node] : lp->sendNodes)
                if (const auto* r = model.findReturn (returnId); r && r->outputPair > 0)
                    append ("@send:" + part.partId + "/" + returnId, node);
            if (lp->inputTrim) append ("@input:" + part.partId, lp->inputTrim);
        }
    for (const auto& [id, node] : runtime->busLevelNodes) append (id, node);
    for (const auto& [id, node] : runtime->returnLevelNodes) append (id, node);
    append ("@master", runtime->masterGain);
    for (int i = 0; i < std::min (8, outputChannels() / 2); ++i)
        append ("@output:" + std::to_string (i), runtime->outputStages[(size_t) i]);
    return readings;
}

// -- parts -------------------------------------------------------------------------------------------

std::string RackHost::addPart()
{
    const auto partId = model.addPart();
    createLiveNodes (*model.findPart (partId));
    applyMixerState();
    syncEngineBindings();
    return partId;
}

std::string RackHost::addLiveInput()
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

bool RackHost::bindInputConnection (const std::string& id, const std::string& name, int channel)
{
    auto* part = model.findPart (id);
    if (! part || (! part->liveInput && ! part->hardware) || trimmedName (name, 200).empty() || name.size() > 96
        || channel < -1 || channel + (part->audioReturnStereo ? 1 : 0) > 63)
        return false;
    if (part->inputConnection == name && part->audioReturnChannel == channel) return true;
    part->inputConnection = name;
    part->audioReturnChannel = channel;
    rewireAudio();
    return true;
}

bool RackHost::configureLiveInput (const std::string& id, int channel, bool stereo, float trimDb)
{
    auto* part = model.findPart (id);
    if (part == nullptr || ! part->liveInput || channel < (part->inputConnection.empty() ? 0 : -1)
        || channel > (stereo ? 62 : 63) || ! std::isfinite (trimDb) || trimDb < -24.0f || trimDb > 24.0f)
        return false;
    const bool reroute = part->audioReturnChannel != channel || part->audioReturnStereo != stereo;
    part->audioReturnChannel = channel;
    part->audioReturnStereo = stereo;
    part->inputTrimDb = trimDb;
    if (auto* lp = runtime->find (id); lp != nullptr && lp->inputTrim != nullptr)
        lp->inputTrim->stage.setVolumePan (decibelsToGain (trimDb), 0.0f, true);
    if (reroute) rewireAudio();
    return true;
}

bool RackHost::setInputChannelStrip (const std::string& id, const cv::Value& settings)
{
    auto* part = model.findPart (id);
    auto* lp = runtime->find (id);
    if (! part || ! lp || ! lp->inputTrim) return false;
    double db = part->inputTrimDb;
    if (const auto* trim = read::field (settings, "trimDb"))
    {
        if (! trim->isNumber()) return false;
        db = trim->asNumber();
    }
    if (! std::isfinite (db) || db < -24 || db > 24 || ! part->channelStrip.update (settings)) return false;
    if (part->inputTrimDb != (float) db)
        configureLiveInput (id, part->audioReturnChannel, part->audioReturnStereo, (float) db);
    lp->inputTrim->stage.setChannelStrip (part->channelStrip);
    return true;
}

std::string RackHost::duplicatePart (RackPart copy)
{
    const auto index = model.indexOfPart (copy.partId);
    if (index < 0) return {};
    copy.partId = makeId();
    copy.editorOpen = false;
    for (auto& insert : copy.effects) insert.effectId = makeId();
    for (auto& module : copy.midiChain) module.slotId = makeId();
    model.parts.insert (model.parts.begin() + index + 1, copy);
    createLiveNodes (copy);
    applyMixerState();
    syncEngineBindings();
    return copy.partId;
}

bool RackHost::removePart (const std::string& partId)
{
    auto* lp = runtime->find (partId);
    if (lp == nullptr) return false;

    // The destinations are being destroyed, so forget rather than panic.
    lp->midi->filter.requestClear();
    lp->pluginMidiSend->send.setSink ({});   // but the port is not: what it holds is released
    if (lp->midiSend) lp->midiSend->send.setSink ({});
    if (lp->instrument != nullptr && onInstrumentWillBeRemoved)
        onInstrumentWillBeRemoved (partId, *lp->instrument->processor);

    if (const auto* part = model.findPart (partId))
        for (const auto slots = part->effects; const auto& slot : slots)
            destroyEffectNode (slot.effectId);

    runtime->live.erase (partId);
    model.removePart (partId);
    for (auto& other : model.parts)
    {
        if (other.duckSourcePartId == partId) other.duckSourcePartId.clear();
        if (other.midiSourcePartId != partId) continue;
        other.midiSourcePartId.clear();   // back to the keyboard
        // What the removed part left sounding in this one is never released by the keyboard.
        if (auto* fed = runtime->find (other.partId))
        {
            fed->midi->filter.requestPanic();
            if (fed->stage) fed->stage->requestPanic();
        }
    }
    applyMixerState();
    syncEngineBindings();
    rewireAudio();
    return true;
}

bool RackHost::movePart (const std::string& partId, int newIndex)
{
    // Presentation order only; the layer router's slots follow it, so they are re-bound.
    if (! model.movePart (partId, newIndex)) return false;
    syncEngineBindings();
    return true;
}

bool RackHost::focusPart (const std::string& partId)
{
    if (model.findPart (partId) == nullptr) return false;
    model.focusedPartId = partId;
    return true;
}

int RackHost::partIndexFor (const std::string& partId) const
{
    const auto index = model.indexOfPart (partId);
    return index < LayerRouter::maxParts ? index : -1;
}

void RackHost::syncEngineBindings()
{
    for (size_t i = 0; i < model.parts.size(); ++i)
        if (auto* lp = runtime->find (model.parts[i].partId))
        {
            const int index = (int) i < LayerRouter::maxParts ? (int) i : -1;
            lp->midi->router.store (&layerRouter, std::memory_order_release);
            lp->midi->partIndex.store (index);
            lp->gain->stage.setLayerRouter (&layerRouter, index);
            lp->gain->stage.setPartStage (lp->stage.get());
            if (lp->stage) lp->stage->setPartIndex ((int) i);
        }
    refreshLayerRouting();
}

void RackHost::refreshLayerRouting()
{
    LayerRouter::Configuration config;
    for (const auto& stored : model.layerGroups)
    {
        if (! stored.enabled || config.groupCount >= LayerRouter::maxGroups) continue;
        LayerRouter::Group group;
        group.allocation = stored.allocation == "roundRobin" ? LayerRouter::Allocation::roundRobin
                         : stored.allocation == "leastBusy"  ? LayerRouter::Allocation::leastBusy
                                                               : LayerRouter::Allocation::all;
        group.source = stored.source == "key"        ? LayerRouter::Source::key
                     : stored.source == "cc"         ? LayerRouter::Source::cc
                     : stored.source == "expression" ? LayerRouter::Source::expression
                     : stored.source == "macro"      ? LayerRouter::Source::macro
                                                       : LayerRouter::Source::velocity;
        group.controller = std::clamp (stored.controller, 0, 127);
        group.macroKey = LayerRouter::macroKeyFor (stored.macroId);
        if (group.source == LayerRouter::Source::macro)
            if (const auto* macro = model.findMacro (stored.macroId))
                group.initialSourceValue = macro->value;

        for (const auto& storedMember : stored.members)
        {
            if (group.memberCount >= LayerRouter::maxMembers) break;
            const auto* part = model.findPart (storedMember.partId);
            const auto partIndex = model.indexOfPart (storedMember.partId);
            if (part == nullptr || ! part->midiSourcePartId.empty() || partIndex < 0 || partIndex >= LayerRouter::maxParts)
                continue;
            auto& member = group.members[(size_t) group.memberCount++];
            member.partIndex = partIndex;
            member.minimum = std::clamp (storedMember.minimum, 0.0f, 1.0f);
            member.maximum = std::clamp (storedMember.maximum, member.minimum, 1.0f);
            member.crossfade = std::clamp (storedMember.crossfade, 0.0f, 0.5f);
        }
        if (group.memberCount < 2) continue;
        for (int member = 0; member < group.memberCount; ++member)
            config.routed[(size_t) group.members[(size_t) member].partIndex] = true;
        config.groups[(size_t) config.groupCount++] = group;
    }

    // Changing the destination set while a chord is down must not strand its old voices; an
    // identical configuration must not silence unrelated held notes.
    if (layerRouter.setConfiguration (config))
    {
        for (auto& [partId, lp] : runtime->live)
        {
            lp.midi->filter.requestPanic();
            if (lp.stage) lp.stage->requestPanic();
        }
        rewireAudio();   // the configuration travels in the plan
    }
}

void RackHost::setLayerMacroValue (const std::string& macroId, float value)
{
    layerRouter.setMacroSourceValue (macroId, value);
}

// -- insert chains -----------------------------------------------------------------------------------

std::vector<EffectSlot>* RackHost::chainFor (const std::string& chainId)
{
    if (chainId == masterChainId) return &model.masterEffects;
    if (auto* part = model.findPart (chainId)) return &part->effects;
    if (auto* ret = model.findReturn (chainId)) return &ret->effects;
    if (auto* bus = model.findBus (chainId)) return &bus->effects;
    return nullptr;
}

std::string RackHost::addEffectSlot (const std::string& chainId)
{
    auto* chain = chainFor (chainId);
    if (chain == nullptr) return {};
    EffectSlot slot;
    slot.effectId = makeId();
    chain->push_back (slot);
    return slot.effectId;
}

void RackHost::destroyEffectNode (const std::string& effectId)
{
    if (const auto it = runtime->liveEffects.find (effectId); it != runtime->liveEffects.end())
    {
        if (it->second.node != nullptr && onInstrumentWillBeRemoved)
            onInstrumentWillBeRemoved (effectId, *it->second.node->processor);
        runtime->liveEffects.erase (it);
    }
}

std::string RackHost::transferEffectSlot (const std::string& id, const std::string& destination, bool copy)
{
    std::string owner;
    const auto* slot = model.findEffect (id, &owner);
    auto* target = chainFor (destination);
    if (slot == nullptr || target == nullptr || (! copy && owner == destination)) return {};
    auto transferred = *slot;
    if (! model.findPart (destination)) transferred.laneB = false;
    if (copy)
    {
        if (getEffect (id) != nullptr)
        {
            auto blob = captureTargetBlob (id);
            if (! blob) return {};
            transferred.stateBlobBase64 = std::move (*blob);
        }
        transferred.effectId = makeId();
    }
    else
        std::erase_if (*chainFor (owner), [&] (const EffectSlot& effect) { return effect.effectId == id; });
    // The vector may have moved; find the target again.
    chainFor (destination)->push_back (transferred);
    rewireAudio();
    return transferred.effectId;
}

bool RackHost::removeEffectSlot (const std::string& effectId)
{
    std::string chainId;
    if (model.findEffect (effectId, &chainId) == nullptr) return false;
    destroyEffectNode (effectId);
    std::erase_if (*chainFor (chainId), [&] (const EffectSlot& e) { return e.effectId == effectId; });
    rewireAudio();
    return true;
}

bool RackHost::moveEffectSlot (const std::string& effectId, int newIndex)
{
    std::string chainId;
    if (model.findEffect (effectId, &chainId) == nullptr) return false;
    auto& chain = *chainFor (chainId);
    for (size_t i = 0; i < chain.size(); ++i)
        if (chain[i].effectId == effectId)
        {
            auto slot = std::move (chain[i]);
            chain.erase (chain.begin() + (std::ptrdiff_t) i);
            const auto to = std::clamp (newIndex, 0, (int) chain.size());
            chain.insert (chain.begin() + to, std::move (slot));
            break;
        }
    rewireAudio();
    return true;
}

bool RackHost::setEffectFailSilent (const std::string& effectId, bool silent)
{
    auto* slot = model.findEffect (effectId);
    if (slot == nullptr) return false;
    slot->failSilent = silent;
    const auto it = runtime->liveEffects.find (effectId);
    if (it != runtime->liveEffects.end() && it->second.node != nullptr)
        it->second.node->setFailSilent (silent);
    else
        rewireAudio();
    return true;
}

bool RackHost::setPartDucking (const std::string& id, const std::string& source, float depthDb)
{
    auto* part = model.findPart (id);
    if (! part || source == id || ! std::isfinite (depthDb) || (! source.empty() && ! model.findPart (source)))
        return false;
    const bool changed = source != part->duckSourcePartId;
    part->duckSourcePartId = source;
    part->duckDepthDb = std::clamp (depthDb, 0.f, 36.f);
    if (changed) rewireAudio();
    else if (auto* lp = runtime->find (id); lp && lp->ducker)
        lp->ducker->ducker.setDepth (part->duckDepthDb);
    return true;
}

bool RackHost::setInsertLane (const std::string& id, bool laneB)
{
    std::string owner;
    auto* slot = model.findEffect (id, &owner);
    if (! slot || ! model.findPart (owner)) return false;
    if (slot->laneB != laneB)
    {
        slot->laneB = laneB;
        rewireAudio();
    }
    return true;
}

void RackHost::setInsertBlend (const std::string& id, float blend)
{
    auto* part = model.findPart (id);
    if (! part || ! std::isfinite (blend)) return;
    part->insertBlend = std::clamp (blend, 0.f, 1.f);
    if (auto* lp = runtime->find (id))
        for (int lane = 0; lane < 2; ++lane)
            if (auto& node = lp->laneOutputs[(size_t) lane])
                node->stage.setVolumePan (lane == 0 ? 1.f - part->insertBlend : part->insertBlend, 0.f, true);
}

bool RackHost::setEffectMix (const std::string& id, float wet)
{
    auto* slot = model.findEffect (id);
    if (! slot || ! std::isfinite (wet)) return false;
    slot->mix = std::clamp (wet, 0.f, 1.f);
    if (const auto it = runtime->liveEffects.find (id); it != runtime->liveEffects.end() && it->second.node)
        it->second.node->setWet (slot->mix);
    return true;
}

bool RackHost::setEffectBypassed (const std::string& effectId, bool bypassed)
{
    std::string chainId;
    auto* slot = model.findEffect (effectId, &chainId);
    if (slot == nullptr) return false;
    slot->bypassed = bypassed;
    if (const auto it = runtime->liveEffects.find (effectId); it != runtime->liveEffects.end() && it->second.node)
        it->second.node->setBypass (bypassed);
    const auto* owner = model.findPart (chainId);
    if (slot->failSilent || (owner && owner->liveInput)) rewireAudio();
    return true;
}

bool RackHost::primeEffectSlot (const std::string& effectId, const ClassInfo& info, const std::string& stateBlobBase64)
{
    auto* slot = model.findEffect (effectId);
    if (slot == nullptr) return false;
    slot->pluginCeId = info.ceId;
    slot->pluginModulePath = info.modulePath;
    slot->pluginName = info.name;
    slot->pluginVendor = info.vendor;
    slot->stateBlobBase64 = stateBlobBase64;
    return true;
}

int RackHost::beginEffectLoad (const std::string& effectId)
{
    if (model.findEffect (effectId) == nullptr) return 0;
    return ++runtime->liveEffects[effectId].loadGeneration;
}

bool RackHost::commitEffectLoad (const std::string& effectId, int generation, std::unique_ptr<Processor> effect,
                                 const ClassInfo& info, bool statePrepared)
{
    auto* slot = model.findEffect (effectId);
    const auto it = runtime->liveEffects.find (effectId);
    if (slot == nullptr || it == runtime->liveEffects.end() || effect == nullptr) return false;
    if (generation == 0 || generation != it->second.loadGeneration) return false;

    auto unit = std::make_shared<EffectUnit> (std::move (effect));
    unit->setFailSilent (slot->failSilent);
    unit->setWet (slot->mix);

    // State only re-enters the same class identity.
    if (! statePrepared && info.ceId == slot->pluginCeId && ! slot->stateBlobBase64.empty())
        restoreBlob (*unit, slot->stateBlobBase64);
    if (unit->isDisabled()) return false;

    if (info.ceId != slot->pluginCeId) slot->stateBlobBase64.clear();
    if (it->second.node != nullptr && onInstrumentWillBeRemoved)
        onInstrumentWillBeRemoved (effectId, *it->second.node->processor);

    unit->setBypass (slot->bypassed, true);
    it->second.node = std::move (unit);
    slot->pluginCeId = info.ceId;
    slot->pluginModulePath = info.modulePath;
    slot->pluginName = info.name;
    slot->pluginVendor = info.vendor;
    rewireAudio();
    return true;
}

Processor* RackHost::getEffect (const std::string& effectId) const
{
    const auto it = runtime->liveEffects.find (effectId);
    return it != runtime->liveEffects.end() && it->second.node != nullptr ? it->second.node->available() : nullptr;
}

bool RackHost::effectHasProcessor (const std::string& effectId) const
{
    return getEffect (effectId) != nullptr;
}

std::vector<RackHost::ProcessorFailure> RackHost::takeProcessorFailures (void (*onFailure) (Processor&) noexcept)
{
    std::vector<ProcessorFailure> failures;
    bool generatorFailed = false;
    for (auto& [partId, lp] : runtime->live)
        if (lp.instrument != nullptr && lp.instrument->takeFailure())
        {
            if (onFailure) onFailure (*lp.instrument->processor);
            const auto* part = model.findPart (partId);
            failures.push_back ({ partId, part != nullptr ? part->pluginName : std::string(), false });
        }
    for (auto& [effectId, effect] : runtime->liveEffects)
        if (effect.node != nullptr && effect.node->takeFailure())
        {
            if (onFailure) onFailure (*effect.node->processor);
            for (const auto& [partId, lp] : runtime->live)
                generatorFailed = generatorFailed || lp.generator == effect.node.get();
            const auto* slot = model.findEffect (effectId);
            failures.push_back ({ effectId, slot != nullptr ? slot->pluginName : std::string(), true });
        }
    if (generatorFailed) rewireAudio();
    return failures;
}

// -- returns and buses -------------------------------------------------------------------------------

std::string RackHost::addReturn (const std::string& name)
{
    ReturnChain chain;
    chain.returnId = makeId();
    chain.name = name;
    model.returns.push_back (chain);
    rewireAudio();
    return chain.returnId;
}

bool RackHost::removeReturn (const std::string& returnId)
{
    auto* chain = model.findReturn (returnId);
    if (chain == nullptr) return false;
    for (const auto slots = chain->effects; const auto& slot : slots)
        destroyEffectNode (slot.effectId);
    std::erase_if (model.returns, [&] (const ReturnChain& r) { return r.returnId == returnId; });
    // Sends into a gone return are dropped: the model never keeps an address nothing resolves.
    for (auto& part : model.parts)
        std::erase_if (part.sends, [&] (const PartSend& s) { return s.returnId == returnId; });
    rewireAudio();
    return true;
}

bool RackHost::renameReturn (const std::string& returnId, const std::string& name)
{
    auto* chain = model.findReturn (returnId);
    if (chain == nullptr) return false;
    chain->name = name;
    return true;
}

bool RackHost::setReturnOutput (const std::string& id, int pair)
{
    auto* chain = model.findReturn (id);
    if (! chain || pair < 0 || pair >= model.outputPairs) return false;
    chain->outputPair = pair;
    rewireAudio();
    return true;
}

bool RackHost::setPreFaderSend (const std::string& partId, const std::string& id, bool pre)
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
    part->sends.push_back ({ id, 0.0f, pre, 0.0f });
    rewireAudio();
    return true;
}

bool RackHost::setReturnLevel (const std::string& returnId, float level)
{
    auto* chain = model.findReturn (returnId);
    if (chain == nullptr || ! std::isfinite (level)) return false;
    chain->level = std::clamp (level, 0.0f, 2.0f);
    applyMixerState();
    return true;
}

bool RackHost::setMonitorPan (const std::string& partId, const std::string& returnId, float pan)
{
    const auto* ret = model.findReturn (returnId);
    if (! ret || ret->outputPair <= 0 || ! std::isfinite (pan) || pan < -1 || pan > 1
        || ! setPreFaderSend (partId, returnId, true))
        return false;
    for (auto& send : model.findPart (partId)->sends)
        if (send.returnId == returnId)
        {
            send.pan = pan;
            return setSendLevel (partId, returnId, send.level);
        }
    return false;
}

bool RackHost::setSendLevel (const std::string& partId, const std::string& returnId, float level)
{
    auto* part = model.findPart (partId);
    // A level that is not a number passes std::clamp as it is, and would be audio and a saved
    // session that are not numbers either: here and in the setters below it is refused.
    if (part == nullptr || model.findReturn (returnId) == nullptr || ! std::isfinite (level)) return false;
    PartSend* send = nullptr;
    for (auto& existing : part->sends)
        if (existing.returnId == returnId) send = &existing;
    if (send == nullptr)
    {
        part->sends.push_back ({ returnId, 0.0f, false, 0.0f });
        send = &part->sends.back();
    }
    send->level = std::clamp (level, 0.0f, 2.0f);

    // A send created just now needs its node and wire; an existing one only a new level.
    if (auto* lp = runtime->find (partId); lp != nullptr && lp->sendNodes.count (returnId) != 0)
    {
        applyMixerState();
        return true;
    }
    rewireAudio();
    return true;
}

std::string RackHost::addBus (const std::string& name)
{
    BusChain bus;
    bus.busId = makeId();
    bus.name = name;
    model.buses.push_back (bus);
    rewireAudio();
    return bus.busId;
}

bool RackHost::removeBus (const std::string& busId)
{
    auto* bus = model.findBus (busId);
    if (bus == nullptr) return false;
    for (const auto slots = bus->effects; const auto& slot : slots)
        destroyEffectNode (slot.effectId);
    std::erase_if (model.buses, [&] (const BusChain& b) { return b.busId == busId; });
    // Anything routed into a gone bus goes back to the master rather than to silence.
    for (auto& part : model.parts)
    {
        if (part.destinationBusId == busId) part.destinationBusId.clear();
        for (auto& out : part.extraOuts)
            if (out.destinationBusId == busId) out.destinationBusId.clear();
    }
    for (auto& other : model.buses)
        if (other.destinationBusId == busId) other.destinationBusId.clear();
    rewireAudio();
    return true;
}

bool RackHost::renameBus (const std::string& busId, const std::string& name)
{
    auto* bus = model.findBus (busId);
    if (bus == nullptr) return false;
    bus->name = name;
    return true;
}

bool RackHost::setBusLevel (const std::string& busId, float level)
{
    auto* bus = model.findBus (busId);
    if (bus == nullptr || ! std::isfinite (level)) return false;
    bus->level = std::clamp (level, 0.0f, 2.0f);
    applyMixerState();
    return true;
}

bool RackHost::setBusDestination (const std::string& busId, const std::string& destinationId)
{
    auto* bus = model.findBus (busId);
    if (bus == nullptr) return false;
    if (! destinationId.empty() && model.findBus (destinationId) == nullptr) return false;
    if (model.busRoutingWouldLoop (busId, destinationId)) return false;
    bus->destinationBusId = destinationId;
    rewireAudio();
    return true;
}

bool RackHost::setPartDestination (const std::string& partId, const std::string& busId)
{
    auto* part = model.findPart (partId);
    if (part == nullptr) return false;
    if (! busId.empty() && model.findBus (busId) == nullptr) return false;
    part->destinationBusId = busId;
    rewireAudio();
    return true;
}

bool RackHost::splitKitOutputs (const std::string& id)
{
    auto* part = model.findPart (id);
    auto* instrument = getInstrument (id);
    const int channels = instrumentOutputChannels (id);
    if (! part || ! instrument || channels <= 2) return false;
    const int pairs = std::min (16, (channels + 1) / 2);
    const auto ensureBus = [&] (const std::string& busId, const std::string& name, const std::string& parent)
    {
        if (model.findBus (busId)) return;
        BusChain bus;
        bus.busId = busId;
        bus.name = name;
        bus.destinationBusId = parent;
        model.buses.push_back (std::move (bus));
    };
    const auto group = id + "-kit-group";
    if (! model.findBus (group))
    {
        ensureBus (group, part->pluginName + " kit", part->destinationBusId);
        part = model.findPart (id);
        part->destinationBusId = group;
    }
    for (int i = 1; i < pairs; ++i)
    {
        const auto strip = id + "-kit-out-" + std::to_string (i);
        ensureBus (strip, part->pluginName + " " + std::to_string (2 * i + 1) + "/" + std::to_string (2 * i + 2), group);
        auto found = std::find_if (part->extraOuts.begin(), part->extraOuts.end(), [&] (const ExtraOut& x) { return x.pairIndex == i; });
        if (found == part->extraOuts.end())
        {
            ExtraOut extra;
            extra.pairIndex = i;
            extra.destinationBusId = strip;
            part->extraOuts.push_back (extra);
        }
        else
            found->destinationBusId = strip;
    }
    rewireAudio();
    return true;
}

std::vector<std::pair<int, float>> RackHost::readKitOutputs (const std::string& partId)
{
    std::vector<std::pair<int, float>> result;
    if (auto* lp = runtime->find (partId))
        for (const auto& [pair, node] : lp->extraOutNodes)
        {
            const auto peak = node->stage.drainMeter();
            result.emplace_back (pair, std::max (peak.left, peak.right));
        }
    return result;
}

bool RackHost::setExtraOut (const std::string& partId, int pairIndex, float gain, const cv::Value& fields)
{
    auto* part = model.findPart (partId);
    if (part == nullptr || pairIndex < 1 || pairIndex > 15 || ! std::isfinite (gain)) return false;
    ExtraOut* extra = nullptr;
    for (auto& existing : part->extraOuts)
        if (existing.pairIndex == pairIndex) extra = &existing;
    const bool created = extra == nullptr;
    if (created)
    {
        ExtraOut fresh;
        fresh.pairIndex = pairIndex;
        part->extraOuts.push_back (fresh);
        extra = &part->extraOuts.back();
    }

    const auto previous = extra->sendReturn;
    extra->sendReturn = read::text (fields, "sendReturn", extra->sendReturn);
    if (! model.findReturn (extra->sendReturn)) extra->sendReturn.clear();
    extra->label = read::trimmed (read::text (fields, "label", extra->label), 80);
    if (read::has (fields, "label") && ! extra->label.empty())
        if (auto* bus = model.findBus (extra->destinationBusId)) bus->name = extra->label;
    extra->pan = read::real (fields, "pan", extra->pan, -1.f, 1.f);
    extra->sendLevel = read::real (fields, "sendLevel", extra->sendLevel, 0.f, 2.f);
    extra->gain = std::clamp (gain, 0.0f, 2.0f);

    auto* lp = runtime->find (partId);
    if (! created && previous == extra->sendReturn && lp != nullptr && lp->extraOutNodes.count (pairIndex) != 0)
    {
        applyMixerState();
        return true;
    }
    rewireAudio();
    return true;
}

bool RackHost::removeExtraOut (const std::string& partId, int pairIndex)
{
    auto* part = model.findPart (partId);
    if (part == nullptr) return false;
    if (std::erase_if (part->extraOuts, [&] (const ExtraOut& x) { return x.pairIndex == pairIndex; }) == 0) return false;
    rewireAudio();
    return true;
}

int RackHost::instrumentOutputChannels (const std::string& partId) const
{
    const auto* lp = runtime->find (partId);
    return lp != nullptr && lp->instrument != nullptr && lp->instrument->available() != nullptr ? lp->instrument->outs() : 0;
}

// -- hardware --------------------------------------------------------------------------------------

bool RackHost::bindMidiConnection (const std::string& id, const std::string& connection,
                                   const std::string& portId, const std::string& portName)
{
    auto* part = model.findPart (id);
    if (! part || ! part->hardware || connection.empty() || connection.size() > 96) return false;
    part->midiConnection = connection;
    part->midiOutputId = portId;
    part->midiOutputName = portName;
    return true;
}

bool RackHost::setHardwareConfig (const std::string& partId, const HardwareConfig& config)
{
    auto* part = model.findPart (partId);
    if (part == nullptr || part->liveInput) return false;
    // The two roles are exclusive live: a plug-in instrument leaves (its identity and blob stay).
    if (! part->hardware && partHasInstrument (partId)) unloadInstrument (partId);
    part->hardware = true;
    part->midiOutputId = config.midiOutputId;
    part->midiOutputName = config.midiOutputName;
    part->midiOutChannel = std::clamp (config.midiOutChannel, 1, 16);
    part->audioReturnChannel = std::clamp (config.audioReturnChannel, -1, 63);
    part->audioReturnStereo = config.audioReturnStereo;
    part->programBank = std::clamp (config.programBank, -1, 16383);
    part->programNumber = std::clamp (config.programNumber, -1, 127);
    part->deviceProfileId = config.deviceProfileId;
    rewireAudio();
    return true;
}

bool RackHost::clearHardware (const std::string& partId)
{
    auto* part = model.findPart (partId);
    if (part == nullptr || ! part->hardware) return false;
    setHardwareMidiSink (partId, {});
    part->hardware = false;
    rewireAudio();
    return true;
}

bool RackHost::setPartMidiSource (const std::string& partId, const std::string& sourcePartId)
{
    auto* part = model.findPart (partId);
    if (part == nullptr) return false;
    if (! sourcePartId.empty())
    {
        const auto* source = model.findPart (sourcePartId);
        if (source == nullptr || (part->liveInput && source->liveInput)) return false;
    }
    if (model.midiRoutingWouldLoop (partId, sourcePartId)) return false;
    if (! sourcePartId.empty())
        for (const auto& group : model.layerGroups)
            for (const auto& member : group.members)
                if (member.partId == partId) return false;
    const bool changed = part->midiSourcePartId != sourcePartId;
    part->midiSourcePartId = sourcePartId;
    refreshLayerRouting();
    // The notes the old source was holding are never released by the new one: let them go.
    if (auto* lp = runtime->find (partId); changed && lp != nullptr)
    {
        lp->midi->filter.requestPanic();
        if (lp->stage) lp->stage->requestPanic();
    }
    rewireAudio();
    return true;
}

bool RackHost::setHardwareMidiSink (const std::string& partId, MidiSend::Sink sink, MidiSend::Handover handover)
{
    auto* lp = runtime->find (partId);
    if (lp == nullptr || lp->midiSend == nullptr) return false;
    lp->midiSend->send.setSink (std::move (sink), handover);
    return true;
}

bool RackHost::setPluginMidiOutput (const std::string& partId, const std::string& portId, const std::string& portName)
{
    auto* part = model.findPart (partId);
    if (part == nullptr || part->hardware || part->liveInput) return false;
    if (part->pluginMidiOutputId == portId && part->pluginMidiOutputName == portName) return true;
    part->pluginMidiOutputId = portId;
    part->pluginMidiOutputName = portName;
    rewireAudio();
    return true;
}

bool RackHost::setPluginMidiSink (const std::string& partId, MidiSend::Sink sink, MidiSend::Handover handover)
{
    auto* lp = runtime->find (partId);
    if (lp == nullptr) return false;
    lp->pluginMidiSend->send.setSink (std::move (sink), handover);
    return true;
}

bool RackHost::instrumentProducesMidi (const std::string& partId) const
{
    const auto* lp = runtime->find (partId);
    return lp != nullptr && lp->instrument != nullptr && lp->instrument->available() != nullptr && lp->instrument->emitsMidi;
}

bool RackHost::sendHardwareProgram (const std::string& partId)
{
    const auto* part = model.findPart (partId);
    auto* lp = runtime->find (partId);
    if (part == nullptr || ! part->hardware || lp == nullptr || lp->midiSend == nullptr) return false;
    if (part->programBank < 0 && part->programNumber < 0) return false;
    MidiEvents messages (8, 24);
    int sample = 0;
    if (part->programBank >= 0)
    {
        messages.controller (sample++, part->midiOutChannel, 0, part->programBank >> 7);
        messages.controller (sample++, part->midiOutChannel, 32, part->programBank & 0x7f);
    }
    if (part->programNumber >= 0) messages.programChange (sample, part->midiOutChannel, part->programNumber);
    lp->midiSend->send.sendNow (messages);
    return true;
}

bool RackHost::setHardwarePatch (const std::string& partId, const std::string& patchBase64, const std::string& patchName)
{
    auto* part = model.findPart (partId);
    if (part == nullptr) return false;
    part->hardwarePatchBase64 = patchBase64;
    part->hardwarePatchName = patchBase64.empty() ? std::string() : patchName;
    return true;
}

bool RackHost::setHardwareRestorePolicy (const std::string& partId, const std::string& policy)
{
    if (policy != "ask" && policy != "always" && policy != "never") return false;
    auto* part = model.findPart (partId);
    if (part == nullptr) return false;
    part->hardwareRestore = policy;
    return true;
}

bool RackHost::setHardwareHandshake (const std::string& partId, const handshake::Setting& setting)
{
    auto* part = model.findPart (partId);
    if (part == nullptr) return false;
    part->hardwareHandshake = setting;
    return true;
}

bool RackHost::sendHardwareMidi (const std::string& partId, const MidiEvents& messages)
{
    const auto* part = model.findPart (partId);
    auto* lp = runtime->find (partId);
    if (part == nullptr || ! part->hardware || lp == nullptr || lp->midiSend == nullptr || messages.empty()) return false;
    lp->midiSend->send.sendNow (messages);
    return true;
}

bool RackHost::sendPartMidi (const std::string& partId, const MidiEvents& messages)
{
    const auto* part = model.findPart (partId);
    auto* lp = runtime->find (partId);
    if (part == nullptr || lp == nullptr || messages.empty()) return false;
    if (part->hardware) return sendHardwareMidi (partId, messages);
    if (lp->instrument == nullptr) return false;
    // False when the part's list had no room for all of it (a SysEx longer than it holds).
    return lp->midi->queue (messages);
}

// -- master and outputs ----------------------------------------------------------------------------

bool RackHost::setMasterLevel (float level)
{
    if (! std::isfinite (level)) return false;
    model.masterLevel = std::clamp (level, 0.0f, 2.0f);
    runtime->masterGain->stage.setVolumePan (model.masterLevel, 0.0f, true);
    return true;
}

bool RackHost::renameShortcutBank (int index, const std::string& partId, const std::string& name)
{
    for (auto& bank : model.shortcutBanks)
        if (bank.index == index && bank.partId == partId)
        {
            bank.customName = read::trimmed (name, 48);
            return true;
        }
    return false;
}

void RackHost::setMasterEq (const cv::Value& value)
{
    model.masterEq.update (value);
    runtime->masterGain->stage.setMasterEq (model.masterEq);
    runtime->masterGain->stage.feedbackTap()->setNotch (model.masterNotchHz);
}

int RackHost::physicalOutputPair (int slot) const
{
    if (slot < 0 || slot >= model.outputPairs) return -1;
    if (model.outputNames[(size_t) slot].empty()) return slot;
    const int physical = runtime->physicalOutputs[(size_t) slot];
    return slot == 0 && physical < 0 ? 0 : physical;
}

int RackHost::requiredOutputPairs() const
{
    int count = std::max ({ 1, practiceClickPair + 1, listenPair + 1 });
    for (int slot = 0; slot < model.outputPairs; ++slot)
        count = std::max (count, physicalOutputPair (slot) + 1);
    return count;
}

bool RackHost::bindOutputConnection (int slot, const std::string& name, int physical)
{
    if (slot < 0 || slot >= model.outputPairs || name.empty() || name.size() > 96 || physical < -1 || physical > 7)
        return false;
    if (model.outputNames[(size_t) slot] == name && runtime->physicalOutputs[(size_t) slot] == physical) return true;
    model.outputNames[(size_t) slot] = name;
    runtime->physicalOutputs[(size_t) slot] = physical;
    rewireAudio();
    return true;
}

bool RackHost::setOutputLevel (int pair, float level)
{
    if (pair < 0 || pair >= 8 || ! std::isfinite (level)) return false;
    const auto trim = std::clamp (level, 0.0f, 2.0f);
    model.outputLevels[(size_t) pair] = trim;
    runtime->outputStages[(size_t) pair]->stage.setVolumePan (trim, 0, true);
    return true;
}

bool RackHost::setOutputPairs (int pairs)
{
    model.outputPairs = std::clamp (pairs, 1, 8);
    // A part on a pair that is no longer there would be wired to nothing, and silent with
    // nothing to say why: it goes to the main pair.
    for (auto& part : model.parts)
        if (part.outputPair >= model.outputPairs) part.outputPair = 0;
    rewireAudio();
    return true;
}

void RackHost::setStandbyOutputs (bool muted)
{
    runtime->standby = muted;
    for (auto& stage : runtime->outputStages) stage->stage.setStandby (muted);
    runtime->listenTap->stage.setStandby (muted);
}

bool RackHost::setPartOutputPair (const std::string& partId, int pair)
{
    auto* part = model.findPart (partId);
    if (part == nullptr) return false;
    part->outputPair = std::clamp (pair, 0, model.outputPairs - 1);
    rewireAudio();
    return true;
}

double RackHost::tailLengthSeconds() const
{
    // The longest tail anything in the rack claims: a bounce keeps rendering that long.
    double longest = 0.0;
    const auto consider = [&longest] (ProcessorUnit& unit)
    {
        if (auto* p = unit.available())
            unit.guarded ([&] { longest = std::max (longest, p->tailSeconds()); });
    };
    for (auto& [id, lp] : runtime->live)
        if (lp.instrument) consider (*lp.instrument);
    for (auto& [id, effect] : runtime->liveEffects)
        if (effect.node) consider (*effect.node);
    return longest;
}

// -- latency ---------------------------------------------------------------------------------------

int RackHost::partLatencySamples (const std::string& partId) const
{
    const auto* part = model.findPart (partId);
    const auto* lp = runtime->find (partId);
    if (part == nullptr || lp == nullptr) return 0;

    const auto preFaderLatency = [this] (const RackPart& settings, const Runtime::LivePart& nodes)
    {
        std::array<int, 2> lanes {};
        for (const auto& slot : settings.effects)
            if (const auto it = runtime->liveEffects.find (slot.effectId);
                it != runtime->liveEffects.end() && it->second.node && it->second.node->available())
                lanes[slot.laneB ? 1 : 0] += it->second.node->latency();
        const int source = nodes.instrument ? nodes.instrument->latency() : 0;
        return source + std::max (lanes[0], lanes[1]);
    };

    int samples = preFaderLatency (*part, *lp);
    // The key and the signal are aligned at the ducker; both taps precede ducking.
    if (const auto* key = model.findPart (part->duckSourcePartId))
        if (const auto* keyNodes = runtime->find (key->partId))
            samples = std::max (samples, preFaderLatency (*key, *keyNodes));
    return samples + (part->outputPair == 0 ? busLatencySamples (part->destinationBusId) : 0);
}

int RackHost::busLatencySamples (const std::string& busId) const
{
    int total = 0;
    auto at = busId;
    for (size_t hops = 0; ! at.empty() && hops <= model.buses.size(); ++hops)
    {
        const auto* bus = model.findBus (at);
        if (bus == nullptr) break;
        for (const auto& slot : bus->effects)
            if (const auto it = runtime->liveEffects.find (slot.effectId);
                it != runtime->liveEffects.end() && it->second.node && it->second.node->available())
                total += it->second.node->latency();
        at = bus->destinationBusId;
    }
    return total;
}

int RackHost::masterLatencySamples() const
{
    int total = 0;
    for (const auto& slot : model.masterEffects)
        if (const auto it = runtime->liveEffects.find (slot.effectId);
            it != runtime->liveEffects.end() && it->second.node && it->second.node->available())
            total += it->second.node->latency();
    return total;
}

int RackHost::graphLatencySamples() const
{
    return prepared ? runtime->graphLatency : 0;
}

void RackHost::refreshLatency()
{
    rewireAudio();   // every rewire asks each processor again and lines the paths up afresh
}

// -- macros and pages ------------------------------------------------------------------------------

std::string RackHost::addMacro (const std::string& name)
{
    Macro macro;
    macro.macroId = makeId();
    macro.name = name;
    model.macros.push_back (macro);
    return macro.macroId;
}

bool RackHost::removeMacro (const std::string& macroId)
{
    return std::erase_if (model.macros, [&] (const Macro& m) { return m.macroId == macroId; }) != 0;
}

std::string RackHost::addControlPage (const std::string& name, bool envelopeLayout)
{
    auto page = ControlPage::create (name);
    page.envelopeLayout = envelopeLayout;
    model.pages.push_back (page);
    return page.pageId;
}

bool RackHost::removeControlPage (const std::string& pageId)
{
    for (size_t i = 0; i < model.pages.size(); ++i)
        if (model.pages[i].pageId == pageId)
        {
            // The controller's page order is kept: rows for the other pages stay, and pages
            // that had none get one with the shortcut they had.
            const auto slots = model.controlShortcuts();
            cv::Array navigation;
            std::set<std::string> saved;
            if (model.controllerNavigation.isArray())
                for (const auto& row : model.controllerNavigation.asArray())
                    if (read::text (row, "id") != pageId)
                    {
                        navigation.push_back (row);
                        saved.insert (read::text (row, "id"));
                    }
            for (size_t n = 0; n < model.pages.size(); ++n)
            {
                const auto& id = model.pages[n].pageId;
                if (id == pageId || saved.count (id) != 0) continue;
                navigation.emplace_back (cv::Object { { "id", id }, { "shortcut", slots[n] }, { "sequential", true } });
            }
            model.controllerNavigation = std::move (navigation);

            // Scenes and setlist items that open this page no longer do.
            for (auto& scene : model.scenes) if (scene.pageId == pageId) scene.pageId.clear();
            for (auto& item : model.setlist.items) if (item.pageId == pageId) item.pageId.clear();
            model.pages.erase (model.pages.begin() + (std::ptrdiff_t) i);
            return true;
        }
    return false;
}

bool RackHost::renameControlPage (const std::string& pageId, const std::string& name)
{
    auto* page = model.findPage (pageId);
    if (page == nullptr) return false;
    page->name = name;
    return true;
}

bool RackHost::setSlotBinding (const std::string& pageId, const std::string& slotId, ControlBinding binding)
{
    auto* page = model.findPage (pageId);
    auto* slot = page != nullptr ? page->findSlot (slotId) : nullptr;
    if (slot == nullptr) return false;
    slot->binding = std::move (binding);
    return true;
}

bool RackHost::setPagePreset (const std::string& pageId, const std::string& recordId, const std::string& name)
{
    auto* page = model.findPage (pageId);
    if (page == nullptr) return false;
    page->presetRecordId = recordId;
    page->presetName = recordId.empty() ? std::string() : name;
    return true;
}

bool RackHost::setPartLastPreset (const std::string& partId, const std::string& recordId, const std::string& name)
{
    auto* part = model.findPart (partId);
    if (part == nullptr) return false;
    part->lastPresetRecordId = recordId;
    part->lastPresetName = name;
    return true;
}

bool RackHost::setPartMorph (const std::string& partId, const std::string& recordIdA, const std::string& nameA,
                             const std::string& recordIdB, const std::string& nameB)
{
    auto* part = model.findPart (partId);
    if (part == nullptr) return false;
    const bool clear = recordIdB.empty();
    part->morphRecordIdA = clear ? std::string() : recordIdA;
    part->morphNameA = clear ? std::string() : nameA;
    part->morphRecordIdB = clear ? std::string() : recordIdB;
    part->morphNameB = clear ? std::string() : nameB;
    part->morphAmount = 0.0f;
    return true;
}

bool RackHost::setPartMorphAmount (const std::string& partId, float amount)
{
    auto* part = model.findPart (partId);
    if (part == nullptr || ! part->hasMorph() || ! std::isfinite (amount)) return false;
    part->morphAmount = std::clamp (amount, 0.0f, 1.0f);
    return true;
}

bool RackHost::setSlotMidi (const std::string& pageId, const std::string& slotId, int cc, int channel)
{
    auto* page = model.findPage (pageId);
    auto* slot = page != nullptr ? page->findSlot (slotId) : nullptr;
    if (slot == nullptr) return false;
    slot->midiCc = std::clamp (cc, -1, 127);
    slot->midiChannel = std::clamp (channel, 0, 16);
    if (slot->midiCc >= 0) slot->midiNote = -1;   // one controller per slot
    return true;
}

bool RackHost::setSlotMidiNote (const std::string& pageId, const std::string& slotId, int note, int channel)
{
    auto* page = model.findPage (pageId);
    auto* slot = page != nullptr ? page->findSlot (slotId) : nullptr;
    if (slot == nullptr) return false;
    slot->midiNote = std::clamp (note, -1, 127);
    slot->midiChannel = std::clamp (channel, 0, 16);
    if (slot->midiNote >= 0) slot->midiCc = -1;
    return true;
}

bool RackHost::setSlotMidiOptions (const std::string& pageId, const std::string& slotId, bool pickup, bool relative,
                                   int relativeFormat)
{
    auto* page = model.findPage (pageId);
    auto* slot = page != nullptr ? page->findSlot (slotId) : nullptr;
    if (slot == nullptr) return false;
    slot->midiPickup = pickup;
    slot->midiRelative = relative;
    slot->midiRelativeFormat = std::clamp (relativeFormat, 0, 2);
    return true;
}

bool RackHost::setSlotLatched (const std::string& pageId, const std::string& slotId, bool latched)
{
    auto* page = model.findPage (pageId);
    auto* slot = page != nullptr ? page->findSlot (slotId) : nullptr;
    if (slot == nullptr) return false;
    slot->latched = latched;
    return true;
}

std::string RackHost::ensureSurfaceSlot (const std::string& pageId, const std::string& kind, int index, int layer)
{
    auto* page = model.findPage (pageId);
    if (page == nullptr || index < 0 || index > 127) return {};
    if (kind != "encoder" && kind != "fader" && kind != "pad" && kind != "button" && kind != "switch") return {};
    // Only pads and faders have layers.
    if (layer < 0 || layer >= ControlPage::maxPadLayers || (layer > 0 && kind != "pad" && kind != "fader")) return {};
    if (auto* existing = page->findSurfaceSlot (kind, index, layer)) return existing->slotId;
    if ((int) page->slots.size() >= ControlPage::maxSlots) return {};

    ControlSlot slot;
    slot.kind = kind;
    slot.index = index;
    slot.layer = layer;
    // The first layer keeps the id every pad slot has always had.
    slot.slotId = kind + "-" + std::to_string (index + 1) + (layer > 0 ? "-L" + std::to_string (layer + 1) : std::string());
    if (page->findSlot (slot.slotId) != nullptr) slot.slotId += "-" + makeId();
    page->slots.push_back (slot);
    return slot.slotId;
}

bool RackHost::setSlotColour (const std::string& pageId, const std::string& slotId, int colour)
{
    auto* page = model.findPage (pageId);
    auto* slot = page != nullptr ? page->findSlot (slotId) : nullptr;
    if (slot == nullptr) return false;
    slot->colour = colour >= 0 ? (colour & 0xFFFFFF) : -1;
    return true;
}

bool RackHost::setPadLayerCount (const std::string& pageId, int padIndex, int count)
{
    auto* page = model.findPage (pageId);
    if (page == nullptr || padIndex < 0 || padIndex > 127) return false;
    page->setPadLayerCount (padIndex, count);
    return true;
}

bool RackHost::setActivePadLayer (const std::string& pageId, int padIndex, int layer)
{
    auto* page = model.findPage (pageId);
    return page != nullptr && padIndex >= 0 && padIndex <= 127 && page->setActivePadLayer (padIndex, layer);
}

int RackHost::cyclePadLayer (const std::string& pageId, int padIndex)
{
    auto* page = model.findPage (pageId);
    if (page == nullptr || padIndex < 0 || padIndex > 127) return -1;
    return page->cyclePadLayer (padIndex);
}

bool RackHost::setFaderLayerCount (const std::string& pageId, int count)
{
    auto* page = model.findPage (pageId);
    if (page == nullptr) return false;
    page->setFaderLayerCount (count);
    return true;
}

bool RackHost::setActiveFaderLayer (const std::string& pageId, int layer)
{
    auto* page = model.findPage (pageId);
    return page != nullptr && page->setActiveFaderLayer (layer);
}

int RackHost::stepFaderLayer (const std::string& pageId, int delta)
{
    auto* page = model.findPage (pageId);
    return page != nullptr ? page->stepFaderLayer (delta) : -1;
}

bool RackHost::setCanvasPosition (const std::string& nodeId, int x, int y)
{
    const auto isNode = nodeId == "@master" || model.findPart (nodeId) || model.findBus (nodeId) || model.findReturn (nodeId);
    if (! isNode) return false;
    const auto cx = std::clamp (x, 0, 100000), cy = std::clamp (y, 0, 100000);
    for (auto& position : model.canvasPositions)
        if (position.nodeId == nodeId)
        {
            position.x = cx;
            position.y = cy;
            return true;
        }
    model.canvasPositions.push_back ({ nodeId, cx, cy });
    return true;
}

void RackHost::clearCanvasPositions()
{
    model.canvasPositions.clear();
}

// -- per-part rules and the mixer ------------------------------------------------------------------

bool RackHost::setMidiRules (const std::string& partId, const PartMidiRules& rules)
{
    auto* part = model.findPart (partId);
    auto* lp = runtime->find (partId);
    if (part == nullptr || part->liveInput || lp == nullptr) return false;
    PartMidiRules clamped;
    clamped.channel = std::clamp (rules.channel, 0, 16);
    clamped.keyLow = std::clamp (rules.keyLow, 0, 127);
    clamped.keyHigh = std::clamp (rules.keyHigh, 0, 127);
    clamped.velocityLow = std::clamp (rules.velocityLow, 1, 127);
    clamped.velocityHigh = std::clamp (rules.velocityHigh, 1, 127);
    clamped.transpose = std::clamp (rules.transpose, -60, 60);
    if (clamped.keyLow > clamped.keyHigh) std::swap (clamped.keyLow, clamped.keyHigh);
    if (clamped.velocityLow > clamped.velocityHigh) std::swap (clamped.velocityLow, clamped.velocityHigh);
    part->midi = clamped;
    lp->midi->filter.setRules (clamped);
    return true;
}

bool RackHost::setEnabled (const std::string& partId, bool enabled)
{
    auto* part = model.findPart (partId);
    auto* lp = runtime->find (partId);
    if (part == nullptr || lp == nullptr) return false;
    part->enabled = enabled;
    lp->midi->filter.setEnabled (enabled);   // disabling panics the part's notes
    if (part->liveInput) rewireAudio();
    applyMixerState();
    return true;
}

bool RackHost::setMute (const std::string& partId, bool mute)
{
    auto* part = model.findPart (partId);
    if (part == nullptr) return false;
    part->mute = mute;
    applyMixerState();
    return true;
}

void RackHost::clearSolos()
{
    for (auto& bus : model.buses) bus.solo = false;
    for (auto& ret : model.returns) ret.solo = false;
    for (auto& part : model.parts) part.solo = false;
    applyMixerState();
}

bool RackHost::setGroupSwitch (const std::string& id, bool solo, bool on)
{
    if (auto* bus = model.findBus (id)) (solo ? bus->solo : bus->mute) = on;
    else if (auto* ret = model.findReturn (id)) (solo ? ret->solo : ret->mute) = on;
    else return false;
    applyMixerState();
    return true;
}

bool RackHost::setSolo (const std::string& partId, bool solo)
{
    auto* part = model.findPart (partId);
    if (part == nullptr) return false;
    part->solo = solo;
    applyMixerState();
    return true;
}

bool RackHost::setVolume (const std::string& partId, float volume)
{
    auto* part = model.findPart (partId);
    if (part == nullptr || ! std::isfinite (volume)) return false;
    part->volume = std::clamp (volume, 0.0f, 2.0f);
    applyMixerState();
    return true;
}

bool RackHost::setPan (const std::string& partId, float pan)
{
    auto* part = model.findPart (partId);
    if (part == nullptr || ! std::isfinite (pan)) return false;
    part->pan = std::clamp (pan, -1.0f, 1.0f);
    applyMixerState();
    return true;
}

// -- instruments -----------------------------------------------------------------------------------

int RackHost::beginLoad (const std::string& partId)
{
    auto* lp = runtime->find (partId);
    return lp == nullptr ? 0 : ++lp->loadGeneration;
}

bool RackHost::commitLoad (const std::string& partId, int generation, std::unique_ptr<Processor> instrument,
                           const ClassInfo& info, std::optional<std::string> primedState, bool statePrepared)
{
    auto* part = model.findPart (partId);
    auto* lp = runtime->find (partId);
    if (part == nullptr || lp == nullptr || instrument == nullptr) return false;
    // Only the newest ticket may commit, and a ticket exists only if beginLoad was called.
    if (generation == 0 || generation != lp->loadGeneration) return false;

    auto unit = std::make_shared<InstrumentUnit> (std::move (instrument));
    // State only re-enters the same class identity; a primed state was chosen for this class.
    const auto restore = primedState.has_value() ? *primedState
                       : info.ceId == part->pluginCeId ? part->stateBlobBase64 : std::string();
    if (! statePrepared && ! restore.empty()) restoreBlob (*unit, restore);
    if (unit->isDisabled()) return false;

    // Nothing in the document changes before this point.
    if (primedState.has_value()) part->stateBlobBase64 = *primedState;
    else if (info.ceId != part->pluginCeId) part->stateBlobBase64.clear();

    // The incoming instrument never played the old one's notes: forget them, do not release them.
    lp->midi->filter.requestClear();
    if (lp->instrument != nullptr && onInstrumentWillBeRemoved)
        onInstrumentWillBeRemoved (partId, *lp->instrument->processor);
    lp->markedSound.reset();
    lp->workingSound.reset();
    lp->instrument = std::move (unit);
    rewireAudio();

    part->pluginCeId = info.ceId;
    part->pluginModulePath = info.modulePath;
    part->pluginName = info.name;
    part->pluginVendor = info.vendor;
    model.ensurePartBank (*part);
    return true;
}

bool RackHost::unloadInstrument (const std::string& partId)
{
    auto* part = model.findPart (partId);
    auto* lp = runtime->find (partId);
    if (part == nullptr || lp == nullptr || lp->instrument == nullptr) return false;
    refreshStateBlob (*part);   // reloading the same class later resumes where it left off
    lp->midi->filter.requestClear();
    if (onInstrumentWillBeRemoved) onInstrumentWillBeRemoved (partId, *lp->instrument->processor);
    lp->instrument.reset();
    rewireAudio();
    return true;
}

bool RackHost::partHasInstrument (const std::string& partId) const
{
    return getInstrument (partId) != nullptr;
}

Processor* RackHost::getInstrument (const std::string& partId) const
{
    const auto* lp = runtime->find (partId);
    return lp != nullptr && lp->instrument != nullptr ? lp->instrument->available() : nullptr;
}

bool RackHost::hasPartSoundMark (const std::string& id) const
{
    const auto* lp = runtime->find (id);
    return lp && lp->markedSound.has_value() && getInstrument (id);
}

bool RackHost::markPartSound (const std::string& id)
{
    auto* lp = runtime->find (id);
    if (! lp || ! getInstrument (id) || lp->workingSound) return false;
    auto blob = captureTargetBlob (id);
    if (! blob || blob->empty()) return false;
    lp->markedSound = std::move (blob);
    return true;
}

bool RackHost::holdPartSoundMark (const std::string& id, bool held)
{
    auto* lp = runtime->find (id);
    if (! lp || ! hasPartSoundMark (id)) return false;
    if (lp->workingSound.has_value() == held) return true;
    if (held)
    {
        auto blob = captureTargetBlob (id);
        if (! blob || blob->empty()) return false;
        lp->workingSound = std::move (blob);
    }
    const auto& source = held ? lp->markedSound : lp->workingSound;
    if (! restoreBlob (*lp->instrument, *source)) return false;
    if (! held) lp->workingSound.reset();
    return getInstrument (id) != nullptr;
}

std::optional<std::string> RackHost::captureTargetBlob (const std::string& id)
{
    ProcessorUnit* unit = nullptr;
    if (auto* lp = runtime->find (id))
    {
        if (lp->workingSound) return lp->workingSound;
        unit = lp->instrument.get();
    }
    else if (const auto it = runtime->liveEffects.find (id); it != runtime->liveEffects.end())
        unit = it->second.node.get();
    if (unit == nullptr) return std::nullopt;
    std::string blob, error;
    captureBlob (*unit, blob, &error);
    if (! error.empty()) return std::nullopt;
    return blob;
}

void RackHost::refreshStateBlob (RackPart& part, std::string* error, bool* incomplete)
{
    auto* lp = runtime->find (part.partId);
    if (lp == nullptr) return;
    if (lp->workingSound) part.stateBlobBase64 = *lp->workingSound;
    else if (lp->instrument != nullptr) captureBlob (*lp->instrument, part.stateBlobBase64, error, incomplete);
}

void RackHost::refreshEffectBlobs (std::vector<EffectSlot>& effects, std::string* error, bool* incomplete)
{
    for (auto& slot : effects)
        if (const auto it = runtime->liveEffects.find (slot.effectId); it != runtime->liveEffects.end() && it->second.node)
            captureBlob (*it->second.node, slot.stateBlobBase64, error, incomplete);
}

Performance RackHost::captureState (std::string* freshCaptureError, bool* incomplete)
{
    for (auto& part : model.parts)
    {
        refreshStateBlob (part, freshCaptureError, incomplete);
        refreshEffectBlobs (part.effects, freshCaptureError, incomplete);
    }
    refreshEffectBlobs (model.masterEffects, freshCaptureError, incomplete);
    for (auto& chain : model.returns) refreshEffectBlobs (chain.effects, freshCaptureError, incomplete);
    for (auto& bus : model.buses) refreshEffectBlobs (bus.effects, freshCaptureError, incomplete);
    return model;
}

std::vector<RackHost::UnresolvedPart> RackHost::loadModel (Performance performance, bool keepSongTail,
                                                          std::vector<std::string>* keepLive)
{
    (void) keepSongTail;   // the previous song stops; see RackHost.h
    listenIds.clear();
    talkReturn.clear();

    // The processors that stay: same place, same class, still running, and taking the new
    // document's state. The state goes in now, while the old routing still plays them. One with
    // no state to take (an empty blob) is reloaded, so it starts from its defaults as a load
    // does, rather than keeping the sound it has now.
    std::map<std::string, Runtime::LiveEffect> keptEffects;
    if (keepLive != nullptr)
    {
        for (auto& [partId, lp] : runtime->live)
        {
            const auto* now = model.findPart (partId);
            const auto* next = performance.findPart (partId);
            if (lp.instrument == nullptr || lp.instrument->available() == nullptr || now == nullptr
                || next == nullptr || next->hardware || next->liveInput || next->pluginCeId.empty()
                || next->pluginCeId != now->pluginCeId || next->stateBlobBase64.empty()
                || ! restoreBlob (*lp.instrument, next->stateBlobBase64))
                continue;
            runtime->carried[partId] = { lp.instrument, lp.loadGeneration };
            keepLive->push_back (partId);
        }
        for (auto it = runtime->liveEffects.begin(); it != runtime->liveEffects.end();)
        {
            const auto* now = model.findEffect (it->first);
            const auto* next = performance.findEffect (it->first);
            auto& node = it->second.node;
            if (node == nullptr || node->available() == nullptr || now == nullptr || next == nullptr
                || next->pluginCeId.empty() || next->pluginCeId != now->pluginCeId
                || next->stateBlobBase64.empty() || ! restoreBlob (*node, next->stateBlobBase64))
            {
                ++it;
                continue;
            }
            node->setFailSilent (next->failSilent);
            node->setWet (next->mix);
            node->setBypass (next->bypassed);
            keepLive->push_back (it->first);
            keptEffects.insert (runtime->liveEffects.extract (it++));
        }
    }

    for (auto& [partId, lp] : runtime->live)
        if (lp.instrument != nullptr && onInstrumentWillBeRemoved && ! runtime->carried.contains (partId))
            onInstrumentWillBeRemoved (partId, *lp.instrument->processor);
    runtime->live.clear();
    runtime->returnLevelNodes.clear();
    runtime->busLevelNodes.clear();
    runtime->missingSilentInserts.clear();
    while (! runtime->liveEffects.empty())
        destroyEffectNode (runtime->liveEffects.begin()->first);
    runtime->liveEffects = std::move (keptEffects);
    runtime->physicalOutputs.fill (-1);
    model = std::move (performance);

    std::vector<UnresolvedPart> unresolved;
    for (const auto& part : model.parts)
    {
        const bool kept = runtime->carried.contains (part.partId);
        createLiveNodes (part);
        // A hardware part's plug-in identity is dormant, not missing.
        if (! kept && ! part.pluginCeId.empty() && ! part.hardware && ! part.liveInput)
            unresolved.push_back ({ part.partId, part.pluginCeId, part.pluginModulePath });
    }
    runtime->carried.clear();
    runtime->masterGain->stage.setVolumePan (model.masterLevel, 0.0f, true);
    runtime->masterGain->stage.setMasterEq (model.masterEq);
    for (size_t pair = 0; pair < 8; ++pair)
        runtime->outputStages[pair]->stage.setVolumePan (model.outputLevels[pair], 0, true);
    applyMixerState();
    syncEngineBindings();
    rewireAudio();
    return unresolved;
}

void RackHost::panicPart (const std::string& partId)
{
    if (auto* lp = runtime->find (partId))
    {
        lp->midi->filter.requestPanic();
        if (lp->stage) lp->stage->requestPanic();   // the old part filter's panic reached its inserts
    }
}

void RackHost::panicAll()
{
    for (auto& [partId, lp] : runtime->live)
    {
        lp.midi->filter.requestPanic();
        if (lp.stage) lp.stage->requestPanic();
    }
}

// -- the wiring ------------------------------------------------------------------------------------

void RackHost::createLiveNodes (const RackPart& part)
{
    Runtime::LivePart lp;
    if (part.liveInput)
    {
        GainStage::Options trim;
        trim.meter = true;
        trim.meterBeforeGain = true;
        trim.inputTools = true;
        lp.inputTrim = std::make_shared<GainUnit> (trim);
        lp.inputTrim->stage.setChannelStrip (part.channelStrip);
        lp.inputTrim->stage.setVolumePan (decibelsToGain (part.inputTrimDb), 0.0f, true);
    }
    if (stageFactory && ! part.liveInput)
        if ((lp.stage = stageFactory (part)) != nullptr) lp.midi->stage = lp.stage;
    if (const auto carried = runtime->carried.find (part.partId); carried != runtime->carried.end())
        std::tie (lp.instrument, lp.loadGeneration) = carried->second;
    runtime->live[part.partId] = std::move (lp);
    applyPartToLive (part);
    if (auto* stage = partMidiStage (part.partId))
        stage->setMidiChain (perf::withSongKey (part.midiChain, part.keyScale, part.keyRoot), false);
    rewireAudio();
}

void RackHost::applyPartToLive (const RackPart& part)
{
    if (auto* lp = runtime->find (part.partId))
    {
        lp->midi->filter.setRules (part.midi);
        lp->midi->filter.setEnabled (part.enabled);
        if (lp->stage)
        {
            lp->stage->setShowTranspose (model.setlist.playingTranspose());
            lp->stage->setPartEnabled (part.enabled);
            lp->stage->setPartInputChannel (part.midi.channel);
        }
    }
}

void RackHost::applyMixerState()
{
    const auto soloed = [] (const auto& strips)
    { return std::any_of (strips.begin(), strips.end(), [] (const auto& strip) { return strip.solo; }); };
    const bool sourceSolo = soloed (model.parts) || soloed (model.buses);
    const bool returnSolo = soloed (model.returns);
    const bool anySolo = sourceSolo || returnSolo;
    std::set<std::string> audibleBuses;
    const auto visitBusPath = [&] (std::string id, const auto& visit)
    {
        for (size_t depth = 0; ! id.empty() && depth < model.buses.size(); ++depth)
        {
            const auto* bus = model.findBus (id);
            if (! bus) break;
            visit (*bus);
            id = bus->destinationBusId;
        }
    };
    if (anySolo)
        for (const auto& bus : model.buses)
            if (bus.solo) visitBusPath (bus.busId, [&] (const BusChain& parent) { audibleBuses.insert (parent.busId); });

    for (const auto& part : model.parts)
    {
        auto* lp = runtime->find (part.partId);
        if (! lp) continue;
        const auto bus = part.outputPair == 0 ? part.destinationBusId : std::string();
        bool dry = ! anySolo || part.solo;
        if (anySolo)
        {
            visitBusPath (bus, [&] (const BusChain& parent) { dry |= parent.solo; });
            if (dry) visitBusPath (bus, [&] (const BusChain& parent) { audibleBuses.insert (parent.busId); });
        }
        const bool enabled = part.enabled && ! part.mute;
        const bool feeding = enabled && (dry || returnSolo);
        lp->gain->stage.setVolumePan (part.volume, part.pan, feeding);
        lp->preFader->stage.setVolumePan (1, 0, feeding);
        lp->dryGate->stage.setVolumePan (1, 0, dry);
        for (const auto& send : part.sends)
            if (auto node = lp->sendNodes.find (send.returnId); node != lp->sendNodes.end())
            {
                const auto* ret = model.findReturn (send.returnId);
                node->second->stage.setVolumePan (send.level, send.pan, dry || (ret && ret->solo));
            }
        for (const auto& extra : part.extraOuts)
            if (auto node = lp->extraOutNodes.find (extra.pairIndex); node != lp->extraOutNodes.end())
            {
                bool hears = ! anySolo || part.solo;
                visitBusPath (extra.destinationBusId, [&] (const BusChain& b) { hears |= b.solo; });
                if (hears) visitBusPath (extra.destinationBusId, [&] (const BusChain& b) { audibleBuses.insert (b.busId); });
                node->second->stage.setVolumePan (extra.gain, extra.pan, enabled && hears);
                if (auto send = lp->extraSendNodes.find (extra.pairIndex); send != lp->extraSendNodes.end())
                    send->second->stage.setVolumePan (extra.sendLevel, 0, true);
            }
    }
    for (const auto& bus : model.buses)
        if (auto it = runtime->busLevelNodes.find (bus.busId); it != runtime->busLevelNodes.end())
            it->second->stage.setVolumePan (bus.level, 0, ! bus.mute && (! anySolo || audibleBuses.count (bus.busId)));
    for (const auto& ret : model.returns)
        if (auto it = runtime->returnLevelNodes.find (ret.returnId); it != runtime->returnLevelNodes.end())
            it->second->stage.setVolumePan (ret.level, 0, ! ret.mute && (! anySolo || sourceSolo || ret.solo));
}

void RackHost::rewireAudio()
{
    auto& rt = *runtime;

    // -- units that come and go with the document ------------------------------------------------
    std::erase_if (rt.returnLevelNodes, [&] (const auto& e) { return model.findReturn (e.first) == nullptr; });
    for (const auto& chain : model.returns)
        if (auto& node = rt.returnLevelNodes[chain.returnId]; node == nullptr)
        {
            GainStage::Options options;
            options.meter = true;
            options.feedback = true;
            node = std::make_shared<GainUnit> (options);
            node->stage.feedbackTap()->setNotch (chain.feedbackNotchHz);
        }
    std::erase_if (rt.busLevelNodes, [&] (const auto& e) { return model.findBus (e.first) == nullptr; });
    for (const auto& bus : model.buses)
        if (auto& node = rt.busLevelNodes[bus.busId]; node == nullptr) node = gainUnit (true);

    for (auto& [partId, lp] : rt.live)
    {
        const auto* part = model.findPart (partId);
        if (part == nullptr) continue;
        std::erase_if (lp.sendNodes, [&] (const auto& e)
            { return std::none_of (part->sends.begin(), part->sends.end(), [&] (const PartSend& s) { return s.returnId == e.first; }); });
        for (const auto& send : part->sends)
            if (auto& node = lp.sendNodes[send.returnId]; node == nullptr) node = gainUnit (true);
        std::erase_if (lp.extraSendNodes, [&] (const auto& e)
            { return std::none_of (part->extraOuts.begin(), part->extraOuts.end(), [&] (const ExtraOut& x)
                { return x.pairIndex == e.first && model.findReturn (x.sendReturn) != nullptr; }); });
        std::erase_if (lp.extraOutNodes, [&] (const auto& e)
            { return std::none_of (part->extraOuts.begin(), part->extraOuts.end(), [&] (const ExtraOut& x) { return x.pairIndex == e.first; }); });
        for (const auto& extra : part->extraOuts)
        {
            if (model.findReturn (extra.sendReturn) && lp.extraSendNodes.count (extra.pairIndex) == 0)
                lp.extraSendNodes[extra.pairIndex] = gainUnit (true);
            if (auto& node = lp.extraOutNodes[extra.pairIndex]; node == nullptr) node = gainUnit (true);
        }
        // The hardware MIDI sender comes and goes with the part's role.
        if (part->hardware && lp.midiSend == nullptr) lp.midiSend = std::make_shared<MidiSendUnit>();
        else if (! part->hardware) lp.midiSend.reset();
        if (lp.midiSend) lp.midiSend->send.setOutChannel (part->midiOutChannel);
    }

    std::erase_if (rt.missingSilentInserts, [&] (const auto& e)
    {
        const auto* slot = model.findEffect (e.first);
        const auto loaded = rt.liveEffects.find (e.first);
        return ! (slot && slot->failSilent && ! slot->bypassed && (loaded == rt.liveEffects.end() || loaded->second.node == nullptr));
    });

    rt.masterGain->stage.setVolumePan (model.masterLevel, 0.0f, true);
    rt.masterGain->stage.setMasterEq (model.masterEq);
    for (size_t pair = 0; pair < 8; ++pair)
        rt.outputStages[pair]->stage.setVolumePan (model.outputLevels[pair], 0, true);
    applyMixerState();

    if (! prepared) return;

    // -- the plan ----------------------------------------------------------------------------------
    const int outputs = outputChannels();
    Builder b (inputChannelCount, outputs);
    const auto add = [&] (const std::shared_ptr<Unit>& unit) -> int
    {
        if (unit == nullptr) return -1;
        unit->prepareOnce (currentSampleRate, currentBlockSize, rt.prepareGeneration);
        // A plug-in may have changed its latency since: every plan is lined up by today's.
        unit->rereadLatency();
        return b.add (unit);
    };
    const auto insertNode = [&] (const EffectSlot& slot) -> int
    {
        if (const auto it = rt.liveEffects.find (slot.effectId); it != rt.liveEffects.end() && it->second.node != nullptr)
            return add (it->second.node);
        if (! slot.failSilent || slot.bypassed) return -1;
        auto& node = rt.missingSilentInserts[slot.effectId];
        if (node == nullptr)
        {
            node = gainUnit();
            node->stage.setVolumePan (0.0f, 0.0f, false);
        }
        return add (node);
    };
    const auto chainNodes = [&] (const std::vector<EffectSlot>& effects)
    {
        std::vector<int> nodes;
        for (const auto& slot : effects)
            if (const int n = insertNode (slot); n >= 0) nodes.push_back (n);
        return nodes;
    };
    const int listenTap = add (rt.listenTap), monitorMix = add (rt.monitorMix), practiceClick = add (rt.practiceClick);
    const auto toOutputPair = [&] (int from, int pair)
    {
        if (pair < 0 || pair > 7) return;
        // The headphone pair takes its programme through the monitor mix, which ducks it under
        // whatever is being listened to.
        if (pair == listenPair && pair != physicalOutputPair (0) && from != monitorMix && from != listenTap && from != practiceClick)
        {
            b.connectAudio (from, monitorMix);
            return;
        }
        b.connectAudio (from, add (rt.outputStages[(size_t) pair]));
    };

    // Master chain first: everything downstream of the parts sums at its head.
    const auto masterNodes = chainNodes (model.masterEffects);
    const int masterGain = add (rt.masterGain);
    const int masterSink = masterNodes.empty() ? masterGain : masterNodes.front();

    // Group buses: every head exists before anything connects.
    std::map<std::string, int> busHeads, busTails;
    for (const auto& bus : model.buses)
    {
        const int level = add (rt.busLevelNodes[bus.busId]);
        const auto fx = chainNodes (bus.effects);
        busHeads[bus.busId] = fx.empty() ? level : fx.front();
        busTails[bus.busId] = level;
        for (size_t i = 0; i + 1 < fx.size(); ++i) b.connectAudio (fx[i], fx[i + 1]);
        if (! fx.empty()) b.connectAudio (fx.back(), level);
    }
    // Where each bus lands; a loop a hand-edited file might hold is refused again here.
    for (const auto& bus : model.buses)
    {
        int destination = masterSink;
        if (! bus.destinationBusId.empty() && ! model.busRoutingWouldLoop (bus.busId, bus.destinationBusId))
            if (const auto head = busHeads.find (bus.destinationBusId); head != busHeads.end()) destination = head->second;
        b.connectAudio (busTails[bus.busId], destination);
    }

    // Return chains: sends sum into the head, the level gain rejoins the master or leaves on a pair.
    std::map<std::string, int> returnHeads;
    for (const auto& chain : model.returns)
    {
        const int level = add (rt.returnLevelNodes[chain.returnId]);
        const auto fx = chainNodes (chain.effects);
        returnHeads[chain.returnId] = fx.empty() ? level : fx.front();
        for (size_t i = 0; i + 1 < fx.size(); ++i) b.connectAudio (fx[i], fx[i + 1]);
        if (! fx.empty()) b.connectAudio (fx.back(), level);
        if (chain.outputPair == 0) b.connectAudio (level, masterSink);
        else if (chain.outputPair < model.outputPairs) toOutputPair (level, physicalOutputPair (chain.outputPair));
    }

    for (auto& [partId, lp] : rt.live)
    {
        const auto* part = model.findPart (partId);
        if (part == nullptr) continue;
        const int midi = add (lp.midi);

        // What feeds the part's MIDI: the keyboard (through the layer router), or another part's
        // chain output, or a MIDI generator on a live input's inserts. A source that is gone or
        // would loop falls back to the keyboard.
        const Runtime::LivePart* source = nullptr;
        if (! part->midiSourcePartId.empty() && ! model.midiRoutingWouldLoop (partId, part->midiSourcePartId))
            source = rt.find (part->midiSourcePartId);
        const auto* sourcePart = model.findPart (part->midiSourcePartId);
        std::shared_ptr<Unit> generator;
        if (sourcePart && sourcePart->liveInput && sourcePart->enabled)
            for (const auto& fx : sourcePart->effects)
                if (const auto it = rt.liveEffects.find (fx.effectId);
                    ! fx.bypassed && it != rt.liveEffects.end() && it->second.node != nullptr
                    && it->second.node->available() != nullptr && it->second.node->processor->producesMidi())
                    generator = it->second.node;
        if (lp.generator != nullptr && lp.generator != generator.get())
        {
            lp.midi->filter.requestPanic();
            if (lp.stage) lp.stage->requestPanic();
        }
        lp.generator = generator.get();
        const int sourceOutput = source != nullptr ? add (source->midi) : generator != nullptr ? add (generator) : -1;
        if (! part->liveInput && sourceOutput >= 0) b.midi (sourceOutput, midi);
        else if (! part->liveInput && (! sourcePart || ! sourcePart->liveInput)) b.keyboard (midi);

        int instrument = -1;
        if (part->hardware) { if (lp.midiSend) b.midi (midi, add (lp.midiSend)); }
        else if (lp.instrument != nullptr)
        {
            instrument = add (lp.instrument);
            b.midi (midi, instrument);
        }

        // The plug-in's own MIDI out, when the part names a port and the plug-in sends MIDI. A
        // different source (another plug-in, none) first releases what the old one left held.
        const Unit* pluginMidiFrom = nullptr;
        if (instrument >= 0 && ! part->liveInput && lp.instrument->available() != nullptr && lp.instrument->emitsMidi
            && (! part->pluginMidiOutputId.empty() || ! part->pluginMidiOutputName.empty()))
        {
            pluginMidiFrom = lp.instrument.get();
            b.midi (instrument, add (lp.pluginMidiSend));
        }
        if (lp.pluginMidiFrom != pluginMidiFrom)
        {
            if (lp.pluginMidiFrom != nullptr) lp.pluginMidiSend->send.releaseHeld();
            lp.pluginMidiFrom = pluginMidiFrom;
        }

        std::array<std::vector<int>, 2> inserts;
        bool parallel = false;
        for (const auto& slot : part->effects)
        {
            parallel |= slot.laneB;
            if (const int node = insertNode (slot); node >= 0)
            {
                inserts[slot.laneB ? 1 : 0].push_back (node);
                if (part->liveInput && source != nullptr)
                    if (const auto it = rt.liveEffects.find (slot.effectId);
                        it != rt.liveEffects.end() && it->second.node && it->second.node->processor->acceptsMidi())
                        b.midi (add (source->midi), node);
            }
        }

        // A missing or empty lane passes dry. Both lanes meet before the fader and its taps.
        const int preFader = add (lp.preFader);
        const bool inputPart = part->hardware || part->liveInput;
        const bool inputAvailable = inputPart && part->audioReturnChannel >= 0
            && part->audioReturnChannel + int (part->audioReturnStereo) < inputChannelCount;
        const bool feeding = inputAvailable || (! inputPart && instrument >= 0);
        const int trim = lp.inputTrim ? add (lp.inputTrim) : -1;
        for (int lane = 0; lane < (parallel ? 2 : 1); ++lane)
        {
            int end = preFader;
            if (parallel)
            {
                auto& output = lp.laneOutputs[(size_t) lane];
                if (! output) output = gainUnit();
                output->stage.setVolumePan (lane == 0 ? 1.f - part->insertBlend : part->insertBlend, 0.f, true);
                end = add (output);
                b.connectAudio (end, preFader);
            }
            const auto& path = inserts[(size_t) lane];
            const int head = path.empty() ? end : path.front();
            if (auditionPartId == partId) b.connectAudio (add (rt.audition), head);
            if (inputAvailable)
            {
                if (lane == 0 || trim < 0)
                    b.connectAudioPair (Builder::input, part->audioReturnChannel, part->audioReturnStereo, trim >= 0 ? trim : head);
                if (trim >= 0) b.connectAudio (trim, head);
            }
            else if (! inputPart && instrument >= 0)
                b.connectAudio (instrument, head);
            for (size_t n = 1; n < path.size(); ++n) b.connectAudio (path[n - 1], path[n]);
            if (feeding && ! path.empty()) b.connectAudio (path.back(), end);
        }
        if (! parallel) for (auto& output : lp.laneOutputs) output.reset();

        const int gain = add (lp.gain);
        if (feeding)
        {
            const auto* keyPart = part->duckSourcePartId != partId ? rt.find (part->duckSourcePartId) : nullptr;
            int main = preFader;
            if (keyPart != nullptr)
            {
                if (! lp.ducker) lp.ducker = std::make_shared<DuckerUnit>();
                lp.ducker->ducker.setDepth (part->duckDepthDb);
                const int ducker = add (lp.ducker);
                b.connectAudio (main, ducker);
                // Keyed from before either part's ducker, so reciprocal ducking is no loop.
                const int key = add (keyPart->preFader);
                for (int side = 0; side < 2; ++side) b.wire (key, side, ducker, 2 + side);
                main = ducker;
            }
            b.connectAudio (main, gain);
        }

        // Pair 0 is the master path (through the part's bus when it names one); any other pair
        // leaves straight for its output, past the master chain and the Performance fader.
        const int dryGate = add (lp.dryGate);
        b.connectAudio (gain, dryGate);
        if (part->outputPair == 0)
        {
            int destination = masterSink;
            if (! part->destinationBusId.empty())
                if (const auto head = busHeads.find (part->destinationBusId); head != busHeads.end()) destination = head->second;
            b.connectAudio (dryGate, destination);
        }
        else if (part->outputPair < model.outputPairs)
            toOutputPair (dryGate, physicalOutputPair (part->outputPair));

        for (const auto& send : part->sends)
            if (const auto node = lp.sendNodes.find (send.returnId); node != lp.sendNodes.end())
                if (const auto head = returnHeads.find (send.returnId); head != returnHeads.end())
                {
                    const int sendNode = add (node->second);
                    b.connectAudio (send.preFader ? preFader : gain, sendNode);
                    b.connectAudio (sendNode, head->second);
                }

        // Multi-output pairs, with their own gain, to a bus or the master path.
        if (! part->hardware && instrument >= 0)
        {
            const int channels = b.outsOf (instrument);
            for (const auto& extra : part->extraOuts)
                if (const auto it = lp.extraOutNodes.find (extra.pairIndex); it != lp.extraOutNodes.end() && extra.pairIndex * 2 < channels)
                {
                    const int out = add (it->second);
                    b.connectAudioPair (instrument, extra.pairIndex * 2, extra.pairIndex * 2 + 1 < channels, out);
                    const auto send = lp.extraSendNodes.find (extra.pairIndex);
                    const auto ret = returnHeads.find (extra.sendReturn);
                    if (send != lp.extraSendNodes.end() && ret != returnHeads.end())
                    {
                        const int sendNode = add (send->second);
                        b.connectAudio (out, sendNode);
                        b.connectAudio (sendNode, ret->second);
                    }
                    const auto head = busHeads.find (extra.destinationBusId);
                    b.connectAudio (out, head == busHeads.end() ? masterSink : head->second);
                }
        }
    }

    // With no part named, or a named part that has gone, the preview joins the master chain: a
    // preview rather than a rehearsal, and honest about the difference.
    if (auditionPartId.empty() || rt.find (auditionPartId) == nullptr) b.connectAudio (add (rt.audition), masterSink);
    if (rt.backing != nullptr) b.connectAudio (add (rt.backing), masterSink);

    // Master serial hops, the tail into the fader, the fader into output pair 0.
    for (size_t i = 0; i + 1 < masterNodes.size(); ++i) b.connectAudio (masterNodes[i], masterNodes[i + 1]);
    if (! masterNodes.empty()) b.connectAudio (masterNodes.back(), masterGain);
    if (practiceClickPair >= 1 && practiceClickPair != physicalOutputPair (0) && outputs >= (practiceClickPair + 1) * 2)
        toOutputPair (practiceClick, practiceClickPair);
    toOutputPair (masterGain, physicalOutputPair (0));
    if (identPair >= 0 && identPair < 8) b.connectAudio (add (rt.identOutput), add (rt.outputStages[(size_t) identPair]));

    // Listen: each chosen strip's pre-fader input is copied to the headphone tap.
    if (externalListen || (listenPair > 0 && listenPair != physicalOutputPair (0) && outputs >= 2 * (listenPair + 1)))
    {
        for (int i = (int) listenIds.size(); --i >= 0;)
        {
            const auto& id = listenIds[(size_t) i];
            int tap = -1;
            if (auto* lp = rt.find (id)) tap = add (lp->preFader);
            else if (id == "@master") tap = masterGain;
            else if (auto bus = rt.busLevelNodes.find (id); bus != rt.busLevelNodes.end()) tap = add (bus->second);
            else if (auto ret = rt.returnLevelNodes.find (id); ret != rt.returnLevelNodes.end()) tap = add (ret->second);
            if (tap < 0) { listenIds.erase (listenIds.begin() + i); continue; }
            for (const auto& w : b.wiresInto (tap)) b.wire (w[0], w[1], listenTap, w[2]);
        }
        if (! externalListen && ! listenIds.empty()) toOutputPair (listenTap, listenPair);
        rt.monitorMix->stage.setVolumePan (listenIds.empty() ? 1.0f : 0.25f, 0, true);
        toOutputPair (monitorMix, listenPair);
    }

    // Talkback, after Listen has copied its taps: speech goes only to this monitor's level and
    // its protected output. A route that changed cancels a held press.
    if (! talkReturn.empty())
    {
        const auto* ret = model.findReturn (talkReturn);
        const auto node = rt.returnLevelNodes.find (talkReturn);
        if (ret && node != rt.returnLevelNodes.end() && ret->outputPair > 0
            && physicalOutputPair (ret->outputPair) == talkPair && physicalOutputPair (0) != talkPair
            && talkInput >= 0 && talkInput < inputChannelCount && 2 * talkPair + 1 < outputs)
            b.connectAudioPair (Builder::input, talkInput, false, add (node->second));
        else talkReturn.clear();
    }

    for (int pair = 0; pair < std::min (8, outputs / 2); ++pair)
    {
        const int stage = add (rt.outputStages[(size_t) pair]);
        rt.outputStages[(size_t) pair]->stage.setStandby (rt.standby);
        for (int side = 0; side < 2; ++side) b.wire (stage, side, Builder::output, 2 * pair + side);
    }

    auto plan = b.build (currentBlockSize, &rt.delayLines);
    plan->layers = layerRouter.configuration();
    plan->layerRevision = layerRouter.revision();
    rt.graphLatency = plan->latency;

    // Publish. The audio thread takes it at the top of its next block; whatever it has not
    // taken yet is replaced (and freed here), and what it has finished with comes back.
    collectGarbage();
    delete rt.next.exchange (plan.release(), std::memory_order_acq_rel);
}


// -- the render, for the wrappers ----------------------------------------------------------------------

void Graph::prepareToPlay (double sampleRate, int blockSize, int numInputChannels) { rack.prepare (sampleRate, blockSize, numInputChannels); }
void Graph::releaseResources() { rack.release(); }
void Graph::process (const float* const* inputs, int numInputs, float* const* outputs, int numOutputs,
                     const MidiEvents& midi, int frames) noexcept
{
    rack.process (inputs, numInputs, outputs, numOutputs, midi, frames);
}
int Graph::getTotalNumOutputChannels() const { return rack.outputChannels(); }
int Graph::getTotalNumInputChannels() const { return rack.inputChannelCountForGraph(); }
int Graph::getLatencySamples() const { return rack.graphLatencySamples(); }
double Graph::getTailLengthSeconds() const { return rack.tailLengthSeconds(); }
double Graph::getSampleRate() const { return rack.getSampleRate(); }

// -- audition, backing, monitoring ---------------------------------------------------------------------

AuditionPlayer& RackHost::getAuditionPlayer() const { return runtime->audition->player; }

void RackHost::setAuditionTarget (const std::string& partId)
{
    if (auditionPartId == partId) return;
    auditionPartId = partId;
    rewireAudio();
}

std::string RackHost::selectBackingFiles (const std::vector<BackingFileRegion>& regions)
{
    if (backingPlayer == nullptr) return regions.empty() ? std::string() : std::string ("There is no backing player.");
    return backingPlayer->select (regions);
}

void RackHost::setBackingPlayer (std::unique_ptr<BackingPlayer> player)
{
    backingPlayer = player.get();
    runtime->backing = player != nullptr ? std::make_shared<InstrumentUnit> (std::move (player)) : nullptr;
    rewireAudio();
}

InputPerformanceTools* RackHost::inputTools (const std::string& id) const
{
    const auto* part = model.findPart (id);
    const auto* lp = runtime->find (id);
    if (part == nullptr || ! part->liveInput || lp == nullptr || lp->inputTrim == nullptr) return nullptr;
    return lp->inputTrim->stage.inputTools();
}

void RackHost::stopFeedbackCapture()
{
    if (auto* tap = feedbackTap ("@master")) tap->listen (false);
    for (const auto& [id, node] : runtime->returnLevelNodes)
        if (auto* tap = node->stage.feedbackTap()) tap->listen (false);
}

FeedbackTap* RackHost::feedbackTap (const std::string& target) const
{
    if (target == "@master") return runtime->masterGain->stage.feedbackTap();
    const auto* mix = model.findReturn (target);
    const auto found = runtime->returnLevelNodes.find (target);
    if (! mix || mix->outputPair <= 0 || found == runtime->returnLevelNodes.end() || physicalOutputPair (mix->outputPair) < 0
        || physicalOutputPair (mix->outputPair) == physicalOutputPair (0)
        || 2 * physicalOutputPair (mix->outputPair) + 1 >= outputChannels()) return nullptr;
    return found->second->stage.feedbackTap();
}

int RackHost::feedbackNotch (const std::string& target) const
{
    if (target == "@master") return model.masterNotchHz;
    const auto* mix = model.findReturn (target);
    return mix ? mix->feedbackNotchHz : 0;
}

bool RackHost::setFeedbackNotch (const std::string& target, int hz)
{
    auto* tap = feedbackTap (target);
    if (! tap || (hz != 0 && ! FeedbackTap::supportsNotch (hz, currentSampleRate))) return false;
    if (target == "@master") model.masterNotchHz = hz;
    else model.findReturn (target)->feedbackNotchHz = hz;
    tap->setNotch (hz);
    return true;
}

bool RackHost::beginTalkback (int input, const std::string& returnId)
{
    const auto* ret = model.findReturn (returnId);
    if (! prepared || ! ret || ret->outputPair <= 0) return false;
    const int pair = physicalOutputPair (ret->outputPair);
    if (input < 0 || input >= inputChannelCount || pair < 0 || pair == physicalOutputPair (0)
        || 2 * pair + 1 >= outputChannels()) return false;
    talkInput = input;
    talkPair = pair;
    talkReturn = returnId;
    rewireAudio();
    return true;
}

void RackHost::endTalkback()
{
    if (talkReturn.empty()) return;
    talkReturn.clear();
    rewireAudio();
}

void RackHost::setListenPair (int pair, bool external)
{
    const auto next = pair >= 1 && pair <= 7 ? pair : -1;
    if (listenPair == next && externalListen == external) return;
    externalListen = external;
    runtime->listenTap->stage.setSendExternalListen (external);
    listenIds.clear();
    listenPair = next;
    rewireAudio();
}

void RackHost::attachListenDevice (std::shared_ptr<ListenSink> device)
{
    runtime->listenTap->stage.setListenSink (device.get());
    if (device != nullptr) runtime->sinks.push_back (std::move (device));
}

bool RackHost::listenTo (const std::string& strip, bool on)
{
    if (! strip.empty() && ((! externalListen && (listenPair < 1 || listenPair == physicalOutputPair (0)))
                            || (strip != "@master" && ! model.findPart (strip) && ! model.findBus (strip) && ! model.findReturn (strip))))
        return false;
    if (strip.empty()) listenIds.clear();
    else if (on) { if (std::find (listenIds.begin(), listenIds.end(), strip) == listenIds.end()) listenIds.push_back (strip); }
    else std::erase (listenIds, strip);
    rewireAudio();
    return true;
}

void RackHost::setPracticeClickPair (int pair)
{
    const int next = pair >= 1 && pair < 8 ? pair : -1;
    if (practiceClickPair == next) return;
    runtime->practiceClick->player.stop();
    practiceClickPair = next;
    rewireAudio();
}

void RackHost::practiceClick (bool accent)
{
    if (practiceClickPair < 1 || practiceClickPair == physicalOutputPair (0) || outputChannels() < (practiceClickPair + 1) * 2)
        return;
    constexpr int samples = 640;
    constexpr double twoPi = 6.283185307179586476925286766559;
    AudioBuffer clip (1, samples);
    for (int i = 0; i < samples; ++i)
    {
        const double time = i / 32000.0;
        clip.channel (0)[i] = (float) (0.18 * std::exp (-time * 240) * std::sin (time * twoPi * (accent ? 1500.0 : 1050.0)));
    }
    runtime->practiceClick->player.start (std::move (clip), 32000);
}

void RackHost::clearOutputIdent()
{
    if (identPair < 0) return;
    identPair = -1;
    runtime->identOutput->player.stop (0);
    rewireAudio();
}

bool RackHost::identifyOutput (int physical)
{
    if (physical < 0 || physical >= outputChannels() / 2 || physical > 7) return false;
    if (identPair != physical)
    {
        identPair = physical;
        rewireAudio();
    }
    constexpr int samples = 12000, rate = 32000;
    constexpr double twoPi = 6.283185307179586476925286766559;
    AudioBuffer clip (1, samples);
    for (int i = 0; i < samples; ++i)
    {
        const auto envelope = std::min ({ 1.0, i / 320.0, (samples - 1 - i) / 960.0 });
        clip.channel (0)[i] = (float) (0.032 * envelope * std::sin (twoPi * 660 * i / rate));
    }
    runtime->identOutput->player.start (std::move (clip), rate);
    return true;
}

void RackHost::refreshShowTranspose()
{
    for (auto& [id, lp] : runtime->live)
        if (lp.stage) lp.stage->setShowTranspose (model.setlist.playingTranspose());
}

cv::Value RackHost::effectMeasurement (const std::string& effectId) const
{
    (void) effectId;
    return {};
}

cv::Value RackHost::effectMeasurements() const
{
    return cv::Object {};
}

// -- the performance engine ----------------------------------------------------------------------------

void RackHost::setEngine (std::shared_ptr<conspire::perf::PerformanceEngine> newEngine, std::shared_ptr<PerformanceHook> hook)
{
    engine = std::move (newEngine);
    if (hook != nullptr && prepared) hook->prepare (currentSampleRate, currentBlockSize);
    runtime->hook.store (hook.get(), std::memory_order_release);
    if (hook != nullptr) runtime->hooks.push_back (std::move (hook));
}

void RackHost::setPartMidiStages (std::function<std::shared_ptr<PartMidiStage> (const RackPart&)> factory)
{
    stageFactory = std::move (factory);
    // Parts that exist get a new MIDI unit carrying their stage; the old one is freed with the
    // plan that still plays it.
    for (const auto& part : model.parts)
        if (auto* lp = runtime->find (part.partId); lp != nullptr && ! part.liveInput)
        {
            lp->midi->filter.requestPanic();
            auto unit = std::make_shared<PartMidiUnit>();
            lp->stage = stageFactory ? stageFactory (part) : nullptr;
            unit->stage = lp->stage;
            lp->midi = std::move (unit);
            applyPartToLive (part);
            if (lp->stage) lp->stage->setMidiChain (perf::withSongKey (part.midiChain, part.keyScale, part.keyRoot), false);
        }
    syncEngineBindings();
    rewireAudio();
}

PartMidiStage* RackHost::partMidiStage (const std::string& partId) const
{
    const auto* lp = runtime->find (partId);
    return lp != nullptr ? lp->stage.get() : nullptr;
}

void RackHost::previewMidiModule (const std::string& partId, const std::string& type)
{
    for (const auto& part : model.parts)
        if (auto* stage = partMidiStage (part.partId))
        {
            std::vector<perf::MidiSlot> slots;
            const auto types = perf::MidiSlot::types();
            if (part.partId == partId && ! part.liveInput && ! type.empty() && part.midiChain.size() < maxMidiSlots
                && std::find (types.begin(), types.end(), type) != types.end())
            {
                auto slot = perf::MidiSlot::audition (type, "preview");
                slot.fx.scaleRoot = part.midiFx.scaleRoot;
                slot.fx.scaleType = part.midiFx.scaleType;
                slots.push_back (std::move (slot));
                slots = perf::withSongKey (std::move (slots), part.keyScale, part.keyRoot);
            }
            stage->previewModule (slots);
        }
}

bool RackHost::setPartMidiChain (const std::string& partId, std::vector<perf::MidiSlot> chain, bool commitAudition)
{
    auto* part = model.findPart (partId);
    if (part == nullptr || part->liveInput || runtime->find (partId) == nullptr) return false;
    if (chain.size() > maxMidiSlots) chain.resize (maxMidiSlots);
    part->midiChain = std::move (chain);
    if (auto* stage = partMidiStage (partId))
        stage->setMidiChain (perf::withSongKey (part->midiChain, part->keyScale, part->keyRoot), commitAudition);
    return true;
}

bool RackHost::setPartKey (const std::string& partId, int root, const std::string& scale)
{
    auto* part = model.findPart (partId);
    if (part == nullptr) return false;
    part->keyRoot = std::clamp (root, 0, 11);
    part->keyScale = scale;
    if (auto* stage = partMidiStage (partId))
        stage->setMidiChain (perf::withSongKey (part->midiChain, part->keyScale, part->keyRoot), false);
    return true;
}

// The two legacy setters address "the part's note shaping" and "the part's arp": in a chain, the
// first slot of that family, minted when the chain has none.
bool RackHost::setPartMidiFx (const std::string& partId, const perf::MidiFxSettings& settings)
{
    auto* part = model.findPart (partId);
    if (part == nullptr) return false;
    part->midiFx = settings;
    auto chain = part->midiChain;
    int target = -1;
    for (size_t i = 0; i < chain.size(); ++i)
        if (! chain[i].usesArpEngine()) { target = (int) i; break; }
    if (target < 0)
    {
        chain.insert (chain.begin(), perf::MidiSlot::create ("fx", makeId()));
        target = 0;
    }
    chain[(size_t) target].fx = settings;
    // The arp always took its scale from this block; the mirror keeps that true.
    for (auto& slot : chain)
        if (slot.usesArpEngine())
        {
            slot.fx.scaleType = settings.scaleType;
            slot.fx.scaleRoot = settings.scaleRoot;
        }
    return setPartMidiChain (partId, std::move (chain));
}

bool RackHost::setPartArp (const std::string& partId, const perf::ArpSettings& settings)
{
    auto* part = model.findPart (partId);
    if (part == nullptr) return false;
    part->arp = settings;
    auto chain = part->midiChain;
    int target = -1;
    for (size_t i = 0; i < chain.size(); ++i)
        if (chain[i].usesArpEngine()) { target = (int) i; break; }
    if (target < 0)
    {
        auto minted = perf::MidiSlot::create ("arp", makeId());
        minted.fx.scaleType = part->midiFx.scaleType;
        minted.fx.scaleRoot = part->midiFx.scaleRoot;
        chain.push_back (std::move (minted));
        target = (int) chain.size() - 1;
    }
    chain[(size_t) target].arp = settings;
    if (chain[(size_t) target].type == "sequencer")
        chain[(size_t) target].arp.mode = perf::ArpSettings::Mode::pattern;
    return setPartMidiChain (partId, std::move (chain));
}

bool RackHost::setSlotAmount (const std::string& partId, const std::string& slotId, float amount)
{
    auto* part = model.findPart (partId);
    if (part == nullptr) return false;
    auto chain = part->midiChain;
    for (auto& slot : chain)
        if (slot.slotId == slotId)
        {
            slot.amount = std::clamp (amount, 0.0f, 1.0f);
            return setPartMidiChain (partId, std::move (chain));
        }
    return false;
}

cv::Value RackHost::arpWalk (const std::string& partId, const std::string& slotId) const
{
    const auto* stage = partMidiStage (partId);
    return stage ? stage->arpWalk (slotId) : cv::Value();
}

int RackHost::arpLiveStep (const std::string& partId, const std::string& slotId) const
{
    const auto* stage = partMidiStage (partId);
    return stage ? stage->arpPatternStep (slotId) : -1;
}

std::array<std::uint64_t, 2> RackHost::arpLiveNotes (const std::string& partId, const std::string& slotId) const
{
    const auto* stage = partMidiStage (partId);
    return stage ? stage->arpNotes (slotId) : std::array<std::uint64_t, 2> {};
}

void RackHost::selectArticulation (const std::string& part, const std::string& slot, const std::string& entry)
{
    if (auto* stage = partMidiStage (part)) stage->selectArticulation (slot, entry);
}

cv::Value RackHost::moduleTrace (const std::string& part, const std::string& slot) const
{
    const auto* stage = partMidiStage (part);
    return stage ? stage->moduleTrace (slot) : cv::Value();
}

int RackHost::lastModuleResponse (const std::string& part, const std::string& slot, bool expression) const
{
    const auto* stage = partMidiStage (part);
    return stage ? stage->lastModuleResponse (slot, expression) : -1;
}

bool RackHost::isArticulationSelected (const std::string& part, const std::string& slot, const std::string& entry) const
{
    const auto* stage = partMidiStage (part);
    return stage && stage->isArticulationSelected (slot, entry);
}

bool RackHost::triggerChordPad (const std::string& partId, const std::string& slotId, int pad, int velocity)
{
    auto* stage = partMidiStage (partId);
    return stage && stage->triggerChordPad (slotId, pad, velocity);
}

bool RackHost::moveChordProgression (const std::string& partId, const std::string& slotId, int value, bool absolute)
{
    auto* stage = partMidiStage (partId);
    return stage && stage->moveChordProgression (slotId, value, absolute);
}

cv::Value RackHost::chordsLive (const std::string& partId, const std::string& slotId) const
{
    const auto* stage = partMidiStage (partId);
    return stage ? stage->chordsLive (slotId) : cv::Value();
}

int RackHost::moduleActivity (const std::string& partId, cv::Value& out) const
{
    const auto* stage = partMidiStage (partId);
    out = stage ? stage->moduleActivity() : cv::Value (cv::Array {});
    return out.isArray() ? (int) out.asArray().size() : 0;
}

// -- the show capture ----------------------------------------------------------------------------------

RackHost::ShowCapture RackHost::prepareShowCapture()
{
    ShowCapture capture { model, {}, {} };
    const auto stage = [&] (const std::shared_ptr<ProcessorUnit>& unit, const std::string& id, bool effect, std::string& blob)
    {
        if (unit == nullptr) return;
        if (auto* processor = unit->available(); processor != nullptr && processor->outOfProcess())
            capture.workers.push_back ({ unit, processor, id, effect });
        else
            captureBlob (*unit, blob, &capture.error);
    };
    for (auto& part : capture.performance.parts)
        if (auto* lp = runtime->find (part.partId))
        {
            if (lp->workingSound) part.stateBlobBase64 = *lp->workingSound;
            else stage (lp->instrument, part.partId, false, part.stateBlobBase64);
        }
    for (const auto& [id, effect] : runtime->liveEffects)
        if (auto* slot = capture.performance.findEffect (id))
            stage (effect.node, id, true, slot->stateBlobBase64);
    return capture;
}

void RackShowCapture::readWorkers()
{
    for (const auto& worker : workers)
    {
        if (! error.empty()) break;
        auto* unit = static_cast<ProcessorUnit*> (worker.keepAlive.get());
        auto* blob = worker.effect ? (performance.findEffect (worker.id) ? &performance.findEffect (worker.id)->stateBlobBase64 : nullptr)
                                   : (performance.findPart (worker.id) ? &performance.findPart (worker.id)->stateBlobBase64 : nullptr);
        if (unit != nullptr && blob != nullptr) captureBlob (*unit, *blob, &error);
    }
}

} // namespace cr
