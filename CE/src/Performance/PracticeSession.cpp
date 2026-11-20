#include "PracticeSession.h"
#include <algorithm>
#include <cmath>

namespace ceditor::practice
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

void Session::open (Score song, const var& saved)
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
        maps.push_back ({ t.drums ? "off" : t.hand.isNotEmpty() ? t.hand : "rig", {} });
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
        if (byPitch.size() == 1) maps[byPitch.front().second].role = "split";
        if (byPitch.size() >= 2)
        {
            maps[byPitch.front().second].role = "left";
            maps[byPitch.back().second].role = "right";
        }
    }
    configure (saved, 0);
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
    const bool onlyPerformanceControls = !change.hasProperty ("maps") && !change.hasProperty ("hands")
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
                    if (role == "split" || role == "off" || role == "rig" || role == "left" || role == "right")
                        maps[i] = { role, row["part"].toString() };
                    break;
                }
    if (!wait && waiting) { waiting = false; anchor = now; clockAtAnchor = position; }
    if (resume && !onlyPerformanceControls) start (now, oldBar);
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
    due.clear(); edges.clear(); held.clear(); dots.clear(); feedback = var();
    errorsPerBar.assign (score.bars.size(), 0);
    dueCursor = edgeCursor = 0;
    right = wrong = early = late = onTime = missed = 0;
    for (size_t i = 0; i < maps.size(); ++i)
    {
        const auto& map = maps[i];
        if (map.role == "off") continue;
        for (const auto& note : score.tracks[i].notes)
        {
            const double start = atBeat (note.beat);
            if (start < from || start >= until) continue;
            const auto role = map.role == "split" ? (note.pitch < split ? "left" : "right") : map.role;
            if (handPlayed (role)) due.push_back ({start, note.pitch, barAt (note.beat)});
            else
            {
                edges.push_back ({start, map.part, note.pitch, note.channel, note.velocity, true});
                edges.push_back ({std::min (until, atBeat (note.beat+note.duration)), map.part, note.pitch, note.channel, 0, false});
            }
        }
    }
    std::sort (due.begin(), due.end(), [] (auto& a, auto& b) {return std::tie(a.ms,a.pitch)<std::tie(b.ms,b.pitch);});
    due.erase (std::unique (due.begin(),due.end(),[] (auto& a,auto& b) {return a.ms==b.ms && a.pitch==b.pitch;}),due.end());
    std::sort (edges.begin(), edges.end(), [] (auto& a, auto& b) { return std::tie(a.ms,a.on) < std::tie(b.ms,b.on); });
}

void Session::start (double now, int bar)
{
    if (score.bars.empty()) return;
    stop();
    cursorBar = jlimit (loop ? first : 0, loop ? last : (int)score.bars.size()-1, bar < 0 ? cursorBar : bar);
    from = atBeat (score.bars[(size_t) cursorBar].beat);
    until = atBeat (loop && last+1 < (int)score.bars.size() ? score.bars[(size_t) last+1].beat : score.end);
    countBeat = atBeat (score.bars[(size_t) cursorBar].beat + 1) - from;
    const double nextBar = cursorBar+1 < (int)score.bars.size() ? score.bars[(size_t) cursorBar+1].beat : score.end;
    const int beats = jlimit (1, 32, roundToInt (nextBar-score.bars[(size_t) cursorBar].beat));
    clockAtAnchor = position = from - countIn * countBeat * beats;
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
void Session::mark (int pitch, int bar, double offset, const String& result)
{
    feedback = object ({{"pitch", pitch},{"bar",bar},{"beat",beatAt(position)},{"offset",roundToInt (offset)},{"result",result}});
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
        const int i = (int) std::floor ((position-clockAtAnchor) / countBeat);
        if (i != clickIndex && click) click (i == 0);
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
            mark (d.pitch, d.bar, 0, "missed"); ++missed; ++dueCursor;
            continue;
        }
        break;
    }
    cursorBar = barAt (beatAt (position));
    emitDueEdges (waiting ? std::nextafter (position, -INFINITY) : position);
    if (!waiting && position >= until) finish (now);
}
void Session::attack (int pitch, double now)
{
    if (!playing) return;
    update (now);
    if (!playing || position < from) return;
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
    mark (pitch,d.bar,wait ? 0 : offset,result);
    if (waiting) { clockAtAnchor = position; anchor = now; waiting = false; }
    update (now);
}
void Session::finish (double now)
{
    for (; dueCursor < due.size(); ++dueCursor)
        if (!due[dueCursor].hit) { ++missed; mark (due[dueCursor].pitch,due[dueCursor].bar,0,"missed"); }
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
        rows.add (object ({{"id",score.tracks[i].id},{"role",maps[i].role},{"part",maps[i].part}}));
    return object ({{"tempo",tempo},{"hands",hands},{"split",split},{"maps",rows},{"loop",loop},{"wait",wait},
                   {"first",first},{"last",last},{"countIn",countIn},{"rigLevel",rigLevel},{"runs",runs}});
}
var Session::state (bool includeRun) const
{
    Array<var> next, rig;
    if (playing) for (size_t i=dueCursor; i<due.size() && next.size()<8; ++i)
        if (!due[i].hit) next.add (due[i].pitch);
    for (const auto& [key,count] : held) if (count) rig.add (std::get<1>(key));
    return object ({{"completed",(int)revision},{"playing",playing},{"waiting",waiting},{"bar",cursorBar},{"beat",clock.empty()?0:beatAt(position)},
        {"next",next},{"rig",rig},{"feedback",feedback},{"right",right},{"wrong",wrong},{"run",includeRun ? lastRun : var()},
        {"countdown",playing && position<from ? (int)std::ceil ((from-position)/countBeat) : 0}});
}
}
