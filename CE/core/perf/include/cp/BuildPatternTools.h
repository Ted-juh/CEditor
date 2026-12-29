#pragma once
#include "PerfSupport.h"
#include "PracticeScore.h"

#include <cr/PatternModel.h>

#include <cb/Result.h>
#include <cb/Uuid.h>

#include <cmath>
#include <map>
#include <string>

namespace conspire::perf
{
inline std::string drumName(int pitch)
{
    if (const auto* name = MidiMessage::getRhythmInstrumentName(pitch))
        if (*name) return name;
    return "Note " + std::to_string(pitch);
}

inline Lane drumLane(int pitch, const std::string& part, int channel)
{
    Lane lane;
    lane.laneId = cb::uuid();
    lane.type = LaneType::drum;
    lane.drumNote = pitch;
    lane.name = drumName(pitch);
    lane.targetPartId = part;
    lane.channel = channel;
    lane.resizeSteps();
    return lane;
}

inline bool doublePattern(Pattern& pattern)
{
    if (pattern.lanes.empty()) return false;
    for (const auto& lane : pattern.lanes)
        if (lane.stepCount < 1 || lane.stepCount > 32) return false;
    for (auto& lane : pattern.lanes)
    {
        lane.resizeSteps();
        const auto original = lane.steps;
        lane.steps.insert(lane.steps.end(), original.begin(), original.end());
        lane.stepCount *= 2;
    }
    return true;
}

// Import whole measures. Build a fresh pattern so cancelling or an invalid range never edits one.
inline cb::Result importDrumBars(const practice::Score& score, const practice::Track& track, int first,
                                  int bars, int rate, bool keepFeel, const std::string& part, Pattern& result,
                                  int* collisions=nullptr, bool even=false, bool melodic=false)
{
    const int count = (int)score.bars.size();
    if (first < 0 || first >= count || bars < 1 || bars > count-first)
        return cb::Result::fail("Choose a bar range inside the file.");
    const auto start = score.bars[(size_t)first].beat;
    const auto end = first+bars == count ? std::max(score.lastBarEnd,score.end) : score.bars[(size_t)(first+bars)].beat;
    if (!rate)
    {
        double error4=0, error6=0;
        for (const auto& n : track.notes)
        {
            if (n.beat < start || n.beat >= end) continue;
            const double offset = n.beat-start;
            error4 += std::abs(offset-std::round(offset*4)/4);
            error6 += std::abs(offset-std::round(offset*6)/6);
        }
        rate = error6+0.00001 < error4 ? 6 : 4;
    }
    if (rate != 4 && rate != 6) return cb::Result::fail("Choose sixteenths or triplets.");
    const int length = std::max(1,(int)std::ceil((end-start)*rate-0.000001));
    if (length > 64) return cb::Result::fail("Choose fewer bars. A pattern holds up to 64 steps.");
    auto pattern = Pattern::create(score.title + " · " + track.name);
    std::map<std::pair<int,int>,std::size_t> lanes;
    for (const auto& note : track.notes)
    {
        if (note.beat < start || note.beat >= end) continue;
        const auto key = std::make_pair(note.channel,melodic ? -1 : note.pitch);
        auto [found,added] = lanes.emplace(key,pattern.lanes.size());
        if (added)
        {
            auto lane = drumLane(note.pitch,part,note.channel);
            if(melodic){lane.type=LaneType::note;lane.name=track.name;}
            lane.stepsPerBeat = rate;
            lane.stepCount = length;
            lane.resizeSteps();
            pattern.lanes.push_back(std::move(lane));
        }
        const double phase = (note.beat-start)*rate;
        const int index = clampTo(0,length-1,roundToInt(phase));
        auto& step = pattern.lanes[found->second].steps[(size_t)index];
        if (step.active && collisions) ++*collisions;
        if (step.active && step.velocity >= note.velocity) continue;
        step.note=note.pitch;
        step.active = true;
        step.velocity = note.velocity;
        step.microtiming = keepFeel ? clampTo(-0.5f,0.5f,(float)(phase-index)) : 0;
        step.gate = clampTo(0.05f,4.0f,(float)(note.duration*rate));
    }
    if (lanes.empty()) return cb::Result::fail("No hits on this track in the chosen bars.");
    if(even)for(auto& lane:pattern.lanes)for(auto& step:lane.steps)if(step.active)step.velocity=100;
    result = std::move(pattern);
    return cb::Result::ok();
}
}
