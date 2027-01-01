#include "cp/PerformanceEngine.h"

#include <utility>

namespace conspire::perf
{

PerformanceEngine::PerformanceEngine()
{
    for (auto& buffer : staging)
        buffer.ensureSize (512);   // once, here — never on the audio thread
    for (auto& buffer : postFxStaging)
        buffer.ensureSize (512);
}

PerformanceEngine::~PerformanceEngine()
{
    liveSong.store (nullptr);
}

void PerformanceEngine::prepare (double sampleRate, int blockSize, int numParts)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
    midiJournal.prepare (currentSampleRate);
    setAuditionPhrase ({});
    activeParts = clampTo (0, maxParts, numParts);

    const auto bytes = (size_t) std::max (512, blockSize * 4);
    for (auto& buffer : staging)
        buffer.ensureSize (bytes);
    for (auto& buffer : postFxStaging)
        buffer.ensureSize (bytes);
}

void PerformanceEngine::setSong (std::unique_ptr<CompiledSong> song, int generation)
{
    for(auto& key:repeatKeys)key.store(0);
    reclaimRetiredSongs();

    auto* raw = song.get();

    auto retired = std::move (ownedSong);
    ownedSong = std::move (song);
    songGeneration.store (generation);
    liveSong.store (raw);
    if (retired != nullptr)
        retiredSongs.push_back ({ std::move (retired), blockCounter.load() });
}

void PerformanceEngine::reclaimRetiredSongs()
{
    // A retired song is safe to destroy once a block has completed after it was retired: the
    // audio thread reads liveSong at the top of a block and does not hold it past the end.
    const auto now = blockCounter.load();
    for (int i = (int) retiredSongs.size(); --i >= 0;)
        if (retiredSongs[(size_t) i].atBlock < now)
            retiredSongs.erase (retiredSongs.begin() + i);
}

void PerformanceEngine::launchClip (int clipIndex)
{
    const auto* song = liveSong.load();
    const auto quantize = song != nullptr && isPositiveAndBelow (clipIndex, (int) song->clips.size())
                            ? song->clips[(size_t) clipIndex].launchQuantize
                            : Quantize::bar;
    launchClip (clipIndex, quantize);
}

void PerformanceEngine::launchClip (int clipIndex, Quantize quantize)
{
    Command command;
    command.type = Command::Type::launchClip;
    command.index = clipIndex;
    command.quantize = quantize;

    const auto scope = commandFifo.write (1);
    if (scope.blockSize1 > 0)
        commandSlots[(size_t) scope.startIndex1] = command;
}

void PerformanceEngine::stopClip (int clipIndex, Quantize quantize)
{
    Command command;
    command.type = Command::Type::stopClip;
    command.index = clipIndex;
    command.quantize = quantize;

    const auto scope = commandFifo.write (1);
    if (scope.blockSize1 > 0)
        commandSlots[(size_t) scope.startIndex1] = command;
}

void PerformanceEngine::stopAllClips (Quantize quantize)
{
    Command command;
    command.type = Command::Type::stopAll;
    command.quantize = quantize;

    const auto scope = commandFifo.write (1);
    if (scope.blockSize1 > 0)
        commandSlots[(size_t) scope.startIndex1] = command;
}

void PerformanceEngine::setClipFill (int clipIndex, int patternIndex, Quantize quantize)
{
    Command command;
    command.type = Command::Type::setFill;
    command.index = clipIndex;
    command.patternIndex = patternIndex;
    command.quantize = quantize;

    const auto scope = commandFifo.write (1);
    if (scope.blockSize1 > 0)
        commandSlots[(size_t) scope.startIndex1] = command;
}

bool PerformanceEngine::launchScene (const std::vector<int>& clipIndices, bool stopOthers,
                                     Quantize quantize, int token, double intoPpq)
{
    Command command;
    command.type = Command::Type::launchScene;
    command.quantize = quantize;
    command.stopOthers = stopOthers;
    command.token = token;
    command.intoPpq = intoPpq;

    for (const auto clipIndex : clipIndices)
        if (isPositiveAndBelow (clipIndex, maxClips))
            command.clipMask[(size_t) (clipIndex / 64)] |= (std::uint64_t) 1 << (clipIndex % 64);

    const auto scope = commandFifo.write (1);
    if (scope.blockSize1 <= 0) return false;
    commandSlots[(size_t) scope.startIndex1] = command;
    return true;
}

void PerformanceEngine::panic()
{
    panicRequested.store (true);
}

bool PerformanceEngine::popEvent (OutEvent& event)
{
    const auto scope = eventFifo.read (1);
    if (scope.blockSize1 <= 0)
        return false;

    event = eventSlots[(size_t) scope.startIndex1];
    return true;
}

void PerformanceEngine::armCapture (int clipIndex, int laneIndex) noexcept
{
    captureClip.store (clipIndex);
    captureLane.store (laneIndex);
}

void PerformanceEngine::setAuditionPhrase (MidiMessageSequence events)
{
    const SpinLock::ScopedLockType guard (auditionLock);
    auditionEvents.swapWith (events);
    auditionCursor = 0;
    auditionSeconds = 0;
    releasePreviousAudition = true;
}

void PerformanceEngine::renderAuditionPhrase (MidiBuffer& input, int numSamples)
{
    const SpinLock::ScopedTryLockType guard (auditionLock);
    if (! guard.isLocked()) return;
    if (releasePreviousAudition || panicRequested.load())
    {
        for (int ch = 0; ch < 16; ++ch)
            for (int key = 0; key < 128; ++key)
                while (auditionHeld[ch][key] > 0)
                {
                    input.addEvent (MidiMessage::noteOff (ch+1,key), 0);
                    --auditionHeld[ch][key];
                }
        releasePreviousAudition = false;
        if (panicRequested.load()) auditionCursor = auditionEvents.getNumEvents();
    }
    if (auditionCursor >= auditionEvents.getNumEvents()) return;
    const auto endSeconds = auditionSeconds + numSamples / currentSampleRate;
    while (auditionCursor < auditionEvents.getNumEvents())
    {
        const auto& msg = auditionEvents.getEventPointer (auditionCursor)->message;
        if (msg.getTimeStamp() >= endSeconds) break;
        const int offset = clampTo (0, numSamples-1,
            roundToInt ((msg.getTimeStamp() - auditionSeconds) * currentSampleRate));
        input.addEvent (msg, offset);
        auto& count = auditionHeld[msg.getChannel()-1][msg.getNoteNumber()];
        if (msg.isNoteOn()) ++count;
        else if (count > 0) --count;
        ++auditionCursor;
    }
    auditionSeconds = endSeconds;
}

bool PerformanceEngine::scheduleReplayMidi (const MidiMessage& message,
                                            std::int64_t absoluteSample)
{
    const auto* data = message.getRawData();
    const auto size = message.getRawDataSize();
    if (data == nullptr || size < 1 || size > 3)
        return false;
    const auto statusClass = data[0] & 0xf0;
    if (statusClass < 0x80 || statusClass > 0xe0)
        return false;

    ReplayMidiEvent event;
    event.samplePosition = std::max ((std::int64_t) 0, absoluteSample);
    event.generation = replayGeneration.load (std::memory_order_acquire);
    event.packedMessage = (std::uint32_t) size << 24;
    for (int i = 0; i < size; ++i)
        event.packedMessage |= (std::uint32_t) data[i] << (8 * i);

    const auto scope = replayMidiFifo.write (1);
    if (scope.blockSize1 <= 0)
        return false;
    replayMidiSlots[(size_t) scope.startIndex1] = event;
    replayOutstanding.fetch_add (1, std::memory_order_release);
    return true;
}

void PerformanceEngine::clearReplayMidi() noexcept
{
    replayOutstanding.store (0, std::memory_order_release);
    replayGeneration.fetch_add (1, std::memory_order_acq_rel);
}

int PerformanceEngine::replayMidiSlotsAvailable() const noexcept
{
    return replayMidiFifo.getFreeSpace();
}

void PerformanceEngine::injectReplayMidi (MidiBuffer& input, int numSamples)
{
    const auto generation = replayGeneration.load (std::memory_order_acquire);
    const auto blockStart = midiJournal.currentSamplePosition();
    const auto blockEnd = blockStart + (std::int64_t) std::max (1, numSamples);

    for (;;)
    {
        if (! replayMidiPendingValid)
        {
            const auto scope = replayMidiFifo.read (1);
            if (scope.blockSize1 <= 0)
                break;
            replayMidiPending = replayMidiSlots[(size_t) scope.startIndex1];
            replayMidiPendingValid = true;
        }

        if (replayMidiPending.generation != generation)
        {
            replayMidiPendingValid = false; // cancelled take still occupying a ring slot
            continue;
        }
        if (replayMidiPending.samplePosition >= blockEnd)
            break;

        const auto packed = replayMidiPending.packedMessage;
        const auto size = std::min (3, (int) ((packed >> 24) & 0xffu));   // ported: never past the three bytes
        const std::uint8_t bytes[] {
            (std::uint8_t) packed,
            (std::uint8_t) (packed >> 8),
            (std::uint8_t) (packed >> 16)
        };
        const auto offset = (int) clampTo ((std::int64_t) 0,
                                                (std::int64_t) std::max (0, numSamples - 1),
                                                replayMidiPending.samplePosition - blockStart);
        input.addEvent (MidiMessage (bytes, size, 0.0), offset);
        replayMidiPendingValid = false;

        auto outstanding = replayOutstanding.load (std::memory_order_relaxed);
        while (outstanding > 0
               && ! replayOutstanding.compare_exchange_weak (outstanding, outstanding - 1,
                                                               std::memory_order_release,
                                                               std::memory_order_relaxed)) {}
    }
}

void PerformanceEngine::pushEvent (OutEvent::Type type, int index, float value, int data1, int data2)
{
    OutEvent event;
    event.type = type;
    event.index = index;
    event.value = value;
    event.data1 = data1;
    event.data2 = data2;
    event.generation = songGeneration.load();

    const auto scope = eventFifo.write (1);
    if (scope.blockSize1 > 0)
        eventSlots[(size_t) scope.startIndex1] = event;
    // A full queue drops the oldest news rather than blocking the audio thread; the state
    // push that follows any real edit re-synchronises the UI anyway.
}

bool PerformanceEngine::isClipActive (int clipIndex) const noexcept
{
    return isPositiveAndBelow (clipIndex, maxClips) && clips[(size_t) clipIndex].active;
}

bool PerformanceEngine::isClipPending (int clipIndex) const noexcept
{
    return isPositiveAndBelow (clipIndex, maxClips) && clips[(size_t) clipIndex].pending;
}

bool PerformanceEngine::isClipFillActive (int clipIndex) const noexcept
{
    return isPositiveAndBelow (clipIndex, maxClips)
             && clips[(size_t) clipIndex].fillPatternIndex >= 0;
}

bool PerformanceEngine::isClipFillPending (int clipIndex) const noexcept
{
    return isPositiveAndBelow (clipIndex, maxClips)
             && clips[(size_t) clipIndex].pendingFillPatternIndex != -2;
}

float PerformanceEngine::clipPhase (int clipIndex) const noexcept
{
    if (! isClipActive (clipIndex))
        return 0.0f;

    const auto* song = liveSong.load();
    if (song == nullptr || ! isPositiveAndBelow (clipIndex, (int) song->clips.size()))
        return 0.0f;

    const auto& clip = song->clips[(size_t) clipIndex];
    if (! isPositiveAndBelow (clip.patternIndex, (int) song->patterns.size()))
        return 0.0f;

    const auto length = song->patterns[(size_t) clip.patternIndex].lengthPpq;
    if (length <= 0.0)
        return 0.0f;

    const auto local = transport.getPositionPpq() - clips[(size_t) clipIndex].startPpq;
    if (local < 0.0)
        return 0.0f;

    return (float) (std::fmod (local, length) / length);
}

const MidiBuffer& PerformanceEngine::stagingFor (int partIndex) const noexcept
{
    if (! isPositiveAndBelow (partIndex, maxParts))
        return emptyStaging;
    return staging[(size_t) partIndex];
}

const MidiBuffer& PerformanceEngine::postFxStagingFor (int partIndex) const noexcept
{
    if (! isPositiveAndBelow (partIndex, maxParts))
        return emptyStaging;
    return postFxStaging[(size_t) partIndex];
}

void PerformanceEngine::applyLaunch (int clipIndex, double atPpq, int offset, int sceneToken)
{
    if (! isPositiveAndBelow (clipIndex, maxClips))
        return;

    auto& state = clips[(size_t) clipIndex];

    // Relaunching a clip restarts it from the top of its pattern: that is what a player
    // pressing the pad twice means, and it keeps the phase predictable.
    if (state.active)
        flushNotes (clipIndex, offset);

    state.active = true;
    state.pending = false;
    state.startPpq = atPpq;
    state.stopAtPpq = -1.0;
    state.sceneToken = sceneToken;
    state.fillPatternIndex = -1;
    state.pendingFillPatternIndex = -2;
    state.fillAtPpq = -1.0;
    state.lastGlide.fill (-1.0f);
    pushEvent (OutEvent::Type::clipStarted, clipIndex, 0.0f);
}

void PerformanceEngine::cancelPendingLaunch (ClipState& state)
{
    if (!state.pending) return;
    const int token = state.sceneToken;
    state.pending = false;
    state.sceneToken = 0;
    if (token != 0 && std::none_of (clips.begin(), clips.end(), [token] (const ClipState& other)
        { return other.pending && other.sceneToken == token; }))
        pushEvent (OutEvent::Type::sceneCancelled, token, 0.0f);
}

void PerformanceEngine::cancelEmptyScene()
{
    if (pendingEmptySceneToken != 0)
        pushEvent (OutEvent::Type::sceneCancelled, pendingEmptySceneToken, 0.0f);
    pendingEmptySceneToken = 0;
    pendingEmptySceneAtPpq = -1.0;
}

void PerformanceEngine::handleCommands (double positionPpq)
{
    Command command;

    // While nothing plays there is no beat to wait for. A stop left waiting for one would let the
    // next start play the old blocks up to where the last one ended.
    const auto stopAt = [this] (ClipState& state, int index, double beat)
    {
        if (! state.active) return;
        if (transport.isPlaying()) state.stopAtPpq = beat;
        else endClip (index, 0);
    };

    while (commandFifo.getNumReady() > 0)
    {
        {
            const auto scope = commandFifo.read (1);
            if (scope.blockSize1 <= 0)
                break;
            command = commandSlots[(size_t) scope.startIndex1];
        }

        const auto boundary = transport.isPlaying()
                                ? transport.nextBoundary (positionPpq, command.quantize)
                                : positionPpq;

        switch (command.type)
        {
            case Command::Type::launchClip:
                if (isPositiveAndBelow (command.index, maxClips))
                {
                    auto& state = clips[(size_t) command.index];
                    cancelPendingLaunch (state);
                    state.pending = true;
                    state.pendingLaunchPpq = boundary;
                    state.launchIntoPpq = 0.0;
                    state.sceneToken = 0;
                }
                break;

            case Command::Type::stopClip:
                if (isPositiveAndBelow (command.index, maxClips))
                {
                    auto& state = clips[(size_t) command.index];
                    stopAt (state, command.index, boundary);
                    cancelPendingLaunch (state);
                }
                break;

            case Command::Type::stopAll:
                cancelEmptyScene();
                for (int i = 0; i < maxClips; ++i)
                {
                    auto& state = clips[(size_t) i];
                    cancelPendingLaunch (state);
                    stopAt (state, i, boundary);
                }
                break;

            case Command::Type::launchScene:
            {
                if (command.stopOthers) cancelEmptyScene();
                for (int i = 0; i < maxClips; ++i)
                {
                    const bool inScene = (command.clipMask[(size_t) (i / 64)]
                                            & ((std::uint64_t) 1 << (i % 64))) != 0;
                    auto& state = clips[(size_t) i];

                    if (inScene)
                    {
                        cancelPendingLaunch (state);
                        state.pending = true;
                        state.pendingLaunchPpq = boundary;
                        state.launchIntoPpq = command.intoPpq;
                        state.sceneToken = command.token;
                    }
                    else if (command.stopOthers && state.active)
                    {
                        stopAt (state, i, boundary);
                        cancelPendingLaunch (state);
                    }
                    else if (command.stopOthers)
                    {
                        cancelPendingLaunch (state);
                    }
                }

                // An empty scene still has to announce itself at its boundary, or a scene that
                // only recalls macros would never be applied. A pending marker on no clip is
                // impossible, so the announcement rides a dedicated pending slot: clip -1.
                bool anyClip = false;
                for (const auto word : command.clipMask)
                    anyClip = anyClip || word != 0;
                if (! anyClip && command.token != 0)
                {
                    if (transport.isPlaying())
                    {
                        cancelEmptyScene();
                        pendingEmptySceneToken = command.token;
                        pendingEmptySceneAtPpq = boundary;
                    }
                    else
                    {
                        pushEvent (OutEvent::Type::sceneApplied, command.token, 0.0f);
                    }
                }
                break;
            }

            case Command::Type::setFill:
                if (isPositiveAndBelow (command.index, maxClips))
                {
                    auto& state = clips[(size_t) command.index];
                    if (! transport.isPlaying())
                    {
                        state.fillPatternIndex = command.patternIndex;
                        state.pendingFillPatternIndex = -2;
                        state.fillAtPpq = -1.0;
                        state.lastGlide.fill (-1.0f);
                        pushEvent (OutEvent::Type::fillChanged, command.index,
                                   command.patternIndex >= 0 ? 1.0f : 0.0f);
                    }
                    else
                    {
                        state.pendingFillPatternIndex = command.patternIndex;
                        state.fillAtPpq = boundary;
                    }
                }
                break;

            case Command::Type::panic:
                break;
        }
    }
}

void PerformanceEngine::emitNote (int partIndex, int clipIndex, std::uint8_t channel,
                                  std::uint8_t note, std::uint8_t velocity, double releasePpq,
                                  int sampleOffset, bool postFx, int chokeGroup, double onset,int chokePattern, int portamento)
{
    if (! isPositiveAndBelow (partIndex, maxParts))
        return;

    // A retrigger of the same note on the same destination gets its predecessor's note-off
    // first: two note-ons and one note-off is how a hung note is born.
    for (auto& slot : sounding)
        if (slot.active && slot.partIndex == partIndex && slot.note == note
            && slot.channel == channel && slot.postFx == postFx)
        {
            auto& output = postFx ? postFxStaging[(size_t) partIndex]
                                  : staging[(size_t) partIndex];
            const auto dueOffset = lastBlock.sampleFor (slot.releasePpq, sampleOffset + 1);
            output.addEvent (MidiMessage::noteOff (channel, note), std::min (dueOffset, sampleOffset));
            slot.active = false;
        }

    for (auto& slot : sounding)
    {
        if (slot.active)
            continue;

        slot.active = true;
        slot.bent=false;slot.chokePattern=chokePattern;slot.chokeGroup=chokeGroup;slot.onset=onset;
        if(chokeGroup && chokeCount<(int)chokeHits.size())chokeHits[(size_t)chokeCount++]={chokePattern,chokeGroup,sampleOffset,onset};
        slot.releasePpq = releasePpq;
        slot.partIndex = partIndex;
        slot.clipIndex = clipIndex;
        slot.channel = channel;
        slot.note = note;
        slot.postFx = postFx;
        auto& output = postFx ? postFxStaging[(size_t) partIndex]
                              : staging[(size_t) partIndex];
        if (portamento >= 0)
        {
            auto& owner = portamentoOwners[(size_t) postFx][(size_t) partIndex][(size_t) channel - 1];
            if (portamento > 0)
            {
                output.addEvent (MidiMessage::controllerEvent (channel, 5, portamento), sampleOffset);
                output.addEvent (MidiMessage::controllerEvent (channel, 65, 127), sampleOffset);
                owner = clipIndex + 1;
            }
            else if (owner != 0)
            {
                output.addEvent (MidiMessage::controllerEvent (channel, 65, 0), sampleOffset);
                owner = 0;
            }
        }
        output.addEvent (MidiMessage::noteOn (channel, note, velocity), sampleOffset);
        return;
    }
    // Out of voices: the note is not started, so it cannot hang. Dropping a note under an
    // absurd load beats emitting one nothing will ever release.
}

void PerformanceEngine::releaseDueNotes (const Transport::BlockTime& block, int numSamples)
{
    for (auto& slot : sounding)
    {
        if (! slot.active || slot.releasePpq >= block.endPpq)
            continue;

        const auto offset = block.sampleFor (std::max (slot.releasePpq, block.startPpq), numSamples);
        if (isPositiveAndBelow (slot.partIndex, maxParts))
        {
            auto& output = slot.postFx ? postFxStaging[(size_t) slot.partIndex]
                                       : staging[(size_t) slot.partIndex];
            output.addEvent (MidiMessage::noteOff (slot.channel, slot.note), offset);
        }
        slot.active = false;
    }
}

void PerformanceEngine::releasePortamento (int clipIndex, int sampleOffset)
{
    for (size_t path = 0; path < portamentoOwners.size(); ++path)
        for (size_t part = 0; part < maxParts; ++part)
            for (size_t channel = 0; channel < 16; ++channel)
            {
                auto& owner = portamentoOwners[path][part][channel];
                if (owner == 0 || (clipIndex >= 0 && owner != clipIndex + 1)) continue;
                auto& output = path ? postFxStaging[part] : staging[part];
                output.addEvent (MidiMessage::controllerEvent ((int) channel + 1, 65, 0), sampleOffset);
                owner = 0;
            }
}

void PerformanceEngine::flushNotes (int clipIndex, int sampleOffset)
{
    releasePortamento (clipIndex, sampleOffset);
    for (auto& slot : sounding)
    {
        if (! slot.active)
            continue;
        if (clipIndex >= 0 && slot.clipIndex != clipIndex)
            continue;

        if (isPositiveAndBelow (slot.partIndex, maxParts))
        {
            auto& output = slot.postFx ? postFxStaging[(size_t) slot.partIndex]
                                       : staging[(size_t) slot.partIndex];
            if(slot.bent)output.addEvent(MidiMessage::pitchWheel(slot.channel,8192),sampleOffset);
            output.addEvent (MidiMessage::noteOff (slot.channel, slot.note), sampleOffset);
        }
        slot.active = false;
    }
}

void PerformanceEngine::endClip (int index, int offset)
{
    auto& state = clips[(size_t) index];
    flushNotes (index, offset);
    state.active = false;
    state.stopAtPpq = -1.0;
    state.fillPatternIndex = -1;
    state.pendingFillPatternIndex = -2;
    state.fillAtPpq = -1.0;
    pushEvent (OutEvent::Type::clipStopped, index, 0.0f);
}

void PerformanceEngine::finishClip (int index, const CompiledSong& song, double beat, int offset, bool follow)
{
    endClip (index, offset);
    if (!follow) return;

    const auto& clip = song.clips[(size_t) index];
    int next = -1;
    switch (clip.followAction)
    {
        case CompiledClip::FollowAction::clip: next = clip.followClipIndex; break;
        case CompiledClip::FollowAction::next:
            if (song.clips.size() > 1) next = (index + 1) % (int) song.clips.size();
            break;
        case CompiledClip::FollowAction::random:
            if (song.clips.size() > 1)
            {
                next = (int) (deterministicRoll (clip.followSeed, clip.followAfterLoops, index)
                           % (std::uint32_t) (song.clips.size() - 1));
                if (next >= index) ++next;
            }
            break;
        default: break;
    }
    if (isPositiveAndBelow (next, std::min (maxClips, (int) song.clips.size())))
    {
        auto& target = clips[(size_t) next];
        cancelPendingLaunch (target);
        target.pending = true;
        target.pendingLaunchPpq = beat;
        target.launchIntoPpq = 0.0;
        target.sceneToken = 0;
    }
}

void PerformanceEngine::renderClip (int clipIndex, const CompiledSong& song,
                                    const Transport::BlockTime& block, int numSamples,
                                    double clipStart, double clipEnd)
{
    auto& state = clips[(size_t) clipIndex];
    const auto& clip = song.clips[(size_t) clipIndex];
    if (clip.role.silent || (clip.role.byHand && clip.role.byHand->load (std::memory_order_relaxed))
        || !isPositiveAndBelow (clip.patternIndex, (int) song.patterns.size())) return;
    const auto& basePattern = song.patterns[(size_t) clip.patternIndex];
    clipStart = std::max (clipStart, state.startPpq.load());
    if (clipEnd <= clipStart) return;

    const auto patternFor = [&song, &basePattern] (int patternIndex) -> const CompiledPattern&
    {
        return isPositiveAndBelow (patternIndex, (int) song.patterns.size())
                 ? song.patterns[(size_t) patternIndex] : basePattern;
    };
    const auto applyFillEdge = [this, clipIndex, &state] (int offset)
    {
        releasePortamento (clipIndex, offset);
        state.fillPatternIndex = state.pendingFillPatternIndex.load();
        state.pendingFillPatternIndex = -2;
        state.fillAtPpq = -1.0;
        state.lastGlide.fill (-1.0f);
        pushEvent (OutEvent::Type::fillChanged, clipIndex,
                   state.fillPatternIndex >= 0 ? 1.0f : 0.0f);
    };

    // A boundary exactly at this window's start belongs to the new pattern. If it falls
    // inside the block, render each side separately: the engine is sample-accurate at both
    // pedal edges and the clip phase never restarts.
    if (state.pendingFillPatternIndex != -2
        && state.fillAtPpq <= clipStart + timingEpsilon)
        applyFillEdge (block.sampleFor (clipStart, numSamples));

    if (state.pendingFillPatternIndex != -2
        && state.fillAtPpq > clipStart + timingEpsilon
        && state.fillAtPpq < clipEnd - timingEpsilon)
    {
        const auto edge = state.fillAtPpq;
        renderPatternWindow (clipIndex,song,
                             patternFor (state.fillPatternIndex >= 0 ? clip.fillPatternIndex : -1),
                             block, numSamples,
                             clipStart, edge, clip.bypassMidiFx);
        applyFillEdge (block.sampleFor (edge, numSamples));
        renderPatternWindow (clipIndex,song,
                             patternFor (state.fillPatternIndex >= 0 ? clip.fillPatternIndex : -1),
                             block, numSamples,
                             edge, clipEnd, clip.bypassMidiFx);
        return;
    }

    renderPatternWindow (clipIndex,song,
                         patternFor (state.fillPatternIndex >= 0 ? clip.fillPatternIndex : -1),
                         block, numSamples,
                         clipStart, clipEnd, clip.bypassMidiFx);
}

const CompiledChord* PerformanceEngine::chordAt (const CompiledSong& song, int songIndex, double beat) const noexcept
{
    const int count = std::min (maxClips, (int) song.clips.size());
    for (int i = 0; i < count; ++i)
    {
        const auto& clip = song.clips[(size_t) i];
        const auto& state = clips[(size_t) i];
        if (! clip.role.leads || clip.role.song != songIndex || ! state.active
            || ! isPositiveAndBelow (clip.patternIndex, (int) song.patterns.size())) continue;
        const auto& pattern = song.patterns[(size_t) clip.patternIndex];
        if (pattern.chords.empty() || pattern.chordsLengthPpq <= 0.0) continue;
        const double local = std::fmod (std::max (0.0, beat - state.startPpq.load()) + timingEpsilon, pattern.chordsLengthPpq);
        // Before the first one it is still the last: the block goes round.
        const auto* chord = &pattern.chords.back();
        for (const auto& next : pattern.chords)
        {
            if (next.ppq > local + timingEpsilon) break;
            chord = &next;
        }
        return chord;
    }
    return nullptr;
}

void PerformanceEngine::renderPatternWindow (int clipIndex, const CompiledSong& song,const CompiledPattern& pattern,
                                              const Transport::BlockTime& block, int numSamples,
                                              double clipStart, double clipEnd, bool postFx)
{
    auto& state = clips[(size_t) clipIndex];
    const double launchBeat = state.startPpq.load();
    const int energy = pattern.energy ? pattern.energy->load (std::memory_order_relaxed) : 0;
    if (clipEnd <= clipStart)
        return;

    for (size_t laneIndex = 0; laneIndex < pattern.lanes.size(); ++laneIndex)
    {
        const auto& lane = pattern.lanes[laneIndex];
        if(!lane.isMuted() && lane.follow && lane.ownSteering && isPositiveAndBelow(lane.partIndex,maxParts))steerOnly[(size_t)lane.partIndex]=true;
        if (lane.isMuted() || lane.events.empty())
            continue;

        const bool isParameterLane = lane.type == LaneType::parameter;
        if (isParameterLane ? (lane.targetIndex < 0 && lane.gatePart<0) : lane.partIndex < 0)
            continue;   // unresolved: marked in the UI, silent here — never retargeted

        const auto* target = isParameterLane && lane.gatePart < 0
            && isPositiveAndBelow (lane.targetIndex, (int) song.parameterTargets.size())
            ? &song.parameterTargets[(size_t) lane.targetIndex] : nullptr;
        const bool stepped = ! lane.glide || lane.events.size() < 2 || laneIndex >= maxGlideLanes;
        const bool refresh = target && target->timed && target->timed->takeRefresh (target->parameter);
        // Replay only the last step that actually fired (including probability).
        // New events later in this block still win in sample order.
        if (refresh && stepped && laneIndex < maxGlideLanes && state.lastGlide[laneIndex] >= 0)
            target->schedule (block.leadingSamples, state.lastGlide[laneIndex]);

        const auto laneLength = std::max (0.0625, lane.lengthPpq);
        const double advance=lane.advanceMs*.001*currentSampleRate*block.ppqPerSample;
        const auto windowStart = clipStart - launchBeat+(clipStart<=launchBeat+timingEpsilon?0:advance);
        const auto windowEnd = std::min (clipEnd, block.endPpq) - launchBeat+advance;
        if(isPositiveAndBelow(lane.gatePart,maxParts))
        {
            auto& gates=gateBlocks[(size_t)lane.gatePart];
            const double local=std::fmod(windowStart,laneLength);
            bool open=lane.events.back().value>.5f;
            for(const auto& e:lane.events){if(e.ppq>local)break;open=e.value>.5f;}
            gates.add(block.sampleFor(clipStart,numSamples),open);
        }
        if (windowEnd <= windowStart)
            continue;

        // The window can be a hair wide when a launch boundary lands within floating-point
        // noise of a block edge, so the loop range is clamped rather than allowed to invert —
        // and the membership test below carries the same tolerance on both ends, which keeps
        // adjacent windows disjoint (no event plays twice) while an event sitting exactly on
        // the launch instant still plays once.
        const auto firstLoop = (int) std::floor (windowStart / laneLength);
        const auto lastLoop = (int) std::floor (std::max (windowStart, windowEnd - timingEpsilon)
                                                  / laneLength);

        for (int loop = firstLoop; loop <= lastLoop; ++loop)
        {
            const auto loopStartPpq = (double) loop * laneLength;
            const auto from = std::max (windowStart, loopStartPpq) - loopStartPpq;
            const auto to = std::min (windowEnd, loopStartPpq + laneLength) - loopStartPpq;

            for (const auto& event : lane.events)
            {
                if (event.ppq < from - timingEpsilon || event.ppq >= to - timingEpsilon)
                    continue;
                if(lane.erased && isPositiveAndBelow(event.sourceStep,64) && (lane.erased->load(std::memory_order_relaxed)&(1ULL<<event.sourceStep)))continue;
                if (energy < event.minimumEnergy || !eventPlaysOnLoop (event, loop, lane.lockTriggerIndex >= 0 ? lane.lockTriggerIndex : (int) laneIndex))
                    continue;

                const auto absolute = std::max(launchBeat,launchBeat+loopStartPpq+event.ppq-advance);
                const auto offset = block.sampleFor (absolute, numSamples);

                switch (event.type)
                {
                    case CompiledEventType::note:
                        if(lane.drumLevel==0)break;
                        triggerDucks(lane,offset,event.data2);
                        {
                        int pitch=event.data1;
                        if(lane.follow)
                        {
                            const auto mask=lane.sourceChannel?1u<<(lane.sourceChannel-1):65535u;
                            advanceLineKeys (offset);
                            uint64_t newestHeld = 0, newestLatched = 0;
                            int heldKey = -1, lastKey = -1;
                            for (int key = lane.sourceLow; key <= lane.sourceHigh; ++key)
                                for (int channel = 0; channel < 16; ++channel)
                                {
                                    const auto bit = 1u << channel;
                                    if ((mask & bit) == 0) continue;
                                    const auto order = lineKeys.order[(size_t) key][(size_t) channel];
                                    if ((lineKeys.held[(size_t) key] & bit) && order > newestHeld)
                                    { heldKey = key; newestHeld = order; }
                                    if (lane.lineLatch && order > newestLatched) { lastKey = key; newestLatched = order; }
                                }
                            const int keyDown = heldKey >= 0 ? heldKey : lastKey;
                            if (lane.follow == 1 || heldKey < 0)
                            {if(keyDown>=0)
                                {
                                    pitch=clampTo(0,127,pitch+keyDown-lane.lineRoot);
                                    if(lane.lineDiatonic)
                                    {
                                        const int scaleMask=lane.minorScale?0x5ad:0xab5;
                                        const int pc=(pitch-lane.scaleRoot+132)%12;
                                        if(!(scaleMask&(1<<pc)))pitch=std::max(0,pitch-1);
                                    }
                                }}
                            else
                            {
                                int distance=128,best=pitch;
                                for(int key=lane.sourceLow;key<=lane.sourceHigh;++key)if(lineKeys.held[(size_t)key]&mask)
                                    for(int octave=-10;octave<=10;++octave)
                                    {
                                        const int n=key+12*octave;
                                        if(n>=0 && n<=127 && std::abs(n-pitch)<distance){best=n;distance=std::abs(n-pitch);}
                                    }
                                pitch=best;
                            }
                        }
                        if (const auto& role = song.clips[(size_t) clipIndex].role;
                            role.follow != SongRole::Follow::off && lane.type == LaneType::note)
                        {
                            // Where it is written, not where swing puts it: that decides its chord.
                            const auto written = launchBeat + loopStartPpq + (double) event.sourceStep / std::max (1, lane.stepsPerBeat);
                            if (const auto* leading = chordAt (song, role.song, written))
                                pitch = followedNote (pitch, role.follow, *leading);
                        }
                        emitNote (lane.partIndex, clipIndex, event.channel, (std::uint8_t)pitch,
                                  (std::uint8_t)clampTo(1,127,event.data2*lane.drumLevel/100), absolute + event.durationPpq, offset, postFx,lane.chokeGroup,absolute,(int)(&pattern-song.patterns.data()), event.portamento);
                        }
                        break;

                    case CompiledEventType::controller:
                        if (isPositiveAndBelow (lane.partIndex, maxParts))
                        {
                            auto& output = postFx ? postFxStaging[(size_t) lane.partIndex]
                                                  : staging[(size_t) lane.partIndex];
                            if (event.data1 == 65)
                                portamentoOwners[(size_t) postFx][(size_t) lane.partIndex][event.channel - 1] = 0;
                            output.addEvent (
                                MidiMessage::controllerEvent (event.channel, event.data1,
                                                                    event.data2), offset);
                        }
                        break;

                    case CompiledEventType::pitchBend:
                        if(isPositiveAndBelow(lane.partIndex,maxParts))
                        {
                            auto& out=postFx?postFxStaging[(size_t)lane.partIndex]:staging[(size_t)lane.partIndex];
                            for(auto& note:sounding)if(note.active && note.clipIndex==clipIndex && note.partIndex==lane.partIndex && note.channel==event.channel)note.bent=event.value!=0;
                            out.addEvent(MidiMessage::pitchWheel(event.channel,clampTo(0,16383,8192+roundToInt(event.value*8192))),offset);
                        }
                        break;
                    case CompiledEventType::parameter:
                        // Straight out to the message thread; the audio thread never touches
                        // a plug-in parameter object.
                        if(isPositiveAndBelow(lane.gatePart,maxParts))
                        {gateBlocks[(size_t)lane.gatePart].add(offset,event.value>.5f);break;}
                        if (target)
                        {
                            if (stepped && laneIndex < maxGlideLanes) state.lastGlide[laneIndex] = event.value;
                            target->schedule (offset, event.value);
                        }
                        pushEvent (OutEvent::Type::parameterValue, lane.targetIndex, event.value, clipIndex);
                        break;
                }
            }
        }

        // Glide: one interpolated value per block, so a ramp is smooth without the audio
        // thread ever emitting more than a bounded number of events (§18.8.7).
        if (lane.gatePart<0 && lane.glide && laneIndex < maxGlideLanes
            && (lane.type == LaneType::parameter || lane.type == LaneType::cc)
            && lane.events.size() >= 2)
        {
            const auto glideOffset = clampTo (0, numSamples - 1,
                block.leadingSamples + roundToInt (std::ceil ((clipEnd - block.startPpq) / block.ppqPerSample - timingEpsilon)) - 1);
            const auto local = std::fmod (std::max (0.0, block.startPpq
                + (glideOffset - block.leadingSamples) * block.ppqPerSample - launchBeat + advance), laneLength);

            const CompiledEvent* before = &lane.events.back();
            const CompiledEvent* after = &lane.events.front();
            double beforePpq = lane.events.back().ppq - laneLength;
            double afterPpq = lane.events.front().ppq;

            for (const auto& event : lane.events)
            {
                if (event.ppq <= local) { before = &event; beforePpq = event.ppq; }
                else                    { after = &event;  afterPpq = event.ppq; break; }
            }
            if (afterPpq <= beforePpq)
                afterPpq += laneLength;

            const auto span = std::max (1.0e-6, afterPpq - beforePpq);
            const auto t = clampTo (0.0, 1.0, (local - beforePpq) / span);
            const auto value = (float) ((double) before->value * (1.0 - t) + (double) after->value * t);

            auto& last = state.lastGlide[laneIndex];
            if (refresh && std::abs (value - last) <= 0.002f)
                target->schedule (glideOffset, value);
            if (std::abs (value - last) > 0.002f)
            {
                last = value;
                if (lane.type == LaneType::parameter)
                {
                    if(isPositiveAndBelow(lane.targetIndex,(int)song.parameterTargets.size()))song.parameterTargets[(size_t)lane.targetIndex].schedule(glideOffset,value);
                    pushEvent (OutEvent::Type::parameterValue, lane.targetIndex, value, clipIndex);
                }
                else if (isPositiveAndBelow (lane.partIndex, maxParts))
                {
                    const auto cc = (int) clampTo (0, 127, roundToInt (value * 127.0f));
                    auto& output = postFx ? postFxStaging[(size_t) lane.partIndex]
                                          : staging[(size_t) lane.partIndex];
                    output.addEvent (
                        MidiMessage::controllerEvent (before->channel, before->data1, cc),
                        glideOffset);
                }
            }
        }
    }
}

void PerformanceEngine::captureFrom (const MidiBuffer& liveInput, const CompiledSong& song,
                                     const Transport::BlockTime& block, double from, double to)
{

    const auto clipIndex = captureClip.load();
    const auto laneIndex = captureLane.load();
    if (clipIndex < 0 || laneIndex < 0 || ! block.playing)
        return;
    if (!isPositiveAndBelow (clipIndex, std::min (maxClips, (int) song.clips.size())))
        return;

    const auto& clip = song.clips[(size_t) clipIndex];
    if (! isPositiveAndBelow (clip.patternIndex, (int) song.patterns.size()))
        return;

    const auto& pattern = song.patterns[(size_t) clip.patternIndex];
    if (! isPositiveAndBelow (laneIndex, (int) pattern.lanes.size()))
        return;

    const auto& lane = pattern.lanes[(size_t) laneIndex];
    const auto& state = clips[(size_t) clipIndex];
    if (!state.active) return;
    from = std::max (from, state.startPpq.load());

    const auto stepPpq = 1.0 / (double) std::max (1, lane.stepsPerBeat);
    const auto stepCount = std::max (1, lane.stepCount);
    const auto laneLength = stepPpq * (double) stepCount;

    for (const auto metadata : liveInput)
    {
        const auto message = metadata.getMessage();
        if (! message.isNoteOn())
            continue;

        // Where the note landed in this lane's own grid, rounded to the nearest step: played
        // material is quantized once, here, and the document is edited on the message thread
        // from what this reports.
        if (metadata.samplePosition < block.leadingSamples) continue;
        const auto at = block.startPpq + block.ppqPerSample * (metadata.samplePosition - block.leadingSamples);
        if (at < from - timingEpsilon || at >= to - timingEpsilon) continue;
        const auto local = std::fmod (std::max (0.0, at - state.startPpq), laneLength);
        const auto stepIndex = ((int) std::llround (local / stepPpq)) % stepCount;

        pushEvent (OutEvent::Type::capturedNote, stepIndex, 0.0f, message.getNoteNumber(),
                   (int) message.getVelocity());
    }
}

void PerformanceEngine::scheduleDuck(int target,DuckHit hit)
{
    if(!isPositiveAndBelow(target,maxParts) || hit.depth<=0)return;
    if(hit.offset>=duckFrames)
    {
        hit.offset-=duckFrames;
        if(delayedCount<(int)delayedDucks.size())delayedDucks[(size_t)delayedCount++]={target,0,hit};
        return;
    }
    auto& out=duckBlocks[(size_t)target];
    if(out.count<(int)out.hits.size())out.hits[(size_t)out.count++]=hit;
}
void PerformanceEngine::triggerDucks(const CompiledLane& lane,int offset,int velocity)
{
    for(size_t i=0;i<lane.duckTargets.size();++i)
    {
        const int depth=roundToInt(lane.duckLevels[i]*(1.-lane.duckStrength*.01*(1.-velocity/127.)));
        scheduleDuck(lane.duckTargets[i],{offset+roundToInt(lane.advanceMs*.001*currentSampleRate),depth,lane.duckRelease,lane.duckAttackMs,lane.duckHoldMs,lane.duckReleaseMs});
    }
}

void PerformanceEngine::renderRepeats(const Transport::BlockTime& block,int samples)
{
    const auto* song=liveSong.load();
    const bool playing=block.endPpq>block.startPpq;
    const double per=playing ? block.ppqPerSample : transport.getTempo()/(60*currentSampleRate);
    const double start=playing ? block.startPpq : idleRepeatBeat;
    const int firstSample=playing ? block.leadingSamples : 0;
    const double end=start+per*(samples-firstSample);idleRepeatBeat=end;
    for(size_t i=0;i<repeatVoices.size();++i)
    {
        const auto key=repeatKeys[i].load();auto& v=repeatVoices[i];
        auto stop=[&](int offset){
            if(v.off>=0 && isPositiveAndBelow(v.part,maxParts))
                staging[(size_t)v.part].addEvent(MidiMessage::noteOff(v.channel,v.note),offset);
            v.off=-1;
        };
        if(v.key!=key){stop(0);v.key=key;}
        if(!key || !song)continue;
        const int p=(int)((key>>1)&65535),l=(int)((key>>17)&65535);
        if(!isPositiveAndBelow(p,(int)song->patterns.size()) || !isPositiveAndBelow(l,(int)song->patterns[(size_t)p].lanes.size())){stop(0);continue;}
        const auto& lane=song->patterns[(size_t)p].lanes[(size_t)l];
        if(lane.isMuted() || !isPositiveAndBelow(lane.partIndex,maxParts)){stop(0);continue;}
        auto offset=[&](double beat){return clampTo(0,samples-1,firstSample+(int)std::round((beat-start)/per));};
        if(v.off>=0 && v.off<end)stop(offset(v.off));
        const int rate=(int)((key>>40)&15),pressure=repeatPressure[i].load(),strength=pressure?pressure:(int)((key>>33)&127);
        for(int grid=(int)std::floor(start*rate)-1;grid<=(int)std::ceil(end*rate)+1;++grid)
        {
            if(grid<0 || lane.drumLevel==0)continue;
            int step=(grid*lane.stepsPerBeat/rate)%clampTo(1,64,lane.stepCount);
            const double beat=(grid+((grid&1)?lane.swing*.5:0)+lane.repeatNudge[(size_t)step])/rate;
            if(beat<start || beat>=end)continue;
            const int at=offset(beat);
            stop(at);v.part=lane.partIndex;v.note=lane.pitch;v.channel=lane.channel;
            staging[(size_t)v.part].addEvent(MidiMessage::noteOn(v.channel,v.note,(std::uint8_t)clampTo(1,127,strength*lane.drumLevel/100)),at);
            if(lane.duckPads)triggerDucks(lane,at,strength);
            v.off=beat+.42/rate;if(v.off<end)stop(offset(v.off));
        }
    }
}

void PerformanceEngine::LineKeys::apply (const MidiMessage& msg) noexcept
{
    const auto channel = (size_t) (msg.getChannel() - 1);
    const auto mask = 1u << channel;
    if (msg.isAllNotesOff() || msg.isAllSoundOff())
    {
        for (size_t pitch = 0; pitch < held.size(); ++pitch)
        {
            held[pitch] &= ~mask;
            order[pitch][channel] = 0;
        }
    }
    else if (msg.isNoteOn())
    {
        const auto pitch = (size_t) msg.getNoteNumber();
        held[pitch] |= mask;
        order[pitch][channel] = ++serial;
    }
    else if (msg.isNoteOff())
        held[(size_t) msg.getNoteNumber()] &= ~mask;
}

void PerformanceEngine::advanceLineKeys (int sampleOffset) noexcept
{
    if (firstTimedKey == endOfKeys) return;
    // Different lanes can visit the same block in a different order.
    if (sampleOffset < keysReadThrough)
    {
        lineKeys = lineBlockStart;
        nextTimedKey = firstTimedKey;
    }
    keysReadThrough = sampleOffset;
    while (nextTimedKey != endOfKeys)
    {
        const auto event = *nextTimedKey;
        if (event.samplePosition > sampleOffset) break;
        if (event.numBytes == 3 && event.data[0] >= 0x80 && event.data[0] < 0xf0)
            lineKeys.apply (event.getMessage());
        ++nextTimedKey;
    }
}

void PerformanceEngine::processBlock (int numSamples, MidiBuffer& liveInput)
{
    chokeCount=0;steerOnly.fill(false);
    for (int i = 0; i < maxParts; ++i)
    {
        gateBlocks[(size_t)i].count=0;
        auto& ducks=duckBlocks[(size_t)i];ducks.count=0;

        staging[(size_t) i].clear();
        postFxStaging[(size_t) i].clear();
    }

    duckFrames=numSamples;
    const int delayed=delayedCount;delayedCount=0;
    for(int i=0;i<delayed;++i){auto event=delayedDucks[(size_t)i];scheduleDuck(event.target,event.hit);}
    auto queued=duckFifo.read(duckFifo.getNumReady());
    queued.forEach([&](int i){auto event=pendingDuckHits[(size_t)i];event.hit.offset=roundToInt(event.delayMs*.001*currentSampleRate);scheduleDuck(event.target,event.hit);});
    // Replay enters at exactly the same point as a live keyboard. Everything downstream —
    // mapping, splits, modulation, MIDI FX and hardware — therefore sees the same performance.
    renderAuditionPhrase (liveInput, numSamples);
    injectReplayMidi (liveInput, numSamples);

    // This deliberately precedes every transport/song early-return. Retrospective capture
    // means "what I just played", not "what I played after remembering to press Play".
    midiJournal.appendBlock (liveInput, numSamples);

    // Modulation sources are observed at the same universal inlet as retrospective capture,
    // so standalone MIDI and MIDI arriving through the outer VST3 behave identically. These
    // events only report values; destination lookup and plug-in writes remain on the message
    // thread in InstrumentHostService.
    const ScopeGuard finishBlock { [this]
    {
        advanceLineKeys (std::numeric_limits<int>::max());
        firstTimedKey = nextTimedKey = endOfKeys = {};
        keysReadThrough = -1;
        blockCounter.fetch_add (1);
    } };
    for (auto it = liveInput.begin(); it != liveInput.end(); ++it)
    {
        const auto metadata = *it;
        if (metadata.numBytes > 3 || metadata.numBytes == 0 || metadata.data[0] >= 0xf0) continue;
        const auto message = metadata.getMessage();
        if (message.isAllNotesOff() || message.isAllSoundOff() || message.isNoteOn() || message.isNoteOff())
        {
            if (metadata.samplePosition <= 0)
                lineKeys.apply (message);
            else if (firstTimedKey == endOfKeys)
            {
                lineBlockStart = lineKeys;
                firstTimedKey = nextTimedKey = it;
                endOfKeys = liveInput.end();
            }
        }
        if (message.isNoteOn())
        {
            if(const auto* song=liveSong.load())
                for(const auto& [pattern,index]:song->noteDucks)
                {
                    const auto& lane=song->patterns[(size_t)pattern].lanes[(size_t)index];
                    if(!lane.isMuted() && lane.pitch==message.getNoteNumber() && (lane.sourceChannel==0 || lane.sourceChannel==message.getChannel()))
                        triggerDucks(lane,metadata.samplePosition,message.getVelocity());
                }
            pushEvent (OutEvent::Type::modulationSource, velocitySource,
                       message.getFloatVelocity(), message.getChannel(), message.getNoteNumber());
            pushEvent (OutEvent::Type::envelopeGate, 1, message.getFloatVelocity(),
                       message.getChannel(), message.getNoteNumber());
        }
        else if (message.isNoteOff())
            pushEvent (OutEvent::Type::envelopeGate, 0, 0.0f,
                       message.getChannel(), message.getNoteNumber());
        else if (message.isController())
            pushEvent (OutEvent::Type::modulationSource, midiCcSource,
                       (float) message.getControllerValue() / 127.0f,
                       message.getChannel(), message.getControllerNumber());
        else if (message.isChannelPressure())
            pushEvent (OutEvent::Type::modulationSource, channelPressureSource,
                       (float) message.getChannelPressureValue() / 127.0f,
                       message.getChannel());
        else if (message.isAftertouch())
            pushEvent (OutEvent::Type::modulationSource, polyAftertouchSource,
                       (float) message.getAfterTouchValue() / 127.0f,
                       message.getChannel(), message.getNoteNumber());
        else if (message.isPitchWheel())
            pushEvent (OutEvent::Type::modulationSource, pitchBendSource,
                       (float) message.getPitchWheelValue() / 16383.0f,
                       message.getChannel());
    }

    transport.consumeExternalClock (liveInput, currentSampleRate);

    const auto block = transport.advance (numSamples, currentSampleRate);
    lastBlock = block;   // the per-part arpeggiators read this window rather than their own

    if (panicRequested.exchange (false))
    {
        for(auto& key:repeatKeys)key.store(0);
        lineKeys = {};
        firstTimedKey = nextTimedKey = endOfKeys = {};
        flushNotes (-1, 0);
        cancelEmptyScene();
        for (auto& state : clips)
        {
            if (state.active)
                pushEvent (OutEvent::Type::clipStopped, (int) (&state - clips.data()), 0.0f);
            state.active = false;
            cancelPendingLaunch (state);
            state.stopAtPpq = -1.0;
            state.fillPatternIndex = -1;
            state.pendingFillPatternIndex = -2;
            state.fillAtPpq = -1.0;
        }
    }

    renderRepeats(block,numSamples);

    // A jump or a stop releases everything the engine is holding: no orphan notes, ever
    // (§18.8.13). The notes belong to this engine, so nothing else has to know.
    const bool jumped = transport.consumeJumped();
    if (jumped || block.justStopped)
        flushNotes (-1, 0);
    // Started or moved to before a block's own beginning: it begins here, not silently later.
    if (jumped || block.justStarted)
        for (auto& state : clips)
        {
            if (state.active && state.startPpq > block.startPpq) state.startPpq = block.startPpq;
            if (state.pending && block.justStarted) state.pendingLaunchPpq = std::min (state.pendingLaunchPpq, block.startPpq);
        }
    if (block.justStopped)
    {
        cancelEmptyScene();
    }

    handleCommands (block.startPpq);

    if (block.playing && pendingEmptySceneToken != 0
        && pendingEmptySceneAtPpq < block.endPpq)
    {
        pushEvent (OutEvent::Type::sceneApplied, pendingEmptySceneToken, 0.0f);
        pendingEmptySceneToken = 0;
        pendingEmptySceneAtPpq = -1.0;
    }

    const auto* song = liveSong.load();
    {
        auto pending=kitFifo.read(kitFifo.getNumReady());
        pending.forEach([&](int i){
            const auto& hit=kitQueue[(size_t)i];
            if(!song || !block.playing || hit.generation!=getGeneration() || !isPositiveAndBelow(hit.pattern,(int)song->patterns.size()))return;
            const auto& pattern=song->patterns[(size_t)hit.pattern];
            if(!isPositiveAndBelow(hit.lane,(int)pattern.lanes.size()))return;
            const auto& lane=pattern.lanes[(size_t)hit.lane];
            if(lane.isMuted())return;
            emitNote(lane.partIndex,-1,(std::uint8_t)lane.channel,(std::uint8_t)hit.pitch,(std::uint8_t)hit.velocity,
                block.startPpq+transport.getTempo()*.002,0,false,lane.chokeGroup,block.startPpq,hit.pattern);
        });
    }
    if (song == nullptr || ! block.playing)
        return;

    const int clipCount = std::min (maxClips, (int) song->clips.size());
    const auto naturalEnd = [&] (int i)
    {
        const auto& clip = song->clips[(size_t) i];
        const bool follows = clip.followAction != CompiledClip::FollowAction::none && clip.followAfterLoops > 0;
        if ((!follows && clip.loop) || !isPositiveAndBelow (clip.patternIndex, (int) song->patterns.size()))
            return std::numeric_limits<double>::infinity();
        const int loops = clip.loop ? clip.followAfterLoops : 1;
        const double length = std::max (0.0625, song->patterns[(size_t) clip.patternIndex].lengthPpq);
        return clips[(size_t) i].startPpq.load() + loops * length;
    };

    // Render up to the next change of clip ownership. A hardware callback can
    // straddle a beat and an offline buffer can contain an entire follow chain.
    for (double from = block.startPpq; from < block.endPpq - timingEpsilon;)
    {
        const auto offset = block.sampleFor (from, numSamples);
        for (int i = 0; i < clipCount; ++i)
        {
            auto& state = clips[(size_t) i];
            if (!state.active) continue;
            const bool stopped = state.stopAtPpq >= 0 && state.stopAtPpq <= from + timingEpsilon;
            if (!stopped && naturalEnd (i) > from + timingEpsilon) continue;
            const auto& clip = song->clips[(size_t) i];
            finishClip (i, *song, from, offset, !stopped && clip.followAfterLoops > 0
                                                 && (clip.loop || clip.followAfterLoops == 1));
        }

        double to = block.endPpq;
        for (int i = 0; i < clipCount; ++i)
        {
            auto& state = clips[(size_t) i];
            if (state.pending && state.pendingLaunchPpq <= from + timingEpsilon)
            {
                const auto token = state.sceneToken;
                applyLaunch (i, from - std::exchange (state.launchIntoPpq, 0.0), offset, token);
                if (token != 0 && std::none_of (clips.begin(), clips.begin() + i,
                    [token] (const ClipState& other) { return other.sceneToken == token; }))
                    pushEvent (OutEvent::Type::sceneApplied, token, 0.0f);
            }
            if (state.pending) to = std::min (to, state.pendingLaunchPpq);
            // Picked up past the end of a block that plays once: there is nothing left of it.
            if (state.active && naturalEnd (i) <= from + timingEpsilon) endClip (i, offset);
            if (!state.active) continue;
            to = std::min (to, naturalEnd (i));
            if (state.stopAtPpq >= 0) to = std::min (to, state.stopAtPpq);
        }
        captureFrom (liveInput, *song, block, from, to);
        for (int i = 0; i < clipCount; ++i)
            if (clips[(size_t) i].active)
                renderClip (i, *song, block, numSamples, from, to);

        for (int i = 0; i < chokeCount; ++i)
        {
            const auto& hit = chokeHits[(size_t) i];
            for (auto& note : sounding)
                if (note.active && note.chokePattern == hit.clip && note.chokeGroup == hit.group && note.onset < hit.beat)
                    note.releasePpq = std::min (note.releasePpq, hit.beat);
        }
        chokeCount = 0;
        auto window = block;
        window.endPpq = to;
        releaseDueNotes (window, numSamples);
        from = to;
    }

}

} // namespace conspire::perf
