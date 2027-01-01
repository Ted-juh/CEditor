#include "cp/CompiledPattern.h"
#include <algorithm>
#include <cstdlib>

namespace conspire::perf
{

namespace
{
    /** Where a step lands, in quarter notes from the top of the lane's loop, once swing and
        microtiming have had their say. Swing delays the odd steps of the lane's own grid,
        which is what every groove box means by it. */
    double stepPosition (int stepIndex, double stepPpq, float swing, float microtiming) noexcept
    {
        auto position = (double) stepIndex * stepPpq;
        if (swing > 0.0f && (stepIndex % 2) == 1)
            position += stepPpq * (double) swing * 0.5;
        position += (double) microtiming * stepPpq;
        return std::max (0.0, position);
    }

    /** How long a note runs: its gate, plus every tied step that follows it. A tie is the
        editor's way of saying "and hold", so it belongs in the duration, not in playback. */
    double noteDuration (const Lane& lane, int stepIndex, double stepPpq) noexcept
    {
        const auto& step = lane.steps[(size_t) (stepIndex)];
        auto duration = (double) step.gate * stepPpq;

        for (int next = stepIndex + 1; next < (int) lane.steps.size(); ++next)
        {
            const auto& following = lane.steps[(size_t) (next)];
            if (! following.tie)
                break;
            duration += stepPpq;
        }

        return std::max (stepPpq * 0.02, duration);
    }

    int laneRollSalt (const Lane& lane) noexcept
    {
        return hashCode (lane.variationSourceLaneId.empty() ? lane.laneId : lane.variationSourceLaneId);
    }

    void linkStepLocks (CompiledPattern& pattern, const std::vector<const Lane*>& rows)
    {
        for (size_t i = 0; i < rows.size(); ++i)
        {
            const auto& sourceId = rows[i]->lockSourceLaneId;
            if (sourceId.empty()) continue;
            auto& locks = pattern.lanes[i];
            auto found = std::find_if (rows.begin(), rows.end(), [&] (const Lane* lane)
            { return lane->laneId == sourceId && lane->lockSourceLaneId.empty(); });
            if (found == rows.end()) { locks.events.clear(); continue; }

            locks.lockTriggerIndex = (int) (found - rows.begin());
            auto& trigger = pattern.lanes[(size_t) locks.lockTriggerIndex];
            locks.muted |= trigger.muted;
            locks.liveMuted = trigger.liveMuted;
            locks.erased = trigger.erased;
            locks.lengthPpq = trigger.lengthPpq;
            locks.glide = false;
            std::vector<const CompiledEvent*> onsets ((size_t) trigger.stepCount);
            for (const auto& e : trigger.events)
            {
                if (! isPositiveAndBelow (e.sourceStep, trigger.stepCount)) continue;
                if ((trigger.type == LaneType::note || trigger.type == LaneType::chord || trigger.type == LaneType::drum)
                     && e.type != CompiledEventType::note) continue;
                auto& onset = onsets[(size_t) e.sourceStep];
                if (onset == nullptr && (*found)->steps[e.sourceStep].active) onset = &e;
            }
            std::erase_if (locks.events, [&] (const CompiledEvent& e)
            {
                return ! isPositiveAndBelow (e.sourceStep, trigger.stepCount) || onsets[(size_t) e.sourceStep] == nullptr;
            });
            for (auto& event : locks.events)
            {
                const auto* onset = onsets[(size_t) event.sourceStep];
                event.ppq = onset->ppq;
                event.probability = onset->probability;
                event.conditionEvery = onset->conditionEvery;
                event.conditionOffset = onset->conditionOffset;
                event.seed = onset->seed;
                event.minimumEnergy = onset->minimumEnergy;
            }
            // A locked chord or ratchet is one trigger. Every attack on that trigger shares
            // the decision that sends the lock, including its first attack.
            for (auto& e : trigger.events)
                if (isPositiveAndBelow (e.sourceStep, trigger.stepCount))
                    if (const auto* lockStep = rows[i]->findStep (e.sourceStep); lockStep && lockStep->active)
                        if (const auto* onset = onsets[(size_t) e.sourceStep])
                            e.seed = onset->seed;
            std::stable_sort (locks.events.begin(), locks.events.end(),
                [] (const auto& a, const auto& b) { return a.ppq < b.ppq; });
        }
    }

    void addNoteEvents (CompiledLane& compiled, const Lane& lane, const Pattern& pattern,
                        int stepIndex, int noteNumber, double stepPpq)
    {
        const auto& step = lane.steps[(size_t) (stepIndex)];
        const auto base = stepPosition (stepIndex, stepPpq, pattern.swing, step.microtiming);
        const auto ratchets = clampTo (1, 8, step.ratchets);
        auto full = noteDuration (lane, stepIndex, stepPpq);
        if(lane.type==LaneType::note && step.slide && lane.lineGlide!="bend")
        {
            const auto* next=lane.findStep(stepIndex+1);
            if (next && next->active && !next->tie)
            {
                const auto target = stepPosition (stepIndex + 1, stepPpq, pattern.swing, next->microtiming);
                full = std::max (full, target - base + stepPpq * 0.08);
            }
        }
        // Ratchets share the step: each retrigger gets its slice, gated like the original.
        const auto slice = stepPpq / (double) ratchets;
        const auto duration = ratchets > 1 ? std::min (full, slice * 0.9) : full;

        const auto stepSalt = (std::uint32_t) laneRollSalt (lane) + (std::uint32_t) noteNumber * 31u;
        const auto stepSeed = deterministicRoll (pattern.seed, stepIndex, (int) stepSalt);
        for (int r = 0; r < ratchets; ++r)
        {
            CompiledEvent event;
            if (lane.type == LaneType::note && lane.lineGlide == "cc")
            {
                const auto* previous = lane.findStep (stepIndex - 1);
                event.portamento = r == 0 && previous && previous->active && !previous->tie && previous->slide
                    ? clampTo (1, 127, roundToInt (previous->gate * 64)) : 0;
            }
            event.sourceStep=stepIndex;
            event.ppq = base + slice * (double) r;
            event.durationPpq = duration;
            event.type = CompiledEventType::note;
            event.channel = (std::uint8_t) clampTo (1, 16, lane.channel);
            event.data1 = (std::uint8_t) clampTo (0, 127, noteNumber);
            event.data2 = (std::uint8_t) clampTo (1, 127, step.velocity + (lane.type==LaneType::note && step.accent?lane.lineAccent:0));
            event.probability = (std::uint8_t) clampTo (0, 100, step.probability);
            event.conditionEvery = (std::uint8_t) clampTo (1, 16, step.conditionEvery);
            event.conditionOffset = (std::uint8_t) clampTo (0, 15, step.conditionOffset);
            // Each event rolls its own dice, but from the pattern's seed: reproducible, and
            // not correlated between steps the way a single stream would be.
            event.seed = r == 0 ? stepSeed : deterministicRoll (pattern.seed, stepIndex, (int) (stepSalt + (unsigned) r * 7u));
            if (pattern.energyEnabled && (lane.type == LaneType::drum || (pattern.energyLines && lane.type==LaneType::note)))
            {
                const bool onBeat = stepIndex % lane.stepsPerBeat == 0;
                if (!onBeat || (lane.type==LaneType::drum && step.velocity < 100))
                {
                    const int priority = step.velocity < 65 ? 0 : onBeat ? 65 : stepIndex % 2 == 0 ? 42 : 20;
                    event.minimumEnergy = -1 - priority - (int)(stepSeed % 18u);
                }
            }
            compiled.events.push_back (event);
        }
    }
}

int followedNote (int note, SongRole::Follow follow, const CompiledChord& chord) noexcept
{
    const auto has = [&chord] (int pitch) { return (chord.classes & (1 << ((pitch % 12 + 12) % 12))) != 0; };
    if (follow == SongRole::Follow::off || chord.classes == 0) return note;
    if (follow == SongRole::Follow::nearest)
    {
        for (int away = 0; away <= 6; ++away)
        {
            if (note - away >= 0 && has (note - away)) return note - away;
            if (note + away <= 127 && has (note + away)) return note + away;
        }
        return note;
    }
    const int degree = note % 12;
    int plays = degree;
    // The chord's own third, fifth and seventh; every other note keeps its distance to the root.
    const auto first = [&] (std::initializer_list<int> choices)
    {
        for (const int choice : choices)
            if (has (chord.root + choice)) { plays = choice; return; }
    };
    if (degree == 3)       first ({ 3, 4, 5, 2 });
    else if (degree == 4)  first ({ 4, 3, 5, 2 });
    else if (degree == 7)  first ({ 7, 6, 8 });
    else if (degree == 10) first ({ 10, 11, 9 });
    else if (degree == 11) first ({ 11, 10, 9 });
    // To the nearer side, so a line stays in the register it was written in.
    const int up = chord.root > 6 ? chord.root - 12 : chord.root;
    return clampTo (0, 127, note - degree + up + plays);
}

std::unique_ptr<CompiledSong> compileSong (const std::vector<Pattern>& patterns,
                                           const std::vector<Clip>& clips,
                                           const CompileContext& context)
{
    auto song = std::make_unique<CompiledSong>();
    song->patterns.reserve ((size_t) patterns.size());

    for (const auto& pattern : patterns)
    {
        CompiledPattern compiledPattern;
        if (pattern.energyEnabled)
            compiledPattern.energy = std::make_shared<std::atomic<int>> (pattern.energy);
        compiledPattern.patternId = pattern.patternId;
        compiledPattern.lengthPpq = pattern.lengthPpq();

        for (const auto& lane : pattern.lanes)
        {
            if (lane.type != LaneType::chord) continue;
            compiledPattern.chordsLengthPpq = lane.lengthPpq();
            for (int i = 0; i < std::min ((int) lane.steps.size(), lane.stepCount); ++i)
            {
                const auto& step = lane.steps[(size_t) i];
                if (! step.active || step.tie) continue;
                auto notes = step.chordNotes;
                notes.push_back (step.note);
                CompiledChord chord;
                chord.ppq = (double) i / std::max (1, lane.stepsPerBeat);
                chord.root = MidiFxSettings::chordRootOf (notes);
                for (const int note : notes) chord.classes |= (std::uint16_t) (1 << (note % 12));
                compiledPattern.chords.push_back (chord);
            }
            break;
        }

        std::vector<const Lane*> playbackLanes;
        for(const auto& row:pattern.lanes)playbackLanes.push_back(&row);
        for(const auto& other:patterns)if(other.patternId!=pattern.patternId)
            for(const auto& shared:other.lanes)
            {
                if(shared.type!=LaneType::parameter || shared.fxSharedPart.empty() || ! shared.lockSourceLaneId.empty())continue;
                if(std::none_of(pattern.lanes.begin(),pattern.lanes.end(),[&](const Lane& row){return row.targetPartId==shared.fxSharedPart;}))continue;
                if(std::none_of(playbackLanes.begin(),playbackLanes.end(),[&](const Lane* row){
                    return row->type==LaneType::parameter && row->targetId==shared.targetId && row->parameterId==shared.parameterId;
                }))playbackLanes.push_back(&shared);
            }
        for (const auto* row : playbackLanes)
        {
            const auto& lane=*row;
            CompiledLane compiled;
            compiled.type = lane.type;
            if(lane.type==LaneType::drum)compiled.liveMuted=std::make_shared<std::atomic<bool>>(false);
            if(lane.type==LaneType::drum)compiled.erased=std::make_shared<std::atomic<uint64_t>>(0);
            compiled.duckPads=lane.duckPads;compiled.lineLatch=lane.lineLatch;compiled.lineDiatonic=lane.lineDiatonic;compiled.ownSteering=lane.lineSource.empty() || lane.lineSource==lane.targetPartId;
            compiled.drumLevel=lane.type==LaneType::drum?lane.drumLevel:100;
            compiled.chokeGroup=lane.type==LaneType::drum?lane.chokeGroup:0;
            compiled.pitch=lane.drumNote;compiled.channel=lane.channel;compiled.swing=pattern.swing;
            for(int i=0;i<std::min (64, (int) lane.steps.size());++i)compiled.repeatNudge[(size_t)i]=lane.steps[i].microtiming;
            if(lane.type==LaneType::note)
            {
                compiled.follow=lane.lineFollow=="key"?1:lane.lineFollow=="chord"?2:0;
                compiled.lineRoot=lane.lineRoot;
            }
            compiled.lengthPpq = lane.lengthPpq();
            compiled.stepCount = std::max (1, lane.stepCount);
            compiled.stepsPerBeat = std::max (1, lane.stepsPerBeat);
            if (lane.type==LaneType::drum && ! lane.duckPartId.empty() && context.partIndexFor)
            {
                compiled.duckPart=context.partIndexFor(lane.duckPartId);
                if(compiled.duckPart>=0)compiled.duckTargets.push_back(compiled.duckPart);
                for(const auto& id:lane.duckExtra)
                {
                    const int index=context.partIndexFor(id);
                    if(index>=0 && std::find(compiled.duckTargets.begin(),compiled.duckTargets.end(),index)==compiled.duckTargets.end())
                        compiled.duckTargets.push_back(index);
                }
                for(int target:compiled.duckTargets)
                {
                    int depth=lane.duckDepthDb;
                    for(const auto& [id,db]:lane.duckLevels)if(context.partIndexFor(id)==target)depth=db;
                    compiled.duckLevels.push_back(depth);
                }
                compiled.duckStrength=lane.duckStrength;compiled.duckNotes=lane.duckNotes;compiled.duckReleaseMs=lane.duckReleaseMs;
                compiled.duckAttackMs=lane.duckAttackMs;compiled.duckHoldMs=lane.duckHoldMs;
                compiled.duckDepth=lane.duckDepthDb;compiled.duckRelease=lane.duckReleaseSteps;
            }
            compiled.muted = lane.muted;
            compiled.glide = lane.glide;

            if(lane.type==LaneType::parameter && lane.parameterId=="@stepGate" && context.partIndexFor)
                compiled.gatePart=context.partIndexFor(lane.targetId);
            if (lane.type == LaneType::parameter)
            {
                // An automation lane resolves to a row, or to nothing — and "nothing" is a
                // marked lane that plays silence, never a lane retargeted by name.
                const bool resolves = context.parameterResolves != nullptr
                                        && context.parameterResolves (lane.targetId, lane.parameterId,
                                                                      lane.targetCeId);
                if (resolves)
                {
                    compiled.targetIndex = (int) song->parameterTargets.size();
                    auto& target = song->parameterTargets.emplace_back();
                    target.targetId = lane.targetId;
                    target.parameterId = lane.parameterId;
                    target.relative = lane.fxRelative;
                    target.restore = lane.fxReturn;
                    target.range = lane.fxRange;
                }
            }
            else
            {
                compiled.partIndex = context.partIndexFor != nullptr
                                       ? context.partIndexFor (lane.targetPartId) : -1;
            }

            const Lane* donor=nullptr;
            if(pattern.energyEnabled && ! pattern.energyDonor.empty())
                for(const auto& other:patterns) if(other.patternId==pattern.energyDonor)
                    for(const auto& candidate:other.lanes)
                        if(candidate.type==LaneType::drum && candidate.drumNote==lane.drumNote && candidate.targetPartId==lane.targetPartId && candidate.channel==lane.channel && candidate.stepsPerBeat==lane.stepsPerBeat)
                        {donor=&candidate;break;}
            const auto stepPpq = 1.0 / (double) std::max (1, lane.stepsPerBeat);

            for (int i = 0; i < (int) lane.steps.size(); ++i)
            {
                const auto& step = lane.steps[(size_t) (i)];
                if (pattern.energyEnabled && lane.type == LaneType::drum && !step.active && !step.tie)
                {
                    // Insert a quiet midpoint only between two written hits, including across the loop.
                    const int size = (int) lane.steps.size();
                    const auto& before = lane.steps[(size_t) ((i + size - 1) % size)];
                    const auto& after = lane.steps[(size_t) ((i + 1) % size)];
                    const auto* extra=donor?donor->findStep(i%std::max(1,donor->stepCount)):nullptr;
                    if ((extra && extra->active) || (pattern.energyDonor.empty() && before.active && after.active && size > 2))
                    {
                        CompiledEvent ghost;
                        ghost.sourceStep=i;
                        ghost.minimumEnergy = 1 + (int) (deterministicRoll (pattern.seed,i,lane.drumNote) % 100);
                        ghost.ppq = stepPosition (i, stepPpq, pattern.swing, 0);
                        ghost.durationPpq = stepPpq * 0.45;
                        ghost.channel = (std::uint8_t) lane.channel;
                        ghost.data1 = (std::uint8_t) lane.drumNote;
                        ghost.data2 = (std::uint8_t) clampTo (1, 127, (before.velocity + after.velocity) / 4);
                        if(extra)
                        {
                            ghost.minimumEnergy=clampTo(1,100,101-extra->velocity*100/127);
                            ghost.data2=(std::uint8_t)extra->velocity;ghost.durationPpq=stepPpq*extra->gate;
                            ghost.ppq=stepPosition(i,stepPpq,pattern.swing,extra->microtiming);
                        }
                        compiled.events.push_back (ghost);
                    }
                }
                if(compiled.gatePart>=0)
                {
                    CompiledEvent edge;edge.ppq=stepPosition(i,stepPpq,pattern.swing,step.microtiming);
                    edge.type=CompiledEventType::parameter;edge.value=step.active?1.f:0.f;
                    compiled.events.push_back(edge);continue;
                }
                if (! step.active || step.tie)
                    continue;   // a tie is duration on the step before it, never an event

                switch (lane.type)
                {
                    case LaneType::note:
                        if(lane.lineGlide=="bend" && step.slide)
                        {
                            const auto* next=lane.findStep(i+1);
                            if(next && next->active && std::abs(next->note-step.note)<=lane.bendRange)
                            {
                                const double start=stepPosition(i,stepPpq,pattern.swing,step.microtiming);
                                const double end=stepPosition(i+1,stepPpq,pattern.swing,next->microtiming);
                                const double duration=std::max(.001,std::min(end-start,stepPpq*(double)step.gate));
                                for(int j=0;j<=16;++j)
                                {
                                    CompiledEvent e;e.type=CompiledEventType::pitchBend;e.channel=(std::uint8_t)lane.channel;
                                    e.ppq=start+duration*j/16.;e.value=j==16?0.f:(float)(next->note-step.note)/lane.bendRange*j/15.f;
                                    e.seed=deterministicRoll(pattern.seed,i,step.note*31+laneRollSalt (lane));
                                    e.conditionEvery=(std::uint8_t)step.conditionEvery;e.conditionOffset=(std::uint8_t)step.conditionOffset;e.probability=(std::uint8_t)step.probability;
                                    compiled.events.push_back(e);
                                }
                            }
                        }
                        addNoteEvents (compiled, lane, pattern, i, step.note, stepPpq);
                        break;

                    case LaneType::drum:
                        addNoteEvents (compiled, lane, pattern, i, lane.drumNote, stepPpq);
                        break;

                    case LaneType::chord:
                    {
                        addNoteEvents (compiled, lane, pattern, i, step.note, stepPpq);
                        for (const auto extra : step.chordNotes)
                            if (extra != step.note)
                                addNoteEvents (compiled, lane, pattern, i, extra, stepPpq);
                        break;
                    }

                    case LaneType::cc:
                    case LaneType::parameter:
                    {
                        CompiledEvent event;
                        event.sourceStep = i;
                        event.ppq = stepPosition (i, stepPpq, pattern.swing, step.microtiming);
                        event.type = lane.type == LaneType::cc ? CompiledEventType::controller
                                                               : CompiledEventType::parameter;
                        event.channel = (std::uint8_t) clampTo (1, 16, lane.channel);
                        event.data1 = (std::uint8_t) clampTo (0, 127, lane.ccNumber);
                        event.data2 = (std::uint8_t) clampTo (0, 127,
                                                                  roundToInt (step.value * 127.0f));
                        event.value = clampTo (0.0f, 1.0f, step.value);
                        event.probability = (std::uint8_t) clampTo (0, 100, step.probability);
                        event.conditionEvery = (std::uint8_t) clampTo (1, 16, step.conditionEvery);
                        event.conditionOffset = (std::uint8_t) clampTo (0, 15, step.conditionOffset);
                        event.seed = deterministicRoll (pattern.seed, i, laneRollSalt (lane));
                        compiled.events.push_back (event);
                        break;
                    }
                }
            }

            std::stable_sort (compiled.events.begin(), compiled.events.end(),
                              [] (const CompiledEvent& a, const CompiledEvent& b)
                              { return a.ppq < b.ppq; });

            compiledPattern.lanes.push_back (std::move (compiled));
        }

        linkStepLocks (compiledPattern, playbackLanes);

        for(int amount:{-100,-50,0,50,100})
        {
            uint64_t mask=0;
            for(const auto& lane:compiledPattern.lanes)for(const auto& event:lane.events)
                if(event.type==CompiledEventType::note && event.minimumEnergy<=amount && isPositiveAndBelow(event.sourceStep,64))
                    mask|=uint64_t(1)<<event.sourceStep;
            std::string steps;for(int i=0;i<64;++i)steps+=mask&(uint64_t(1)<<i)?"1":"0";
            compiledPattern.energyPreviews.push_back(steps);
        }
        for(int i=0;i<(int)compiledPattern.lanes.size();++i)
            if(compiledPattern.lanes[(size_t)i].duckNotes && !compiledPattern.lanes[(size_t)i].duckTargets.empty())
                song->noteDucks.emplace_back((int)song->patterns.size(),i);
        song->patterns.push_back (std::move (compiledPattern));
    }

    song->clips.reserve ((size_t) clips.size());
    for (const auto& clip : clips)
    {
        CompiledClip compiled;
        compiled.clipId = clip.clipId;
        compiled.patternIndex = song->indexOfPattern (clip.patternId);
        compiled.fillPatternIndex = song->indexOfPattern (clip.fillPatternId);
        compiled.launchQuantize = clip.launchQuantize;
        compiled.loop = clip.loop;
        if (! clip.trackId.empty() && context.songRoleFor) compiled.role = context.songRoleFor (clip.trackId);
        compiled.bypassMidiFx = clip.frozenMidi;
        compiled.followAfterLoops = clip.followAfterLoops;
        const auto action = (clip.followAction.empty() || clip.followAction == "none")
                              && ! clip.followClipId.empty() && clip.followAfterLoops > 0
                              ? std::string ("clip") : clip.followAction;
        if (action == "clip")        compiled.followAction = CompiledClip::FollowAction::clip;
        else if (action == "next")   compiled.followAction = CompiledClip::FollowAction::next;
        else if (action == "random") compiled.followAction = CompiledClip::FollowAction::random;
        else if (action == "stop" || (action.empty() && clip.followAfterLoops > 0))
            compiled.followAction = CompiledClip::FollowAction::stop;
        compiled.followSeed = (std::uint32_t) std::max (1, std::abs (hashCode (clip.clipId)));
        song->clips.push_back (std::move (compiled));
    }

    // Follow targets resolve after every clip exists, so a clip may follow one declared later.
    for (size_t i = 0; i < song->clips.size(); ++i)
        song->clips[i].followClipIndex = song->indexOfClip (clips[(size_t) ((int) i)].followClipId);

    return song;
}

} // namespace conspire::perf
