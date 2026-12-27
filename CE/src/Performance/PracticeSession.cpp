#include "PracticeSession.h"
#include <algorithm>
#include <cmath>

namespace conspire::practice
{
using namespace juce;
namespace
{
var object (std::initializer_list<std::pair<const char*, var>> fields)
{
    auto value = std::make_unique<DynamicObject>();
    for (const auto& [name,v] : fields) value->setProperty (name, v);
    return var (value.release());
}
}

void Session::open (Score song, const var& saved, bool legacyShowRig)
{
    stop();
    score = std::move (song);
    clock.clear(); maps.clear(); runs.clear(); dots.clear();
    due.clear(); edges.clear(); errorsPerBar.clear();
    position = 0;
    right = wrong = early = late = onTime = missed = 0;
    lastRun = feedback = var();
    first = cursorBar = 0; last = std::max (0, (int) score.bars.size() - 1);
    tempo = rigLevel = 100; split = 60; countIn = 0; loop = wait = false; hands = "both";
    for (const auto& [beat,bpm] : score.tempo)
    {
        double ms = clock.empty() ? 0 : clock.back().ms + (beat - clock.back().beat) * 60000 / clock.back().bpm;
        clock.push_back ({ beat, ms, bpm });
    }
    std::vector<std::pair<double, size_t>> byPitch;
    for (const auto& t : score.tracks)
    {
        maps.push_back ({ t.hand.isEmpty() ? "split" : t.hand, {}, !t.drums && t.hand.isNotEmpty(), !t.drums && t.hand.isEmpty() });
        if (!t.drums && t.hand.isEmpty())
        {
            double sum = 0;
            for (const auto& n : t.notes) sum += n.pitch;
            byPitch.emplace_back (sum / std::max<size_t> (1, t.notes.size()), maps.size()-1);
        }
    }
    if (std::none_of (maps.begin(), maps.end(), [] (auto& m) {return m.role == "left" || m.role == "right";}))
    {
        std::sort (byPitch.begin(), byPitch.end());
        if (!byPitch.empty()) maps[byPitch.front().second] = { "split", {}, true, false };
        if (byPitch.size() >= 2)
        {
            maps[byPitch.front().second] = { "left", {}, true, false };
            maps[byPitch.back().second] = { "right", {}, true, false };
        }
    }
    // Earlier versions stored a single role, and separately remembered backing visibility in the UI.
    auto settings = saved.clone();
    if (auto* rows = settings["maps"].getArray())
        for (auto& row : *rows)
        {
            auto* data = row.getDynamicObject();
            if (!data || row.hasProperty ("show") || row.hasProperty ("rig")) continue;
            const auto role = row["role"].toString();
            const bool backing = role == "rig", off = role == "off";
            const auto oldHands = settings.getProperty ("hands", "both").toString();
            data->setProperty ("show", !off && (!backing || legacyShowRig));
            data->setProperty ("rig", backing || (!off && (role == "left" || role == "right") && oldHands != "both" && role != oldHands));
            if (backing || off) data->setProperty ("role", "split");
        }
    configure (settings, 0);
    if (auto* history = saved["runs"].getArray())
        for (int i = std::max (0, history->size() - 100); i < history->size(); ++i)
            if ((*history)[i].isObject()) runs.add ((*history)[i]);
    if (!runs.isEmpty()) lastRun = runs.getLast();
    if (saved["lastRun"].isObject()) lastRun = saved["lastRun"];
    seek (first);
}

void Session::configure (const var& change, double now)
{
    if (!change.isObject()) return;
    const bool resume = playing;
    const auto oldBar = cursorBar;
    // A speed or level change on the keyboard must not send the player back to the
    // start of the bar. Re-anchor at the same musical instant.
    const bool onlyPerformanceControls = !change.hasProperty ("hands")
        && !change.hasProperty ("split") && !change.hasProperty ("first") && !change.hasProperty ("last")
        && !change.hasProperty ("loop");
    if (resume && onlyPerformanceControls)
    {
        update (now);
        clockAtAnchor = position;
        anchor = now;
    }
    else if (resume) stop();
    tempo = jlimit (10, 100, (int) change.getProperty ("tempo", tempo));
    split = jlimit (0, 127, (int) change.getProperty ("split", split));
    countIn = jlimit (0, 2, (int) change.getProperty ("countIn", countIn));
    const int previousLevel = rigLevel;
    rigLevel = jlimit (0, 100, (int) change.getProperty ("rigLevel", rigLevel));
    const auto choice = change.getProperty ("hands", hands).toString();
    if (choice == "both" || choice == "left" || choice == "right") hands = choice;
    wait = change.getProperty ("wait", wait);
    loop = change.getProperty ("loop", loop);
    const int max = std::max (0, (int) score.bars.size()-1);
    first = jlimit (0, max, (int) change.getProperty ("first", first));
    last = jlimit (first, max, (int) change.getProperty ("last", last));
    if (const auto* rows = change["maps"].getArray())
        for (const auto& row : *rows)
            for (size_t i = 0; i < score.tracks.size(); ++i)
                if (score.tracks[i].id == row["id"].toString())
                {
                    const auto role = row["role"].toString();
                    auto& map = maps[i];
                    if (role == "split" || role == "left" || role == "right") map.role = role;
                    map.show = row.getProperty ("show", map.show);
                    map.rig = row.getProperty ("rig", map.rig);
                    map.part = row.getProperty ("part", map.part).toString();
                    break;
                }
    if (!wait && waiting) { waiting = false; anchor = now; clockAtAnchor = position; }
    if (resume && !onlyPerformanceControls) start (now, oldBar);
    else if (playing && change.hasProperty ("maps")) refreshSchedule (now);
    else if (playing && previousLevel != rigLevel)
    {
        if (rigLevel == 0) releaseRig();
        else if (previousLevel == 0) reconcileRig();
    }
}

double Session::atBeat (double beat) const
{
    auto it = std::upper_bound (clock.begin(), clock.end(), beat,
        [] (double b, const Timing& t) {return b < t.beat;});
    const auto& t = *(it == clock.begin() ? it : it-1);
    return t.ms + (beat-t.beat) * 60000.0 / t.bpm;
}
double Session::beatAt (double ms) const
{
    auto it = std::upper_bound (clock.begin(), clock.end(), ms,
        [] (double pos, const Timing& t) {return pos < t.ms;});
    const auto& t = *(it == clock.begin() ? it : it-1);
    return t.beat + (ms-t.ms) * t.bpm / 60000.0;
}
int Session::barAt (double beat) const
{
    auto it = std::upper_bound (score.bars.begin(), score.bars.end(), beat,
        [] (double b, const Score::Bar& bar) {return b < bar.beat;});
    return std::max (0, (int) (it-score.bars.begin())-1);
}
bool Session::handPlayed (const String& role) const
{
    return (role == "left" || role == "right") && (hands == "both" || role == hands);
}
void Session::prepareRun()
{
    held.clear(); dots.clear(); feedback = var();
    errorsPerBar.assign (score.bars.size(), 0);
    dueCursor = edgeCursor = 0;
    right = wrong = early = late = onTime = missed = 0;
    buildSchedule();
}
void Session::buildSchedule()
{
    due.clear(); edges.clear();
    for (size_t i = 0; i < maps.size(); ++i)
    {
        const auto& map = maps[i];
        if (!map.show && !map.rig) continue;
        for (const auto& note : score.tracks[i].notes)
        {
            const double start = atBeat (note.beat);
            const double end = atBeat (note.beat + note.duration);
            if (end <= from || start >= until) continue;
            const auto role = map.role == "split" ? (note.pitch < split ? "left" : "right") : map.role;
            if (start >= from && map.show && handPlayed (role)) due.push_back ({start, note.pitch, barAt (note.beat),
                note.spelling.isEmpty() ? score.pitchName (note.pitch, note.beat) : note.spelling, role, map.rig});
            if (map.rig)
            {
                edges.push_back ({start, map.part, note.pitch, note.channel, note.velocity, true});
                edges.push_back ({std::min (until, end), map.part, note.pitch, note.channel, 0, false});
            }
        }
    }
    std::sort (due.begin(), due.end(), [] (auto& a, auto& b) {return std::make_tuple(a.ms,a.pitch,!a.guide)<std::make_tuple(b.ms,b.pitch,!b.guide);});
    due.erase (std::unique (due.begin(),due.end(),[] (auto& a,auto& b) {return a.ms==b.ms && a.pitch==b.pitch;}),due.end());
    std::sort (edges.begin(), edges.end(), [] (auto& a, auto& b) { return std::tie(a.ms,a.on) < std::tie(b.ms,b.on); });
}

void Session::refreshSchedule (double now)
{
    // A live checkbox edit keeps the transport and sounding voices in place.
    const double earliest = wait ? position : position - 230 * tempo / 100.0;
    std::set<std::pair<double,int>> matched, pendingLate;
    for (size_t i = dueCursor; i < due.size(); ++i)
    {
        const auto& d = due[i];
        if (d.hit) matched.emplace (d.ms,d.pitch);
        else if (d.ms < position && d.ms >= earliest) pendingLate.emplace (d.ms,d.pitch);
    }
    for (size_t i = dueCursor; i > 0 && due[i-1].ms >= earliest; --i)
        matched.emplace (due[i-1].ms,due[i-1].pitch);
    const bool playedBoundary = edgeCursor > 0 && edges[edgeCursor-1].ms == position;
    buildSchedule();
    dueCursor = (size_t)(std::lower_bound (due.begin(), due.end(), earliest,
        [] (const Due& d, double ms) { return d.ms < ms; }) - due.begin());
    for (size_t i = dueCursor; i < due.size(); ++i)
    {
        auto& d = due[i];
        const auto key = std::make_pair (d.ms,d.pitch);
        d.hit = matched.count (key) || (d.ms < position && !pendingLate.count (key));
    }

    const double through = waiting && !playedBoundary ? std::nextafter (position, -INFINITY) : position;
    edgeCursor = position < from ? 0 : static_cast<size_t> (std::upper_bound (edges.begin(), edges.end(), through,
        [] (double ms, const Edge& e) { return ms < e.ms; }) - edges.begin());
    reconcileRig();
    waiting = false;
    update (now);
}

void Session::reconcileRig()
{
    if (rigLevel == 0) { releaseRig(); return; }
    std::map<Key,int> nextHeld, velocities;
    for (size_t i = 0; i < edgeCursor; ++i)
    {
        const auto& edge = edges[i];
        const Key key {edge.part,edge.pitch,edge.channel};
        if (edge.on) { ++nextHeld[key]; velocities[key] = edge.velocity; }
        else if (auto it = nextHeld.find (key); it != nextHeld.end() && --it->second == 0) nextHeld.erase (it);
    }
    if (send)
    {
        for (const auto& [key,count] : held)
            if (!nextHeld.count (key)) send (std::get<0>(key),std::get<1>(key),std::get<2>(key),0,false);
        for (const auto& [key,count] : nextHeld)
            if (!held.count (key)) send (std::get<0>(key),std::get<1>(key),std::get<2>(key),
                                         std::max (1,velocities[key]*rigLevel/100),true);
    }
    held = std::move (nextHeld);
}

void Session::start (double now, int bar)
{
    if (score.bars.empty()) return;
    stop();
    cursorBar = jlimit (loop ? first : 0, loop ? last : (int)score.bars.size()-1, bar < 0 ? cursorBar : bar);
    from = atBeat (score.bars[(size_t) cursorBar].beat);
    until = atBeat (loop && last+1 < (int)score.bars.size() ? score.bars[(size_t) last+1].beat : score.end);
    const auto& barInfo = score.bars[(size_t) cursorBar];
    const double firstBeat = barInfo.beat;
    const auto tempoAfterStart = score.tempo.upper_bound (firstBeat);
    countBeat = 60000.0 * barInfo.beatUnit / (tempoAfterStart == score.tempo.begin() ? 120.0 : std::prev (tempoAfterStart)->second);
    const double nextBar = cursorBar+1 < (int)score.bars.size() ? score.bars[(size_t) cursorBar+1].beat
                                                              : std::max (score.lastBarEnd, score.end);
    countBeatsPerBar = barInfo.countBeats > 0 ? barInfo.countBeats : jlimit (1, 32, roundToInt (nextBar-firstBeat));
    clockAtAnchor = position = countStart = from - countIn * countBeat * countBeatsPerBar;
    anchor = now; clickIndex = -1; waiting = false; playing = true;
    prepareRun();
    update (now);
}
void Session::releaseRig()
{
    if (send) for (const auto& [key,count] : held)
        if (count > 0) send (std::get<0>(key), std::get<1>(key), std::get<2>(key), 0, false);
    held.clear();
}
void Session::stop()
{
    releaseRig();
    playing = waiting = false;
}
void Session::seek (int bar)
{
    if (score.bars.empty()) return;
    stop();
    cursorBar = jlimit (0, (int)score.bars.size()-1, bar);
    position = atBeat (score.bars[(size_t)cursorBar].beat);
}
void Session::emitDueEdges (double through)
{
    while (edgeCursor < edges.size() && edges[edgeCursor].ms <= through)
    {
        const auto& e = edges[edgeCursor++];
        auto key = std::make_tuple (e.part,e.pitch,e.channel);
        if (e.on)
        {
            if (rigLevel != 0 && held[key]++ == 0 && send)
                send (e.part,e.pitch,e.channel,std::max (1,e.velocity*rigLevel/100),true);
        }
        else if (auto it = held.find (key); it != held.end() && --it->second <= 0)
        {
            if (send) send (e.part,e.pitch,e.channel,0,false);
            held.erase (it);
        }
    }
}
void Session::mark (int pitch, int bar, double offset, const String& result, const String& spelling, const String& hand, double expectedMs)
{
    feedback = object ({{"hand",hand},{"pitch", pitch},{"name", spelling.isEmpty() ? score.pitchName (pitch,beatAt(position)) : spelling},{"bar",bar},{"beat",beatAt(expectedMs >= 0 ? expectedMs : position)},{"offset",roundToInt (offset)},{"result",result}});
    dots.add (feedback);
    if (result == "wrong" || result == "missed" || result == "early" || result == "late")
        ++errorsPerBar[(size_t)bar];
}
void Session::update (double now)
{
    if (!playing || waiting) return;
    position = clockAtAnchor + std::max (0.0,now-anchor) * tempo / 100.0;
    if (position < from)
    {
        const int i = (int) std::floor ((position-countStart) / countBeat);
        if (i != clickIndex && click) click (i % countBeatsPerBar == 0);
        clickIndex = i;
        return;
    }
    while (dueCursor < due.size())
    {
        auto& d = due[dueCursor];
        if (d.hit) { ++dueCursor; continue; }
        if (wait && position >= d.ms)
        {
            position = d.ms;
            waiting = true;
        }
        else if (!wait && position - d.ms > 230 * tempo / 100.0)
        {
            mark (d.pitch, d.bar, 0, "missed", d.spelling,d.hand,d.ms); ++missed; ++dueCursor;
            continue;
        }
        break;
    }
    cursorBar = barAt (beatAt (position));
    // Let a guide chord be heard on arrival, even when waiting for the player to copy it.
    bool guideChord = false;
    if (waiting)
        for (size_t i = dueCursor; i < due.size() && due[i].ms == position; ++i)
            if (due[i].guide) { guideChord = true; break; }
    emitDueEdges (waiting && !guideChord ? std::nextafter (position, -INFINITY) : position);
    if (!waiting && position >= until) finish (now);
}
void Session::attack (int pitch, double now)
{
    if (!playing) return;
    update (now);
    if (!playing || position < from || due.empty()) return;
    const double window = 230 * tempo / 100.0;
    size_t best = due.size();
    double distance = window + 1;
    for (size_t i=dueCursor; i < due.size() && due[i].ms <= position+window; ++i)
    {
        const auto dt = std::abs (position - due[i].ms);
        if (due[i].hit || due[i].pitch != pitch || dt > window || dt >= distance) continue;
        if (wait && dueCursor < due.size() && due[i].ms != due[dueCursor].ms) continue;
        best = i; distance = dt;
    }
    if (best == due.size()) { ++wrong; mark (pitch,cursorBar,0,"wrong"); return; }
    auto& d = due[best];
    d.hit = true; ++right;
    const double offset = (position-d.ms) * 100.0 / tempo;
    const String result = wait ? "right" : offset < -40 ? "early" : offset > 40 ? "late" : "on time";
    if (result == "early") ++early;
    if (result == "late") ++late;
    if (result == "on time") ++onTime;
    mark (pitch,d.bar,wait ? 0 : offset,result,d.spelling,d.hand);
    if (waiting) { clockAtAnchor = position; anchor = now; waiting = false; }
    update (now);
}
void Session::finish (double now)
{
    for (; dueCursor < due.size(); ++dueCursor)
        if (!due[dueCursor].hit) { ++missed; mark (due[dueCursor].pitch,due[dueCursor].bar,0,"missed",due[dueCursor].spelling,due[dueCursor].hand,due[dueCursor].ms); }
    const int total = right + wrong + missed;
    const int accuracy = total ? roundToInt (100.0*right/total) : 0;
    Array<var> worst;
    std::vector<int> bars;
    for (int i=0; i<(int)errorsPerBar.size(); ++i) if (errorsPerBar[(size_t)i]) bars.push_back(i);
    std::stable_sort (bars.begin(),bars.end(),[&](int a,int b){return errorsPerBar[(size_t)a]>errorsPerBar[(size_t)b];});
    for (auto b : bars) { if (worst.size() == 3) break; worst.add (b); }
    lastRun = object ({{"right",right},{"wrong",wrong},{"missed",missed},{"early",early},{"late",late},
        {"onTime",onTime},{"accuracy",accuracy},{"tempo",tempo},{"wait",wait},{"worst",worst},
        {"nextTempo",accuracy > 90 && !runs.isEmpty() && (int)runs.getLast()["accuracy"] > 90
                       && (int)runs.getLast()["tempo"] == tempo && tempo < 100 ? std::min (100,tempo+10) : 0}});
    runs.add (lastRun);
    if (runs.size()>100) runs.remove (0);
    lastRun = lastRun.clone();
    lastRun.getDynamicObject()->setProperty ("dots",dots);
    ++revision;
    stop();
    if (loop) start (now,first);
    else seek (0);
}
var Session::preferences() const
{
    Array<var> rows;
    for (size_t i=0; i<maps.size(); ++i)
        rows.add (object ({{"id",score.tracks[i].id},{"role",maps[i].role},{"part",maps[i].part},{"show",maps[i].show},{"rig",maps[i].rig}}));
    return object ({{"tempo",tempo},{"hands",hands},{"split",split},{"maps",rows},{"loop",loop},{"wait",wait},
                   {"first",first},{"last",last},{"countIn",countIn},{"rigLevel",rigLevel},{"runs",runs}});
}
var Session::state (bool includeRun) const
{
    Array<var> next, nextNames, rig;
    if (playing) for (size_t i=dueCursor; i<due.size() && next.size()<8; ++i)
        if (!due[i].hit) { next.add (due[i].pitch); nextNames.add (due[i].spelling); }
    for (const auto& [key,count] : held) if (count) rig.add (std::get<1>(key));
    return object ({{"completed",(int)revision},{"playing",playing},{"waiting",waiting},{"bar",cursorBar},{"beat",clock.empty()?0:beatAt(position)},
        {"next",next},{"nextNames",nextNames},{"splitName",score.pitchName (split,clock.empty()?0:beatAt(position))},{"rig",rig},{"feedback",feedback},{"right",right},{"wrong",wrong},{"run",includeRun ? lastRun : var()},
        {"countdown",playing && position<from ? (int)std::ceil ((from-position)/countBeat) : 0}});
}
}
