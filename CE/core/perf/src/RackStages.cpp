// RackStages.cpp — the engine hook and the part stage (cp/RackStages.h).

#include "cp/RackStages.h"

#include <cmath>

namespace conspire::perf
{

// -- EngineHook ----------------------------------------------------------------------------------

EngineHook::EngineHook (std::shared_ptr<PerformanceEngine> engineToRun) : engine (std::move (engineToRun)) {}

void EngineHook::prepare (double sampleRate, int maxFrames)
{
    engine->prepare (sampleRate, maxFrames, PerformanceEngine::maxParts);
    clock.prepare (sampleRate, maxFrames);
    combined.ensureSize ((std::size_t) std::max (262144, maxFrames * 32));
}

void EngineHook::process (int frames, cr::MidiEvents& keyboard) noexcept
{
    // The engine reads the keyboard and may add to it (an audition phrase, replayed capture):
    // what leaves here is what the layer router and every part see, as the old node's output was.
    combined.clear();
    combined.addAll (keyboard, 0);
    engine->processBlock (std::max (1, frames), combined);
    clock.render (engine->lastBlockTime(), frames, engine->getTransport().isExternalClockEnabled());
    keyboard.clear();
    keyboard.addAll (combined, 0);
}

void EngineHook::sendClockTo (const cr::RackHost& rack)
{
    auto sink = rack.clockOutput();
    if (! sink) { clock.setDestination ({}); return; }
    clock.setDestination ([sink] (const MidiBuffer& messages, double rate, int samples) { sink (messages, rate, samples); });
}

// -- PartStage -----------------------------------------------------------------------------------

PartStage::PartStage (PerformanceEngine* engineToRead) : engine (engineToRead)
{
    cr::PartMidiRules rules;
    showPitch.setRules (rules);
}

int PartStage::engineSlot() const noexcept
{
    const auto index = partIndex.load();
    return engine != nullptr && isPositiveAndBelow (index, PerformanceEngine::maxParts) ? index : -1;
}

void PartStage::prepare (double rate, int maximumExpectedSamplesPerBlock)
{
    articulations.resetTriggers();
    backingRate = rate;
    measurementRate = rate;
    const auto size = (size_t) std::max (256, maximumExpectedSamplesPerBlock * 4);
    for (auto* buffer : { &input, &articulationInput, &articulationActions, &articulationStaging, &stagingActions,
                          &scratch, &merged, &afterFx, &panicEvents, &pitched, &backingEvents, &previewIn, &previewOut })
        buffer->ensureSize (size);
    previewBlockSize = maximumExpectedSamplesPerBlock;
    const SpinLock::ScopedLockType lock (callbackLock);
    if (preview) preview->prepare (previewBlockSize);
    inserts.prepare (maximumExpectedSamplesPerBlock);
}

void PartStage::processInput (cr::MidiEvents& events, int) noexcept
{
    // Trigger notes are controls, not playable notes. Decode them before the key zone so
    // C-2 can switch a violin part whose playable range starts at G3.
    input.clear();
    input.addAll (events, 0);
    articulations.process (input, articulationInput, articulationActions);
    const auto slot = engineSlot();
    if (slot >= 0 && engine->steeringOnly (slot))
    {
        merged.clear();
        for (auto event : articulationInput) if (! event.getMessage().isNoteOn()) merged.addEvent (event.getMessage(), event.samplePosition);
        articulationInput.swapWith (merged);
    }
    events.clear();
    events.addAll (articulationInput, 0);
}

void PartStage::process (cr::MidiEvents& events, int numSamples) noexcept
{
    // `events` is the part's MIDI after its key zone, with the queued messages (the rack did both).
    scratch.clear();
    scratch.addAll (events, 0);

    // The engine ran ahead of every part in this block, so its staging for this part is written.
    const auto slot = engineSlot();
    if (slot >= 0)
    {
        articulations.process (engine->stagingFor (slot), articulationStaging,
                               stagingActions, ArticulationManagerEngine::Source::sequencer);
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
    const auto block = engine != nullptr ? engine->lastBlockTime() : Transport::BlockTime();
    panicEvents.clear();
    const bool panic = eventChainPanicRequested.exchange (false);
    {
        const SpinLock::ScopedLockType lock (callbackLock);
        if (panic) inserts.allNotesOff (panicEvents, 0);
        inserts.process (scratch, afterFx, block, numSamples);
        processPreview (block, numSamples, panic);
    }
    // Generated articulation messages bypass note processors. A keyswitch selected as C0
    // must reach C0 even when this part has transpose, scale and chorder modules enabled.
    // They are merged FIRST: when a sequenced switch and its first note share a sample, the
    // instrument must select the articulation before it sees the note.
    merged.clear();
    // A reconfiguration panic belongs to the state before this block. Emit its releases
    // before new notes at the same sample so the first note after a layer edit survives.
    scratch.clear();
    scratch.addEvents (panicEvents, 0, -1, 0);
    scratch.addEvents (afterFx, 0, -1, 0);
    if (slot >= 0)
        scratch.addEvents (engine->postFxStagingFor (slot), 0, -1, 0);
    if (panic) showPitch.requestPanic();
    showPitch.process (scratch, pitched);
    merged.addEvents (articulationActions, 0, -1, 0);
    merged.addEvents (stagingActions, 0, -1, 0);
    merged.addEvents (pitched, 0, -1, 0);
    backingEvents.clear();
    backing.render (backingEvents, block, numSamples, backingRate, panic, partEnabled.load());
    merged.addEvents (backingEvents, 0, -1, 0);
    articulationActions.clear();
    events.clear();
    events.addAll (merged, 0);
}

void PartStage::processAudio (const cr::AudioBlock& audio) noexcept
{
    const auto slot = engineSlot();
    if (slot < 0) return;
    const auto numSamples = audio.frames();
    const auto& gates = engine->gateFor (slot);
    if (! gates.count) gateTarget = 1.f;
    if (gates.count || gateLevel < 1.f)
    {
        const float ramp = (float) (1. / std::max (1., measurementRate * .003));
        int edge = 0;
        for (int i = 0; i < numSamples; ++i)
        {
            while (edge < gates.count && gates.edges[(size_t) edge].offset <= i)
                gateTarget = gates.edges[(size_t) edge++].open ? 1.f : 0.f;
            gateLevel += clampTo (-ramp, ramp, gateTarget - gateLevel);
            for (int ch = 0; ch < audio.channels(); ++ch) audio.channel (ch)[i] *= gateLevel;
        }
    }
    const auto& hits = engine->duckFor (slot);
    if (hits.count || duckGain < 0.99999f)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            for (int h = 0; h < hits.count; ++h) if (hits.hits[(size_t) h].offset == i)
            {
                const auto& hit = hits.hits[(size_t) h];
                duckTarget = std::pow (10.0f, -(float) hit.depth * 0.05f);
                attackSamples = std::max (1, (int) (measurementRate * .001 * hit.attack));
                holdSamples = (int) (measurementRate * .001 * hit.hold);
                duckAttack = (duckTarget - duckGain) / attackSamples;
                duckRelease = (1 - duckTarget) / (float) std::max (1.0, measurementRate * (hit.releaseMs ? hit.releaseMs * .001 : 15.0 * hit.release / engine->getTransport().getTempo()));
            }
            if (attackSamples > 0) { duckGain += duckAttack; --attackSamples; }
            else if (holdSamples > 0) --holdSamples;
            else duckGain = std::min (1.0f, duckGain + duckRelease);
            for (int ch = 0; ch < audio.channels(); ++ch) audio.channel (ch)[i] *= duckGain;
        }
    }
}

void PartStage::setPartEnabled (bool enabled)
{
    if (partEnabled.load() && ! enabled)
        eventChainPanicRequested.store (true);
    articulations.setPartEnabled (enabled);
    partEnabled.store (enabled);
}

void PartStage::setShowTranspose (int semitones)
{
    cr::PartMidiRules rules;
    rules.transpose = semitones;
    showPitch.setRules (rules);
}

void PartStage::requestPanic()
{
    eventChainPanicRequested.store (true);
}

/** Articulations are stored as MIDI slots but are a control stage around the musical
    chain. Keeping this one setter prevents the document, trigger decoder and inserts from
    ever receiving different versions of the chain. */
void PartStage::setMidiChain (const std::vector<MidiSlot>& slots, bool commitAudition)
{
    const SpinLock::ScopedLockType lock (callbackLock);
    if (commitAudition && preview && ! previewChanged && ! slots.empty()
        && inserts.appendAudition (*preview, slots.back()))
    {
        preview.reset();
        previewHeld = previewSounding;
    }
    else if (commitAudition && previewChanged)
    {
        // A click before the first audition block still owes the old dry releases.
        previewHeld = {};
    }
    articulations.setSlots (slots);
    inserts.setSlots (slots);
}

// The next block releases the previous output and replays the still-held input into the
// replacement exactly once.
void PartStage::previewModule (const std::vector<MidiSlot>& slots)
{
    std::unique_ptr<MidiInsertRack> replacement;
    if (! slots.empty())
    {
        replacement = std::make_unique<MidiInsertRack>();
        replacement->prepare (previewBlockSize.load());
        replacement->setSlots (slots);
    }
    const SpinLock::ScopedLockType lock (callbackLock);
    if (! replacement && ! preview) return;
    preview.swap (replacement);
    previewChanged = true;
}

void PartStage::trackNotes (Notes& notes, const MidiBuffer& events)
{
    for (const auto event : events)
    {
        // Read the short message in place. SysEx can also reach this point.
        if (event.numBytes < 3) continue;
        const auto* data = event.data;
        auto& channel = notes[data[0] & 15];
        const auto kind = data[0] & 0xf0;
        if (kind == 0x90 || kind == 0x80) channel[data[1] & 127] = kind == 0x90 ? data[2] & 127 : 0;
        if (kind == 0xb0 && (data[1] == 120 || data[1] == 123)) channel.fill (0);
    }
}

void PartStage::processPreview (const Transport::BlockTime& block, int samples, bool panic)
{
    previewIn.clear();
    if (previewChanged || panic)
    {
        if (panic && ! preview && ! previewChanged)
            previewSounding = {};
        if (panic)
        {
            previewHeld = {};
            if (preview) preview->allNotesOff (panicEvents, 0);
        }
        for (int c = 0; c < 16; ++c)
            for (int n = 0; n < 128; ++n)
            {
                if (previewSounding[(size_t) c][(size_t) n]) panicEvents.addEvent (MidiMessage::noteOff (c + 1, n), 0);
                if (previewHeld[(size_t) c][(size_t) n]) previewIn.addEvent (MidiMessage::noteOn (c + 1, n, previewHeld[(size_t) c][(size_t) n]), 0);
            }
        previewSounding = {};
        previewChanged = false;
    }
    trackNotes (previewHeld, afterFx);
    if (! preview && previewIn.isEmpty())
    {
        trackNotes (previewSounding, afterFx);
        return;
    }
    previewIn.addEvents (afterFx, 0, -1, 0);
    if (preview)
    {
        preview->process (previewIn, previewOut, block, samples);
        afterFx.swapWith (previewOut);
    }
    else afterFx.swapWith (previewIn);
    trackNotes (previewSounding, afterFx);
}

// -- the readings (cv::Value, as the rack carries them) --------------------------------------------

cv::Value PartStage::arpWalk (const std::string& slotId) const
{
    const auto walk = inserts.arpWalk (slotId);
    cv::Array notes, velocities, order;
    for (int i = 0; i < walk.count && i < (int) walk.notes.size(); ++i)
    {
        notes.push_back (walk.notes[(size_t) i]);
        velocities.push_back (walk.velocities[(size_t) i]);
        order.push_back (walk.order[(size_t) i]);
    }
    cv::Object out;
    out.set ("count", walk.count);
    out.set ("notes", std::move (notes));
    out.set ("velocities", std::move (velocities));
    out.set ("order", std::move (order));
    out.set ("nextStep", walk.nextStep);
    out.set ("nextWalk", walk.nextWalk);
    out.set ("seed", (long long) walk.seed);
    out.set ("scale", (int) walk.scale);
    out.set ("constrain", walk.constrain);
    return cv::Value (std::move (out));
}

int PartStage::arpPatternStep (const std::string& slotId) const { return inserts.arpPatternStep (slotId); }
std::array<std::uint64_t, 2> PartStage::arpNotes (const std::string& slotId) const { return inserts.arpNotes (slotId); }

void PartStage::selectArticulation (const std::string& slotId, const std::string& entry)
{
    articulations.requestSelection (ArticulationManagerEngine::identityOf (slotId, entry));
}

bool PartStage::isArticulationSelected (const std::string& slotId, const std::string& entry) const
{
    return articulations.selected (ArticulationManagerEngine::identityOf (slotId, entry));
}

cv::Value PartStage::moduleTrace (const std::string& slotId) const
{
    const auto snapshot = inserts.trace (slotId, measurementRate);
    cv::Array lanes, held;
    for (size_t side = 0; side < snapshot.lanes.size(); ++side)
    {
        cv::Array marks;
        for (unsigned i = 0; i < snapshot.counts[side] && i < snapshot.lanes[side].size(); ++i)
        {
            const auto& mark = snapshot.lanes[side][i];
            cv::Object m;
            m.set ("start", (int) mark.start); m.set ("end", (int) mark.end); m.set ("pitch", (int) mark.pitch);
            m.set ("strength", (int) mark.strength); m.set ("channel", (int) mark.channel);
            marks.push_back (std::move (m));
        }
        lanes.push_back (std::move (marks));
    }
    for (int note = 0; note < 128; ++note) if (snapshot.held[(size_t) note]) held.push_back (note);
    cv::Object out;
    out.set ("lanes", std::move (lanes));   // [arriving, leaving]
    out.set ("held", std::move (held));
    return cv::Value (std::move (out));
}

int PartStage::lastModuleResponse (const std::string& slotId, bool expression) const { return inserts.lastResponse (slotId, expression); }
bool PartStage::triggerChordPad (const std::string& slotId, int pad, int velocity) { return inserts.triggerChordPad (slotId, pad, velocity); }
bool PartStage::moveChordProgression (const std::string& slotId, int value, bool absolute) { return inserts.moveChordProgression (slotId, value, absolute); }

cv::Value PartStage::chordsLive (const std::string& slotId) const
{
    const auto live = inserts.chordsLive (slotId);
    cv::Array padChords;
    for (int chord : live.padChords) padChords.push_back (chord);
    cv::Object out;
    out.set ("present", live.present);
    out.set ("likelyNext", live.likelyNext);
    out.set ("lastChord", live.lastChord);
    out.set ("step", live.step);
    out.set ("pads", (long long) live.pads);
    out.set ("padChords", std::move (padChords));
    return cv::Value (std::move (out));
}

cv::Value PartStage::moduleActivity() const
{
    std::array<MidiInsertRack::ModuleActivity, MidiInsertRack::maxSlots> activity;
    const int count = inserts.moduleActivity (activity);
    cv::Array out;
    for (int i = 0; i < count; ++i)
    {
        cv::Object row;
        row.set ("slotId", activity[(size_t) i].slotId);
        row.set ("count", (long long) activity[(size_t) i].count);
        out.push_back (std::move (row));
    }
    return cv::Value (std::move (out));
}

// -- attaching --------------------------------------------------------------------------------------

std::shared_ptr<EngineHook> attachToRack (cr::RackHost& rack, std::shared_ptr<PerformanceEngine> engine)
{
    auto hook = std::make_shared<EngineHook> (engine);
    hook->sendClockTo (rack);
    auto* engineForParts = engine.get();
    rack.setEngine (std::move (engine), hook);
    rack.setPartMidiStages ([engineForParts] (const cr::RackPart&) { return std::make_shared<PartStage> (engineForParts); });
    return hook;
}

} // namespace conspire::perf
