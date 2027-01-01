// HostService_9.cpp — what a person opens and saves: the rack, and the songs that go on over it when
// another rack is opened. Not ported: the old program kept the songs inside the rack, so that opening
// a rack threw them away (Michael, 2027-01-01: "yes, that split is right").
//
//   Rack   instruments, effects, mixer, zones, control pages, macros, modulators and tuning
//   Song   sections, tracks and blocks, with its tempo and notes
//   Show   the songs, the Launcher, the recordings, and the rack they play on (HostShow.h)
//
// A Performance still holds all of it, because all of it plays together. stripShow and carryShow are
// the line between the halves.

#include "HostServiceAll.h"

#include <cl/Sha256.h>

#include <set>

namespace conspire::host
{

void stripShow (Performance& rack)
{
    rack.setlist = {};
    rack.arrangement = {};
    rack.patterns.clear();
    rack.clips.clear();
    rack.scenes.clear();
    rack.performanceTakes.clear();
    rack.transport = {};
}

/** Everything in `text` that names an id of the old rack names the new rack's instead. In two goes,
    so that two parts can trade places. */
std::string withIds (std::string text, const std::map<std::string, std::string>& ids)
{
    int n = 0;
    std::vector<std::pair<std::string, std::string>> second;
    for (const auto& [from, to] : ids)
    {
        if (from == to) continue;
        const auto mark = "\x01" + std::to_string (n++) + "\x01";
        text = txt::replace (text, from, mark);
        second.push_back ({ mark, to });
    }
    for (const auto& [mark, to] : second) text = txt::replace (text, mark, to);
    return text;
}

/** Which thing in the new rack takes the place of which in the old: an instrument of the same name,
    a macro of the same name. What finds none keeps its old id, and is right again when its own rack
    comes back; until then the song says "choose an instrument". */
std::map<std::string, std::string> matchRacks (const Performance& from, const Performance& to, const std::string& carried)
{
    std::map<std::string, std::string> ids;
    std::set<std::string> taken;
    const auto claim = [&] (const std::string& a, const std::string& b) { ids[a] = b; taken.insert (b); };
    // Something still waiting for its own part keeps that part: it is not given to another.
    const auto waitedFor = [&] (const std::string& id) { return from.findPart (id) == nullptr && txt::contains (carried, id); };

    const auto named = [] (const RackPart& p)
    {
        return p.hardware ? "hw:" + p.midiOutputName : p.liveInput ? std::string ("input") : p.pluginCeId.empty() ? std::string() : "vst:" + p.pluginName;
    };
    for (const auto& part : from.parts)
        if (const auto* same = to.findPart (part.partId); same != nullptr && named (*same) == named (part)) claim (part.partId, part.partId);
    for (const int pass : { 0, 1, 2 })
        for (const auto& part : from.parts)
        {
            if (ids.count (part.partId) != 0 || named (part).empty()) continue;
            for (const auto& other : to.parts)
                if (taken.count (other.partId) == 0 && named (other) == named (part)
                    && (pass > 0 || other.lastPresetName == part.lastPresetName) && (pass > 1 || ! waitedFor (other.partId)))
                {
                    claim (part.partId, other.partId);
                    break;
                }
        }

    const auto effects = [&] (const std::vector<EffectSlot>& a, const std::vector<EffectSlot>& b)
    {
        for (const auto& slot : a)
            for (const auto& other : b)
                if (ids.count (slot.effectId) == 0 && taken.count (other.effectId) == 0 && other.pluginCeId == slot.pluginCeId)
                    claim (slot.effectId, other.effectId);
    };
    for (const auto& part : from.parts)
        if (const auto it = ids.find (part.partId); it != ids.end())
            if (const auto* other = to.findPart (it->second)) effects (part.effects, other->effects);
    effects (from.masterEffects, to.masterEffects);

    const auto byName = [&] (const auto& a, const auto& b, const auto& id)
    {
        for (const auto& one : a)
            for (const auto& other : b)
                if (ids.count (one.*id) == 0 && taken.count (other.*id) == 0 && ! one.name.empty() && other.name == one.name)
                    claim (one.*id, other.*id);
    };
    byName (from.returns, to.returns, &cr::ReturnChain::returnId);
    byName (from.buses, to.buses, &cr::BusChain::busId);
    byName (from.macros, to.macros, &Macro::macroId);
    byName (from.pages, to.pages, &ControlPage::pageId);
    for (const auto& chain : from.returns)
        if (const auto it = ids.find (chain.returnId); it != ids.end())
            if (const auto* other = to.findReturn (it->second)) effects (chain.effects, other->effects);
    for (const auto& bus : from.buses)
        if (const auto it = ids.find (bus.busId); it != ids.end())
            if (const auto* other = to.findBus (it->second)) effects (bus.effects, other->effects);
    return ids;
}

namespace
{
template <typename Item, typename Read>
std::vector<Item> reread (const std::vector<Item>& items, cv::Value (*write) (const Item&), Read read,
                          const std::map<std::string, std::string>& ids)
{
    std::vector<Item> out;
    for (const auto& item : items)
    {
        Item next;
        out.push_back (read (fromJson (withIds (toJson (write (item)), ids)), next) ? std::move (next) : item);
    }
    return out;
}
} // namespace

void carryShow (const Performance& from, Performance& to)
{
    // A song that brings a rack of its own was written for that one, and keeps pointing at it, also when
    // that is the rack being left: it will be there again when the song is.
    std::set<std::string> ownRig, kept;
    for (const auto& item : from.setlist.items)
        if (! item.rackRecordId.empty() && item.rackRecordId != to.rackRecordId) ownRig.insert (item.itemId);
    for (const auto& scene : from.scenes)
        if (ownRig.count (scene.songId) != 0) kept.insert (scene.sceneId);
    for (const auto& scene : from.scenes)
        if (kept.count (scene.sceneId) != 0) for (const auto& id : scene.clipIds) kept.insert (id);
    for (const auto& clip : from.clips)
        if (kept.count (clip.clipId) != 0) { kept.insert (clip.patternId); if (! clip.fillPatternId.empty()) kept.insert (clip.fillPatternId); }

    std::string carried;
    for (const auto& pattern : from.patterns) carried += toJson (perf::patternToVar (pattern));
    for (const auto& clip : from.clips) carried += toJson (perf::clipToVar (clip));
    for (const auto& item : from.setlist.items) for (const auto& track : item.tracks) carried += track.partId;
    const auto ids = matchRacks (from, to, carried);

    stripShow (to);
    const auto split = [&] (const auto& items, const auto& id, auto& out, auto write, auto read)
    {
        for (const auto& item : items)
        {
            auto one = items; one.assign (1, item);
            out.push_back (kept.count (item.*id) != 0 ? item : reread (one, write, read, ids).front());
        }
    };
    split (from.patterns, &perf::Pattern::patternId, to.patterns, perf::patternToVar, perf::patternFromVar);
    split (from.clips, &perf::Clip::clipId, to.clips, perf::clipToVar, perf::clipFromVar);
    split (from.scenes, &perf::Scene::sceneId, to.scenes, perf::sceneToVar, perf::sceneFromVar);

    for (const auto& item : from.setlist.items)
    {
        perf::Setlist one, next;
        one.items.push_back (item);
        const bool read = ownRig.count (item.itemId) == 0
                       && perf::setlistFromVar (fromJson (withIds (toJson (perf::setlistToVar (one)), ids)), next) && next.items.size() == 1;
        to.setlist.items.push_back (read ? next.items.front() : item);
    }
    to.setlist.currentIndex = from.setlist.currentIndex;
    to.setlist.preloadAhead = from.setlist.preloadAhead;
    to.setlist.transpose = from.setlist.transpose;
    to.arrangement = from.arrangement;
    to.performanceTakes = from.performanceTakes;
    to.transport = from.transport;
    for (const auto& [id, as] : from.savedAs) to.savedAs[id] = as;

    // Grooves and movements are used from both sides, an arpeggiator's and a block's, so both keep theirs.
    for (const auto& groove : from.grooves)
        if (to.grooves.size() < 32 && std::none_of (to.grooves.begin(), to.grooves.end(), [&] (const auto& g) { return g.grooveId == groove.grooveId; }))
            to.grooves.push_back (groove);
    for (const auto& shape : from.gestureShapes)
        if (std::none_of (to.gestureShapes.begin(), to.gestureShapes.end(), [&] (const auto& g) { return g.gestureId == shape.gestureId; }))
            to.gestureShapes.push_back (shape);
}

// -- the rack's own mark: what it is saved as, and whether it still is that ---------------------

void InstrumentHostService::refreshRackMark()
{
    if (! rackMarkDirty && ! rackSettling) return;
    rackMarkDirty = false;
    refreshSavedMarks (false);
    auto& model = const_cast<Performance&> (rack->getPerformance());

    auto only = model;
    stripShow (only);
    only.performanceId.clear();
    only.name.clear();
    only.focusedPartId.clear();
    only.rackRecordId.clear();
    only.rackBaseline.clear();
    only.rackTouched = false;
    only.savedAs.clear();
    only.canvasPositions.clear();
    only.grooves.clear();
    only.gestureShapes.clear();
    auto value = only.toVar();
    stripHistoryRuntime (value);
    const auto digest = cl::sha256Hex (toJson (value));

    if (rackSettling)
    {
        // Plug-ins are still arriving and filling in what they are; that is not somebody's change.
        model.rackBaseline = digest;
        model.rackTouched = false;
        if (historyPendingLoads == 0)
        {
            rackSettling = false;
            savePerformanceModel();
            rackMarkDirty = false;
        }
    }
    rackChanged = model.rackRecordId.empty() ? ! model.parts.empty() || ! model.masterEffects.empty()
                                             : model.rackTouched || digest != model.rackBaseline;
}

void InstrumentHostService::noteRackTouched()
{
    if (rackSettling || rack->getPerformance().rackTouched) return;
    const_cast<Performance&> (rack->getPerformance()).rackTouched = true;
    rackMarkDirty = true;
}

bool InstrumentHostService::saveRack (std::string name)
{
    ensureLibrary();
    name = txt::trim (name);
    const auto current = rack->getPerformance().rackRecordId;
    const bool over = name.empty();
    if (over) name = rack->getPerformance().name;
    if (name.empty()) { emitError ("Give the rack a name to save it."); return false; }

    std::string error;
    const auto captured = rack->captureState (&error);
    if (! error.empty()) { emitError ("Rack was not saved: " + error); return false; }

    // One rack to a name, as with files: the same name is the same rack.
    std::string recordId;
    const auto* own = library->find (current);
    if (over && own != nullptr && own->type == "rack" && ! own->factory) recordId = current;
    else
        for (const auto& record : library->allRecords())
            if (record.type == "rack" && ! record.factory && txt::equalsIgnoreCase (record.name, name)) { recordId = record.recordId; break; }

    if (recordId.empty())
        recordId = saveRackCapture (captured, name);
    else
    {
        auto next = rackRecordOf (captured, name);
        auto* record = library->edit (recordId, LibraryChanges::identity | LibraryChanges::parts);
        record->name = name;
        record->rackManifestJson = std::move (next.rackManifestJson);
        record->fingerprint = std::move (next.fingerprint);
        record->parts = std::move (next.parts);
        saveLibrary();
        if (options.emit != nullptr)
            options.emit ("instrumentHostLibrarySaved", cv::Value (cv::Object { { "name", name } }));
    }
    if (recordId.empty()) return false;

    auto& model = const_cast<Performance&> (rack->getPerformance());
    model.name = name;
    model.rackRecordId = recordId;
    rackSettling = true;
    savePerformance (false);
    emitRacks();
    return true;
}

void InstrumentHostService::emitRacks()
{
    LibraryQuery racks;
    racks.type = "rack";
    emitLibrary (racks, "setlist");
    emitLibrary (*libraryView);
}

void InstrumentHostService::replaceRack (Performance&& next, const std::string& label)
{
    const bool undoable = historyBlockedReason (false).empty();
    std::string before;
    HostEditHistory earlier;
    if (undoable)
    {
        if (! editHistory.expectedModel.empty() && editHistory.expectedModel != historyModel()) editHistory.clear();
        auto state = fromJson (historySnapshot());
        // Every plug-in of the rack comes back with the sound it had, not only the one an edit was about.
        if (auto* object = objectOf (state)) object->set ("historyRestoreAll", true);
        before = toJson (state);
        earlier = editHistory;
    }

    if (arrangementPlaying) stopArrangementPlayback (true);
    carryShow (rack->getPerformance(), next);
    // The song that was on brings a rack of its own, and this is another: Play fetches it again.
    if (auto& set = next.setlist; isPositiveAndBelow (set.currentIndex, set.items.size()))
        if (const auto& own = set.items[(size_t) set.currentIndex].rackRecordId; ! own.empty() && own != next.rackRecordId)
            set.currentIndex = -1;
    applyOtherRack (std::move (next));
    rackSettling = true;

    if (undoable)
    {
        editHistory = std::move (earlier);
        editHistory.record ({ std::move (before), label, {}, cb::counterMs() });
        historyRestorationPending = historyPendingLoads > 0;
        editHistory.expectedModel = historyModel();
    }
    savePerformance();
    emitState();
}

/** The open rack or show is saved first when the page asked for that. False when it could not be,
    and then nothing else happens either. */
bool InstrumentHostService::savedFirst (const cv::Value& payload, bool show)
{
    if (! boolOf (propOr (payload, "saveFirst", false))) return true;
    auto name = txt::trim (textOf (prop (payload, "saveName")));
    if (! show) return saveRack (name);
    const auto fileName = name.empty() ? currentShowFileName : show::fileNameFor (name);
    if (name.empty()) name = currentShowName;
    if (name.empty() || fileName.empty()) { emitError ("Give the show a name to save it."); return false; }
    return saveCurrentShowAs (name, fileName);
}

void InstrumentHostService::newShow()
{
    // The rack stays: a new evening is usually played on the same instruments. New rack is beside it.
    const auto before = historyBlockedReason (false).empty() ? historySnapshot() : std::string();
    if (arrangementPlaying) stopArrangementPlayback (true);
    auto& model = const_cast<Performance&> (rack->getPerformance());
    const auto transport = model.transport;
    stripShow (model);
    model.transport = transport;
    songCursorId.clear();
    songCursor = 0.0;
    songStoppedAt = -1.0;
    selectSongBacking ({});
    currentShowName.clear();
    currentShowFileName.clear();
    currentShowBuiltIn = false;
    showBaseline.clear();
    showMissing.clear();
    showChanged = false;
    showSaveDueMs = 0;
    ++showRevision;
    saveShowState();
    recompilePerformance();
    savePerformance (false);
    editHistory.clear();
    recordPartHistory (before, "New show");
    emitState();
}

bool InstrumentHostService::handleRackCommands (const std::string& cmd, const cv::Value& payload)
{
    if (cmd == "saveRack")
    {
        saveRack (textOf (prop (payload, "name")));
        emitState();
        return true;
    }
    if (cmd == "newRack")
    {
        if (savedFirst (payload, false)) replaceRack (Performance::create(), "New rack");
        return true;
    }
    if (cmd == "openRack")
    {
        ensureLibrary();
        const auto recordId = textOf (prop (payload, "recordId"));
        if (const auto* record = library->find (recordId); record == nullptr || record->type != "rack")
        {
            emitError ("That rack is gone.");
            return true;
        }
        if (! savedFirst (payload, false)) return true;
        const auto record = *library->find (recordId);
        library->noteRecordUsed (recordId, false, cb::nowMs());
        loadRackRecord (record);
        return true;
    }
    return false;
}

} // namespace conspire::host
