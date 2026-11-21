#include "PerformanceEngine.h"

namespace ceditor::perf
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
    activeParts = juce::jlimit (0, maxParts, numParts);

    const auto bytes = (size_t) juce::jmax (512, blockSize * 4);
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

    if (ownedSong != nullptr)
        retiredSongs.push_back ({ std::move (ownedSong), blockCounter.load() });

    ownedSong = std::move (song);
    songGeneration.store (generation);
    liveSong.store (raw);   // the swap: one atomic store, nothing half-published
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
    const auto quantize = song != nullptr && juce::isPositiveAndBelow (clipIndex, (int) song->clips.size())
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

void PerformanceEngine::launchScene (const juce::Array<int>& clipIndices, bool stopOthers,
                                     Quantize quantize, int token)
{
    Command command;
    command.type = Command::Type::launchScene;
    command.quantize = quantize;
    command.stopOthers = stopOthers;
    command.token = token;

    for (const auto clipIndex : clipIndices)
        if (juce::isPositiveAndBelow (clipIndex, maxClips))
            command.clipMask[(size_t) (clipIndex / 64)] |= (juce::uint64) 1 << (clipIndex % 64);

    const auto scope = commandFifo.write (1);
    if (scope.blockSize1 > 0)
        commandSlots[(size_t) scope.startIndex1] = command;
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

bool PerformanceEngine::scheduleReplayMidi (const juce::MidiMessage& message,
                                            juce::int64 absoluteSample)
{
    const auto* data = message.getRawData();
    const auto size = message.getRawDataSize();
    if (data == nullptr || size < 1 || size > 3)
        return false;
    const auto statusClass = data[0] & 0xf0;
    if (statusClass < 0x80 || statusClass > 0xe0)
        return false;

    ReplayMidiEvent event;
    event.samplePosition = juce::jmax ((juce::int64) 0, absoluteSample);
    event.generation = replayGeneration.load (std::memory_order_acquire);
    event.packedMessage = (juce::uint32) size << 24;
    for (int i = 0; i < size; ++i)
        event.packedMessage |= (juce::uint32) data[i] << (8 * i);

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

void PerformanceEngine::injectReplayMidi (juce::MidiBuffer& input, int numSamples)
{
    const auto generation = replayGeneration.load (std::memory_order_acquire);
    const auto blockStart = midiJournal.currentSamplePosition();
    const auto blockEnd = blockStart + (juce::int64) juce::jmax (1, numSamples);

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
        const auto size = (int) ((packed >> 24) & 0xffu);
        const juce::uint8 bytes[] {
            (juce::uint8) packed,
            (juce::uint8) (packed >> 8),
            (juce::uint8) (packed >> 16)
        };
        const auto offset = (int) juce::jlimit ((juce::int64) 0,
                                                (juce::int64) juce::jmax (0, numSamples - 1),
                                                replayMidiPending.samplePosition - blockStart);
        input.addEvent (juce::MidiMessage (bytes, size, 0.0), offset);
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
    return juce::isPositiveAndBelow (clipIndex, maxClips) && clips[(size_t) clipIndex].active;
}

bool PerformanceEngine::isClipPending (int clipIndex) const noexcept
{
    return juce::isPositiveAndBelow (clipIndex, maxClips) && clips[(size_t) clipIndex].pending;
}

bool PerformanceEngine::isClipFillActive (int clipIndex) const noexcept
{
    return juce::isPositiveAndBelow (clipIndex, maxClips)
             && clips[(size_t) clipIndex].fillPatternIndex >= 0;
}

bool PerformanceEngine::isClipFillPending (int clipIndex) const noexcept
{
    return juce::isPositiveAndBelow (clipIndex, maxClips)
             && clips[(size_t) clipIndex].pendingFillPatternIndex != -2;
}

float PerformanceEngine::clipPhase (int clipIndex) const noexcept
{
    if (! isClipActive (clipIndex))
        return 0.0f;

    const auto* song = liveSong.load();
    if (song == nullptr || ! juce::isPositiveAndBelow (clipIndex, (int) song->clips.size()))
        return 0.0f;

    const auto& clip = song->clips[(size_t) clipIndex];
    if (! juce::isPositiveAndBelow (clip.patternIndex, (int) song->patterns.size()))
        return 0.0f;

    const auto length = song->patterns[(size_t) clip.patternIndex].lengthPpq;
    if (length <= 0.0)
        return 0.0f;

    const auto local = transport.getPositionPpq() - clips[(size_t) clipIndex].startPpq;
    if (local < 0.0)
        return 0.0f;

    return (float) (std::fmod (local, length) / length);
}

const juce::MidiBuffer& PerformanceEngine::stagingFor (int partIndex) const noexcept
{
    if (! juce::isPositiveAndBelow (partIndex, maxParts))
        return emptyStaging;
    return staging[(size_t) partIndex];
}

const juce::MidiBuffer& PerformanceEngine::postFxStagingFor (int partIndex) const noexcept
{
    if (! juce::isPositiveAndBelow (partIndex, maxParts))
        return emptyStaging;
    return postFxStaging[(size_t) partIndex];
}

void PerformanceEngine::applyLaunch (int clipIndex, double atPpq, int sceneToken)
{
    if (! juce::isPositiveAndBelow (clipIndex, maxClips))
        return;

    auto& state = clips[(size_t) clipIndex];

    // Relaunching a clip restarts it from the top of its pattern: that is what a player
    // pressing the pad twice means, and it keeps the phase predictable.
    if (state.active)
        flushNotes (clipIndex, 0);

    state.active = true;
    state.pending = false;
    state.startPpq = atPpq;
    state.stopAtPpq = -1.0;
    state.loopsPlayed = 0;
    state.sceneToken = sceneToken;
    state.fillPatternIndex = -1;
    state.pendingFillPatternIndex = -2;
    state.fillAtPpq = -1.0;
    state.lastGlide.fill (-1.0f);
    pushEvent (OutEvent::Type::clipStarted, clipIndex, 0.0f);
}

void PerformanceEngine::handleCommands (double positionPpq)
{
    Command command;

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
                if (juce::isPositiveAndBelow (command.index, maxClips))
                {
                    auto& state = clips[(size_t) command.index];
                    state.pending = true;
                    state.pendingLaunchPpq = boundary;
                    state.sceneToken = 0;
                }
                break;

            case Command::Type::stopClip:
                if (juce::isPositiveAndBelow (command.index, maxClips))
                {
                    auto& state = clips[(size_t) command.index];
                    if (state.active)
                        state.stopAtPpq = boundary;
                    state.pending = false;
                }
                break;

            case Command::Type::stopAll:
                pendingEmptySceneToken = 0;
                pendingEmptySceneAtPpq = -1.0;
                for (int i = 0; i < maxClips; ++i)
                {
                    auto& state = clips[(size_t) i];
                    state.pending = false;
                    if (state.active)
                        state.stopAtPpq = boundary;
                }
                break;

            case Command::Type::launchScene:
            {
                for (int i = 0; i < maxClips; ++i)
                {
                    const bool inScene = (command.clipMask[(size_t) (i / 64)]
                                            & ((juce::uint64) 1 << (i % 64))) != 0;
                    auto& state = clips[(size_t) i];

                    if (inScene)
                    {
                        state.pending = true;
                        state.pendingLaunchPpq = boundary;
                        state.sceneToken = command.token;
                    }
                    else if (command.stopOthers && state.active)
                    {
                        state.stopAtPpq = boundary;
                        state.pending = false;
                    }
                    else if (command.stopOthers)
                    {
                        state.pending = false;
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
                if (juce::isPositiveAndBelow (command.index, maxClips))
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

void PerformanceEngine::emitNote (int partIndex, int clipIndex, juce::uint8 channel,
                                  juce::uint8 note, juce::uint8 velocity, double releasePpq,
                                  int sampleOffset, bool postFx, int chokeGroup, double onset,int chokePattern)
{
    if (! juce::isPositiveAndBelow (partIndex, maxParts))
        return;

    // A retrigger of the same note on the same destination gets its predecessor's note-off
    // first: two note-ons and one note-off is how a hung note is born.
    for (auto& slot : sounding)
        if (slot.active && slot.partIndex == partIndex && slot.note == note
            && slot.channel == channel && slot.postFx == postFx)
        {
            auto& output = postFx ? postFxStaging[(size_t) partIndex]
                                  : staging[(size_t) partIndex];
            output.addEvent (juce::MidiMessage::noteOff (channel, note), sampleOffset);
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
        output.addEvent (juce::MidiMessage::noteOn (channel, note, velocity), sampleOffset);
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

        const auto offset = block.sampleFor (juce::jmax (slot.releasePpq, block.startPpq), numSamples);
        if (juce::isPositiveAndBelow (slot.partIndex, maxParts))
        {
            auto& output = slot.postFx ? postFxStaging[(size_t) slot.partIndex]
                                       : staging[(size_t) slot.partIndex];
            output.addEvent (juce::MidiMessage::noteOff (slot.channel, slot.note), offset);
        }
        slot.active = false;
    }
}

void PerformanceEngine::flushNotes (int clipIndex, int sampleOffset)
{
    for (auto& slot : sounding)
    {
        if (! slot.active)
            continue;
        if (clipIndex >= 0 && slot.clipIndex != clipIndex)
            continue;

        if (juce::isPositiveAndBelow (slot.partIndex, maxParts))
        {
            auto& output = slot.postFx ? postFxStaging[(size_t) slot.partIndex]
                                       : staging[(size_t) slot.partIndex];
            if(slot.bent)output.addEvent(juce::MidiMessage::pitchWheel(slot.channel,8192),sampleOffset);
            output.addEvent (juce::MidiMessage::noteOff (slot.channel, slot.note), sampleOffset);
        }
        slot.active = false;
    }
}

void PerformanceEngine::renderClip (int clipIndex, const CompiledSong& song,
                                    const Transport::BlockTime& block, int numSamples)
{
    auto& state = clips[(size_t) clipIndex];
    const auto& clip = song.clips[(size_t) clipIndex];

    if (! juce::isPositiveAndBelow (clip.patternIndex, (int) song.patterns.size()))
        return;

    const auto& basePattern = song.patterns[(size_t) clip.patternIndex];

    const auto clipStart = juce::jmax (block.startPpq, state.startPpq);
    auto clipEnd = block.endPpq;
    if (state.stopAtPpq >= 0.0)
        clipEnd = juce::jmin (clipEnd, state.stopAtPpq);
    if (clipEnd <= clipStart)
        return;

    const auto localStart = clipStart - state.startPpq;
    const auto localEnd = clipEnd - state.startPpq;

    // A clip that does not loop, or one that has served its follow count, ends at the top of
    // the loop after its last: the boundary is decided here, in musical time.
    const auto patternLength = juce::jmax (0.0625, basePattern.lengthPpq);
    const auto loopsAtEnd = (int) std::floor (localEnd / patternLength);
    if (loopsAtEnd > state.loopsPlayed)
    {
        state.loopsPlayed = loopsAtEnd;

        const bool doneLooping = ! clip.loop && state.loopsPlayed >= 1;
        const bool hasFollowAction = clip.followAction != CompiledClip::FollowAction::none;
        const bool doneFollowing = hasFollowAction && clip.followAfterLoops > 0
                                     && state.loopsPlayed >= clip.followAfterLoops;

        if (doneLooping || doneFollowing)
        {
            const auto boundary = state.startPpq + patternLength * (double) state.loopsPlayed;
            state.stopAtPpq = boundary;

            int nextClipIndex = -1;
            if (doneFollowing)
            {
                switch (clip.followAction)
                {
                    case CompiledClip::FollowAction::clip:
                        nextClipIndex = clip.followClipIndex;
                        break;
                    case CompiledClip::FollowAction::next:
                        if (song.clips.size() > 1)
                            nextClipIndex = (clipIndex + 1) % (int) song.clips.size();
                        break;
                    case CompiledClip::FollowAction::random:
                        if (song.clips.size() > 1)
                        {
                            const auto choices = (int) song.clips.size() - 1;
                            nextClipIndex = (int) (deterministicRoll (
                                clip.followSeed, state.loopsPlayed, clipIndex) % (juce::uint32) choices);
                            if (nextClipIndex >= clipIndex)
                                ++nextClipIndex; // choose among every clip except the current one
                        }
                        break;
                    case CompiledClip::FollowAction::none:
                    case CompiledClip::FollowAction::stop:
                        break;
                }
            }

            if (doneFollowing
                && juce::isPositiveAndBelow (nextClipIndex, (int) song.clips.size())
                && nextClipIndex < maxClips)
            {
                auto& next = clips[(size_t) nextClipIndex];
                next.pending = true;
                next.pendingLaunchPpq = boundary;
                next.sceneToken = 0;
            }

            clipEnd = juce::jmin (clipEnd, boundary);
        }
    }

    const auto patternFor = [&song, &basePattern] (int patternIndex) -> const CompiledPattern&
    {
        return juce::isPositiveAndBelow (patternIndex, (int) song.patterns.size())
                 ? song.patterns[(size_t) patternIndex] : basePattern;
    };
    const auto applyFillEdge = [this, clipIndex, &state]()
    {
        state.fillPatternIndex = state.pendingFillPatternIndex;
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
        applyFillEdge();

    if (state.pendingFillPatternIndex != -2
        && state.fillAtPpq > clipStart + timingEpsilon
        && state.fillAtPpq < clipEnd - timingEpsilon)
    {
        const auto edge = state.fillAtPpq;
        renderPatternWindow (clipIndex,song,
                             patternFor (state.fillPatternIndex >= 0 ? clip.fillPatternIndex : -1),
                             block, numSamples,
                             clipStart, edge, clip.bypassMidiFx);
        applyFillEdge();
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

void PerformanceEngine::renderPatternWindow (int clipIndex, const CompiledSong& song,const CompiledPattern& pattern,
                                              const Transport::BlockTime& block, int numSamples,
                                              double clipStart, double clipEnd, bool postFx)
{
    auto& state = clips[(size_t) clipIndex];
    const int energy = pattern.energy ? pattern.energy->load (std::memory_order_relaxed) : 0;
    if (clipEnd <= clipStart)
        return;

    for (size_t laneIndex = 0; laneIndex < pattern.lanes.size(); ++laneIndex)
    {
        const auto& lane = pattern.lanes[laneIndex];
        if(!lane.isMuted() && lane.follow && lane.ownSteering && juce::isPositiveAndBelow(lane.partIndex,maxParts))steerOnly[(size_t)lane.partIndex]=true;
        if (lane.isMuted() || lane.events.empty())
            continue;

        const bool isParameterLane = lane.type == LaneType::parameter;
        if (isParameterLane ? (lane.targetIndex < 0 && lane.gatePart<0) : lane.partIndex < 0)
            continue;   // unresolved: marked in the UI, silent here — never retargeted

        const auto laneLength = juce::jmax (0.0625, lane.lengthPpq);
        const double advance=lane.advanceMs*.001*currentSampleRate*block.ppqPerSample;
        const auto windowStart = clipStart - state.startPpq+(clipStart<=state.startPpq+timingEpsilon?0:advance);
        const auto windowEnd = juce::jmin (clipEnd, block.endPpq) - state.startPpq+advance;
        if(juce::isPositiveAndBelow(lane.gatePart,maxParts))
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
        const auto lastLoop = (int) std::floor (juce::jmax (windowStart, windowEnd - timingEpsilon)
                                                  / laneLength);

        for (int loop = firstLoop; loop <= lastLoop; ++loop)
        {
            const auto loopStartPpq = (double) loop * laneLength;
            const auto from = juce::jmax (windowStart, loopStartPpq) - loopStartPpq;
            const auto to = juce::jmin (windowEnd, loopStartPpq + laneLength) - loopStartPpq;

            for (const auto& event : lane.events)
            {
                if (event.ppq < from - timingEpsilon || event.ppq >= to - timingEpsilon)
                    continue;
                if(lane.erased && juce::isPositiveAndBelow(event.sourceStep,64) && (lane.erased->load(std::memory_order_relaxed)&(1ULL<<event.sourceStep)))continue;
                if (energy < event.minimumEnergy || !eventPlaysOnLoop (event, loop, (int) laneIndex))
                    continue;

                const auto absolute = juce::jmax(state.startPpq,state.startPpq+loopStartPpq+event.ppq-advance);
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
                            uint64_t latest=0;int keyDown=-1;
                            for(int key=lane.sourceLow;key<=lane.sourceHigh;++key)
                                for(int channel=0;channel<16;++channel)
                                    if((mask&(1u<<channel)) && ((lineHeld[(size_t)key]&(1u<<channel)) || lane.lineLatch)
                                        && lineOrder[(size_t)key][(size_t)channel]>latest)
                                    {keyDown=key;latest=lineOrder[(size_t)key][(size_t)channel];}
                            if(lane.follow==1 || keyDown<0 || !(lineHeld[(size_t)keyDown]&mask))
                            {if(keyDown>=0)
                                {
                                    pitch=juce::jlimit(0,127,pitch+keyDown-lane.lineRoot);
                                    if(lane.lineDiatonic)
                                    {
                                        const int mask=lane.minorScale?0x5ad:0xab5;
                                        const int pc=(pitch-lane.scaleRoot+132)%12;
                                        if(!(mask&(1<<pc)))pitch=juce::jmax(0,pitch-1);
                                    }
                                }}
                            else
                            {
                                int distance=128,best=pitch;
                                for(int key=lane.sourceLow;key<=lane.sourceHigh;++key)if(lineHeld[(size_t)key]&mask)
                                    for(int octave=-10;octave<=10;++octave)
                                    {
                                        const int n=key+12*octave;
                                        if(n>=0 && n<=127 && std::abs(n-pitch)<distance){best=n;distance=std::abs(n-pitch);}
                                    }
                                pitch=best;
                            }
                        }
                        emitNote (lane.partIndex, clipIndex, event.channel, (juce::uint8)pitch,
                                  (juce::uint8)juce::jlimit(1,127,event.data2*lane.drumLevel/100), absolute + event.durationPpq, offset, postFx,lane.chokeGroup,absolute,(int)(&pattern-song.patterns.data()));
                        }
                        break;

                    case CompiledEventType::controller:
                        if (juce::isPositiveAndBelow (lane.partIndex, maxParts))
                        {
                            auto& output = postFx ? postFxStaging[(size_t) lane.partIndex]
                                                  : staging[(size_t) lane.partIndex];
                            output.addEvent (
                                juce::MidiMessage::controllerEvent (event.channel, event.data1,
                                                                    event.data2), offset);
                        }
                        break;

                    case CompiledEventType::pitchBend:
                        if(juce::isPositiveAndBelow(lane.partIndex,maxParts))
                        {
                            auto& out=postFx?postFxStaging[(size_t)lane.partIndex]:staging[(size_t)lane.partIndex];
                            for(auto& note:sounding)if(note.active && note.clipIndex==clipIndex && note.partIndex==lane.partIndex && note.channel==event.channel)note.bent=event.value!=0;
                            out.addEvent(juce::MidiMessage::pitchWheel(event.channel,juce::jlimit(0,16383,8192+juce::roundToInt(event.value*8192))),offset);
                        }
                        break;
                    case CompiledEventType::parameter:
                        // Straight out to the message thread; the audio thread never touches
                        // a plug-in parameter object.
                        if(juce::isPositiveAndBelow(lane.gatePart,maxParts))
                        {gateBlocks[(size_t)lane.gatePart].add(offset,event.value>.5f);break;}
                        if(juce::isPositiveAndBelow(lane.targetIndex,(int)song.parameterTargets.size()))
                            song.parameterTargets[(size_t)lane.targetIndex].schedule(offset,event.value);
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
            const auto local = std::fmod (juce::jmax (0.0, windowEnd), laneLength);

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
                afterPpq = beforePpq + laneLength;

            const auto span = juce::jmax (1.0e-6, afterPpq - beforePpq);
            const auto t = juce::jlimit (0.0, 1.0, (local - beforePpq) / span);
            const auto value = (float) ((double) before->value * (1.0 - t) + (double) after->value * t);

            auto& last = state.lastGlide[laneIndex];
            if (std::abs (value - last) > 0.002f)
            {
                last = value;
                if (lane.type == LaneType::parameter)
                {
                    if(juce::isPositiveAndBelow(lane.targetIndex,(int)song.parameterTargets.size()))song.parameterTargets[(size_t)lane.targetIndex].schedule(0,value);
                    pushEvent (OutEvent::Type::parameterValue, lane.targetIndex, value, clipIndex);
                }
                else if (juce::isPositiveAndBelow (lane.partIndex, maxParts))
                {
                    const auto cc = (int) juce::jlimit (0, 127, juce::roundToInt (value * 127.0f));
                    auto& output = postFx ? postFxStaging[(size_t) lane.partIndex]
                                          : staging[(size_t) lane.partIndex];
                    output.addEvent (
                        juce::MidiMessage::controllerEvent (before->channel, before->data1, cc),
                        juce::jmax (0, numSamples - 1));
                }
            }
        }
    }
}

void PerformanceEngine::captureFrom (const juce::MidiBuffer& liveInput, const CompiledSong& song,
                                     const Transport::BlockTime& block, int numSamples)
{
    juce::ignoreUnused (numSamples);

    const auto clipIndex = captureClip.load();
    const auto laneIndex = captureLane.load();
    if (clipIndex < 0 || laneIndex < 0 || ! block.playing)
        return;
    if (! juce::isPositiveAndBelow (clipIndex, (int) song.clips.size()))
        return;

    const auto& clip = song.clips[(size_t) clipIndex];
    if (! juce::isPositiveAndBelow (clip.patternIndex, (int) song.patterns.size()))
        return;

    const auto& pattern = song.patterns[(size_t) clip.patternIndex];
    if (! juce::isPositiveAndBelow (laneIndex, (int) pattern.lanes.size()))
        return;

    const auto& lane = pattern.lanes[(size_t) laneIndex];
    const auto& state = clips[(size_t) clipIndex];
    if (! state.active)
        return;

    const auto stepPpq = 1.0 / (double) juce::jmax (1, lane.stepsPerBeat);
    const auto stepCount = juce::jmax (1, lane.stepCount);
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
        const auto local = std::fmod (juce::jmax (0.0, at - state.startPpq), laneLength);
        const auto stepIndex = ((int) std::llround (local / stepPpq)) % stepCount;

        pushEvent (OutEvent::Type::capturedNote, stepIndex, 0.0f, message.getNoteNumber(),
                   (int) message.getVelocity());
    }
}

void PerformanceEngine::scheduleDuck(int target,DuckHit hit)
{
    if(!juce::isPositiveAndBelow(target,maxParts) || hit.depth<=0)return;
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
        const int depth=juce::roundToInt(lane.duckLevels[i]*(1.-lane.duckStrength*.01*(1.-velocity/127.)));
        scheduleDuck(lane.duckTargets[i],{offset+juce::roundToInt(lane.advanceMs*.001*currentSampleRate),depth,lane.duckRelease,lane.duckAttackMs,lane.duckHoldMs,lane.duckReleaseMs});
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
            if(v.off>=0 && juce::isPositiveAndBelow(v.part,maxParts))
                staging[(size_t)v.part].addEvent(juce::MidiMessage::noteOff(v.channel,v.note),offset);
            v.off=-1;
        };
        if(v.key!=key){stop(0);v.key=key;}
        if(!key || !song)continue;
        const int p=(int)((key>>1)&65535),l=(int)((key>>17)&65535);
        if(!juce::isPositiveAndBelow(p,(int)song->patterns.size()) || !juce::isPositiveAndBelow(l,(int)song->patterns[(size_t)p].lanes.size())){stop(0);continue;}
        const auto& lane=song->patterns[(size_t)p].lanes[(size_t)l];
        if(lane.isMuted() || !juce::isPositiveAndBelow(lane.partIndex,maxParts)){stop(0);continue;}
        auto offset=[&](double beat){return juce::jlimit(0,samples-1,firstSample+(int)std::round((beat-start)/per));};
        if(v.off>=0 && v.off<end)stop(offset(v.off));
        const int rate=(int)((key>>40)&15),pressure=repeatPressure[i].load(),strength=pressure?pressure:(int)((key>>33)&127);
        for(int grid=(int)std::floor(start*rate)-1;grid<=(int)std::ceil(end*rate)+1;++grid)
        {
            if(grid<0 || lane.drumLevel==0)continue;
            int step=(grid*lane.stepsPerBeat/rate)%juce::jlimit(1,64,lane.stepCount);
            const double beat=(grid+((grid&1)?lane.swing*.5:0)+lane.repeatNudge[(size_t)step])/rate;
            if(beat<start || beat>=end)continue;
            const int at=offset(beat);
            stop(at);v.part=lane.partIndex;v.note=lane.pitch;v.channel=lane.channel;
            staging[(size_t)v.part].addEvent(juce::MidiMessage::noteOn(v.channel,v.note,(juce::uint8)juce::jlimit(1,127,strength*lane.drumLevel/100)),at);
            if(lane.duckPads)triggerDucks(lane,at,strength);
            v.off=beat+.42/rate;if(v.off<end)stop(offset(v.off));
        }
    }
}

void PerformanceEngine::processBlock (int numSamples, juce::MidiBuffer& liveInput)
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
    queued.forEach([&](int i){auto event=pendingDuckHits[(size_t)i];event.hit.offset=juce::roundToInt(event.delayMs*.001*currentSampleRate);scheduleDuck(event.target,event.hit);});
    // Replay enters at exactly the same point as a live keyboard. Everything downstream —
    // mapping, splits, modulation, MIDI FX and hardware — therefore sees the same performance.
    injectReplayMidi (liveInput, numSamples);

    // This deliberately precedes every transport/song early-return. Retrospective capture
    // means "what I just played", not "what I played after remembering to press Play".
    midiJournal.appendBlock (liveInput, numSamples);

    // Modulation sources are observed at the same universal inlet as retrospective capture,
    // so standalone MIDI and MIDI arriving through the outer VST3 behave identically. These
    // events only report values; destination lookup and plug-in writes remain on the message
    // thread in InstrumentHostService.
    for (const auto metadata : liveInput)
    {
        const auto message = metadata.getMessage();
        if(message.isAllNotesOff()||message.isAllSoundOff()){lineHeld={};lineOrder={};lastLineKey=-1;}
        else if(message.isNoteOn()){lineOrder[(size_t)message.getNoteNumber()][(size_t)message.getChannel()-1]=++lineSerial;lineHeld[(size_t)message.getNoteNumber()] |= (1u<<(message.getChannel()-1));lastLineKey=message.getNoteNumber();}
        else if(message.isNoteOff())
        {
            lineHeld[(size_t)message.getNoteNumber()] &= ~(1u<<(message.getChannel()-1));
            if(lastLineKey>=0 && !lineHeld[(size_t)lastLineKey])
            {lastLineKey=-1;for(int i=127;i>=0;--i)if(lineHeld[(size_t)i]){lastLineKey=i;break;}}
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
    blockCounter.fetch_add (1);

    if (panicRequested.exchange (false))
    {
        for(auto& key:repeatKeys)key.store(0);
        lineHeld={};lineOrder={};lastLineKey=-1;
        flushNotes (-1, 0);
        pendingEmptySceneToken = 0;
        pendingEmptySceneAtPpq = -1.0;
        for (auto& state : clips)
        {
            if (state.active)
                pushEvent (OutEvent::Type::clipStopped, (int) (&state - clips.data()), 0.0f);
            state.active = false;
            state.pending = false;
            state.stopAtPpq = -1.0;
            state.fillPatternIndex = -1;
            state.pendingFillPatternIndex = -2;
            state.fillAtPpq = -1.0;
        }
    }

    renderRepeats(block,numSamples);

    // A jump or a stop releases everything the engine is holding: no orphan notes, ever
    // (§18.8.13). The notes belong to this engine, so nothing else has to know.
    if (transport.consumeJumped() || block.justStopped)
        flushNotes (-1, 0);
    if (block.justStopped)
    {
        pendingEmptySceneToken = 0;
        pendingEmptySceneAtPpq = -1.0;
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
            if(!song || !block.playing || hit.generation!=getGeneration() || !juce::isPositiveAndBelow(hit.pattern,(int)song->patterns.size()))return;
            const auto& pattern=song->patterns[(size_t)hit.pattern];
            if(!juce::isPositiveAndBelow(hit.lane,(int)pattern.lanes.size()))return;
            const auto& lane=pattern.lanes[(size_t)hit.lane];
            if(lane.isMuted())return;
            emitNote(lane.partIndex,-1,(juce::uint8)lane.channel,(juce::uint8)hit.pitch,(juce::uint8)hit.velocity,
                block.startPpq+transport.getTempo()*.002,0,false,lane.chokeGroup,block.startPpq,hit.pattern);
        });
    }
    if (song == nullptr || ! block.playing)
        return;

    // Pending launches whose boundary lands inside this block become active now.
    for (int i = 0; i < (int) song->clips.size() && i < maxClips; ++i)
    {
        auto& state = clips[(size_t) i];
        if (! state.pending)
            continue;

        if (state.pendingLaunchPpq < block.endPpq)
        {
            const auto token = state.sceneToken;
            applyLaunch (i, juce::jmax (state.pendingLaunchPpq, block.startPpq), token);
            if (token != 0)
            {
                // Announce once per scene, not once per clip: the first clip of the scene to
                // land is the instant the scene took effect.
                bool alreadyAnnounced = false;
                for (int j = 0; j < i; ++j)
                    alreadyAnnounced = alreadyAnnounced || clips[(size_t) j].sceneToken == token;
                if (! alreadyAnnounced)
                    pushEvent (OutEvent::Type::sceneApplied, token, 0.0f);
            }
        }
    }

    captureFrom (liveInput, *song, block, numSamples);

    for (int i = 0; i < (int) song->clips.size() && i < maxClips; ++i)
    {
        auto& state = clips[(size_t) i];
        if (! state.active)
            continue;

        renderClip (i, *song, block, numSamples);

        // A stop that falls inside this block ends the clip here, with its notes released at
        // the same instant rather than at the end of the buffer.
        if (state.stopAtPpq >= 0.0 && state.stopAtPpq < block.endPpq)
        {
            const auto offset = block.sampleFor (juce::jmax (state.stopAtPpq, block.startPpq),
                                                 numSamples);
            flushNotes (i, offset);
            state.active = false;
            state.stopAtPpq = -1.0;
            state.fillPatternIndex = -1;
            state.pendingFillPatternIndex = -2;
            state.fillAtPpq = -1.0;
            pushEvent (OutEvent::Type::clipStopped, i, 0.0f);
        }
    }
    for(int i=0;i<chokeCount;++i)
    {
        const auto& hit=chokeHits[(size_t)i];
        for(auto& note:sounding)if(note.active && note.chokePattern==hit.clip && note.chokeGroup==hit.group && note.onset<hit.beat)
            note.releasePpq=juce::jmin(note.releasePpq,hit.beat);
    }
    releaseDueNotes (block, numSamples);

}

} // namespace ceditor::perf
