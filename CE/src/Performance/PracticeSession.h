#pragma once

#include "PracticeScore.h"
#include <functional>
#include <set>
#include <tuple>

namespace conspire::practice
{
class Session
{
public:
    using Send = std::function<void (const juce::String&, int, int, int, bool)>;
    using Click = std::function<void (bool)>;
    explicit Session (Send output = {}, Click metronome = {}) : send (std::move (output)), click (std::move (metronome)) {}
    void open (Score song, const juce::var& saved = {}, bool legacyShowRig = true);
    void configure (const juce::var& changes, double now);
    void start (double now, int bar = -1);
    void stop();
    void seek (int bar);
    void update (double now);
    void attack (int pitch, double now);
    juce::var state (bool includeRun = true) const;
    juce::var preferences() const;
    const Score& song() const { return score; }
    int currentBar() const { return cursorBar; }
    bool isPlaying() const { return playing; }
    unsigned completedRuns() const { return revision; }

private:
    struct Mapping { juce::String role, part; bool show = true, rig = false; };
    struct Due { double ms; int pitch, bar; juce::String spelling, hand; bool guide = false, hit = false; };
    struct Edge { double ms; juce::String part; int pitch, channel, velocity; bool on; };
    struct Timing { double beat, ms, bpm; };
    using Key = std::tuple<juce::String, int, int>;
    void prepareRun();
    void buildSchedule();
    void refreshSchedule (double now);
    void finish (double now);
    void releaseRig();
    void reconcileRig();
    void emitDueEdges (double until);
    double atBeat (double beat) const;
    double beatAt (double position) const;
    int barAt (double beat) const;
    bool handPlayed (const juce::String& role) const;
    void mark (int pitch, int bar, double offset, const juce::String& result, const juce::String& spelling = {}, const juce::String& hand = {}, double expectedMs = -1);
    Score score;
    std::vector<Mapping> maps;
    std::vector<Timing> clock;
    std::vector<Due> due;
    std::vector<Edge> edges;
    std::map<Key,int> held;
    std::vector<int> errorsPerBar;
    juce::Array<juce::var> dots, runs;
    juce::var lastRun, feedback;
    Send send;
    Click click;
    juce::String hands { "both" };
    int tempo = 100, first = 0, last = 0, split = 60, countIn = 0, rigLevel = 100;
    int cursorBar = 0, right = 0, wrong = 0, early = 0, late = 0, onTime = 0, missed = 0, clickIndex = -1;
    unsigned revision = 0;
    bool wait = false, loop = false, playing = false, waiting = false;
    double position = 0, from = 0, until = 0, anchor = 0, clockAtAnchor = 0, countBeat = 500, countStart = 0;
    int countBeatsPerBar = 4;
    size_t dueCursor = 0, edgeCursor = 0;
};
}
