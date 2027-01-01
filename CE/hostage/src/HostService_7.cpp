// HostService_7.cpp — range 7 of InstrumentHostService (CE/hostage/PORTING.md, "The ranges"): old
// lines 22496–26790 of CE/src/InstrumentHost/InstrumentHostService.cpp. Performance recording and
// replay, gesture lanes, automation, show MIDI cues, scenes and morphs, arrangement, setlist, clip
// fills, step FX, engine events, MIDI activity, module presets, response profiles, the user surface,
// parameter favourites, learn, pickups, controller events, chord modules, SysEx patch capture and
// send, preset pages, practice, parameter events, the editor pane, snapshots and artwork, plug-in
// folders and scans, emitState, emitStateSoon, emitError and buildStatePayload.

#include <cb/Environment.h>
#include "HostServiceAll.h"
#include "ChordText.h"

#include <cstring>
#include <set>

namespace conspire::host
{

// -- range 7's small helpers -----------------------------------------------------------------
// Ported: what the old framework's types did in one call, written here for this range alone.
namespace
{
/** An std::int64_t as a JSON number (the old var held an int64 as a number). */
cv::Value int64Value (std::int64_t n) { return cv::Value (static_cast<long long> (n)); }

/** A list of strings as a value (ported: the old string list, as a value). */
cv::Value stringListValue (const std::vector<std::string>& items) { return list (items); }

/** Little-endian writes and reads, as the old memory streams did. */
void appendInt64 (std::string& out, std::int64_t value)
{
    for (int i = 0; i < 8; ++i) out.push_back (static_cast<char> ((static_cast<std::uint64_t> (value) >> (8 * i)) & 0xffu));
}
void appendInt32 (std::string& out, std::int32_t value)
{
    for (int i = 0; i < 4; ++i) out.push_back (static_cast<char> ((static_cast<std::uint32_t> (value) >> (8 * i)) & 0xffu));
}
std::int64_t readInt64 (const std::string& in, std::size_t at)
{
    std::uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= static_cast<std::uint64_t> (static_cast<std::uint8_t> (in[at + (std::size_t) i])) << (8 * i);
    return static_cast<std::int64_t> (v);
}
std::int32_t readInt32 (const std::string& in, std::size_t at)
{
    std::uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v |= static_cast<std::uint32_t> (static_cast<std::uint8_t> (in[at + (std::size_t) i])) << (8 * i);
    return static_cast<std::int32_t> (v);
}

/** A processor's parameters, or none (cr::ParameterOwner is how a processor says it has them;
    the old processor type always did). */
std::vector<cr::Parameter*> parametersOf (cr::Processor* processor)
{
    if (auto* owner = dynamic_cast<cr::ParameterOwner*> (processor))
        return owner->getParameters();
    return {};
}

/** FNV-1a, 64 bits: a stable hash for a cache file's name. */
std::uint64_t fnv1a64 (const std::string& text)
{
    std::uint64_t hash = 14695981039346656037ull;
    for (const unsigned char c : text) { hash ^= c; hash *= 1099511628211ull; }
    return hash;
}

bool isRegularFile (const fs::path& file)
{
    std::error_code error;
    return ! file.empty() && fs::is_regular_file (file, error);
}

/** Reads, mutates and atomically replaces one shared JSON object under process-wide locks.
    Missing files start as an empty object; malformed files are refused and left untouched.
    (CE/src/SharedJsonFile.h's, ported for this range: the cross-process lock's name hashes the
    path with FNV-1a now, as the hardware claim lock's does.) In a namespace of its own so a
    shared port of it elsewhere cannot make a call here ambiguous. */
namespace range7
{
bool updateSharedJsonObject (const fs::path& file, const std::function<void (cv::Object&)>& mutation)
{
    static std::mutex inProcessMutex;
    const std::scoped_lock inProcessGuard (inProcessMutex);

    auto path = pathText (file);
   #if defined (_WIN32)
    path = txt::toLowerCase (path);
   #endif
    std::uint64_t hash = 14695981039346656037ull;
    for (const auto c : path) { hash ^= static_cast<std::uint8_t> (c); hash *= 1099511628211ull; }
    cb::ProcessLock lock ("CONspireJson-" + txt::toHexString (static_cast<long long> (hash)));
    if (! lock.enter (1000))
        return false;

    cv::Value root;
    if (fileExists (file))
    {
        const auto text = loadFileAsString (file);
        if (text.empty())
            return false;
        try { root = cv::parse (text); }
        catch (const std::exception&) { return false; }
        if (! root.isObject())
            return false;
    }
    else
    {
        root = cv::Value (cv::Object());
    }

    mutation (root.asObject());
    return writeTextAtomically (file, toJson (root));
}
} // namespace range7
} // namespace

bool InstrumentHostService::isPerformanceReplayableCommand (const std::string& command)
{
    // Construction commands are intentionally absent. A performance take restores the rig
    // it began with and then repeats what was played on it; it is not an edit-history format.
    static const std::vector<std::string> commands {
        "setParameter", "setParameterText", "resetParameter", "setPartMixer",
        "setReturnLevel", "setSendLevel", "setMonitorPan", "setBusLevel", "setMasterLevel", "setMasterEq",
        "setControlSlotValue", "setMacroValue", "setEffectBypassed",
        "setModulationRoute", "setMidiLfo", "setMidiLfoOutput", "resetMidiLfo",
        "setEnvelope", "triggerEnvelope", "resetEnvelope", "setMseg", "resetMseg",
        "setRandomModulator", "resetRandomModulator", "launchScene", "launchClip",
        "stopClip", "stopAllClips", "setPerformanceFill", "setlistGo", "setlistNext",
        "setlistPrev", "startArrangement", "goToSection", "stayInSection", "setTrackByHand", "stopArrangement", "transportPlay",
        "transportContinue", "transportStop", "setTransportPosition", "moveSong", "setTempo",
        "setTimeSignature", "setExternalClock", "focusPart", "surfacePerformanceEncoder",
        "surfaceStepPad"
    };
    return txt::contains (commands, command);
}

// Ported: the take's MIDI is little-endian (int64 offset, int32 packed message) per event, as
// before, but written as standard base64 now; the old framework's base64 carried a size prefix
// of its own, so a take recorded by the old build replays its actions without its MIDI.
std::string InstrumentHostService::encodePerformanceMidi (
    const std::vector<perf::CapturedMidiEvent>& events, std::int64_t startSample)
{
    std::string stream;
    stream.reserve (events.size() * 12);
    for (const auto& event : events)
    {
        appendInt64 (stream, std::max ((std::int64_t) 0,
                                       (std::int64_t) event.samplePosition - startSample));
        appendInt32 (stream, (std::int32_t) event.packedMessage);
    }
    return cb::toBase64 (stream);
}

std::vector<perf::CapturedMidiEvent> InstrumentHostService::decodePerformanceMidi (
    const PerformanceTake& take)
{
    std::vector<perf::CapturedMidiEvent> events;
    const auto decoded = cb::fromBase64 (take.midiDataBase64);
    if (! decoded)
        return events;

    const auto& bytes = *decoded;
    events.reserve ((size_t) std::max (0, std::min (take.midiEventCount, 500000)));
    std::size_t at = 0;
    while (bytes.size() - at >= 12 && events.size() < 500000)
    {
        perf::CapturedMidiEvent event;
        event.samplePosition = std::max ((std::int64_t) 0, readInt64 (bytes, at));
        event.packedMessage = (std::uint32_t) readInt32 (bytes, at + 8);
        at += 12;
        const auto size = event.size();
        if (size >= 1 && size <= 3)
            events.push_back (event);
    }
    return events;
}

void InstrumentHostService::startPerformanceRecording (const std::string& requestedName,bool rehearsal)
{
    if (performanceRecording)
    {
        emitError ("A whole performance is already recording.");
        return;
    }
    if (performanceReplay.state != PerformanceReplayRuntime::State::idle)
    {
        emitError ("Stop Instant Replay before recording a new performance.");
        return;
    }

    auto initialState = rack->captureState().toVar();
    if (auto* root = objectOf (initialState))
        root->remove ("performanceTakes"); // no take-within-take exponential growth

    auto& engine = rack->getEngine();
    *performanceRecordingTake = PerformanceTake {};
    performanceRecordingTake->rehearsal=rehearsal;
    performanceRecordingTake->takeId = cb::uuid();
    performanceRecordingTake->name = txt::substring (txt::trim (requestedName), 0, 80);
    if (performanceRecordingTake->name.empty())
        performanceRecordingTake->name = "Performance "
                                      + std::to_string (rack->getPerformance().performanceTakes.size() + 1);
    performanceRecordingTake->createdAt = cb::iso8601 (cb::nowMs());
    const auto clock = engine.recentMidi (0.01);
    performanceRecordingGeneration = clock.generation;
    performanceRecordingTake->sampleRate = clock.sampleRate;
    performanceRecordingTake->startPositionPpq = engine.getTransport().getPositionPpq();
    performanceRecordingTake->transportWasPlaying = engine.getTransport().isPlaying();
    performanceRecordingTake->initialStateJson = toJson (initialState);
    performanceRecordingStartSample = clock.endSample;
    performanceRecordingMidiCursor = performanceRecordingStartSample;
    performanceRecordingMidi.clear();
    performanceRecordingMidi.reserve (32768);
    performanceRecording = true;
    emitState();
}

bool InstrumentHostService::drainPerformanceRecordingMidi()
{
    if (! performanceRecording)
        return true;

    const auto snapshot = rack->getEngine().midiSinceSample (performanceRecordingMidiCursor);
    if (snapshot.generation != performanceRecordingGeneration)
    {
        performanceRecordingTake->truncated = true;
        return false;
    }
    performanceRecordingTake->truncated |= snapshot.eventCapacityReached;

    for (const auto& event : snapshot.events)
    {
        if (event.samplePosition < performanceRecordingMidiCursor
            || event.samplePosition < performanceRecordingStartSample)
            continue;
        if (performanceRecordingMidi.size() >= maxPerformanceMidiEvents)
        {
            performanceRecordingTake->truncated = true;
            break;
        }
        performanceRecordingMidi.push_back (event);
    }
    performanceRecordingMidiCursor = std::max (performanceRecordingMidiCursor,
                                               (std::int64_t) snapshot.endSample);
    return true;
}

void InstrumentHostService::recordPerformanceAction (const cv::Value& payload)
{
    if (! performanceRecording || performanceReplayDispatching || ! payload.isObject())
        return;
    const auto command = textOf (prop (payload, "cmd"));
    if (! isPerformanceReplayableCommand (command))
        return;

    if ((int) performanceRecordingTake->actions.size() >= maxPerformanceActions)
    {
        performanceRecordingTake->truncated = true;
        return;
    }

    const auto position = rack->getEngine().midiHistorySamplePosition (performanceRecordingGeneration);
    if (position < performanceRecordingStartSample) return;
    cr::PerformanceTakeAction action;
    action.sampleOffset = position - performanceRecordingStartSample;
    action.commandJson = toJson (payload);
    performanceRecordingTake->actions.push_back (std::move (action));
}

void InstrumentHostService::finishPerformanceRecording()
{
    if (! performanceRecording)
    {
        emitError ("No whole performance is recording.");
        return;
    }

    const bool continuous = drainPerformanceRecordingMidi();
    const auto endSample = performanceRecordingMidiCursor;
    performanceRecordingTake->durationSamples = std::max ((std::int64_t) 0,
        endSample - performanceRecordingStartSample);
    performanceRecordingTake->midiEventCount = (int) performanceRecordingMidi.size();
    performanceRecordingTake->midiDataBase64 = encodePerformanceMidi (
        performanceRecordingMidi, performanceRecordingStartSample);

    performanceRecording = false;
    performanceRecordingStartSample = 0;
    performanceRecordingMidiCursor = 0;
    performanceRecordingMidi.clear();
    const_cast<Performance&> (rack->getPerformance()).performanceTakes.push_back (
        std::move (*performanceRecordingTake));
    *performanceRecordingTake = PerformanceTake {};
    savePerformance();
    emitState();
    if (!continuous) emitError ("Audio timing restarted. The performance take was saved up to its last captured block.");
}

void InstrumentHostService::cancelPerformanceRecording()
{
    if (! performanceRecording)
        return;
    performanceRecording = false;
    *performanceRecordingTake = PerformanceTake {};
    performanceRecordingStartSample = 0;
    performanceRecordingMidiCursor = 0;
    performanceRecordingMidi.clear();
    emitState();
}

bool InstrumentHostService::startPerformanceReplay (const std::string& takeId)
{
    if (performanceRecording)
    {
        emitError ("Finish or cancel the performance recording before replaying a take.");
        return false;
    }

    const auto& current = rack->getPerformance();
    const PerformanceTake* found = nullptr;
    for (const auto& take : current.performanceTakes)
        if (take.takeId == takeId)
        {
            found = &take;
            break;
        }
    if (found == nullptr)
    {
        emitError ("That performance take no longer exists.");
        return false;
    }

    cv::Value stored;
    try { stored = cv::parse (found->initialStateJson); }
    catch (const std::exception&)
    {
        emitError ("That performance take's starting state is damaged.");
        return false;
    }
    Performance initial;
    if (! Performance::fromVar (stored, initial))
    {
        emitError ("That performance take's starting state cannot be restored.");
        return false;
    }

    const auto take = *found;
    const auto retainedTakes = current.performanceTakes;
    stopPerformanceReplay (false);
    // The take started on the rack that is loaded now: its starting states go into the running
    // plug-ins, and nothing is relaunched. Otherwise the restore rebuilds the rack, relaunching
    // every plug-in, and their editors close with them.
    const bool matches = liveRackMatches (initial);
    int pluginCount = 0;
    for (const auto& [id, ceId] : pluginPlaces (initial))
        pluginCount += ceId.empty() ? 0 : 1;
    std::vector<std::string> kept;
    std::vector<std::pair<std::string, EditorPlace>> openEditors;
    for (const auto& targetId : editorTargetIds)   openEditors.emplace_back (targetId, EditorPlace::docked);
    for (const auto& targetId : floatingEditorIds) openEditors.emplace_back (targetId, EditorPlace::floating);
    initial.performanceTakes = retainedTakes;
    applyPerformance (std::move (initial), matches ? &kept : nullptr);

    performanceReplay = {};
    // What happened, not what was hoped: a plug-in with no starting state, or one that refused
    // it, was reloaded.
    performanceReplay.reusedPlugins = (int) kept.size();
    performanceReplay.reloadedPlugins = pluginCount - (int) kept.size();
    performanceReplay.inPlace = matches && performanceReplay.reloadedPlugins == 0;
    // Kept in place too: a plug-in that refused its state was reloaded, and its editor with it.
    performanceReplay.editors = std::move (openEditors);
    performanceReplay.state = PerformanceReplayRuntime::State::restoring;
    *performanceReplay.take = take;
    performanceReplay.midi = decodePerformanceMidi (take);
    performanceReplay.restoreStartedMs = cb::counterMs();
    rack->getEngine().clearReplayMidi();
    emitState();
    return true;
}

bool InstrumentHostService::liveRackMatches (const Performance& start) const
{
    // Same parts, and the same plug-in class in every part and insert slot, each one running.
    if (! instrumentLoadsInFlight.empty())
        return false;
    const auto live = pluginPlaces (rack->getPerformance());
    if (live != pluginPlaces (start))
        return false;
    const auto& model = rack->getPerformance();
    for (const auto& [id, ceId] : live)
        if (! ceId.empty() && (model.findPart (id) != nullptr ? rack->getInstrument (id) : rack->getEffect (id)) == nullptr)
            return false;
    return true;
}

std::map<std::string, std::string> InstrumentHostService::pluginPlaces (const Performance& performance)
{
    std::map<std::string, std::string> places;
    const auto addEffects = [&] (const auto& slots)
    {
        for (const auto& slot : slots)
            if (! slot.pluginCeId.empty())
                places[slot.effectId] = slot.pluginCeId;
    };
    for (const auto& part : performance.parts)
    {
        places[part.partId] = part.hardware || part.liveInput ? std::string() : part.pluginCeId;
        addEffects (part.effects);
    }
    addEffects (performance.masterEffects);
    for (const auto& chain : performance.returns) addEffects (chain.effects);
    for (const auto& chain : performance.buses)   addEffects (chain.effects);
    return places;
}

void InstrumentHostService::stopPerformanceReplay (bool announce)
{
    if (performanceReplay.state == PerformanceReplayRuntime::State::idle)
        return;
    rack->getEngine().clearReplayMidi();
    rack->getEngine().panic();
    performanceReplay = {};
    if (announce)
        emitState();
}

void InstrumentHostService::tickPerformanceReplay()
{
    if (performanceReplay.state == PerformanceReplayRuntime::State::idle)
        return;

    auto& engine = rack->getEngine();
    if (performanceReplay.state == PerformanceReplayRuntime::State::restoring)
    {
        bool ready = true;
        const auto& model = rack->getPerformance();
        for (const auto& part : model.parts)
        {
            if (! part.hardware && ! part.pluginCeId.empty()
                && ! rack->partHasInstrument (part.partId))
                ready = false;
            for (const auto& effect : part.effects)
                if (! effect.pluginCeId.empty() && rack->getEffect (effect.effectId) == nullptr)
                    ready = false;
        }
        const auto inspectEffects = [&] (const auto& chains)
        {
            for (const auto& chain : chains)
                for (const auto& effect : chain.effects)
                    if (! effect.pluginCeId.empty() && rack->getEffect (effect.effectId) == nullptr)
                        ready = false;
        };
        inspectEffects (model.returns);
        inspectEffects (model.buses);
        for (const auto& effect : model.masterEffects)
            if (! effect.pluginCeId.empty() && rack->getEffect (effect.effectId) == nullptr)
                ready = false;

        const auto timedOut = cb::counterMs()
                            - performanceReplay.restoreStartedMs > 15000.0;
        if (! ready && ! timedOut)
            return;
        performanceReplay.degraded = ! ready;

        auto& transport = engine.getTransport();
        transport.setPosition (performanceReplay.take->startPositionPpq);
        if (performanceReplay.take->transportWasPlaying)
            transport.start();
        else
            transport.stop();
        performanceReplay.startSample = engine.midiHistorySamplePosition()
                                      + std::max (1, options.blockSize);
        performanceReplay.state = PerformanceReplayRuntime::State::playing;
        // The rack is back: so are the editors that were open when the replay began (after a
        // restore in place they never closed, and this leaves them as they are).
        if (const auto editors = std::exchange (performanceReplay.editors, {}); ! editors.empty())
        {
            for (const auto& [targetId, place] : editors)
                reopenEditor (targetId, place);
            emitState();
        }
    }

    const auto currentSample = engine.midiHistorySamplePosition();
    const auto elapsed = std::max ((std::int64_t) 0,
                                   currentSample - performanceReplay.startSample);
    const auto recordedRate = std::max (1.0, performanceReplay.take->sampleRate);
    const auto currentRate = std::max (1.0, engine.midiHistorySampleRate());
    const auto sampleScale = currentRate / recordedRate;
    const auto recordedElapsed = (std::int64_t) std::llround ((double) elapsed / sampleScale);
    const auto lookAhead = recordedElapsed + (std::int64_t) std::llround (recordedRate * 2.0);

    while (performanceReplay.nextMidi < performanceReplay.midi.size()
           && performanceReplay.midi[performanceReplay.nextMidi].samplePosition <= lookAhead
           && engine.replayMidiSlotsAvailable() > 0)
    {
        const auto& event = performanceReplay.midi[performanceReplay.nextMidi];
        if (! engine.scheduleReplayMidi (event.message(),
                performanceReplay.startSample
                  + (std::int64_t) std::llround ((double) event.samplePosition * sampleScale)))
            break;
        ++performanceReplay.nextMidi;
    }

    while (performanceReplay.nextAction < (int) performanceReplay.take->actions.size()
           && performanceReplay.take->actions[(size_t) performanceReplay.nextAction]
                    .sampleOffset <= recordedElapsed)
    {
        const auto& action = performanceReplay.take->actions[(size_t) performanceReplay.nextAction++];
        const auto payload = fromJson (action.commandJson);
        if (payload.isObject())
        {
            const ScopedValueSetter<bool> replayScope (performanceReplayDispatching, true);
            handleCommand (payload);
        }
    }

    const auto duration = std::max ((std::int64_t) 1,
        (std::int64_t) std::llround ((double) performanceReplay.take->durationSamples * sampleScale));
    performanceReplay.progress = (float) clampTo (0.0, 1.0,
                                                  (double) elapsed / (double) duration);
    if (elapsed >= duration
        && performanceReplay.nextMidi >= performanceReplay.midi.size()
        && performanceReplay.nextAction >= (int) performanceReplay.take->actions.size()
        && ! engine.hasReplayMidiPending())
    {
        performanceReplay.progress = 1.0f;
        performanceReplay.state = PerformanceReplayRuntime::State::idle;
        engine.panic();
        emitState();
    }
}

void InstrumentHostService::clearGestureLanes (const std::string& clipId)
{
    auto& performance = const_cast<Performance&> (rack->getPerformance());
    auto* clip = performance.findClip (clipId);
    auto* pattern = clip != nullptr ? performance.findPattern (clip->patternId) : nullptr;
    if (clip == nullptr || pattern == nullptr || (! clip->looperLayer && ! clip->gestureClip))
    {
        emitError ("That clip has no recorded gesture performance.");
        return;
    }
    if (gestureRecording && gestureTargetClipId == clipId)
    {
        emitError ("Finish or cancel the gesture take before clearing it.");
        return;
    }

    std::vector<std::string> removedSourceIds;
    for (const auto& lane : pattern->lanes)
        if (lane.type == perf::LaneType::parameter && lane.lockSourceLaneId.empty())
            removedSourceIds.push_back (lane.laneId);

    for (int laneIndex = (int) pattern->lanes.size(); --laneIndex >= 0;)
    {
        const auto& lane = pattern->lanes[(size_t) laneIndex];
        if (txt::contains (removedSourceIds, lane.laneId)
            || txt::contains (removedSourceIds, lane.lockSourceLaneId))
            pattern->lanes.erase (pattern->lanes.begin() + laneIndex);
    }
    clip->gesturePasses = 0;

    recompilePerformance();
    savePerformance();
    emitState();
}

void InstrumentHostService::applyAutomationValue (const std::string& targetId,
                                                  const std::string& parameterId, float value)
{
    // No gestures: automation is a continuous stream, and a begin/end pair around every value
    // would tell the host a human is grabbing the control sixty times a second. The common
    // base path also marks plug-in writes as ours, preventing a gesture clip from recording
    // its own playback, and adds any active modulation afterwards.
    writeTargetBaseValue (targetId, parameterId, value);
}

void InstrumentHostService::sendShowMidiCues (const std::vector<perf::ShowMidiCue>& cues)
{
    if (cues.empty() || restoringEditHistory || spareMuted->load()) return;
    const auto ports = listMidiOutputsNow();
    std::map<std::string, MidiSink> sinks;
    std::vector<std::string> unavailable;
    for (const auto& cue : cues)
    {
        const auto id = availableMidiPort (ports, cue.portId, cue.portName);
        if (! id.empty() && ! sinks.contains (id))
        {
            std::string error;
            sinks.emplace (id, openMidiOutputNow (id, error));
        }
        if (id.empty() || ! sinks.at (id))
        {
            txt::addIfNotAlreadyThere (unavailable, cue.portName.empty() ? cue.portId : cue.portName);
            continue;
        }
        cm::MidiBuffer packet;
        packet.addEvent (cue.program ? cm::MidiMessage::programChange (cue.channel, cue.number)
                                     : cm::MidiMessage::controllerEvent (cue.channel, cue.number, cue.value), 0);
        sinks.at (id) (packet);
    }
    if (! unavailable.empty()) emitError ("MIDI cue output unavailable or ambiguous: " + txt::join (unavailable, ", "));
}

void InstrumentHostService::applySceneState (const perf::Scene& scene)
{
    currentSceneId = scene.sceneId;
    queueCommandSequence (scene.commandSteps, scene.sceneId);
    sendShowMidiCues (scene.midiCues);
    sendShowOscCues (scene.oscCues);
    // Boolean state remains a boundary action. Crossfading a mute or half-enabling a plug-in
    // has no useful meaning, whereas levels and normalized parameters can move coherently.
    sceneMorph = {};
    for (const auto& slot : scene.slots)
    {
        rack->setEnabled (slot.partId, slot.enabled);
        rack->setMute (slot.partId, slot.mute);
    }

    // Recalling a scene focuses the part it was made on. In Build that also brings its editor
    // up; on stage an editor opening over the set is the last thing wanted.
    if (! scene.focusPartId.empty() && rack->focusPart (scene.focusPartId) && ! stageLocked)
        showEditorFor (scene.focusPartId);

    if (! scene.pageId.empty() && rack->getPerformance().findPage (scene.pageId) != nullptr)
    {
        currentSurfacePageId = scene.pageId;
        requestedSurfacePageId = scene.pageId;
        requestedSurfacePageForSong = false;   // a song that launched this scene says so itself
    }

    if (scene.tempo > 0.0)
    {
        rack->getEngine().getTransport().setTempo (scene.tempo);
        const_cast<Performance&> (rack->getPerformance()).transport.tempo = scene.tempo;
    }

    const auto currentBaseValue = [this] (const std::string& targetId,
                                          const std::string& parameterId,
                                          float& value) -> bool
    {
        for (const auto& route : rack->getPerformance().modulationRoutes)
            if (route.targetId == targetId && route.parameterId == parameterId
                && (isVirtualParameterId (parameterId)
                    || route.targetCeId == targetClassCeId (targetId)))
            {
                value = route.baseValue;
                return true;
            }

        if (isVirtualParameterId (parameterId))
        {
            if (! virtualParameterExists (targetId, parameterId))
                return false;
            value = virtualParameterValue (targetId, parameterId);
            return true;
        }

        if (auto* parameter = resolveParameter (targetId, parameterId))
        {
            value = parameter->getValue();
            return true;
        }
        return false;
    };

    std::vector<SceneMorphTarget> targets;
    const auto addTarget = [&] (const std::string& targetId,
                                const std::string& parameterId, float endValue)
    {
        float startValue = 0.0f;
        if (! currentBaseValue (targetId, parameterId, startValue))
            return;

        for (auto& existing : targets)
            if (existing.targetId == targetId && existing.parameterId == parameterId)
            {
                existing.endValue = clampTo (0.0f, 1.0f, endValue);
                return;
            }
        targets.push_back ({ targetId, parameterId, clampTo (0.0f, 1.0f, startValue),
                             clampTo (0.0f, 1.0f, endValue) });
    };

    for (const auto& slot : scene.slots)
    {
        if (slot.applyVolume)
            addTarget (slot.partId, "@gain", slot.volume * 0.5f);
        if (slot.applyPan)
            addTarget (slot.partId, "@pan", (slot.pan + 1.0f) * 0.5f);
    }

    for (const auto& value : scene.macros)
        addTarget (value.macroId, "@macro", value.value);

    for (const auto& value : scene.parameters)
    {
        if (! isVirtualParameterId (value.parameterId)
            && value.targetCeId != targetClassCeId (value.targetId))
            continue;
        addTarget (value.targetId, value.parameterId, value.value);
    }

    if (scene.morphBeats <= 0.0 || targets.empty())
    {
        for (const auto& target : targets)
            writeTargetBaseValue (target.targetId, target.parameterId, target.endValue);
    }
    else
    {
        auto& transport = rack->getEngine().getTransport();
        sceneMorph.active = true;
        sceneMorph.followsTransport = transport.isPlaying();
        sceneMorph.sceneId = scene.sceneId;
        sceneMorph.name = scene.name;
        sceneMorph.durationBeats = scene.morphBeats;
        sceneMorph.startPpq = transport.getPositionPpq();
        sceneMorph.lastPpq = sceneMorph.startPpq;
        sceneMorph.startMs = cb::counterMs();
        sceneMorph.durationMs = scene.morphBeats * 60000.0
                              / std::max (1.0, transport.getTempo());
        sceneMorph.lastReportedBucket = 0;
        sceneMorph.targets = std::move (targets);
    }

    savePerformance();
}

void InstrumentHostService::tickSceneMorph()
{
    if (! sceneMorph.active)
        return;

    const auto& transport = rack->getEngine().getTransport();
    double progress = 0.0;
    if (sceneMorph.followsTransport)
    {
        // A stopped transport freezes a beat-defined morph. Restarting continues from the
        // same musical position instead of letting a wall clock silently finish the scene.
        if (! transport.isPlaying())
        {
            sceneMorph.lastPpq = -1.0;
            return;
        }

        const auto ppq = transport.getPositionPpq();
        if (sceneMorph.lastPpq >= 0.0)
        {
            const auto delta = ppq - sceneMorph.lastPpq;
            // A Play command may rewind; that is a new origin, not negative morph time.
            if (delta >= 0.0)
                sceneMorph.elapsedBeats += delta;
        }
        sceneMorph.lastPpq = ppq;
        progress = sceneMorph.elapsedBeats / std::max (0.001, sceneMorph.durationBeats);
    }
    else
    {
        progress = (cb::counterMs() - sceneMorph.startMs)
                 / std::max (1.0, sceneMorph.durationMs);
    }

    sceneMorph.progress = clampTo (0.0f, 1.0f, (float) progress);
    for (const auto& target : sceneMorph.targets)
        writeTargetBaseValue (target.targetId, target.parameterId,
                              target.startValue
                                + (target.endValue - target.startValue) * sceneMorph.progress);

    const auto done = sceneMorph.progress >= 1.0f;
    const auto reportBucket = clampTo (0, 20,
                                       (int) std::floor (sceneMorph.progress * 20.0f));
    const auto report = done || reportBucket != sceneMorph.lastReportedBucket;
    sceneMorph.lastReportedBucket = reportBucket;

    if (done)
    {
        // Persist only the landing, never thirty intermediate session revisions per second.
        savePerformance();
        sceneMorph = {};
    }

    if (report)
        emitState();
}

void InstrumentHostService::captureSceneFromRack (perf::Scene& scene)
{
    const auto& performance = rack->getPerformance();

    const auto currentBaseValue = [this, &performance] (const std::string& targetId,
                                                        const std::string& parameterId,
                                                        float& value) -> bool
    {
        for (const auto& route : performance.modulationRoutes)
            if (route.targetId == targetId && route.parameterId == parameterId
                && (isVirtualParameterId (parameterId)
                    || route.targetCeId == targetClassCeId (targetId)))
            {
                value = route.baseValue;
                return true;
            }

        if (isVirtualParameterId (parameterId))
        {
            if (! virtualParameterExists (targetId, parameterId))
                return false;
            value = virtualParameterValue (targetId, parameterId);
            return true;
        }
        if (auto* parameter = resolveParameter (targetId, parameterId))
        {
            value = parameter->getValue();
            return true;
        }
        return false;
    };

    scene.slots.clear();
    for (const auto& part : performance.parts)
    {
        float volume = part.volume * 0.5f;
        float pan = (part.pan + 1.0f) * 0.5f;
        currentBaseValue (part.partId, "@gain", volume);
        currentBaseValue (part.partId, "@pan", pan);
        scene.slots.push_back ({ part.partId, part.enabled, part.mute, volume * 2.0f, true,
                                 pan * 2.0f - 1.0f, true });
    }

    scene.macros.clear();
    for (const auto& macro : performance.macros)
    {
        auto value = macro.value;
        currentBaseValue (macro.macroId, "@macro", value);
        scene.macros.push_back ({ macro.macroId, value });
    }

    scene.parameters.clear();
    std::vector<std::string> capturedAddresses;
    for (const auto& page : performance.pages)
        for (const auto& slot : page.slots)
        {
            const auto& binding = slot.binding;
            if (binding.isEmpty() || ! bindingResolves (binding)
                || binding.parameterId == "@gain" || binding.parameterId == "@pan"
                || binding.parameterId == "@macro")
                continue;

            const auto address = binding.partId + "\n" + binding.parameterId;
            if (txt::contains (capturedAddresses, address))
                continue;

            float value = 0.0f;
            if (! currentBaseValue (binding.partId, binding.parameterId, value))
                continue;
            capturedAddresses.push_back (address);
            scene.parameters.push_back ({ binding.partId, binding.pluginCeId, binding.parameterId,
                                          clampTo (0.0f, 1.0f, value) });
        }

    scene.clipIds.clear();
    for (int i = 0; i < (int) performance.clips.size(); ++i)
        if (rack->getEngine().isClipActive (i))
            scene.clipIds.push_back (performance.clips[(size_t) i].clipId);

    scene.focusPartId = performance.focusedPartId;
    scene.pageId = currentSurfacePageId;
}

int InstrumentHostService::queueSceneLaunch (const std::string& sceneId,
                                             perf::Quantize quantize, double intoPpq)
{
    const auto& performance = rack->getPerformance();
    const auto* scene = performance.findScene (sceneId);
    if (scene == nullptr)
        return 0;

    std::vector<int> clipIndices;
    for (const auto& clipId : scene->clipIds)
    {
        const auto index = performance.indexOfClip (clipId);
        if (index >= 0)
            clipIndices.push_back (index);
    }

    // The engine decides WHEN (the quantization boundary) and tells us when it landed; the
    // rest of the scene is applied at that instant, so the whole recall is one musical event.
    const auto token = nextSceneToken++;
    if (!rack->getEngine().launchScene (clipIndices, scene->stopOtherClips, quantize, token, intoPpq))
        return 0;
    pendingScenes[token] = sceneId;
    if (!sequencePath.empty()) sceneSequencePaths[token] = sequencePath;

    // A parked transport has no boundary to wait for, so the scene applies immediately —
    // otherwise recalling a scene before pressing play would appear to do nothing.
    if (! rack->getEngine().getTransport().isPlaying())
    {
        applySceneState (*scene);
        pendingScenes.erase (token);
        sceneSequencePaths.erase (token);
    }

    return token;
}

bool InstrumentHostService::launchScene (const std::string& sceneId)
{
    const auto* scene = rack->getPerformance().findScene (sceneId);
    return scene != nullptr && queueSceneLaunch (sceneId, scene->launchQuantize) != 0;
}

const perf::Arrangement& InstrumentHostService::playingArrangement() const
{
    const auto& performance = rack->getPerformance();
    if (isPositiveAndBelow (performance.setlist.currentIndex, performance.setlist.items.size()))
        return performance.setlist.items[(size_t) performance.setlist.currentIndex].sections;
    return performance.arrangement;
}

perf::Arrangement* InstrumentHostService::arrangementFor (const std::string& songId)
{
    auto& performance = const_cast<Performance&> (rack->getPerformance());
    if (songId.empty())
        return &performance.arrangement;
    for (auto& song : performance.setlist.items)
        if (song.itemId == songId)
            return &song.sections;
    return nullptr;
}

static double barsBefore (const perf::Arrangement& song, int index)
{
    double bars = 0.0;
    for (int i = 0; i < index && i < (int) song.items.size(); ++i)
        bars += song.items[(size_t) i].bars;
    return bars;
}

static double barsIn (const perf::Arrangement& song)
{
    return barsBefore (song, (int) song.items.size());
}

std::string InstrumentHostService::currentSongId() const
{
    const auto& setlist = rack->getPerformance().setlist;
    return isPositiveAndBelow (setlist.currentIndex, setlist.items.size())
             ? setlist.items[(size_t) setlist.currentIndex].itemId : std::string();
}

bool InstrumentHostService::startArrangementPlayback (int index)
{
    const auto& song = playingArrangement();
    if (! isPositiveAndBelow (index, song.items.size()))
        return false;
    const auto bars = barsBefore (song, index);
    if (! startSong (bars, true))
        return false;
    songCursor = bars;
    return true;
}

bool InstrumentHostService::startSong (double bars, bool atNextBar)
{
    const auto& song = playingArrangement();
    if (song.items.empty())
        return false;

    bars = clampTo (0.0, std::max (0.0, barsIn (song) - 0.001), bars);
    int index = 0;
    while (index + 1 < (int) song.items.size() && bars >= barsBefore (song, index + 1) - 1.0e-6)
        ++index;
    const auto& item = song.items[(size_t) index];
    const auto* scene = rack->getPerformance().findScene (item.sceneId);
    if (scene == nullptr)
        return false;

    auto& transport = rack->getEngine().getTransport();
    const bool running = transport.isPlaying();
    const bool followsDaw = transport.isHostSyncEnabled();
    if (followsDaw && ! running)
    {
        emitError ("Your DAW starts and stops HoSTage here. Press play there first, then play the song.");
        return true;
    }

    const auto barPpq = transport.barLengthPpq();
    const auto sectionPpq = barsBefore (song, index) * barPpq;
    const auto intoPpq = std::max (0.0, bars * barPpq - sectionPpq);
    const bool wasInSong = arrangementPlaying;
    const bool waits = running && (atNextBar || followsDaw);
    // Moved about inside the section that plays: its sounds are set already, and its loop stays.
    const bool sameSection = ! waits && wasInSong && arrangementQueuedIndex < 0 && index == arrangementCurrentIndex;
    const bool stays = sameSection && sectionStays;
    const auto loop = sameSection ? rehearsalLoopId : std::string();

    if (wasInSong)
        stopArrangementPlayback (true);

    if (waits)
    {
        const auto startPpq = transport.nextBoundary (transport.getPositionPpq() + 1.0e-4, perf::Quantize::bar);
        const auto token = queueSceneLaunch (item.sceneId, perf::Quantize::bar, intoPpq);
        if (token == 0) return false;
        arrangementItemStartPpq = startPpq - intoPpq;
        arrangementCurrentIndex = -1;
        arrangementQueuedIndex = index;
        pendingArrangementLaunches[token] = { index, arrangementItemStartPpq };
    }
    else
    {
        // The clock counts the song's own bars, so what follows it (a MIDI clock, a synced LFO)
        // is where the song is.
        transport.setPosition (sectionPpq + intoPpq);
        if (sameSection)
        {
            std::vector<int> clips;
            for (const auto& clipId : scene->clipIds)
                if (const auto at = rack->getPerformance().indexOfClip (clipId); at >= 0) clips.push_back (at);
            if (! rack->getEngine().launchScene (clips, false, perf::Quantize::immediate, 0, intoPpq)) return false;
        }
        else if (queueSceneLaunch (item.sceneId, perf::Quantize::immediate, intoPpq) == 0)
            return false;
        arrangementItemStartPpq = sectionPpq;
        arrangementCurrentIndex = index;
        arrangementQueuedIndex = -1;
        if (! running) transport.continuePlayback();
        if (! sameSection) queueCommandSequence (item.commandSteps, item.itemId);
    }

    arrangementPlaying = true;
    arrangementStopAtPpq = -1.0;
    sectionStays = stays;
    rehearsalLoopId = loop;
    songCursorId = currentSongId();
    songStoppedAt = -1.0;
    shownAtCursor = false;

    if (! wasInSong)
    {
        cv::Object event;
        event.set ("index", index);
        event.set ("name", item.name);
        emitScriptEvent ("arrangementStarted", cv::Value (std::move (event)));
    }
    return true;
}

double InstrumentHostService::songBars() const
{
    const auto& song = playingArrangement();
    if (arrangementPlaying && isPositiveAndBelow (arrangementCurrentIndex, song.items.size()))
    {
        const auto& transport = rack->getEngine().getTransport();
        return barsBefore (song, arrangementCurrentIndex)
             + clampTo (0.0, (double) song.items[(size_t) arrangementCurrentIndex].bars,
                        (transport.getPositionPpq() - arrangementItemStartPpq) / transport.barLengthPpq());
    }
    return songCursorId == currentSongId() ? std::min (songCursor, std::max (0.0, barsIn (song) - 1.0)) : 0.0;
}

void InstrumentHostService::shownPosition (int& bar, int& beat, double& fraction) const
{
    const auto& transport = rack->getEngine().getTransport();
    if ((arrangementPlaying && arrangementCurrentIndex >= 0) || (shownAtCursor && ! transport.isPlayingOrPending()))
        transport.barsBeatsAt (songBars() * transport.barLengthPpq(), bar, beat, fraction);
    else
        transport.positionInBarsBeats (bar, beat, fraction);
}

std::optional<std::string> InstrumentHostService::songToPlay (const std::string& asked)
{
    if (! entitlements().allows (cl::Feature::scenesAndSetlists)) return {};
    const auto written = [this] (const std::string& songId)
    {
        const auto* song = arrangementFor (songId);
        return song != nullptr && ! song->items.empty();
    };
    if (! asked.empty()) return written (asked) ? std::optional (asked) : std::nullopt;
    if (arrangementPlaying) return currentSongId();

    const auto& engine = rack->getEngine();
    if (engine.getTransport().isPlayingOrPending()) return {};   // patterns are playing

    // Clips set ready by hand are what play then starts. A song takes its own along when it stops.
    const auto& performance = rack->getPerformance();
    for (int i = 0; i < (int) performance.clips.size(); ++i)
        if (engine.isClipActive (i) || engine.isClipPending (i)) return {};

    if (isPositiveAndBelow (performance.setlist.currentIndex, performance.setlist.items.size()))
        return written (currentSongId()) ? std::optional (currentSongId()) : std::nullopt;
    for (const auto& item : performance.setlist.items)
        if (! item.sections.items.empty()) return item.itemId;
    return written ({}) ? std::optional (std::string()) : std::nullopt;
}

void InstrumentHostService::playTransport (const std::string& asked, bool fromTop)
{
    auto& transport = rack->getEngine().getTransport();
    const auto song = songToPlay (asked);
    if (! song)
    {
        shownAtCursor = false;
        if (! transport.isPlayingOrPending()) transport.start();
        return;
    }
    if (arrangementPlaying && currentSongId() == *song) return;
    if (fromTop || songCursorId != *song) songCursor = 0.0;
    songCursorId = *song;

    const auto& items = rack->getPerformance().setlist.items;
    for (int i = 0; i < (int) items.size(); ++i)
        if (items[(size_t) i].itemId == *song && currentSongId() != *song)
        {
            songToStart = *song;
            if (! goToSetlistItem (i)) songToStart.clear();
            return;
        }
    if (! startSong (songBars(), false))
        emitError ("That section cannot be played: its scene is gone.");
}

void InstrumentHostService::parkSong()
{
    auto& transport = rack->getEngine().getTransport();
    transport.stop();
    transport.setPosition (songBars() * transport.barLengthPpq());
    shownAtCursor = true;
}

void InstrumentHostService::stopTransport()
{
    auto& transport = rack->getEngine().getTransport();
    // Stopped halfway, a song that was being recorded is no song: the file goes.
    if (songExportRunning() && songExport.phase != SongExport::Phase::ringing) endSongRecording ({});
    queuedCommands.clear();
    sequenceRamps.clear();
    songToStart.clear();
    if (arrangementPlaying)
    {
        const auto at = songBars();
        stopArrangementPlayback (true);
        parkSong();
        songStoppedAt = at;
    }
    else if (transport.isPlayingOrPending() && ! transport.isHostSyncEnabled())
    {
        transport.stop();
        shownAtCursor = false;
    }
    else
    {
        // Stopped already: once more goes to the beginning, and lets go of what was set ready by hand.
        rack->getEngine().stopAllClips (perf::Quantize::immediate);
        songCursor = 0.0;
        songStoppedAt = -1.0;
        transport.setPosition (0.0);
        shownAtCursor = true;
    }
}

void InstrumentHostService::continueTransport()
{
    auto& transport = rack->getEngine().getTransport();
    if (transport.isPlayingOrPending()) return;
    if (songStoppedAt >= 0.0 && songCursorId == currentSongId() && startSong (songStoppedAt, false)) return;
    shownAtCursor = false;
    transport.continuePlayback();
}

void InstrumentHostService::moveSong (const std::string& songId, double bars, bool byBars)
{
    const auto* song = arrangementFor (songId);
    if (song == nullptr || song->items.empty()) return;
    const auto last = barsIn (*song) - 1.0;
    const bool current = songId == currentSongId();

    if (arrangementPlaying && current)
    {
        // A bar back or on keeps the beat; a bar that is pointed at begins there.
        const auto to = byBars ? songBars() + bars : bars;
        if (to > last + 1.0 - 1.0e-3) return;
        startSong (std::max (0.0, to), false);
        if (! byBars) songCursor = clampTo (0.0, last, bars);
        return;
    }

    const auto from = songCursorId == songId ? songCursor : 0.0;
    songCursor = clampTo (0.0, last, std::floor (byBars ? from + bars : bars));
    songCursorId = songId;
    songStoppedAt = -1.0;
    auto& transport = rack->getEngine().getTransport();
    if (! transport.isPlayingOrPending())
    {
        transport.setPosition (songCursor * transport.barLengthPpq());
        shownAtCursor = true;
    }
}

bool setSectionEnergy (const perf::CompiledSong& song, const Performance& performance, const perf::ArrangementItem& section,
                       double bars, const std::function<bool (const std::string&)>& byHand)
{
    if (! section.useEnergy) return false;
    const auto fraction = section.riseBars ? clampTo (0.0, 1.0, bars / section.riseBars) : 1.0;
    const auto* scene = performance.findScene (section.sceneId);
    if (scene == nullptr) return false;
    for (const auto& id : scene->clipIds)
        if (const auto* clip = performance.findClip (id); clip != nullptr && ! (byHand && byHand (clip->patternId)))
            if (const auto at = song.indexOfPattern (clip->patternId); at >= 0)
                if (const auto& gain = song.patterns[(std::size_t) at].energy)
                    gain->store (roundToInt (section.startEnergy + (section.endEnergy - section.startEnergy) * fraction));
    return true;
}

void InstrumentHostService::endSectionEnergy()
{
    if(energySection.empty())return;
    if(const auto* song=rack->getEngine().getSong())
        for(const auto& pattern:song->patterns)
            if(pattern.energy)if(const auto* model=rack->getPerformance().findPattern(pattern.patternId))
                pattern.energy->store(model->energy);
    energySection={};manualSectionEnergy.clear();
}

void InstrumentHostService::stopArrangementPlayback (bool stopClips)
{
    endSectionEnergy();
    rehearsalLoopId.clear();
    if (stopClips)
        rack->getEngine().stopAllClips (perf::Quantize::immediate);

    for (const auto& [token, launch] : pendingArrangementLaunches)
    {
        unused (launch);
        pendingScenes.erase (token);
        sceneSequencePaths.erase (token);
    }
    pendingArrangementLaunches.clear();
    arrangementPlaying = false;
    arrangementCurrentIndex = -1;
    arrangementQueuedIndex = -1;
    chosenSection = -1;
    sectionStays = false;
    arrangementItemStartPpq = 0.0;
    arrangementStopAtPpq = -1.0;
}

int InstrumentHostService::sectionAfterThis() const
{
    const auto count = (int) playingArrangement().items.size();
    if (arrangementQueuedIndex >= 0) return arrangementQueuedIndex;
    if (isPositiveAndBelow (chosenSection, count)) return chosenSection;
    if (sectionStays || (isPositiveAndBelow (arrangementCurrentIndex, count)
        && playingArrangement().items[(size_t) arrangementCurrentIndex].itemId == rehearsalLoopId))
        return arrangementCurrentIndex;
    if (arrangementCurrentIndex + 1 < count) return arrangementCurrentIndex + 1;
    return playingArrangement().loop && count > 0 && ! songExportRunning() ? 0 : -1;
}

bool InstrumentHostService::goToSection (int index, bool now)
{
    const auto& items = playingArrangement().items;
    if (! isPositiveAndBelow (index, items.size())
        || rack->getPerformance().findScene (items[(size_t) index].sceneId) == nullptr)
        return false;
    if (! arrangementPlaying || arrangementCurrentIndex < 0)
        return startArrangementPlayback (index);

    sectionStays = false;
    const bool ending = arrangementStopAtPpq >= 0.0;
    if (! now && chosenSection != index && ! ending)
    {
        chosenSection = index;
        // The next one is already on its way in the last half beat: this one goes in its place.
        if (arrangementQueuedIndex < 0 || arrangementQueuedIndex == index) return true;
    }

    const auto& transport = rack->getEngine().getTransport();
    const auto startPpq = transport.nextBoundary (transport.getPositionPpq() + 1.0e-4, perf::Quantize::bar);
    const auto token = queueSceneLaunch (items[(size_t) index].sceneId, perf::Quantize::bar);
    if (token == 0) return false;
    arrangementStopAtPpq = -1.0;
    chosenSection = -1;
    arrangementQueuedIndex = index;
    pendingArrangementLaunches[token] = { index, startPpq };
    return true;
}

bool InstrumentHostService::setTrackByHand (const std::string& trackId, bool byHand)
{
    auto& performance = const_cast<Performance&> (rack->getPerformance());
    for (auto& song : performance.setlist.items)
        for (auto& track : song.tracks)
        {
            if (track.trackId != trackId) continue;
            track.byHand = byHand;
            // Into the song as it plays: nothing is compiled again, and a note under way rings out.
            if (const auto* compiled = rack->getEngine().getSong())
                for (const auto& clip : performance.clips)
                    if (const auto at = clip.trackId == trackId ? compiled->indexOfClip (clip.clipId) : -1; at >= 0)
                        if (const auto& flag = compiled->clips[(size_t) at].role.byHand)
                            flag->store (byHand);
            return true;
        }
    return false;
}

InstrumentHostService::SongPlace InstrumentHostService::songPlace() const
{
    SongPlace out;
    const auto& performance = rack->getPerformance();
    const auto& items = playingArrangement().items;
    if (! arrangementPlaying || ! isPositiveAndBelow (arrangementCurrentIndex, items.size()))
        return out;

    const auto& transport = rack->getEngine().getTransport();
    const auto& section = items[(size_t) arrangementCurrentIndex];
    const auto length = section.bars * transport.barLengthPpq();
    const auto at = std::max (0.0, transport.getPositionPpq() - arrangementItemStartPpq);
    out.progress = length > 0.0 ? clampTo (0.0, 1.0, at / length) : 0.0;
    out.bar = clampTo (1, section.bars, 1 + (int) std::floor (at / transport.barLengthPpq()));

    if (! isPositiveAndBelow (performance.setlist.currentIndex, performance.setlist.items.size()))
        return out;
    const auto& tracks = performance.setlist.items[(size_t) performance.setlist.currentIndex].tracks;
    const auto lead = std::find_if (tracks.begin(), tracks.end(), [] (const auto& track) { return track.kind == "chords"; });
    if (lead == tracks.end()) return out;

    struct Chord { double ppq = 0.0; std::vector<int> notes; };
    const auto chordsOf = [&] (const std::string& sceneId, double& loop)
    {
        std::vector<Chord> chords;
        const auto* scene = performance.findScene (sceneId);
        if (scene == nullptr) return chords;
        for (const auto& clipId : scene->clipIds)
        {
            const auto* clip = performance.findClip (clipId);
            const auto* pattern = clip != nullptr && clip->trackId == lead->trackId ? performance.findPattern (clip->patternId) : nullptr;
            if (pattern == nullptr) continue;
            for (const auto& lane : pattern->lanes)
            {
                if (lane.type != perf::LaneType::chord) continue;
                loop = lane.lengthPpq();
                for (int i = 0; i < std::min ((int) lane.steps.size(), lane.stepCount); ++i)
                {
                    const auto& step = lane.steps[(size_t) i];
                    if (! step.active || step.tie) continue;
                    Chord chord { (double) i / std::max (1, lane.stepsPerBeat), step.chordNotes };
                    chord.notes.push_back (step.note);
                    chords.push_back (std::move (chord));
                }
                return chords;
            }
        }
        return chords;
    };

    double loop = 0.0;
    const auto chords = chordsOf (section.sceneId, loop);
    if (chords.empty() || loop <= 0.0) return out;
    const auto local = std::fmod (at + 1.0e-3, loop);
    size_t now = chords.size() - 1;      // before the first it is still the last: the block goes round
    for (size_t i = 0; i < chords.size() && chords[i].ppq <= local; ++i) now = i;
    out.chord = chords[now].notes;

    // The different one that follows: in this section, or the first of the section after it.
    const auto name = chordText (out.chord);
    for (size_t ahead = 1; ahead <= chords.size(); ++ahead)
    {
        const auto& next = chords[(now + ahead) % chords.size()];
        auto wait = next.ppq - local;
        if (wait <= 0.0) wait += loop;
        if (at + wait >= length - 1.0e-3) break;
        if (chordText (next.notes) != name) { out.nextChord = next.notes; return out; }
    }
    if (const auto after = sectionAfterThis(); isPositiveAndBelow (after, items.size()))
    {
        double unusedLoop = 0.0;
        if (const auto following = chordsOf (items[(size_t) after].sceneId, unusedLoop);
            ! following.empty() && chordText (following.front().notes) != name)
            out.nextChord = following.front().notes;
    }
    return out;
}

void InstrumentHostService::tellSongPlace()
{
    if (! options.emit || ! arrangementPlaying || arrangementCurrentIndex < 0) return;
    const auto place = songPlace();
    int bar = 0, beat = 0;
    double fraction = 0.0;
    shownPosition (bar, beat, fraction);
    // Once a beat, and when what it says changes. The rest of the state comes when it changes.
    const auto key = std::to_string (arrangementCurrentIndex) + ":" + std::to_string (sectionAfterThis()) + ":" + std::to_string (bar)
                   + ":" + std::to_string (beat) + ":" + chordText (place.chord) + ":" + chordText (place.nextChord);
    if (key == toldSongPlace) return;
    toldSongPlace = key;
    const auto notes = [] (const std::vector<int>& chord)
    {
        cv::Array out;
        for (const auto note : chord) out.push_back (cv::Value (note));
        return cv::Value (std::move (out));
    };
    options.emit ("instrumentHostSongPlace", cv::Value (cv::Object {
        { "bar", cv::Value (bar) }, { "beat", cv::Value (beat) }, { "sectionBar", cv::Value (place.bar) },
        { "progress", cv::Value (place.progress) }, { "chord", notes (place.chord) }, { "nextChord", notes (place.nextChord) } }));
}

void InstrumentHostService::tellPlayhead()
{
    if (! options.emit) return;
    const auto& engine = rack->getEngine();
    const auto& transport = engine.getTransport();
    const auto& performance = rack->getPerformance();

    cv::Array clips;
    std::vector<std::string> playing;
    if (transport.isPlaying())
        for (int i = 0; i < (int) performance.clips.size(); ++i)
        {
            const auto& clip = performance.clips[(size_t) i];
            if (! engine.isClipActive (i)) continue;
            const auto* pattern = performance.findPattern (clip.patternId);
            if (pattern == nullptr) continue;
            const auto length = pattern->lengthPpq();
            playing.push_back (clip.clipId);
            clips.push_back (cv::Value (cv::Object { { "clipId", cv::Value (clip.clipId) },
                { "beats", cv::Value ((double) engine.clipPhase (i) * length) }, { "length", cv::Value (length) } }));
        }

    const auto& items = playingArrangement().items;
    const bool inSong = transport.isPlaying() && arrangementPlaying && isPositiveAndBelow (arrangementCurrentIndex, items.size());
    const bool anything = transport.isPlaying();
    if (! anything && ! toldPlayhead) return;
    // Every third turn of the 30 Hz pump, and at once when a block starts or stops. The page draws
    // the movement in between from the tempo.
    if (anything && ++playheadTicks < 3 && playing == toldPlayingClips) return;
    playheadTicks = 0;
    toldPlayhead = anything;
    toldPlayingClips = std::move (playing);

    int bar = 0, beat = 0;
    double fraction = 0.0;
    shownPosition (bar, beat, fraction);
    cv::Object packet { { "bpm", cv::Value (transport.getTempo()) }, { "bar", cv::Value (bar) }, { "beat", cv::Value (beat) },
                        { "clips", cv::Value (std::move (clips)) } };
    if (inSong)
        packet.set ("section", cv::Value (cv::Object { { "index", cv::Value (arrangementCurrentIndex) },
            { "beats", cv::Value (std::max (0.0, transport.getPositionPpq() - arrangementItemStartPpq)) },
            { "length", cv::Value (items[(size_t) arrangementCurrentIndex].bars * transport.barLengthPpq()) } }));
    options.emit ("instrumentHostPlayhead", cv::Value (std::move (packet)));
}

void InstrumentHostService::tickArrangement()
{
    if (! arrangementPlaying)
        return;

    auto& transport = rack->getEngine().getTransport();
    // What another program's clock starts and stops waits here while that stands still.
    const bool follows = transport.isHostSyncEnabled() || transport.isExternalClockEnabled();
    if (! transport.isPlaying())
    {
        if (follows || transport.isPlayingOrPending()) return;
        stopArrangementPlayback (true);
        parkSong();
        emitState();
        return;
    }

    const auto position = transport.getPositionPpq();
    // That clock went back to before the section: its blocks began again there, and so does it.
    if (follows && arrangementQueuedIndex < 0 && arrangementCurrentIndex >= 0 && position < arrangementItemStartPpq - 1.0e-3)
    {
        arrangementItemStartPpq = std::floor (position / transport.barLengthPpq() + 1.0e-6) * transport.barLengthPpq();
        arrangementStopAtPpq = -1.0;
    }
    if (arrangementStopAtPpq >= 0.0)
    {
        if (position + 1.0e-6 >= arrangementStopAtPpq)
        {
            stopArrangementPlayback (true);
            // The song is over, and the clock with it.
            parkSong();
            emitScriptEvent ("arrangementStopped", cv::Value());
            emitState();
        }
        return;
    }

    if (arrangementQueuedIndex >= 0 || arrangementCurrentIndex < 0)
        return;

    const auto& arrangement = playingArrangement();
    if (! isPositiveAndBelow (arrangementCurrentIndex, arrangement.items.size()))
    {
        stopArrangementPlayback (true);
        emitState();
        return;
    }

    const auto& current = arrangement.items[(size_t) arrangementCurrentIndex];
    if(energySection!=current.itemId || !current.useEnergy)endSectionEnergy();
    if(current.useEnergy)
    {
        energySection=current.itemId;
        if (const auto* compiled = rack->getEngine().getSong())
            setSectionEnergy (*compiled, rack->getPerformance(), current, (position - arrangementItemStartPpq) / transport.barLengthPpq(),
                              [this] (const std::string& id) { return manualSectionEnergy.count (id) != 0; });
    }
    const auto endPpq = arrangementItemStartPpq
                        + (double) current.bars * transport.barLengthPpq();
    // At 300 BPM the 30 Hz controlling-thread pump advances about 0.17 PPQ per tick. Half a
    // quarter-note is therefore ample look-ahead without visibly shortening the current item.
    if (position + 0.5 < endPpq)
        return;

    const auto nextIndex = sectionAfterThis();
    chosenSection = -1;
    if (nextIndex < 0)
    {
        rack->getEngine().stopAllClips (perf::Quantize::bar);
        arrangementStopAtPpq = endPpq;
        return;
    }

    const auto& next = arrangement.items[(size_t) nextIndex];
    const auto token = queueSceneLaunch (next.sceneId, perf::Quantize::bar);
    if (token == 0)
    {
        stopArrangementPlayback (true);
        emitError ("The next arrangement scene is missing; playback stopped safely.");
        emitState();
        return;
    }

    arrangementQueuedIndex = nextIndex;
    pendingArrangementLaunches[token] = { nextIndex, endPpq };
}

bool InstrumentHostService::goToSetlistItem (int index)
{
    const auto refuse = [this] (std::string reason)
    {
        songToStart.clear();
        emitError ("Song switch cancelled. " + reason);
        return false;
    };
    const auto& currentSetlist = rack->getPerformance().setlist;
    if (! isPositiveAndBelow (index, currentSetlist.items.size()))
        return refuse ("That setlist item cannot be recalled; staying where we are.");

    const auto item = currentSetlist.items[(size_t) index];
    if (songToStart != item.itemId) songToStart.clear();
    const auto previous = currentSetlist.currentIndex;
    const bool resuming = pendingSetlistRecall.active && pendingSetlistRecall.itemId == item.itemId;
    const auto recallStartedMs = resuming ? pendingSetlistRecall.startedMs : cb::counterMs();
    pendingSetlistRecall = {};
    bool preloaded = false;

    if (! item.rackRecordId.empty())
    {
        ensureLibrary();
        const auto* record = library->find (item.rackRecordId);
        if (record == nullptr || record->type != "rack")
            return refuse ("The saved rack is missing.");

        Performance restored;
        if (! Performance::fromVar (fromJson (record->rackManifestJson), restored))
            return refuse ("The saved rack is unreadable.");
        restored.name = record->name;
        restored.rackRecordId = record->recordId;
        carryShow (rack->getPerformance(), restored);
        if (! item.sceneId.empty() && restored.findScene (item.sceneId) == nullptr)
            return refuse ("The selected scene is missing.");
        if (! item.pageId.empty() && restored.findPage (item.pageId) == nullptr)
            return refuse ("The selected control page is missing.");

        const auto instruments = std::count_if (restored.parts.begin(), restored.parts.end(),
            [] (const auto& part) { return ! part.hardware && ! part.pluginCeId.empty(); });
        if (instruments > entitlements().maxLoadedParts)
        {
            return refuse ("This rack exceeds the loaded instrument limit.");
        }

        // A rack capture supplies the song, while the Setlist itself is the show-level
        // document and survived the swap (carryShow).
        restored.setlist.currentIndex = index;

        auto warm = setlistPreloads.find (item.rackRecordId);
        if (warm != setlistPreloads.end() && warm->second.manifestJson != record->rackManifestJson)
        {
            setlistPreloads.erase (warm);
            warm = setlistPreloads.end();
        }
        preloaded = ! resuming && warm != setlistPreloads.end() && warm->second.total > 0
                 && warm->second.ready == warm->second.total;
        pendingSetlistRecall.active = true;
        pendingSetlistRecall.index = index;
        pendingSetlistRecall.itemId = item.itemId;
        pendingSetlistRecall.startedMs = recallStartedMs;
        pendingSetlistRecall.preparingRecord = item.rackRecordId;
        refreshSetlistPreloads();
        warm = setlistPreloads.find (item.rackRecordId);
        if (warm == setlistPreloads.end() || warm->second.failed)
        {
            const auto reason = warm == setlistPreloads.end() ? std::string ("Rack could not be prepared.") : warm->second.error;
            pendingSetlistRecall = {};
            setlistPreloads.erase (item.rackRecordId);
            return refuse (reason);
        }
        if (warm->second.ready != warm->second.total)
            return true;
        for (const auto& [id, prepared] : warm->second.processors)
        {
            if (auto* worker = dynamic_cast<PluginWorkerBoundary*> (prepared.processor.get());
                worker && ! worker->workerIsRunning())
            {
                pendingSetlistRecall = {};
                const auto name = prepared.processor->name();
                setlistPreloads.erase (warm);
                return refuse ("The prepared worker stopped: " + name);
            }
        }
        pendingSetlistRecall = {};
        finishSoundcheck();
        if (arrangementPlaying) stopArrangementPlayback (false);
        consumingSetlistPreloadRecordId = item.rackRecordId;
        const auto starts = songToStart;      // Play asked for this song, from here; another rack forgets that
        const auto startsAt = songCursor;
        applyOtherRack (std::move (restored));
        if (! starts.empty()) { songToStart = songCursorId = starts; songCursor = startsAt; }
        rackSettling = true;
        consumingSetlistPreloadRecordId.clear();
        setlistPreloads.erase (item.rackRecordId);

        if (item.tempo > 0.0)
        {
            rack->getEngine().getTransport().setTempo (item.tempo);
            const_cast<Performance&> (rack->getPerformance()).transport.tempo = item.tempo;
        }

        if (rackProcessorsReady())
        {
            // The rack is this song's by now, so the song stays current: only its scene did not
            // start, and that is said. (Going back to the old index would show the old song
            // over the new song's rack.)
            if (! item.sceneId.empty() && ! launchScene (item.sceneId))
                emitError ("The song is loaded, but its scene could not be started. Launch it again.");
            if (! item.pageId.empty())
            {
                currentSurfacePageId = item.pageId;
                requestedSurfacePageId = item.pageId;
            }
        }
        else
        {
            pendingSetlistRecall.active = true;
            pendingSetlistRecall.index = index;
            pendingSetlistRecall.itemId = item.itemId;
            pendingSetlistRecall.sceneId = item.sceneId;
            pendingSetlistRecall.pageId = item.pageId;
            pendingSetlistRecall.tempo = item.tempo;
            pendingSetlistRecall.startedMs = cb::counterMs();
            pendingSetlistRecall.loadStartedMs = recallStartedMs;
            pendingSetlistRecall.preloaded = preloaded;
        }
    }
    else
    {
        // Validate everything before touching tempo or position. A broken row is a no-op,
        // which is the only safe failure mode in the middle of a performance.
        if (! item.sceneId.empty() && rack->getPerformance().findScene (item.sceneId) == nullptr)
            return refuse ("The selected scene is missing.");
        // A page of another rack: the song plays without it, and has it again over that rack.
        const auto pageId = rack->getPerformance().findPage (item.pageId) != nullptr ? item.pageId : std::string();

        finishSoundcheck();
        if (arrangementPlaying) stopArrangementPlayback (false);
        auto& setlist = const_cast<Performance&> (rack->getPerformance()).setlist;
        setlist.currentIndex = index;
        if (item.tempo > 0.0)
        {
            rack->getEngine().getTransport().setTempo (item.tempo);
            const_cast<Performance&> (rack->getPerformance()).transport.tempo = item.tempo;
        }
        if (! item.sceneId.empty() && ! launchScene (item.sceneId))
        {
            setlist.currentIndex = previous;
            return refuse ("Its scene could not be started.");
        }
        if (! pageId.empty())
        {
            currentSurfacePageId = pageId;
            requestedSurfacePageId = pageId;
        }
    }

    rack->refreshShowTranspose();
    // Whatever page is now waiting for the surface, the song's own or its scene's, a song asked
    // for it: the CUE page stays up over that (surfacePageRequestIsForSong).
    requestedSurfacePageForSong = ! requestedSurfacePageId.empty();

    // The stage's timers: this song starts now, and so does the set when this is its first
    // song, either because nothing was on or because going to song 1 is starting the set
    // over (a soundcheck or a rehearsal run is not part of the show's time).
    const auto nowMs = cb::nowMs();
    setlistSongStartedAtMs = nowMs;
    if (previous < 0 || index == 0 || setlistStartedAtMs == 0)
        setlistStartedAtMs = nowMs;
    // Ready already (a scene, or a warm rig): that is its load time. Otherwise it is measured
    // when the recall completes (tickPendingSetlistRecall).
    if (! pendingSetlistRecall.active)
    {
        queueCommandSequence (item.commandSteps, item.itemId);
        sendShowMidiCues (item.midiCues);
        selectSongBacking (item.backing);
        sendShowOscCues (item.oscCues);
        noteSongLoaded (item.itemId, (cb::counterMs() - recallStartedMs) / 1000.0,
                        preloaded, false);
    }

    // A song with sections plays them from the top while the transport runs; stopped, it
    // waits on its first section's scene until Play.
    if (! item.sections.items.empty())
    {
        if (songToStart == item.itemId)
        {
            songToStart.clear();
            startSong (songBars(), false);
        }
        else if (rack->getEngine().getTransport().isPlaying())
            startArrangementPlayback (0);
        else if (item.sceneId.empty())
            launchScene (item.sections.items.front().sceneId);
    }

    cv::Object payload;
    payload.set ("index", index);
    payload.set ("name", item.name);
    payload.set ("notes", item.notes);
    payload.set ("loading", pendingSetlistRecall.active);
    emitScriptEvent ("setlistChanged", cv::Value (std::move (payload)));

    savePerformance();
    refreshSetlistPreloads();
    return true;
}

bool InstrumentHostService::setClipFillState (const std::string& clipId, bool active,
                                              bool reportError)
{
    const auto& performance = rack->getPerformance();
    const auto clipIndex = performance.indexOfClip (clipId);
    const auto* clip = performance.findClip (clipId);
    const auto fail = [this, reportError] (const std::string& message)
    {
        if (reportError)
            emitError (message);
        return false;
    };

    if (clipIndex < 0 || clip == nullptr)
        return fail ("Unknown clip.");
    if (active && ! rack->getEngine().isClipActive (clipIndex))
        return fail ("Launch the clip before holding its fill.");
    if (active && clip->fillPatternId.empty())
        return fail ("Choose a fill pattern for this clip first.");

    int patternIndex = -1;
    if (active)
    {
        const auto* song = rack->getEngine().getSong();
        patternIndex = song != nullptr ? song->indexOfPattern (clip->fillPatternId) : -1;
        if (patternIndex < 0)
            return fail ("The selected fill pattern is no longer available.");
    }

    rack->getEngine().setClipFill (clipIndex, patternIndex, clip->fillQuantize);
    fillPedalStates[clipId] = active;
    return true;
}

void InstrumentHostService::releaseStepFx(int clip)
{
    for(auto it=stepFxBases.begin();it!=stepFxBases.end();)
    {
        auto& base=it->second;
        if(clip>=0){base.clips.erase(clip);if(!base.clips.empty()){++it;continue;}}
        if(base.restore && targetClassCeId(it->first.first)==base.ceId)
            applyAutomationValue(it->first.first,it->first.second,base.value);
        if(const auto* song=rack->getEngine().getSong())
            for(const auto& target:song->parameterTargets)
                if(target.playBase && target.targetId==it->first.first && target.parameterId==it->first.second)target.playBase->store(-1.f);
        it=stepFxBases.erase(it);
    }
}

void InstrumentHostService::drainEngineEvents()
{
    auto& engine = rack->getEngine();
    const auto* song = engine.getSong();
    const auto generation = engine.getGeneration();

    if(!engine.getTransport().isPlaying())releaseStepFx(-1);
    bool stateChanged = false;
    bool modulationChanged = false;
    perf::PerformanceEngine::OutEvent event;

    while (engine.popEvent (event))
    {
        // Anything queued before the current song was published addresses indices that no
        // longer mean what they meant; dropping it is safer than guessing.
        const bool sceneToken = event.type == perf::PerformanceEngine::OutEvent::Type::sceneApplied
                             || event.type == perf::PerformanceEngine::OutEvent::Type::sceneCancelled;
        if (event.generation != generation && !sceneToken) continue;

        switch (event.type)
        {
            case perf::PerformanceEngine::OutEvent::Type::parameterValue:
                if (song != nullptr
                    && isPositiveAndBelow (event.index, (int) song->parameterTargets.size()))
                {
                    const auto& target = song->parameterTargets[(size_t) event.index];
                    float value=event.value;
                    if(target.relative || target.restore)
                    {
                        const auto key=std::make_pair(target.targetId,target.parameterId);
                        auto it=stepFxBases.find(key);
                        if(it==stepFxBases.end())
                        {
                            float base;
                            if(target.timed)base=target.playBase && target.playBase->load()>=0?target.playBase->load():target.base;
                            else if(isVirtualParameterId(target.parameterId))base=virtualParameterValue(target.targetId,target.parameterId);
                            else if(auto* p=resolveParameter(target.targetId,target.parameterId))base=p->getValue();
                            else break;
                            it=stepFxBases.emplace(key,StepFxBase{base,target.restore,{},targetClassCeId(target.targetId)}).first;
                        }
                        it->second.clips.insert(event.data1);
                        if(target.relative)value=clampTo(0.f,1.f,it->second.value+(2*value-1)*target.range);
                    }
                    if(!target.timed)applyAutomationValue (target.targetId, target.parameterId, value);
                }
                break;

            case perf::PerformanceEngine::OutEvent::Type::sceneCancelled:
                pendingScenes.erase (event.index);
                sceneSequencePaths.erase (event.index);
                if (pendingArrangementLaunches.erase (event.index) && pendingArrangementLaunches.empty())
                    stopArrangementPlayback (false);
                stateChanged = true;
                break;

            case perf::PerformanceEngine::OutEvent::Type::sceneApplied:
            {
                const auto it = pendingScenes.find (event.index);
                if (it == pendingScenes.end())
                    break;
                const ScopedValueSetter<std::vector<std::string>> pathScope (sequencePath, sceneSequencePaths[event.index]);
                sceneSequencePaths.erase (event.index);
                const auto arranged = pendingArrangementLaunches.find (event.index);
                if (const auto* scene = rack->getPerformance().findScene (it->second))
                {
                    applySceneState (*scene);
                    cv::Object payload;
                    payload.set ("sceneId", scene->sceneId);
                    payload.set ("name", scene->name);
                    emitScriptEvent ("sceneApplied", cv::Value (std::move (payload)));
                }
                if (arranged != pendingArrangementLaunches.end())
                {
                    arrangementCurrentIndex = arranged->second.index;
                    if (pendingArrangementLaunches.size() == 1)   // no other on its way
                        arrangementQueuedIndex = -1;
                    arrangementItemStartPpq = arranged->second.startPpq;
                    const auto& items = playingArrangement().items;
                    if (isPositiveAndBelow (arrangementCurrentIndex, items.size()))
                    {
                        const auto& section = items[(size_t) arrangementCurrentIndex];
                        queueCommandSequence (section.commandSteps, section.itemId);
                    }
                    pendingArrangementLaunches.erase (arranged);
                }
                pendingScenes.erase (it);
                stateChanged = true;
                break;
            }

            case perf::PerformanceEngine::OutEvent::Type::clipStarted:
            case perf::PerformanceEngine::OutEvent::Type::clipStopped:
            {
                if(event.type==perf::PerformanceEngine::OutEvent::Type::clipStopped)releaseStepFx(event.index);
                // Approved script events, on the controlling thread, from what the engine
                // reported — never from inside the scheduler (§18.8.11).
                const auto& clips = rack->getPerformance().clips;
                if (isPositiveAndBelow (event.index, clips.size()))
                {
                    cv::Object payload;
                    payload.set ("clipId", clips[(size_t) event.index].clipId);
                    payload.set ("name", clips[(size_t) event.index].name);
                    emitScriptEvent (event.type == perf::PerformanceEngine::OutEvent::Type::clipStarted
                                       ? "clipStarted" : "clipStopped",
                                     cv::Value (std::move (payload)));
                }
                stateChanged = true;
                break;
            }

            case perf::PerformanceEngine::OutEvent::Type::fillChanged:
                stateChanged = true;
                break;

            case perf::PerformanceEngine::OutEvent::Type::capturedNote:
            {
                // Played material becomes a step, on this thread, in the document — the audio
                // thread only ever said what it heard and where it fell (§18.8.2).
                auto& performance = const_cast<Performance&> (rack->getPerformance());
                auto* clip = performance.findClip (captureClipId);
                auto* pattern = clip != nullptr ? performance.findPattern (clip->patternId) : nullptr;
                auto* lane = pattern != nullptr ? pattern->findLane (captureLaneId) : nullptr;
                auto* step = lane != nullptr ? lane->findStep (event.index) : nullptr;
                if (step == nullptr)
                    break;

                step->active = true;
                step->note = clampTo (0, 127, event.data1);
                step->velocity = clampTo (1, 127, event.data2);
                stateChanged = true;
                break;
            }

            case perf::PerformanceEngine::OutEvent::Type::modulationSource:
            {
                const auto channel = clampTo (1, 16, event.data1);
                switch (event.index)
                {
                    case perf::PerformanceEngine::velocitySource:
                        setModulationSourceValue ("velocity", {}, channel, 0, event.value);
                        break;
                    case perf::PerformanceEngine::midiCcSource:
                        setModulationSourceValue ("midiCc", {}, channel, event.data2, event.value);
                        if (event.data2 == 1)
                            setModulationSourceValue ("modWheel", {}, channel, 0, event.value);
                        else if (event.data2 == 11)
                            setModulationSourceValue ("expression", {}, channel, 0, event.value);
                        break;
                    case perf::PerformanceEngine::channelPressureSource:
                        setModulationSourceValue ("channelPressure", {}, channel, 0, event.value);
                        break;
                    case perf::PerformanceEngine::polyAftertouchSource:
                        setModulationSourceValue ("polyAftertouch", {}, channel, 0, event.value);
                        break;
                    case perf::PerformanceEngine::pitchBendSource:
                        setModulationSourceValue ("pitchBend", {}, channel, 0, event.value);
                        break;
                    default:
                        break;
                }
                modulationChanged = ! rack->getPerformance().modulationRoutes.empty();
                break;
            }

            case perf::PerformanceEngine::OutEvent::Type::envelopeGate:
                noteEnvelopeGate (clampTo (1, 16, event.data1),
                                  clampTo (0, 127, event.data2), event.index != 0,
                                  clampTo (0.0f, 1.0f, event.value));
                break;
        }
    }

    if (stateChanged)
    {
        // A captured note changed what would play, so the compiled song has to follow.
        recompilePerformance();
        savePerformance();
        emitState();
    }
    else if (modulationChanged)
    {
        // Source meters and effective values are live state, never a reason to rewrite the
        // session or recompile the sequencer.
        emitState();
    }
}

void InstrumentHostService::noteMidiActivity (const std::string& deviceName,
                                              const cm::MidiMessage& message)
{
    noteMidiActivity (deviceName, message, cb::counterMs());
}

void InstrumentHostService::noteMidiActivity (const std::string& deviceName,
                                              const cm::MidiMessage& message, double nowMs,
                                              const std::string& endpointId)
{
    // System-exclusive is the one non-voice message that means something here: while a patch
    // capture is armed it IS the payload. Taken before the indicator filter below, because it
    // is not activity to display — it is the thing being collected.
    // A send waiting on the synth's answer: the answer is system-exclusive, and it comes on
    // whichever input the synth is on, which nothing here maps to the output. The patterns
    // decide what is an answer; this only keeps the queue.
    if (message.isSysEx() && patchSendAwaitingReply.load())
    {
        const std::scoped_lock lock (midiActivityLock);
        if ((int) pendingHandshakeReplies.size() < maxPendingHandshakeReplies)
            pendingHandshakeReplies.push_back (message);
    }

    if (message.isSysEx() && patchCaptureListening.load())
    {
        const std::scoped_lock lock (midiActivityLock);
        if ((int) pendingPatchSysex.size() < maxCapturedPatchMessages)
            pendingPatchSysex.push_back (message);
        return;
    }

    // A Mackie section read as controls: its faders are pitch bend and its buttons are notes,
    // and none of it is playing. Decoded and queued for the controlling thread, and nothing
    // else — not the recent-play ring, not MIDI learn, not the activity readout's notes.
    if (mackieSection.load() && mackie::isMackiePort (deviceName))
    {
        const auto& sourceId = ! endpointId.empty() ? endpointId : deviceName;
        auto event = mackie::decode (message);
        event.fromCtrl49 = txt::containsIgnoreCase (deviceName, "CTRL49");
        event.ctrl49Blue = event.kind == mackie::Event::Kind::button && message.getChannel() == 1
                         && isPositiveAndBelow (message.getNoteNumber() - 16, 8)
                         && txt::containsIgnoreCase (deviceName, "CTRL49");
        event.ctrl49Red = event.fromCtrl49 && event.kind == mackie::Event::Kind::button && message.getChannel() == 1
                         && isPositiveAndBelow(message.getNoteNumber(),8);
        event.ctrl49Green = event.fromCtrl49 && event.kind == mackie::Event::Kind::button && message.getChannel() == 1
                         && isPositiveAndBelow(message.getNoteNumber()-24,8);
        event.ctrl49Yellow = event.fromCtrl49 && event.kind == mackie::Event::Kind::button && message.getChannel() == 1
                         && isPositiveAndBelow (message.getNoteNumber() - 8, 8);
        if (event.kind == mackie::Event::Kind::none)
            return;
        const std::scoped_lock lock (midiActivityLock);
        if (event.kind == mackie::Event::Kind::fader && ! pendingMackie.empty())
        {
            auto& last = pendingMackie.back();
            if (last.event.kind == event.kind && last.event.index == event.index && last.sourceId == sourceId)
            {
                last.event.value = event.value;
                last.minimum = std::min (last.minimum, event.value);
                last.maximum = std::max (last.maximum, event.value);
                return;
            }
        }
        if (pendingMackie.size() < 64)
            pendingMackie.push_back ({ event, sourceId, event.value, event.value });
        return;
    }

    // Everything you play goes into the ring, so a preset can be auditioned with your own line
    // rather than a middle C. Notes only, and RecentPlay drops the rest itself.
    if (message.isNoteOnOrOff())
        recentPlay.add (nowBeats(), message);

    // Clock, active sensing and sysex housekeeping would light the indicator continuously and
    // prove nothing about the keys. Channel voice messages are what a person is testing.
    if (! (message.isNoteOnOrOff() || message.isController() || message.isPitchWheel()
           || message.isAftertouch() || message.isChannelPressure() || message.isProgramChange()))
        return;

    // Ported: the note names are ours (C4 is middle C, as before); anything else is described
    // by cm::MidiMessage::getDescription, whose words are not the old framework's.
    const auto text = message.isNoteOn()
        ? cm::MidiMessage::getMidiNoteName (message.getNoteNumber(), true, true, 4)
            + " on, velocity " + std::to_string (message.getVelocity())
        : message.isNoteOff()
            ? cm::MidiMessage::getMidiNoteName (message.getNoteNumber(), true, true, 4) + " off"
            : message.getDescription();

    const std::scoped_lock lock (midiActivityLock);
    midiActivityDevice = deviceName;
    midiActivityText = text;
    midiActivityCc = message.isController() ? message.getControllerNumber() : -1;
    midiActivityNote = message.isNoteOnOrOff() ? message.getNoteNumber() : -1;
    midiActivityChannel = message.getChannel();
    midiActivityValue = message.isController() ? message.getControllerValue()
                      : message.isNoteOn()     ? message.getVelocity() : 0;
    ++midiActivitySeq;
    if (message.isNoteOn())
    {
        if (practiceListening.load() && practiceAttackCount < practiceAttacks.size())
            practiceAttacks[practiceAttackCount++] = {message.getNoteNumber(), nowMs};
        lastNoteDevice = deviceName;
        lastNoteKey = message.getNoteNumber();
        lastNoteVelocity = message.getVelocity();
        lastNoteChannel = message.getChannel();
        noteAttackPending = true;
    }
    if (recentTouchCount < (int) recentTouch.size())
    {
        if (message.isNoteOn())
            recentTouch[(size_t) recentTouchCount++] = { 0, message.getNoteNumber(), message.getVelocity() };
        else if (message.isController())
            recentTouch[(size_t) recentTouchCount++] = { 1, message.getControllerNumber(), message.getControllerValue() };
        else if (message.isChannelPressure())
            recentTouch[(size_t) recentTouchCount++] = { 2, 0, message.getChannelPressureValue() };
        else if (message.isAftertouch())
            recentTouch[(size_t) recentTouchCount++] = { 3, message.getNoteNumber(), message.getAfterTouchValue() };
    }

    // Health bookkeeping, still under the lock: the judging is the controlling thread's.
    {
        auto& health = midiInputHealth[deviceName];
        if (health.messages == 0)
            health.firstMs = nowMs;
        health.lastMs = nowMs;
        ++health.messages;
        const auto channel = message.getChannel();

        if (message.isNoteOn())
        {
            keyboardAttacksSinceDrain.set (static_cast<size_t> (message.getNoteNumber()));
            health.heldNotes[(channel << 8) | message.getNoteNumber()] = nowMs;
            health.heldVelocities[(channel << 8) | message.getNoteNumber()] = message.getVelocity();
        }
        else if (message.isNoteOff())
            health.heldNotes.erase ((channel << 8) | message.getNoteNumber());
        else if (message.isAllNotesOff() || message.isAllSoundOff())
        {
            for (auto it = health.heldNotes.begin(); it != health.heldNotes.end();)
                it = (it->first >> 8) == channel ? health.heldNotes.erase (it) : std::next (it);
        }
        else if (message.isController())
        {
            auto& c = health.controllers[(channel << 8) | message.getControllerNumber()];
            const auto value = message.getControllerValue();
            if (nowMs - c.windowStartMs > jitterWindowMs)
            {
                c.windowStartMs = nowMs;
                c.changes = 0;
                c.low = c.high = value;
            }
            if (value != c.lastValue)
            {
                ++c.changes;
                c.low = std::min (c.low, value);
                c.high = std::max (c.high, value);
            }
            c.lastValue = value;
            c.lastMs = nowMs;
        }
        else if (message.isProgramChange())
        {
            auto& pc = health.programChanges[(channel << 8) | message.getProgramChangeNumber()];
            pc.channel = channel;
            pc.program = message.getProgramChangeNumber();
            pc.lastMs = nowMs;
            ++pc.count;
        }
    }

    // Notes for the slots — a pad, or a key standing in for one — only while something is
    // listening for them; the rest of the time playing the keyboard costs this nothing.
    if (slotNotesWanted.load() && message.isNoteOnOrOff())
    {
        if (pendingCcs.size() < maxPendingControls)
            pendingCcs.push_back ({ message.getChannel(), -1,
                                    message.isNoteOn() ? (int) message.getVelocity() : 0,
                                    message.getNoteNumber(), message.isNoteOn() });
    }

    // While a chord capture is armed, raw note on/offs feed it — the drain groups them
    // into "everything pressed until everything released", which is what a played chord is.
    if (chordLearnListening.load() && (message.isNoteOnOrOff()))
    {
        if (pendingChordNotes.size() < 64)
            pendingChordNotes.push_back ({ message.getNoteNumber(), message.isNoteOn() });
    }

    // Preserve control order and threshold crossings while combining runs of detents.
    if (message.isController())
    {
        PendingCc event { message.getChannel(), message.getControllerNumber(), message.getControllerValue() };
        event.source = endpointId.empty() ? deviceName : endpointId;
        event.minimum = event.maximum = event.value;
        for (size_t f = 0; f < event.delta.size(); ++f)
            event.delta[f] = MidiPickup::relativeStep (event.value, static_cast<MidiPickup::RelativeFormat> (f));
        auto& switches = controllerSwitches[event.source];
        const auto key = (size_t) ((event.channel - 1) * 128 + event.cc);
        event.rising = event.value >= 64 && !switches[key];
        switches.set (key, event.value >= 64);
        if (!pendingCcs.empty())
        {
            auto& last = pendingCcs.back();
            if (last.cc == event.cc && last.channel == event.channel && last.region() == event.region() && last.source == event.source)
            {
                last.countsForLearn = true;
                last.value = event.value;
                last.minimum = std::min (last.minimum, event.value);
                last.maximum = std::max (last.maximum, event.value);
                for (size_t f = 0; f < event.delta.size(); ++f)
                    last.delta[f] = clampTo (-65536, 65536, last.delta[f] + event.delta[f]);
                return;
            }
        }
        if (pendingCcs.size() < maxPendingControls) pendingCcs.push_back (std::move (event));
    }
}

const std::vector<cv::Value>& InstrumentHostService::loadModulePresets() const
{
    if (! modulePresetsLoaded)
    {
        modulePresetsLoaded = true;
        modulePresetsCache.clear();
        if (options.dataDirectory != fs::path() && fileExists (modulePresetsFile()))
        {
            const auto stored = fromJson (loadFileAsString (modulePresetsFile()));
            if (const auto* presets = arrayOf (prop (stored, "presets")))
                modulePresetsCache = *presets;
        }
    }
    return modulePresetsCache;
}

const std::vector<cv::Value>& InstrumentHostService::loadResponseProfiles() const
{
    if (! responseProfilesLoaded)
    {
        responseProfilesLoaded = true;
        responseProfilesCache.clear();
        if (options.dataDirectory != fs::path() && fileExists (responseProfilesFile()))
        {
            // Held in a named var: a pointer into a temporary's array would dangle.
            const auto stored = fromJson (loadFileAsString (responseProfilesFile()));
            if (const auto* profiles = arrayOf (prop (stored, "profiles")))
                responseProfilesCache = *profiles;
        }
    }
    return responseProfilesCache;
}

cv::Value InstrumentHostService::responseProfileForPorts() const
{
    if (loadResponseProfiles().empty())
        return {};
    const auto now = cb::counterMs32();
    if (responseProfilePortsAt == 0 || now - responseProfilePortsAt > 2000)
    {
        responseProfilePorts = midiPortNamesForProfiles != nullptr ? midiPortNamesForProfiles()
                                                                   : currentMidiPortNames();
        responseProfilePortsAt = std::max ((std::uint32_t) 1, now);
    }
    for (const auto& profile : loadResponseProfiles())
    {
        const auto hint = textOf (prop (profile, "portHint"));
        if (! hint.empty())
            for (const auto& port : responseProfilePorts)
                if (txt::containsIgnoreCase (port, hint))
                    return profile;
    }
    return {};
}

// Ported: the old framework listed the system's MIDI devices from a static call; here a MIDI
// system is opened once, on first ask, and kept for the listing (the shown names).
std::vector<std::string> InstrumentHostService::currentMidiPortNames()
{
    static std::unique_ptr<cm::MidiSystem> system;
    static bool tried = false;
    // A MIDI system that cannot be made, or cannot list its ports just now, is no ports: this is
    // called while the state is built, and an exception from here would take the whole state with it.
    if (! tried)
    {
        tried = true;
        try
        {
            std::string problem;
            system = cm::MidiSystem::native() (cm::MidiSystem::defaultApi(), "HoSTage ports", {}, problem);
        }
        catch (...) { system.reset(); }
    }
    std::vector<std::string> names;
    if (system == nullptr)
        return names;
    try
    {
        for (const auto& input : system->inputs())
            txt::addIfNotAlreadyThere (names, input.name.displayName);
        for (const auto& output : system->outputs())
            txt::addIfNotAlreadyThere (names, output.name.displayName);
    }
    catch (...) {}
    return names;
}

void InstrumentHostService::emitSurfaceLayout (const std::string& requestedProfileId)
{
    // The layout is static per profile, so it is asked for rather than pushed: sixty-odd
    // controls have no business riding along on every status change.
    const auto& registry = ctrl49::SurfaceProfileRegistry::instance();
    const ctrl49::SurfaceProfile* profile = ! requestedProfileId.empty()
                                              ? registry.find (requestedProfileId) : nullptr;

    // Unasked, the drawing is of what is plugged in: a profile whose port hints match a
    // connected MIDI port. Before, it was simply the first profile registered, whatever the
    // desk held.
    const auto connectedPorts = midiPortNamesForProfiles != nullptr ? midiPortNamesForProfiles()
                                                                    : currentMidiPortNames();
    const ctrl49::SurfaceProfile* connected = registry.findForPorts (connectedPorts);
    if (profile == nullptr && requestedProfileId.empty())
        profile = connected;

    if (profile == nullptr && requestedProfileId.empty())
        for (const auto& id : registry.profileIds())
            if (const auto* candidate = registry.find (id);
                candidate != nullptr && ! candidate->layout.isEmpty())
            {
                profile = candidate;
                break;
            }

    // The owner's own controller wins over an authored profile, and that is deliberate:
    // describing one is something you only do when the authored profile is not your device.
    // Clearing it hands the drawing straight back.
    loadUserSurface();
    const auto useOwn = ! userSurfaceName.empty() && requestedProfileId.empty();

    const auto layout = useOwn ? ctrl49::buildGenericLayout (userSurfaceCapabilities)
                               : (profile != nullptr ? profile->layout : ctrl49::SurfaceLayout());

    cv::Object root;
    if (useOwn || profile != nullptr)
    {
        root.set ("profileId",   useOwn ? std::string ("user") : profile->profileId);
        root.set ("displayName", useOwn ? userSurfaceName : profile->displayName);
        root.set ("vendor",      useOwn ? std::string ("Described by you")
                                        : profile->vendor);
        root.set ("aspect",      (double) layout.aspect);
        // Whether this drawing is of a controller that is plugged in right now.
        root.set ("connected",   ! useOwn && profile != nullptr && profile == connected);
        cv::Array controls;
        for (const auto& control : layout.controls)
        {
            cv::Object obj;
            obj.set ("controlId", control.controlId);
            obj.set ("kind",      control.kind);
            obj.set ("label",     control.label);
            obj.set ("x",         (double) control.x);
            obj.set ("y",         (double) control.y);
            obj.set ("w",         (double) control.w);
            obj.set ("h",         (double) control.h);
            obj.set ("index",     control.index);
            controls.push_back (cv::Value (std::move (obj)));
        }
        root.set ("controls", std::move (controls));
    }

    // Every authored drawing there is, so the panel can offer them beside the described one.
    // A described controller wins by default, but "I described one and now the CTRL49
    // picture is gone" is a support call — the choice has to be on screen, not in a form.
    cv::Array profiles;
    for (const auto& id : registry.profileIds())
        if (const auto* candidate = registry.find (id); candidate != nullptr && ! candidate->layout.isEmpty())
        {
            cv::Object obj;
            obj.set ("profileId",   candidate->profileId);
            obj.set ("displayName", candidate->displayName);
            obj.set ("vendor",      candidate->vendor);
            profiles.push_back (cv::Value (std::move (obj)));
        }
    root.set ("profiles", std::move (profiles));
    root.set ("own", useOwn);

    // What the panel needs to offer "describe your controller" without a second round trip:
    // whether one is described, and whether a count is running.
    root.set ("userSurface",  userSurfaceName);
    root.set ("userEncoders", userSurfaceCapabilities.encoders);
    root.set ("userFaders",   userSurfaceCapabilities.faders);
    root.set ("userPads",     userSurfaceCapabilities.pads);
    root.set ("learning",     userSurfaceLearning);
    root.set ("heard",        (int) userSurfaceHeard.size());

    if (options.emit != nullptr)
        options.emit ("instrumentHostSurfaceLayout", cv::Value (std::move (root)));
}

void InstrumentHostService::loadUserSurface()
{
    if (userSurfaceLoaded)
        return;

    userSurfaceLoaded = true;
    if (options.dataDirectory == fs::path())
        return;

    const auto stored = fromJson (loadFileAsString (userSurfaceFile()));
    if (! stored.isObject())
        return;

    userSurfaceName = textOf (prop (stored, "name"));
    // Clamped rather than trusted: these numbers come from a text field, and a layout is built
    // from them. Sixty-four of anything is already past any controller ever made.
    userSurfaceCapabilities.encoders = clampTo (0, 64, intOf (propOr (stored, "encoders", 0)));
    userSurfaceCapabilities.faders   = clampTo (0, 64, intOf (propOr (stored, "faders", 0)));
    userSurfaceCapabilities.pads     = clampTo (0, 64, intOf (propOr (stored, "pads", 0)));
}

bool InstrumentHostService::saveUserSurface() const
{
    if (options.dataDirectory == fs::path())
        return false;

    if (userSurfaceName.empty())
    {
        std::error_code error;
        return ! fileExists (userSurfaceFile()) || fs::remove (userSurfaceFile(), error);
    }

    cv::Object root;
    root.set ("name",     userSurfaceName);
    root.set ("encoders", userSurfaceCapabilities.encoders);
    root.set ("faders",   userSurfaceCapabilities.faders);
    root.set ("pads",     userSurfaceCapabilities.pads);

    return writeTextAtomically (userSurfaceFile(), toJson (cv::Value (std::move (root))));
}

void InstrumentHostService::loadParameterFavourites()
{
    if (parameterFavouritesLoaded)
        return;

    parameterFavouritesLoaded = true;
    if (options.dataDirectory == fs::path())
        return;

    const auto stored = fromJson (loadFileAsString (parameterFavouritesFile()));
    if (auto* object = objectOf (stored))
        for (const auto& property : *object)
        {
            std::vector<std::string> ids;
            if (const auto* array = arrayOf (property.second))
                for (const auto& id : *array)
                    txt::addIfNotAlreadyThere (ids, textOf (id));

            if (! ids.empty())
                parameterFavourites[property.first] = ids;
        }
}

bool InstrumentHostService::saveParameterFavouriteClass (const std::string& ceId)
{
    if (options.dataDirectory == fs::path())
        return false;

    const auto ids = parameterFavourites[ceId];
    return range7::updateSharedJsonObject (parameterFavouritesFile(), [&] (cv::Object& root)
    {
        if (ids.empty())
        {
            root.remove (ceId);
            return;
        }

        cv::Array values;
        for (const auto& id : ids)
            values.push_back (id);
        root.set (ceId, std::move (values));
    });
}

void InstrumentHostService::emitParameterLearn (bool armed, const std::string& pageId,
                                                const std::string& slotId,
                                                const std::string& parameterId)
{
    if (options.emit == nullptr)
        return;

    cv::Object obj;
    obj.set ("armed",       armed);
    obj.set ("pageId",      pageId);
    obj.set ("slotId",      slotId);
    obj.set ("parameterId", parameterId);
    options.emit ("instrumentHostParamLearn", cv::Value (std::move (obj)));
}

void InstrumentHostService::emitMidiLearn (bool armed, const std::string& pageId,
                                           const std::string& slotId, int cc, int channel,
                                           int note)
{
    if (options.emit == nullptr)
        return;

    cv::Object obj;
    obj.set ("armed",   armed);
    obj.set ("pageId",  pageId);
    obj.set ("slotId",  slotId);
    obj.set ("cc",      cc);
    obj.set ("note",    note);   // -1 unless a pad's note was what bound
    obj.set ("channel", channel);
    options.emit ("instrumentHostMidiLearn", cv::Value (std::move (obj)));
}

void InstrumentHostService::refreshSlotNoteListening()
{
    bool wanted = ! midiLearnPageId.empty();
    if (! wanted)
        for (const auto& page : rack->getPerformance().pages)
            for (const auto& slot : page.slots)
                if (slot.midiNote >= 0)
                {
                    wanted = true;
                    break;
                }
    slotNotesWanted.store (wanted);
}

float InstrumentHostService::controlBindingPosition (const ControlBinding& binding)
{
    // writeMappedBinding changes the base of a modulated parameter. Pickup must follow
    // that same base, rather than continually chasing the LFO's current contribution.
    for (const auto& route : rack->getPerformance().modulationRoutes)
        if (route.targetId == binding.partId && route.parameterId == binding.parameterId
            && (isVirtualParameterId (binding.parameterId) || route.targetCeId == binding.pluginCeId))
            return slotPositionFor (binding, route.baseValue);
    if (isVirtualParameterId (binding.parameterId))
        return slotPositionFor (binding, virtualParameterValue (binding.partId, binding.parameterId));
    if (auto* parameter = resolveParameter (binding.partId, binding.parameterId))
        return slotPositionFor (binding, parameter->getValue());
    return 0.0f;
}

// Ported: the old header's inline body (PORTING.md, "Inline bodies moved out of the header").
bool InstrumentHostService::PickupRuntime::matches (const ControlSlot& slot) const
{
    const auto& b = slot.binding;
    return slot.midiPickup && ! slot.midiRelative && ! b.toggle && slot.midiNote < 0
        && slot.midiCc >= 0 && b.rangeMin != b.rangeMax
        && cc == slot.midiCc && channel == slot.midiChannel
        && binding->sameFaderMapping (b);
}

void InstrumentHostService::refreshMidiPickups()
{
    bool changed = false;
    for (auto it = midiPickups.begin(); it != midiPickups.end();)
    {
        const auto* page = rack->getPerformance().findPage (it->first.first);
        const auto* slot = page != nullptr ? page->findSlot (it->first.second) : nullptr;
        auto& runtime = it->second;
        if (slot == nullptr || ! runtime.matches (*slot) || ! bindingResolves (slot->binding))
        {
            changed = changed || runtime.reportedDirection != 0;
            it = midiPickups.erase (it);
            continue;
        }
        const int direction = runtime.pickup.direction (controlBindingPosition (slot->binding));
        changed = changed || direction != runtime.reportedDirection;
        runtime.reportedDirection = direction;
        ++it;
    }
    if (changed) emitState();
}

void InstrumentHostService::drainControllerEvents()
{
    drainMackieEvents();
    refreshMidiPickups();
    // Recomputed here, at the rate everything else is drained, so every path that binds or
    // unbinds a note — learn, clear, a page removed, a session restored — is covered by one
    // line rather than remembered at each of them.
    refreshSlotNoteListening();

    std::vector<PendingCc> events;
    {
        const std::scoped_lock lock (midiActivityLock);
        events.swap (pendingCcs);
    }
    if (events.empty())
        return;

    // Counting the owner's controls, when they are sweeping them. Distinct (channel, cc) pairs
    // only: one knob swept through its range is one control, not a hundred.
    if (userSurfaceLearning)
    {
        const auto before = userSurfaceHeard.size();
        for (const auto& event : events)
            if (event.note < 0 && event.countsForLearn) userSurfaceHeard.insert (event.channel * 128 + event.cc);

        if (userSurfaceHeard.size() != before)
            emitSurfaceLayout();     // the running count, so the sweep can be watched
    }

    // Learn first: the armed slot takes the first controller heard since arming — or the
    // first note, which is what a pad sends. A note-off is not a press and cannot arm.
    if (! midiLearnPageId.empty())
    {
        const auto* firstPress = [&events]() -> const PendingCc*
        {
            for (const auto& event : events)
                if (event.note < 0 || event.on)
                    return &event;
            return nullptr;
        }();

        if (firstPress != nullptr)
        {
            const auto pageId = std::exchange (midiLearnPageId, {});
            const auto slotId = std::exchange (midiLearnSlotId, {});
            const auto first = *firstPress;
            const auto isNote = first.note >= 0;

            // One controller drives one slot PER PAGE: learning a controller already bound on
            // this page moves it, because two slots silently riding one knob is a support call.
            // On other pages it stays: the same knob meaning different things on different pages
            // is what pages are for, and only the shown page answers it (the drain below).
            // The one exception on this page is the other layers of the same pad: they are the
            // same pad, only one answers at a time, and sharing its note is the point of them.
            const auto* learningPage = rack->getPerformance().findPage (pageId);
            const auto* learning = learningPage != nullptr ? learningPage->findSlot (slotId) : nullptr;
            for (const auto& page : rack->getPerformance().pages)
                for (const auto& other : page.slots)
                {
                    if (page.pageId != pageId)
                        continue;
                    if (other.slotId == slotId)
                        continue;
                    if (page.pageId == pageId && learning != nullptr && learning->kind == "pad"
                        && other.kind == "pad" && other.index == learning->index)
                        continue;
                    if (other.midiChannel != first.channel)
                        continue;
                    if (isNote ? other.midiNote == first.note : other.midiCc == first.cc)
                    {
                        rack->setSlotMidi (page.pageId, other.slotId, -1, 0);
                        rack->setSlotMidiNote (page.pageId, other.slotId, -1, 0);
                    }
                }

            const auto bound = isNote ? rack->setSlotMidiNote (pageId, slotId, first.note, first.channel)
                                      : rack->setSlotMidi (pageId, slotId, first.cc, first.channel);
            if (bound)
            {
                midiPickups.erase ({ pageId, slotId });
                savePerformance();
                emitState();
                emitMidiLearn (false, pageId, slotId, first.cc, first.channel, first.note);
            }
            else
            {
                // The slot vanished while armed (its page was removed): disarm out loud.
                emitMidiLearn (false, {}, {}, -1, 0);
            }
            refreshSlotNoteListening();
        }
    }

    // A configured MIDI CC is a momentary fill pedal. Thresholding at 64 works for both
    // switch pedals (0/127) and continuous pedals, and edge tracking prevents a stream of
    // repeated controller values from filling the engine command queue.
    for (const auto& event : events)
    {
        if (event.note >= 0)
            continue;
        for (const auto& clip : rack->getPerformance().clips)
        {
            if (clip.fillCc < 0 || clip.fillCc != event.cc)
                continue;
            if (clip.fillChannel != 0 && clip.fillChannel != event.channel)
                continue;

            const auto pressed = event.value >= 64;
            const auto previous = fillPedalStates.find (clip.clipId);
            if (previous != fillPedalStates.end() && previous->second == pressed)
                continue;
            setClipFillState (clip.clipId, pressed, false);
            cv::Object action;
            action.set ("cmd", "setPerformanceFill");
            action.set ("clipId", clip.clipId);
            action.set ("active", pressed);
            recordPerformanceAction (cv::Value (std::move (action)));
        }
    }

    // Every event lands on its bound slot. Absolute CCs scale the mapped range, optionally
    // waiting for pickup; configured relative CCs accumulate steps. Learning uses the same
    // path, so an opted-in absolute control cannot jump the parameter while being learned.
    //
    // A pad is a press, not a position. Momentary (the default): down is the top of the
    // range, up is the bottom — hold for a filter sweep, let go and it closes. Toggle: each
    // press flips, the release is ignored, and the state is kept on the slot so a session
    // comes back with the pad where it was left. A controller-sending pad (127 down, 0 up)
    // gets the same treatment through the toggle flag; without it, 127/0 already IS
    // momentary through the ordinary write.
    bool virtualWritten = false;
    bool latchChanged = false;
    const auto answers = [] (const ControlPage& page, const ControlSlot& slot, const PendingCc& event)
    {
        const auto isNote = event.note >= 0;
        if (isNote ? slot.midiNote != event.note : slot.midiCc != event.cc)
            return false;
        if (slot.midiChannel != 0 && slot.midiChannel != event.channel)
            return false;
        // A pad plays only the layer it is on: the same hardware note can be learned on
        // every layer, and exactly one of them answers.
        return page.isLive (slot);
    };
    const auto shownPage = hardwarePageId();
    for (const auto& event : events)
    {
        // The same knob learned on several pages drives only the page that is shown (on the
        // keyboard, its screen card, or picked in the Controller view): a page is a set of
        // assignments, and turning one knob should not move a parameter on a page you are not
        // looking at. A binding learned on a single page answers from anywhere, as before.
        int pagesAnswering = 0;
        for (const auto& page : rack->getPerformance().pages)
            for (const auto& slot : page.slots)
                if (answers (page, slot, event))
                {
                    ++pagesAnswering;
                    break;
                }
        const auto onlyShown = pagesAnswering > 1;

        for (const auto& page : rack->getPerformance().pages)
        {
            if (onlyShown && page.pageId != shownPage)
                continue;
            for (const auto& slot : page.slots)
            {
                const auto isNote = event.note >= 0;
                if (! answers (page, slot, event))
                    continue;
                if (slot.binding.isEmpty() || ! bindingResolves (slot.binding))
                    continue;

                float normalised = (float) event.value / 127.0f;
                if (slot.binding.toggle)
                {
                    const auto pressed = isNote ? event.on : event.rising;
                    if (! pressed)
                        continue;
                    const auto latched = txt::startsWith (slot.binding.parameterId, "@bypass:")
                                           ? controlBindingPosition (slot.binding) < 0.5f : !slot.latched;
                    rack->setSlotLatched (page.pageId, slot.slotId, latched);
                    latchChanged = true;
                    normalised = latched ? 1.0f : 0.0f;
                }
                else if (isNote)
                {
                    normalised = event.on ? 1.0f : 0.0f;
                }
                else if (slot.midiRelative)
                {
                    const auto format = (size_t) clampTo (0, MidiPickup::relativeFormatCount - 1, slot.midiRelativeFormat);
                    const int delta = event.delta[format];
                    if (delta == 0) continue;
                    const float current = controlBindingPosition (slot.binding);
                    normalised = slot.binding.stepped() ? slot.binding.stepBy (current, delta)
                        : clampTo (0.0f, 1.0f, current + (float)delta / 127.0f);
                }
                else if (slot.midiPickup && slot.binding.rangeMin != slot.binding.rangeMax)
                {
                    auto it = midiPickups.try_emplace (std::make_pair (page.pageId, slot.slotId),
                        PickupRuntime { Box<ControlBinding> (slot.binding), slot.midiCc, slot.midiChannel }).first;
                    if (! it->second.pickup.accept (normalised, controlBindingPosition (slot.binding),
                            (float) event.minimum / 127.0f, (float) event.maximum / 127.0f))
                        continue;
                }

                const auto mapped = writeMappedBinding (slot.binding, normalised);
                if (auto it = midiPickups.find ({ page.pageId, slot.slotId }); it != midiPickups.end())
                    it->second.pickup.written (controlBindingPosition (slot.binding));
                cv::Object action;
                action.set ("cmd", "setControlSlotValue");
                action.set ("pageId", page.pageId);
                action.set ("slotId", slot.slotId);
                action.set ("value", (double) normalised);
                recordPerformanceAction (cv::Value (std::move (action)));
                recordGestureValue (slot.binding.partId, slot.binding.parameterId, mapped);
                virtualWritten = virtualWritten || isVirtualParameterId (slot.binding.parameterId);
            }
        }
    }

    // A virtual write changed the manifest (fader, send, macro): one save and one announce
    // per drain however many controllers moved — the contract the CTRL49 encoders set. A
    // latch flip is manifest too, and the drawing shows it.
    if (virtualWritten || latchChanged)
    {
        savePerformance();
        emitState();
    }
}

bool InstrumentHostService::editChordModule (const std::string& partId, const std::string& slotId,
                                             const std::function<bool (perf::MidiFxSettings&)>& edit)
{
    // Which chord module: the named slot; unnamed, the part's first Chords slot; with none,
    // the part-level block (the old chorder, which the "fx" slot mirrors).
    const auto* part = rack->getPerformance().findPart (partId);
    if (part == nullptr)
        return false;

    auto chain = part->midiChain;
    int index = -1;
    for (int i = 0; i < (int) chain.size() && index < 0; ++i)
        if (! slotId.empty() ? chain[(size_t) i].slotId == slotId
                             : chain[(size_t) i].type == "chord")
            index = i;

    if (index >= 0)
    {
        if (! edit (chain[(size_t) index].fx))
            return false;
        return rack->setPartMidiChain (partId, std::move (chain));
    }
    if (! slotId.empty())
        return false;

    auto fx = part->midiFx;
    if (! edit (fx))
        return false;
    return rack->setPartMidiFx (partId, fx);
}

void InstrumentHostService::emitChordLearn (bool armed, const std::string& stage, int key,
                                            int chordSize)
{
    if (options.emit == nullptr)
        return;

    cv::Object obj;
    obj.set ("armed",  armed);
    obj.set ("partId", chordLearn.partId);
    obj.set ("stage",  stage);
    obj.set ("key",    key);
    obj.set ("size",   chordSize);
    options.emit ("instrumentHostChordLearn", cv::Value (std::move (obj)));
}

void InstrumentHostService::drainChordLearn()
{
    std::vector<PendingNoteEvent> events;
    {
        const std::scoped_lock lock (midiActivityLock);
        events.swap (pendingChordNotes);
    }
    if (! chordLearn.armed || events.empty())
        return;

    // The part can leave mid-capture; disarm out loud instead of learning into a hole.
    auto* part = rack->getPerformance().findPart (chordLearn.partId);
    if (part == nullptr)
    {
        chordLearn = {};
        chordLearnListening.store (false);
        emitChordLearn (false, "cancelled", -1, 0);
        return;
    }

    const auto containsNote = [] (const std::vector<int>& notes, int note)
    {
        return std::find (notes.begin(), notes.end(), note) != notes.end();
    };

    for (const auto& event : events)
    {
        if (event.on)
        {
            if (! containsNote (chordLearn.groupNotes, event.note))
                chordLearn.groupNotes.push_back (event.note);
            ++chordLearn.downCount;
            continue;
        }

        if (! containsNote (chordLearn.groupNotes, event.note))
            continue;   // a key held from before arming, released now — not this capture's
        chordLearn.downCount = std::max (0, chordLearn.downCount - 1);
        if (chordLearn.downCount != 0 || chordLearn.groupNotes.empty())
            continue;

        // A group completed: everything pressed since the last silence is now released.
        if (!chordLearn.setOnly && chordLearn.key < 0)
        {
            if (chordLearn.groupNotes.size() != 1)
            {
                emitError ("Play the TARGET key alone first — then play the chord.");
                chordLearn.groupNotes.clear();
                continue;
            }
            chordLearn.key = chordLearn.groupNotes[0];
            chordLearn.groupNotes.clear();
            emitChordLearn (true, "chord", chordLearn.key, 0);
            continue;
        }

        // The chord itself: its notes join the set (or find the identical chord already
        // there), the key points at it, and the key-map layer switches on — learning a key
        // chord and then not hearing it would be a strange reward.
        auto notes = chordLearn.groupNotes;
        std::sort (notes.begin(), notes.end());
        while ((int) notes.size() > perf::MidiFxChain::maxVoices)
            notes.pop_back();
        const auto key = chordLearn.key;
        const auto learned = editChordModule (chordLearn.partId, chordLearn.slotId,
            [&notes, key] (perf::MidiFxSettings& fx)
            {
                const auto index = fx.findOrAddSetChord (notes);
                if (index < 0)
                    return false;
                if (key>=0)
                {
                    fx.mapKey (key, index);
                    fx.chordKeyMap = true;
                }
                return true;
            });
        if (! learned)
            emitError ("This chord set is full (" + std::to_string (perf::MidiFxSettings::maxSetChords)
                       + " chords) — remove one to learn another.");

        const auto size = learned ? (int) notes.size() : 0;
        chordLearn = {};
        chordLearnListening.store (false);
        savePerformance();
        emitState();
        emitChordLearn (false, "done", key, size);
        return;   // one capture per arm; leftover events belong to nobody
    }
}

std::vector<cm::MidiMessage> InstrumentHostService::splitSysexBlob (const std::vector<std::uint8_t>& blob)
{
    // F0 … F7, over and over. Nothing is inferred about what is between the delimiters —
    // that is the manufacturer's business and deliberately not ours.
    std::vector<cm::MidiMessage> out;
    const auto* bytes = blob.data();
    const auto size = blob.size();

    for (size_t i = 0; i < size;)
    {
        if (bytes[i] != 0xf0)
        {
            ++i;                    // padding, or a truncated tail from an older file
            continue;
        }

        size_t end = i + 1;
        while (end < size && bytes[end] != 0xf7)
            ++end;
        if (end >= size)
            break;                  // unterminated: the last message never finished arriving

        // Ported: the message is the bytes from F0 to F7 inclusive, as they were stored
        // (cm::MidiMessage holds the delimiters; the old factory took the body and added them).
        out.push_back (cm::MidiMessage (bytes + i, end - i + 1));
        i = end + 1;
    }

    return out;
}

void InstrumentHostService::drainHardwarePatchCapture()
{
    std::vector<cm::MidiMessage> arrived;
    {
        const std::scoped_lock lock (midiActivityLock);
        arrived.swap (pendingPatchSysex);
    }
    if (arrived.empty())
        return;
    if (! patchCapture.armed)
        return;   // disarmed between the observer writing and this drain reading

    // The part can leave mid-capture; disarm out loud rather than collecting into a hole.
    if (rack->getPerformance().findPart (patchCapture.partId) == nullptr)
    {
        patchCaptureListening.store (false);
        patchCapture = {};
        emitHardwarePatchCapture (false, {}, 0, 0);
        return;
    }

    // The synth's acknowledgements are its answers to somebody else's messages, not its patch,
    // and sending them back to it at restore would be sending it its own "OK". Only the
    // handshake knows which they are; with none, everything that arrived is kept, as before.
    const auto* capturing = rack->getPerformance().findPart (patchCapture.partId);
    const auto rules = handshake::resolve (capturing->hardwareHandshake, capturing->midiOutputName);

    for (const auto& message : arrived)
    {
        // Whether the dump is complete is said by its last message, which is part of the patch.
        if (rules.anyMatch (rules.dumpEnd, message.getRawData(), (size_t) message.getRawDataSize()))
            patchCapture.complete = true;
        if (rules.active && rules.isReply (message.getRawData(), (size_t) message.getRawDataSize()))
            continue;
        if (patchCapture.bytes + message.getRawDataSize() > maxCapturedPatchBytes)
            break;   // a synth that will not stop talking gets a bounded amount of memory
        patchCapture.bytes += message.getRawDataSize();
        patchCapture.messages.push_back (message);
    }

    emitHardwarePatchCapture (true, patchCapture.partId,
                              (int) patchCapture.messages.size(), patchCapture.bytes);
}

void InstrumentHostService::emitHardwarePatchCapture (bool armed, const std::string& partId,
                                                      int messages, int bytes)
{
    if (options.emit == nullptr)
        return;

    cv::Object obj;
    obj.set ("armed", armed);
    obj.set ("partId", partId);
    obj.set ("messages", messages);
    obj.set ("bytes", bytes);
    // While armed: whether HoSTage asked the synth for its patch, and whether the synth has
    // said the dump is complete. Both false for a synth that is left to its own Send button.
    obj.set ("requested", armed && patchCapture.requested);
    obj.set ("complete", armed && patchCapture.complete);
    options.emit ("instrumentHostHardwarePatchCapture", cv::Value (std::move (obj)));
}

void InstrumentHostService::queueHardwarePatchSend (const std::string& partId)
{
    const auto* part = rack->getPerformance().findPart (partId);
    if (part == nullptr || ! part->hardware || part->hardwarePatchBase64.empty())
        return;

    // Ported: standard base64, as the rack and the capture store it now (cb::fromBase64).
    const auto decoded = cb::fromBase64 (part->hardwarePatchBase64);
    if (! decoded)
        return;
    const std::vector<std::uint8_t> blob (decoded->begin(), decoded->end());

    auto messages = splitSysexBlob (blob);
    if (messages.empty())
        return;

    // The patch is kept as the synth sent it. For a synth whose dump is not what loads it, the
    // handshake says how one becomes the other, and that happens here, on the way out, so the
    // stored bytes stay the synth's own (and compare, and the library, see the same thing).
    const auto rules = handshake::resolve (part->hardwareHandshake, part->midiOutputName);
    bool converted = false;
    if (! rules.loadFormat.empty())
    {
        std::vector<handshake::Message> captured;
        for (const auto& message : messages)
            captured.emplace_back (message.getRawData(), message.getRawData() + message.getRawDataSize());
        if (const auto load = handshake::toLoadMessages (rules.loadFormat, captured))
        {
            messages.clear();
            for (const auto& bytes : *load)
                messages.push_back (cm::MidiMessage (bytes));
            converted = true;
        }
    }
    if (messages.empty())
        return;

    // A second request for a part already sending replaces it rather than queueing behind
    // itself — pressing Send twice must not transmit the patch twice.
    for (auto it = patchSends.begin(); it != patchSends.end();)
        it = (it->partId == partId) ? patchSends.erase (it) : std::next (it);

    HardwarePatchSend send;
    send.partId = partId;
    send.messages = std::move (messages);
    *send.rules = rules;
    send.converted = converted;
    patchSends.push_back (std::move (send));
}

double InstrumentHostService::hardwareClockMs() const
{
    return options.clockMs != nullptr ? options.clockMs() : cb::counterMs();
}

void InstrumentHostService::emitHardwarePatchSend (HardwarePatchSend& send, bool done, bool force)
{
    if (options.emit == nullptr)
        return;

    const auto total = (int) send.messages.size();
    const auto sent = std::min ((int) send.next, total);
    const auto percent = total > 0 ? (sent * 100) / total : 100;

    // Progress speaks on whole percents and on the edges, not thirty times a second.
    if (! done && ! force && percent == send.lastReportedPercent)
        return;
    send.lastReportedPercent = percent;

    cv::Object obj;
    obj.set ("partId", send.partId);
    obj.set ("sent", sent);
    obj.set ("total", total);
    obj.set ("done", done);
    // A sink that is not open is not an error worth stopping for — the port diagnostic
    // already says why — but it must not be reported as a patch that went home.
    obj.set ("delivered", send.delivered);
    obj.set ("handshake", send.rules->active || send.stoppedWaiting ? send.rules->name : std::string());
    obj.set ("waiting", send.awaiting);
    obj.set ("acknowledged", send.acknowledged);
    obj.set ("unanswered", send.unanswered);
    obj.set ("refusals", send.refusals);
    obj.set ("stoppedWaiting", send.stoppedWaiting);
    obj.set ("error", send.error);
    obj.set ("converted", send.converted);
    options.emit ("instrumentHostHardwarePatchSend", cv::Value (std::move (obj)));
}

void InstrumentHostService::drainHardwarePatchSends()
{
    if (patchSends.empty())
    {
        patchSendAwaitingReply.store (false);
        return;
    }

    auto& send = patchSends.front();

    // The part may have gone, or stopped being hardware, since the send was queued.
    const auto* part = rack->getPerformance().findPart (send.partId);
    if (part == nullptr || ! part->hardware)
    {
        patchSends.pop_front();
        patchSendAwaitingReply.store (false);
        return;
    }

    const auto now = hardwareClockMs();
    const auto total = send.messages.size();
    const auto finish = [this] (HardwarePatchSend& finished)
    {
        emitHardwarePatchSend (finished, true, true);
        patchSends.pop_front();
        patchSendAwaitingReply.store (false);
    };
    const auto transmit = [this, &send, now]
    {
        // Ported: the rack takes its own MIDI events (cr::MidiEvents) for a hardware part.
        const auto& message = send.messages[send.next];
        cr::MidiEvents buffer (1, message.getRawDataSize());
        buffer.add (0, message.getRawData(), message.getRawDataSize());
        send.delivered = rack->sendHardwareMidi (send.partId, buffer);
        ++send.attempts;
        if (send.rules->active)
        {
            send.awaiting = true;
            send.deadlineMs = now + send.rules->timeoutMs;
        }
    };

    if (send.awaiting)
    {
        std::vector<cm::MidiMessage> replies;
        {
            const std::scoped_lock lock (midiActivityLock);
            replies.swap (pendingHandshakeReplies);
        }

        const auto messageName = [&send, total]
        {
            return "message " + std::to_string ((int) send.next + 1) + " of " + std::to_string ((int) total);
        };

        for (const auto& reply : replies)
        {
            const auto* data = reply.getRawData();
            const auto size = (size_t) reply.getRawDataSize();

            // An acknowledgement first: where a hand-written refusal pattern also covers the
            // ack (a "0?" status byte), the message was taken.
            if (send.rules->isAck (data, size))
            {
                send.heardAnything = true;
                send.silentInARow = 0;
                ++send.acknowledged;
                send.awaiting = false;
                ++send.next;
                send.attempts = 0;
                break;
            }
            if (send.rules->isRefusal (data, size))
            {
                send.heardAnything = true;
                send.silentInARow = 0;
                ++send.refusals;
                if (send.attempts <= send.rules->retries)
                {
                    transmit();   // again, and wait again
                    break;
                }
                if (send.rules->stopOnRefuse)
                {
                    send.awaiting = false;
                    send.error = "The synth refused " + messageName() + ".";
                    finish (send);
                    return;
                }
                // Heard and counted, and the send goes on: for the AMYboard a refusal is a
                // sketch's error, which may not be about this frame at all.
                send.awaiting = false;
                ++send.next;
                send.attempts = 0;
                break;
            }
            if (send.rules->isWait (data, size))
            {
                send.heardAnything = true;
                send.deadlineMs = now + send.rules->timeoutMs;   // busy, not gone
            }
        }

        if (send.awaiting && now >= send.deadlineMs)
        {
            send.awaiting = false;
            ++send.unanswered;
            ++send.silentInARow;
            if (send.rules->stopOnTimeout)
            {
                send.error = "The synth did not answer " + messageName() + " within "
                             + std::to_string (send.rules->timeoutMs) + " ms.";
                finish (send);
                return;
            }
            ++send.next;
            send.attempts = 0;

            // Two messages in and not a word: this synth does not speak the handshake (a port
            // name that looked like an AMYboard, a preset chosen for the wrong box). Waiting
            // out every timeout would turn a one-second send into minutes, so the rest goes
            // out paced, as a send with no handshake does.
            if (! send.heardAnything && send.silentInARow >= 2)
            {
                send.rules->active = false;
                send.stoppedWaiting = true;
            }
        }

        if (send.awaiting)
        {
            emitHardwarePatchSend (send, false, false);
            return;
        }
    }

    if (send.next >= total)
    {
        finish (send);
        return;
    }

    // Anything that arrived before this message went out is an answer to something else. The
    // gate opens before the send, not after: an answer can be back in three milliseconds, and
    // one that lands before the MIDI thread is told to keep it is an answer thrown away.
    if (send.rules->active)
    {
        {
            const std::scoped_lock lock (midiActivityLock);
            pendingHandshakeReplies.clear();
        }
        patchSendAwaitingReply.store (true);
    }

    transmit();
    if (! send.rules->active)
    {
        ++send.next;
        send.attempts = 0;
    }
    patchSendAwaitingReply.store (send.awaiting);

    if (send.next >= total)
        finish (send);
    else
        emitHardwarePatchSend (send, false, false);
}

void InstrumentHostService::followPresetPages()
{
    // Watches every part's loaded preset rather than hooking each of the ten ways one gets
    // loaded (browser, walking, comparison, recall, capture...): a change is a change,
    // wherever it came from. The first sighting of a part only records it, so opening a
    // session does not jump the pages about.
    const auto& performance = rack->getPerformance();
    std::string showPage;
    bool leavePresetPage = false;
    for (const auto& part : performance.parts)
    {
        auto [it, first] = seenPartPresets.try_emplace (part.partId, part.lastPresetRecordId);
        if (first || it->second == part.lastPresetRecordId)
            continue;
        it->second = part.lastPresetRecordId;
        if (part.lastPresetRecordId.empty())
            continue;
        for (const auto& page : performance.pages)
            if (page.presetRecordId == part.lastPresetRecordId)
            {
                showPage = page.pageId;
                break;
            }
        if (showPage.empty())
            leavePresetPage = true;
    }

    if (showPage.empty() && leavePresetPage)
    {
        // A preset without a page of its own: if a preset page is showing, it belongs to a
        // sound that is no longer there, so go back to the first ordinary page.
        const auto* shown = performance.findPage (hardwarePageId());
        if (shown != nullptr && ! shown->presetRecordId.empty())
            for (const auto& page : performance.pages)
                if (page.presetRecordId.empty())
                {
                    showPage = page.pageId;
                    break;
                }
    }

    if (! showPage.empty() && showPage != currentSurfacePageId)
    {
        currentSurfacePageId = showPage;
        requestedSurfacePageId = showPage;
        requestedSurfacePageForSong = false;
    }
}

void InstrumentHostService::emitPractice (bool includeScore, bool includeSettings)
{
    if (!options.emit) return;
    auto packet = practiceSession->state (includeSettings);
    if (auto* object = objectOf (packet))
    {
        if (includeScore) object->set ("song", practiceSession->song().toVar());
        if (includeSettings) object->set ("options", practiceSession->preferences());
    }
    options.emit ("instrumentHostPractice", packet);
}

void InstrumentHostService::savePractice()
{
    if (practiceSettingsFile == fs::path()) return;
    auto saved = practiceSession->preferences();
    if (auto* object = objectOf (saved))
        object->set ("lastRun", prop (practiceSession->state(), "run"));
    std::error_code error;
    fs::create_directories (practiceSettingsFile.parent_path(), error);
    if (error
        || !writeTextAtomically (practiceSettingsFile, toJson (saved)))
        emitError ("Could not save Practice settings and runs.");
}

void InstrumentHostService::tickPractice (double now)
{
    if (!practiceListening.load()) return;
    const auto revision = practiceSession->completedRuns();
    std::array<PracticeAttack,512> attacks;
    size_t count;
    {
        const std::scoped_lock lock (midiActivityLock);
        count = practiceAttackCount;
        std::copy_n (practiceAttacks.begin(), count, attacks.begin());
        practiceAttackCount = 0;
    }
    for (size_t i=0; i<count; ++i)
        practiceSession->attack (attacks[i].pitch, attacks[i].time);
    practiceSession->update (now);
    practiceListening = practiceSession->isPlaying();
    const auto finished = practiceSession->completedRuns() != revision;
    if (finished) savePractice();
    emitPractice (false, finished);
}

void InstrumentHostService::drainParameterEvents()
{
    tickHardwareWrites();
    tickTablet();
    rack->collectSongTail();
    pollHardwareDiscovery();
    pollHardwareRead();
    publishLayerNote();
    pollHardwarePanel();
    tickCommandSequences();
    pollAudioConnection();
    if (options.listenDevice && cb::counterMs()>=nextListenPoll)
    {
        nextListenPoll=cb::counterMs()+500;
        const bool wasReady=listenDeviceReady;
        auto outputs=options.listenDevice->outputs();
        refreshListenRoute();
        if (wasReady!=listenDeviceReady || outputs!=listenOutputs)
        {
            listenOutputs=std::move(outputs);
            emitAudioDevices();
            if (wasReady!=listenDeviceReady) emitState();
        }
    }
    const auto linkNow = cb::counterMs();
    if (options.joinLink && linkNow >= nextLinkStatus)
    {
        nextLinkStatus = linkNow + 400;
        const auto& clock = rack->getEngine().getTransport();
        const int peers = clock.linkPeers();
        if (peers != displayedLinkPeers || (peers >= 0 && std::abs (displayedLinkTempo - clock.getTempo()) >= 0.05))
        {
            displayedLinkPeers = peers;
            displayedLinkTempo = clock.getTempo();
            emitState();
        }
    }
    if (pollFeedbackFinder()) emitState();
    pollLineCheck();
    pollMidiPortLearn();
    pollInputLearn();
    tickPractice (cb::counterMs());
    if (beforeProbe && (loopbackProbe->samples() != AudioLoopbackProbe::waiting
                     || cb::counterMs() >= probeDeadline))
        finishLoopbackProbe (false);
    tickShowSave();
    tickPlayerCreation();
    tickProductBuild();
    followPresetPages();
    // A plan the audio thread has handed back is freed here too, not only at the next edit:
    // a removed part's plug-in (and its worker process) goes with the plan that last played it,
    // and without this it lived on until something else in the rack changed.
    rack->collectGarbage();
    drainProcessorFailures();
    tickAutomaticFailover();
    if (! drainPerformanceRecordingMidi()) finishPerformanceRecording();
    tickPerformanceReplay();
    tickPendingSetlistRecall();
    drainEngineEvents();
    tickSceneMorph();
    tickArrangement();
    tickSongExport();
    tellSongPlace();
    tellPlayhead();
    tickBeatbox();
    tickBuildPads();
    const auto drumNow = cb::counterMs();
    for (auto it = drumReleases.begin(); it != drumReleases.end();)
    {
        if (it->due > drumNow) { ++it; continue; }
        cr::MidiEvents midi (1, 3);
        midi.noteOff (0, it->channel, it->note);
        rack->sendPartMidi (it->part,midi);
        it = drumReleases.erase (it);
    }
    tickPresetAudition();
    // Generators run on this controlling-thread pump (30 Hz in both wrappers), where VST
    // parameter gestures and direct MIDI ports are safe to touch; musical phase still comes
    // from the audio engine's single transport.
    tickMidiLfos();
    tickEnvelopeGenerators();
    tickMsegs();
    tickRandomModulators();
    tickMidiHealth();
    tickLibrarySync();

    // A plug-in may change its latency while it plays (look-ahead switched on, oversampling).
    // Its worker says so once; the rack then measures every path again.
    {
        bool latencyMoved = false;
        const auto ask = [&] (cr::Processor* processor)
        {
            if (auto* worker = dynamic_cast<PluginWorkerBoundary*> (processor))
                if (worker->takeLatencyChanged()) latencyMoved = true;
        };
        const auto& performance = rack->getPerformance();
        const auto askAll = [&] (const std::vector<cr::EffectSlot>& slots)
        {
            for (const auto& slot : slots) ask (rack->getEffect (slot.effectId));
        };
        for (const auto& part : performance.parts)
        {
            ask (rack->getInstrument (part.partId));
            askAll (part.effects);
        }
        askAll (performance.masterEffects);
        for (const auto& chain : performance.returns) askAll (chain.effects);
        for (const auto& chain : performance.buses)   askAll (chain.effects);
        if (latencyMoved) rack->refreshLatency();
    }

    // A dedicated small packet, not a document/state push. Draining even when the browser
    // is hidden prevents old audio from flashing on reopening. The graph only accumulates
    // atomic peaks; all JSON allocation and event delivery happens here, at UI rate.
    const auto meterReadings = rack->drainMeters();
    if (surfaceMetersPage || layoutMetersShown.load())
    {
        // The CTRL49's METERS page, or a control page with meters on its screen, takes these at
        // its own rate: keep the loudest until it does.
        const std::scoped_lock lock (surfaceMeterLock);
        for (const auto& reading : meterReadings)
        {
            auto& peak = surfaceMeterPeaks[reading.id];
            peak[0] = std::max (peak[0], reading.left);
            peak[1] = std::max (peak[1], reading.right);
            peak[2] = std::max (peak[2], reading.reductionDb);
        }
    }
    if (options.emit != nullptr)
    {
        cv::Array channels;
        for (const auto& reading : meterReadings)
        {
            cv::Object channel;
            channel.set ("id", reading.id);
            channel.set ("left", (double) reading.left);
            channel.set ("right", (double) reading.right);
            if (txt::startsWith (reading.id, "@output:") || txt::startsWith (reading.id, "@input:")) channel.set ("reductionDb", (double) reading.reductionDb);
            if (const auto* part = rack->getPerformance().findPart (reading.id); part != nullptr && ! part->hardware)
            {
                double total = 0.0;
                bool measured = false;
                const auto addLoad = [&] (cr::Processor* processor)
                {
                    if (auto* worker = dynamic_cast<PluginWorkerBoundary*> (processor))
                        if (const auto load = worker->workerLoadPercent(); load >= 0.0)
                        { measured = true; total += load; }
                };
                addLoad (rack->getInstrument (reading.id));
                for (const auto& insert : part->effects)
                    if (! insert.bypassed) addLoad (rack->getEffect (insert.effectId));
                if (measured) channel.set ("workerLoad", total);
            }
            channels.push_back (cv::Value (std::move (channel)));
        }
        cv::Object packet;
        // Hardware feedback is display-only. Include attacks since the previous
        // tick so a tap shorter than a UI frame still lights the key once.
        std::bitset<128> lit;
        {
            const std::scoped_lock lock (midiActivityLock);
            for (const auto& [device, health] : midiInputHealth)
                if (! health.listed || txt::contains (lastPresentInputs, device))
                    for (const auto& entry : health.heldNotes)
                        lit.set (static_cast<size_t> (entry.first & 127));
            lit |= keyboardAttacksSinceDrain;
            keyboardAttacksSinceDrain.reset();
        }
        cv::Array keyboardNotes;
        for (int note = 0; note < 128; ++note)
            if (lit.test (static_cast<size_t> (note))) keyboardNotes.push_back (note);
        cv::Object tools;
        for(const auto& part:rack->getPerformance().parts)
            if(part.liveInput) if(auto* input=rack->inputTools(part.partId)) tools.set(part.partId,input->state());
        packet.set("inputTools",cv::Value(std::move(tools)));
        packet.set ("effectMeasurements",rack->effectMeasurements());
        packet.set ("keyboardNotes", std::move (keyboardNotes));
        packet.set ("channels", std::move (channels));
        options.emit ("instrumentHostMeters", cv::Value (std::move (packet)));
    }

    // The MIDI activity readout: at most one event per drain, carrying the latest message —
    // a UI light needs "something arrived, this is what", not a message log.
    {
        std::string device, text;
        int cc = -1, note = -1, channel = 0, value = 0;
        bool changed = false;
        std::string attackDevice;
        int attackKey = -1, attackVelocity = 0, attackChannel = 0;
        cv::Array touch;
        {
            const std::scoped_lock lock (midiActivityLock);
            for (int i = 0; i < recentTouchCount; ++i)
            {
                const auto& t = recentTouch[(size_t) i];
                touch.push_back (cv::Array { t.kind, t.a, t.b });
            }
            recentTouchCount = 0;
            if (noteAttackPending)
            {
                attackDevice = lastNoteDevice;
                attackKey = lastNoteKey;
                attackVelocity = lastNoteVelocity;
                attackChannel = lastNoteChannel;
                noteAttackPending = false;
            }
            if (midiActivitySeq != midiActivityEmittedSeq)
            {
                midiActivityEmittedSeq = midiActivitySeq;
                device = midiActivityDevice;
                text = midiActivityText;
                cc = midiActivityCc;
                note = midiActivityNote;
                channel = midiActivityChannel;
                value = midiActivityValue;
                changed = true;
            }
        }
        if (changed && options.emit != nullptr)
        {
            cv::Object obj;
            obj.set ("device", device);
            obj.set ("text", text);
            // -1 for anything that was not a controller: the drawing lights knobs, and a
            // note-on must not be allowed to match controller 0 by arithmetic accident.
            obj.set ("cc", cc);
            obj.set ("note", note);
            obj.set ("channel", channel);
            obj.set ("value", value);
            // [kind, a, b] per touch since the last drain: 0 note-on (note, velocity),
            // 1 controller (number, value), 2 channel pressure (-, value), 3 poly AT (note, value).
            obj.set ("touch", std::move (touch));
            if (attackKey >= 0)
            {
                cv::Object attack;
                attack.set ("device", attackDevice);
                attack.set ("note", attackKey);
                attack.set ("velocity", attackVelocity);
                attack.set ("channel", attackChannel);
                obj.set ("attack", cv::Value (std::move (attack)));
            }
            options.emit ("instrumentHostMidiActivity", cv::Value (std::move (obj)));
        }
    }

    drainControllerEvents();
    drainChordLearn();
    drainHardwarePatchCapture();
    drainHardwarePatchSends();

    // The arp playhead: one tiny event whenever a part's live pattern step moved, nothing
    // while everything is idle. The UI only lights a column — timing stays the engine's,
    // never the WebView's (§18.8.13).
    if (options.emit != nullptr)
        for (const auto& part : rack->getPerformance().parts)
        {
            if (! part.arp.enabled || part.arp.velocityPattern.empty())
                continue;

            const auto step = rack->arpLiveStep (part.partId);
            auto& last = lastArpStepByPart[part.partId];
            if (step == last)
                continue;
            last = step;

            cv::Object obj;
            obj.set ("partId", part.partId);
            obj.set ("step", step);
            options.emit ("instrumentHostArpStep", cv::Value (std::move (obj)));
        }

    // The modules' lights: how many blocks each has changed something in. One small event per
    // part when any count moved, so an idle chain costs nothing.
    // Ported: the rack hands the counts over as a list of { slotId, count } (cp/RackStages.cpp).
    if (options.emit != nullptr)
        for (const auto& part : rack->getPerformance().parts)
        {
            cv::Value counts;
            const auto n = rack->moduleActivity (part.partId, counts);
            std::string key;
            for (int i = 0; i < n; ++i)
                key += textOf (prop (itemOf (counts, i), "slotId")) + '='
                     + std::to_string (int64Of (prop (itemOf (counts, i), "count"))) + ';';
            auto& last = lastModuleActivityByPart[part.partId];
            if (key == last)
                continue;
            last = key;
            cv::Object obj;
            obj.set ("partId", part.partId);
            cv::Object slots;
            for (int i = 0; i < n; ++i)
                slots.set (textOf (prop (itemOf (counts, i), "slotId")),
                           int64Value (int64Of (prop (itemOf (counts, i), "count"))));
            obj.set ("slots", cv::Value (std::move (slots)));
            options.emit ("instrumentHostModuleActivity", cv::Value (std::move (obj)));
        }

    // The Chords readout: what it last played from the set, the progression's next step and
    // which pads sound — one small event on change, for the editor's lights.
    // Ported: the reading is a cv::Value now ({ present, lastChord, step, pads, ... }).
    if (options.emit != nullptr)
        for (const auto& part : rack->getPerformance().parts)
        {
            const auto live = rack->chordsLive (part.partId);
            if (! boolOf (prop (live, "present")))
                continue;
            const auto lastChord = intOf (prop (live, "lastChord"));
            const auto liveStep = intOf (prop (live, "step"));
            const auto pads = int64Of (prop (live, "pads"));
            const auto key = std::to_string (lastChord) + ":" + std::to_string (liveStep)
                           + ":" + std::to_string (pads);
            auto& last = lastChordsLiveByPart[part.partId];
            if (key == last)
                continue;
            last = key;

            cv::Object obj;
            obj.set ("partId", part.partId);
            obj.set ("chord", lastChord);
            obj.set ("step", liveStep);
            obj.set ("pads", int64Value (pads));
            options.emit ("instrumentHostChordsLive", cv::Value (std::move (obj)));
        }

    // The hardware claim is a heartbeat, not a lock: an instance that dies stops writing and
    // the next one takes over after the timeout instead of finding a surface owned by a ghost.
    if (holdsHardwareSurface)
    {
        const auto now = cb::nowMs();
        if (now - lastHardwareHeartbeat > hardwareHeartbeatMs)
        {
            lastHardwareHeartbeat = now;
            bool stillOwner = false;
            const auto locked = withHardwareClaimLock (hardwareOwnerFile(), [&]
            {
                const auto stored = fromJson (loadFileAsString (hardwareOwnerFile()));
                if (textOf (prop (stored, "instanceId")) != instanceId)
                    return;

                cv::Object claim;
                claim.set ("instanceId", instanceId);
                claim.set ("heartbeat", int64Value (now));
                stillOwner = writeTextAtomically (hardwareOwnerFile(),
                                                  toJson (cv::Value (std::move (claim))));
            });
            if (locked && stillOwner)
                lastHardwareHeartbeatConfirmed = now;
            else if (now - lastHardwareHeartbeatConfirmed >= hardwareSendFenceMs)
                holdsHardwareSurface = false;
        }
    }

    // The transport's own edges. The engine does not queue them (it has no reason to), so
    // they are noticed here, at the same rate everything else is drained.
    const auto playing = rack->getEngine().getTransport().isPlaying();
    if (playing != lastReportedPlaying)
    {
        lastReportedPlaying = playing;
        cv::Object payload;
        payload.set ("tempo", rack->getEngine().getTransport().getTempo());
        emitScriptEvent (playing ? "transportStarted" : "transportStopped", cv::Value (std::move (payload)));
    }

    for (auto& [partId, part] : partParameters)
    {
        // The plug-in says its program list changed: names that read "Empty" at load time
        // may be sounds now that its bank is in. Look again, and tell the browser if so.
        if (part.sync->takeProgramsChanged() && ingestProgramList (partId))
            emitLibrary (*libraryView);

        std::set<int> changed;
        std::vector<PartParameterSync::Gesture> gestures;
        if (partId != heldSoundPart && part.presetNameCheckDue > 0 && cb::counterMs() >= part.presetNameCheckDue)
        {
            part.presetNameCheckDue = 0;
            if (syncTyrellPresetName (partId)) emitState();
        }
        if (! part.sync->drain (changed, gestures))
            continue;

        auto* processor = targetProcessor (partId);
        if (processor == nullptr)
            continue;

        if (partId != heldSoundPart && part.sync->edits().size() > 1 && txt::equalsIgnoreCase (processor->name(), "TyrellN6")
            && (txt::contains (editorTargetIds, partId) || txt::contains (floatingEditorIds, partId))
            && part.presetNameCheckDue == 0)
            part.presetNameCheckDue = cb::counterMs() + 250;

        const auto processorParams = parametersOf (processor);
        const auto idFor = [&part] (int index) -> std::string
        {
            for (const auto& d : part.inventory->descriptors)
                if (d.index == index)
                    return d.definitionId;
            return {};
        };

        cv::Array changes;
        for (const auto index : changed)
        {
            if (! isPositiveAndBelow (index, processorParams.size()))
                continue;
            auto* parameter = processorParams[(size_t) index];
            const auto id = idFor (index);
            if (parameter == nullptr || id.empty())
                continue;

            cv::Object obj;
            obj.set ("id",    id);
            obj.set ("index",index);
            obj.set ("value", (double) parameter->getValue());
            obj.set ("text",  parameter->getCurrentValueAsText());
            changes.push_back (cv::Value (std::move (obj)));
            part.lastKnownValues[id] = parameter->getValue();
        }

        cv::Array gestureEvents;
        for (const auto& gesture : gestures)
        {
            const auto id = idFor (gesture.index);
            if (id.empty())
                continue;
            cv::Object obj;
            obj.set ("id",    id);
            obj.set ("phase", gesture.begin ? "begin" : "end");
            if (gestureRecording && ! gestureReplace && ! gestureTargetClipId.empty()
                && isPositiveAndBelow (gesture.index, processorParams.size()))
                if (auto* parameter = processorParams[(size_t) gesture.index])
                    recordGestureValue (partId, id, parameter->getValue(), false, gesture.begin);
            gestureEvents.push_back (cv::Value (std::move (obj)));
        }

        // What the user reached for in the plug-in's OWN window, newest first. Our own writes
        // are excluded — they arrive as the same event and answer a different question.
        auto& touched = touchedParametersByTarget[partId];
        for (const auto index : part.sync->edits())
        {
            const auto id = idFor (index);
            if (partId == heldSoundPart || id.empty())
                continue;

            if (auto* parameter = isPositiveAndBelow (index, processorParams.size()) ? processorParams[(size_t) index] : nullptr)
            {
                const auto baseValue = parameter->getValue();
                if (const auto ours = parametersWrittenByUs.find({partId,id});
                    ours != parametersWrittenByUs.end() && approximatelyEqual(ours->second,baseValue))
                    continue;
                if (updateModulationBase (partId, id, baseValue))
                    applyModulationTarget (partId, id);
                recordGestureValue (partId, id, baseValue);
                if (performanceRecording)
                {
                    cv::Object action;
                    action.set ("cmd", "setParameter");
                    action.set ("partId", partId);
                    action.set ("id", id);
                    action.set ("value", (double) baseValue);
                    recordPerformanceAction (cv::Value (std::move (action)));
                }
            }

            if (! part.sync->countsAsTouch (index))
                continue;
            txt::removeString (touched, id);
            touched.insert (touched.begin(), id);

            // Armed: the first thing they moved is the thing they meant.
            if (! parameterLearnPageId.empty())
            {
                const auto pageId = std::exchange (parameterLearnPageId, {});
                const auto slotId = std::exchange (parameterLearnSlotId, {});

                // The same binding assignControlSlot builds, through the same call: a learned
                // assignment must be indistinguishable from a dragged one, class identity
                // included, or the two would resolve differently later.
                ControlBinding binding;
                binding.partId = partId;
                binding.pluginCeId = targetClassCeId (partId);
                binding.parameterId = id;

                if (rack->setSlotBinding (pageId, slotId, std::move (binding)))
                {
                    savePerformance();
                    emitState();
                }
                emitParameterLearn (false, pageId, slotId, id);
            }
        }
        while ((int) touched.size() > maxTouchedParameters)
            touched.pop_back();

        if (changes.empty() && gestureEvents.empty())
            continue;

        cv::Array touchedVars;
        for (const auto& id : touched)
            touchedVars.push_back (id);

        cv::Object root;
        root.set ("partId",   partId);
        root.set ("changes",  std::move (changes));
        root.set ("gestures", std::move (gestureEvents));
        root.set ("touched",  std::move (touchedVars));
        if (options.emit != nullptr)
            options.emit ("instrumentHostParamValues", cv::Value (std::move (root)));
    }

    // Cleared at the END of the drain: a write made during this cycle is answered by a change
    // event in this cycle, and clearing earlier would let it through as a touch.
    parametersWrittenByUs.clear();
    if (std::exchange(macroLearnDirty,false)) emitState();
    refreshMidiPickups();
    tickSoundcheck();
}

void InstrumentHostService::setEditorPaneHooks (EditorPaneHooks hooks)
{
    options.editorPane = std::move (hooks);
}

void InstrumentHostService::reassertEditorPane()
{
    // showEditorFor may prune a target that disappeared while the outer editor was closed,
    // so iterate a copy rather than the live array.
    const auto intended = editorTargetIds;
    for (const auto& targetId : intended)
    {
        if (rack->getInstrument (targetId) != nullptr)
            showEditorFor (targetId);
        else
            showEditorForEffect (targetId);
    }
}

const PluginClassRecord* InstrumentHostService::findClass (const std::string& ceId,
                                                           const ModuleRecord** moduleOut) const
{
    for (const auto& module : catalog->allModules())
        for (const auto& record : module.classes)
            if (record.ceId == ceId)
            {
                if (moduleOut != nullptr)
                    *moduleOut = &module;
                return &record;
            }

    if (const auto* own = builtin::findEffect (ceId))
    {
        if (moduleOut != nullptr) *moduleOut = &builtin::effectsModule();
        return own;
    }
    return nullptr;
}

fs::path InstrumentHostService::snapshotCacheFile (const PluginClassRecord& record) const
{
    // Readable half so somebody looking in the folder can tell what they are looking at,
    // hashed half so it is unique: a ceId is an identifier string with characters a filename
    // cannot carry, and two vendors are perfectly free to both ship a "Compressor".
    // Ported: the hash is our FNV-1a now, so thumbnails cached before are captured again.
    // Cut between characters: half of one is not UTF-8, and a path made from that can throw.
    const auto readable = txt::trim (txt::substring (legalFileName (record.name), 0, 40));
    const auto unique = txt::toHexString (fnv1a64 (record.ceId + "|" + record.version));

    return options.dataDirectory / "plugin-thumbnails"
                                 / cb::pathFromUtf8 ((readable.empty() ? std::string() : readable + "-")
                                                      + unique + ".png");
}

fs::path InstrumentHostService::snapshotOverrideFile (const PluginClassRecord& record) const
{
    const auto cached = snapshotCacheFile (record);
    return cached.parent_path() / cb::pathFromUtf8 (pathText (cached.stem()) + "-custom.png");
}

fs::path InstrumentHostService::artworkFor (const PluginClassRecord& record) const
{
    // A picture the user chose beats everything, including the vendor's own. They looked at
    // what was there and decided otherwise, which is the end of the argument.
    if (! options.dataDirectory.empty())
        if (const auto custom = snapshotOverrideFile (record); isRegularFile (custom))
            return custom;

    // Re-check worker output in the privileged process. A malicious plug-in controls the
    // disposable scanner, and old catalogues may predate its validation, so neither is a
    // trust boundary for an absolute path that the WebView can later request.
    if (! record.snapshotPath.empty())
        for (const auto& module : catalog->allModules())
            for (const auto& candidate : module.classes)
                if (candidate.ceId == record.ceId
                    && candidate.snapshotPath == record.snapshotPath)
                    if (const auto vendor = validatedVst3Snapshot (
                            cb::pathFromUtf8 (module.path), record.snapshotPath);
                        ! vendor.empty())
                        return vendor;

    if (options.dataDirectory.empty())
        return {};

    const auto cached = snapshotCacheFile (record);
    return isRegularFile (cached) ? cached : fs::path();
}

std::string InstrumentHostService::artworkSourceFor (const PluginClassRecord& record) const
{
    const auto file = artworkFor (record);
    if (file.empty())
        return {};

    if (! options.dataDirectory.empty() && file == snapshotOverrideFile (record))
        return "custom";

    return pathText (file) == record.snapshotPath ? "vendor" : "capture";
}

bool InstrumentHostService::wantsEditorSnapshot (const std::string& targetId) const
{
    const auto ceId = targetClassCeId (targetId);
    if (ceId.empty() || options.dataDirectory.empty())
        return false;

    const std::scoped_lock lock (catalogLock);
    const auto* record = findClass (ceId);
    return record != nullptr && ! isRegularFile (artworkFor (*record));
}

void InstrumentHostService::offerEditorSnapshot (const std::string& targetId,
                                                 const EditorImage& image)
{
    // Everything here is a reason to do nothing, and doing nothing costs the user a coloured
    // square with the right letters on it. Caching the wrong picture costs them a wrong
    // picture until they find the cache folder, so every gate fails towards the tile.
    if (! wantsEditorSnapshot (targetId))
        return;

    fs::path destination;
    {
        const std::scoped_lock lock (catalogLock);
        const auto* record = findClass (targetClassCeId (targetId));
        if (record == nullptr)
            return;

        destination = snapshotCacheFile (*record);
    }

    if (! editorSnapshot::writePng (editorSnapshot::downscaled (image, editorSnapshot::thumbnailMaxEdge),
                                    destination))
        return;

    // The picture exists now, and nothing else is going to say so: a thumbnail arriving is
    // not a rack mutation, so without this push it would appear the next time something
    // unrelated changed.
    emitState();
}

std::vector<fs::path> InstrumentHostService::scanRoots() const
{
    std::vector<fs::path> roots;
    if (options.includeDefaultScanRoots)
        roots = PluginScannerCoordinator::defaultVst3Roots();
    for (const auto& path : userScanPaths)
        roots.push_back (cb::pathFromUtf8 (path));

    return roots;
}

void InstrumentHostService::pollPluginFolders()
{
    if (scanBusy.load())
        return;
    if (folderObservation.valid())
    {
        if (folderObservation.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        auto current = folderObservation.get();
        const auto before = noticedModules;
        if (previousFolders)
        {
            const std::scoped_lock lock(catalogLock);
            for (const auto& [path, fingerprint] : current)
            {
                const auto old = previousFolders->find(path);
                if ((old == previousFolders->end() || old->second != fingerprint)
                    && catalog->needsRescan(path, fingerprint))
                    txt::addIfNotAlreadyThere(noticedModules, path);
            }
            for (int i = (int) noticedModules.size(); --i >= 0;)
                if (current.count(noticedModules[(size_t) i]) == 0)
                    noticedModules.erase(noticedModules.begin() + i);
        }
        previousFolders = std::move(current);
        if (before != noticedModules) emitState();
    }
    folderObservation = std::async(std::launch::async, [roots = scanRoots()]
    {
        FolderSnapshot files;
        for (const auto& path : PluginScannerCoordinator::enumerateVst3Candidates(roots))
            files.emplace(path, PluginCatalog::fingerprintFor(cb::pathFromUtf8(path)));
        for (const auto& module : PluginScannerCoordinator::systemModules())
            files.emplace(module, PluginScannerCoordinator::fingerprintOf(module));
        return files;
    });
}

void InstrumentHostService::runScanNow(const std::vector<fs::path>& roots, const std::vector<std::string>& selected)
{
    if (options.emit != nullptr)
        options.emit ("instrumentHostScanProgress", scanProgressPayload ("Scan started.", false));

    // The scan works on a COPY and swaps it in at the end: the coordinator holds a module's
    // scan for up to its timeout, and commands on the controlling thread (loading an
    // instrument, clearing a quarantine) must not block behind that, nor race the mutation.
    PluginCatalog working;
    {
        const std::scoped_lock lock (catalogLock);
        working = *catalog;
    }
    const PluginCatalog before = working;   // to tell, at the end, what was changed meanwhile

    auto candidates = selected.empty() ? PluginScannerCoordinator::enumerateVst3Candidates(roots) : selected;
    // The modules asked of the system rather than found in a folder (macOS: the Audio Units).
    if (selected.empty())
        for (const auto& module : PluginScannerCoordinator::systemModules())
            candidates.push_back(module);

    PluginScannerCoordinator::Options scanOptions;
    scanOptions.workerExecutable = options.workerExecutable;
    scanOptions.markerDirectory = options.dataDirectory;
    scanOptions.shouldContinue = [this] { return ! stopRequested.load(); };
    scanOptions.log = [this] (const std::string& line)
    {
        if (options.emit != nullptr)
            options.emit ("instrumentHostScanProgress", scanProgressPayload (line, false));
    };

    PluginScannerCoordinator coordinator (scanOptions);
    const auto outcome = coordinator.scanModules (candidates, working, selected.empty()
        ? PluginScannerCoordinator::ScanScope::allFolders : PluginScannerCoordinator::ScanScope::selectedModules);

    {
        const std::scoped_lock lock (catalogLock);
        // A quarantine cleared by hand while the scan ran is on the live catalogue only, and the
        // copy would put it back. It is carried over, unless the scan itself judged the module
        // again (its failures moved on from where they started).
        for (const auto& was : before.allModules())
        {
            if (! was.quarantined) continue;
            const auto* live = catalog->findModule (was.path);
            const auto* scanned = working.findModule (was.path);
            if (live != nullptr && ! live->quarantined
                && scanned != nullptr && scanned->quarantined && scanned->failureCount == was.failureCount)
                working.clearQuarantine (was.path);
        }
        *catalog = working;
        saveCatalog();
    }

    scanBusy.store (false);

    if (options.emit != nullptr)
        options.emit ("instrumentHostScanProgress",
                      scanProgressPayload (std::to_string (candidates.size()) + " candidates: "
                                           + std::to_string (outcome.scanned) + " scanned, "
                                           + std::to_string (outcome.skippedUnchanged) + " unchanged, "
                                           + std::to_string (outcome.skippedQuarantined) + " quarantined, "
                                           + std::to_string (outcome.skippedUnsupported) + " wrong architecture, "
                                           + std::to_string (outcome.failed) + " failed.",
                                           true));
    // No state emit from here: this may be the scan thread, and the rack half of the state
    // payload belongs to the controlling thread. The final {done:true} above tells the UI to
    // ask for state through the normal command path.
}

cv::Value InstrumentHostService::scanProgressPayload (const std::string& line, bool done)
{
    cv::Object obj;
    obj.set ("line", line);
    obj.set ("done", done);
    return cv::Value (std::move (obj));
}

void InstrumentHostService::emitState()
{
    refreshRackMark();
    if (options.emit != nullptr)
        options.emit ("instrumentHostState", buildStatePayload());
}

// For a knob on the keyboard: the whole state asks the plug-ins for the text of every control on
// every page, 0.13 s with Surge XT in a macOS VM, and a turn is a couple of hundred steps. Emitted
// per step, the keyboard's screen, which does not need it, was 22 s behind the hand.
void InstrumentHostService::emitStateSoon()
{
    if (stateEmitPending.exchange (true))
        return;

    const auto lifetime = alive;
    std::function<void()> work = [this, lifetime]
    {
        if (! lifetime->load())
            return;
        stateEmitPending.store (false);
        emitState();
    };
    // Ported: Options::postAfter is the old one-shot timer; without it, post now (as it says).
    if (options.postAfter)  options.postAfter (250, std::move (work));
    else if (options.post)  options.post (std::move (work));
    else                    work();
}

void InstrumentHostService::emitError (const std::string& message)
{
    ++sequenceErrorCount;
    if (options.emit != nullptr)
    {
        cv::Object obj;
        obj.set ("message", message);
        options.emit ("instrumentHostError", cv::Value (std::move (obj)));
    }
}

bool InstrumentHostService::refusedByPluginLimit (int adding)
{
    const auto allowed = entitlements();
    if (loadedPartCount() + adding <= allowed.maxLoadedParts)
        return false;

    if (isPlayer() || cl::hasPro (allowed.edition) || options.emit == nullptr)
    {
        emitError ("The rack has reached its loaded instrument limit.");
        return true;
    }
    ++sequenceErrorCount;
    cv::Object obj;
    obj.set ("maxLoadedParts", allowed.maxLoadedParts);
    options.emit ("instrumentHostPluginLimit", cv::Value (std::move (obj)));
    return true;
}

cv::Value InstrumentHostService::buildStatePayload()
{
    cv::Array instruments;
    cv::Array effectClasses;
    cv::Array modules;

    {
        const std::scoped_lock lock (catalogLock);

        // The plug-in's picture: the vendor's own if it shipped one, else the capture taken
        // the first time somebody opened its editor. Published rather than pathed — the
        // frontend gets a token it can fetch and nothing about where the file is.
        const auto classToVar = [this] (const PluginClassRecord& record)
        {
            cv::Object obj;
            obj.set ("ceId",    record.ceId);
            obj.set ("name",    record.name);
            obj.set ("vendor",  record.vendor);
            obj.set ("version", record.version);
            obj.set ("category", record.category);
            obj.set ("builtIn", builtin::findEffect (record.ceId) != nullptr);
            if (const auto token = PluginSnapshotRegistry::instance()
                                     .publish (record.ceId, artworkFor (record));
                ! token.empty())
            {
                // Absolute, at the resource provider's own root. A relative route resolved
                // against wherever the page came from: fine from the embedded bundle, but a dev
                // build's page comes from Vite, which answered with index.html, and every tile
                // showed its initials although the pictures were on disk and published. The
                // provider root is intercepted whichever origin loaded the page.
                obj.set ("snapshotUrl", PluginSnapshotRegistry::routeUrl (token));
                // Which of the three is showing, so the UI can offer "use its own picture
                // again" only where there is one to go back to.
                obj.set ("artworkSource", artworkSourceFor (record));
            }
            return cv::Value (std::move (obj));
        };

        for (const auto& record : catalog->instrumentClasses())
            instruments.push_back (classToVar (record));

        for (const auto& record : builtin::effectsModule().classes)
            effectClasses.push_back (classToVar (record));
        for (const auto& record : catalog->effectClasses())
            effectClasses.push_back (classToVar (record));

        for (const auto& module : catalog->allModules())
        {
            // The browser projection lists instruments only, so the module row must say how
            // many of its classes qualify — "3 candidates scanned, nothing shown" is
            // undiagnosable without this number in the UI.
            int numInstruments = 0;
            for (const auto& record : module.classes)
                if (record.isInstrument)
                    ++numInstruments;

            cv::Object obj;
            obj.set ("path",              module.path);
            obj.set ("quarantined",       module.quarantined);
            obj.set ("missing",           module.missing);
            obj.set ("failureCount",      module.failureCount);
            obj.set ("lastFailureReason", module.lastFailureReason);
            // What the module says it is, and — when it is not on offer — the one sentence
            // saying why. A module absent from the browser with nothing anywhere explaining
            // its absence is the support question nobody can answer.
            cv::Array architectures;
            for (const auto& arch : module.architectures)
                architectures.push_back (arch);
            obj.set ("architectures",      std::move (architectures));
            obj.set ("unavailableReason",  module.unavailableReason());
            obj.set ("numClasses",        (int) module.classes.size());
            obj.set ("numInstruments",    numInstruments);
            modules.push_back (cv::Value (std::move (obj)));
        }
    }

    const auto& performance = rack->getPerformance();

    const auto modulationBaseFor = [&performance] (const std::string& targetId,
                                                   const std::string& parameterId,
                                                   float fallback)
    {
        for (const auto& route : performance.modulationRoutes)
            if (route.targetId == targetId && route.parameterId == parameterId)
                return route.baseValue;
        return fallback;
    };

    std::vector<std::string> floatingOnly;
    const auto noteEditor = [&floatingOnly] (const std::string& id, cr::Processor* processor)
    {
        if (auto* proxy = dynamic_cast<IsolatedPluginProxy*> (processor); proxy && proxy->floatingEditorOnly())
            floatingOnly.push_back (id);
    };
    const auto effectsProjection = [this, &noteEditor] (const std::vector<EffectSlot>& chain)
    {
        cv::Array out;
        for (const auto& slot : chain)
        {
            cv::Object e;
            e.set ("effectId",     slot.effectId);
            e.set ("pluginCeId",   slot.pluginCeId);
            e.set ("pluginName",   slot.pluginName);
            e.set ("pluginVendor", slot.pluginVendor);
            e.set ("builtIn",      builtin::findEffect (slot.pluginCeId) != nullptr);
            e.set ("failSilent", slot.failSilent);
            e.set ("laneB", slot.laneB);
            e.set ("mix", (double) slot.mix);
            e.set ("bypassed",     slot.bypassed);
            noteEditor (slot.effectId, rack->getEffect (slot.effectId));
            e.set ("hasProcessor", rack->effectHasProcessor (slot.effectId));
            e.set ("unresolved",   ! slot.pluginCeId.empty()
                                     && ! rack->effectHasProcessor (slot.effectId));
            out.push_back (cv::Value (std::move (e)));
        }
        return out;
    };

    cv::Array parts;
    for (const auto& part : performance.parts)
    {
        cv::Object obj;
        noteEditor (part.partId, rack->getInstrument (part.partId));
        obj.set ("effects", effectsProjection (part.effects));
        obj.set ("partId",        part.partId);
        obj.set ("pluginCeId",    part.pluginCeId);
        if(part.pluginCeId==OneShotSampler::classId)
            if(auto* sampler=dynamic_cast<OneShotSampler*>(rack->getInstrument(part.partId)))
            {
                obj.set("samplePads",sampler->settings());
                std::vector<std::string> kits;
                std::error_code error;
                for (fs::directory_iterator it (options.dataDirectory / "Sample kits", error), end; ! error && it != end; it.increment (error))
                    if (it->is_regular_file (error) && txt::equalsIgnoreCase (pathText (it->path().extension()), ".json"))
                        kits.push_back (pathText (it->path().stem()));
                std::sort (kits.begin(), kits.end(), [] (const std::string& a, const std::string& b)
                           { return txt::compareIgnoreCase (a, b) < 0; });
                obj.set("sampleKits",stringListValue(kits));
            }
        obj.set ("pluginName",    part.pluginName);
        obj.set ("pluginVendor",  part.pluginVendor);
        loadParameterFavourites();
        cv::Array pinnedControls;
        const auto registry = partParameters.find(part.partId);
        const auto favourites = parameterFavourites.find(part.pluginCeId);
        if (registry != partParameters.end() && favourites != parameterFavourites.end())
            for (const auto& id : favourites->second)
                if (const auto* d = registry->second.inventory->find(id))
                {
                    cv::Object pin;
                    pin.set("id",d->definitionId);
                    pin.set("name",d->name);
                    pin.set("defaultValue",(double) d->defaultValue);
                    const auto v = registry->second.lastKnownValues.find(d->definitionId);
                    pin.set("value",(double) (v==registry->second.lastKnownValues.end()?d->defaultValue:v->second));
                    pinnedControls.push_back(cv::Value(std::move(pin)));
                }
        obj.set("pinnedControls",std::move(pinnedControls));
        obj.set ("destinationBusId", part.destinationBusId);
        obj.set ("presetRecordId", part.lastPresetRecordId);
        if (const auto* preset = library->find (part.lastPresetRecordId); preset != nullptr
            && preset->sonic.measured && ! preset->sonic.silent && preset->sonic.peak > 0)
            obj.set ("measuredPeak", (double) preset->sonic.peak);
        obj.set ("presetName",     part.lastPresetName);
        // Like gain and pan: the position the player set, not whatever a cable is doing
        // to it this instant.
        obj.set ("morph",          morphProjection (part,
                                       modulationBaseFor (part.partId, "@morph",
                                                          part.morphAmount)));
        obj.set ("hasInstrument", rack->partHasInstrument (part.partId));
        obj.set ("unresolved",    ! part.pluginCeId.empty()
                                    && ! rack->partHasInstrument (part.partId));
        obj.set ("channel",       part.midi.channel);
        obj.set ("keyLow",        part.midi.keyLow);
        obj.set ("keyHigh",       part.midi.keyHigh);
        obj.set ("velocityLow",   part.midi.velocityLow);
        obj.set ("velocityHigh",  part.midi.velocityHigh);
        obj.set ("transpose",     part.midi.transpose);
        obj.set ("enabled",       part.enabled);
        obj.set ("mute",          part.mute);
        obj.set ("duckSourcePartId", part.duckSourcePartId);
        obj.set ("duckDepthDb", (double) part.duckDepthDb);
        obj.set ("insertBlend", (double) part.insertBlend);
        obj.set ("solo",          part.solo);
        obj.set ("volume",        (double) (modulationBaseFor (part.partId, "@gain",
                                                               part.volume * 0.5f) * 2.0f));
        obj.set ("pan",           (double) (modulationBaseFor (part.partId, "@pan",
                                                               (part.pan + 1.0f) * 0.5f) * 2.0f - 1.0f));

        cv::Array sends;
        for (const auto& send : part.sends)
        {
            cv::Object s;
            s.set ("preFader", send.preFader);
            s.set ("pan", (double) send.pan);
            s.set ("returnId", send.returnId);
            s.set ("level",    (double) (modulationBaseFor (part.partId,
                                                            "@send:" + send.returnId,
                                                            send.level * 0.5f) * 2.0f));
            sends.push_back (cv::Value (std::move (s)));
        }
        obj.set ("sends", std::move (sends));

        cv::Array extraOuts;
        for (const auto& extra : part.extraOuts)
        {
            cv::Object o;
            o.set ("pairIndex", extra.pairIndex);
            o.set ("gain",      (double) extra.gain);
            o.set("pan",(double) extra.pan);o.set("sendLevel",(double) extra.sendLevel);
            o.set("sendReturn",extra.sendReturn);o.set("label",extra.label);
            extraOuts.push_back (cv::Value (std::move (o)));
        }
        obj.set ("extraOuts", std::move (extraOuts));
        obj.set ("outputChannels", rack->instrumentOutputChannels (part.partId));
        obj.set ("outputPair",     part.outputPair);

        obj.set ("midiSourcePartId", part.midiSourcePartId);
        obj.set ("microtuningEnabled", part.microtuningEnabled);
        if (const auto tuningError = microtuningErrors.find (part.partId);
            tuningError != microtuningErrors.end())
            obj.set ("microtuningError", tuningError->second);
        else
            obj.set ("microtuningError", std::string());
        obj.set ("liveInput", part.liveInput);
        if (part.liveInput)
        {
            obj.set ("inputConnection", part.inputConnection);
            obj.set ("audioReturnChannel", part.audioReturnChannel);
            obj.set ("audioReturnStereo", part.audioReturnStereo);
            obj.set ("inputTrimDb", (double) part.inputTrimDb);
            obj.set ("channelStrip", part.channelStrip.toVar());
        }
        obj.set ("hardware", part.hardware);
        if (! part.hardware && ! part.liveInput)
        {
            // The plug-in's own MIDI output: the port named, the port open, and why not.
            obj.set ("producesMidi", rack->instrumentProducesMidi (part.partId));
            obj.set ("pluginMidiOutputId", part.pluginMidiOutputId);
            obj.set ("pluginMidiOutputName", part.pluginMidiOutputName);
            const auto open = resolvedPluginOutputs.find (part.partId);
            obj.set ("activePluginMidiOutputId", open == resolvedPluginOutputs.end() ? std::string{} : open->second);
            const auto error = pluginMidiErrors.find (part.partId);
            obj.set ("pluginMidiOutError", error == pluginMidiErrors.end() ? std::string{} : error->second);
        }
        if (part.hardware)
        {
            const auto mapped = resolvedHardwareOutputs.find (part.partId);
            obj.set ("midiConnection",part.midiConnection);
            obj.set ("activeMidiOutputId", mapped == resolvedHardwareOutputs.end() ? std::string{} : mapped->second);
            obj.set ("midiOutputId",       part.midiOutputId);
            obj.set ("midiOutputName",     part.midiOutputName);
            obj.set ("midiOutChannel",     part.midiOutChannel);
            obj.set ("inputConnection", part.inputConnection);
            obj.set ("audioReturnChannel", part.audioReturnChannel);
            obj.set ("audioReturnStereo",  part.audioReturnStereo);
            obj.set ("programBank",        part.programBank);
            obj.set ("programNumber",      part.programNumber);
            obj.set ("panelName", part.panelName);
            cv::Array reads;
            if (auto* profile = pageProfile (part.partId))
                for (const auto& dump : profile->engine.dumpDefinitionIds())
                    reads.push_back (dump);
            obj.set ("readableDumps", std::move (reads));
            if (profileRead.part == part.partId) obj.set ("profileReadStatus", profileRead.status);
            obj.set ("panelProfileName", part.panelProfileName);
            obj.set ("deviceProfileId",    part.deviceProfileId);
            const auto errorIt = hardwareMidiErrors.find (part.partId);
            obj.set ("midiOutError", errorIt != hardwareMidiErrors.end()
                                       ? errorIt->second : std::string());

            // The patch itself never crosses the bridge. It is opaque manufacturer bytes
            // the WebView has no use for and every reason not to carry — a bank dump is
            // megabytes, and it would ride along on every state push. Its name and size are
            // what a person needs to see; "there is one" is what the buttons need to know.
            obj.set ("hardwarePatchName",  part.hardwarePatchName);
            obj.set ("hardwarePatchBytes", (int) ((part.hardwarePatchBase64.size() / 4) * 3));
            obj.set ("hardwareRestore",    part.hardwareRestore);
            // What the part asked for, and what that comes to on this port: "auto" on a port
            // called AMYboard is the AMYboard's handshake, on anything else no handshake.
            obj.set ("hardwareHandshake",  part.hardwareHandshake.toVar());
            obj.set ("hardwareHandshakeResolved",
                     handshake::resolve (part.hardwareHandshake, part.midiOutputName).toVar());
            // What this synth's library patches are filed under, so the UI can offer the
            // right ones to compare with and to walk — the same target saveUserPreset writes.
            obj.set ("hardwarePatchTarget", hardwarePatchTarget (part));
        }

        // What this part's own plug-ins cost. Shown because it names the thing to blame:
        // the graph compensates for it, so the part is not out of time, it is simply the
        // reason everything else is waiting.
        obj.set ("latencyMs", rack->partLatencySamples (part.partId)
                                / rack->getSampleRate() * 1000.0);
        obj.set ("arp",    perf::arpToVar (part.arp));
        obj.set ("midiFx", perf::midiFxToVar (part.midiFx));
        obj.set ("keyRoot", part.keyRoot);
        obj.set ("keyScale", part.keyScale);
        {
            // The chain the UI actually edits. The legacy blocks above stay in the payload
            // because the part-level controls still read them — they are the first slot of
            // each family, projected where every existing panel already looks.
            cv::Array midiChain;
            for (const auto& slot : part.midiChain)
                midiChain.push_back (perf::midiSlotToVar (slot));
            obj.set ("midiChain", std::move (midiChain));
        }
        parts.push_back (cv::Value (std::move (obj)));
    }

    cv::Array pages;
    for (const auto& page : performance.pages)
    {
        cv::Array slots;
        const auto liveSlots = surfaceSlots (page.pageId);
        for (int slotIndex = 0; slotIndex < (int) page.slots.size(); ++slotIndex)
        {
            const auto& slot = page.slots[(size_t) slotIndex];
            const auto& b = slot.binding;
            const auto resolved = bindingResolves (b);
            // Resolved live so a rename inside the plug-in shows through; the raw id for an
            // unresolved binding is exactly the diagnostic the repair needs.
            const auto displayName = slotDisplayName (b, resolved);
            const bool live = slotIndex < (int) liveSlots.size();

            cv::Object s;
            s.set ("slotId",      slot.slotId);
            s.set ("assigned",    ! b.isEmpty());
            s.set ("partId",      b.partId);
            s.set ("parameterId", b.parameterId);
            s.set ("label",       b.label);
            if (live) s.set("shortLabel",liveSlots[(size_t) slotIndex].shortLabel);
            s.set ("displayName", b.isEmpty() ? std::string() : displayName);
            s.set ("partName",    targetDisplayName (b.partId));
            s.set ("rangeMin",    (double) b.rangeMin);
            s.set ("rangeMax",    (double) b.rangeMax);
            s.set ("inverted",    b.inverted);
            s.set ("bipolar",     b.bipolar);
            s.set ("resolved",    resolved);
            s.set ("midiCc",      slot.midiCc);
            s.set ("midiChannel", slot.midiChannel);
            s.set ("midiNote",    slot.midiNote);
            s.set ("midiPickup",  slot.midiPickup);
            s.set ("midiRelative", slot.midiRelative);
            s.set ("midiRelativeFormat", slot.midiRelativeFormat);
            int pickupDirection = 0;
            if (auto it = midiPickups.find ({ page.pageId, slot.slotId });
                it != midiPickups.end() && it->second.matches (slot) && resolved && live)
                pickupDirection = it->second.pickup.direction (controlBindingPosition (b));
            s.set ("pickupDirection", pickupDirection);
            s.set ("kind",        slot.kind);
            s.set ("index",       slot.index);
            s.set ("toggle",      b.toggle);
            s.set ("steps",       b.steps);
            s.set ("latched",     slot.latched);
            s.set ("commandSteps", slot.commandSteps);
            s.set ("layer",       slot.layer);
            s.set ("colour",      slot.colour);
            if (live)
            {
                const auto& liveSlot = liveSlots[(size_t) slotIndex];
                s.set ("value",     (double) liveSlot.position);
                s.set ("valueText", liveSlot.valueText);
            }
            else
            {
                s.set ("value",     0.0);
                s.set ("valueText", std::string());
            }
            slots.push_back (cv::Value (std::move (s)));
        }

        cv::Object pg;
        pg.set ("pageId", page.pageId);
        pg.set ("name",   page.name);
        pg.set ("generated", page.generated);
        pg.set ("fromTouches", page.fromTouches);
        pg.set ("generatedForPartId",page.generatedForPartId);
        std::vector<std::string> uses;
        for(const auto& song:performance.setlist.items)
            if(song.pageId==page.pageId) uses.push_back("Song · "+song.name);
        for(const auto& scene:performance.scenes)
            if(scene.pageId==page.pageId) uses.push_back("Scene · "+scene.name);
        pg.set("usedBy",stringListValue(uses));
        if(page.panelLayout.isObject())
        {
            pg.set("layoutName",prop(page.panelLayout,"name"));
            pg.set("layoutControls",prop(page.panelLayout,"exportParameters"));
            pg.set("layoutBindings",page.panelBindings);
        }
        pg.set ("envelopeLayout", page.envelopeLayout);
        // Ported: the model carries the layout as saved (a cv::Value), so it goes out as it is.
        if (const auto* widgets = arrayOf (page.screenLayout); widgets != nullptr && ! widgets->empty())
            pg.set ("screenLayout", page.screenLayout);
        pg.set ("presetRecordId", page.presetRecordId);
        pg.set ("presetName", page.presetName);
        pg.set ("slots",  std::move (slots));
        // Every pad with more than one layer, and the one it is playing. A pad that is not
        // listed has a single layer — the drawing's default, as it is the model's.
        cv::Array padLayers;
        for (const auto& [padIndex, layers] : page.padLayers)
        {
            cv::Object l;
            l.set ("index",  padIndex);
            l.set ("count",  layers.count);
            l.set ("active", layers.active);
            padLayers.push_back (cv::Value (std::move (l)));
        }
        pg.set ("padLayers", std::move (padLayers));
        cv::Object faderLayers;
        faderLayers.set ("count",  page.faderLayers.count);
        faderLayers.set ("active", page.faderLayers.active);
        pg.set ("faderLayers", cv::Value (std::move (faderLayers)));
        pages.push_back (cv::Value (std::move (pg)));
    }

    cv::Array macros;
    for (const auto& macro : performance.macros)
    {
        cv::Array targets;
        for (const auto& target : macro.targets)
        {
            cv::Object t;
            t.set ("targetId",    target.partId);
            t.set ("parameterId", target.parameterId);
            t.set ("targetName",  targetDisplayName (target.partId));
            t.set ("displayName", slotDisplayName (target, bindingResolves (target)));
            t.set ("rangeMin",    (double) target.rangeMin);
            t.set ("rangeMax",    (double) target.rangeMax);
            t.set ("inverted",    target.inverted);
            t.set ("resolved",    bindingResolves (target));
            targets.push_back (cv::Value (std::move (t)));
        }

        cv::Object m;
        m.set ("macroId", macro.macroId);
        m.set ("name",    macro.name);
        m.set ("value",   (double) macro.value);
        m.set ("targets", std::move (targets));
        macros.push_back (cv::Value (std::move (m)));
    }

    cv::Array modulationRoutes;
    for (const auto& route : performance.modulationRoutes)
    {
        ControlBinding address;
        address.partId = route.targetId;
        address.pluginCeId = route.targetCeId;
        address.parameterId = route.parameterId;
        const auto resolved = modulationRouteResolves (route);

        cv::Object r;
        r.set ("routeId",       route.routeId);
        r.set ("sourceType",    route.sourceType);
        r.set ("sourceId",      route.sourceId);
        r.set ("sourceChannel", route.sourceChannel);
        r.set ("sourceNumber",  route.sourceNumber);
        r.set ("sourceValue",   (double) modulationSourceValue (route));
        r.set ("targetId",      route.targetId);
        r.set ("parameterId",   route.parameterId);
        r.set ("targetName",    targetDisplayName (route.targetId));
        r.set ("displayName",   slotDisplayName (address, resolved));
        r.set ("amount",        (double) route.amount);
        r.set ("baseValue",     (double) route.baseValue);
        r.set ("enabled",       route.enabled);
        r.set ("resolved",      resolved);
        modulationRoutes.push_back (cv::Value (std::move (r)));
    }

    cv::Array midiLfos;
    for (const auto& lfo : performance.midiLfos)
    {
        const auto runtime = midiLfoRuntimes.find (lfo.lfoId);
        cv::Array outputs;
        for (const auto& output : lfo.outputs)
        {
            const auto* target = performance.findPart (output.targetPartId);
            cv::Object o;
            o.set ("outputId",      output.outputId);
            o.set ("type",          output.type);
            o.set ("targetPartId",  output.targetPartId);
            o.set ("targetName",    targetDisplayName (output.targetPartId));
            o.set ("channel",       output.channel);
            o.set ("number",        output.number);
            o.set ("sysexTemplate", output.sysexTemplate);
            o.set ("enabled",       output.enabled);
            o.set ("resolved",      target != nullptr && target->hardware);
            outputs.push_back (cv::Value (std::move (o)));
        }

        cv::Object l;
        l.set ("lfoId",       lfo.lfoId);
        l.set ("name",        lfo.name);
        l.set ("shape",       lfo.shape);
        l.set ("enabled",     lfo.enabled);
        l.set ("sync",        lfo.sync);
        l.set ("rateHz",      (double) lfo.rateHz);
        l.set ("syncBeats",   (double) lfo.syncBeats);
        l.set ("phaseOffset", (double) lfo.phaseOffset);
        l.set ("minimum",     (double) lfo.minimum);
        l.set ("maximum",     (double) lfo.maximum);
        l.set ("phase",       runtime != midiLfoRuntimes.end() ? (double) runtime->second.phase : 0.0);
        l.set ("value",       runtime != midiLfoRuntimes.end() ? (double) runtime->second.value : 0.0);
        l.set ("outputs",     std::move (outputs));
        midiLfos.push_back (cv::Value (std::move (l)));
    }

    cv::Array envelopes;
    for (const auto& envelope : performance.envelopes)
    {
        const auto runtime = envelopeRuntimes.find (envelope.envelopeId);
        const bool running = runtime != envelopeRuntimes.end();
        cv::Object e;
        e.set ("envelopeId",    envelope.envelopeId);
        e.set ("name",          envelope.name);
        e.set ("enabled",       envelope.enabled);
        e.set ("channel",       envelope.channel);
        e.set ("noteLow",       envelope.noteLow);
        e.set ("noteHigh",      envelope.noteHigh);
        e.set ("retrigger",     envelope.retrigger);
        e.set ("attackMs",      (double) envelope.attackMs);
        e.set ("decayMs",       (double) envelope.decayMs);
        e.set ("sustain",       (double) envelope.sustain);
        e.set ("releaseMs",     (double) envelope.releaseMs);
        e.set ("curve",         (double) envelope.curve);
        e.set ("velocityAmount", (double) envelope.velocityAmount);
        e.set ("stage",         running ? std::string (envelopeStageName (runtime->second.stage)) : std::string ("idle"));
        e.set ("stageProgress", running ? (double) runtime->second.progress : 0.0);
        e.set ("value",         running ? (double) runtime->second.value : 0.0);
        e.set ("gate",          running && ! runtime->second.heldNotes.empty());
        envelopes.push_back (cv::Value (std::move (e)));
    }

    cv::Array msegs;
    for (const auto& mseg : performance.msegs)
    {
        const auto runtime = msegRuntimes.find (mseg.msegId);
        cv::Array points;
        for (const auto& point : mseg.points)
        {
            cv::Object p;
            p.set ("pointId",  point.pointId);
            p.set ("position", (double) point.position);
            p.set ("value",    (double) point.value);
            p.set ("curve",    (double) point.curve);
            points.push_back (cv::Value (std::move (p)));
        }
        cv::Object m;
        m.set ("msegId",      mseg.msegId);
        m.set ("name",        mseg.name);
        m.set ("enabled",     mseg.enabled);
        m.set ("sync",        mseg.sync);
        m.set ("rateHz",      (double) mseg.rateHz);
        m.set ("syncBeats",   (double) mseg.syncBeats);
        m.set ("phaseOffset", (double) mseg.phaseOffset);
        m.set ("phase",       runtime != msegRuntimes.end() ? (double) runtime->second.phase : 0.0);
        m.set ("value",       runtime != msegRuntimes.end() ? (double) runtime->second.value : 0.0);
        m.set ("points",      std::move (points));
        msegs.push_back (cv::Value (std::move (m)));
    }

    cv::Array randomModulators;
    for (const auto& random : performance.randomModulators)
    {
        const auto runtime = randomModulatorRuntimes.find (random.randomId);
        const bool running = runtime != randomModulatorRuntimes.end();
        cv::Object r;
        r.set ("randomId",    random.randomId);
        r.set ("name",        random.name);
        r.set ("mode",        random.mode);
        r.set ("enabled",     random.enabled);
        r.set ("sync",        random.sync);
        r.set ("rateHz",      (double) random.rateHz);
        r.set ("syncBeats",   (double) random.syncBeats);
        r.set ("seed",        random.seed);
        r.set ("probability", (double) random.probability);
        r.set ("smoothing",   (double) random.smoothing);
        r.set ("stepSize",    (double) random.stepSize);
        r.set ("chaos",       (double) random.chaos);
        r.set ("minimum",     (double) random.minimum);
        r.set ("maximum",     (double) random.maximum);
        r.set ("phase",       running ? (double) runtime->second.phase : 0.0);
        r.set ("value",       running ? (double) runtime->second.value : 0.0);
        r.set ("step",        int64Value (running ? (long long) runtime->second.step : -1));
        randomModulators.push_back (cv::Value (std::move (r)));
    }

    cv::Array layerGroups;
    for (const auto& group : performance.layerGroups)
    {
        cv::Array members;
        for (const auto& member : group.members)
        {
            const auto* part = performance.findPart (member.partId);
            cv::Object m;
            m.set ("partId",    member.partId);
            m.set ("partName",  part == nullptr ? std::string ("Missing part")
                                   : ! part->pluginName.empty() ? part->pluginName
                                   : ! part->midiOutputName.empty() ? part->midiOutputName
                                                                     : std::string ("Empty part"));
            m.set ("minimum",   (double) member.minimum);
            m.set ("maximum",   (double) member.maximum);
            m.set ("crossfade", (double) member.crossfade);
            m.set ("resolved",  part != nullptr && part->midiSourcePartId.empty());
            members.push_back (cv::Value (std::move (m)));
        }

        cv::Object g;
        g.set ("layerGroupId", group.layerGroupId);
        g.set ("name",         group.name);
        g.set ("enabled",      group.enabled);
        g.set ("allocation",   group.allocation);
        g.set ("source",       group.source);
        g.set ("controller",   group.controller);
        g.set ("macroId",      group.macroId);
        g.set ("members",      std::move (members));
        layerGroups.push_back (cv::Value (std::move (g)));
    }

    cv::Array buses;
    for (const auto& bus : performance.buses)
    {
        cv::Object b;
        b.set ("mute",bus.mute);
        b.set ("solo",bus.solo);
        b.set ("busId",            bus.busId);
        b.set ("name",             bus.name);
        b.set ("level",            (double) bus.level);
        b.set ("destinationBusId", bus.destinationBusId);
        b.set ("effects",          effectsProjection (bus.effects));
        // What this bus adds on the way out, its own destination included. Compensated by
        // the graph, shown here because it is still what the bus costs the rig.
        b.set ("latencyMs", rack->busLatencySamples (bus.busId)
                              / rack->getSampleRate() * 1000.0);
        buses.push_back (cv::Value (std::move (b)));
    }

    cv::Array returns;
    for (const auto& chain : performance.returns)
    {
        cv::Object r;
        r.set ("mute",chain.mute);
        r.set ("solo",chain.solo);
        r.set ("returnId", chain.returnId);
        r.set ("name",     chain.name);
        r.set ("level",    (double) chain.level);
        r.set ("outputPair", chain.outputPair);
        r.set ("effects",  effectsProjection (chain.effects));
        returns.push_back (cv::Value (std::move (r)));
    }

    cv::Object rackObj;
    rackObj.set ("performanceId", performance.performanceId);
    rackObj.set ("focusedPartId", performance.focusedPartId);
    rackObj.set ("name", performance.name);
    rackObj.set ("recordId", performance.rackRecordId);
    rackObj.set ("changed", rackChanged);
    rackObj.set ("parts", std::move (parts));
    rackObj.set("shortcutBanks",performance.bankState());
    rackObj.set ("controllerNavigation", performance.controllerNavigation);
    rackObj.set ("masterEq", performance.masterEq.toVar());
    rackObj.set ("masterEffects", effectsProjection (performance.masterEffects));
    rackObj.set ("returns", std::move (returns));
    rackObj.set ("buses", std::move (buses));
    rackObj.set ("macros", std::move (macros));
    rackObj.set ("midiLfos", std::move (midiLfos));
    rackObj.set ("envelopes", std::move (envelopes));
    rackObj.set ("msegs", std::move (msegs));
    rackObj.set ("randomModulators", std::move (randomModulators));
    rackObj.set ("layerGroups", std::move (layerGroups));
    rackObj.set ("modulationRoutes", std::move (modulationRoutes));
    rackObj.set ("pages", std::move (pages));
    {
        const auto& audition = performance.presetAudition;
        cv::Object a;
        a.set ("enabled",      audition.enabled);
        a.set ("phrase",       audition.phrase);
        a.set ("rootNote",     audition.rootNote);
        a.set ("velocity",     audition.velocity);
        a.set ("noteLengthMs", audition.noteLengthMs);
        a.set ("gapMs",        audition.gapMs);
        a.set ("playing",      presetAuditionPlaying);
        rackObj.set ("presetAudition", cv::Value (std::move (a)));
    }
    {
        cv::Object comparison;
        comparison.set ("active", soundComparison.active);
        comparison.set ("partId", soundComparison.partId);
        comparison.set ("index", soundComparison.index);
        comparison.set ("count", (int) soundComparison.recordIds.size());
        comparison.set ("originalName",
                        ! soundComparison.originalPresetName.empty()
                          ? soundComparison.originalPresetName
                          : std::string ("Original sound"));
        comparison.set ("originalRecordId",
                        soundComparison.originalPresetRecordId);
        cv::Array comparisonRecordIds;
        for (const auto& id : soundComparison.recordIds)
            comparisonRecordIds.push_back (id);
        comparison.set ("recordIds", std::move (comparisonRecordIds));
        std::string recordId, name;
        if (soundComparison.active
            && isPositiveAndBelow (soundComparison.index,
                                   soundComparison.recordIds.size()))
        {
            recordId = soundComparison.recordIds[(size_t) soundComparison.index];
            if (const auto* record = library->find (recordId))
                name = record->name;
        }
        comparison.set ("recordId", recordId);
        comparison.set ("name", name);
        rackObj.set ("soundComparison", cv::Value (std::move (comparison)));
    }
    {
        const auto& tuning = performance.microtuning;
        cv::Object t;
        t.set ("enabled",            tuning.enabled);
        t.set ("name",               tuning.name);
        t.set ("sourceName",         tuning.sourceName);
        t.set ("rootMidiNote",       tuning.rootMidiNote);
        t.set ("referenceMidiNote",  tuning.referenceMidiNote);
        t.set ("referenceFrequency", (double) tuning.referenceFrequency);
        t.set ("mtsDeviceId",        tuning.mtsDeviceId);
        t.set ("mtsProgram",         tuning.mtsProgram);
        t.set ("degreeCount",        std::max (0, (int) tuning.degreesCents.size() - 1));
        t.set ("periodCents",        tuning.hasUsableScale()
                                       ? (double) tuning.degreesCents.back() : 0.0);
        cv::Array degrees;
        for (const auto cents : tuning.degreesCents)
            degrees.push_back ((double) cents);
        t.set ("degreesCents", std::move (degrees));
        rackObj.set ("microtuning", cv::Value (std::move (t)));
    }
    {
        cv::Array canvasPositions;
        for (const auto& position : performance.canvasPositions)
        {
            cv::Object c;
            c.set ("nodeId", position.nodeId);
            c.set ("x",      (double) position.x);
            c.set ("y",      (double) position.y);
            canvasPositions.push_back (cv::Value (std::move (c)));
        }
        rackObj.set ("canvasPositions", std::move (canvasPositions));
    }
    rackObj.set ("masterLatencyMs", rack->masterLatencySamples()
                                      / rack->getSampleRate() * 1000.0);

    cv::Object audio;
    // Ported: the open device is audioDevice now (deviceManager is the system that lists them).
    auto* device = audioDevice.get();
    audio.set ("enabled",    options.enableAudio);
    audio.set ("running",    audioRunning && !waitingForInterface && device != nullptr);
    audio.set ("deviceName", device != nullptr ? (! device->setup().outputName.empty() ? device->setup().outputName
                                                                                        : device->setup().inputName)
                                               : std::string());
    audio.set ("sampleRate", device != nullptr ? device->info().sampleRate : 0.0);
    audio.set ("bufferSize", device != nullptr ? device->info().bufferSize : 0);
    audio.set ("inputChannels", device != nullptr ? (int) device->info().activeInputs.size() : 0);
    // §18.7.11's resource visibility, in the simplest honest form the device layer offers:
    // whole-engine DSP load and the xrun count. Zeros while audio is off.
    // The rack player measures its own blocks (playerLoad).
    audio.set ("cpu",   audioRunning && device != nullptr && player != nullptr ? playerLoad (*player) : 0.0);
    audio.set ("waitingForInterface",waitingForInterface);
    audio.set ("expectedDevice",expectedAudioSetup->outputName);
    audio.set ("xruns", audioRunning && device != nullptr ? device->xruns() : 0);

    cv::Object root;
    root.set ("instruments", std::move (instruments));
    root.set ("effectClasses", std::move (effectClasses));
    root.set ("modules", std::move (modules));
    root.set ("scanPaths", stringListValue (userScanPaths));
    root.set ("performance", performancePayload());
    root.set ("soundcheck", soundcheckPayload());
    root.set ("surfacePages", surfacePagesVar());
    // Which program the page is drawing: the editor, or a player (installed as one, or the
    // editor trying its show as one). The page hides what a player lacks; the refusal above is
    // what makes it true.
    root.set ("player", isPlayer());
    root.set ("playerInstalled", options.player);
    root.set ("shows", showsPayload());
    root.set ("saved", savedPayload());
    root.set ("players", playersPayload());
    root.set ("creator", creatorPayload());
    root.set ("product", productPayload());
    root.set ("reliability", reliabilityPayload());
    root.set ("licence", licencePayload());
    root.set ("sequenceCapturing", sequenceCapturing);
    root.set ("sequenceCapture", cv::Array (sequenceCapture.begin(), sequenceCapture.end()));
    root.set ("stageLocked", stageLocked);
    cv::Object history;
    const auto blockedHistory = historyBlockedReason();
    history.set ("blockedReason", blockedHistory);
    history.set ("canUndo", blockedHistory.empty() && ! editHistory.undo.empty());
    history.set ("canRedo", blockedHistory.empty() && ! editHistory.redo.empty());
    history.set ("undoLabel", editHistory.undo.empty() ? std::string() : editHistory.undo.back().label);
    history.set ("redoLabel", editHistory.redo.empty() ? std::string() : editHistory.redo.back().label);
    for (bool redo : {false,true})
    {
        cv::Array labels;
        const auto& entries=redo ? editHistory.redo : editHistory.undo;
        for(auto it=entries.rbegin();it!=entries.rend();++it) labels.push_back(it->label);
        history.set(redo ? "redoSteps" : "undoSteps",std::move(labels));
    }
    root.set ("editHistory", cv::Value (std::move (history)));
    if (!rangeCapture.binding->isEmpty())
    {
        cv::Object capture;
        capture.set("name",rangeCapture.name);
        if (rangeCapture.bottom) capture.set("bottom",(double) *rangeCapture.bottom);
        root.set("rangeCapture",cv::Value(std::move(capture)));
    }
    root.set("pageCopyReview",pageCopyReview);
    if (!swapReviews.empty()) root.set("swapReview",swapReviews.begin()->second.view);
    root.set("macroLearning",macroLearning);
    cv::Array learned;
    for (const auto& address : macroLearnMoved)
    {
        const auto& [target, parameter] = address;
        const auto& movement = macroLearnValues.at(address);
        cv::Object row;
        row.set("targetId",target);
        row.set("parameterId",parameter);
        std::string name = parameter;
        if (isVirtualParameterId(parameter)) name = virtualParameterName(target,parameter);
        else if (auto it = partParameters.find(target); it != partParameters.end())
            if (const auto* d = it->second.inventory->find(parameter)) name = d->name;
        row.set("name",name);
        row.set("from",(double) movement.start);
        row.set("to",(double) movement.last);
        learned.push_back(cv::Value(std::move(row)));
    }
    root.set("macroLearnRows",std::move(learned));
    root.set ("hasSoundMark", rack->hasPartSoundMark(rack->getPerformance().focusedPartId));
    root.set ("heldSoundPart", heldSoundPart);
    root.set ("heldSoundDifferences", cv::Array (heldSoundDifferences.begin(), heldSoundDifferences.end()));
    cv::Array folderNotices;
    {
        const std::scoped_lock lock(catalogLock);
        for (const auto& path : noticedModules)
        {
            auto label = pathText (cb::pathFromUtf8 (path).stem());
            if (const auto* known = catalog->findModule(path); known && !known->classes.empty())
            {
                const auto& previous = known->classes.front();
                label += " (replaces " + txt::trim (previous.name + " " + previous.version) + ")";
            }
            folderNotices.push_back(label);
        }
    }
    root.set("noticedModules", std::move(folderNotices));
    cv::Array discovered;
    if (!stageLocked && !isPlayer())
        for (const auto& [output, offer] : discovery->offers)
        {
            cv::Object row;
            row.set("output",output);
            row.set("name",offer.model);
            row.set("port",offer.name);
            row.set("channel",offer.channel);
            discovered.push_back(cv::Value(std::move(row)));
        }
    root.set("discoveredHardware",std::move(discovered));
    root.set("tabletRemoteUrl",tablet->url());
    root.set("bandStandby",spareMuted->load());
    root.set("bandLeader",bandFollower->leader());
    root.set("bandStatus",bandStatus);
    root.set ("scanning", scanBusy.load());
    root.set ("editorOpenPartIds", stringListValue (editorTargetIds));
    // Kept for older front ends: the most recently opened card was the only value they knew.
    root.set ("editorOpenPartId", editorTargetIds.empty()
                                    ? std::string()
                                    : editorTargetIds.back());
    root.set ("floatingOnlyEditorIds", stringListValue (floatingOnly));
    root.set ("floatingEditorPartIds", stringListValue (floatingEditorIds));
    // The named handshakes a hardware part can choose (SysexHandshake.h).
    root.set ("hardwareHandshakes", handshake::presetsVar());
    root.set ("responseProfiles", cv::Array (loadResponseProfiles().begin(), loadResponseProfiles().end()));
    root.set ("modulePresets", cv::Array (loadModulePresets().begin(), loadModulePresets().end()));
    root.set ("responseProfileForPorts",
              textOf (prop (responseProfileForPorts(), "name")));
    root.set ("audio", cv::Value (std::move (audio)));
    if (const auto ready = cb::environment ("HOSTAGE_PACKAGE_READY_FILE"); ready && ! ready->empty())
        root.set ("confirmRackReady", true);
    root.set ("rack", cv::Value (std::move (rackObj)));
    return cv::Value (std::move (root));
}

} // namespace conspire::host
