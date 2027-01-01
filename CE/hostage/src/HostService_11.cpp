// HostService_11.cpp — a song as a file. Not ported (Michael, 2027-01-01: "build the WAV and MIDI export").
//
// WAV: the song is played from the top and what leaves the main output is written down (SongRecorder.h).
// It takes as long as the song, and has in it what only sounds live: hardware, a live input, whoever
// plays along, the LFOs that run on the clock.
//
// MIDI: an engine of its own plays the song's tracks one by one, without the plug-ins and without the
// rack noticing. What comes out of each instrument's MIDI chain is written, arpeggios and all, so the
// same instruments in another program play the same song.

#include "HostServiceAll.h"
#include "SongRecorder.h"

#include <cp/RackStages.h>

#include <map>
#include <set>

namespace conspire::host
{
namespace
{
constexpr int ticksPerQuarter = 960;
using MidiTrack = std::vector<std::pair<double, cm::MidiMessage>>;   // (tick, message)

/** A Standard MIDI File, written from the SMF 1.0 specification: format 0 for one track, else 1. */
std::vector<std::uint8_t> midiFile (std::vector<MidiTrack> tracks)
{
    std::vector<std::uint8_t> file { 'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, (std::uint8_t) (tracks.size() > 1 ? 1 : 0),
                                     (std::uint8_t) (tracks.size() >> 8), (std::uint8_t) tracks.size(),
                                     (std::uint8_t) (ticksPerQuarter >> 8), (std::uint8_t) (ticksPerQuarter & 0xff) };
    for (auto& events : tracks)
    {
        std::stable_sort (events.begin(), events.end(), [] (const auto& a, const auto& b) { return std::llround (a.first) < std::llround (b.first); });
        events.emplace_back (events.empty() ? 0.0 : events.back().first, cm::MidiMessage::endOfTrack());
        std::vector<std::uint8_t> track;
        std::int64_t previous = 0;
        for (const auto& [tick, message] : events)
        {
            const auto at = std::max<std::int64_t> (previous, std::llround (tick));
            const auto delta = (std::uint32_t) (at - previous);
            for (int shift = 28; shift > 0; shift -= 7)
                if ((delta >> shift) != 0) track.push_back ((std::uint8_t) (((delta >> shift) & 0x7f) | 0x80));
            track.push_back ((std::uint8_t) (delta & 0x7f));
            previous = at;
            track.insert (track.end(), message.raw().begin(), message.raw().end());
        }
        file.insert (file.end(), { 'M', 'T', 'r', 'k' });
        for (int shift = 24; shift >= 0; shift -= 8) file.push_back ((std::uint8_t) (track.size() >> shift));
        file.insert (file.end(), track.begin(), track.end());
    }
    return file;
}

double barPpq (const Performance& rig)
{
    return 4.0 * rig.transport.timeSignatureNumerator / std::max (1, rig.transport.timeSignatureDenominator);
}

/** The song's name, metre, tempos and section names. */
MidiTrack conductorTrack (const Performance& rig, const perf::SetlistItem& song)
{
    MidiTrack track;
    track.emplace_back (0.0, cm::MidiMessage::textMetaEvent (3, song.name));
    track.emplace_back (0.0, cm::MidiMessage::timeSignatureMetaEvent (rig.transport.timeSignatureNumerator, rig.transport.timeSignatureDenominator));
    double tick = 0.0, tempo = 0.0;
    for (const auto& section : song.sections.items)
    {
        const auto* scene = rig.findScene (section.sceneId);
        const auto wanted = scene != nullptr && scene->tempo > 0.0 ? scene->tempo
                          : tempo > 0.0 ? tempo : song.tempo > 0.0 ? song.tempo : rig.transport.tempo;
        if (wanted != tempo)
            track.emplace_back (tick, cm::MidiMessage::tempoMetaEvent ((int) std::lround (60000000.0 / clampTo (20.0, 300.0, wanted))));
        tempo = wanted;
        const auto name = ! section.name.empty() ? section.name : scene != nullptr && ! scene->name.empty() ? scene->name : std::string ("Section");
        track.emplace_back (tick, cm::MidiMessage::textMetaEvent (6, name));
        tick += ticksPerQuarter * barPpq (rig) * std::max (1, section.bars);
    }
    return track;
}

/** What the instruments get while `heard` clips play the song; the song's chords lead them. */
MidiTrack renderTrack (const Performance& rig, const perf::SetlistItem& song, const std::set<std::string>& heard)
{
    std::string leader;
    for (const auto& track : song.tracks)
        if (track.kind == "chords") { leader = track.trackId; break; }

    std::set<int> playing;      // the clips that run: the heard ones, and the chords they follow
    bool leaderHeard = false;
    for (int i = 0; i < (int) rig.clips.size() && i < perf::PerformanceEngine::maxClips; ++i)
    {
        const auto& clip = rig.clips[(std::size_t) i];
        const bool leads = ! leader.empty() && clip.trackId == leader;
        if (heard.count (clip.clipId) != 0) leaderHeard = leaderHeard || leads;
        if (leads || heard.count (clip.clipId) != 0) playing.insert (i);
    }

    perf::CompileContext context;
    context.partIndexFor = [&rig] (const std::string& id) { return rig.indexOfPart (id); };
    context.parameterResolves = [] (const std::string&, const std::string&, const std::string&) { return false; };
    context.songRoleFor = [&] (const std::string& id)
    {
        auto role = songRoleOf (rig, id);
        role.byHand = nullptr;                       // the file has the whole song
        if (role.leads && ! leaderHeard) role.silent = true;
        return role;
    };
    auto compiled = perf::compileSong (rig.patterns, rig.clips, context);
    followPartKeys (*compiled, rig);
    const auto& patterns = compiled->patterns;       // the engine keeps it alive

    std::set<int> partIndices;
    for (const auto index : playing)
        for (const auto& id : { rig.clips[(std::size_t) index].patternId, rig.clips[(std::size_t) index].fillPatternId })
            if (const int at = compiled->indexOfPattern (id); at >= 0)
                for (const auto& lane : patterns[(std::size_t) at].lanes)
                    if (isPositiveAndBelow (lane.partIndex, rig.parts.size())) partIndices.insert (lane.partIndex);

    // Time is counted in beats, so a slow clock loses nothing: 8 ms a block, an eighth of a ms a step.
    constexpr double rate = 8000.0;
    constexpr int block = 64;
    const auto owner = std::make_unique<perf::PerformanceEngine>();   // half a megabyte: not on the stack
    auto& engine = *owner;
    engine.prepare (rate, block, std::min ((int) rig.parts.size(), (int) perf::PerformanceEngine::maxParts));
    engine.setSong (std::move (compiled), 1);
    auto& transport = engine.getTransport();
    transport.setTimeSignature (rig.transport.timeSignatureNumerator, rig.transport.timeSignatureDenominator);
    transport.setTempo (song.tempo > 0.0 ? song.tempo : rig.transport.tempo);

    std::map<int, std::unique_ptr<perf::PartStage>> stages;
    for (const auto index : partIndices)
    {
        const auto& part = rig.parts[(std::size_t) index];
        auto stage = std::make_unique<perf::PartStage> (&engine);
        stage->prepare (rate, block);
        stage->setPartIndex (index);
        stage->setMidiChain (perf::withSongKey (part.midiChain, part.keyScale, part.keyRoot), false);
        stage->setShowTranspose (rig.setlist.transpose + song.transpose);
        stages[index] = std::move (stage);
    }

    MidiTrack out;
    std::set<std::pair<int, int>> sounding;          // (channel, note)
    const auto launch = [&] (const perf::ArrangementItem& section, perf::Quantize when)
    {
        const auto* scene = rig.findScene (section.sceneId);
        if (scene == nullptr) return;
        std::vector<int> clips;
        for (const auto& id : scene->clipIds)
            if (const int at = rig.indexOfClip (id); playing.count (at) != 0) clips.push_back (at);
        engine.launchScene (clips, scene->stopOtherClips, when, 0);
    };
    const auto enter = [&] (const perf::ArrangementItem& section)
    {
        if (const auto* scene = rig.findScene (section.sceneId); scene != nullptr && scene->tempo > 0.0) transport.setTempo (scene->tempo);
    };

    const auto& sections = song.sections.items;
    std::size_t current = 0;
    double startsAt = 0.0;
    bool nextAsked = false, over = false;
    double length = 0.0;
    for (const auto& section : sections) length += std::max (1, section.bars) * barPpq (rig);

    enter (sections.front());
    launch (sections.front(), perf::Quantize::immediate);
    transport.continuePlayback();
    perf::MidiBuffer keyboard;
    cr::MidiEvents events (512, 4096);
    perf::PerformanceEngine::OutEvent said;
    // A bar and more after the end, for what an echo still has to say.
    const auto until = length + std::max (4.0, barPpq (rig));
    for (std::int64_t guard = 0; guard < 4000000 && transport.getPositionPpq() < until; ++guard)
    {
        const auto position = transport.getPositionPpq();
        const auto& section = sections[current];
        const auto endsAt = startsAt + std::max (1, section.bars) * barPpq (rig);
        if (! over && ! nextAsked && position + 0.5 >= endsAt)
        {
            nextAsked = true;
            if (current + 1 < sections.size()) launch (sections[current + 1], perf::Quantize::bar);
            else { engine.stopAllClips (perf::Quantize::bar); over = true; }
        }
        else if (! over && position + 1.0e-6 >= endsAt)
        {
            startsAt = endsAt;
            ++current;
            nextAsked = false;
            enter (sections[current]);
        }
        if (! over) setSectionEnergy (*engine.getSong(), rig, sections[current], (position - startsAt) / barPpq (rig));

        keyboard.clear();
        engine.processBlock (block, keyboard);
        while (engine.popEvent (said)) {}
        const auto time = engine.lastBlockTime();
        for (auto& [index, stage] : stages)
        {
            events.clear();
            stage->process (events, block);
            for (const auto event : events)
            {
                if (event.size < 2 || event.size > 3 || event.data[0] < 0x80 || event.data[0] >= 0xf0) continue;
                cm::MidiMessage message (event.data, (std::size_t) event.size);
                const auto key = std::make_pair (message.getChannel(), message.getNoteNumber());
                if (message.isNoteOn()) sounding.insert (key);
                else if (message.isNoteOff() && sounding.erase (key) == 0) continue;
                out.emplace_back (std::max (0.0, time.startPpq + time.ppqPerSample * event.time) * ticksPerQuarter, std::move (message));
            }
        }
    }
    for (const auto& [channel, note] : sounding)
        out.emplace_back (std::max (length * ticksPerQuarter, out.empty() ? 0.0 : out.back().first), cm::MidiMessage::noteOff (channel, note));
    return out;
}

/** The song's tracks in order, then what its sections play that stands on no track. */
std::vector<MidiTrack> songTracks (const Performance& rig, const perf::SetlistItem& song)
{
    std::set<std::string> used;
    for (const auto& section : song.sections.items)
        if (const auto* scene = rig.findScene (section.sceneId)) used.insert (scene->clipIds.begin(), scene->clipIds.end());

    std::vector<std::pair<std::string, std::set<std::string>>> rows;
    std::set<std::string> placed;
    for (const auto& track : song.tracks)
    {
        std::set<std::string> clips;
        for (const auto& clip : rig.clips)
            if (clip.trackId == track.trackId && used.count (clip.clipId) != 0) { clips.insert (clip.clipId); placed.insert (clip.clipId); }
        if (! clips.empty() && ! (track.kind == "chords" && track.silent)) rows.push_back ({ track.name, std::move (clips) });
    }
    for (const auto& clip : rig.clips)
        if (used.count (clip.clipId) != 0 && placed.count (clip.clipId) == 0) rows.push_back ({ clip.name, { clip.clipId } });

    std::vector<MidiTrack> tracks;
    for (const auto& [name, clips] : rows)
    {
        auto events = renderTrack (rig, song, clips);
        if (events.empty()) continue;
        events.insert (events.begin(), { 0.0, cm::MidiMessage::textMetaEvent (3, name) });
        tracks.push_back (std::move (events));
    }
    return tracks;
}
} // namespace

void InstrumentHostService::exportSong (const std::string& songId, const std::string& what)
{
    const auto& songs = rack->getPerformance().setlist.items;
    const auto found = std::find_if (songs.begin(), songs.end(), [&] (const auto& item) { return item.itemId == songId; });
    if (found == songs.end() || found->sections.items.empty()) { emitError ("This song has no sections to export yet."); return; }
    if (! options.pickDocumentFile) { emitError ("Saving files is not possible here."); return; }
    const auto song = *found;
    const bool audio = what == "wav";

    std::vector<std::uint8_t> bytes;
    if (audio)
    {
        const auto& transport = rack->getEngine().getTransport();
        if (songExportRunning()) { emitError ("A song is being recorded already."); return; }
        if (transport.isHostSyncEnabled()) { emitError ("Inside a DAW, record or export this track there."); return; }
        if (transport.isExternalClockEnabled()) { emitError ("HoSTage follows the clock of another device. Turn that off to record a song."); return; }
        if (currentAudioDevice() == nullptr) { emitError ("Turn on an audio device first: the song is recorded while it plays."); return; }
    }
    else
    {
        // What Play would play it on: the rack that is loaded, or the one its song brings along.
        auto rig = rack->getPerformance();
        rig.transport.tempo = rack->getEngine().getTransport().getTempo();
        rig.transport.timeSignatureNumerator = rack->getEngine().getTransport().getTimeSignatureNumerator();
        rig.transport.timeSignatureDenominator = rack->getEngine().getTransport().getTimeSignatureDenominator();
        if (song.itemId != currentSongId() && ! song.rackRecordId.empty() && song.rackRecordId != rig.rackRecordId)
        {
            ensureLibrary();
            const auto* record = library->find (song.rackRecordId);
            Performance own;
            if (record == nullptr || record->type != "rack" || ! Performance::fromVar (fromJson (record->rackManifestJson), own))
            {
                emitError ("The rack saved with this song is missing or cannot be read.");
                return;
            }
            own.rackRecordId = record->recordId;
            carryShow (rig, own);
            rig = std::move (own);
        }
        std::vector<MidiTrack> tracks { conductorTrack (rig, song) };
        if (what == "midi")
        {
            auto played = songTracks (rig, song);
            if (played.empty()) { emitError ("None of this song's tracks has notes for an instrument in its rack."); return; }
            for (auto& track : played) tracks.push_back (std::move (track));
        }
        bytes = midiFile (std::move (tracks));
    }

    const auto slug = txt::trim (legalFileName (song.name));
    const auto named = (slug.empty() ? std::string ("Song") : slug) + (what == "markers" ? " markers" : "") + (audio ? ".wav" : ".mid");
    options.pickDocumentFile (true, audio ? "Export the song as audio" : what == "markers" ? "Export the song's sections as MIDI markers" : "Export the song as MIDI",
                              audio ? "*.wav" : "*.mid", named,
        [this, aliveToken = alive, song, audio, bytes = std::move (bytes)] (const std::string& path)
        {
            if (! aliveToken->load() || path.empty()) return;
            auto target = cb::pathFromUtf8 (path);
            const char* wanted = audio ? ".wav" : ".mid";
            if (txt::toLowerCase (pathText (target.extension())) != wanted) target += wanted;
            if (audio) { beginSongRecording (song.itemId, song.name, target); return; }
            const bool written = writeTextAtomically (target, std::string_view (reinterpret_cast<const char*> (bytes.data()), bytes.size()));
            if (! written) emitError ("Could not write " + pathText (target));
            else if (! songExportRunning()) songExport = { SongExport::Phase::saved, song.itemId, song.name, target };
            emitState();
        });
}

void InstrumentHostService::beginSongRecording (const std::string& songId, const std::string& name, const fs::path& target)
{
    // The main output, and where a part leaves by an output of its own. A return's own output is
    // somebody's headphones, not the song.
    const auto& performance = rack->getPerformance();
    std::set<int> pairs { std::max (0, rack->physicalOutputPair (0)) };
    for (const auto& part : performance.parts)
        if (part.destinationBusId.empty() && part.outputPair > 0)
            if (const int pair = rack->physicalOutputPair (part.outputPair); pair > 0) pairs.insert (pair);

    if (! playerRecorder (*player).begin (target, rack->getEngine(), { pairs.begin(), pairs.end() }))
    {
        emitError ("Could not write " + pathText (target));
        return;
    }
    stopArrangementPlayback (true);
    songToStart.clear();
    rack->getEngine().getTransport().stop();
    songExport = { SongExport::Phase::quieting, songId, name, target };
    songExport.sinceMs = cb::counterMs();
    emitState();
}

void InstrumentHostService::endSongRecording (const std::string& problem)
{
    playerRecorder (*player).cancel();
    songExport = {};
    if (! problem.empty()) emitError (problem);
    emitState();
}

// 30 times a second, after the song has moved on.
void InstrumentHostService::tickSongExport()
{
    if (! songExportRunning()) return;
    auto& recorder = playerRecorder (*player);
    const auto& transport = rack->getEngine().getTransport();
    const auto* device = currentAudioDevice();
    if (device == nullptr) return endSongRecording ("The audio device stopped, so the song was not saved.");
    if (recorder.state() == SongRecorder::State::failed)
        return endSongRecording ("The recording broke off, because the audio changed or the disk could not keep up. Nothing was saved.");

    using Phase = SongExport::Phase;
    const auto go = [this] (Phase next) { songExport.phase = next; emitState(); };
    switch (songExport.phase)
    {
        case Phase::quieting:
            // What still rang is not part of the song.
            if (transport.isPlayingOrPending() || (recorder.quietSeconds() < 0.3 && cb::counterMs() - songExport.sinceMs < 5000.0)) return;
            recorder.setLatency (rack->graphLatencySamples());
            recorder.ready();
            songExport.dropouts = device->xruns();
            songExport.phase = Phase::starting;
            playTransport (songExport.songId, true);
            emitState();
            break;

        case Phase::starting:
            recorder.setLatency (rack->graphLatencySamples());   // its own rack may still be coming
            if (recorder.state() == SongRecorder::State::recording) go (Phase::recording);
            else if (! arrangementPlaying && songToStart.empty() && ! pendingSetlistRecall.active) endSongRecording ("");
            break;

        case Phase::recording:
            if (arrangementPlaying) return;
            recorder.ringOut();
            go (Phase::ringing);
            break;

        case Phase::ringing:
            if (transport.isPlayingOrPending() || recorder.state() == SongRecorder::State::done)
            {
                const auto missed = std::max (0, (int) (device->xruns() - songExport.dropouts));
                if (! recorder.finish()) return endSongRecording ("Could not write " + pathText (songExport.file));
                songExport.dropouts = missed;
                go (Phase::saved);
            }
            break;

        default: break;
    }
}

bool InstrumentHostService::songExportRunning() const
{
    return songExport.phase != SongExport::Phase::none && songExport.phase != SongExport::Phase::saved;
}

cv::Value InstrumentHostService::songExportPayload() const
{
    static constexpr const char* phases[] { "", "waiting", "waiting", "recording", "ringing", "saved" };
    return cv::Value (cv::Object { { "phase", cv::Value (phases[(std::size_t) songExport.phase]) }, { "songId", cv::Value (songExport.songId) },
        { "name", cv::Value (songExport.name) }, { "file", cv::Value (pathText (songExport.file)) },
        { "dropouts", cv::Value (songExport.phase == SongExport::Phase::saved ? (double) songExport.dropouts : 0.0) } });
}

bool InstrumentHostService::handleExportCommands (const std::string& cmd, const cv::Value& payload)
{
    if (cmd == "exportSong")
    {
        if (! requireFeature (cl::Feature::scenesAndSetlists)) return true;
        const auto what = textOf (prop (payload, "as"));
        if (what == "wav" || what == "midi" || what == "markers") exportSong (textOf (prop (payload, "itemId")), what);
        return true;
    }
    if (cmd == "closeSongExport")
    {
        // Stops a recording and throws it away; or puts "saved" out of sight.
        if (songExportRunning()) stopTransport();
        else { songExport = {}; emitState(); }
        return true;
    }
    return false;
}

} // namespace conspire::host
