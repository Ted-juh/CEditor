// HostService_10.cpp — what is kept on its own, to be opened in any rack and any show: single songs,
// patterns, what stands in a block (notes, a drum grid, chords), and the LFOs, envelopes, MSEGs and
// random sources of the rack. Grooves and movements go here by themselves when they are kept.
// Not ported (Michael, 2027-01-01: "inside those it should be able to save certain stuff").
//
// Each is a file: Saved/<kind>/<name>.json in the data folder. Opening one gives a copy with ids of its
// own, so changing it changes neither the file nor what was opened from it before, until it is saved.
// Performance::savedAs remembers which file a thing came from, and a digest of what it was then.

#include "HostServiceAll.h"

#include <cl/Sha256.h>

#include <set>

namespace conspire::host
{
namespace
{
constexpr const char* savedFormat = "hostage-saved";

/** A file name for it that every system accepts; empty when nothing is left. */
std::string savedName (const std::string& typed)
{
    auto name = show::fileNameFor (typed);
    if (name.empty()) return {};
    name.resize (name.size() - show::extension().size());
    while (! name.empty() && name.back() == '.') name.pop_back();
    auto upper = txt::toLowerCase (name.substr (0, name.find ('.')));
    const bool device = upper == "con" || upper == "prn" || upper == "aux" || upper == "nul"
        || (upper.size() == 4 && (txt::startsWith (upper, "com") || txt::startsWith (upper, "lpt")) && upper[3] >= '0' && upper[3] <= '9');
    return device ? name + " -" : name;   // Windows opens a device of that name, not a file
}

/** What is in a pattern, whoever holds it: a block's notes, drum grid or chords, or a pattern of the page. */
bool holdsPattern (const std::string& kind) { return kind == "pattern" || kind == "notes" || kind == "drums" || kind == "chords"; }

/** One pattern, in a rack that is only names. */
std::optional<Performance> patternAlone (const Performance& from, const std::string& patternId)
{
    const auto* pattern = from.findPattern (patternId);
    if (pattern == nullptr) return {};
    auto only = from;
    stripShow (only);
    only.savedAs.clear();
    only.patterns.push_back (*pattern);
    return only;
}

/** Where the model keeps one kind of modulator. */
struct ModulatorKind { const char* kind; const char* list; const char* id; };
const ModulatorKind* modulatorKind (const std::string& kind)
{
    static constexpr ModulatorKind kinds[] { { "lfo", "midiLfos", "lfoId" }, { "envelope", "envelopes", "envelopeId" },
                                             { "mseg", "msegs", "msegId" }, { "random", "randomModulators", "randomId" } };
    for (const auto& one : kinds) if (kind == one.kind) return &one;
    return nullptr;
}

/** One modulator as it is saved: how it moves, not where an LFO sends MIDI on this computer. */
cv::Value modulatorAlone (const Performance& from, const ModulatorKind& as, const std::string& id)
{
    Performance only;
    const auto pick = [&] (const auto* found, auto& list) { if (found != nullptr) list.assign (1, *found); return found != nullptr; };
    auto& model = const_cast<Performance&> (from);
    const std::string kind = as.kind;
    const bool found = kind == "lfo" ? pick (model.findMidiLfo (id), only.midiLfos)
                     : kind == "envelope" ? pick (model.findEnvelope (id), only.envelopes)
                     : kind == "mseg" ? pick (model.findMseg (id), only.msegs)
                     : pick (model.findRandomModulator (id), only.randomModulators);
    if (! found) return {};
    for (auto& lfo : only.midiLfos) lfo.outputs.clear();
    const auto root = only.toVar();
    const auto* list = arrayOf (prop (root, as.list));
    return list != nullptr && ! list->empty() ? list->front() : cv::Value();
}

/** The song alone: its sections, blocks and what they play, in a rack that is only names. */
std::optional<Performance> songAlone (const Performance& from, const std::string& itemId)
{
    const auto& songs = from.setlist.items;
    const auto song = std::find_if (songs.begin(), songs.end(), [&] (const auto& item) { return item.itemId == itemId; });
    if (song == songs.end()) return {};

    auto only = from;
    stripShow (only);
    only.savedAs.clear();
    only.setlist.items.push_back (*song);
    std::set<std::string> scenes { song->sceneId }, patterns;
    for (const auto& section : song->sections.items) scenes.insert (section.sceneId);
    for (const auto& scene : from.scenes)
        if (scenes.count (scene.sceneId) != 0)
        {
            only.scenes.push_back (scene);
            for (const auto& clipId : scene.clipIds)
                if (const auto* clip = from.findClip (clipId); clip != nullptr && only.findClip (clipId) == nullptr)
                {
                    only.clips.push_back (*clip);
                    patterns.insert (clip->patternId);
                    patterns.insert (clip->fillPatternId);
                }
        }
    for (const auto& pattern : from.patterns)
        if (patterns.count (pattern.patternId) != 0) only.patterns.push_back (pattern);
    return only;
}
}

fs::path InstrumentHostService::savedFolder (const std::string& kind) const
{
    return options.dataDirectory / "Saved" / cb::pathFromUtf8 (kind);
}

void InstrumentHostService::refreshSavedList()
{
    savedList.clear();
    if (options.dataDirectory.empty()) return;
    for (const auto* kind : savedKinds)
    {
        const auto folder = savedFolder (kind);
        if (! folderExists (folder)) continue;
        for (const auto& file : filesWithExtension (folder, ".json")) savedList.push_back ({ kind, pathText (file.stem()), modifiedMs (file) });
    }
    std::sort (savedList.begin(), savedList.end(), [] (const auto& a, const auto& b) { return txt::compareIgnoreCase (a.name, b.name) < 0; });
}

std::optional<cv::Value> InstrumentHostService::savedContent (const std::string& kind, const std::string& id) const
{
    const auto& performance = rack->getPerformance();
    if (kind == "song" || holdsPattern (kind))
    {
        auto only = kind == "song" ? songAlone (performance, id) : patternAlone (performance, id);
        if (! only) return {};
        auto value = only->toVar();
        stripHistoryRuntime (value);
        return value;
    }
    if (const auto* as = modulatorKind (kind))
        if (auto value = modulatorAlone (performance, *as, id); value.isObject()) return value;
    return {};
}

std::string InstrumentHostService::savedDigest (const std::string& kind, const std::string& id) const
{
    std::string text;
    if (kind == "song")
    {
        // Only the song's own half: the rack under it may change as it likes.
        const auto only = songAlone (rack->getPerformance(), id);
        if (! only) return {};
        text = toJson (perf::setlistToVar (only->setlist));
        for (const auto& scene : only->scenes) text += toJson (perf::sceneToVar (scene));
        for (const auto& clip : only->clips) text += toJson (perf::clipToVar (clip));
        for (const auto& pattern : only->patterns) text += toJson (perf::patternToVar (pattern));
    }
    else if (holdsPattern (kind))
    {
        if (const auto* pattern = rack->getPerformance().findPattern (id)) text = toJson (perf::patternToVar (*pattern));
    }
    else if (const auto content = savedContent (kind, id)) text = toJson (*content);
    return text.empty() ? text : cl::sha256Hex (text);
}

/** Which saved things changed since. With `settle`, what had not changed still has not: another rack
    came under it and its ids moved along. */
void InstrumentHostService::refreshSavedMarks (bool settle)
{
    if (savedHold) return;
    std::set<std::string> changed;
    for (auto& [id, as] : const_cast<Performance&> (rack->getPerformance()).savedAs)
    {
        const auto digest = savedDigest (as.kind, id);
        if (digest.empty()) continue;   // removed, and Undo may bring it back
        if (settle && savedChanged.count (id) == 0) as.digest = digest;
        if (digest != as.digest) changed.insert (id);
    }
    savedChanged = std::move (changed);
}

void InstrumentHostService::applyOtherRack (Performance next)
{
    refreshSavedMarks (false);
    savedHold = true;   // not looked at halfway, with the new ids and the old digests
    applyPerformance (std::move (next));
    savedHold = false;
    refreshSavedMarks (true);
}

void InstrumentHostService::noteSavedAs (const std::string& kind, const std::string& id, const std::string& name)
{
    auto& saved = const_cast<Performance&> (rack->getPerformance()).savedAs;
    if (saved.size() > 500) std::erase_if (saved, [this] (const auto& entry) { return savedDigest (entry.second.kind, entry.first).empty(); });
    saved[id] = { kind, name, savedDigest (kind, id) };
    savedChanged.erase (id);
}

/** What is saved under a name is called that. */
void InstrumentHostService::callSaved (const std::string& kind, const std::string& id, const std::string& name)
{
    auto& performance = const_cast<Performance&> (rack->getPerformance());
    if (kind == "song")
        for (auto& item : performance.setlist.items)
            if (item.itemId == id) item.name = name;
    if (kind == "lfo") { if (auto* lfo = performance.findMidiLfo (id)) lfo->name = name; }
    if (kind == "envelope") { if (auto* envelope = performance.findEnvelope (id)) envelope->name = name; }
    if (kind == "mseg") { if (auto* mseg = performance.findMseg (id)) mseg->name = name; }
    if (kind == "random") { if (auto* random = performance.findRandomModulator (id)) random->name = name; }
    if (holdsPattern (kind))
        if (auto* pattern = performance.findPattern (id))
        {
            for (auto& clip : performance.clips)
                if (clip.patternId == id && (clip.name == pattern->name || ! clip.trackId.empty())) clip.name = name;
            pattern->name = name;
        }
}

cv::Value InstrumentHostService::savedPayload() const
{
    cv::Object lists, marks;
    for (const auto* kind : savedKinds)
    {
        cv::Array rows;
        for (const auto& entry : savedList)
            if (entry.kind == kind) rows.push_back (cv::Object { { "name", entry.name }, { "savedAtMs", entry.savedAtMs } });
        lists.set (kind, std::move (rows));
    }
    for (const auto& [id, as] : rack->getPerformance().savedAs)
        marks.set (id, cv::Object { { "kind", as.kind }, { "name", as.name }, { "changed", savedChanged.count (id) != 0 } });
    return cv::Object { { "lists", std::move (lists) }, { "marks", std::move (marks) } };
}

bool InstrumentHostService::openSavedSong (const cv::Value& content, const std::string& name)
{
    Performance saved;
    if (! Performance::fromVar (content, saved) || saved.setlist.items.size() != 1) return false;
    auto& performance = const_cast<Performance&> (rack->getPerformance());

    std::string carried;
    for (const auto& pattern : saved.patterns) carried += toJson (perf::patternToVar (pattern));
    auto ids = matchRacks (saved, performance, carried);
    // The song and all that is only its own gets new ids; a scene or clip of the Launcher that it
    // uses is the one in this Launcher, when that still has it.
    auto& song = saved.setlist.items.front();
    const auto fresh = [&] (const std::string& id) { if (! id.empty()) ids[id] = cb::uuid(); };
    fresh (song.itemId);
    for (const auto& section : song.sections.items) fresh (section.itemId);
    for (const auto& track : song.tracks) fresh (track.trackId);
    for (const auto& scene : saved.scenes) if (! scene.songId.empty() || performance.findScene (scene.sceneId) == nullptr) fresh (scene.sceneId);
    std::set<std::string> here;
    for (const auto& clip : saved.clips)
        if (! clip.trackId.empty() || performance.findClip (clip.clipId) == nullptr) fresh (clip.clipId);
        else { here.insert (clip.patternId); here.insert (clip.fillPatternId); }
    for (const auto& pattern : saved.patterns)
        if (here.count (pattern.patternId) == 0 || performance.findPattern (pattern.patternId) == nullptr)
        {
            fresh (pattern.patternId);
            for (const auto& lane : pattern.lanes) fresh (lane.laneId);
        }

    size_t clips = 0;
    for (const auto& clip : saved.clips) clips += ids.count (clip.clipId);
    if (performance.clips.size() + clips > (size_t) perf::PerformanceEngine::maxClips)
    {
        emitError ("There is no room for more blocks. Remove some you no longer use.");
        return true;
    }

    const auto moved = [&] (const cv::Value& value) { return fromJson (withIds (toJson (value), ids)); };
    perf::Setlist one;
    if (! perf::setlistFromVar (moved (perf::setlistToVar (saved.setlist)), one) || one.items.size() != 1) return false;
    for (const auto& pattern : saved.patterns)
        if (perf::Pattern next; ids.count (pattern.patternId) != 0 && perf::patternFromVar (moved (perf::patternToVar (pattern)), next))
            performance.patterns.push_back (std::move (next));
    for (const auto& clip : saved.clips)
        if (perf::Clip next; ids.count (clip.clipId) != 0 && perf::clipFromVar (moved (perf::clipToVar (clip)), next))
            performance.clips.push_back (std::move (next));
    for (const auto& scene : saved.scenes)
        if (perf::Scene next; ids.count (scene.sceneId) != 0 && perf::sceneFromVar (moved (perf::sceneToVar (scene)), next))
            performance.scenes.push_back (std::move (next));
    for (const auto& groove : saved.grooves)
        if (performance.grooves.size() < 32 && txt::contains (carried, groove.grooveId)
            && std::none_of (performance.grooves.begin(), performance.grooves.end(), [&] (const auto& g) { return g.grooveId == groove.grooveId; }))
            performance.grooves.push_back (groove);

    auto item = std::move (one.items.front());
    ensureLibrary();
    if (library->find (item.rackRecordId) == nullptr) item.rackRecordId.clear();
    if (item.rackRecordId.empty() && performance.findPage (item.pageId) == nullptr) item.pageId.clear();
    const auto itemId = item.itemId;
    item.name = name;
    performance.setlist.items.push_back (std::move (item));
    recompilePerformance();
    refreshSetlistPreloads();
    noteSavedAs ("song", itemId, name);
    return true;
}

/** On the Patterns page a pattern more; in a block, what the block plays from now on. */
bool InstrumentHostService::openSavedPattern (const std::string& kind, const cv::Value& content, const std::string& name, const cv::Value& place)
{
    Performance saved;
    if (! Performance::fromVar (content, saved) || saved.patterns.size() != 1) return false;
    auto& performance = const_cast<Performance&> (rack->getPerformance());
    auto& source = saved.patterns.front();
    const auto text = toJson (perf::patternToVar (source));
    auto ids = matchRacks (saved, performance, text);
    for (const auto& lane : source.lanes) ids[lane.laneId] = cb::uuid();
    perf::Pattern pattern;
    if (! perf::patternFromVar (fromJson (withIds (text, ids)), pattern)) return false;
    pattern.patternId = cb::uuid();
    pattern.name = name;
    pattern.variationGroupId.clear();   // B of a family that stayed behind is a pattern like any other
    pattern.variationLabel.clear();
    pattern.variationSourcePatternId.clear();

    auto id = pattern.patternId;
    if (textOf (prop (place, "trackId")).empty()) performance.patterns.push_back (std::move (pattern));
    else
    {
        const auto trackId = textOf (prop (place, "trackId"));
        const perf::SongTrack* track = nullptr;
        for (const auto& song : performance.setlist.items)
            for (const auto& candidate : song.tracks) if (candidate.trackId == trackId) track = &candidate;
        auto* scene = performance.findScene (textOf (prop (place, "sceneId")));
        if (track == nullptr || scene == nullptr || track->kind != kind) { emitError ("That does not fit on this track."); return true; }
        for (auto& lane : pattern.lanes)
            if (lane.type != perf::LaneType::parameter) lane.targetPartId = track->partId;
        if (auto* there = performance.findPattern (textOf (prop (place, "id"))))
        {
            id = pattern.patternId = there->patternId;
            *there = std::move (pattern);
        }
        else
        {
            if (performance.clips.size() >= (size_t) perf::PerformanceEngine::maxClips)
            {
                emitError ("There is no room for more blocks. Remove some you no longer use.");
                return true;
            }
            perf::Clip clip;
            clip.clipId = cb::uuid();
            clip.trackId = trackId;
            clip.patternId = id;
            clip.name = name;
            scene->clipIds.push_back (clip.clipId);
            performance.clips.push_back (std::move (clip));
            performance.patterns.push_back (std::move (pattern));
        }
    }
    callSaved (kind, id, name);
    recompilePerformance();
    noteSavedAs (kind, id, name);
    return true;
}

/** What is on the card becomes what was saved. It stays the same source, so its routes stay too. */
bool InstrumentHostService::openSavedModulator (const std::string& kind, const cv::Value& content, const std::string& name, const std::string& id)
{
    const auto& as = *modulatorKind (kind);
    if (! content.isObject()) return false;
    auto one = content;
    one.asObject().set (as.id, id);
    auto root = Performance::create().toVar();
    root.asObject().set (as.list, cv::Array { one });
    Performance saved;
    if (! Performance::fromVar (root, saved)) return false;

    auto& performance = const_cast<Performance&> (rack->getPerformance());
    const auto put = [&] (auto* here, auto& list)
    {
        if (here == nullptr) { emitError ("There is nothing here to open it in."); return true; }
        if (list.size() != 1) return false;
        auto next = list.front();
        next.enabled = here->enabled;
        if constexpr (std::is_same_v<std::decay_t<decltype (next)>, MidiLfo>) next.outputs = here->outputs;
        *here = std::move (next);
        callSaved (kind, id, name);
        noteSavedAs (kind, id, name);
        return true;
    };
    const bool read = kind == "lfo" ? put (performance.findMidiLfo (id), saved.midiLfos)
                    : kind == "envelope" ? put (performance.findEnvelope (id), saved.envelopes)
                    : kind == "mseg" ? put (performance.findMseg (id), saved.msegs)
                    : put (performance.findRandomModulator (id), saved.randomModulators);
    if (! read) return false;
    tickMidiLfos();
    tickEnvelopeGenerators();
    tickMsegs();
    tickRandomModulators();
    return true;
}

// -- grooves and movements: kept once, there in every rack -------------------------------------

void InstrumentHostService::refreshKept()
{
    keptGrooves.clear();
    keptShapes.clear();
    const auto each = [this] (const char* kind, const auto& take)
    {
        const auto folder = savedFolder (kind);
        if (! folderExists (folder)) return;
        auto files = filesWithExtension (folder, ".json");
        std::sort (files.begin(), files.end());
        for (const auto& file : files)
        {
            const auto document = fromJson (loadFileAsString (file));
            if (textOf (prop (document, "format")) == savedFormat && textOf (prop (document, "kind")) == kind) take (prop (document, "content"), file);
        }
    };
    each ("groove", [this] (const cv::Value& content, const fs::path& file)
    {
        if (perf::GrooveTemplate groove; perf::grooveTemplateFromVar (content, groove)) keptGrooves.push_back ({ std::move (groove), file });
    });
    each ("movement", [this] (const cv::Value& content, const fs::path& file)
    {
        if (perf::GestureShape shape; perf::gestureShapeFromVar (content, shape)) keptShapes.push_back ({ std::move (shape), file });
    });
}

/** Writes one under a name no other has; "" when there is no data folder or it will not be written. */
bool InstrumentHostService::keepInFile (const char* kind, const std::string& wanted, const std::function<cv::Value (const std::string&)>& content)
{
    if (options.dataDirectory.empty()) return false;
    const auto folder = savedFolder (kind);
    auto base = savedName (wanted);
    if (base.empty()) base = kind;
    auto name = base;
    for (int n = 2; fileExists (folder / cb::pathFromUtf8 (name + ".json")); ++n) name = base + " " + std::to_string (n);
    const cv::Value document (cv::Object { { "format", savedFormat }, { "version", 1 }, { "kind", kind }, { "content", content (name) } });
    if (! makeFolder (folder) || ! writeTextAtomically (folder / cb::pathFromUtf8 (name + ".json"), toJson (document))) return false;
    refreshKept();
    return true;
}

void InstrumentHostService::keepGroove (perf::GrooveTemplate groove)
{
    if (! keepInFile ("groove", groove.name, [&] (const auto& name) { groove.name = name; return perf::grooveTemplateToVar (groove); }))
        const_cast<Performance&> (rack->getPerformance()).grooves.push_back (std::move (groove));
}

void InstrumentHostService::keepShape (perf::GestureShape shape)
{
    if (! keepInFile ("movement", shape.name, [&] (const auto& name) { shape.name = name; return perf::gestureShapeToVar (shape); }))
        const_cast<Performance&> (rack->getPerformance()).gestureShapes.push_back (std::move (shape));
}

std::vector<perf::GrooveTemplate> InstrumentHostService::allGrooves() const
{
    auto all = rack->getPerformance().grooves;
    for (const auto& kept : keptGrooves)
        if (std::none_of (all.begin(), all.end(), [&] (const auto& one) { return one.grooveId == kept.first.grooveId; })) all.push_back (kept.first);
    return all;
}

std::vector<perf::GestureShape> InstrumentHostService::allShapes() const
{
    auto all = rack->getPerformance().gestureShapes;
    for (const auto& kept : keptShapes)
        if (std::none_of (all.begin(), all.end(), [&] (const auto& one) { return one.gestureId == kept.first.gestureId; })) all.push_back (kept.first);
    return all;
}

void InstrumentHostService::dropKept (const std::string& id)
{
    std::error_code ignored;
    for (const auto& kept : keptGrooves) if (kept.first.grooveId == id) fs::remove (kept.second, ignored);
    for (const auto& kept : keptShapes) if (kept.first.gestureId == id) fs::remove (kept.second, ignored);
    auto& performance = const_cast<Performance&> (rack->getPerformance());
    std::erase_if (performance.grooves, [&] (const auto& one) { return one.grooveId == id; });
    std::erase_if (performance.gestureShapes, [&] (const auto& one) { return one.gestureId == id; });
    refreshKept();
}

bool InstrumentHostService::handleSavedCommands (const std::string& cmd, const cv::Value& payload)
{
    if (cmd != "saveAs" && cmd != "openSaved" && cmd != "deleteSaved" && cmd != "refreshSaved") return false;
    if (options.dataDirectory.empty()) { emitError ("Saving needs a data folder, and this program has none."); return true; }
    if (cmd == "refreshSaved")
    {
        refreshSavedList();
        emitState();
        return true;
    }

    const auto kind = textOf (prop (payload, "kind"));
    const auto id = textOf (prop (payload, "id"));
    if (std::find (savedKinds.begin(), savedKinds.end(), kind) == savedKinds.end()) { emitError ("Unknown kind: " + kind); return true; }
    const auto& savedAs = rack->getPerformance().savedAs;
    auto name = savedName (textOf (prop (payload, "name")));
    if (name.empty() && cmd == "saveAs")
        if (const auto it = savedAs.find (id); it != savedAs.end() && it->second.kind == kind) name = it->second.name;
    if (name.empty()) { emitError ("Give it a name to save it."); return true; }
    const auto file = savedFolder (kind) / cb::pathFromUtf8 (name + ".json");

    if (cmd == "deleteSaved")
    {
        std::error_code error;
        if (! fs::remove (file, error) || error) emitError ("Could not delete " + pathText (file) + ".");
        auto& marks = const_cast<Performance&> (rack->getPerformance()).savedAs;
        std::erase_if (marks, [&] (const auto& entry) { return entry.second.kind == kind && entry.second.name == name; });
        refreshSavedList();
        savePerformance (false);
        emitState();
        return true;
    }

    if (cmd == "saveAs")
    {
        if (! txt::trim (textOf (prop (payload, "name"))).empty()) callSaved (kind, id, name);
        const auto content = savedContent (kind, id);
        if (! content) { emitError ("There is nothing to save."); return true; }
        const cv::Value document (cv::Object { { "format", savedFormat }, { "version", 1 }, { "kind", kind }, { "content", *content } });
        if (! makeFolder (file.parent_path()) || ! writeTextAtomically (file, toJson (document)))
        {
            emitError ("Could not write " + pathText (file) + ".");
            return true;
        }
        noteSavedAs (kind, id, name);
        refreshSavedList();
        savePerformance (false);
        if (options.emit != nullptr)
            options.emit ("instrumentHostSaved", cv::Value (cv::Object { { "name", name }, { "what", kind } }));
        emitState();
        return true;
    }

    const auto document = fromJson (loadFileAsString (file));
    if (textOf (prop (document, "format")) != savedFormat || textOf (prop (document, "kind")) != kind
        || ! openSaved (kind, prop (document, "content"), name, payload))
    {
        emitError ("\"" + name + "\" could not be read.");
        refreshSavedList();
        emitState();
        return true;
    }
    savePerformance();
    emitState();
    return true;
}

bool InstrumentHostService::openSaved (const std::string& kind, const cv::Value& content, const std::string& name, const cv::Value& place)
{
    if (kind == "song") return ! requireFeature (cl::Feature::scenesAndSetlists) || openSavedSong (content, name);
    if (modulatorKind (kind) != nullptr) return openSavedModulator (kind, content, name, textOf (prop (place, "id")));
    if (holdsPattern (kind)) return ! requireFeature (cl::Feature::patternEngine) || openSavedPattern (kind, content, name, place);
    return false;
}

} // namespace conspire::host
