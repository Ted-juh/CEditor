//
// HostService_3.cpp — InstrumentHostService, range 3 of 8 (old InstrumentHostService.cpp lines
// 6043–8976): handleCommand's groups H (patterns), I (scenes) and J (the rig). PORTING.md says how
// the .cpp was cut and what each piece became.

#include "HostServiceAll.h"
#include <iterator>
#include <limits>

namespace conspire::host
{

namespace
{
template <typename Row>
std::string updateShowCues (const cv::Value& fields, Row& row)
{
    decltype (row.oscCues) osc;
    decltype (row.midiCues) midi;
    if (hasProp (fields, "oscCues") && ! perf::readOscCues (prop (fields, "oscCues"), osc))
        return "Invalid OSC message.";
    if (hasProp (fields, "midiCues") && ! perf::readMidiCues (prop (fields, "midiCues"), midi))
        return "Invalid MIDI cue. Check its output, channel and values.";
    if (hasProp (fields, "oscCues")) row.oscCues = std::move (osc);
    if (hasProp (fields, "midiCues")) row.midiCues = std::move (midi);
    return {};
}

/** ported: the old list's move(): the item at `from` goes to `to`, the rest close up; a `to`
    past either end means the last place. */
template <typename T>
void moveItem (std::vector<T>& items, int from, int to)
{
    if (! isPositiveAndBelow (from, items.size()) || from == to)
        return;
    if (! isPositiveAndBelow (to, items.size()))
        to = (int) items.size() - 1;
    const auto first = items.begin();
    if (from < to) std::rotate (first + from, first + from + 1, first + to + 1);
    else           std::rotate (first + to, first + from, first + from + 1);
}

/** ported: the section-marker export wrote its file through the old framework's MIDI file
    writer. This is a format-0 Standard MIDI File of one track, written from the SMF 1.0
    specification: the header chunk, then the track chunk with each event's delta time as a
    variable-length quantity. `events` are (tick, message) in the order they were added; a stable
    sort puts them in time order. */
std::vector<std::uint8_t> singleTrackMidiFile (std::vector<std::pair<double, cm::MidiMessage>> events, int ticksPerQuarter)
{
    std::stable_sort (events.begin(), events.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<std::uint8_t> track;
    const auto varLength = [&track] (std::uint32_t value)
    {
        std::uint8_t groups[5] {};
        int count = 0;
        do { groups[count++] = static_cast<std::uint8_t> (value & 0x7f); value >>= 7; } while (value != 0 && count < 5);
        while (count > 1) track.push_back (static_cast<std::uint8_t> (groups[--count] | 0x80));
        track.push_back (groups[0]);
    };
    std::int64_t previous = 0;
    for (const auto& [tick, message] : events)
    {
        const auto at = std::max<std::int64_t> (previous, std::llround (tick));
        varLength (static_cast<std::uint32_t> (at - previous));
        previous = at;
        const auto* data = message.getRawData();
        track.insert (track.end(), data, data + message.getRawDataSize());
    }
    std::vector<std::uint8_t> file { 'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1,
                                     static_cast<std::uint8_t> ((ticksPerQuarter >> 8) & 0x7f),
                                     static_cast<std::uint8_t> (ticksPerQuarter & 0xff),
                                     'M', 'T', 'r', 'k' };
    const auto size = static_cast<std::uint32_t> (track.size());
    for (int shift = 24; shift >= 0; shift -= 8)
        file.push_back (static_cast<std::uint8_t> (size >> shift));
    file.insert (file.end(), track.begin(), track.end());
    return file;
}

/** ported: a main-thread MIDI buffer as the rack's event list, which sendPartMidi and
    sendHardwareMidi take now (they took the old framework's buffer). */
cr::MidiEvents rackEvents (const cm::MidiBuffer& buffer)
{
    int bytes = 0;
    for (const auto& event : buffer)
        bytes += event.message.getRawDataSize();
    cr::MidiEvents out (std::max (1, buffer.getNumEvents()), std::max (1, bytes));
    for (const auto& event : buffer)
        out.add (event.samplePosition, event.message.getRawData(), event.message.getRawDataSize());
    return out;
}
} // namespace

// -- a song: its tracks are rows, its sections columns, and a block is the clip where they cross ----

namespace
{
perf::Clip* blockOf (Performance& performance, const perf::Scene& scene, const std::string& trackId)
{
    for (const auto& id : scene.clipIds)
        if (auto* clip = performance.findClip (id); clip != nullptr && clip->trackId == trackId)
            return clip;
    return nullptr;
}

/** A block's pattern: `bars` long, as fine a grid as 64 steps allow (chords: a step a beat). */
perf::Pattern blockPattern (const perf::SongTrack& track, const std::string& name, int bars, double beatsPerBar)
{
    auto pattern = perf::Pattern::create (name);
    if (track.kind == "drums")
        for (const auto& [pitch, drum] : std::initializer_list<std::pair<int, const char*>> { { 36, "Kick" }, { 38, "Snare" },
                 { 42, "Closed hat" }, { 46, "Open hat" }, { 39, "Clap" }, { 45, "Tom" }, { 49, "Crash" }, { 51, "Ride" } })
        {
            pattern.lanes.push_back (perf::drumLane (pitch, track.partId, 10));
            pattern.lanes.back().name = drum;
        }
    else
    {
        perf::Lane lane;
        lane.laneId = cb::uuid();
        lane.type = track.kind == "chords" ? perf::LaneType::chord : perf::LaneType::note;
        lane.name = track.name;
        lane.targetPartId = track.partId;
        pattern.lanes.push_back (std::move (lane));
    }
    const double beats = bars * beatsPerBar;
    int rate = track.kind == "chords" ? 1 : 4;
    while (rate > 1 && beats * rate > 64) rate /= 2;
    for (auto& lane : pattern.lanes)
    {
        lane.stepsPerBeat = rate;
        lane.stepCount = clampTo (1, 64, roundToInt (beats * rate));
        lane.resizeSteps();
    }
    return pattern;
}
}

/** The same pattern with ids of its own. */
static perf::Pattern ownPattern (perf::Pattern pattern, const std::string& name)
{
    pattern.patternId = cb::uuid();
    pattern.name = name;
    for (auto& lane : pattern.lanes)
    {
        const auto was = lane.laneId;
        lane.laneId = cb::uuid();
        for (auto& other : pattern.lanes)
            if (other.lockSourceLaneId == was) other.lockSourceLaneId = lane.laneId;
    }
    return pattern;
}

std::optional<InstrumentHostService::CopiedBlock> InstrumentHostService::copyOfBlock (const Performance& performance, const std::string& clipId) const
{
    const auto* clip = performance.findClip (clipId);
    const auto* pattern = clip != nullptr ? performance.findPattern (clip->patternId) : nullptr;
    if (pattern == nullptr) return {};
    for (const auto& song : performance.setlist.items)
        for (const auto& track : song.tracks)
            if (track.trackId == clip->trackId) return CopiedBlock { track, *clip, *pattern };
    return {};
}

std::optional<InstrumentHostService::CopiedSection> InstrumentHostService::copyOfSection (const Performance& performance, const perf::ArrangementItem& item) const
{
    const auto* scene = performance.findScene (item.sceneId);
    if (scene == nullptr) return {};
    CopiedSection copy { item, *scene, {} };
    copy.scene.clipIds.clear();
    for (const auto& clipId : scene->clipIds)
    {
        if (auto block = copyOfBlock (performance, clipId)) copy.blocks.push_back (std::move (*block));
        else copy.scene.clipIds.push_back (clipId);   // a Launcher clip: the copy starts it too
    }
    return copy;
}

/** Sections made for a song live as long as it uses them, and their blocks as long as a section does. */
void InstrumentHostService::dropUnusedSongScenes (Performance& performance)
{
    std::vector<std::string> tracks;
    for (const auto& song : performance.setlist.items)
        for (const auto& track : song.tracks) tracks.push_back (track.trackId);

    std::erase_if (performance.scenes, [&] (const perf::Scene& scene)
    {
        if (scene.songId.empty()) return false;
        const auto uses = [&] (const auto& item) { return item.sceneId == scene.sceneId; };
        if (std::any_of (performance.arrangement.items.begin(), performance.arrangement.items.end(), uses)) return false;
        for (const auto& song : performance.setlist.items)
            if (song.sceneId == scene.sceneId
                || std::any_of (song.sections.items.begin(), song.sections.items.end(), uses)) return false;
        return true;
    });
    for (int i = (int) performance.clips.size(); --i >= 0;)
    {
        const auto clip = performance.clips[(size_t) i];
        if (clip.trackId.empty()) continue;
        const bool used = txt::contains (tracks, clip.trackId)
            && std::any_of (performance.scenes.begin(), performance.scenes.end(),
                            [&] (const auto& scene) { return txt::contains (scene.clipIds, clip.clipId); });
        if (used) continue;
        erasePerformanceClip (performance, i);
        removeUnusedClipPattern (performance, clip.patternId);
    }
}

bool InstrumentHostService::handleSongCommands (const std::string& cmd, const cv::Value& payload)
{
    if (cmd != "addSongTrack" && cmd != "setSongTrack" && cmd != "removeSongTrack" && cmd != "moveSongTrack"
        && cmd != "addSongSection" && cmd != "setSongBlock"
        && cmd != "setSongBlocks" && cmd != "copySongBlocks" && cmd != "copySongSection")
        return false;
    if (! requireFeature (cl::Feature::scenesAndSetlists)) return true;

    auto& performance = const_cast<Performance&> (rack->getPerformance());
    const auto songId = textOf (prop (payload, "songId"));
    const auto song = std::find_if (performance.setlist.items.begin(), performance.setlist.items.end(),
                                    [&] (const auto& item) { return item.itemId == songId; });
    if (song == performance.setlist.items.end()) { emitError ("Unknown song."); return true; }
    const auto done = [this]
    {
        recompilePerformance();
        savePerformance();
        emitState();
        return true;
    };

    const auto roomForClips = [&] (size_t more)
    {
        if (performance.clips.size() + more <= (size_t) perf::PerformanceEngine::maxClips) return true;
        emitError ("There is no room for more blocks. Remove some you no longer use.");
        return false;
    };
    // A copied block as one of `track`'s own, in `scene`. A name that was typed stays.
    const auto addCopy = [&] (const CopiedBlock& block, const perf::SongTrack& track, perf::Scene& scene)
    {
        const auto given = track.name + " " + scene.name;
        auto pattern = ownPattern (block.pattern, given);
        for (auto& lane : pattern.lanes)
            if (lane.type != perf::LaneType::parameter) lane.targetPartId = track.partId;
        auto clip = block.clip;
        clip.clipId = cb::uuid();
        clip.trackId = track.trackId;
        clip.patternId = pattern.patternId;
        if (clip.name == block.pattern.name) clip.name = given;
        scene.clipIds.push_back (clip.clipId);
        performance.patterns.push_back (std::move (pattern));
        performance.clips.push_back (std::move (clip));
    };
    const auto trackOf = [&] (const std::string& id)
    {
        return std::find_if (song->tracks.begin(), song->tracks.end(), [&] (const auto& candidate) { return candidate.trackId == id; });
    };
    const auto sectionOf = [&] (const std::string& id)
    {
        return std::find_if (song->sections.items.begin(), song->sections.items.end(), [&] (const auto& item) { return item.itemId == id; });
    };

    if (cmd == "copySongBlocks")
    {
        std::vector<CopiedBlock> copies;
        if (const auto* asked = arrayOf (prop (payload, "blocks")))
            for (const auto& place : *asked)
            {
                const auto* scene = performance.findScene (textOf (prop (place, "sceneId")));
                const auto* clip = scene != nullptr ? blockOf (performance, *scene, textOf (prop (place, "trackId"))) : nullptr;
                auto copy = clip != nullptr ? copyOfBlock (performance, clip->clipId) : std::nullopt;
                if (! copy) { emitError ("Unknown block."); return true; }
                copies.push_back (std::move (*copy));
            }
        copiedBlocks = std::move (copies);
        return true;
    }
    if (cmd == "copySongSection")
    {
        const auto item = sectionOf (textOf (prop (payload, "itemId")));
        if (item != song->sections.items.end()) copiedSection = copyOfSection (performance, *item);
        return true;
    }

    if (cmd == "setSongBlocks")
    {
        struct Put { perf::SongTrack track; std::string sceneId; CopiedBlock block; bool same; };
        std::vector<Put> puts;
        if (const auto* asked = arrayOf (prop (payload, "blocks")))
            for (const auto& place : *asked)
            {
                const auto track = trackOf (textOf (prop (place, "trackId")));
                const auto sceneId = textOf (prop (place, "sceneId"));
                const auto clipId = textOf (prop (place, "clipId"));
                const auto copied = intOf (propOr (place, "copied", -1));
                const auto block = ! clipId.empty() ? copyOfBlock (performance, clipId)
                                 : isPositiveAndBelow (copied, copiedBlocks.size()) ? std::optional (copiedBlocks[(size_t) copied]) : std::nullopt;
                if (track == song->tracks.end() || performance.findScene (sceneId) == nullptr || ! block) { emitError ("Unknown block."); return true; }
                if (block->track.kind != track->kind) { emitError ("That block does not fit on " + track->name + "."); return true; }
                // The block itself, as long as it is still there and stays on its own track.
                const bool same = boolOf (propOr (place, "same", false)) && block->clip.trackId == track->trackId
                                  && performance.findClip (block->clip.clipId) != nullptr;
                puts.push_back ({ *track, sceneId, *block, same });
            }
        if (! roomForClips ((size_t) std::count_if (puts.begin(), puts.end(), [] (const auto& put) { return ! put.same; }))) return true;

        const auto empty = [&] (const std::string& sceneId, const std::string& trackId)
        {
            auto* scene = performance.findScene (sceneId);
            const auto* clip = scene != nullptr ? blockOf (performance, *scene, trackId) : nullptr;
            if (clip != nullptr) txt::removeString (scene->clipIds, std::string (clip->clipId));
        };
        if (const auto* asked = arrayOf (prop (payload, "remove")))
            for (const auto& place : *asked) empty (textOf (prop (place, "sceneId")), textOf (prop (place, "trackId")));
        for (const auto& put : puts) empty (put.sceneId, put.track.trackId);
        for (const auto& put : puts)
        {
            auto& scene = *performance.findScene (put.sceneId);
            if (put.same) txt::addIfNotAlreadyThere (scene.clipIds, put.block.clip.clipId);
            else addCopy (put.block, put.track, scene);
        }
        dropUnusedSongScenes (performance);
        return done();
    }

    if (cmd == "addSongSection")
    {
        if (arrangementPlaying && &song->sections == &playingArrangement())
        {
            emitError ("Stop the song's sections before editing them.");
            return true;
        }
        perf::Scene scene;
        scene.sceneId = cb::uuid();
        scene.songId = songId;
        scene.name = txt::trim (textOf (prop (payload, "name")));
        if (scene.name.empty()) scene.name = "Section " + std::to_string (song->sections.items.size() + 1);
        // It says what plays, and leaves the mixer and the sounds as they are.
        perf::ArrangementItem item;
        item.bars = 8;
        std::vector<std::pair<CopiedBlock, perf::SongTrack>> blocks;
        bool leftOut = false;
        const auto from = sectionOf (textOf (prop (payload, "fromItemId")));
        const auto source = from != song->sections.items.end() ? copyOfSection (performance, *from)
                          : boolOf (propOr (payload, "copied", false)) ? copiedSection : std::nullopt;
        if (source)
        {
            // All it had, with blocks of its own. In another song they go to the tracks with the same names.
            const auto name = scene.name;
            const auto sceneId = scene.sceneId;
            scene = source->scene;
            scene.sceneId = sceneId;
            scene.songId = songId;
            scene.name = name;
            std::erase_if (scene.clipIds, [&] (const auto& clipId) { return performance.findClip (clipId) == nullptr; });
            item = source->item;
            for (const auto& block : source->blocks)
            {
                auto track = trackOf (block.track.trackId);
                if (track == song->tracks.end())
                    track = std::find_if (song->tracks.begin(), song->tracks.end(), [&] (const auto& candidate)
                                          { return candidate.kind == block.track.kind && candidate.name == block.track.name; });
                if (track == song->tracks.end()) leftOut = true;
                else blocks.emplace_back (block, *track);
            }
            if (! roomForClips (blocks.size())) return true;
        }
        item.itemId = cb::uuid();
        item.sceneId = scene.sceneId;
        item.name = scene.name;
        item.bars = clampTo (1, 128, intOf (propOr (payload, "bars", item.bars)));
        for (const auto& [block, track] : blocks) addCopy (block, track, scene);
        performance.scenes.push_back (std::move (scene));
        auto& items = song->sections.items;
        items.insert (items.begin() + clampTo (0, (int) items.size(), intOf (propOr (payload, "index", (int) items.size()))), std::move (item));
        if (leftOut) emitError ("Some blocks were left out: this song has no track with their name.");
        return done();
    }

    if (cmd == "addSongTrack")
    {
        perf::SongTrack track;
        track.trackId = cb::uuid();
        track.partId = textOf (prop (payload, "partId"));
        if (track.partId.empty()) track.partId = performance.focusedMidiPart();
        track.name = txt::trim (textOf (prop (payload, "name")));
        if (track.name.empty()) track.name = "Track " + std::to_string (song->tracks.size() + 1);
        const auto kind = textOf (prop (payload, "kind"));
        if (kind == "chords" || kind == "drums") track.kind = kind;
        song->tracks.push_back (std::move (track));
        return done();
    }

    const auto trackId = textOf (prop (payload, "trackId"));
    const auto track = trackOf (trackId);
    if (track == song->tracks.end()) { emitError ("Unknown track."); return true; }

    if (cmd == "setSongTrack")
    {
        if (const auto name = txt::trim (textOf (prop (payload, "name"))); ! name.empty()) track->name = name;
        if (const auto follow = textOf (prop (payload, "follow")); follow == "off" || follow == "nearest" || follow == "root")
            track->follow = follow;
        track->silent = boolOf (propOr (payload, "silent", track->silent));
        track->byHand = boolOf (propOr (payload, "byHand", track->byHand));
        if (const auto partId = textOf (prop (payload, "partId")); ! partId.empty() && partId != track->partId)
        {
            track->partId = partId;
            for (const auto& clip : performance.clips)
                if (clip.trackId == trackId)
                    if (auto* pattern = performance.findPattern (clip.patternId))
                        for (auto& lane : pattern->lanes)
                            if (lane.type != perf::LaneType::parameter) lane.targetPartId = partId;
        }
        return done();
    }
    if (cmd == "removeSongTrack")
    {
        song->tracks.erase (track);
        dropUnusedSongScenes (performance);
        return done();
    }
    if (cmd == "moveSongTrack")
    {
        moveItem (song->tracks, (int) (track - song->tracks.begin()),
                  clampTo (0, (int) song->tracks.size() - 1, intOf (prop (payload, "index"))));
        return done();
    }

    // setSongBlock: action new | put | own | length | remove, on this track in this section.
    const auto action = textOf (prop (payload, "action"));
    auto* scene = performance.findScene (textOf (prop (payload, "sceneId")));
    if (scene == nullptr) { emitError ("Unknown section."); return true; }
    const auto* present = blockOf (performance, *scene, trackId);
    const auto presentId = present != nullptr ? present->clipId : std::string();
    const auto beatsPerBar = performance.transport.timeSignatureNumerator * 4.0
                             / std::max (1, performance.transport.timeSignatureDenominator);
    const auto replace = [&] (perf::Scene& where, const std::string& old, const std::string& with)
    {
        if (! old.empty()) txt::removeString (where.clipIds, old);
        if (! with.empty()) txt::addIfNotAlreadyThere (where.clipIds, with);
    };
    const auto addBlock = [&] (perf::Pattern pattern)
    {
        if (! roomForClips (1)) return;
        perf::Clip clip;
        clip.clipId = cb::uuid();
        clip.trackId = trackId;
        clip.name = pattern.name;
        clip.patternId = pattern.patternId;
        performance.patterns.push_back (std::move (pattern));
        replace (*scene, presentId, clip.clipId);
        performance.clips.push_back (std::move (clip));
    };

    if (action == "new")
        addBlock (blockPattern (*track, track->name + " " + scene->name,
                                clampTo (1, 16, intOf (propOr (payload, "bars", 1))), beatsPerBar));
    else if (action == "own" && present != nullptr)
    {
        if (const auto* source = performance.findPattern (present->patternId))
            addBlock (ownPattern (*source, track->name + " " + scene->name));
    }
    else if (action == "length" && present != nullptr)
    {
        // Longer repeats what is there; shorter keeps the start.
        const auto beats = clampTo (1, 16, intOf (prop (payload, "bars"))) * beatsPerBar;
        if (auto* pattern = performance.findPattern (present->patternId))
            for (auto& lane : pattern->lanes)
            {
                auto old = lane.steps;
                // Past 64 steps the grid gets coarser: every second step goes.
                while (lane.stepsPerBeat % 2 == 0 && beats * lane.stepsPerBeat > 64)
                {
                    lane.stepsPerBeat /= 2;
                    for (size_t i = 0; i * 2 < old.size(); ++i) old[i] = old[i * 2];
                    old.resize ((old.size() + 1) / 2);
                }
                lane.steps = old;
                lane.stepCount = clampTo (1, 64, roundToInt (beats * lane.stepsPerBeat));
                lane.resizeSteps();
                if (! old.empty())
                    for (size_t i = old.size(); i < lane.steps.size(); ++i) lane.steps[i] = old[i % old.size()];
            }
    }
    else if (action == "put")
    {
        const auto clipId = textOf (prop (payload, "clipId"));
        const auto* clip = performance.findClip (clipId);
        if (clip == nullptr || clip->trackId != trackId) { emitError ("Unknown block."); return true; }
        replace (*scene, presentId, clipId);
    }
    else if (action == "remove")
        replace (*scene, presentId, {});
    dropUnusedSongScenes (performance);
    return done();
}

bool InstrumentHostService::handlePatternCommands (const std::string& cmd, const cv::Value& payload)
{

    // -- Stage 6: transport ----------------------------------------------------------------

    if (cmd == "transportPlay" || cmd == "transportStop" || cmd == "transportContinue")
    {
        // "songId" is the song on the page where play was pressed. On stage it starts from the top.
        const auto songId = textOf (prop (payload, "songId"));
        if (! songId.empty() && ! requireFeature (cl::Feature::scenesAndSetlists)) return true;
        if (cmd == "transportPlay")      playTransport (songId, stageLocked || boolOf (propOr (payload, "fromTop", false)));
        else if (cmd == "transportStop") stopTransport();
        else                             continueTransport();
        emitState();
        return true;
    }

    if (cmd == "setTempo")
    {
        auto& performance = rack->getPerformance();
        const auto tempo = clampTo (20.0, 300.0, doubleOf (propOr (payload, "tempo", 120.0)));
        rack->getEngine().getTransport().setTempo (tempo);
        const_cast<Performance&> (performance).transport.tempo = tempo;
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "setTimeSignature")
    {
        const auto numerator = clampTo (1, 32, intOf (propOr (payload, "numerator", 4)));
        const auto denominator = clampTo (2, 16, intOf (propOr (payload, "denominator", 4)));
        rack->getEngine().getTransport().setTimeSignature (numerator, denominator);
        auto& settings = const_cast<Performance&> (rack->getPerformance()).transport;
        settings.timeSignatureNumerator = numerator;
        settings.timeSignatureDenominator = denominator;
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "setTransportPosition")
    {
        auto& transport = rack->getEngine().getTransport();
        const auto ppq = doubleOf (propOr (payload, "ppq", 0.0));
        if (const auto song = songToPlay ({})) moveSong (*song, ppq / transport.barLengthPpq(), false);
        else { shownAtCursor = false; transport.setPosition (ppq); }
        emitState();
        return true;
    }

    // To a bar of the song, counted from 0, or "by" so many bars on or back.
    if (cmd == "moveSong")
    {
        const auto asked = textOf (prop (payload, "songId"));
        if (const auto song = songToPlay (asked))
        {
            const bool by = hasProp (*objectOf (payload), "by");
            moveSong (*song, doubleOf (propOr (payload, by ? "by" : "bars", 0.0)), by);
        }
        else if (! hasProp (*objectOf (payload), "by"))
            rack->getEngine().getTransport().setPosition (0.0);
        emitState();
        return true;
    }

    if (cmd == "setExternalClock")
    {
        const auto enabled = boolOf (propOr (payload, "enabled", false));
        if (enabled && (linkConsentPending || rack->getEngine().getTransport().linkPeers() >= 0)) setLinkEnabled (false);
        rack->getEngine().getTransport().setExternalClockEnabled (enabled);
        const_cast<Performance&> (rack->getPerformance()).transport.externalClock = enabled;
        savePerformance();
        emitState();
        return true;
    }

    // -- Stage 6: patterns, lanes and steps -------------------------------------------------

    if (cmd == "extractGrooveTemplate")
    {
        if (! requireFeature (cl::Feature::patternEngine))
            return true;

        auto& performance = const_cast<Performance&> (rack->getPerformance());
        if (performance.grooves.size() >= 32)
        {
            emitError ("Remove a groove before keeping another one.");
            return true;
        }

        const auto* pattern = performance.findPattern (
            textOf (prop (payload, "patternId")));
        if (pattern == nullptr)
        {
            emitError ("Unknown pattern.");
            return true;
        }

        auto groove = perf::grooveFromLane (*pattern,
                                            textOf (prop (payload, "laneId")),
                                            textOf (prop (payload, "name")));
        // Same floor as an imported groove: two offsets is the least that can describe a feel,
        // and grooveFromLane answers with none when there was nothing to read.
        if (groove.timingOffsets.size() < 2)
        {
            emitError ("That lane has no feel to read — it needs at least two steps.");
            return true;
        }

        groove.grooveId = cb::uuid();
        performance.grooves.push_back (std::move (groove));
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "importGrooveTemplate" || cmd == "removeGrooveTemplate"
        || cmd == "applyGrooveTemplate")
    {
        if (! requireFeature (cl::Feature::patternEngine))
            return true;

        auto& performance = const_cast<Performance&> (rack->getPerformance());
        if (cmd == "importGrooveTemplate")
        {
            if (performance.grooves.size() >= 32)
            {
                emitError ("Remove a groove before importing another one.");
                return true;
            }

            perf::GrooveTemplate groove;
            groove.grooveId = cb::uuid();
            groove.name = firstCharacters (txt::trim (textOf (propOr (payload, "name", "Imported groove"))), 80);
            if (groove.name.empty())
                groove.name = "Imported groove";
            groove.source = "imported";
            groove.stepsPerBeat = clampTo (1, 16,
                intOf (propOr (payload, "stepsPerBeat", 4)));
            if (const auto* values = arrayOf (prop (payload, "timingOffsets")))
                for (const auto& value : *values)
                {
                    if (groove.timingOffsets.size() >= 64)
                        break;
                    groove.timingOffsets.push_back (clampTo (-0.5f, 0.5f,
                                                             (float) doubleOf (value)));
                }
            if (groove.timingOffsets.size() < 2)
            {
                emitError ("A groove needs at least two timing offsets.");
                return true;
            }
            if (const auto* values = arrayOf (prop (payload, "velocityMultipliers")))
                for (const auto& value : *values)
                {
                    if (groove.velocityMultipliers.size() >= 64)
                        break;
                    groove.velocityMultipliers.push_back (clampTo (0.25f, 2.0f,
                                                                    (float) doubleOf (value)));
                }
            performance.grooves.push_back (std::move (groove));
        }
        else
        {
            const auto grooveId = textOf (prop (payload, "grooveId"));
            int grooveIndex = -1;
            for (int i = 0; i < performance.grooves.size(); ++i)
                if (performance.grooves[i].grooveId == grooveId)
                {
                    grooveIndex = i;
                    break;
                }
            if (grooveIndex < 0)
            {
                emitError ("Unknown groove template.");
                return true;
            }

            if (cmd == "removeGrooveTemplate")
            {
                if (performance.grooves[grooveIndex].source == "factory")
                {
                    emitError ("Factory grooves cannot be removed.");
                    return true;
                }
                performance.grooves.erase (performance.grooves.begin() + (grooveIndex));
            }
            else
            {
                auto* pattern = performance.findPattern (
                    textOf (prop (payload, "patternId")));
                if (pattern == nullptr)
                {
                    emitError ("Unknown pattern.");
                    return true;
                }
                perf::applyGrooveTemplate (*pattern, performance.grooves[grooveIndex],
                    clampTo (0.0f, 1.0f,
                        (float) doubleOf (propOr (payload, "amount", 1.0))),
                    boolOf (propOr (payload, "applyVelocity", true)));
                recompilePerformance();
            }
        }

        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "extractGestureShape")
    {
        if (! requireFeature (cl::Feature::patternEngine))
            return true;

        auto& performance = const_cast<Performance&> (rack->getPerformance());
        if (performance.gestureShapes.size() >= 32)
        {
            emitError ("Remove a gesture before keeping another one.");
            return true;
        }

        const auto* pattern = performance.findPattern (
            textOf (prop (payload, "patternId")));
        if (pattern == nullptr)
        {
            emitError ("Unknown pattern.");
            return true;
        }

        auto shape = perf::gestureFromLane (*pattern,
                                            textOf (prop (payload, "laneId")),
                                            textOf (prop (payload, "name")));
        // gestureFromLane answers with nothing when there was nothing to read: a lane that is
        // not a parameter or cc lane, or one with fewer than two moves in it.
        if (shape.points.size() < 2)
        {
            emitError ("That lane has no movement to read — it needs at least two steps that "
                       "moved something.");
            return true;
        }

        shape.gestureId = cb::uuid();
        performance.gestureShapes.push_back (std::move (shape));
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "importGestureShape" || cmd == "removeGestureShape"
        || cmd == "applyGestureShape")
    {
        if (! requireFeature (cl::Feature::patternEngine))
            return true;

        auto& performance = const_cast<Performance&> (rack->getPerformance());
        if (cmd == "importGestureShape")
        {
            if (performance.gestureShapes.size() >= 32)
            {
                emitError ("Remove a gesture before importing another one.");
                return true;
            }

            perf::GestureShape shape;
            shape.gestureId = cb::uuid();
            shape.name = firstCharacters (txt::trim (textOf (propOr (payload, "name", "Imported gesture"))), 80);
            if (shape.name.empty())
                shape.name = "Imported gesture";
            shape.source = "imported";
            if (const auto* values = arrayOf (prop (payload, "points")))
                for (const auto& value : *values)
                {
                    if (shape.points.size() >= perf::gestureShapePoints)
                        break;
                    shape.points.push_back (clampTo (0.0f, 1.0f, (float) doubleOf (value)));
                }
            if (shape.points.size() < 2)
            {
                emitError ("A gesture needs at least two points — one value is a position, "
                           "not a movement.");
                return true;
            }
            performance.gestureShapes.push_back (std::move (shape));
        }
        else
        {
            const auto gestureId = textOf (prop (payload, "gestureId"));
            int gestureIndex = -1;
            for (int i = 0; i < performance.gestureShapes.size(); ++i)
                if (performance.gestureShapes[i].gestureId == gestureId)
                {
                    gestureIndex = i;
                    break;
                }
            if (gestureIndex < 0)
            {
                emitError ("Unknown gesture shape.");
                return true;
            }

            if (cmd == "removeGestureShape")
            {
                if (performance.gestureShapes[gestureIndex].source == "factory")
                {
                    emitError ("Factory gestures cannot be removed.");
                    return true;
                }
                performance.gestureShapes.erase (performance.gestureShapes.begin() + (gestureIndex));
            }
            else
            {
                auto* pattern = performance.findPattern (
                    textOf (prop (payload, "patternId")));
                if (pattern == nullptr)
                {
                    emitError ("Unknown pattern.");
                    return true;
                }
                // A gesture goes on ONE named lane, unlike a groove, which is the timing of a
                // whole pattern. A filter sweep is a movement of one thing.
                if (! perf::applyGestureShape (*pattern,
                                               performance.gestureShapes[gestureIndex],
                                               textOf (prop (payload, "laneId")),
                                               clampTo (0.0f, 1.0f,
                                                   (float) doubleOf (propOr (payload, "amount", 1.0)))))
                {
                    emitError ("A gesture goes on a parameter or CC lane — pick one of those.");
                    return true;
                }
                recompilePerformance();
            }
        }

        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "inspectDrumMidi" || cmd == "importDrumBars" || cmd=="useDrumMidiBacking")
    {
        if (!requireFeature (cl::Feature::patternEngine)) return true;
        const auto name = legalFileName (textOf (prop (payload, "name")));
        const auto encoded = textOf (prop (payload, "bytes"));
        // ported: the decoded bytes were a memory stream; a byte vector now.
        std::vector<std::uint8_t> decoded;
        std::optional<std::string> decodedText;
        if (!(txt::endsWithIgnoreCase (name, ".mid") || txt::endsWithIgnoreCase (name, ".midi"))
            || encoded.empty() || encoded.length() > 45*1024*1024 || !(decodedText = cb::fromBase64 (encoded)) || decodedText->size()>32*1024*1024)
        { emitError ("Choose a MIDI file up to 32 MiB."); return true; }
        decoded.assign (decodedText->begin(), decodedText->end());
        if(cmd=="useDrumMidiBacking")
        {
            if(!requireFeature(cl::Feature::scenesAndSetlists))return true;
            const auto id=textOf (prop (payload, "itemId"));
            for(const auto& item:rack->getPerformance().setlist.items)if(item.itemId==id)
            {
                if(item.backing.size()>=64 || std::any_of(item.backing.begin(),item.backing.end(),[](const auto& stem){return stem.isMidi();}))
                {emitError("Choose a song with space and no existing MIDI backing.");return true;}
                perf::MidiBackingFile midi;
                if (const auto read = midi.read (decoded); read.failed())
                { emitError (read.getErrorMessage()); return true; }
                const auto directory=options.dataDirectory / ("Backing files");
                const auto asset=directory / (cl::sha256Hex (*decodedText)+".mid");
                std::error_code directoryError;
                fs::create_directories (directory, directoryError);
                if(! folderExists (directory) || (!fileExists (asset) && !writeTextAtomically (asset, *decodedText)))
                {emitError("Could not store MIDI backing.");return true;}
                perf::BackingStem stem;
                stem.name=name;stem.asset=pathText (asset.filename());stem.trackNames=midi.names;
                for(size_t i=0;i<midi.names.size();++i)stem.trackParts.push_back ({});
                auto stems=item.backing;stems.push_back (stem);
                cv::Value update { cv::Object {} };
                auto& edit=*objectOf (update);
                edit.set ("cmd","setSetlistItem");edit.set ("itemId",id);edit.set ("backing",perf::backingStemsToVar(stems));
                handleCommand(update);return true;
            }
            emitError("Choose a setlist song for the backing.");return true;
        }
        practice::Score score;
        auto result = practice::readScore (name,decoded,score);
        if (result.failed()) { emitError (result.getErrorMessage()); return true; }
        if (cmd == "inspectDrumMidi")
        {
            std::vector<cv::Value> tracks;
            for (const auto& t : score.tracks)
            {
                cv::Object row;
                row.set ("id",t.id);
                row.set ("name",t.name);
                row.set ("drums",t.drums);
                std::vector<cv::Value> density;
                const size_t bins=std::min<size_t>(128,score.bars.size());
                std::vector<int> counts(bins);
                for(const auto& note:t.notes) if(bins)
                {
                    auto next=std::upper_bound(score.bars.begin(),score.bars.end(),note.beat,
                        [](double beat,const auto& bar){return beat<bar.beat;});
                    auto bar=std::max<std::ptrdiff_t>(0,next-score.bars.begin()-1);
                    ++counts[(size_t)bar*bins/score.bars.size()];
                }
                for(auto count:counts)density.push_back (count);
                row.set ("density",density);
                tracks.push_back (cv::Value (std::move (row)));
            }
            cv::Object info;
            info.set ("request",prop (payload, "request"));
            info.set ("tracks",tracks);
            info.set ("bars",(int)score.bars.size());
            if (options.emit) options.emit ("instrumentHostDrumFile",cv::Value (std::move (info)));
            return true;
        }
        auto& performance = const_cast<Performance&> (rack->getPerformance());
        const auto target = textOf (prop (payload, "partId"));
        const auto* part = performance.findPart (target);
        if (!part || part->liveInput) { emitError ("Choose a drum instrument in the rack."); return true; }
        const auto track = std::find_if (score.tracks.begin(),score.tracks.end(),[&](const auto& t){return t.id==textOf (prop (payload, "track"));});
        if (track == score.tracks.end()) {emitError ("Choose a track from the MIDI file."); return true;}
        perf::Pattern imported;
        int collisions=0;
        result = perf::importDrumBars (score,*track,intOf (prop (payload, "first"))-1,intOf (prop (payload, "count")),
                                       intOf (prop (payload, "rate")),boolOf (prop (payload, "keepFeel")),target,imported,&collisions,boolOf (prop (payload, "even")),boolOf (prop (payload, "melodic")));
        if (result.failed()) { emitError (result.getErrorMessage()); return true; }
        int skipped=0;
        const auto destination=textOf (prop (payload, "destination"));
        if(destination.empty()) performance.patterns.push_back (std::move(imported));
        else
        {
            auto* pattern=performance.findPattern(destination);
            if(!pattern){emitError("The selected destination pattern is gone.");return true;}
            for(auto& row:imported.lanes)
            {
                auto found=std::find_if(pattern->lanes.begin(),pattern->lanes.end(),[&](const perf::Lane& lane){
                    return lane.type==row.type && lane.targetPartId==row.targetPartId && lane.channel==row.channel
                        && (row.type!=perf::LaneType::drum || lane.drumNote==row.drumNote);
                });
                if(found==pattern->lanes.end())
                {
                    if(!boolOf (propOr (payload, "newLanes", true))){++skipped;continue;}
                    pattern->lanes.push_back (std::move(row));
                }
                else
                {
                    // A matching lane keeps its assignments and locks; the chosen bars replace its step grid.
                    found->stepCount=row.stepCount;found->stepsPerBeat=row.stepsPerBeat;found->steps=std::move(row.steps);
                    for(auto& lock:pattern->lanes)if(lock.lockSourceLaneId==found->laneId)
                    {lock.stepCount=found->stepCount;lock.stepsPerBeat=found->stepsPerBeat;lock.resizeSteps();}
                }
            }
        }
        if(options.emit)
        {
            cv::Value report { cv::Object {} };auto& fields=*objectOf (report);
            fields.set ("request",prop (payload, "request"));fields.set ("imported",true);
            fields.set ("collisions",collisions);fields.set ("skipped",skipped);
            options.emit("instrumentHostDrumFile",report);
        }
        recompilePerformance(); savePerformance(); emitState();
        return true;
    }

    if(cmd=="beatboxTrain" || cmd=="beatboxRecord" || cmd=="beatboxCancel")
    {
        if(!requireFeature(cl::Feature::patternEngine))return true;
        if (cmd == "beatboxCancel")
        {
            if (hasProp (payload, "patternId") && textOf (prop (payload, "patternId")) != beatbox.pattern) return true;
            if (auto* previous = rack->inputTools (beatbox.input)) previous->beatbox.stop();
            beatbox.mode.clear();
            beatbox.hits.clear();
            beatbox.examples.clear();
            emitState();
            return true;
        }
        BeatboxTake next;
        next.input = textOf (prop (payload, "input"));
        next.pattern = textOf (prop (payload, "patternId"));
        next.lane = textOf (prop (payload, "laneId"));
        const auto* mic = rack->getPerformance().findPart (next.input);
        auto* tools = rack->inputTools (next.input);
        const auto* pattern = rack->getPerformance().findPattern (next.pattern);
        if (! mic || ! mic->liveInput || ! tools || ! pattern)
        { emitError ("Choose a live microphone part and a drum pattern."); return true; }
        next.endpoint = beatboxEndpoint (*mic);
        const auto profile = beatboxProfile (next.endpoint);
        for (const auto& lane : pattern->lanes)
        {
            if (lane.type != perf::LaneType::drum) continue;
            const auto& rows = prop (profile, std::to_string (lane.drumNote));
            if (sizeOf (rows) != 4) continue;
            std::vector<std::array<float,4>> examples;
            for (const auto& row : *arrayOf (rows))
            {
                std::array<float,4> shape;
                if (sizeOf (row) != 4) break;
                bool valid = true;
                for (int i = 0; i < 4; ++i)
                {
                    const auto& v = itemOf (row, i);
                    shape[(size_t)i] = (float) doubleOf (v);
                    valid &= (v.isDouble() || v.isInt()) && std::isfinite (shape[(size_t)i]);
                }
                if (! valid) break;
                examples.push_back (shape);
            }
            if (examples.size() == 4) next.classes.emplace (lane.laneId, std::move (examples));
        }
        if (cmd == "beatboxTrain")
        {
            const auto* lane = pattern->findLane (next.lane);
            if (! lane || lane->type != perf::LaneType::drum) { emitError ("Choose the drum to teach."); return true; }
            next.trainingNote = lane->drumNote;
            next.mode = "train";
        }
        else
        {
            auto& transport = rack->getEngine().getTransport();
            if (! transport.isPlaying()) { emitError ("Start the transport and click before recording a take."); return true; }
            if (next.classes.empty()) { emitError ("Teach four examples of a drum sound first."); return true; }
            next.start = transport.nextBoundary (transport.getPositionPpq()+0.001, perf::Quantize::bar) + transport.barLengthPpq();
            next.bars = clampTo (1,4,intOf (propOr (payload, "bars", 1)));
            next.end = next.start + next.bars * transport.barLengthPpq();
            if ((next.end-next.start)*4 > 64.0001) { emitError ("Choose fewer bars to fit 64 steps."); return true; }
            next.mode = "record";
        }
        if (auto* previous = rack->inputTools (beatbox.input)) previous->beatbox.stop();
        beatbox = std::move (next);
        cr::BeatboxCapture::Hit stale;
        while (tools->beatbox.pop (stale)) {}
        tools->beatbox.start();
        emitState();
        return true;
    }
    if(cmd=="correctBeatboxHit")
    {
        if(beatbox.mode!="review" || beatbox.pattern!=textOf (prop (payload, "patternId")))return true;
        const int index=intOf (prop (payload, "index"));
        if(!isPositiveAndBelow(index,beatbox.hits.size()))return true;
        const auto id=textOf (prop (payload, "laneId"));
        const auto* pattern=rack->getPerformance().findPattern(beatbox.pattern);
        if(!pattern)return true;
        if(id.empty())beatbox.hits.erase (beatbox.hits.begin() + (index));
        else
        {
            const auto* lane=pattern->findLane(id);
            if(!lane || lane->type!=perf::LaneType::drum)return true;
            auto* hit=objectOf (beatbox.hits[index]);
            hit->set ("laneId",id);hit->set ("unsure",false);
        }
        emitState();return true;
    }
    if(cmd=="keepBeatboxTake")
    {
        auto& rig=const_cast<Performance&>(rack->getPerformance());
        auto* source=rig.findPattern(beatbox.pattern);
        if(beatbox.mode != "review" || beatbox.pattern != textOf (prop (payload, "patternId"))
           || !source || beatbox.hits.empty() || !requireFeature(cl::Feature::patternEngine)) return true;
        auto take=perf::Pattern::create(source->name+" · beatbox");
        const int length=clampTo(1,64,roundToInt((beatbox.end-beatbox.start)*4));
        bool hasHit = false;
        for(const auto& lane:source->lanes) if(lane.type==perf::LaneType::drum)
        {
            auto row=perf::drumLane(lane.drumNote,lane.targetPartId,lane.channel);
            row.name=lane.name;row.stepCount=length;row.resizeSteps();
            for(const auto& hit:beatbox.hits) if(textOf (prop (hit, "laneId"))==lane.laneId)
            {
                double phase=doubleOf (prop (hit, "beat"))*4;int i=clampTo(0,length-1,roundToInt(phase));
                auto& step=row.steps[i];
                if(step.active && step.velocity>=intOf (prop (hit, "velocity"))) continue;
                hasHit = true;
                step.active=true;step.velocity=intOf (prop (hit, "velocity"));step.microtiming=clampTo(-.5f,.5f,(float)(phase-i));
            }
            take.lanes.push_back (std::move(row));
        }
        if (! hasHit) { emitError ("Assign the hits to existing drum lanes before keeping the take."); return true; }
        rig.patterns.push_back (std::move(take));beatbox.hits.clear();beatbox.mode={};
        recompilePerformance();savePerformance();emitState();return true;
    }
    if (cmd=="takeKitGroove")
    {
        if (!requireFeature(cl::Feature::patternEngine)) return true;
        auto& rig=const_cast<Performance&>(rack->getPerformance());
        auto& transport=rack->getEngine().getTransport();
        const auto id=textOf (prop (payload, "patternId"));
        const auto* pattern=rig.findPattern(id);
        if (!pattern || !transport.isPlaying()) { emitError("Play along with the running transport before taking the groove."); return true; }
        if(rig.grooves.size()>=32){emitError("Remove a groove before keeping another one.");return true;}
        const int bars=clampTo(1,16,intOf (propOr (payload, "bars", 4)));
        int size=clampTo(1,64,roundToInt(transport.barLengthPpq()*4));
        const double end=transport.getPositionPpq(), start=end-bars*transport.barLengthPpq();
        std::map<std::string,std::pair<int,int>> means;
        auto eligible=[&](const KitGrooveHit& h){
            return h.pattern==id && h.beat>=start && h.beat<=end && std::abs(h.beat*4-std::round(h.beat*4))<=1.0/3.0;
        };
        for(const auto& h:kitGrooveHistory) if(eligible(h)) {auto& m=means[h.lane];m.first+=h.velocity;++m.second;}
        std::vector<double> timing((size_t)size),strength((size_t)size);
        std::vector<int> counts((size_t)size);
        for(const auto& h:kitGrooveHistory) if(eligible(h))
        {
            const double step=h.beat*4;
            const int grid=roundToInt(step), slot=(grid%size+size)%size;
            timing[(size_t)slot]+=step-grid;
            const auto& m=means[h.lane];
            strength[(size_t)slot]+=(double)h.velocity*m.second/m.first;
            ++counts[(size_t)slot];
        }
        int rejected=0;
        for(const auto& h:kitGrooveHistory)if(h.pattern==id && h.beat>=start && h.beat<=end && !eligible(h))++rejected;
        std::vector<std::string> omitted;
        for(int i=0;i<size;++i)if(counts[(size_t)i]<2)omitted.push_back (std::to_string(i+1));
        grooveReportPattern=id;
        grooveReport=std::to_string(rejected)+" late/early hits excluded. Unchanged positions: "+(omitted.empty()?"none":txt::join (omitted, ", "));
        if(std::none_of(counts.begin(),counts.end(),[](int c){return c>=2;}))
        {emitState();emitError("Play the same subdivision in at least two bars before keeping a groove.");return true;}
        perf::GrooveTemplate groove;
        groove.grooveId=cb::uuid();
        groove.name=txt::trim (textOf (prop (payload, "name")));
        if(groove.name.empty()) groove.name=pattern->name+" · played groove";
        const bool dynamics=boolOf (propOr (payload, "strength", true));
        for(int i=0;i<size;++i)
        {
            const int n=counts[(size_t)i];
            groove.timingOffsets.push_back (n<2?0.0f:(float)(timing[(size_t)i]/n));
            groove.velocityMultipliers.push_back (n<2||!dynamics?1.0f:clampTo(.25f,2.0f,(float)(strength[(size_t)i]/n)));
        }
        rig.grooves.push_back (std::move(groove));savePerformance();emitState();return true;
    }
    if (cmd == "kitRelease") { releaseBuildPad (textOf (prop (payload, "key"))); return true; }
    if (cmd == "kitEraseSteps")
    {
        auto* pattern = const_cast<Performance&>(rack->getPerformance()).findPattern(textOf (prop (payload, "patternId")));
        auto* lane = pattern ? pattern->findLane(textOf (prop (payload, "laneId"))) : nullptr;
        if (!lane || lane->type!=perf::LaneType::drum || !requireFeature(cl::Feature::patternEngine)) return true;
        if (auto* indices = arrayOf (prop (payload, "indices")))
            for (auto& index : *indices)
                if (auto* step=lane->findStep(intOf (index))) step->active=false;
        recompilePerformance(); savePerformance(); emitState(); return true;
    }
    // Notes heard while they are written: on the lane's own part, whatever the keyboard plays. They
    // end by themselves, as a pad's do, so none can hang.
    if (cmd == "laneNotes")
    {
        if (! entitlements().allows (cl::Feature::patternEngine)) return true;
        const auto* pattern = rack->getPerformance().findPattern (textOf (prop (payload, "patternId")));
        const auto* lane = pattern != nullptr ? pattern->findLane (textOf (prop (payload, "laneId"))) : nullptr;
        const auto* notes = arrayOf (prop (payload, "notes"));
        if (lane == nullptr || notes == nullptr || lane->targetPartId.empty()) return true;
        cm::MidiBuffer midi;
        std::vector<int> pitches;
        for (const auto& note : *notes)
            if (const auto pitch = clampTo (0, 127, intOf (note)); pitches.size() < 16 && std::find (pitches.begin(), pitches.end(), pitch) == pitches.end())
                pitches.push_back (pitch);
        for (auto it = drumReleases.begin(); it != drumReleases.end();)
            if (it->part == lane->targetPartId && it->channel == lane->channel && std::find (pitches.begin(), pitches.end(), it->note) != pitches.end())
            {
                midi.addEvent (cm::MidiMessage::noteOff (it->channel, it->note), 0);
                it = drumReleases.erase (it);
            }
            else ++it;
        const auto velocity = (std::uint8_t) clampTo (1, 127, intOf (propOr (payload, "velocity", 100)));
        for (const auto pitch : pitches)
            midi.addEvent (cm::MidiMessage::noteOn (lane->channel, pitch, velocity), 0);
        if (rack->sendPartMidi (lane->targetPartId, rackEvents (midi)))
            for (const auto pitch : pitches)
                drumReleases.push_back ({ lane->targetPartId, lane->channel, pitch, cb::counterMs() + 350, pattern->patternId, 0 });
        return true;
    }

    if (cmd == "kitPad")
    {
        if (!requireFeature (cl::Feature::patternEngine)) return true;
        const auto* pattern = rack->getPerformance().findPattern (textOf (prop (payload, "patternId")));
        if (!pattern) return true;
        const auto pad = intOf (prop (payload, "pad"));
        if (pad < 0) return true;
        std::vector<const perf::Lane*> drums;
        for (const auto& lane : pattern->lanes)
            if (lane.type == perf::LaneType::drum) drums.push_back (&lane);
        const bool spread = pattern->kitMode == "strength" || pattern->kitMode == "pitch";
        // ported: the old array answered null past its end; a vector does not. A pad beyond the
        // pattern's drum lanes (or a kit drum kept from when it had more) is a pad that does nothing.
        const auto drumIndex = spread ? pattern->kitDrum : pad;
        if (drumIndex < 0 || drumIndex >= (int) drums.size()) return true;
        const auto* lane = drums[(size_t) drumIndex];
        if (!lane) return true;
        if(pattern->kitMode=="liveMute")
        {
            const auto id=std::make_pair(pattern->patternId,lane->laneId);
            if(liveKitMutes.erase(id)==0)liveKitMutes.insert(id);
            if(auto* compiled=rack->getEngine().getSong())
            {
                const int pi=compiled->indexOfPattern(pattern->patternId);
                const auto li=(size_t)(lane-pattern->lanes.data());
                if(pi>=0 && li<compiled->patterns[(size_t)pi].lanes.size())if(auto mute=compiled->patterns[(size_t)pi].lanes[li].liveMuted)
                    mute->store(liveKitMutes.count(id)!=0);
            }
            emitState();return true;
        }
        if (pattern->kitMode == "mute")
        {
            cv::Value command { cv::Object {} };
            auto& fields = *objectOf (command);
            fields.set ("cmd","setLaneOptions"); fields.set ("patternId",pattern->patternId);
            fields.set ("laneId",lane->laneId); fields.set ("muted",!lane->muted);
            handleCommand (command);
            return true;
        }
        int strike=intOf (propOr (payload, "velocity", pattern->kitVelocity));
        if(hasProp (payload, "velocity"))
        {
            if(firstKitVelocity<0){firstKitVelocity=strike;emitState();}
            else if(!variableKitVelocity && strike!=firstKitVelocity){variableKitVelocity=true;emitState();}
        }
        if(pattern->fixedKitVelocity)strike=pattern->kitVelocity;
        const auto key = textOf (prop (payload, "key"));
        if ((pattern->kitMode=="erase" || pattern->kitMode=="repeat") && ! key.empty())
        {
            releaseBuildPad(key);
            auto& engine = rack->getEngine();
            const auto& transport = engine.getTransport();
            const double phase = transport.getPositionPpq();
            HeldBuildPad hold {pattern->patternId,lane->laneId,pattern->kitMode,{},pad,
                strike,pattern->kitRate,-1,
                (std::floor(phase*pattern->kitRate)+1)/pattern->kitRate,cb::counterMs(),phase,{}};
            if (pattern->kitMode=="erase")
            {
                const auto& clips = rack->getPerformance().clips;
                for (int i=0;i<clips.size();++i)
                    if (clips[i].patternId==pattern->patternId && engine.isClipActive(i))
                    { hold.clip=clips[i].clipId; break; }
                if (hold.clip.empty()) {emitError("Play a clip using this pattern before holding Erase."); return true;}
            }
            if(pattern->kitMode=="repeat")
            {
                const auto* song=engine.getSong();if(!song)return true;
                std::array<bool,perf::PerformanceEngine::repeatPads> used{};
                for(const auto& entry:heldBuildPads)if(entry.second.repeatSlot>=0)used[(size_t)entry.second.repeatSlot]=true;
                auto free=std::find(used.begin(),used.end(),false);if(free==used.end())return true;
                hold.repeatSlot=(int)(free-used.begin());
                if(!engine.startRepeat(hold.repeatSlot,song->indexOfPattern(pattern->patternId),(int)(lane-pattern->lanes.data()),
                    pattern->kitFull?127:hold.velocity,pattern->kitRate))return true;
            }
            heldBuildPads[key]=std::move(hold);
            if(pattern->kitMode=="repeat")return true;
            if (pattern->kitMode=="erase") {tickBuildPads(); return true;}
        }
        if (pattern->kitMode=="erase") return true;
        if (lane->muted || buildLaneMuted(pattern->patternId,lane->laneId) || lane->drumLevel==0 || !rack->getPerformance().findPart(lane->targetPartId)) return true;
        const int pitch = clampTo (0,127,lane->drumNote + (pattern->kitMode == "pitch" ? pad % 8 : 0));
        int velocity=strike;
        if (pattern->kitMode == "strength") velocity = (pad % 8 + 1) * 16 - 1;
        if (pattern->kitFull) velocity = 127;
        velocity=clampTo(1,127,velocity*lane->drumLevel/100);
        const auto& transport=rack->getEngine().getTransport();
        if(transport.isPlaying() && !boolOf (prop (payload, "repeated")))
        {
            const double transportBeat = transport.getPositionPpq();
            double heard = transportBeat;
            const auto measured=measuredRoundTrips.find(audioTimingKey());
            if(const auto* part=rack->getPerformance().findPart(lane->targetPartId);part && part->hardware && measured!=measuredRoundTrips.end())
                heard-=measured->second*transport.getTempo()/60000.;
            else if(audioDevice != nullptr)   // ported: the open device's latency and rate are its StreamInfo now
            {
                const auto stream=audioDevice->info();
                heard-=stream.outputLatency*transport.getTempo()/(60*std::max(1.0,stream.sampleRate));
            }
            if (!kitGrooveHistory.empty() && transportBeat + 0.001 < kitGrooveHistory.back().transportBeat)
                kitGrooveHistory.clear();
            kitGrooveHistory.push_back ({pattern->patternId, lane->laneId, heard, transportBeat, velocity});
            if(buildRecordPads)for(int i=0;i<rack->getPerformance().clips.size();++i)
                if(rack->getEngine().isClipActive(i) && rack->getPerformance().clips[i].patternId==pattern->patternId)
                {
                    int step=roundToInt(rack->getEngine().clipPhase(i)*pattern->lengthPpq()*lane->stepsPerBeat)%lane->stepCount;
                    cv::Value update { cv::Object {} };auto& edit=*objectOf (update);
                    edit.set ("cmd","setStep");edit.set ("patternId",pattern->patternId);edit.set ("laneId",lane->laneId);
                    edit.set ("index",step);edit.set ("active",true);edit.set ("velocity",strike);
                    handleCommand(update);break;
                }
            if(kitGrooveHistory.size()>8192) kitGrooveHistory.pop_front();
        }
        const auto duckFromPad=[&]{
            if(lane->duckPartId.empty() || !lane->duckPads)return;
            double delay=0;
            if(auto* part=rack->getPerformance().findPart(lane->targetPartId);part && part->hardware)
                if(auto timing=measuredRoundTrips.find(audioTimingKey());timing!=measuredRoundTrips.end())delay=timing->second;
            auto ids=lane->duckExtra;txt::addIfNotAlreadyThere (ids, lane->duckPartId);
            for(const auto& id:ids)
            {
                auto it=lane->duckLevels.find(id);const int depth=it==lane->duckLevels.end()?lane->duckDepthDb:it->second;
                rack->getEngine().padDuck(rack->partIndexFor(id),roundToInt(depth*(1.-lane->duckStrength*.01*(1.-velocity/127.))),
                    lane->duckReleaseSteps,lane->duckAttackMs,lane->duckHoldMs,lane->duckReleaseMs,delay);
            }
        };
        if(transport.isPlaying() && lane->chokeGroup>0)
        {
            auto& engine=rack->getEngine();const auto* song=engine.getSong();
            if(song && engine.playKitHit(song->indexOfPattern(pattern->patternId),(int)(lane-pattern->lanes.data()),pitch,velocity))
            {
                duckFromPad();
                return true;
            }
        }
        cm::MidiBuffer midi;
        for (auto it = drumReleases.begin(); it != drumReleases.end();)
        {
            if(lane->chokeGroup && it->pattern==pattern->patternId && it->choke==lane->chokeGroup && it->part!=lane->targetPartId)
            {
                cm::MidiBuffer stop;stop.addEvent(cm::MidiMessage::noteOff(it->channel,it->note),0);
                rack->sendPartMidi (it->part, rackEvents (stop));it=drumReleases.erase(it);continue;
            }
            if (it->part == lane->targetPartId && ((it->channel == lane->channel && it->note == pitch)
                || (lane->chokeGroup && it->pattern==pattern->patternId && it->choke==lane->chokeGroup)))
            {
                midi.addEvent (cm::MidiMessage::noteOff (it->channel,it->note),0);
                it = drumReleases.erase (it);
            }
            else ++it;
        }
        midi.addEvent (cm::MidiMessage::noteOn (lane->channel,pitch,(std::uint8_t)clampTo(1,127,velocity)),0);
        if (rack->sendPartMidi (lane->targetPartId, rackEvents (midi)))
        {
            duckFromPad();
            drumReleases.push_back ({lane->targetPartId,lane->channel,pitch,cb::counterMs()+120,pattern->patternId,lane->chokeGroup});
        }
        return true;
    }

    if(cmd=="keepPatternEnergy")
    {
        if (!requireFeature (cl::Feature::patternEngine)) return true;
        auto& rig = const_cast<Performance&> (rack->getPerformance());
        const auto* source = rig.findPattern (textOf (prop (payload, "patternId")));
        const auto* song = rack->getEngine().getSong();
        const int p = source && song ? song->indexOfPattern (source->patternId) : -1;
        if (p < 0) return true;

        const auto& compiled = song->patterns[(size_t) p];
        const int energy = compiled.energy ? compiled.energy->load() : 0;
        auto result = *source;
        result.patternId = cb::uuid();
        result.name = source->name + " " + (energy >= 0 ? "+" : "") + std::to_string (energy);
        result.variationGroupId.clear();
        result.variationSourcePatternId.clear();
        result.variationLabel.clear();
        for (int l = 0; l < result.lanes.size(); ++l)
        {
            auto& row = result.lanes[l];
            if (row.type != perf::LaneType::drum && !(source->energyLines && row.type == perf::LaneType::note)) continue;
            for (const auto& event : compiled.lanes[(size_t) l].events)
            {
                auto* step = row.findStep (event.sourceStep);
                if (event.type != perf::CompiledEventType::note || step == nullptr) continue;
                if (event.minimumEnergy <= 0)
                {
                    step->active = energy >= event.minimumEnergy;
                    continue;
                }
                if (energy < event.minimumEnergy) continue;
                *step = {};
                step->active = true;
                step->velocity = event.data2;
                step->gate = (float) (event.durationPpq * row.stepsPerBeat);
                const auto swingOffset = (event.sourceStep % 2) * result.swing * 0.5;
                step->microtiming = (float) (event.ppq * row.stepsPerBeat - event.sourceStep - swingOffset);
                for (int next = event.sourceStep + 1; next < row.steps.size() && row.steps[next].tie; ++next)
                {
                    auto& tied = row.steps[next];
                    tied.active = false;
                    tied.tie = false;
                }
            }
        }
        result.energy = 0;
        result.energyEnabled = false;
        result.energyDonor.clear();
        rig.patterns.push_back (std::move (result));
        recompilePerformance();
        savePerformance();
        emitState();
        return true;
    }
    if (cmd == "setPatternEnergy")
    {
        if (!requireFeature (cl::Feature::patternEngine)) return true;
        auto& performance = const_cast<Performance&> (rack->getPerformance());
        auto* pattern = performance.findPattern (textOf (prop (payload, "patternId")));
        if (pattern == nullptr) return true;
        std::set<std::string> ids{pattern->patternId};
        if(hasProp (payload, "shared"))buildEnergyLinked=boolOf (prop (payload, "shared"));
        if(buildEnergyLinked)
            for(int i=0;i<performance.clips.size();++i)
                if(rack->getEngine().isClipActive(i))ids.insert(performance.clips[i].patternId);
        const auto* song=rack->getEngine().getSong();
        bool compile=false;
        for(auto& target:performance.patterns)if(ids.count(target.patternId))
        {
            if(! energySection.empty())manualSectionEnergy.insert(target.patternId);
            target.energy=clampTo(-100,100,intOf (prop (payload, "energy")));
            target.energyEnabled=true;
            int index=song?song->indexOfPattern(target.patternId):-1;
            if(index>=0 && song->patterns[(size_t)index].energy)song->patterns[(size_t)index].energy->store(target.energy);
            else compile=true;
        }
        if(compile)recompilePerformance();
        savePerformance(); emitState();
        return true;
    }

    if(cmd=="inspectLineGlide" || cmd=="enableLineGlide")
    {
        const auto id=textOf (prop (payload, "partId"));
        auto it=partParameters.find(id);
        if(it==partParameters.end()){emitError("No plug-in parameter inventory for this part.");return true;}
        std::vector<std::string> report;
        for(const auto& d:it->second.inventory->descriptors)
        {
            const auto n=txt::toLowerCase (d.name);
            if(!txt::contains(n,"glide") && !txt::contains(n,"portamento") && !txt::contains(n,"legato") && !txt::contains(n,"mono") && n!="voice mode")continue;
            auto* param=resolveParameter(id,d.definitionId);
            if(!param)continue;
            int choice=-1;
            if(d.boolean && (n=="legato" || n=="mono" || n=="glide" || n=="portamento"))choice=1;
            else if(d.discrete && d.numSteps>=2 && d.numSteps<=16)
                for(int i=0;i<d.numSteps;++i)
                {
                    auto text=txt::toLowerCase (txt::trim (param->getText((float)i/(d.numSteps-1),64)));
                    if(text=="mono legato" || text=="legato" || (text=="mono" && choice<0))choice=i;
                }
            if(cmd=="enableLineGlide" && choice>=0)writeTargetBaseValue(id,d.definitionId,(float)choice/(d.boolean?1:d.numSteps-1));
            report.push_back (d.name+" "+param->getText(param->getValue(),48));
        }
        glideReportPart=id;glideReport=report.empty()?"No named glide controls exposed. Use pitch bend or portamento CC.":txt::join (report, " · ");
        if(cmd=="enableLineGlide")savePerformance();
        emitState();return true;
    }
    if(cmd=="identifyKitOutput")
    {
        const auto* pattern=rack->getPerformance().findPattern(textOf (prop (payload, "patternId")));
        const auto* lane=pattern?pattern->findLane(textOf (prop (payload, "laneId"))):nullptr;
        if(!lane || lane->type!=perf::LaneType::drum)return true;
        if(rack->getEngine().getTransport().isPlaying()){emitError("Stop playback to identify one drum output.");return true;}
        if(rack->readKitOutputs(lane->targetPartId).empty()){emitError("Split the instrument outputs first.");return true;}
        cm::MidiBuffer midi;midi.addEvent(cm::MidiMessage::noteOn(lane->channel,lane->drumNote,(std::uint8_t)100),0);
        if(!rack->sendPartMidi (lane->targetPartId, rackEvents (midi)))return true;
        auto now=cb::counterMs();
        drumReleases.push_back({lane->targetPartId,lane->channel,lane->drumNote,now+120,pattern->patternId,0});
        kitProbe={lane->targetPartId,lane->laneId,pattern->patternId,now+350};
        kitProbeResult="Listening for "+lane->name;emitState();return true;
    }
    if(cmd=="armKitPads"){buildRecordPads=boolOf (prop (payload, "armed"));emitState();return true;}
    if(cmd=="evenKitLevels")
    {
        auto& rig=const_cast<Performance&>(rack->getPerformance());auto* pattern=rig.findPattern(textOf (prop (payload, "patternId")));
        if(!pattern || !requireFeature(cl::Feature::patternEngine))return true;
        std::vector<std::pair<perf::Lane*,float>> levels;
        std::vector<float> peaks;
        for(auto& lane:pattern->lanes)if(lane.type==perf::LaneType::drum)
            if(auto* part=rig.findPart(lane.targetPartId))
            {
                float peak=0;
                if(auto* sampler=dynamic_cast<OneShotSampler*>(rack->getInstrument(part->partId)))
                {
                    auto pads=sampler->settings();
                    for(auto& row:*arrayOf (pads))if(lane.drumNote>=intOf (prop (row, "low")) && lane.drumNote<=intOf (prop (row, "high")))
                        if(auto* bins=arrayOf (prop (row, "peaks")))for(auto& b:*bins)peak=std::max(peak,(float) doubleOf (b)*(float) doubleOf (prop (row, "level")));
                }
                else if(auto* record=library->find(part->lastPresetRecordId);record && record->sonic.measured && !record->sonic.silent)peak=record->sonic.peak;
                if(peak>0){peaks.push_back(peak);levels.emplace_back(&lane,peak);}
            }
        if(peaks.empty()){emitError("No sample or preset measurements for this kit.");return true;}
        std::sort(peaks.begin(),peaks.end());float reference=peaks[peaks.size()/2];
        for(auto [lane,peak]:levels)lane->drumLevel=clampTo(1,200,roundToInt(100*reference/peak));
        recompilePerformance();savePerformance();emitState();return true;
    }
    if (cmd == "doubleBuildPattern")
    {
        if (!requireFeature (cl::Feature::patternEngine)) return true;
        auto& performance = const_cast<Performance&> (rack->getPerformance());
        auto* pattern = performance.findPattern (textOf (prop (payload, "patternId")));
        if (!pattern || !perf::doublePattern (*pattern)) { emitError ("Doubling would exceed 64 steps."); return true; }
        recompilePerformance(); savePerformance(); emitState();
        return true;
    }

    if (cmd == "addPattern")
    {
        if (! requireFeature (cl::Feature::patternEngine))
            return true;

        auto& performance = const_cast<Performance&> (rack->getPerformance());
        const auto name = txt::trim (textOf (prop (payload, "name")));
        auto pattern = perf::Pattern::create (! name.empty()
                                                ? name
                                                : "Pattern " + std::to_string (performance.patterns.size() + 1));

        // A pattern with no lane cannot be edited into anything, so it arrives with one
        // aimed at the focused part — the shortest path from "new pattern" to a sound.
        if (textOf (prop (payload, "kind")) == "drums")
        {
            pattern.energyEnabled=true;
            const auto part=performance.focusedMidiPart();
            auto* processor=rack->getInstrument(part);
            std::vector<std::string> names;
            // ported: the old processor answered each note's name itself; cr::Processor has no
            // note names, so only the worker proxy's drumNames() names a kit's drums now.
            if(auto* proxy=dynamic_cast<PluginWorkerBoundary*>(processor))names=proxy->drumNames();
            for(int i=0;i<(int)names.size();++i)if(! names[(size_t)i].empty())
            {
                auto lane=perf::drumLane(i,part,10);lane.name=names[(size_t)i];pattern.lanes.push_back (std::move(lane));
            }
            if(pattern.lanes.empty())for(int pitch:{36,38,42,46,39,45,49,51})
                pattern.lanes.push_back (perf::drumLane(pitch,part,10));
        }
        else
        {
            perf::Lane lane;
            lane.laneId = cb::uuid();
            lane.name = "Notes";
            lane.targetPartId = performance.focusedMidiPart();
            lane.resizeSteps();
            pattern.lanes.push_back (std::move (lane));
        }

        performance.patterns.push_back (std::move (pattern));
        recompilePerformance();
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "createPatternVariations")
    {
        if (! requireFeature (cl::Feature::patternEngine))
            return true;

        auto& performance = const_cast<Performance&> (rack->getPerformance());
        auto* selected = performance.findPattern (textOf (prop (payload, "patternId")));
        if (selected == nullptr)
        {
            emitError ("Unknown pattern.");
            return true;
        }

        // The command may be invoked while B, C or D is selected. Always regenerate from A
        // when that source still exists; a removed A promotes the selected pattern instead
        // of leaving the variation group permanently unusable.
        auto* source = selected;
        if (! selected->variationSourcePatternId.empty()
            && selected->variationSourcePatternId != selected->patternId)
            if (auto* authored = performance.findPattern (selected->variationSourcePatternId))
                source = authored;

        const auto amount = clampTo (0.0f, 1.0f,
                                          (float) doubleOf (propOr (payload, "amount", 0.55)));
        const auto sourceId = source->patternId;
        const auto groupId = ! source->variationGroupId.empty()
                               ? source->variationGroupId : sourceId;
        source->variationGroupId = groupId;
        source->variationLabel = "A";
        source->variationSourcePatternId = sourceId;
        source->variationAmount = amount;
        const auto authored = *source;
        std::string defaultFillPatternId;

        for (const auto label : { 'B', 'C', 'D' })
        {
            const auto labelText = txt::charToString ((std::uint32_t) label);
            int existingIndex = -1;
            for (int i = 0; i < performance.patterns.size(); ++i)
            {
                const auto& candidate = performance.patterns[i];
                if (candidate.variationGroupId == groupId && candidate.variationLabel == labelText)
                {
                    existingIndex = i;
                    break;
                }
            }

            auto variation = perf::makePatternVariation (authored, label, amount);
            variation.variationGroupId = groupId;
            variation.variationSourcePatternId = sourceId;
            if (existingIndex >= 0)
            {
                // A clip names the pattern id, not its lane ids. Keeping this id makes
                // regeneration safe for live sets which already launch this variation.
                variation.patternId = performance.patterns[existingIndex].patternId;
                if (label == 'D')
                    defaultFillPatternId = variation.patternId;
                performance.patterns[existingIndex] = std::move (variation);
            }
            else
            {
                if (label == 'D')
                    defaultFillPatternId = variation.patternId;
                performance.patterns.push_back (std::move (variation));
            }
        }

        for (auto& clip : performance.clips)
            if (clip.patternId == sourceId && clip.fillPatternId.empty())
                clip.fillPatternId = defaultFillPatternId;

        recompilePerformance();
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "removePattern" || cmd == "renamePattern" || cmd == "setPatternOptions")
    {
        auto& performance = const_cast<Performance&> (rack->getPerformance());
        const auto patternId = textOf (prop (payload, "patternId"));
        auto* pattern = performance.findPattern (patternId);
        if (pattern == nullptr)
        {
            emitError ("Unknown pattern.");
            return true;
        }

        if (cmd == "removePattern")
        {
            if (gestureRecording)
                if (const auto* clip = performance.findClip (gestureTargetClipId);
                    clip != nullptr && clip->patternId == patternId)
                {
                    emitError ("Finish or cancel the gesture take before removing its pattern.");
                    return true;
                }
            if (midiLoopRecording && ! midiLoopTargetClipId.empty())
                if (const auto* recordingClip = performance.findClip (midiLoopTargetClipId))
                    if (recordingClip->patternId == patternId)
                    {
                        emitError ("Finish or cancel the overdub before removing its pattern.");
                        return true;
                    }

            // Both the fill and erase operations pass an int index to the engine.
            if (performance.clips.size() > static_cast<std::size_t> ((std::numeric_limits<int>::max)()))
            {
                emitError ("Too many clips to remove the pattern.");
                return true;
            }
            const auto clipCount = static_cast<int> (performance.clips.size());
            // Clips that named it go with it: a clip pointing at nothing is a launch button
            // that does nothing, which is worse than an absent button.
            for (int i = 0; i < clipCount; ++i)
                if (performance.clips[i].fillPatternId == patternId)
                {
                    rack->getEngine().setClipFill (i, -1, perf::Quantize::immediate);
                    performance.clips[i].fillPatternId.clear();
                    fillPedalStates[performance.clips[i].clipId] = false;
                }
            for (int i = clipCount; --i >= 0;)
                if (performance.clips[i].patternId == patternId)
                    erasePerformanceClip (performance, i);
            for (auto& remaining : performance.patterns)
                if (remaining.energyDonor == patternId)
                    remaining.energyDonor.clear();

            for (int i = 0; i < performance.patterns.size(); ++i)
                if (performance.patterns[i].patternId == patternId)
                {
                    performance.patterns.erase (performance.patterns.begin() + (i));
                    break;
                }
        }
        else if (cmd == "renamePattern")
        {
            pattern->name = txt::trim (textOf (prop (payload, "name")));
        }
        else
        {
            const auto* fields = objectOf (payload);
            if (fields != nullptr)
            {
                if(hasProp (fields, "energyDonor")){pattern->energyEnabled=true;pattern->energyDonor=textOf (prop (payload, "energyDonor"));}
                if (hasProp (fields, "kitMode"))
                {
                    const std::vector<std::string> modes {"play","repeat","strength","pitch","mute","erase","liveMute"};
                    if (txt::contains (modes, textOf (prop (payload, "kitMode")))) pattern->kitMode = textOf (prop (payload, "kitMode"));
                }
                if (hasProp (fields, "kitRate")) pattern->kitRate = clampTo(2,12,intOf (prop (payload, "kitRate")));
                if (hasProp (fields, "kitDrum")) pattern->kitDrum = clampTo (0,127,intOf (prop (payload, "kitDrum")));
                if (hasProp (fields, "kitFull")) pattern->kitFull = boolOf (prop (payload, "kitFull"));
                if(hasProp (fields, "energyLines")){pattern->energyLines=boolOf (prop (payload, "energyLines"));pattern->energyEnabled=true;}
                if(hasProp (fields, "fixedKitVelocity"))pattern->fixedKitVelocity=boolOf (prop (payload, "fixedKitVelocity"));
                if (hasProp (fields, "kitVelocity")) pattern->kitVelocity = clampTo (1,127,intOf (prop (payload, "kitVelocity")));
                if (hasProp (fields, "swing"))
                    pattern->swing = clampTo (0.0f, 0.75f, (float) doubleOf (prop (payload, "swing")));
                if (hasProp (fields, "seed"))
                    pattern->seed = (std::uint32_t) clampTo<std::int64_t> (1, 0xffffffffLL, int64Of (prop (payload, "seed")));
            }
        }

        recompilePerformance();
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "addLane" || cmd == "removeLane" || cmd == "setLaneOptions"
        || cmd == "euclidFill" || cmd == "clearLane")
    {
        auto& performance = const_cast<Performance&> (rack->getPerformance());
        auto* pattern = performance.findPattern (textOf (prop (payload, "patternId")));
        if (pattern == nullptr)
        {
            emitError ("Unknown pattern.");
            return true;
        }

        if (cmd == "addLane")
        {
            perf::Lane lane;
            lane.laneId = cb::uuid();
            lane.type = perf::laneTypeFromName (textOf (propOr (payload, "type", "note")));
            lane.fxReturn=lane.type==perf::LaneType::parameter;
            lane.name = txt::trim (textOf (prop (payload, "name")));
            if (lane.name.empty())
                lane.name = txt::toUpperCase (txt::substring (perf::laneTypeName (lane.type), 0, 1))
                              + txt::substring (perf::laneTypeName (lane.type), 1);
            lane.targetPartId = textOf (propOr (payload, "targetPartId", performance.focusedMidiPart()));
            if (const auto* target = performance.findPart (lane.targetPartId);
                target != nullptr && target->liveInput && lane.type != perf::LaneType::parameter)
            { emitError ("Choose an instrument for this lane."); return true; }
            if(boolOf (prop (payload, "audioGate")))
            {
                lane.type=perf::LaneType::parameter;lane.targetId=lane.targetPartId;lane.parameterId="@stepGate";lane.name="Audio gate";
            }
            lane.resizeSteps();
            if(lane.parameterId=="@stepGate")for(auto& step:lane.steps)step.active=true;
            pattern->lanes.push_back (std::move (lane));
        }
        else
        {
            const auto laneId = textOf (prop (payload, "laneId"));
            auto* lane = pattern->findLane (laneId);
            if (lane == nullptr)
            {
                emitError ("Unknown lane.");
                return true;
            }

            if (cmd == "removeLane")
            {
                // Lock lanes have no independent meaning; removing their visible source
                // removes them in the same document transaction.
                for (auto i = std::ssize (pattern->lanes); --i >= 0;)
                    if (pattern->lanes[i].laneId == laneId
                        || pattern->lanes[i].lockSourceLaneId == laneId)
                        pattern->lanes.erase (pattern->lanes.begin() + (i));
            }
            else if (cmd == "clearLane")
            {
                for (auto& step : lane->steps)
                    step = perf::PatternStep();
                lane->euclidPulses = 0;
                for (auto i = std::ssize (pattern->lanes); --i >= 0;)
                    if (pattern->lanes[i].lockSourceLaneId == laneId)
                        pattern->lanes.erase (pattern->lanes.begin() + (i));
            }
            else if (cmd == "euclidFill")
            {
                // A generated fill writes real steps: the user edits them afterwards and
                // nothing downstream has to know a lane was ever generated.
                lane->euclidPulses = clampTo (0, lane->stepCount,
                                                   intOf (propOr (payload, "pulses", 0)));
                lane->euclidRotation = intOf (propOr (payload, "rotation", 0));
                const auto hits = perf::euclideanPattern (lane->stepCount, lane->euclidPulses,
                                                          lane->euclidRotation);
                for (int i = 0; i < lane->steps.size() && i < hits.size(); ++i)
                {
                    auto& step = lane->steps[i];
                    step.active = hits[i];
                    if (step.active && lane->type == perf::LaneType::note && step.note == 0)
                        step.note = 60;
                }
            }
            else
            {
                const auto* fields = objectOf (payload);
                if (fields != nullptr)
                {
                    if (hasProp (fields, "targetPartId"))
                    {
                        const auto targetId = textOf (prop (payload, "targetPartId"));
                        if (const auto* target = performance.findPart (targetId);
                            target != nullptr && target->liveInput && lane->type != perf::LaneType::parameter)
                        { emitError ("Choose an instrument for this lane."); return true; }
                    }
                    // An automation lane's address is captured with the class it was authored
                    // against, exactly like a page slot or a macro target.
                    if (hasProp (fields, "targetId") || hasProp (fields, "parameterId"))
                    {
                        const auto targetId = hasProp (fields, "targetId")
                                                ? textOf (prop (payload, "targetId")) : lane->targetId;
                        const auto parameterId = hasProp (fields, "parameterId")
                                                   ? textOf (prop (payload, "parameterId")) : lane->parameterId;
                        if (! targetParameterExists (targetId, parameterId))
                        {
                            emitError ("Unknown parameter " + parameterId + " on that target.");
                            return true;
                        }
                        lane->targetId = targetId;
                        lane->parameterId = parameterId;
                        lane->targetCeId = targetClassCeId (targetId);
                    }

                    if (hasProp (fields, "name"))         lane->name = textOf (prop (payload, "name"));
                    if (hasProp (fields, "targetPartId"))
                    {
                        const auto targetId = textOf (prop (payload, "targetPartId"));
                        lane->targetPartId = targetId;
                    }
                    if (hasProp (fields, "channel"))      lane->channel = clampTo (1, 16, intOf (prop (payload, "channel")));
                    if (hasProp (fields, "ccNumber"))     lane->ccNumber = clampTo (0, 127, intOf (prop (payload, "ccNumber")));
                    if(hasProp (fields, "fxSharedPart"))lane->fxSharedPart=textOf (prop (payload, "fxSharedPart"));
                    if(hasProp (fields, "fxRelative"))lane->fxRelative=boolOf (prop (payload, "fxRelative"));
                    if(hasProp (fields, "fxReturn"))lane->fxReturn=boolOf (prop (payload, "fxReturn"));
                    if(hasProp (fields, "fxRange"))lane->fxRange=clampTo(0.f,1.f,(float) doubleOf (prop (payload, "fxRange")));
                    if(hasProp (fields, "lineFollow"))lane->lineFollow=textOf (prop (payload, "lineFollow"));
                    if(hasProp (fields, "bendRange"))lane->bendRange=clampTo(1,48,intOf (prop (payload, "bendRange")));
                    if(hasProp (fields, "lineGlide"))lane->lineGlide=textOf (prop (payload, "lineGlide"));
                    if(hasProp (fields, "lineRoot"))lane->lineRoot=clampTo(0,127,intOf (prop (payload, "lineRoot")));
                    if(hasProp (fields, "lineAccent"))lane->lineAccent=clampTo(0,127,intOf (prop (payload, "lineAccent")));
                    if(hasProp (fields, "chokeGroup"))lane->chokeGroup=clampTo(0,8,intOf (prop (payload, "chokeGroup")));
                    if(hasProp (fields, "duckPartId")) lane->duckPartId=textOf (prop (payload, "duckPartId"));
                    if(hasProp (fields, "duckDepthDb")) lane->duckDepthDb=clampTo(0,30,intOf (prop (payload, "duckDepthDb")));
                    if(hasProp (fields, "drumLevel"))lane->drumLevel=clampTo(0,200,intOf (prop (payload, "drumLevel")));
                    if(hasProp (fields, "duckAttackMs"))lane->duckAttackMs=clampTo(1,200,intOf (prop (payload, "duckAttackMs")));
                    if(hasProp (fields, "duckHoldMs"))lane->duckHoldMs=clampTo(0,500,intOf (prop (payload, "duckHoldMs")));
                    if(hasProp (fields, "lineSource"))lane->lineSource=textOf (prop (payload, "lineSource"));
                    if(hasProp (fields, "lineDiatonic"))lane->lineDiatonic=boolOf (prop (payload, "lineDiatonic"));
                    if(hasProp (fields, "lineLatch"))lane->lineLatch=boolOf (prop (payload, "lineLatch"));
                    if(hasProp (fields, "duckNotes"))lane->duckNotes=boolOf (prop (payload, "duckNotes"));
                    if(hasProp (fields, "duckReleaseMs"))lane->duckReleaseMs=clampTo(0,4000,intOf (prop (payload, "duckReleaseMs")));
                    if(hasProp (fields, "duckStrength"))lane->duckStrength=clampTo(0,100,intOf (prop (payload, "duckStrength")));
                    if(auto* levels=objectOf (prop (payload, "duckLevels")))
                        for(const auto& entry:*levels)if(rack->getPerformance().findPart(entry.first))lane->duckLevels[entry.first]=clampTo(0,30,intOf (entry.second));
                    if(hasProp (fields, "duckPads"))lane->duckPads=boolOf (prop (payload, "duckPads"));
                    if(auto* ids=arrayOf (prop (payload, "duckExtra"))){lane->duckExtra.clear();for(auto& id:*ids)if(rack->getPerformance().findPart(textOf (id)))txt::addIfNotAlreadyThere (lane->duckExtra, textOf (id));}
                    if(hasProp (fields, "duckReleaseSteps")) lane->duckReleaseSteps=clampTo(1,16,intOf (prop (payload, "duckReleaseSteps")));
                    if (hasProp (fields, "drumNote"))     lane->drumNote = clampTo (0, 127, intOf (prop (payload, "drumNote")));
                    if (hasProp (fields, "stepsPerBeat")) lane->stepsPerBeat = clampTo (1, 16, intOf (prop (payload, "stepsPerBeat")));
                    if (hasProp (fields, "muted"))        lane->muted = boolOf (prop (payload, "muted"));
                    if (hasProp (fields, "glide"))        lane->glide = boolOf (prop (payload, "glide"));
                    if (hasProp (fields, "stepCount"))
                    {
                        lane->stepCount = clampTo (1, 128, intOf (prop (payload, "stepCount")));
                        lane->resizeSteps();
                    }

                    // Linked lock lanes are an implementation detail of this visible grid.
                    // Resizing or muting the source keeps every lock on the same step and
                    // prevents a hidden lane from continuing after its notes were muted.
                    for (auto& lockLane : pattern->lanes)
                        if (lockLane.lockSourceLaneId == laneId)
                        {
                            lockLane.stepCount = lane->stepCount;
                            lockLane.stepsPerBeat = lane->stepsPerBeat;
                            lockLane.muted = lane->muted;
                            lockLane.resizeSteps();
                            for (int stepIndex = 0; stepIndex < lockLane.steps.size(); ++stepIndex)
                                if (lockLane.steps[stepIndex].active && lane->findStep (stepIndex) != nullptr)
                                {
                                    const auto& sourceStep = lane->steps[stepIndex];
                                    auto& lockStep = lockLane.steps[stepIndex];
                                    lockStep.microtiming = sourceStep.microtiming;
                                    lockStep.probability = sourceStep.probability;
                                    lockStep.conditionEvery = sourceStep.conditionEvery;
                                    lockStep.conditionOffset = sourceStep.conditionOffset;
                                }
                        }

                    // A shrink may have discarded the only locked step in a linked lane.
                    // Do not keep empty implementation lanes in the saved Performance.
                    for (auto laneIndex = std::ssize (pattern->lanes); --laneIndex >= 0;)
                    {
                        const auto& lockLane = pattern->lanes[laneIndex];
                        if (lockLane.lockSourceLaneId != laneId)
                            continue;
                        const auto hasLocks = std::any_of (lockLane.steps.begin(), lockLane.steps.end(),
                                                           [] (const auto& step) { return step.active; });
                        if (! hasLocks)
                            pattern->lanes.erase (pattern->lanes.begin() + (laneIndex));
                    }
                }
            }
        }

        recompilePerformance();
        savePerformance();
        emitState();
        return true;
    }

    // setSteps is several setSteps' worth in one edit: a note moved, or drawn longer, touches more
    // than one step, and is one thing to undo.
    if (cmd == "setStep" || cmd == "toggleStep" || cmd == "setSteps")
    {
        // Several lanes of one pattern: one edit, so one step to undo.
        if (const auto* lanes = arrayOf (prop (payload, "lanes")))
        {
            for (const auto& each : *lanes)
            {
                cv::Object one;
                one.set ("patternId", prop (payload, "patternId"));
                one.set ("laneId", prop (each, "laneId"));
                one.set ("steps", prop (each, "steps"));
                handlePatternCommands (cmd, cv::Value (std::move (one)));
            }
            return true;
        }

        auto& performance = const_cast<Performance&> (rack->getPerformance());
        auto* pattern = performance.findPattern (textOf (prop (payload, "patternId")));
        auto* lane = pattern != nullptr
                       ? pattern->findLane (textOf (prop (payload, "laneId")))
                       : nullptr;

        std::vector<cv::Value> edits;
        if (cmd != "setSteps")
            edits.push_back (payload);
        else if (const auto* several = arrayOf (prop (payload, "steps")))
            edits.assign (several->begin(), several->end());

        bool known = lane != nullptr && ! edits.empty();
        for (const auto& edit : edits)
            known = known && lane->findStep (intOf (propOr (edit, "index", -1))) != nullptr;
        if (! known)
        {
            emitError ("Unknown step.");
            return true;
        }

        for (const auto& edit : edits)
        {
            auto* step = lane->findStep (intOf (prop (edit, "index")));
            if (cmd == "toggleStep")
            {
                step->active = ! step->active;
                if (step->active && lane->type == perf::LaneType::note && step->note == 0)
                    step->note = 60;
            }
            else if (const auto* fields = objectOf (edit))
            {
                if (hasProp (fields, "active"))      step->active = boolOf (prop (edit, "active"));
                if (hasProp (fields, "note"))        step->note = clampTo (0, 127, intOf (prop (edit, "note")));
                if (hasProp (fields, "velocity"))    step->velocity = clampTo (1, 127, intOf (prop (edit, "velocity")));
                if (hasProp (fields, "value"))       step->value = clampTo (0.0f, 1.0f, (float) doubleOf (prop (edit, "value")));
                if (hasProp (fields, "gate"))        step->gate = clampTo (0.05f, 4.0f, (float) doubleOf (prop (edit, "gate")));
                if (hasProp (fields, "microtiming")) step->microtiming = clampTo (-0.5f, 0.5f, (float) doubleOf (prop (edit, "microtiming")));
                if (hasProp (fields, "probability")) step->probability = clampTo (0, 100, intOf (prop (edit, "probability")));
                if (hasProp (fields, "ratchets"))    step->ratchets = clampTo (1, 8, intOf (prop (edit, "ratchets")));
                if(hasProp (fields, "accent"))step->accent=boolOf (prop (edit, "accent"));
                if(hasProp (fields, "slide"))step->slide=boolOf (prop (edit, "slide"));
                if (hasProp (fields, "tie"))         step->tie = boolOf (prop (edit, "tie"));
                if (hasProp (fields, "every"))       step->conditionEvery = clampTo (1, 16, intOf (prop (edit, "every")));
                if (hasProp (fields, "offset"))      step->conditionOffset = clampTo (0, 15, intOf (prop (edit, "offset")));
                if (hasProp (fields, "chord"))
                {
                    step->chordNotes.clear();
                    if (const auto* notes = arrayOf (prop (edit, "chord")))
                        for (const auto& note : *notes)
                        {
                            if (step->chordNotes.size() >= 16) break;   // a chord, not a list without end
                            step->chordNotes.push_back (clampTo (0, 127, intOf (note)));
                        }
                }
            }

            // Probability, conditions and timing belong to the trig. A lock on that trig must
            // make the same decision at the same instant, not fire when its note did not.
            for (auto& lockLane : pattern->lanes)
                if (lockLane.lockSourceLaneId == lane->laneId)
                    if (auto* lockStep = lockLane.findStep (intOf (propOr (edit, "index", -1)));
                        lockStep != nullptr && lockStep->active)
                    {
                        lockStep->microtiming = step->microtiming;
                        lockStep->probability = step->probability;
                        lockStep->conditionEvery = step->conditionEvery;
                        lockStep->conditionOffset = step->conditionOffset;
                    }
        }

        recompilePerformance();
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "setStepParameterLock" || cmd == "setStepCcLock"
        || cmd == "removeStepLock" || cmd == "clearStepLocks")
    {
        if (! requireFeature (cl::Feature::patternEngine))
            return true;

        auto& performance = const_cast<Performance&> (rack->getPerformance());
        auto* pattern = performance.findPattern (textOf (prop (payload, "patternId")));
        auto* sourceLane = pattern != nullptr
                             ? pattern->findLane (textOf (prop (payload, "laneId")))
                             : nullptr;
        const auto stepIndex = intOf (propOr (payload, "index", -1));
        auto* sourceStep = sourceLane != nullptr ? sourceLane->findStep (stepIndex) : nullptr;
        if (pattern == nullptr || sourceLane == nullptr || ! sourceLane->lockSourceLaneId.empty())
        {
            emitError ("Unknown parameter-lock source lane.");
            return true;
        }
        const auto sourceLaneId = sourceLane->laneId;
        const auto sourceTargetPartId = sourceLane->targetPartId;
        const auto sourceChannel = sourceLane->channel;
        const auto sourceStepCount = sourceLane->stepCount;
        const auto sourceStepsPerBeat = sourceLane->stepsPerBeat;
        const auto sourceMuted = sourceLane->muted;
        const auto sourceMicrotiming = sourceStep != nullptr ? sourceStep->microtiming : 0.0f;
        const auto sourceProbability = sourceStep != nullptr ? sourceStep->probability : 100;
        const auto sourceEvery = sourceStep != nullptr ? sourceStep->conditionEvery : 1;
        const auto sourceOffset = sourceStep != nullptr ? sourceStep->conditionOffset : 0;

        const auto removeEmptyLockLane = [pattern] (std::ptrdiff_t laneIndex)
        {
            const auto& candidate = pattern->lanes[laneIndex];
            const auto hasLocks = std::any_of (candidate.steps.begin(), candidate.steps.end(),
                                               [] (const auto& step) { return step.active; });
            if (! hasLocks)
                pattern->lanes.erase (pattern->lanes.begin() + (laneIndex));
        };

        if (cmd == "clearStepLocks")
        {
            const auto* fields = objectOf (payload);
            const auto oneStep = fields != nullptr && hasProp (fields, "index");
            if (oneStep && sourceStep == nullptr)
            {
                emitError ("Unknown step.");
                return true;
            }

            for (auto laneIndex = std::ssize (pattern->lanes); --laneIndex >= 0;)
            {
                auto& lockLane = pattern->lanes[laneIndex];
                if (lockLane.lockSourceLaneId != sourceLaneId)
                    continue;
                if (! oneStep)
                    pattern->lanes.erase (pattern->lanes.begin() + (laneIndex));
                else
                {
                    // A lock lane from a loaded rig can be shorter than its source lane.
                    if (auto* lockStep = lockLane.findStep (stepIndex)) *lockStep = {};
                    removeEmptyLockLane (laneIndex);
                }
            }
        }
        else if (cmd == "removeStepLock")
        {
            if (sourceStep == nullptr)
            {
                emitError ("Unknown step.");
                return true;
            }
            const auto lockLaneId = textOf (prop (payload, "lockLaneId"));
            bool removed = false;
            for (auto laneIndex = std::ssize (pattern->lanes); --laneIndex >= 0;)
            {
                auto& lockLane = pattern->lanes[laneIndex];
                if (lockLane.laneId != lockLaneId
                    || lockLane.lockSourceLaneId != sourceLaneId)
                    continue;
                if (auto* lockStep = lockLane.findStep (stepIndex)) *lockStep = {};
                removeEmptyLockLane (laneIndex);
                removed = true;
                break;
            }
            if (! removed)
            {
                emitError ("Unknown parameter lock on that step.");
                return true;
            }
        }
        else
        {
            if (sourceStep == nullptr)
            {
                emitError ("Unknown step.");
                return true;
            }

            perf::Lane* lockLane = nullptr;
            if (cmd == "setStepParameterLock")
            {
                const auto targetId = textOf (prop (payload, "targetId"));
                const auto parameterId = textOf (prop (payload, "parameterId"));
                if (! targetParameterExists (targetId, parameterId))
                {
                    emitError ("Unknown parameter " + parameterId + " on that target.");
                    return true;
                }

                for (auto& candidate : pattern->lanes)
                    if (candidate.lockSourceLaneId == sourceLaneId
                        && candidate.type == perf::LaneType::parameter
                        && candidate.targetId == targetId && candidate.parameterId == parameterId)
                    {
                        lockLane = &candidate;
                        break;
                    }

                if (lockLane == nullptr)
                {
                    perf::Lane added;
                    added.laneId = cb::uuid();
                    added.type = perf::LaneType::parameter;
                    added.name = "Lock " + std::string ("\xe2\x80\x94 ") + (isVirtualParameterId (parameterId)
                                                  ? virtualParameterName (targetId, parameterId)
                                                  : parameterId);
                    if (const auto found = partParameters.find (targetId);
                        ! isVirtualParameterId (parameterId) && found != partParameters.end())
                        if (const auto* descriptor = found->second.inventory->find (parameterId))
                            added.name = "Lock " + std::string ("\xe2\x80\x94 ") + descriptor->name;
                    added.targetId = targetId;
                    added.parameterId = parameterId;
                    added.targetCeId = targetClassCeId (targetId);
                    added.lockSourceLaneId = sourceLaneId;
                    added.stepCount = sourceStepCount;
                    added.stepsPerBeat = sourceStepsPerBeat;
                    added.muted = sourceMuted;
                    added.glide = false;
                    added.resizeSteps();
                    pattern->lanes.push_back (std::move (added));
                    lockLane = &pattern->lanes.back();
                }
            }
            else
            {
                const auto targetPartId = textOf (propOr (payload, "targetPartId", sourceTargetPartId));
                if (performance.findPart (targetPartId) == nullptr)
                {
                    emitError ("Unknown hardware or rack part for that MIDI lock.");
                    return true;
                }
                const auto channel = clampTo (1, 16,
                    intOf (propOr (payload, "channel", sourceChannel)));
                const auto ccNumber = clampTo (0, 127,
                    intOf (propOr (payload, "ccNumber", 74)));

                for (auto& candidate : pattern->lanes)
                    if (candidate.lockSourceLaneId == sourceLaneId
                        && candidate.type == perf::LaneType::cc
                        && candidate.targetPartId == targetPartId
                        && candidate.channel == channel && candidate.ccNumber == ccNumber)
                    {
                        lockLane = &candidate;
                        break;
                    }

                if (lockLane == nullptr)
                {
                    perf::Lane added;
                    added.laneId = cb::uuid();
                    added.type = perf::LaneType::cc;
                    added.name = "Lock — CC" + std::to_string (ccNumber);
                    added.targetPartId = targetPartId;
                    added.channel = channel;
                    added.ccNumber = ccNumber;
                    added.lockSourceLaneId = sourceLaneId;
                    added.stepCount = sourceStepCount;
                    added.stepsPerBeat = sourceStepsPerBeat;
                    added.muted = sourceMuted;
                    added.glide = false;
                    added.resizeSteps();
                    pattern->lanes.push_back (std::move (added));
                    lockLane = &pattern->lanes.back();
                }
            }

            // A lock lane from a loaded rig can be shorter than its source lane: it is brought
            // to the source's length before the step is written.
            if (lockLane->findStep (stepIndex) == nullptr)
            {
                lockLane->stepCount = sourceStepCount;
                lockLane->stepsPerBeat = sourceStepsPerBeat;
                lockLane->resizeSteps();
            }
            if (lockLane->findStep (stepIndex) == nullptr)
            {
                emitError ("Unknown step.");
                return true;
            }
            auto& lockStep = lockLane->steps[stepIndex];
            lockStep.active = true;
            lockStep.value = clampTo (0.0f, 1.0f,
                (float) doubleOf (propOr (payload, "value", 0.0)));
            lockStep.microtiming = sourceMicrotiming;
            lockStep.probability = sourceProbability;
            lockStep.conditionEvery = sourceEvery;
            lockStep.conditionOffset = sourceOffset;
        }

        recompilePerformance();
        savePerformance();
        emitState();
        return true;
    }

    return false;
}

bool InstrumentHostService::handleSceneCommands (const std::string& cmd, const cv::Value& payload)
{
    // -- Stage 6: clips ----------------------------------------------------------------------

    if (cmd == "addClip")
    {
        if (! requireFeature (cl::Feature::patternEngine))
            return true;

        auto& performance = const_cast<Performance&> (rack->getPerformance());
        const auto patternId = textOf (prop (payload, "patternId"));
        const auto* pattern = performance.findPattern (patternId);
        if (pattern == nullptr)
        {
            emitError ("Unknown pattern.");
            return true;
        }

        perf::Clip clip;
        clip.clipId = cb::uuid();
        clip.patternId = patternId;
        clip.name = txt::trim (textOf (prop (payload, "name")));
        if (clip.name.empty())
            clip.name = pattern->name;
        clip.launchQuantize = performance.transport.defaultQuantize;

        // A clip made from an A/B/C/D family is immediately fill-capable. D is the natural
        // ending gesture; the clip editor can point it at B or C instead.
        if (! pattern->variationGroupId.empty())
            for (const auto& candidate : performance.patterns)
                if (candidate.variationGroupId == pattern->variationGroupId
                    && candidate.variationLabel == "D" && candidate.patternId != patternId)
                {
                    clip.fillPatternId = candidate.patternId;
                    break;
                }
        performance.clips.push_back (std::move (clip));

        recompilePerformance();
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "removeClip" || cmd == "setClipOptions")
    {
        auto& performance = const_cast<Performance&> (rack->getPerformance());
        const auto clipId = textOf (prop (payload, "clipId"));
        auto* clip = performance.findClip (clipId);
        if (clip == nullptr)
        {
            emitError ("Unknown clip.");
            return true;
        }

        if (cmd == "removeClip")
        {
            if (gestureRecording && gestureTargetClipId == clipId)
            {
                emitError ("Finish or cancel the gesture take before removing its clip.");
                return true;
            }
            if (clip->looperLayer)
            {
                removeMidiLoop (clipId);
                return true;
            }

            const auto removePrivatePattern = clip->gestureClip || clip->frozenMidi;
            const auto privatePatternId = clip->patternId;
            erasePerformanceClip (performance, performance.indexOfClip (clipId));

            if (removePrivatePattern)
                removeUnusedClipPattern (performance, privatePatternId);
        }
        else if (const auto* fields = objectOf (payload))
        {
            auto edited = *clip;
            if (hasProp (fields, "name"))   edited.name = txt::trim (textOf (prop (payload, "name")));
            if (hasProp (fields, "loop"))   edited.loop = boolOf (prop (payload, "loop"));
            if (hasProp (fields, "launchQuantize"))
                edited.launchQuantize = perf::quantizeFromName (textOf (prop (payload, "launchQuantize")));
            if (hasProp (fields, "followClipId"))
            {
                const auto target = textOf (prop (payload, "followClipId"));
                if (! target.empty()
                    && (target == clipId || performance.findClip (target) == nullptr))
                {
                    emitError ("Choose a different existing clip as the follow target.");
                    return true;
                }
                edited.followClipId = target;
                if (! hasProp (fields, "followAction"))
                    edited.followAction = ! target.empty() ? "clip" : "none";
            }
            if (hasProp (fields, "followAfterLoops"))
                edited.followAfterLoops = clampTo (0, 64, intOf (prop (payload, "followAfterLoops")));
            if (hasProp (fields, "followAction"))
            {
                const auto action = textOf (prop (payload, "followAction"));
                if (! txt::contains (StringList { "none", "clip", "next", "random", "stop" }, action))
                {
                    emitError ("Unknown follow action.");
                    return true;
                }
                edited.followAction = action;
            }
            if (hasProp (fields, "fillPatternId"))
            {
                const auto fillPatternId = textOf (prop (payload, "fillPatternId"));
                if (! fillPatternId.empty()
                    && (fillPatternId == edited.patternId
                        || performance.findPattern (fillPatternId) == nullptr))
                {
                    emitError ("Choose a different existing pattern for the fill.");
                    return true;
                }
                edited.fillPatternId = fillPatternId;
            }
            if (hasProp (fields, "fillQuantize"))
                edited.fillQuantize = perf::quantizeFromName (textOf (prop (payload, "fillQuantize")));
            if (hasProp (fields, "fillCc"))
                edited.fillCc = clampTo (-1, 127, intOf (prop (payload, "fillCc")));
            if (hasProp (fields, "fillChannel"))
                edited.fillChannel = clampTo (0, 16, intOf (prop (payload, "fillChannel")));
            *clip = std::move (edited);
        }

        recompilePerformance();
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "launchClip" || cmd == "stopClip")
    {
        const auto clipId = textOf (prop (payload, "clipId"));
        const auto index = rack->getPerformance().indexOfClip (clipId);
        const auto* clip = rack->getPerformance().findClip (clipId);
        if (index < 0 || clip == nullptr)
        {
            emitError ("Unknown clip.");
            return true;
        }

        // A clip's own quantization governs BOTH its start and its stop. Mixing a clip-level
        // launch setting with a performance-level stop setting is the kind of surprise that
        // only shows up on stage: a clip set to launch immediately would stop at the bar.
        if (cmd == "launchClip")
            rack->getEngine().launchClip (index);
        else
            rack->getEngine().stopClip (index, clip->launchQuantize);

        emitState();
        return true;
    }

    if (cmd == "setPerformanceFill")
    {
        if (! requireFeature (cl::Feature::patternEngine))
            return true;

        setClipFillState (textOf (prop (payload, "clipId")),
                          boolOf (propOr (payload, "active", false)));
        emitState();
        return true;
    }

    if (cmd == "stopAllClips")
    {
        stopArrangementPlayback (false);
        rack->getEngine().stopAllClips (rack->getPerformance().transport.defaultQuantize);
        emitState();
        return true;
    }

    if (cmd == "captureRecentMidi")
    {
        if (! requireFeature (cl::Feature::patternEngine))
            return true;

        createRetrospectiveClip (doubleOf (propOr (payload, "seconds", 30.0)));
        return true;
    }

    if (cmd == "freezeMidiClip")
    {
        if (! requireFeature (cl::Feature::patternEngine))
            return true;
        freezeMidiClip (textOf (prop (payload, "clipId")),
                        intOf (propOr (payload, "cycles", 1)));
        return true;
    }

    if (cmd == "startMidiLoop" || cmd == "finishMidiLoop" || cmd == "cancelMidiLoop"
        || cmd == "removeMidiLoop")
    {
        if (! requireFeature (cl::Feature::patternEngine))
            return true;

        if (cmd == "startMidiLoop")
            startMidiLoop (textOf (prop (payload, "clipId")));
        else if (cmd == "finishMidiLoop")
            finishMidiLoop();
        else if (cmd == "cancelMidiLoop")
            cancelMidiLoop();
        else
            removeMidiLoop (textOf (prop (payload, "clipId")));
        return true;
    }

    if (cmd == "startGestureRecording" || cmd == "finishGestureRecording"
        || cmd == "cancelGestureRecording" || cmd == "clearGestureLanes")
    {
        if (! requireFeature (cl::Feature::patternEngine))
            return true;

        if (cmd == "startGestureRecording")
            startGestureRecording (textOf (prop (payload, "clipId")),
                                   textOf (propOr (payload, "mode", "overdub")) == "replace");
        else if (cmd == "finishGestureRecording")
            finishGestureRecording();
        else if (cmd == "cancelGestureRecording")
            cancelGestureRecording();
        else
            clearGestureLanes (textOf (prop (payload, "clipId")));
        return true;
    }

    if (cmd == "armCapture" || cmd == "disarmCapture")
    {
        if (cmd == "disarmCapture")
        {
            rack->getEngine().armCapture (-1, -1);
            captureClipId = captureLaneId = {};
            emitState();
            return true;
        }

        const auto clipId = textOf (prop (payload, "clipId"));
        const auto laneId = textOf (prop (payload, "laneId"));
        const auto clipIndex = rack->getPerformance().indexOfClip (clipId);
        const auto* clip = rack->getPerformance().findClip (clipId);
        const auto* pattern = clip != nullptr ? rack->getPerformance().findPattern (clip->patternId)
                                              : nullptr;
        int laneIndex = -1;
        if (pattern != nullptr)
            for (int i = 0; i < pattern->lanes.size(); ++i)
                if (pattern->lanes[i].laneId == laneId)
                    laneIndex = i;

        if (clipIndex < 0 || laneIndex < 0)
        {
            emitError ("Unknown clip or lane.");
            return true;
        }

        rack->getEngine().armCapture (clipIndex, laneIndex);
        captureClipId = clipId;
        captureLaneId = laneId;
        emitState();
        return true;
    }

    // -- Stage 6: scenes ---------------------------------------------------------------------

    if (cmd == "createSceneVariations")
    {
        if (! requireFeature (cl::Feature::scenesAndSetlists))
            return true;
        if (! requireFeature (cl::Feature::patternEngine))
            return true;

        auto& performance = const_cast<Performance&> (rack->getPerformance());
        const auto sceneId = textOf (prop (payload, "sceneId"));
        perf::Scene* source = nullptr;
        for (auto& candidate : performance.scenes)
            if (candidate.sceneId == sceneId)
            {
                source = &candidate;
                break;
            }

        if (source == nullptr)
        {
            emitError ("Unknown scene.");
            return true;
        }

        if (! source->variationSourceSceneId.empty())
            if (auto* authoredScene = performance.findScene (source->variationSourceSceneId))
                source = authoredScene;

        const auto amount = clampTo (0.0f, 1.0f, (float) doubleOf (propOr (payload, "amount", 0.55)));
        const auto groupId = ! source->variationGroupId.empty() ? source->variationGroupId
                                                                   : source->sceneId;
        source->variationGroupId = groupId;
        source->variationLabel = "A";
        source->variationSourceSceneId = source->sceneId;
        source->variationAmount = amount;
        const auto authored = *source;

        // Whether a plug-in parameter has a midpoint at all, answered from the inventory the
        // service already holds for each loaded target. Everything it cannot classify — an
        // effect that is not loaded, an address that is not a plug-in parameter — is held, and
        // holding is always safe: a parameter left where it was is never wrong.
        const perf::SceneParameterIsContinuous isContinuous =
            [this] (const std::string& targetId, const std::string& parameterId)
            {
                const auto found = partParameters.find (targetId);
                if (found == partParameters.end())
                    return false;
                const auto* descriptor = found->second.inventory->find (parameterId);
                return descriptor != nullptr && ! descriptor->discrete && ! descriptor->boolean;
            };

        std::vector<std::string> made;
        for (const auto label : { 'B', 'C', 'D' })
        {
            const auto labelText = txt::charToString ((std::uint32_t) label);

            // Regenerating replaces the scene that already carries this label rather than
            // adding a second B — the same rule createPatternVariations follows, and for the
            // same reason: a set that already launches B must keep launching the same thing.
            int existingIndex = -1;
            for (int i = 0; i < performance.scenes.size(); ++i)
                if (performance.scenes[i].variationGroupId == groupId
                    && performance.scenes[i].variationLabel == labelText)
                {
                    existingIndex = i;
                    break;
                }

            perf::Scene variation;
            perf::makeSceneVariation (authored, label, amount,
                                      performance.patterns, performance.clips, variation,
                                      isContinuous, existingIndex >= 0
                                          ? &performance.scenes[existingIndex] : nullptr);
            variation.variationGroupId = groupId;
            variation.variationSourceSceneId = authored.sceneId;

            if (existingIndex >= 0)
            {
                // Keep the id so anything naming this scene — a setlist item, the arranger —
                // still names it after a regeneration.
                const auto keptId = performance.scenes[existingIndex].sceneId;
                variation.sceneId = keptId;
                performance.scenes[existingIndex] = std::move (variation);
            }
            else
            {
                made.push_back (variation.sceneId);
                performance.scenes.push_back (std::move (variation));
            }
        }

        recompilePerformance();
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "addScene")
    {
        if (! requireFeature (cl::Feature::scenesAndSetlists))
            return true;

        auto& performance = const_cast<Performance&> (rack->getPerformance());
        perf::Scene scene;
        scene.sceneId = cb::uuid();
        scene.name = txt::trim (textOf (prop (payload, "name")));
        if (scene.name.empty())
            scene.name = "Scene " + std::to_string (performance.scenes.size() + 1);
        scene.launchQuantize = performance.transport.defaultQuantize;
        // A new scene captures the rig as it stands: the fastest honest way to make one.
        captureSceneFromRack (scene);
        performance.scenes.push_back (std::move (scene));
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "removeScene" || cmd == "renameScene" || cmd == "captureScene"
        || cmd == "setSceneOptions" || cmd == "setSceneClip")
    {
        auto& performance = const_cast<Performance&> (rack->getPerformance());
        const auto sceneId = textOf (prop (payload, "sceneId"));
        auto* scene = performance.findScene (sceneId);
        if (scene == nullptr)
        {
            emitError ("Unknown scene.");
            return true;
        }

        if (cmd == "removeScene")
        {
            bool sceneIsArranged = false;
            for (const auto& item : playingArrangement().items)
                sceneIsArranged = sceneIsArranged || item.sceneId == sceneId;
            if (sceneIsArranged && arrangementPlaying)
                stopArrangementPlayback (true);

            if (sceneMorph.active && sceneMorph.sceneId == sceneId)
                sceneMorph = {};

            // The songs on this scene go with it, each as removeSetlistItem takes one out: the
            // current song stays current by its id (or no song is, with its sections and its
            // backing stopped), and a rig waiting for a removed song is forgotten.
            auto& setlist = performance.setlist;
            const auto currentId = isPositiveAndBelow (setlist.currentIndex, setlist.items.size())
                                     ? setlist.items[setlist.currentIndex].itemId : std::string();
            for (auto i = std::ssize (setlist.items); --i >= 0;)
                if (setlist.items[i].sceneId == sceneId)
                {
                    const auto itemId = setlist.items[i].itemId;
                    pendingSongRigs.erase (itemId);
                    if (itemId == currentId)
                    {
                        if (arrangementPlaying) stopArrangementPlayback (false);
                        selectSongBacking ({});
                    }
                    setlist.items.erase (setlist.items.begin() + (i));
                }
            setlist.currentIndex = -1;
            for (int i = 0; i < setlist.items.size(); ++i)
                if (setlist.items[i].itemId == currentId) setlist.currentIndex = i;

            const auto dropScene = [&sceneId] (perf::Arrangement& arrangement)
            {
                for (auto i = std::ssize (arrangement.items); --i >= 0;)
                    if (arrangement.items[i].sceneId == sceneId)
                        arrangement.items.erase (arrangement.items.begin() + (i));
            };
            dropScene (performance.arrangement);
            for (auto& song : performance.setlist.items)
                dropScene (song.sections);

            for (int i = 0; i < performance.scenes.size(); ++i)
                if (performance.scenes[i].sceneId == sceneId)
                {
                    performance.scenes.erase (performance.scenes.begin() + (i));
                    break;
                }
        }
        else if (cmd == "renameScene")
        {
            scene->name = txt::trim (textOf (prop (payload, "name")));
        }
        else if (cmd == "captureScene")
        {
            captureSceneFromRack (*scene);
        }
        else if (cmd == "setSceneClip")
        {
            const auto clipId = textOf (prop (payload, "clipId"));
            if (boolOf (propOr (payload, "included", true)))
            {
                if (performance.findClip (clipId) == nullptr) { emitError ("Unknown clip."); return true; }
                txt::addIfNotAlreadyThere (scene->clipIds, clipId);
            }
            else
                txt::removeString (scene->clipIds, clipId);
        }
        else if (const auto* fields = objectOf (payload))
        {
            if (const auto error = updateShowCues (payload, *scene); ! error.empty())
            { emitError (error); return true; }
            if (hasProp (fields, "launchQuantize"))
                scene->launchQuantize = perf::quantizeFromName (textOf (prop (payload, "launchQuantize")));
            if (hasProp (fields, "stopOtherClips"))
                scene->stopOtherClips = boolOf (prop (payload, "stopOtherClips"));
            if (hasProp (fields, "tempo"))
                scene->tempo = clampTo (0.0, 300.0, doubleOf (prop (payload, "tempo")));
            if (hasProp (fields, "pageId"))
                scene->pageId = textOf (prop (payload, "pageId"));
            if (hasProp (fields, "morphBeats"))
                scene->morphBeats = clampTo (0.0, 32.0,
                                                  doubleOf (prop (payload, "morphBeats")));
        }

        if (cmd == "removeScene") rack->refreshShowTranspose();
        savePerformance();
        if (cmd == "removeScene") refreshSetlistPreloads();
        emitState();
        return true;
    }

    if (cmd == "launchScene")
    {
        const auto id = textOf (prop (payload, "sceneId"));
        if (! launchScene (id))
        {
            emitError (rack->getPerformance().findScene (id) ? "Scene launch queue is full." : "Unknown scene.");
            return true;
        }
        emitState();
        return true;
    }

    // -- Stage 6: the setlist ----------------------------------------------------------------

    if (cmd == "addSetlistItem")
    {
        if (! requireFeature (cl::Feature::scenesAndSetlists))
            return true;

        auto& performance = const_cast<Performance&> (rack->getPerformance());
        perf::SetlistItem item;
        item.itemId = cb::uuid();
        item.sceneId = textOf (prop (payload, "sceneId"));
        item.rackRecordId = textOf (prop (payload, "rackRecordId"));
        item.pageId = textOf (prop (payload, "pageId"));
        if (item.pageId.empty())
            if (const auto* scene = performance.findScene (item.sceneId))
                item.pageId = scene->pageId;
        item.name = txt::trim (textOf (prop (payload, "name")));
        if (item.name.empty())
        {
            const auto* scene = performance.findScene (item.sceneId);
            item.name = scene != nullptr ? scene->name
                                         : "Item " + std::to_string (performance.setlist.items.size() + 1);
        }
        // A new song starts with a track for every instrument, to be named and written.
        if (boolOf (prop (payload, "tracks")))
            for (const auto& part : performance.parts)
                if (! part.liveInput && ! part.pluginCeId.empty())
                    item.tracks.push_back ({ cb::uuid(), part.pluginName, part.partId, "notes" });
        performance.setlist.items.push_back (std::move (item));
        savePerformance();
        refreshSetlistPreloads();
        emitState();
        return true;
    }

    if (cmd == "exportSectionMarkers")
    {
        if (! requireFeature (cl::Feature::scenesAndSetlists)) return true;
        const auto& performance = rack->getPerformance();
        const auto& songs = performance.setlist.items;
        const auto id = textOf (prop (payload, "itemId"));
        const auto song = std::find_if (songs.begin(), songs.end(), [&] (const auto& item) { return item.itemId == id; });
        if (song == songs.end() || song->sections.items.empty())
        {
            emitError ("Choose a song with sections to export.");
            return true;
        }
        if (! options.pickDocumentFile) { emitError ("Saving MIDI files is unavailable."); return true; }

        Performance stored;
        const Performance* source = &performance;
        if (! song->rackRecordId.empty())
        {
            ensureLibrary();
            const auto* record = library->find (song->rackRecordId);
            if (! record || record->type != "rack"
                || ! Performance::fromVar (fromJson (record->rackManifestJson), stored))
            {
                emitError ("Cannot export markers because the song's saved rack is missing or unreadable.");
                return true;
            }
            source = &stored;
        }
        const auto& transport = rack->getEngine().getTransport();
        const int numerator = source == &stored ? stored.transport.timeSignatureNumerator : transport.getTimeSignatureNumerator();
        const int denominator = source == &stored ? stored.transport.timeSignatureDenominator : transport.getTimeSignatureDenominator();
        auto tempo = song->tempo > 0 ? song->tempo : (source == &stored ? stored.transport.tempo : transport.getTempo());
        if (const auto* scene = source->findScene (song->sceneId); scene && scene->tempo > 0) tempo = scene->tempo;
        constexpr int ticksPerQuarter = 480;
        // ported: the track was the old framework's timed sequence; (tick, message) pairs now.
        std::vector<std::pair<double, cm::MidiMessage>> track;
        track.emplace_back (0.0, cm::MidiMessage::timeSignatureMetaEvent (numerator, denominator));
        track.emplace_back (0.0, cm::MidiMessage::textMetaEvent (3, song->name));
        double tick = 0;
        for (const auto& section : song->sections.items)
        {
            auto name = section.name;
            const auto* scene = source->findScene (section.sceneId);
            if (scene && name.empty()) name = scene->name;
            const double nextTempo = scene && scene->tempo > 0 ? scene->tempo : tempo;
            if (tick == 0 || nextTempo != tempo)
                track.emplace_back (tick, cm::MidiMessage::tempoMetaEvent (
                    roundToInt (60000000.0 / clampTo (20.0, 300.0, nextTempo))));
            tempo = nextTempo;
            track.emplace_back (tick, cm::MidiMessage::textMetaEvent (6, name.empty() ? "Section" : name));
            tick += ticksPerQuarter * (4.0 * numerator / denominator) * std::max (1, section.bars);
        }
        track.emplace_back (tick, cm::MidiMessage::endOfTrack());
        auto bytes = singleTrackMidiFile (std::move (track), ticksPerQuarter);
        if (bytes.empty()) { emitError ("Could not encode section markers."); return true; }
        const auto slug = txt::trim (legalFileName (song->name));
        options.pickDocumentFile (true, "Export song sections as MIDI markers", "*.mid",
            (slug.empty() ? std::string ("Song") : slug) + " markers.mid",
            [this, aliveToken = alive, bytes = std::move (bytes)] (const std::string& path)
            {
                if (! aliveToken->load() || path.empty()) return;
                const fs::path target = cb::pathFromUtf8 (path);
                if (! writeTextAtomically (target, std::string_view (reinterpret_cast<const char*> (bytes.data()), bytes.size())))
                    emitError ("Could not write section markers to " + path);
            });
        return true;
    }

    if (cmd == "importBackingFile")
    {
        if (requireFeature (cl::Feature::scenesAndSetlists))
            importBackingFile (textOf (prop (payload, "itemId")));
        return true;
    }
    if (cmd == "setSetlistOptions")
    {
        if (! requireFeature (cl::Feature::scenesAndSetlists))
            return true;
        auto& setlist = const_cast<Performance&> (rack->getPerformance()).setlist;
        if (hasProp (payload, "transpose")) setlist.transpose = clampTo(-24,24,intOf (prop (payload, "transpose")));
        if (const auto* fields = objectOf (payload);
            fields != nullptr && hasProp (fields, "preloadAhead"))
            setlist.preloadAhead = clampTo (0, 2, intOf (prop (payload, "preloadAhead")));
        rack->refreshShowTranspose();
        savePerformance();
        refreshSetlistPreloads();
        emitState();
        return true;
    }

    if (cmd == "removeSetlistItem" || cmd == "setSetlistItem" || cmd == "moveSetlistItem")
    {
        if (! requireFeature (cl::Feature::scenesAndSetlists))
            return true;
        auto& setlist = const_cast<Performance&> (rack->getPerformance()).setlist;
        const auto itemId = textOf (prop (payload, "itemId"));
        int index = -1;
        for (int i = 0; i < setlist.items.size(); ++i)
            if (setlist.items[i].itemId == itemId)
                index = i;

        if (index < 0)
        {
            emitError ("Unknown setlist item.");
            return true;
        }

        // The current song stays the current song when others move around it; removing it
        // leaves no song current, and its sections stop with it.
        const auto currentId = isPositiveAndBelow (setlist.currentIndex, setlist.items.size())
                                 ? setlist.items[setlist.currentIndex].itemId : std::string();
        const auto followCurrent = [&setlist, &currentId]
        {
            setlist.currentIndex = -1;
            for (int i = 0; i < setlist.items.size(); ++i)
                if (setlist.items[i].itemId == currentId) setlist.currentIndex = i;
        };
        if (cmd == "removeSetlistItem" || (cmd == "setSetlistItem" && hasProp (payload, "rackRecordId")))
            pendingSongRigs.erase(itemId);
        if (cmd == "removeSetlistItem")
        {
            if (arrangementPlaying && setlist.items[index].itemId == currentId)
                stopArrangementPlayback (false);
            // Through selectSongBacking, which also takes the song's MIDI backing off each part's
            // stage: the rack's own call stops only the audio files.
            if (currentId == itemId) selectSongBacking ({});
            setlist.items.erase (setlist.items.begin() + (index));
            followCurrent();
            dropUnusedSongScenes (const_cast<Performance&> (rack->getPerformance()));
            recompilePerformance();
        }
        else if (cmd == "moveSetlistItem")
        {
            moveItem (setlist.items, index, clampTo (0, (int) setlist.items.size() - 1,
                                                     intOf (propOr (payload, "index", index))));
            followCurrent();
        }
        else if (const auto* fields = objectOf (payload))
        {
            auto& item = setlist.items[index];
            std::vector<perf::BackingStem> backing;
            if (hasProp (fields, "backing") && ! perf::readBackingStems (prop (payload, "backing"), backing))
            { emitError ("Check the backing files and their start and end times."); return true; }
            if (const auto error = updateShowCues (payload, item); ! error.empty())
            { emitError (error); return true; }
            if (hasProp (fields, "transpose")) item.transpose = clampTo(-24,24,intOf (prop (payload, "transpose")));
            if (hasProp (fields, "name"))    item.name = textOf (prop (payload, "name"));
            if (hasProp (fields, "backing"))
            {
                item.backing.swap (backing);
                if (currentId == itemId) selectSongBacking (item.backing);
            }
            if (hasProp (fields, "notes"))   item.notes = textOf (prop (payload, "notes"));
            if (hasProp (fields, "sceneId")) item.sceneId = textOf (prop (payload, "sceneId"));
            if (hasProp (fields, "rackRecordId")) item.rackRecordId = textOf (prop (payload, "rackRecordId"));
            if (hasProp (fields, "pageId"))       item.pageId = textOf (prop (payload, "pageId"));
            if (hasProp (fields, "tempo"))   item.tempo = clampTo (0.0, 300.0, doubleOf (prop (payload, "tempo")));
            if (hasProp (fields, "plannedSeconds"))
                item.plannedSeconds = clampTo (0, 3600, intOf (prop (payload, "plannedSeconds")));
        }

        rack->refreshShowTranspose();
        savePerformance();
        refreshSetlistPreloads();
        emitState();
        return true;
    }

    if (cmd == "resetSetlistClock")
    {
        // "Start counting from here": both clocks restart, the song stays where it is.
        if (rack->getPerformance().setlist.currentIndex >= 0)
            setlistStartedAtMs = setlistSongStartedAtMs = cb::nowMs();
        emitState();
        return true;
    }

    if (cmd == "setlistGo" || cmd == "setlistNext" || cmd == "setlistPrev")
    {
        if (! requireFeature (cl::Feature::scenesAndSetlists))
            return true;
        const auto& setlist = rack->getPerformance().setlist;
        const auto target = cmd == "setlistGo"  ? intOf (propOr (payload, "index", 0))
                          : cmd == "setlistNext" ? setlist.currentIndex + 1
                                                 : setlist.currentIndex - 1;
        if (! goToSetlistItem (target))
        {
            emitState();
            return true;
        }
        emitState();
        return true;
    }

    // -- Song/Scene Arranger ---------------------------------------------------------------

    if (cmd == "addArrangementItem")
    {
        if (! requireFeature (cl::Feature::scenesAndSetlists))
            return true;
        // "songId" names the song whose sections these are; without it, the show-wide one.
        auto* target = arrangementFor (textOf (prop (payload, "songId")));
        if (target == nullptr)
        {
            emitError ("Unknown song.");
            return true;
        }
        if (arrangementPlaying && target == &playingArrangement())
        {
            emitError ("Stop the song's sections before editing them.");
            return true;
        }

        auto& performance = const_cast<Performance&> (rack->getPerformance());
        const auto sceneId = textOf (prop (payload, "sceneId"));
        const auto* scene = performance.findScene (sceneId);
        if (scene == nullptr)
        {
            emitError ("Choose an existing scene for the arrangement.");
            return true;
        }

        perf::ArrangementItem item;
        item.itemId = cb::uuid();
        item.sceneId = sceneId;
        item.name = txt::trim (textOf (prop (payload, "name")));
        if (item.name.empty())
            item.name = scene->name;
        item.bars = clampTo (1, 128, intOf (propOr (payload, "bars", 4)));
        target->items.push_back (std::move (item));
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "removeArrangementItem" || cmd == "setArrangementItem"
        || cmd == "moveArrangementItem")
    {
        auto* target = arrangementFor (textOf (prop (payload, "songId")));
        if (target == nullptr)
        {
            emitError ("Unknown song.");
            return true;
        }
        if (arrangementPlaying && target == &playingArrangement())
        {
            emitError ("Stop the song's sections before editing them.");
            return true;
        }

        auto& performance = const_cast<Performance&> (rack->getPerformance());
        auto& arrangement = *target;
        const auto itemId = textOf (prop (payload, "itemId"));
        int index = -1;
        for (int i = 0; i < arrangement.items.size(); ++i)
            if (arrangement.items[i].itemId == itemId)
                index = i;

        if (index < 0)
        {
            emitError ("Unknown arrangement item.");
            return true;
        }

        if (cmd == "removeArrangementItem")
        {
            arrangement.items.erase (arrangement.items.begin() + (index));
            dropUnusedSongScenes (performance);
            recompilePerformance();
        }
        else if (cmd == "moveArrangementItem")
        {
            moveItem (arrangement.items, index, clampTo (0, (int) arrangement.items.size() - 1,
                                      intOf (propOr (payload, "index", index))));
        }
        else if (const auto* fields = objectOf (payload))
        {
            auto& item = arrangement.items[index];
            if(hasProp (fields, "useEnergy"))item.useEnergy=boolOf (prop (payload, "useEnergy"));
            if(hasProp (fields, "startEnergy"))item.startEnergy=clampTo(-100,100,intOf (prop (payload, "startEnergy")));
            if(hasProp (fields, "endEnergy"))item.endEnergy=clampTo(-100,100,intOf (prop (payload, "endEnergy")));
            if(hasProp (fields, "riseBars"))item.riseBars=clampTo(0,8,intOf (prop (payload, "riseBars")));
            if(item.useEnergy)
                if(auto* scene=performance.findScene(item.sceneId))for(auto& id:scene->clipIds)
                    if(auto* clip=performance.findClip(id))if(auto* p=performance.findPattern(clip->patternId))p->energyEnabled=true;
            if (hasProp (fields, "name"))
            {
                item.name = txt::trim (textOf (prop (payload, "name")));
                // A song's own section has one name, wherever in the song it plays.
                if (auto* scene = performance.findScene (item.sceneId); scene != nullptr && ! scene->songId.empty())
                {
                    scene->name = item.name;
                    for (auto& other : arrangement.items)
                        if (other.sceneId == item.sceneId) other.name = item.name;
                }
            }
            if (hasProp (fields, "sceneId"))
            {
                const auto sceneId = textOf (prop (payload, "sceneId"));
                if (performance.findScene (sceneId) == nullptr)
                {
                    emitError ("Choose an existing scene for the arrangement.");
                    return true;
                }
                item.sceneId = sceneId;
            }
            if (hasProp (fields, "bars"))
                item.bars = clampTo (1, 128, intOf (prop (payload, "bars")));
            if (hasProp (fields, "chart"))
                item.chart = textOf (prop (payload, "chart"));
        }

        savePerformance();
        emitState();
        return true;
    }

    if(cmd=="setRehearsalLoop")
    {
        const auto id=textOf (prop (payload, "itemId"));
        if(id.empty())
        {
            if(! rehearsalLoopId.empty()) stopArrangementPlayback(true);
        }
        else
        {
            const auto& items=playingArrangement().items;
            int index=0;
            while(index<items.size() && items[index].itemId!=id) ++index;
            if(index==items.size() || !startArrangementPlayback(index)){emitError("Select a playable section of the current song.");return true;}
            rehearsalLoopId=id;
        }
        emitState();
        return true;
    }
    if(cmd=="setRehearsalNote")
    {
        if(auto* arrangement=arrangementFor(textOf (prop (payload, "songId"))))
            for(auto& item:arrangement->items)
                if(item.itemId==textOf (prop (payload, "itemId")))
                {
                    item.rehearsalNote=firstCharacters (textOf (prop (payload, "note")), 16000);
                    savePerformance();
                    emitState();
                    return true;
                }
        emitError("The rehearsal section is no longer in this song.");
        return true;
    }

    if (cmd == "setArrangementOptions")
    {
        auto* target = arrangementFor (textOf (prop (payload, "songId")));
        if (target == nullptr)
        {
            emitError ("Unknown song.");
            return true;
        }
        auto& arrangement = *target;
        if (const auto* fields = objectOf (payload);
            fields != nullptr && hasProp (fields, "loop"))
            arrangement.loop = boolOf (prop (payload, "loop"));
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "startArrangement")
    {
        if (! requireFeature (cl::Feature::scenesAndSetlists))
            return true;
        if (! startArrangementPlayback (intOf (propOr (payload, "index", 0))))
            emitError ("That arrangement item cannot be played.");
        emitState();
        return true;
    }

    if (cmd == "goToSection")
    {
        if (! requireFeature (cl::Feature::scenesAndSetlists))
            return true;
        if (! goToSection (intOf (propOr (payload, "index", 0)), boolOf (propOr (payload, "now", false))))
            emitError ("That section cannot be played.");
        emitState();
        return true;
    }

    if (cmd == "stayInSection")
    {
        sectionStays = arrangementPlaying && boolOf (propOr (payload, "on", ! sectionStays));
        if (sectionStays) chosenSection = -1;
        emitState();
        return true;
    }

    if (cmd == "setTrackByHand")
    {
        if (! setTrackByHand (textOf (prop (payload, "trackId")), boolOf (propOr (payload, "on", true))))
            emitError ("That track is no longer in the song.");
        else savePerformance();
        emitState();
        return true;
    }

    if (cmd == "stopArrangement")
    {
        stopArrangementPlayback (true);
        emitState();
        return true;
    }

    return false;
}

bool InstrumentHostService::handleRigCommands (const std::string& cmd, const cv::Value& payload)
{
    // -- Stage 6: per-part arp and MIDI FX ---------------------------------------------------

    if (cmd == "setPartArp" || cmd == "setPartMidiFx")
    {
        // The part-level doors onto the chain: they write the first slot of their family,
        // minting one when the chain has none. Every existing caller — the control pages,
        // the surface, the panels — keeps addressing "this part's arp" and means it.
        const auto partId = textOf (prop (payload, "partId"));
        const auto* part = rack->getPerformance().findPart (partId);
        if (part == nullptr)
        {
            emitError ("Unknown rack part.");
            return true;
        }

        const auto* fields = objectOf (payload);

        if (cmd == "setPartArp")
        {
            auto arp = part->arp;   // absent fields keep their value, like setPartMixer
            if (fields != nullptr)
                applyArpFields (arp, payload, *fields);
            rack->setPartArp (partId, arp);
        }
        else
        {
            auto fx = part->midiFx;
            if (fields != nullptr)
                applyMidiFxFields (fx, payload, *fields);
            rack->setPartMidiFx (partId, fx);
        }

        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "previewMidiModule")
    {
        if (!stageLocked && !isPlayer() && cl::hasPro (entitlements().edition)) rack->previewMidiModule(textOf (prop (payload, "partId")),textOf (prop (payload, "type")));
        return true;
    }
    if (cmd == "addMidiSlot" || cmd == "splitLegacyShaping" || cmd == "removeMidiSlot" || cmd == "moveMidiSlot"
        || cmd == "setMidiSlotBypassed" || cmd == "setMidiSlotOptions")
    {
        // The chain's own commands: everything addresses (partId, slotId) except add, which
        // names a module type. The same shape the audio insert chain already uses, because
        // a MIDI insert IS an insert — that was the whole point of unwelding it.
        const auto partId = textOf (prop (payload, "partId"));
        const auto* part = rack->getPerformance().findPart (partId);
        if (part == nullptr)
        {
            emitError ("Unknown rack part.");
            return true;
        }

        auto chain = part->midiChain;
        const auto slotId = textOf (prop (payload, "slotId"));
        int index = -1;
        for (int i = 0; i < chain.size(); ++i)
            if (chain[i].slotId == slotId)
                index = i;

        if (cmd == "addMidiSlot")
        {
            const auto type = perf::MidiSlot::canonicalType (textOf (prop (payload, "type")));
            if (! txt::contains (perf::MidiSlot::types(), type))
            {
                emitError ("Unknown MIDI module: " + type);
                return true;
            }
            if (chain.size() >= perf::MidiInsertRack::maxSlots)
            {
                emitError ("This part already has " + std::to_string (perf::MidiInsertRack::maxSlots)
                           + " MIDI modules — remove one before adding another.");
                return true;
            }

            const auto id=cb::uuid();
            auto minted = boolOf (prop (payload, "audition")) && cl::hasPro (entitlements().edition) ? perf::MidiSlot::audition(type,id) : perf::MidiSlot::create(type,id);
            // A fresh module reads the part's current scale, exactly as the welded chain's
            // arpeggiator and chorder always did.
            minted.fx.scaleType = part->midiFx.scaleType;
            minted.fx.scaleRoot = part->midiFx.scaleRoot;
            // A fresh Velocity module starts from the calibration of the keyboard that is
            // connected, when one was saved for it.
            if (type == "velocity")
                if (const auto profile = responseProfileForPorts(); profile.isObject())
                {
                    applyMidiFxFields (minted.fx, profile, *objectOf (profile));
                    minted.fx.responseProfileName = textOf (prop (profile, "name"));
                }
            chain.push_back (std::move (minted));
        }
        else if (index < 0)
        {
            emitError ("Unknown MIDI module.");
            return true;
        }
        else if (cmd == "splitLegacyShaping")
        {
            const auto original = chain[index];
            if (original.type != "fx") return true;
            std::vector<std::string> types {"velocity", "key", "chord"};
            if (!original.fx.drumNotes.empty()) types.insert (types.begin(), "drumMap");
            if (chain.size() - 1 + types.size() > perf::MidiInsertRack::maxSlots)
            {
                emitError ("The MIDI chain needs " + std::to_string (types.size() - 1) + " free slots to split Note shaping.");
                return true;
            }
            chain.erase (chain.begin() + (index));
            for (const auto& type : types)
            {
                // Chord pads and saved chord targets continue to address the original slot.
                auto slot = original;
                slot.slotId = type == "chord" ? original.slotId : cb::uuid();
                slot.type = type;
                chain.insert (chain.begin() + index++, std::move (slot));
            }
        }
        else if (cmd == "removeMidiSlot")
        {
            chain.erase (chain.begin() + (index));
        }
        else if (cmd == "moveMidiSlot")
        {
            const auto to = clampTo (0, std::max (0, (int) chain.size() - 1),
                                          intOf (propOr (payload, "index", index)));
            moveItem (chain, index, to);
        }
        else if (cmd == "setMidiSlotBypassed")
        {
            chain[index].bypassed = boolOf (propOr (payload, "bypassed", false));
        }
        else
        {
            auto& slot = chain[index];
            if (const auto* fields = objectOf (payload))
            {
                if (hasProp (fields, "amount"))
                    slot.amount = clampTo (0.0f, 1.0f, (float) doubleOf (prop (payload, "amount")));
                if (slot.usesArpEngine())
                {
                    applyArpFields (slot.arp, payload, *fields);
                    if (slot.type == "sequencer") slot.arp.mode = perf::ArpSettings::Mode::pattern;
                    // The arp's scale lives in its fx block (it folds into it), so the key
                    // fields go there: which key it plays in, and whether that is the song key.
                    for (const auto* key : { "followSongKey", "scaleType", "scaleRoot" })
                        if (hasProp (fields, key))
                        {
                            if (std::string (key) == "followSongKey") slot.fx.followSongKey = boolOf (prop (payload, key));
                            else if (std::string (key) == "scaleType") slot.fx.scaleType = textOf (prop (payload, key));
                            else slot.fx.scaleRoot = clampTo (0, 11, intOf (prop (payload, key)));
                        }
                }
                else if (perf::MidiSlot::isNoteModule (slot.type))
                    applyNoteModuleFields (slot.mod, payload, *fields);
                else
                    applyMidiFxFields (slot.fx, payload, *fields);
            }
        }

        rack->setPartMidiChain (partId, std::move (chain), cmd=="addMidiSlot" && boolOf (prop (payload, "audition")));
        savePerformance();
        emitState();
        return true;
    }

    // -- Stage 7: the mature generated product ------------------------------------------------

    if (cmd == "setMasterEq")
    {
        rack->setMasterEq (payload);
        schedulePerformanceSave();
        emitState();
        return true;
    }
    if (cmd == "setMasterLevel")
    {
        rack->setMasterLevel ((float) doubleOf (propOr (payload, "level", 1.0)));
        schedulePerformanceSave();
        emitState();
        return true;
    }

    if (cmd == "setOutputLevel")
    {
        if (rack->setOutputLevel (intOf (prop (payload, "pair")), (float) doubleOf (prop (payload, "level"))))
            schedulePerformanceSave();
        emitState();
        return true;
    }

    if (cmd == "setOutputPairs")
    {
        rack->setOutputPairs (intOf (propOr (payload, "pairs", 1)));
        if (audioRunning) openRequiredOutputPairs();
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "setPartOutputPair")
    {
        if (! rack->setPartOutputPair (textOf (prop (payload, "partId")),
                                      intOf (propOr (payload, "pair", 0))))
        {
            emitError ("Unknown rack part.");
            return true;
        }
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "claimHardwareSurface" || cmd == "releaseHardwareSurface")
    {
        if (cmd == "releaseHardwareSurface")
        {
            releaseHardwareSurface();
        }
        else if (! claimHardwareSurface())
        {
            emitError ("Another instance is using the hardware surface.");
            emitState();
            return true;
        }
        emitState();
        return true;
    }

    if (cmd == "clearActiveHostingIncidents")
    {
        if (activeMarker != nullptr)
            activeMarker->clearIncidents();
        emitState();
        return true;
    }

    // -- safe startup (§17.1, §18.3.3) --------------------------------------------------------

    if (cmd == "setSafeMode")
    {
        setSafeModeLevel (SafeMode::levelFromName (textOf (prop (payload, "level"))));
        emitState();
        return true;
    }

    if (cmd == "clearSafeModeSuspect")
    {
        clearSafeModeSuspect (textOf (prop (payload, "modulePath")));
        emitState();
        return true;
    }

    if (cmd == "clearAllSafeModeSuspects")
    {
        clearAllSafeModeSuspects();
        emitState();
        return true;
    }

    // -- session recovery (§17.3) --------------------------------------------------------------

    if (cmd == "acknowledgeRecovery")
    {
        acknowledgeRecoveryReport();
        emitState();
        return true;
    }

    if (cmd == "restoreLastKnownGood")
    {
        if (! restoreLastKnownGood())
            emitError ("There is no known-good session to go back to yet.");
        emitState();
        return true;
    }

    if (cmd == "setAutomaticFailover")
    {
        auto& settings = const_cast<Performance&> (rack->getPerformance()).automaticFailover;
        if (const auto* fields = objectOf (payload))
        {
            if (hasProp (fields, "enabled"))
                settings.enabled = boolOf (prop (payload, "enabled"));
            if (hasProp (fields, "maxAttempts"))
                settings.maxAttempts = clampTo (1, 5, intOf (prop (payload, "maxAttempts")));
            if (hasProp (fields, "retryDelayMs"))
                settings.retryDelayMs = clampTo (100, 10000, intOf (prop (payload, "retryDelayMs")));
        }
        if (settings.enabled)
            for (auto& [id, retry] : failovers)
            {
                unused (id);
                if (retry.state == "bypassed" || retry.state == "failed")
                {
                    retry.state = "waiting";
                    retry.attempts = 0;
                    retry.recoveredAtMs = 0.0;
                    retry.nextAttemptMs = cb::counterMs();
                }
            }
        else
            for (auto& [id, retry] : failovers)
            {
                unused (id);
                if (retry.state == "waiting")
                {
                    retry.state = "bypassed";
                    retry.nextAttemptMs = 0.0;
                }
            }
        savePerformance();
        emitState();
        return true;
    }

    if (cmd == "retryFailedProcessor")
    {
        retryFailedProcessor (textOf (prop (payload, "targetId")));
        return true;
    }

    if (cmd == "dismissFailoverEvent")
    {
        failovers.erase (textOf (prop (payload, "targetId")));
        emitState();
        return true;
    }

    // -- licensing (§19 "Trust") ---------------------------------------------------------------

    if (cmd == "getLicence")
    {
        emitState();
        return true;
    }

    if (cmd == "installLicence")
    {
        // Either the text of the file, or a path to it. The text is what a paste box gives,
        // and somebody with a licence in an email should not have to save it first. A path is
        // read only for a scripted driver (Options::commandsMayNamePaths): the page must not
        // get to have any file it names read.
        auto text = textOf (prop (payload, "text"));
        if (text.empty())
        {
            const auto path = textOf (prop (payload, "path"));
            if (! path.empty())
            {
                if (! options.commandsMayNamePaths)
                {
                    emitError ("Paste the text of the licence instead of naming its file.");
                    emitState();
                    return true;
                }
                text = loadFileAsString (cb::pathFromUtf8 (path));
            }
        }

        if (const auto failure = installLicence (text); ! failure.empty())
            emitError (failure);

        emitState();
        return true;
    }

    if (cmd == "removeLicence")
    {
        removeLicence();
        emitState();
        return true;
    }

    if (cmd == "activateLicenceHere")
    {
        if (const auto failure = activateLicenceHere(); ! failure.empty())
            emitError (failure);
        emitState();
        return true;
    }

    if (cmd == "deactivateLicenceHere")
    {
        // The receipt is spoken rather than merely returned: it is the one thing the customer
        // needs to keep, and a value nobody shows them is a value they do not have.
        if (const auto receipt = deactivateLicenceHere(); ! receipt.empty())
            if (options.emit != nullptr)
                options.emit ("instrumentHostLicenceReceipt",
                              [&receipt] { cv::Object obj;
                                           obj.set ("receipt", receipt);
                                           return cv::Value (std::move (obj)); }());
        emitState();
        return true;
    }

    // -- support bundle (§17.7) ----------------------------------------------------------------

   #if defined (_WIN32)
    if (cmd == "checkWindowsReadiness")
    {
        if (checkingWindowsReadiness) return true;
        checkingWindowsReadiness = true;
        if (! readinessWorker) readinessWorker = std::make_unique<JobThread>();
        readinessWorker->addJob ([this, token = alive]
        {
            auto results = readWindowsReadiness();
            post ([this, token, results = std::move (results)] () mutable
            {
                if (! token->load()) return;
                windowsReadiness = std::move (results);
                checkingWindowsReadiness = false;
                emitState();
            });
        });
        emitState();
        return true;
    }
   #endif

    if (cmd == "previewSupportBundle" || cmd == "exportSupportBundle")
    {
        SupportBundleOptions bundleOptions;
        bundleOptions.includeStateBlobs  = boolOf (propOr (payload, "includeStateBlobs", false));
        bundleOptions.includeCrashStates = boolOf (propOr (payload, "includeCrashStates", true));
        bundleOptions.includeLogs        = boolOf (propOr (payload, "includeLogs", true));
        bundleOptions.includeWorkerDumps = boolOf (propOr (payload, "includeWorkerDumps", false));

        std::vector<cv::Value> rows;
        for (const auto& entry : previewSupportBundle (bundleOptions))
        {
            cv::Object obj;
            obj.set ("name",        entry.name);
            obj.set ("description", entry.description);
            obj.set ("sizeBytes",   entry.sizeBytes);
            obj.set ("included",    entry.included);
            obj.set ("note",        entry.note);
            rows.push_back (cv::Value (std::move (obj)));
        }

        cv::Object answer;
        answer.set ("entries", rows);
        answer.set ("includeStateBlobs", bundleOptions.includeStateBlobs);
        answer.set ("includeWorkerDumps", bundleOptions.includeWorkerDumps);

        if (cmd == "exportSupportBundle")
        {
            // The export is a second, explicit command. Previewing must never write anything —
            // "with user review" only means something if the review happens before the file
            // exists, and a preview that also wrote it would make the review decorative.
            // A destination of the command's own is for a scripted driver
            // (Options::commandsMayNamePaths); from the page it would be a way to write a zip
            // over any file, so there the bundle goes to the data folder.
            const auto path = options.commandsMayNamePaths ? textOf (prop (payload, "path")) : std::string();
            const auto destination = ! path.empty()
                                       ? cb::pathFromUtf8 (path)
                                       : options.dataDirectory / (
                                             "support-bundle-"
                                             + cb::formatted (cb::nowMs(), "%Y%m%d-%H%M%S")
                                             + ".zip");

            const auto failure = writeSupportBundle (destination, bundleOptions);
            if (! failure.empty())
                emitError (failure);

            answer.set ("written", failure.empty());
            answer.set ("path",    failure.empty() ? pathText (destination)
                                                              : std::string());
        }

        if (options.emit != nullptr)
            options.emit ("instrumentHostSupportBundle", cv::Value (std::move (answer)));
        return true;
    }
    return false;
}

} // namespace conspire::host
