#pragma once
//
// HostServiceInternal.h — the helpers InstrumentHostService.cpp kept in anonymous namespaces and
// that more than one of the HostService_<n>.cpp files calls, now that the .cpp is eight files.
// Declared here, defined where PORTING.md says (the range whose lines they were); every
// HostService_<n>.cpp includes this after HostService.h. A helper only one file calls stays in
// that file, in an anonymous namespace, as it was.

#include "HostService.h"

#include <cb/ProcessLock.h>
#include <cp/CompiledPattern.h>

#include <functional>
#include <mutex>
#include <utility>
#include <vector>

namespace conspire::perf { struct ArpSettings; struct NoteModuleSettings; }

namespace conspire::host
{

// -- defined in HostService_1.cpp (old lines 41–749) ------------------------------------------

/** The in-process half of the hardware claim's lock (old lines 43–47; ported here whole). */
inline std::mutex& hardwareClaimMutex()
{
    static std::mutex mutex;
    return mutex;
}

/** Runs `callback` while holding the machine-wide lock on the hardware claim file: one keyboard
    has one owner, whichever HoSTage asks (old lines 49–64; ported here whole). */
template <typename Callback>
bool withHardwareClaimLock (const fs::path& file, Callback&& callback)
{
    const std::scoped_lock inProcessGuard (hardwareClaimMutex());
    auto path = pathText (file);
   #if defined (_WIN32)
    path = txt::toLowerCase (path);
   #endif
    // Ported: the lock's name was the old framework's 64-bit hash of the path; FNV-1a now.
    std::uint64_t hash = 14695981039346656037ull;
    for (const auto c : path) { hash ^= static_cast<std::uint8_t> (c); hash *= 1099511628211ull; }
    cb::ProcessLock lock ("HoSTageHardwareSurface-" + txt::toHexString (static_cast<long long> (hash)));
    if (! lock.enter (500))
        return false;
    callback();
    return true;
}

void removeUnusedClipPattern (Performance& rig, const std::string& id);
void stripShow (Performance& rack);                               // HostService_9.cpp: leaves the rack
bool makeFolder (const fs::path& folder);                         // HostService_8.cpp
std::vector<fs::path> filesWithExtension (const fs::path& folder, const std::string& extension);
std::int64_t modifiedMs (const fs::path& file);
void carryShow (const Performance& from, Performance& to);        // and this puts the songs over another one
std::map<std::string, std::string> matchRacks (const Performance& from, const Performance& to, const std::string& carried);
std::string withIds (std::string text, const std::map<std::string, std::string>& ids);
bool prewarmWorkerEditorIfIdle (cr::Processor* processor, int quietMs);
void stripHistoryRuntime (cv::Value& value);
void applyArpFields (perf::ArpSettings& arp, const cv::Value& payload, const cv::Object& fields);
void applyMidiFxFields (perf::MidiFxSettings& fx, const cv::Value& payload, const cv::Object& fields);
void applyNoteModuleFields (perf::NoteModuleSettings& mod, const cv::Value& payload, const cv::Object& fields);
std::string hardwarePatchTarget (const RackPart& part);
std::string hardwareInstrumentName (const RackPart& part);
const cv::Value& sequenceDefinition (const cv::Value& step);

// -- defined in HostService_5.cpp (old line 16981) ---------------------------------------------

/** The audition phrase as (interval above the root, start in ms) pairs. */
std::vector<std::pair<int, double>> auditionPhraseNotes (const PresetAuditionSettings& settings);

// == Additions by the eight range ports: each under its own marker ==

// -- range 1 additions --
// (the player's helpers are under range 4)
/** A buffer of messages as the rack's event list (what rack->sendPartMidi and friends take). */
cr::MidiEvents midiEventsOf (const cm::MidiBuffer& buffer);

// -- range 2 additions --
// (none yet: range 2)

// -- range 3 additions --
// (none yet: range 3)

// -- range 4 additions --
// The player (ported: the old framework's player): a ca::AudioCallback that runs the rack's
// graph with the MIDI collected for it. Defined in HostService_4.cpp. The constructor makes the
// service's `player` with makeRackPlayer(); what fed the old player's MIDI collector feeds
// playerMidiCollector (*player). setPlayerGraph is the old setProcessor.
class MidiMessageCollector;
std::unique_ptr<ca::AudioCallback> makeRackPlayer();
void setPlayerGraph (ca::AudioCallback& player, cr::Graph* graph);
MidiMessageCollector& playerMidiCollector (ca::AudioCallback& player);
/** The player's DSP load: time spent on a block against its length, smoothed (0 for another player). */
double playerLoad (const ca::AudioCallback& player);
/** Writes down what the player plays, when asked (SongRecorder.h). */
class SongRecorder;
SongRecorder& playerRecorder (ca::AudioCallback& player);

// -- range 5 additions --
// (none yet: range 5)

// -- range 6 additions --
/** What a song's track is to its song: whether it leads, follows, is silent or played by hand. */
perf::SongRole songRoleOf (const Performance& performance, const std::string& trackId);
/** Lanes that follow a part take its key and its zone. */
void followPartKeys (perf::CompiledSong& song, const Performance& performance);

// -- range 7 additions --
/** A section that rises: how loud its patterns are, this many bars in. False when it has no such thing. */
bool setSectionEnergy (const perf::CompiledSong& song, const Performance& performance, const perf::ArrangementItem& section,
                       double bars, const std::function<bool (const std::string& patternId)>& byHand = {});

// -- range 8 additions --
// (none yet: range 8)

} // namespace conspire::host
