//
// HostService_8.cpp — InstrumentHostService, range 8 of 8 (old InstrumentHostService.cpp lines
// 26791–30238): the surface transport, clips and lanes, the scripting surface, the restore report,
// safe mode, the platform report, hosting incidents, the support bundle, hardware surface
// ownership, exposed macros, scenes by index, master level, latency, offline render, players and
// product builds, the creator licence, legacy data, shows and gigs, reliability, MIDI health,
// the licence, performance save and revisions, and scan paths.

#include "HostServiceAll.h"

#include <cl/Entitlements.h>
#include <cl/LicenceStore.h>

#include <array>
#include <chrono>
#include <cstring>
#include <fstream>
#include <future>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#elif defined (__APPLE__)
 #include <sys/sysctl.h>
 #include <sys/types.h>
#endif

namespace conspire::host
{

// -- range 8's own small helpers (ported: what the old framework gave these functions) --------

namespace
{
    /** The system's MIDI ports as they are listed now, through one MIDI system opened for listing
        and kept (ported: the old framework's static device lists). Empty when no MIDI system can
        be opened. */
    std::optional<std::vector<cm::LivePort>> listMidiPorts (bool inputs)
    {
        static std::mutex mutex;
        static std::unique_ptr<cm::MidiSystem> system;
        static bool tried = false;
        const std::scoped_lock lock (mutex);
        if (system == nullptr && ! tried)
        {
            tried = true;
            try
            {
                std::string problem;
                system = cm::MidiSystem::native() (cm::MidiSystem::defaultApi(), "HoSTage", {}, problem);
            }
            catch (...) { system.reset(); }
        }
        if (system == nullptr)
            return std::vector<cm::LivePort>();
        try { return inputs ? system->inputs() : system->outputs(); }
        catch (...) { return std::nullopt; }
    }

    /** The same, for the callers that only show the list: a listing that failed reads as empty.
        listMidiPorts tells the two apart (nothing when the listing itself failed), for the caller
        that acts on a port being gone. */
    std::vector<cm::LivePort> systemMidiPorts (bool inputs)
    {
        auto ports = listMidiPorts (inputs);
        return ports ? std::move (*ports) : std::vector<cm::LivePort>();
    }

    /** The names a person reads, as the old device lists' `name` was. */
    std::vector<std::string> systemMidiPortNames (bool inputs)
    {
        std::vector<std::string> names;
        for (const auto& port : systemMidiPorts (inputs))
            names.push_back (port.name.displayName);
        return names;
    }

    /** The machine's model, where the system says (ported: the old framework's device
        description). Empty where it does not. */
    std::string deviceDescription()
    {
       #if defined (_WIN32)
        wchar_t buffer[256] {};
        DWORD size = sizeof (buffer);
        if (RegGetValueW (HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"SystemProductName",
                          RRF_RT_REG_SZ, nullptr, buffer, &size) == ERROR_SUCCESS)
            return pathText (fs::path (buffer));
        return {};
       #elif defined (__APPLE__)
        char model[128] {};
        size_t size = sizeof (model);
        if (sysctlbyname ("hw.model", model, &size, nullptr, 0) == 0)
            return model;
        return {};
       #else
        return txt::trim (loadFileAsString ("/sys/class/dmi/id/product_name"));
       #endif
    }

    /** FNV-1a, 64 bits: what names the process locks here (ported: the old framework's 64-bit
        string hash did, so a lock name differs from the old program's). */
    std::uint64_t fnv1a64 (std::string_view text)
    {
        std::uint64_t hash = 14695981039346656037ull;
        for (const auto c : text) { hash ^= static_cast<std::uint8_t> (c); hash *= 1099511628211ull; }
        return hash;
    }

}

    /** Makes a folder and its parents; true when it is there afterwards (was createDirectory). */
    bool makeFolder (const fs::path& folder)
    {
        std::error_code error;
        fs::create_directories (folder, error);
        return fs::is_directory (folder, error);
    }

    /** The files directly in `folder` whose extension is `extension` (".json"), in any case (was
        findChildFiles with a "*.json" pattern). Not sorted. */
    std::vector<fs::path> filesWithExtension (const fs::path& folder, const std::string& extension)
    {
        std::vector<fs::path> found;
        std::error_code error;
        for (fs::directory_iterator it (folder, error), end; ! error && it != end; it.increment (error))
            if (it->is_regular_file (error) && txt::equalsIgnoreCase (pathText (it->path().extension()), extension))
                found.push_back (it->path());
        return found;
    }

    /** When a file was last written, in ms since 1970; 0 when it cannot be read. */
    std::int64_t modifiedMs (const fs::path& file)
    {
        std::error_code error;
        const auto when = fs::last_write_time (file, error);
        if (error)
            return 0;
        // Through the two clocks' "now" rather than clock_cast, which Apple's libc++ does not
        // have for the file clock: the same instant, to within the time between the two calls.
        const auto system = std::chrono::system_clock::now()
                          + std::chrono::duration_cast<std::chrono::system_clock::duration> (
                                when - fs::file_time_type::clock::now());
        return std::chrono::duration_cast<std::chrono::milliseconds> (system.time_since_epoch()).count();
    }

namespace
{
    /** Whether `item` is somewhere inside `folder` (was isAChildOf). */
    bool isInsideFolder (const fs::path& item, const fs::path& folder)
    {
        std::error_code error;
        const auto child = fs::weakly_canonical (fs::absolute (item, error), error).lexically_normal();
        const auto parent = fs::weakly_canonical (fs::absolute (folder, error), error).lexically_normal();
        auto c = child.begin();
        for (auto p = parent.begin(); p != parent.end(); ++p, ++c)
        {
            if (p->empty() && std::next (p) == parent.end())
                break;   // a trailing separator
            if (c == child.end())
                return false;
           #if defined (_WIN32)
            if (! txt::equalsIgnoreCase (pathText (*p), pathText (*c)))
           #else
            if (*p != *c)
           #endif
                return false;
        }
        return c != child.end();
    }

    /** A name beside `file` that nothing has, for writing before a rename over it. */
    fs::path temporarySibling (const fs::path& file)
    {
        return file.parent_path() / cb::pathFromUtf8 (pathText (file.filename()) + "." + cb::uuidHex() + ".tmp");
    }

    /** A file removed when this goes, unless it was renamed away (was the old temporary file). */
    struct TemporaryFile
    {
        fs::path path;
        explicit TemporaryFile (fs::path p) : path (std::move (p)) {}
        ~TemporaryFile() { std::error_code ignored; fs::remove (path, ignored); }
        TemporaryFile (const TemporaryFile&) = delete;
        TemporaryFile& operator= (const TemporaryFile&) = delete;
        bool overwrite (const fs::path& target)
        {
            std::error_code error;
            fs::rename (path, target, error);
            return ! error;
        }
    };

    /** Copies `from` over `to` through a file beside it, so `to` is never half written. */
    bool copyFileAtomically (const fs::path& from, const fs::path& to)
    {
        TemporaryFile temp (temporarySibling (to));
        std::error_code error;
        if (! fs::copy_file (from, temp.path, fs::copy_options::overwrite_existing, error) || error)
            return false;
        return temp.overwrite (to);
    }

    /** `file` when nothing has its name, else "name (2).ext", "name (3).ext"... beside it (was
        getNonexistentSibling). */
    fs::path nonexistentSibling (const fs::path& file)
    {
        if (! pathExists (file))
            return file;
        const auto stem = pathText (file.stem()), extension = pathText (file.extension());
        for (int n = 2;; ++n)
        {
            const auto candidate = file.parent_path() / cb::pathFromUtf8 (stem + " (" + std::to_string (n) + ")" + extension);
            if (! pathExists (candidate))
                return candidate;
        }
    }

    /** SHA-256 of a file's bytes, as 64 lower-case hex digits; nothing when it cannot be read.
        (ported: the whole file is read at once; the old digest read it in pieces.) */
    std::optional<std::string> fileSha256 (const fs::path& file)
    {
        const auto bytes = cb::readFile (file);
        if (! bytes)
            return std::nullopt;
        return cl::sha256Hex (*bytes);
    }

    /** Reads, mutates and atomically replaces one shared JSON object under process-wide locks.
        Missing files start as an empty object; malformed files are refused and left untouched.
        (ported: the old SharedJsonFile.h, ours on cb::ProcessLock; the lock's name hashes the
        path with FNV-1a now.) */
    bool updateSharedJsonObject (const fs::path& file, const std::function<void (cv::Object&)>& mutation)
    {
        static std::mutex inProcessMutex;
        const std::scoped_lock inProcessGuard (inProcessMutex);

        auto path = pathText (file);
       #if defined (_WIN32)
        path = txt::toLowerCase (path);
       #endif
        cb::ProcessLock lock ("CONspireJson-" + txt::toHexString (static_cast<long long> (fnv1a64 (path))));
        if (! lock.enter (1000))
            return false;

        struct Unlock { cb::ProcessLock& lock; ~Unlock() { lock.exit(); } } unlock { lock };

        cv::Value root;
        if (fileExists (file))
        {
            const auto text = loadFileAsString (file);
            if (text.empty())
                return false;
            try { root = cv::parse (text); }
            catch (const std::exception&) { return false; }
            if (! root.isObject())
                return false;
        }
        else
        {
            root = cv::Value (cv::Object());
        }

        mutation (root.asObject());
        return writeTextAtomically (file, toJson (root));
    }

    // -- the portable show with its media (ported: the old ShowMedia.h, which only this range
    //    used; ours, on the standard library's streams) ---------------------------------------
    namespace showmedia
    {
        // The portable form is a JSON array: the version tag, the ordinary show, then one array
        // per asset containing its metadata and base64 chunks. Fixed chunk sizes let a native
        // importer read a whole evening's audio with bounded working memory.
        constexpr char signature[] = "[\"HoSTage media 1\",\n";
        constexpr int blockSize = 48 * 1024;

        bool write (const fs::path& file, const cv::Value& document, const std::vector<fs::path>& assets)
        {
            const auto manifest = toJson (document);
            if (assets.empty()) return writeTextAtomically (file, manifest);
            if (! makeFolder (file.parent_path())) return false;
            TemporaryFile temp (temporarySibling (file));
            {
                std::ofstream out (temp.path, std::ios::binary | std::ios::trunc);
                const auto text = [&out] (std::string_view string)
                { out.write (string.data(), (std::streamsize) string.size()); return (bool) out; };
                if (! out.is_open() || ! text (signature) || ! text (manifest) || ! text (",\n")) return false;
                std::vector<char> data ((size_t) blockSize);
                for (size_t a = 0; a < assets.size(); ++a)
                {
                    const auto& asset = assets[a];
                    std::error_code error;
                    const auto size = (std::int64_t) fs::file_size (asset, error);
                    std::ifstream input (asset, std::ios::binary);
                    const auto hash = fileSha256 (asset);
                    if (error || ! input.is_open() || size <= 0 || ! hash) return false;
                    cv::Object info;
                    info.set ("asset", pathText (asset.filename()));
                    info.set ("bytes", size);
                    info.set ("sha256", *hash);
                    if (! text ("[" + toJson (cv::Value (std::move (info))) + ",\n")) return false;
                    for (std::int64_t left = size; left > 0;)
                    {
                        const int count = (int) std::min<std::int64_t> (left, blockSize);
                        if (! input.read (data.data(), count) || ! text ("\"")
                            || ! text (cb::toBase64 (std::string_view (data.data(), (size_t) count)))) return false;
                        left -= count;
                        if (! text (left ? "\",\n" : "\"\n")) return false;
                    }
                    if (! text (a + 1 == assets.size() ? "]]\n" : "],\n")) return false;
                }
                out.flush();
                if (! out) return false;
            }
            return temp.overwrite (file);
        }

        bool hasSignature (std::istream& stream)
        {
            std::array<char, sizeof (signature) - 1> prefix {};
            return (bool) stream.read (prefix.data(), (std::streamsize) prefix.size())
                && std::memcmp (prefix.data(), signature, prefix.size()) == 0;
        }

        /** A line without its end (\n, and a \r before it), as the old stream's readNextLine. */
        std::string readNextLine (std::istream& stream)
        {
            std::string line;
            std::getline (stream, line);
            if (! line.empty() && line.back() == '\r') line.pop_back();
            return line;
        }

        // The caller consumed the signature. Only names from the validated show are resolved.
        // Every asset is staged and verified before any new media is made visible.
        cb::Result read (std::istream& stream, const fs::path& directory, std::string& manifest)
        {
            const auto invalid = cb::Result::fail ("The show's backing media is incomplete or damaged.");
            auto line = readNextLine (stream);
            if (! txt::endsWith (line, ',')) return invalid;
            manifest = txt::dropLastCharacters (line, 1);
            const auto document = fromJson (manifest);
            StringList wanted;
            Performance rack;
            if (textOf (prop (document, "format")) != show::formatName || intOf (prop (document, "version")) > show::formatVersion
                || ! Performance::fromVar (prop (document, "rack"), rack) || ! show::backingAssets (document, wanted) || wanted.empty())
                return invalid;
            if (! makeFolder (directory)) return cb::Result::fail ("Could not create the backing files folder.");
            std::vector<std::pair<std::unique_ptr<TemporaryFile>, fs::path>> pending;
            while (! wanted.empty())
            {
                line = readNextLine (stream);
                if (! txt::startsWith (line, '[') || ! txt::endsWith (line, ',')) return invalid;
                const auto info = fromJson (txt::substring (line, 1, (long long) line.size() - 1));
                const auto id = textOf (prop (info, "asset"));
                if (! txt::contains (wanted, id)) return invalid;
                txt::removeString (wanted, id);
                const auto target = directory / cb::pathFromUtf8 (id);
                auto temp = std::make_unique<TemporaryFile> (temporarySibling (target));
                const std::int64_t size = int64Of (prop (info, "bytes"));
                if (size <= 0) return invalid;
                {
                    std::ofstream out (temp->path, std::ios::binary | std::ios::trunc);
                    if (! out.is_open()) return cb::Result::fail ("Could not stage a backing file.");
                    for (auto left = size; left > 0;)
                    {
                        const int count = (int) std::min<std::int64_t> (left, blockSize);
                        left -= count;
                        const int chars = 4 * ((count + 2) / 3);
                        std::string encoded ((size_t) chars, '\0');
                        if (stream.get() != '"' || ! stream.read (encoded.data(), chars)
                            || stream.get() != '"' || (left && stream.get() != ',') || stream.get() != '\n')
                            return invalid;
                        const auto bytes = cb::fromBase64 (encoded);
                        if (! bytes || bytes->size() != (size_t) count
                            || ! out.write (bytes->data(), (std::streamsize) bytes->size()))
                            return invalid;
                    }
                    out.flush();
                    if (! out) return invalid;
                }
                if (readNextLine (stream) != (wanted.empty() ? "]]" : "],")) return invalid;
                if (fileSha256 (temp->path).value_or (std::string()) != textOf (prop (info, "sha256"))) return invalid;
                pending.emplace_back (std::move (temp), target);
            }
            if (stream.peek() != std::char_traits<char>::eof()) return invalid;
            cb::ProcessLock shared ("HoSTageBackingMedia-" + txt::toHexString (static_cast<long long> (fnv1a64 (pathText (directory)))));
            if (! shared.enter (-1)) return cb::Result::fail ("Could not open the backing media library.");
            struct Unlock { cb::ProcessLock& lock; ~Unlock() { lock.exit(); } } unlock { shared };
            for (const auto& [temp, target] : pending)
            {
                if (pathExists (target) && (! fileExists (target)
                                            || cb::readFile (target) != cb::readFile (temp->path)))
                    return cb::Result::fail ("A different backing file already uses this identifier.");
            }
            std::vector<fs::path> created;
            for (auto& [temp, target] : pending)
            {
                if (fileExists (target)) continue;
                if (! temp->overwrite (target))
                {
                    for (const auto& file : created) { std::error_code ignored; fs::remove (file, ignored); }
                    return cb::Result::fail ("Could not save a backing file.");
                }
                created.push_back (target);
            }
            return cb::Result::ok();
        }
    } // namespace showmedia
} // namespace


InstrumentHostService::SurfaceTransport InstrumentHostService::surfaceTransport() const
{
    const auto& transport = rack->getEngine().getTransport();

    SurfaceTransport view;
    view.playing = transport.isPlayingOrPending();
    view.tempo = transport.getTempo();
    double fraction = 0.0;
    shownPosition (view.bar, view.beat, fraction);
    view.beatsPerBar = transport.getTimeSignatureNumerator();
    view.externalClock = transport.isExternalClockEnabled();
    view.clockLost = transport.hasLostExternalClock();

    const auto& performance = rack->getPerformance();
    if (isPositiveAndBelow (performance.setlist.currentIndex, performance.setlist.items.size()))
        view.song = performance.setlist.items[performance.setlist.currentIndex].name;
    if (const auto* scene = performance.findScene (currentSceneId))
        view.scene = scene->name;
    return view;
}

std::vector<InstrumentHostService::SurfaceClip> InstrumentHostService::surfaceClips() const
{
    std::vector<SurfaceClip> views;
    const auto& performance = rack->getPerformance();
    const auto& engine = rack->getEngine();

    for (int i = 0; i < (int) performance.clips.size(); ++i)
    {
        const auto& clip = performance.clips[(size_t) i];
        views.push_back ({ clip.clipId, clip.name, engine.isClipActive (i), engine.isClipPending (i),
                     engine.clipPhase (i) });
    }

    return views;
}

std::vector<std::string> InstrumentHostService::surfaceSceneNames() const
{
    std::vector<std::string> names;
    for (const auto& scene : rack->getPerformance().scenes)
        names.push_back (scene.name);
    return names;
}

bool InstrumentHostService::surfaceClipPad (int padIndex)
{
    const auto& performance = rack->getPerformance();
    if (! isPositiveAndBelow (padIndex, performance.clips.size()))
        return false;

    // The pad is a toggle, and it goes through the same quantized launch the UI uses — the
    // driver decides nothing about timing, and the clip's own quantization governs its stop
    // exactly as it governs its start.
    const auto stopping = rack->getEngine().isClipActive (padIndex);
    if (stopping)
        rack->getEngine().stopClip (padIndex, performance.clips[padIndex].launchQuantize);
    else
        rack->getEngine().launchClip (padIndex);

    if (! handlingCommand)
    {
        cv::Object action;
        action.set ("cmd", stopping ? "stopClip" : "launchClip");
        action.set ("clipId", performance.clips[padIndex].clipId);
        recordPerformanceAction (cv::Value (std::move (action)));
    }

    return true;
}

bool InstrumentHostService::surfaceScenePad (int padIndex)
{
    const auto& scenes = rack->getPerformance().scenes;
    if (! isPositiveAndBelow (padIndex, scenes.size()))
        return false;

    const auto sceneId = scenes[padIndex].sceneId;
    const auto launched = launchScene (sceneId);
    if (launched && ! handlingCommand)
    {
        cv::Object action;
        action.set ("cmd", "launchScene");
        action.set ("sceneId", sceneId);
        recordPerformanceAction (cv::Value (std::move (action)));
    }
    return launched;
}

perf::Lane* InstrumentHostService::surfaceLane()
{
    auto& performance = const_cast<Performance&> (rack->getPerformance());

    auto* pattern = ! surfacePatternId.empty() ? performance.findPattern (surfacePatternId)
                                                  : (performance.patterns.empty()
                                                       ? nullptr
                                                       : &performance.patterns[0]);
    if (pattern == nullptr)
        return nullptr;

    if (! surfaceLaneId.empty())
        if (auto* lane = pattern->findLane (surfaceLaneId))
            return lane;

    return pattern->lanes.empty() ? nullptr : &pattern->lanes[0];
}

bool InstrumentHostService::setSurfaceLane (const std::string& patternId, const std::string& laneId)
{
    const auto& performance = rack->getPerformance();
    const auto* pattern = performance.findPattern (patternId);
    if (pattern == nullptr || pattern->findLane (laneId) == nullptr)
        return false;

    surfacePatternId = patternId;
    surfaceLaneId = laneId;
    return true;
}

bool InstrumentHostService::surfaceStepPad (int padIndex)
{
    auto* lane = surfaceLane();
    auto* step = lane != nullptr ? lane->findStep (padIndex) : nullptr;
    if (step == nullptr)
        return false;

    step->active = ! step->active;
    if (step->active && lane->type == perf::LaneType::note && step->note == 0)
        step->note = 60;

    if (! handlingCommand)
    {
        cv::Object action;
        action.set ("cmd", "surfaceStepPad");
        action.set ("padIndex", padIndex);
        recordPerformanceAction (cv::Value (std::move (action)));
    }

    recompilePerformance();
    savePerformance();
    emitState();
    return true;
}

bool InstrumentHostService::nudgePerformanceEncoder (SurfaceEncoder encoder, int delta)
{
    // Relative movement, like Stage 3's slot nudge: there is no absolute knob position to
    // jump to, which is what keeps a page or Performance change from snapping a value.
    const auto amount = (float) delta / 127.0f;
    if (! handlingCommand)
    {
        cv::Object action;
        action.set ("cmd", "surfacePerformanceEncoder");
        action.set ("encoder", (int) encoder);
        action.set ("delta", delta);
        recordPerformanceAction (cv::Value (std::move (action)));
    }

    if (encoder == SurfaceEncoder::tempo)
    {
        auto& transport = rack->getEngine().getTransport();
        const auto tempo = clampTo (20.0, 300.0, transport.getTempo() + (double) delta);
        transport.setTempo (tempo);
        const_cast<Performance&> (rack->getPerformance()).transport.tempo = tempo;
        // Once, when the knob rests: a turn is dozens of steps, and each save asks every plug-in
        // for its state. The same goes for the app's picture of it (emitStateSoon).
        schedulePerformanceSave();
        emitStateSoon();
        return true;
    }

    if (encoder == SurfaceEncoder::masterLevel)
    {
        // The eighth encoder: the whole rack's level, as a hardware master knob. 0..2 like
        // the mixer's, so a full turn up from unity has somewhere to go.
        // The rack directly: this nudge is already recorded above as itself, and going through
        // setMasterLevel would record it a second time for replay.
        rack->setMasterLevel (clampTo (0.0f, 2.0f, rack->getPerformance().masterLevel + amount));
        schedulePerformanceSave();
        emitStateSoon();
        return true;
    }

    auto* lane = surfaceLane();
    if (lane == nullptr)
        return false;

    auto& performance = const_cast<Performance&> (rack->getPerformance());
    auto* pattern = ! surfacePatternId.empty() ? performance.findPattern (surfacePatternId)
                                                  : &performance.patterns[0];

    switch (encoder)
    {
        case SurfaceEncoder::swing:
            if (pattern != nullptr)
                pattern->swing = clampTo (0.0f, 0.75f, pattern->swing + amount);
            break;

        case SurfaceEncoder::rate:
        {
            // Rate steps through the musically useful divisions rather than every integer.
            static const int rates[] = { 1, 2, 3, 4, 6, 8, 12, 16 };
            int index = 3;
            for (int i = 0; i < (int) std::size (rates); ++i)
                if (rates[i] == lane->stepsPerBeat)
                    index = i;
            index = clampTo (0, (int) std::size (rates) - 1, index + (delta > 0 ? 1 : -1));
            lane->stepsPerBeat = rates[index];
            break;
        }

        case SurfaceEncoder::length:
            lane->stepCount = clampTo (1, 128, lane->stepCount + (delta > 0 ? 1 : -1));
            lane->resizeSteps();
            break;

        case SurfaceEncoder::gate:
        case SurfaceEncoder::probability:
        case SurfaceEncoder::velocity:
            // These are per step, so they move every ACTIVE step of the focused lane
            // together: one encoder, the whole lane, which is what a groove box does.
            for (auto& step : lane->steps)
            {
                if (! step.active)
                    continue;
                if (encoder == SurfaceEncoder::gate)
                    step.gate = clampTo (0.05f, 4.0f, step.gate + amount);
                else if (encoder == SurfaceEncoder::probability)
                    step.probability = clampTo (0, 100, step.probability + delta);
                else
                    step.velocity = clampTo (1, 127, step.velocity + delta);
            }
            break;

        case SurfaceEncoder::tempo:
        case SurfaceEncoder::masterLevel:
            break;   // handled above
    }

    recompilePerformance();
    schedulePerformanceSave();
    emitStateSoon();
    return true;
}

// -- the scripting surface (Stage 6, §18.8.11) ------------------------------------------------

void InstrumentHostService::emitScriptEvent (const std::string& event, const cv::Value& payload) const
{
    if (options.scriptEvent != nullptr)
        options.scriptEvent (event, payload);
}

cv::Value InstrumentHostService::scriptPerformanceState() const
{
    const auto transport = surfaceTransport();

    cv::Object transportObj;
    transportObj.set ("playing", transport.playing);
    transportObj.set ("tempo",   transport.tempo);
    transportObj.set ("bar",     transport.bar);
    transportObj.set ("beat",    transport.beat);

    std::vector<cv::Value> clips;
    for (const auto& clip : surfaceClips())
    {
        cv::Object c;
        c.set ("clipId", clip.clipId);
        c.set ("name",   clip.name);
        c.set ("active", clip.active);
        c.set ("pending", clip.pending);
        clips.push_back (cv::Value (std::move (c)));
    }

    std::vector<cv::Value> scenes;
    for (const auto& scene : rack->getPerformance().scenes)
    {
        cv::Object s;
        s.set ("sceneId", scene.sceneId);
        s.set ("name",    scene.name);
        scenes.push_back (cv::Value (std::move (s)));
    }

    cv::Object root;
    root.set ("transport", cv::Value (std::move (transportObj)));
    root.set ("clips",     clips);
    root.set ("scenes",    scenes);
    root.set ("setlistIndex", rack->getPerformance().setlist.currentIndex);
    return cv::Value (std::move (root));
}

cv::Value InstrumentHostService::runScriptAction (const std::string& action, const cv::Value& payload)
{
    // A closed list. Anything not named here returns nothing at all, so a script cannot probe
    // its way into the rest of the command surface (§18.8.11's "bounded APIs").
    static const char* allowed[] =
    {
        "transport.play", "transport.stop", "transport.continue", "transport.setTempo",
        "clip.launch", "clip.stop", "clip.stopAll",
        "scene.launch",
        "setlist.next", "setlist.previous", "setlist.go",
        "performance.state",
        "panic",
    };

    bool known = false;
    for (const auto* name : allowed)
        known = known || action == name;
    if (! known)
        return {};

    // §20 puts "advanced scripting and package development" in Pro. Reading the performance
    // state is deliberately NOT gated: a script that can only look is how somebody decides
    // whether the tier is worth buying, and §26.3's rule against disabling half the keyboard
    // reads the same way here — the refusal is on acting, not on knowing.
    if (action != "performance.state"
        && ! entitlements().allows (cl::Feature::advancedScripting))
    {
        cv::Object refused;
        refused.set ("ok", false);
        refused.set ("error", cl::featureRefusal (
            cl::Feature::advancedScripting, entitlements().edition));
        return cv::Value (std::move (refused));
    }

    if (action == "performance.state")
        return scriptPerformanceState();

    if (action == "transport.play")        { playTransport ({}, false); }
    else if (action == "transport.stop")   { stopTransport(); }
    else if (action == "transport.continue") { continueTransport(); }
    else if (action == "transport.setTempo")
    {
        const auto tempo = clampTo (20.0, 300.0, doubleOf (propOr (payload, "tempo", 120.0)));
        rack->getEngine().getTransport().setTempo (tempo);
        const_cast<Performance&> (rack->getPerformance()).transport.tempo = tempo;
        savePerformance();
    }
    else if (action == "clip.launch" || action == "clip.stop")
    {
        const auto clipId = textOf (prop (payload, "clipId"));
        const auto index = rack->getPerformance().indexOfClip (clipId);
        const auto* clip = rack->getPerformance().findClip (clipId);
        if (index < 0 || clip == nullptr)
            return {};
        if (action == "clip.launch")
            rack->getEngine().launchClip (index);
        else
            rack->getEngine().stopClip (index, clip->launchQuantize);
    }
    else if (action == "clip.stopAll")
    {
        rack->getEngine().stopAllClips (rack->getPerformance().transport.defaultQuantize);
    }
    else if (action == "scene.launch")
    {
        if (! launchScene (textOf (prop (payload, "sceneId"))))
            return {};
    }
    else if (action == "setlist.next" || action == "setlist.previous" || action == "setlist.go")
    {
        const auto current = rack->getPerformance().setlist.currentIndex;
        const auto index = action == "setlist.go" ? intOf (propOr (payload, "index", 0))
                         : action == "setlist.next" ? current + 1 : current - 1;
        if (! goToSetlistItem (index))
            return {};
    }
    else if (action == "panic")
    {
        rack->panicAll();
    }

    emitState();

    cv::Object ok;
    ok.set ("ok", true);
    return cv::Value (std::move (ok));
}

// -- project portability, recovery and instance arbitration (Stage 7) -------------------------

InstrumentHostService::RestoreReport InstrumentHostService::lastRestoreReport() const
{
    RestoreReport restoreReport;
    const auto& performance = rack->getPerformance();

    for (const auto& part : performance.parts)
    {
        if (part.hardware || part.pluginCeId.empty() || rack->partHasInstrument (part.partId))
            continue;
        txt::addIfNotAlreadyThere (restoreReport.missingInstruments, ! part.pluginName.empty() ? part.pluginName : part.pluginCeId);
    }

    const auto noteMissingEffects = [this, &restoreReport] (const std::vector<EffectSlot>& chain)
    {
        for (const auto& slot : chain)
            if (! slot.pluginCeId.empty() && ! rack->effectHasProcessor (slot.effectId))
                txt::addIfNotAlreadyThere (restoreReport.missingEffects, ! slot.pluginName.empty() ? slot.pluginName : slot.pluginCeId);
    };

    for (const auto& part : performance.parts)
        noteMissingEffects (part.effects);
    noteMissingEffects (performance.masterEffects);
    for (const auto& chain : performance.returns)
        noteMissingEffects (chain.effects);

    if (restoreReport.degraded())
        restoreReport.notes.push_back ("The parts and slots below kept their identity and saved state — "
                                 "install what is missing and reopen to get them back.");

    // Safe startup makes "missing" ambiguous, and the difference is the whole repair: a plug-in
    // that is not installed needs installing, while one this run REFUSED needs a click. Both
    // appear above as unresolved, because that is what the rack sees; only this note can tell
    // them apart, so it names the modules and says which repair applies.
    if (! safeModeRefusals.empty())
    {
        std::vector<std::string> refused;
        for (const auto& [modulePath, reason] : safeModeRefusals)
            txt::addIfNotAlreadyThere (refused, pathText (cb::pathFromUtf8 (modulePath).stem()));

        restoreReport.notes.push_back (
            (refused.size() == 1 ? refused[0] + " was not loaded"
                                 : txt::join (refused, ", ") + " were not loaded")
            + " because safe startup is on. Nothing is missing from this machine — clear the "
              "suspect and reopen the project to load it again.");
    }

    return restoreReport;
}

SafeMode::Level InstrumentHostService::safeModeLevel() const
{
    return safeMode != nullptr ? safeMode->level() : SafeMode::Level::normal;
}

void InstrumentHostService::setSafeModeLevel (SafeMode::Level level)
{
    if (safeMode != nullptr)
        safeMode->setLevel (level);
}

std::vector<SafeMode::Suspect> InstrumentHostService::safeModeSuspects() const
{
    return safeMode != nullptr ? safeMode->suspects() : std::vector<SafeMode::Suspect>();
}

void InstrumentHostService::clearSafeModeSuspect (const std::string& modulePath)
{
    if (safeMode != nullptr)
        safeMode->clearSuspect (modulePath);

    // The refusal record is about this run and stays until a restore actually retries the
    // module. Dropping it here would report a repair that has not happened yet.
}

void InstrumentHostService::clearAllSafeModeSuspects()
{
    if (safeMode != nullptr)
        safeMode->clearAllSuspects();
}

std::string InstrumentHostService::safeModeRefusal (const std::string& modulePath) const
{
    return safeMode != nullptr ? safeMode->reasonFor (modulePath) : std::string();
}

PlatformReport InstrumentHostService::platformReport() const
{
    // A Surface edit also publishes product state. Keep disk and MIDI diagnostics off that hot path.
    const auto now = cb::counterMs();
    if (cachedPlatformReport.rows.empty() || now >= nextPlatformProbeMs)
    {
        cachedPlatformReport = checkPlatformSupport (options.dataDirectory);
        nextPlatformProbeMs = now + 30000.0;
    }
    auto report = cachedPlatformReport;
   #if defined (_WIN32)
    report.rows.push_back ({ "windows-readiness", "Pre-gig computer check", false, ! checkingWindowsReadiness, {} });
    appendAll (report.rows, windowsReadiness);
   #endif
    return report;
}

std::vector<ActiveHostingMarker::Incident> InstrumentHostService::activeHostingIncidents() const
{
    return activeMarker != nullptr ? activeMarker->incidents()
                                   : std::vector<ActiveHostingMarker::Incident>();
}

cv::Value InstrumentHostService::packageIdentity() const
{
    // Which product, and which revision of it, wrote this state. A project that travels to
    // another machine can then say "this was made by X 1.2" rather than failing mutely.
    cv::Object identity;
    identity.set ("packageId",      textOf (prop (hostProject, "appId")));
    identity.set ("packageName",    textOf (prop (hostProject, "productName")));
    identity.set ("packageVersion", textOf (prop (hostProject, "version")));
    identity.set ("schemaVersion",  Performance::currentSchemaVersion);
    return cv::Value (std::move (identity));
}

SupportBundleContents InstrumentHostService::supportBundleContents() const
{
    SupportBundleContents contents;

    // The generated product's own identity, not CONspire's — a bundle from somebody's shipped
    // instrument has to say which instrument it came from.
    contents.productName    = textOf (prop (hostProject, "productName"));
    contents.productVersion = textOf (prop (hostProject, "version"));
    contents.buildStamp     = textOf (prop (hostProject, "appId"));

    // ported: the system's name and the machine's model, as the old framework's system stats gave
    // them (platformReport's name; deviceDescription, below).
    contents.osDescription = platformReport().platformName + " (" + deviceDescription() + ")";
    contents.architecture  = PluginCatalog::hostArchitecture();

    // ported: the open device is ca's now (audioDevice), and the devices seen are its system's.
    if (audioDevice != nullptr)
    {
        const auto& setup = audioDevice->setup();
        const auto info = audioDevice->info();
        contents.audioDevices.push_back ("open: " + (! setup.outputName.empty() ? setup.outputName : setup.inputName)
                                     + " @ " + std::to_string (roundToInt (info.sampleRate)) + " Hz, "
                                     + std::to_string (info.bufferSize) + " frames");
    }

    if (deviceManager != nullptr)
        for (const auto& device : deviceManager->devices())
            txt::addIfNotAlreadyThere (contents.audioDevices, "seen: " + device.name);

    for (const auto& name : systemMidiPortNames (true))
        contents.midiInputs.push_back (name);
    for (const auto& name : systemMidiPortNames (false))
        contents.midiOutputs.push_back (name);

    // Surfaces by profile. The conformance verdict travels with them, because a registry entry
    // is not a claim that the controller works and a bundle implying otherwise would mislead
    // whoever reads it.
    const auto& registry = ctrl49::SurfaceProfileRegistry::instance();
    for (const auto& id : registry.profileIds())
        if (const auto* profile = registry.find (id))
            contents.hardwareSurfaces.push_back (profile->displayName + " (" + profile->vendor + ")");

    const auto conformance = registry.runConformance();
    for (const auto& line : conformance)
        contents.hardwareSurfaces.push_back ("conformance: " + line);
    if (conformance.empty() && ! contents.hardwareSurfaces.empty())
        contents.hardwareSurfaces.push_back ("conformance: every registered profile passed its checks.");

    // These are fixed, internally-owned paths rather than a directory sweep. A similarly named
    // file anywhere else in the product directory is not included.
    for (const auto& log : LiveWorkerDiagnostics::supportFiles (options.dataDirectory))
        contents.logFiles.push_back (log);

    // Fixed ring slots only: a file merely placed in crash-dumps with a .dmp suffix is not
    // support-bundled, and even these owned files require an explicit export opt-in.
    for (const auto& dump : plugin_worker::PluginWorkerCrashDumps::supportFiles (
             options.dataDirectory))
        contents.crashDumpFiles.push_back (dump);
    for (const auto& metadata : plugin_worker::PluginWorkerCrashDumps::supportMetadataFiles (
             options.dataDirectory))
        contents.crashDumpMetadataFiles.push_back (metadata);

    return contents;
}

std::vector<SupportBundle::Entry>
InstrumentHostService::previewSupportBundle (const SupportBundleOptions& bundleOptions) const
{
    return SupportBundle (options.dataDirectory, supportBundleContents()).preview (bundleOptions);
}

std::string InstrumentHostService::writeSupportBundle (const fs::path& destination,
                                                        const SupportBundleOptions& bundleOptions) const
{
    return SupportBundle (options.dataDirectory, supportBundleContents())
             .writeTo (destination, bundleOptions);
}

bool InstrumentHostService::ownsHardwareSurface() const
{
    return holdsHardwareSurface
            && cb::nowMs() - lastHardwareHeartbeatConfirmed
                 < hardwareSendFenceMs;
}

/** Whether a claim stamped `stamp` is someone's, judged at `now`.

    Stale after the claim timeout: an instance that crashed must not hold the surface forever.
    A stamp AHEAD of `now` is still live, up to a whole timeout ahead: a racing claimer can read
    the clock a moment before the winner does, and a wall clock stepped back a little by NTP looks
    the same. Treating any future stamp as garbage let a second instance take a live claim
    (InstrumentHostServiceTests). Further ahead than that is a corrupt or forged file, and is
    nobody's. */
static bool hardwareClaimIsLive (std::int64_t stamp, std::int64_t now, std::int64_t timeoutMs)
{
    const auto age = now - stamp;
    return age <= timeoutMs && age >= -timeoutMs;
}

std::string InstrumentHostService::hardwareSurfaceOwner() const
{
    if (ownsHardwareSurface())
        return "this instance";

    const auto stored = fromJson (loadFileAsString (hardwareOwnerFile()));
    const auto owner = textOf (prop (stored, "instanceId"));
    if (owner.empty())
        return "nobody";

    const auto stamp = int64Of (prop (stored, "heartbeat"));
    return hardwareClaimIsLive (stamp, cb::nowMs(), hardwareClaimTimeoutMs)
               ? "another instance" : "nobody";
}

bool InstrumentHostService::claimHardwareSurface()
{
    if (ownsHardwareSurface())
        return true;

    bool acquired = false;
    std::int64_t now = 0;
    {
        std::error_code ignored;
        fs::create_directories (hardwareClaimDirectory(), ignored);
    }
    if (! withHardwareClaimLock (hardwareOwnerFile(), [&]
        {
            // The clock is read under the lock, so claims are ordered: one read before waiting
            // would be older than a heartbeat the winner wrote meanwhile.
            now = cb::nowMs();
            const auto stored = fromJson (loadFileAsString (hardwareOwnerFile()));
            const auto owner = textOf (prop (stored, "instanceId"));
            const auto stamp = int64Of (prop (stored, "heartbeat"));
            if (! owner.empty() && owner != instanceId
                 && hardwareClaimIsLive (stamp, now, hardwareClaimTimeoutMs))
                return;

            cv::Object claim;
            claim.set ("instanceId", instanceId);
            claim.set ("heartbeat", now);
            acquired = writeTextAtomically (hardwareOwnerFile(),
                                             toJson (cv::Value (std::move (claim))));
        }))
        return false;

    if (! acquired)
        return false;
    lastHardwareHeartbeat = now;
    lastHardwareHeartbeatConfirmed = now;
    holdsHardwareSurface = true;
    return true;
}

void InstrumentHostService::releaseHardwareSurface()
{
    if (! holdsHardwareSurface)
        return;

    holdsHardwareSurface = false;

    // Only clear the file if it is still OURS: an instance that took over in the meantime
    // must not have its claim deleted by the one it replaced.
    withHardwareClaimLock (hardwareOwnerFile(), [&]
    {
        const auto stored = fromJson (loadFileAsString (hardwareOwnerFile()));
        if (textOf (prop (stored, "instanceId")) == instanceId)
        {
            std::error_code ignored;
            fs::remove (hardwareOwnerFile(), ignored);
        }
    });
}

// -- the generated product's DAW surface (Stage 7) --------------------------------------------

float InstrumentHostService::exposedMacroValue (int index) const
{
    const auto& macros = rack->getPerformance().macros;
    if (! isPositiveAndBelow (index, macros.size()))
        return 0.0f;
    const auto& macro = macros[index];
    for (const auto& route : rack->getPerformance().modulationRoutes)
        if (route.targetId == macro.macroId && route.parameterId == "@macro")
            return route.baseValue;
    return macro.value;
}

bool InstrumentHostService::setExposedMacroValue (int index, float value)
{
    const auto& macros = rack->getPerformance().macros;
    if (! isPositiveAndBelow (index, macros.size()))
        return false;   // the parameter exists, the macro does not: accepted, does nothing

    auto* macro = rack->findMutableMacro (macros[index].macroId);
    if (macro == nullptr)
        return false;

    const auto normalized = clampTo (0.0f, 1.0f, value);
    writeTargetBaseValue (macro->macroId, "@macro", normalized);
    if (! handlingCommand)
    {
        cv::Object action;
        action.set ("cmd", "setMacroValue");
        action.set ("macroId", macro->macroId);
        action.set ("value", normalized);
        recordPerformanceAction (cv::Value (std::move (action)));
    }
    return true;
}

std::string InstrumentHostService::exposedMacroName (int index) const
{
    const auto& macros = rack->getPerformance().macros;
    // The NAME is stable too: "Macro 3" is parameter 3 forever, and the rack's own name for
    // it rides along only as a suffix a host may or may not show.
    const auto base = "Macro " + std::to_string (index + 1);
    if (! isPositiveAndBelow (index, macros.size()))
        return base;

    const auto& name = macros[index].name;
    return name.empty() ? base : base + " — " + name;
}

int InstrumentHostService::sceneCount() const
{
    return (int) rack->getPerformance().scenes.size();
}

std::string InstrumentHostService::sceneNameAt (int index) const
{
    const auto& scenes = rack->getPerformance().scenes;
    return isPositiveAndBelow (index, scenes.size()) ? scenes[index].name
                                                            : std::string();
}

int InstrumentHostService::selectedSceneIndex() const
{
    return lastSelectedScene;
}

bool InstrumentHostService::selectSceneByIndex (int index)
{
    const auto& scenes = rack->getPerformance().scenes;
    if (! isPositiveAndBelow (index, scenes.size()))
    {
        lastSelectedScene = -1;
        return false;
    }

    lastSelectedScene = index;
    const auto sceneId = scenes[index].sceneId;
    const auto launched = launchScene (sceneId);
    if (launched && ! handlingCommand)
    {
        cv::Object action;
        action.set ("cmd", "launchScene");
        action.set ("sceneId", sceneId);
        recordPerformanceAction (cv::Value (std::move (action)));
    }
    return launched;
}

float InstrumentHostService::masterLevel() const
{
    return rack->getPerformance().masterLevel;
}

void InstrumentHostService::setMasterLevel (float level)
{
    rack->setMasterLevel (level);
    if (! handlingCommand)
    {
        cv::Object action;
        action.set ("cmd", "setMasterLevel");
        action.set ("level", rack->getPerformance().masterLevel);
        recordPerformanceAction (cv::Value (std::move (action)));
    }
}

void InstrumentHostService::emitDawValues()
{
    if (! options.emit)
        return;
    cv::Array macros;
    for (const auto& macro : rack->getPerformance().macros)
        macros.push_back (cv::Value (cv::Object { { "macroId", cv::Value (macro.macroId) }, { "value", cv::Value ((double) macro.value) } }));
    options.emit ("instrumentHostDawValues", cv::Value (cv::Object { { "macros", cv::Value (std::move (macros)) },
                                                                    { "masterLevel", cv::Value ((double) masterLevel()) } }));
}

int InstrumentHostService::reportedLatencySamples() const
{
    // The DAW compensates one number for the whole instance, and the graph is the only thing
    // that knows what that number is: it builds the render sequence, it inserts the
    // compensation delays, and it costs what it costs.
    //
    // This used to be a sum walked over the parts and the master chain, which is short
    // whenever a RETURN carries the longest path — a reverb return with a lookahead limiter
    // on it costs its samples even when every part chain is empty. The DAW was then told a
    // number smaller than the truth, which puts the whole instance early against every other
    // track in the project: not a subtle bug, and invisible from inside the app.
    if (const auto measured = rack->graphLatencySamples(); measured > 0)
        return measured;

    // Nothing prepared yet — the editor before an audio device opens, or a fresh instance
    // being asked what it will report. There is no render sequence to measure, so fall back
    // to the sum. It is right whenever no return is the longest path, and it is only ever
    // read for display: the wrapper asks again once the DAW has prepared it.
    int worst = 0;
    for (const auto& part : rack->getPerformance().parts)
        worst = std::max (worst, rack->partLatencySamples (part.partId));
    return worst + rack->masterLatencySamples();
}

double InstrumentHostService::tailLengthSeconds() const
{
    return rack->tailLengthSeconds();
}

int InstrumentHostService::outputPairCount() const
{
    return rack->getPerformance().outputPairs;
}

void InstrumentHostService::setOfflineRender (bool offline)
{
    if (offline == offlineRender)
        return;

    offlineRender = offline;

    // A bounce renders faster than real time and must not push notes at hardware that is not
    // part of it; the ports come back when the render ends.
    for (const auto& part : rack->getPerformance().parts)
    {
        if (! part.hardware)
        {
            openPluginMidi (part.partId, true);   // closed while offline, open again after
            continue;
        }

        if (offline)
            rack->setHardwareMidiSink (part.partId, {});
        else
            openHardwareMidi (part.partId);
    }

    // And every plug-in is waited for, however long it takes over a block.
    const auto& performance = rack->getPerformance();
    const auto tell = [offline] (cr::Processor* processor)
    {
        if (auto* proxy = dynamic_cast<IsolatedPluginProxy*> (processor))
            proxy->setNonRealtime (offline);
    };
    const auto tellAll = [this, &tell] (const std::vector<EffectSlot>& effects)
    {
        for (const auto& slot : effects)
            tell (rack->getEffect (slot.effectId));
    };
    for (const auto& part : performance.parts)
    {
        tell (rack->getInstrument (part.partId));
        tellAll (part.effects);
    }
    for (const auto& bus : performance.buses) tellAll (bus.effects);
    for (const auto& back : performance.returns) tellAll (back.effects);
    tellAll (performance.masterEffects);
}

cv::Value InstrumentHostService::productPayload() const
{
    // Everything Stage 7 added, in one block: what the DAW sees, what this instance owns,
    // whether the platform actually supports us, and the evidence log §18.9.8 asks for.
    const auto& performance = rack->getPerformance();
    const auto& transport = rack->getEngine().getTransport();

    cv::Object daw;
    daw.set ("hostSync",        transport.isHostSyncEnabled());
    daw.set ("followingHost",   transport.hasHostPosition());
    daw.set ("offlineRender",   offlineRender);
    daw.set ("latencySamples",  reportedLatencySamples());
    daw.set ("tailSeconds",     tailLengthSeconds());
    daw.set ("feedbackTarget",feedbackTarget);
    daw.set ("feedbackHz",feedbackHz);
    daw.set ("feedbackNotchHz",rack->feedbackNotch(feedbackTarget));
    daw.set ("talkbackMix",rack->talkbackMix());
    daw.set ("listenStrips", list (rack->listenedStrips()));
    std::vector<cv::Value> outputLevels;
    for (auto level : performance.outputLevels) outputLevels.push_back (level);
    daw.set ("outputLevels", outputLevels);
    std::vector<cv::Value> outputRoutes;
    for (int i=0;i<performance.outputPairs;++i)
    {
        cv::Object route;
        route.set ("name", performance.outputNames[(size_t)i]);
        route.set ("physical",rack->physicalOutputPair(i));
        outputRoutes.push_back (cv::Value (std::move (route)));
    }
    daw.set ("outputRoutes",outputRoutes);
    daw.set ("outputPairs",     performance.outputPairs);
    daw.set ("masterLevel",     performance.masterLevel);

    std::vector<cv::Value> exposed;
    for (int i = 0; i < exposedMacroCount; ++i)
    {
        cv::Object row;
        row.set ("index", i);
        row.set ("name",  exposedMacroName (i));
        row.set ("value", exposedMacroValue (i));
        row.set ("bound", i < (int) performance.macros.size());
        exposed.push_back (cv::Value (std::move (row)));
    }
    daw.set ("exposedMacros", exposed);

    const auto report = lastRestoreReport();
    std::vector<cv::Value> missingInstruments, missingEffects, notes;
    for (const auto& name : report.missingInstruments) missingInstruments.push_back (name);
    for (const auto& name : report.missingEffects)     missingEffects.push_back (name);
    for (const auto& note : report.notes)              notes.push_back (note);

    cv::Object restore;
    restore.set ("degraded",           report.degraded());
    restore.set ("missingInstruments", missingInstruments);
    restore.set ("missingEffects",     missingEffects);
    restore.set ("notes",              notes);

    const auto platform = platformReport();
    std::vector<cv::Value> rows;
    for (const auto& row : platform.rows)
    {
        cv::Object r;
        r.set ("id",          row.id);
        r.set ("description", row.description);
        r.set ("required",    row.required);
        r.set ("present",     row.present);
        r.set ("detail",      row.detail);
        rows.push_back (cv::Value (std::move (r)));
    }

    cv::Object platformObj;
    platformObj.set ("name",      platform.platformName);
    platformObj.set ("supported", platform.supported());
    platformObj.set ("rows",      rows);

    std::vector<cv::Value> incidents;
    for (const auto& incident : activeHostingIncidents())
    {
        cv::Object i;
        i.set ("modulePath", incident.modulePath);
        i.set ("name",       incident.name);
        i.set ("count",      incident.count);
        incidents.push_back (cv::Value (std::move (i)));
    }

    cv::Object hardware;
    hardware.set ("owner",    hardwareSurfaceOwner());
    hardware.set ("owned",    ownsHardwareSurface());

    cv::Object root;
    root.set ("daw",       cv::Value (std::move (daw)));
    root.set ("restore",   cv::Value (std::move (restore)));
    root.set ("platform",  cv::Value (std::move (platformObj)));
    root.set ("hardware",  cv::Value (std::move (hardware)));
    root.set ("activeHostingIncidents", incidents);
    root.set ("surfaceProfiles", [] {
        std::vector<cv::Value> ids;
        for (const auto& id : ctrl49::SurfaceProfileRegistry::instance().profileIds())
            ids.push_back (id);
        return ids;
    }());

    // Where this program keeps its data, and what became of a rig an earlier build kept in the
    // folder every product shared.
    std::vector<cv::Value> legacyFailedNames;
    for (const auto& name : legacyFailed)
        legacyFailedNames.push_back (name);
    cv::Object data;
    data.set ("folder",       pathText (options.dataDirectory));
    data.set ("legacy",       legacyDataState());
    data.set ("legacyFolder", pathText (options.legacyDataDirectory));
    data.set ("legacyFailed", legacyFailedNames);
    root.set ("data", cv::Value (std::move (data)));
    return cv::Value (std::move (root));
}

// -- making players (PlayerCreator.h) ----------------------------------------------------------
// A player is this program's own files with a manifest that says "player", its own identity
// and some shows. The editor makes them; a player is refused before this is reached.

void InstrumentHostService::createPlayer (const cv::Value& payload)
{
    if (playerBusy)
    {
        emitError ("A player is already being made. Wait for it to finish.");
        return;
    }

    player::Request request;
    request.name = txt::trim (textOf (prop (payload, "name")));
    request.appId = txt::toUpperCase (cb::uuid());
    request.standalone = boolOf (propOr (payload, "standalone", true));
    request.vst3 = boolOf (propOr (payload, "vst3", true));
    request.portable = boolOf (propOr (payload, "portable", false));
    if (const auto* shows = arrayOf (prop (payload, "shows")))
        for (const auto& row : *shows)
        {
            const auto file = showFile (textOf (prop (row, "file")),
                                        boolOf (propOr (row, "builtIn", false)));
            if (! file.empty())
            {
                const auto media = collectBackingFiles (fromJson (loadFileAsString (file)), request.backingFiles);
                if (media.failed()) { emitError (media.getErrorMessage()); return; }
                request.shows.push_back (file);
            }
        }

    // Everything that would stop it is said before a folder is asked for.
    if (const auto problems = player::problemsWith (*options.playerTemplate, request, false); ! problems.empty())
    {
        emitError (txt::join (problems, " "));
        return;
    }

    if (const auto destination = textOf (prop (payload, "destination")); ! destination.empty())
    {
        request.destination = cb::pathFromUtf8 (destination);
        startPlayerCreation (std::move (request));
        return;
    }
    if (options.pickFolder == nullptr)
    {
        emitError ("Choosing a folder is not available in this build.");
        return;
    }
    options.pickFolder ("Choose where to put the player",
                        [this, aliveToken = alive, request] (const std::string& folder) mutable
                        {
                            if (! aliveToken->load() || folder.empty())
                                return;
                            request.destination = cb::pathFromUtf8 (folder);
                            startPlayerCreation (std::move (request));
                        });
}

void InstrumentHostService::startPlayerCreation (player::Request request)
{
    // Again here, for the same reason as startProductBuild: two choosers, one copy at a time.
    if (playerBusy)
    {
        emitError ("A player is already being made. Wait for it to finish.");
        return;
    }
    const auto plan = player::plan (*options.playerTemplate, request);
    if (! plan.problems.empty())
    {
        emitError (txt::join (plan.problems, " "));
        return;
    }
    if (playerThread.joinable())
        playerThread.join();

    playerBusy = true;
    lastPlayer = {};
    emitState();
    playerThread = std::thread ([this, plan, name = request.name]
    {
        auto folder = plan.folder;
        const auto result = player::execute (plan, &folder);
        const std::scoped_lock lock (playerResultLock);
        playerResult = { true, result.wasOk(), name, pathText (folder),
                         result.getErrorMessage(), plan.notes };
    });
}

void InstrumentHostService::tickPlayerCreation()
{
    PlayerResult finished;
    {
        const std::scoped_lock lock (playerResultLock);
        if (! playerResult.done)
            return;
        finished = playerResult;
        playerResult = {};
    }
    if (playerThread.joinable())
        playerThread.join();

    playerBusy = false;
    lastPlayer = finished;
    if (! finished.ok)
        emitError ("The player could not be made: " + finished.message);
    else if (options.emit != nullptr)
    {
        cv::Object made;
        made.set ("name", finished.name);
        made.set ("folder", finished.folder);
        options.emit ("instrumentHostPlayerCreated", cv::Value (std::move (made)));
    }
    emitState();
}

cv::Value InstrumentHostService::playersPayload() const
{
    cv::Object root;
    root.set ("standalone", playerHasStandalone);
    root.set ("vst3", playerHasVst3);
    root.set ("canPick", options.pickFolder != nullptr);
    root.set ("busy", playerBusy);
    if (lastPlayer.done)
    {
        std::vector<cv::Value> notes;
        for (const auto& note : lastPlayer.notes)
            notes.push_back (note);
        cv::Object last;
        last.set ("ok", lastPlayer.ok);
        last.set ("name", lastPlayer.name);
        last.set ("folder", lastPlayer.folder);
        last.set ("message", lastPlayer.message);
        last.set ("notes", notes);
        root.set ("last", cv::Value (std::move (last)));
    }
    return cv::Value (std::move (root));
}

// -- building products (ProductBuilder.h) ------------------------------------------------------
// The creator's Build product. The programs are the ones a player is made of; a product gets the
// editor's manifest, the Host Project's identity and the show this editor is running, and an
// installer when Inno Setup is there to make one. Elsewhere than the creator it is refused.

fs::path InstrumentHostService::innoCompiler() const
{
    return ! options.innoCompiler.empty() ? options.innoCompiler : product::findInnoCompiler();
}

cl::LicenceStore& InstrumentHostService::ensureCreatorLicence()
{
    // Its own folder: the data folder's licence.celicence is the Hostage tab's product licence.
    if (creatorLicence == nullptr)
        creatorLicence = std::make_unique<cl::LicenceStore> (options.dataDirectory / ("creator"),
                                                                    options.creatorPublicKey,
                                                                    product::creatorProductId);
    return *creatorLicence;
}

void InstrumentHostService::emitBuildLine (const std::string& line, bool done, bool ok)
{
    if (options.emit == nullptr || (line.empty() && ! done))
        return;
    cv::Object progress;
    progress.set ("line", line);
    progress.set ("done", done);
    if (done)
        progress.set ("ok", ok);
    options.emit ("instrumentHostBuildProgress", cv::Value (std::move (progress)));
}

void InstrumentHostService::buildHostProduct (const cv::Value& payload)
{
    ensureHostProject();
    if (! options.creator)
    {
        emitError ("Products are built in CONspire, the HoSTage creator. This HoSTage makes players "
                   "instead: Shows, Make a player.");
        return;
    }
    if (productBusy)
    {
        emitError ("A product is already being built. Wait for it to finish.");
        return;
    }
    if (creatorLicenceRequired() && ! ensureCreatorLicence().status().verified())
    {
        emitError ("Building a product needs a Creator licence. Install it in the Project utility.");
        return;
    }

    // Everything that would stop it is said before a folder is asked for.
    product::Request request;
    request.project = product::Project::fromVar (hostProject);
    if (const auto problems = product::problemsWith (*options.playerTemplate, request, false); ! problems.empty())
    {
        emitError (txt::join (problems, " "));
        return;
    }

    // The product ships the show this editor is running, sounds and all — not just the rack,
    // whose songs would arrive pointing at a library the product does not have. Stage notes
    // stay out unless the Host Project asks for them, as they always have.
    request.show = options.dataDirectory / ("product-show" + show::extension());
    if (const auto result = writeShow (request.show, request.project.name,
                                      boolOf (propOr (hostProject, "includeStageNotes", false))); result.failed())
    {
        emitError ("Could not prepare the product show: " + result.getErrorMessage());
        return;
    }

    const auto media = collectBackingFiles (fromJson (loadFileAsString (request.show)), request.backingFiles);
    if (media.failed()) { emitError (media.getErrorMessage()); return; }
    if (const auto destination = textOf (prop (payload, "outputDirectory")); ! destination.empty())
    {
        if (! cb::pathFromUtf8 (destination).is_absolute())
        {
            emitError ("Choose a folder to build the product in.");
            return;
        }
        request.destination = cb::pathFromUtf8 (destination);
        startProductBuild (std::move (request));
        return;
    }
    if (options.pickFolder == nullptr)
    {
        emitError ("Choosing a folder is not available in this build.");
        return;
    }
    options.pickFolder ("Choose where to build the product",
                        [this, aliveToken = alive, request] (const std::string& folder) mutable
                        {
                            if (! aliveToken->load() || folder.empty())
                                return;
                            request.destination = cb::pathFromUtf8 (folder);
                            startProductBuild (std::move (request));
                        });
}

void InstrumentHostService::startProductBuild (product::Request request)
{
    // Checked again here: two presses can each open a folder chooser before either build starts,
    // and joining a running build's thread below would freeze the window until Inno Setup ends.
    if (productBusy)
    {
        emitError ("A product is already being built. Wait for it to finish.");
        return;
    }
    const auto plan = product::plan (*options.playerTemplate, request);
    if (! plan.problems.empty())
    {
        emitError (txt::join (plan.problems, " "));
        return;
    }
    if (productThread.joinable())
        productThread.join();

    const auto script = options.installerScript;
    const auto compiler = innoCompiler();
    const auto& project = request.project;

    productBusy = true;
    productStop = false;
    lastProduct = {};
    emitBuildLine ("Building \"" + project.name + "\" " + project.version + " in " + pathText (plan.folder), false, false);
    emitState();

    productThread = std::thread ([this, plan, script, compiler, request]
    {
        auto folder = plan.folder;
        const auto say = [this] (const std::string& line)
        {
            const std::scoped_lock lock (productLock);
            productLines.push_back (line);
        };
        const auto finish = [this, &folder, &request] (bool ok, const std::string& installer, const std::string& message)
        {
            const std::scoped_lock lock (productLock);
            productResult = { true, ok, request.project.name, pathText (folder), installer, message };
        };

        say ("Copying the HoSTage programs, the show and the manifest.");
        if (const auto copied = player::execute (plan, &folder); copied.failed())
            return finish (false, {}, "The product could not be built: " + copied.getErrorMessage());
        say ("Made " + pathText (folder));

        // The folder is the product. The installer is the one part that needs more than CONspire,
        // so its absence is said, not failed: the folder runs, and a build later can add it.
        if (! fileExists (script))
            return finish (true, {}, "Built as a folder, without an installer: this CONspire does not have the "
                                     "installer's script (tools/installer/HostProductTemplate.iss).");
        if (! fileExists (compiler))
            return finish (true, {}, "Built as a folder, without an installer: Inno Setup 6 was not found. "
                                     "Install it (free, from jrsoftware.org) and build again for one.");

        const auto args = product::isccArgs (*options.playerTemplate, request, folder, script);
        const auto setup = folder / (product::setupFileName (request.project));
        say ("$ " + pathText (compiler.filename()) + " " + txt::join (args, " "));
        auto command = args;
        command.insert (command.begin(), pathText (compiler));
        // ported: our own child process (ChildProcess.h). It reads standard output only; Inno
        // Setup's standard error goes to this program's own.
        ChildProcess iscc;
        if (! iscc.start (command, true))
            return finish (false, {}, "Inno Setup could not be started. The product's folder is made, at "
                                      + pathText (folder) + "; the installer is not.");

        // The destructor may end Inno Setup while this thread waits in a read: that is what ends
        // the read. It does so under productLock, through productKill, which refers to `iscc`
        // here on this thread's stack. So this thread takes productKill back, under the lock,
        // before it ends or waits for the process itself, and whichever way it leaves (the guard
        // below, declared after `iscc` so that it runs first): the destructor then never finds a
        // process that is being ended here or is gone.
        {
            const std::scoped_lock lock (productLock);
            productKill = [&iscc] { iscc.kill(); };
        }
        const auto takeBack = [this]
        {
            const std::scoped_lock lock (productLock);
            productKill = nullptr;
        };
        const struct TakenBackOnLeaving
        {
            const decltype (takeBack)& take;
            ~TakenBackOnLeaving() { take(); }
        } takenBackOnLeaving { takeBack };

        std::string pending;
        char buffer[4096];
        for (;;)
        {
            if (productStop)
            {
                takeBack();
                iscc.kill();
                return finish (false, {}, "Stopped before the installer was made.");
            }
            const int n = iscc.readProcessOutput (buffer, (int) sizeof (buffer));
            if (n <= 0)
                break;
            pending.append (buffer, (size_t) n);
            for (int nl; (nl = txt::indexOfChar (pending, '\n')) >= 0; pending = txt::substring (pending, nl + 1))
                if (const auto line = txt::trimEnd (txt::substring (pending, 0, nl)); ! line.empty())
                    say (line);
        }
        takeBack();
        if (productStop)
            return finish (false, {}, "Stopped before the installer was made.");
        if (! txt::trim (pending).empty())
            say (txt::trimEnd (pending));
        iscc.waitForProcessToFinish (60000);

        const auto code = (int) iscc.getExitCode();
        if (code != 0 || ! fileExists (setup))
            return finish (false, {}, "The installer could not be made (Inno Setup's exit code "
                                      + std::to_string (code) + "). The product's folder is made, at "
                                      + pathText (folder) + ".");
        finish (true, pathText (setup), "Built the installer: " + pathText (setup));
    });
}

void InstrumentHostService::tickProductBuild()
{
    std::vector<std::string> lines;
    ProductResult finished;
    {
        const std::scoped_lock lock (productLock);
        lines.swap (productLines);
        if (productResult.done)
        {
            finished = productResult;
            productResult = {};
        }
    }
    for (const auto& line : lines)
        emitBuildLine (line, false, false);
    if (! finished.done)
        return;

    if (productThread.joinable())
        productThread.join();
    productBusy = false;
    lastProduct = finished;
    creatorHasInstaller = fileExists (options.installerScript) && fileExists (innoCompiler());
    emitBuildLine (finished.message, true, finished.ok);
    if (! finished.ok)
        emitError (finished.message);
    else if (options.emit != nullptr)
    {
        cv::Object built;
        built.set ("name", finished.name);
        built.set ("folder", finished.folder);
        built.set ("installer", finished.installer);
        options.emit ("instrumentHostProductBuilt", cv::Value (std::move (built)));
    }
    emitState();
}

cv::Value InstrumentHostService::creatorPayload()
{
    cv::Object root;
    root.set ("available", options.creator);
    if (! options.creator)
        return cv::Value (std::move (root));

    root.set ("standalone", playerHasStandalone);
    root.set ("vst3", playerHasVst3);
    root.set ("helpers", creatorHasHelpers);
    root.set ("installer", creatorHasInstaller);
    root.set ("canPick", options.pickFolder != nullptr);
    root.set ("busy", productBusy);

    cv::Object licenceInfo;
    licenceInfo.set ("required", creatorLicenceRequired());
    if (creatorLicenceRequired())
    {
        auto& store = ensureCreatorLicence();
        const auto status = store.status();
        licenceInfo.set ("licensed", status.verified());
        licenceInfo.set ("licensee", status.verified() ? status.document.licensee : std::string());
        // The store's own sentence for no licence is the product's ("one plug-in can be
        // loaded"), which says nothing about building.
        licenceInfo.set ("detail", fileExists (store.licenceFile()) ? status.detail
                                                                           : std::string ("No Creator licence is installed."));
    }
    root.set ("licence", cv::Value (std::move (licenceInfo)));

    if (lastProduct.done)
    {
        cv::Object last;
        last.set ("ok", lastProduct.ok);
        last.set ("name", lastProduct.name);
        last.set ("folder", lastProduct.folder);
        last.set ("installer", lastProduct.installer);
        last.set ("message", lastProduct.message);
        root.set ("last", cv::Value (std::move (last)));
    }
    return cv::Value (std::move (root));
}

// -- a rig an earlier build kept elsewhere ------------------------------------------------------
// Until each product knew which one it was, every built product kept its data in one shared
// folder (HostageManifest.h). Nothing there says which product a rig belonged to, so a product
// starting in a folder of its own cannot know whether the shared rig is its own (an upgrade) or
// another product's (a first install beside it). It asks instead, once.

namespace
{
    /** What a running program keeps for itself — markers, logs, crash evidence, the keyboard
        claim, staged workers — as opposed to what a person set up. Everything else comes over,
        so data added to the folder later is brought over without anybody remembering to list
        it here. */
    bool isRuntimeState (const fs::path& item)
    {
        static const std::vector<std::string> runtime {
            "products", "hardware-owner.json", "legacy-data.json", "product.json",
            "logs", "crash-dumps", "crash-state", "worker-staging", "audition-jobs",
            "active-hosting-log.json", "safe-mode.json",
        };
        const auto extension = txt::toLowerCase (pathText (item.extension()));
        return txt::indexOfIgnoreCase (runtime, pathText (item.filename())) >= 0
            || extension == ".marker" || extension == ".tmp";
    }
}

bool InstrumentHostService::legacyDataWorthOffering() const
{
    const auto& from = options.legacyDataDirectory;
    if (from.empty() || from == options.dataDirectory || ! folderExists (from))
        return false;
    for (const auto* name : { "session-performance.json", "plugin-catalog.json", "library.db",
                              "library.json", "licence.celicence" })
        if (fileExists (from / name))
            return true;
    return false;
}

void InstrumentHostService::adoptLegacyDataIfAsked()
{
    const auto stored = fromJson (loadFileAsString (legacyDecisionFile()));
    legacyDecision = textOf (prop (stored, "decision"));
    if (const auto* failed = arrayOf (prop (stored, "failed")))
        for (const auto& name : *failed)
            legacyFailed.push_back (textOf (name));

    if (legacyDecision != "adopt")
        return;

    const auto& from = options.legacyDataDirectory;
    std::vector<std::string> failed;
    if (from.empty() || ! folderExists (from))
        failed.push_back (pathText (from));
    else
    {
        std::error_code error;
        fs::create_directories (options.dataDirectory, error);
        std::vector<fs::path> items;
        for (fs::directory_iterator it (from, error), end; ! error && it != end; it.increment (error))
            items.push_back (it->path());
        for (const auto& item : items)
        {
            if (isRuntimeState (item))
                continue;
            const auto to = options.dataDirectory / item.filename();
            // ported: the old framework's copies, on <filesystem>: a folder replaces what is
            // there, a file is written over it.
            std::error_code copyError;
            bool copied = false;
            if (folderExists (item))
            {
                fs::remove_all (to, copyError);
                copied = ! copyError;
                if (copied)
                {
                    fs::copy (item, to, fs::copy_options::recursive, copyError);
                    copied = ! copyError;
                }
            }
            else
            {
                copied = fs::copy_file (item, to, fs::copy_options::overwrite_existing, copyError) && ! copyError;
            }
            if (! copied)
                failed.push_back (pathText (item.filename()));
        }
    }
    writeLegacyDecision ("adopted", failed);
}

void InstrumentHostService::writeLegacyDecision (const std::string& decision,
                                                 const std::vector<std::string>& failed)
{
    std::vector<cv::Value> failedNames;
    for (const auto& name : failed)
        failedNames.push_back (name);
    cv::Object record;
    record.set ("decision", decision);
    record.set ("from", pathText (options.legacyDataDirectory));
    record.set ("failed", failedNames);

    {
        std::error_code ignored;
        fs::create_directories (options.dataDirectory, ignored);
    }
    if (writeTextAtomically (legacyDecisionFile(), toJson (cv::Value (std::move (record)))))
    {
        legacyDecision = decision;
        legacyFailed = failed;
    }
    else
        emitError ("Could not record the choice in " + pathText (legacyDecisionFile()) + ".");
}

std::string InstrumentHostService::legacyDataState() const
{
    if (legacyDecision == "adopted" || legacyDecision == "declined")
        return legacyDecision;
    if (legacyDecision == "adopt")
        return "pending";
    return legacyOffered ? "offered" : "none";
}

// -- shows (HostShow.h) -------------------------------------------------------------------------
// A show is the rig plus everything the rig points at, in one file a player can open. The rig
// itself stays where it always was — the session, saved after every change — so opening a show
// is a restore like any other, and the show's file is written only when somebody saves it or,
// if they chose so, as the rig changes.

fs::path InstrumentHostService::showFile (const std::string& fileName, bool builtIn) const
{
    const auto folder = builtIn ? options.builtInShowsDirectory : userShowsDirectory();
    return folder.empty() || ! show::isShowFileName (fileName) ? fs::path()
                                                                : folder / cb::pathFromUtf8 (fileName);
}

cv::Value InstrumentHostService::buildShow (const std::string& name, bool includeStageNotes,
                                           std::string* captureError, const Performance* captured)
{
    if (captureError != nullptr && historyPendingLoads > 0)
    {
        *captureError = "Wait for the rack's plug-ins to finish loading.";
        return {};
    }
    auto performance = captured ? *captured : rack->captureState (captureError);
    if (captureError != nullptr && ! captureError->empty())
        return {};
    ensureLibrary();
    if (! includeStageNotes)
        show::stripStageNotes (performance);

    // The records the rack points at, and the records those point at: a song's own rack names
    // sounds of its own. Each once, however many songs share it.
    std::vector<std::string> wanted;
    show::collectRecordIds (performance, wanted);
    std::map<std::string, show::PluginNeed> plugins;
    show::collectPlugins (performance, plugins);

    Library carried;
    for (size_t i = 0; i < wanted.size(); ++i)
    {
        const auto* record = library->find (wanted[i]);
        if (record == nullptr)
            continue;   // missing here already; the other side is told the same way

        auto copy = *record;
        copy.versions.clear();   // the current sound travels; its history stays at home
        if (! copy.rackManifestJson.empty())
        {
            Performance nested;
            if (Performance::fromVar (fromJson (copy.rackManifestJson), nested))
            {
                if (! includeStageNotes)
                {
                    show::stripStageNotes (nested);
                    copy.rackManifestJson = toJson (nested.toVar());
                }
                show::collectRecordIds (nested, wanted);   // appended: this loop reaches them
                show::collectPlugins (nested, plugins);
            }
        }
        carried.adoptRecord (std::move (copy));
    }

    std::vector<cv::Value> needs;
    for (const auto& [ceId, need] : plugins)
    {
        cv::Object row;
        row.set ("ceId", need.ceId);
        row.set ("name", need.name);
        row.set ("vendor", need.vendor);
        needs.push_back (cv::Value (std::move (row)));
    }
    cv::Object required;
    required.set ("plugins", needs);

    // The controller the pages are drawn for. Written either way, so that opening a show made
    // for the built-in CTRL49 drawing clears a description another show left behind.
    loadUserSurface();
    cv::Value controller (false);
    if (! userSurfaceName.empty())
    {
        cv::Object described;
        described.set ("name", userSurfaceName);
        described.set ("encoders", userSurfaceCapabilities.encoders);
        described.set ("faders", userSurfaceCapabilities.faders);
        described.set ("pads", userSurfaceCapabilities.pads);
        controller = cv::Value (std::move (described));
    }

    cv::Object root;
    root.set ("format", show::formatName);
    root.set ("version", show::formatVersion);
    root.set ("name", name);
    root.set ("savedAtMs", cb::nowMs());
    root.set ("rack", performance.toVar());
    root.set ("library", carried.toVar());
    root.set ("controller", controller);
    root.set ("stagePages", surfacePagesVar());
    root.set ("requires", cv::Value (std::move (required)));
    return cv::Value (std::move (root));
}

cb::Result InstrumentHostService::writeShow (const fs::path& file, const std::string& name,
                                               bool includeStageNotes)
{
    std::string error;
    const auto document = buildShow (name, includeStageNotes, &error);
    if (! error.empty())
        return cb::Result::fail (error);
    {
        std::error_code folderError;
        fs::create_directories (file.parent_path(), folderError);
        if (folderError)
            return cb::Result::fail ("Could not make the folder " + pathText (file.parent_path()) + ".");
    }
    if (! writeTextAtomically (file, toJson (document)))
        return cb::Result::fail ("Could not write " + pathText (file) + ".");
    return cb::Result::ok();
}

namespace
{
std::string showDigest (const std::string& text)
{
    return cl::sha256Hex (text);
}
}

bool InstrumentHostService::saveCurrentShowAs (const std::string& name, const std::string& fileName,
                                               const Performance* captured)
{
    const auto file = userShowsDirectory() / cb::pathFromUtf8 (fileName);
    std::string problem;
    const auto document = buildShow (name, true, &problem, captured);
    if (problem.empty())
    {
        const auto text = toJson (document);
        static std::mutex localWriters;
        const std::lock_guard lock (localWriters);
        auto path = pathText (file);
       #if defined (_WIN32)
        path = txt::toLowerCase (path);
       #endif
        // ported: the lock's name was the old framework's 64-bit hash of the path; FNV-1a now.
        cb::ProcessLock writers ("HoSTage-show-" + txt::toHexString (static_cast<long long> (fnv1a64 (path))));
        if (! writers.enter (100))
            problem = "Another instance is saving this show.";
        else
        {
            const ScopeGuard unlock { [&] { writers.exit(); } };
            const auto expected = fileName == currentShowFileName && ! currentShowBuiltIn ? showBaseline : std::string();
            const auto actual = fileExists (file) ? showDigest (loadFileAsString (file)) : std::string();
            if (actual != expected)
                problem = "The destination has changed. Reopen the show or save it under a new name.";
            else if (! makeFolder (file.parent_path()) || ! writeTextAtomically (file, text))
                problem = "Could not write " + pathText (file);
            else
                showBaseline = showDigest (text);
        }
    }
    if (! problem.empty())
    {
        if (showSaveError != problem) emitError ("Show was not saved: " + problem);
        showSaveError = problem;
        return false;
    }
    ++showRevision;
    showSaveError.clear();
    showRetries = 0;
    currentShowName = name;
    currentShowFileName = fileName;
    currentShowBuiltIn = false;
    showChanged = false;
    showSaveDueMs = 0;
    saveShowState();
    refreshShowList();
    if (options.emit != nullptr)
    {
        cv::Object saved;
        saved.set ("name", name);
        saved.set ("path", pathText (file));
        options.emit ("instrumentHostShowSaved", cv::Value (std::move (saved)));
    }
    return true;
}

bool InstrumentHostService::openShow (const fs::path& file, const std::string& fileName, bool builtIn)
{
    const auto contents = loadFileAsString (file);
    const auto parsed = fromJson (contents);
    if (textOf (prop (parsed, "format")) != show::formatName)
    {
        emitError ("\"" + pathText (file.filename()) + "\" is not a HoSTage show.");
        return false;
    }
    if (intOf (propOr (parsed, "version", 0)) > show::formatVersion)
    {
        emitError ("\"" + pathText (file.filename()) + "\" was saved by a newer HoSTage. Update this one to open it.");
        return false;
    }
    Performance incoming;
    if (! Performance::fromVar (prop (parsed, "rack"), incoming))
    {
        emitError ("The rig in \"" + pathText (file.filename()) + "\" could not be read.");
        return false;
    }

    // The sounds first, so that what the rig points at is there when it loads. A record this
    // library already holds is the same record. A vendor preset it knows under an id of its own
    // (scanned on this computer from the same file) is pointed at rather than copied, so the
    // show's morphs and pages find the preset this computer can actually load.
    ensureLibrary();
    const auto carried = Library::fromVar (prop (parsed, "library"));
    std::map<std::string, std::string> sameHere;
    for (const auto& record : carried.allRecords())
    {
        if (! record.factory || record.fingerprint.empty() || library->find (record.recordId) != nullptr)
            continue;
        for (const auto& local : library->allRecords())
            if (local.factory && local.sourceType == record.sourceType && local.fingerprint == record.fingerprint)
            {
                sameHere[record.recordId] = local.recordId;
                break;
            }
    }
    bool libraryChanged = false;
    for (const auto& record : carried.allRecords())
    {
        if (sameHere.count (record.recordId) > 0 || library->find (record.recordId) != nullptr)
            continue;
        auto copy = record;
        if (! sameHere.empty() && ! copy.rackManifestJson.empty())
        {
            Performance nested;
            if (Performance::fromVar (fromJson (copy.rackManifestJson), nested))
            {
                show::remapRecordIds (nested, sameHere);
                copy.rackManifestJson = toJson (nested.toVar());
            }
        }
        libraryChanged = library->adoptRecord (std::move (copy)) || libraryChanged;
    }
    if (libraryChanged)
        if (const auto report = libraryStore->write (*library); ! report.ok())
            emitError ("The show's sounds could not be added to the sound library at \""
                       + pathText (libraryFile()) + "\". Songs that load their own rack, "
                       "and morphs, may not work until it opens again.");
    show::remapRecordIds (incoming, sameHere);

    // The controller the pages are drawn for, and which CTRL49 stage pages are on.
    loadUserSurface();
    if (const auto controller = propOr (parsed, "controller", cv::Value (std::string ("absent")));
        controller.isObject())
    {
        userSurfaceName = textOf (prop (controller, "name"));
        userSurfaceCapabilities.encoders = clampTo (0, 64, intOf (propOr (controller, "encoders", 0)));
        userSurfaceCapabilities.faders   = clampTo (0, 64, intOf (propOr (controller, "faders", 0)));
        userSurfaceCapabilities.pads     = clampTo (0, 64, intOf (propOr (controller, "pads", 0)));
        saveUserSurface();
    }
    else if (controller.isBool())
    {
        userSurfaceName = {};
        userSurfaceCapabilities = {};
        saveUserSurface();
    }
    if (const auto pages = prop (parsed, "stagePages"); pages.isObject())
    {
        applySurfacePagesVar (pages);
        saveSurfacePages();
    }

    {
        const ScopedValueSetter<bool> opening (openingShow, true);
        const SessionRecovery::ScopedOperation operation (recovery.get(), "openShow", pathText (file.filename()));
        applyPerformance (std::move (incoming));
        savePerformance();
    }
    editHistory.clear();   // a different show: nothing before it can be undone into it

    // What this computer lacks. The plug-ins never travel, so the show names them, and the
    // player says so at once rather than one song at a time on stage.
    showMissing.clear();
    if (const auto* needs = arrayOf (prop (prop (parsed, "requires"), "plugins")))
    {
        const std::scoped_lock lock (catalogLock);
        for (const auto& need : *needs)
            if (findClass (textOf (prop (need, "ceId"))) == nullptr)
            {
                const auto vendor = textOf (prop (need, "vendor"));
                showMissing.push_back (textOf (prop (need, "name"))
                                 + (! vendor.empty() ? " (" + vendor + ")" : std::string()));
            }
    }

    currentShowName = txt::trim (textOf (prop (parsed, "name")));
    if (currentShowName.empty())
        currentShowName = pathText (file.stem());
    currentShowFileName = fileName;
    ++showRevision;
    showRetries = 0;
    showSaveError.clear();
    showBaseline = builtIn ? std::string() : showDigest (contents);
    currentShowBuiltIn = builtIn;
    showChanged = false;
    showSaveDueMs = 0;
    saveShowState();
    refreshShowList();
    return true;
}

bool InstrumentHostService::openFirstBuiltInShow()
{
    refreshShowList();
    const ShowEntry* first = nullptr;
    for (const auto& entry : showList)
        if (entry.builtIn && (first == nullptr || entry.fileName == options.firstShowFileName))
            first = &entry;
    if (first == nullptr)
        return false;
    const auto entry = *first;
    return openShow (showFile (entry.fileName, true), entry.fileName, true);
}

void InstrumentHostService::importShow (const fs::path& source)
{
    // ported: a file stream of the standard library's (it buffers for itself).
    std::ifstream stream (source, std::ios::binary);
    if (! stream.is_open()) { emitError ("Could not read " + pathText (source.filename())); return; }
    if (showmedia::hasSignature (stream))
    {
        std::string manifest;
        const auto result = showmedia::read (stream, options.dataDirectory / "Backing files", manifest);
        if (result.failed()) { emitError (result.getErrorMessage()); return; }
        importShowDocument (manifest, pathText (source.filename()));
        return;
    }
    importShowDocument (loadFileAsString (source), pathText (source.filename()));
}

void InstrumentHostService::importShowDocument (const std::string& document, const std::string& sourceName)
{
    if (txt::startsWith (document, showmedia::signature))
    {
        std::istringstream stream (document.substr (sizeof (showmedia::signature) - 1));
        std::string manifest;
        const auto result = showmedia::read (stream, options.dataDirectory / "Backing files", manifest);
        if (result.failed()) { emitError (result.getErrorMessage()); return; }
        importShowDocument (manifest, sourceName);
        return;
    }
    const auto parsed = fromJson (document);
    if (textOf (prop (parsed, "format")) != show::formatName)
    {
        emitError ("\"" + sourceName + "\" is not a HoSTage show.");
        emitState();
        return;
    }

    // Kept in this program's own folder, so it is in the list next time without the stick or
    // the download it came from. A show of the same name already here is not overwritten.
    auto name = txt::trim (textOf (prop (parsed, "name")));
    if (name.empty())
        name = txt::upToLastOccurrenceOf (sourceName, ".", false, false);
    auto fileName = show::fileNameFor (name);
    if (fileName.empty())
        fileName = "Show" + show::extension();
    const auto stem = txt::dropLastCharacters (fileName, (long long) show::extension().length());
    for (int n = 2; pathExists (userShowsDirectory() / cb::pathFromUtf8 (fileName)); ++n)
        fileName = stem + " " + std::to_string (n) + show::extension();

    const auto copy = userShowsDirectory() / cb::pathFromUtf8 (fileName);
    if (! makeFolder (userShowsDirectory()) || ! writeTextAtomically (copy, document))
    {
        emitError ("Could not copy the show into " + pathText (userShowsDirectory()) + ".");
        emitState();
        return;
    }
    openShow (copy, fileName, false);
    emitState();
}

void InstrumentHostService::refreshShowList()
{
    if (gigOwner!=currentShowFileName) refreshGigList();
    showList.clear();
    std::vector<std::string> here;
    const auto scan = [this, &here] (const fs::path& folder, bool builtIn)
    {
        if (folder.empty() || ! folderExists (folder))
            return;
        for (const auto& file : filesWithExtension (folder, show::extension()))
        {
            // A show saved here under a built-in show's name is this program's copy of it.
            if (builtIn && txt::contains (here, pathText (file.filename())))
                continue;
            here.push_back (pathText (file.filename()));
            showList.push_back ({ pathText (file.stem()), pathText (file.filename()), builtIn,
                            modifiedMs (file) });
        }
    };
    scan (userShowsDirectory(), false);
    scan (options.builtInShowsDirectory, true);
    std::sort (showList.begin(), showList.end(), [] (const ShowEntry& a, const ShowEntry& b)
               { return txt::compareIgnoreCase (a.name, b.name) < 0; });
}

void InstrumentHostService::loadShowState()
{
    if (! options.dataDirectory.empty())
    {
        const auto stored = fromJson (loadFileAsString (showStateFile()));
        const auto current = prop (stored, "current");
        currentShowFileName = textOf (prop (current, "file"));
        if (! show::isShowFileName (currentShowFileName))
            currentShowFileName = {};
        currentShowName = currentShowFileName.empty() ? std::string()
                                                        : textOf (prop (current, "name"));
        currentShowBuiltIn = boolOf (propOr (current, "builtIn", false));
        showBaseline = textOf (prop (current, "baseline"));
        if (! hasProp (current, "baseline") && ! currentShowBuiltIn && ! currentShowFileName.empty())
        {
            const auto file = showFile (currentShowFileName, false);
            if (fileExists (file)) showBaseline = showDigest (loadFileAsString (file));
        }
        showChanged = ! currentShowFileName.empty() && boolOf (propOr (stored, "changed", false));
        showChangesSaved = textOf (prop (stored, "changes")) == "save";
        if (showChanged && showChangesSaved) showSaveDueMs = cb::nowMs() + 1500;
    }
    refreshShowList();
    refreshSavedList();
    refreshKept();
}

void InstrumentHostService::saveShowState() const
{
    if (options.dataDirectory.empty())
        return;
    cv::Object root;
    if (! currentShowFileName.empty())
    {
        cv::Object current;
        current.set ("name", currentShowName);
        current.set ("file", currentShowFileName);
        current.set ("builtIn", currentShowBuiltIn);
        current.set ("baseline", showBaseline);
        root.set ("current", cv::Value (std::move (current)));
    }
    root.set ("saveError", showSaveError);
    root.set ("changed", showChanged);
    root.set ("changes", showChangesSaved ? "save" : "keep");
    makeFolder (options.dataDirectory);
    writeTextAtomically (showStateFile(), toJson (cv::Value (std::move (root))));
}

void InstrumentHostService::noteShowChanged()
{
    if (! showTracking || openingShow || currentShowFileName.empty())
        return;
    comparedGig.clear();
    gigChanges.clear();
    ++showRevision;
    showRetries = 0;
    if (! showChanged)
    {
        showChanged = true;
        saveShowState();
    }
    // Into the show as well, once the changes settle: a show can be megabytes of plug-in
    // state, and a knob being turned is a hundred saves.
    if (showChangesSaved)
        showSaveDueMs = cb::nowMs() + 1500;
}

void InstrumentHostService::tickShowSave()
{
    const auto now = cb::nowMs();
    if (showReader.valid())
    {
        if (showReader.wait_for (std::chrono::milliseconds (0)) != std::future_status::ready)
            return;
        showReader.get();
        if (captureRevision != showRevision || ! showChangesSaved || ! showChanged)
        {
            showCapture.reset();
            return;
        }
    }
    else
    {
        if (! showChangesSaved || ! showChanged || currentShowFileName.empty()
            || ! showSaveDueMs || now < showSaveDueMs) return;
        if (historyPendingLoads > 0) { showSaveDueMs = now + 1500; return; }
        showCapture.emplace (rack->prepareShowCapture());
        captureRevision = showRevision;
        if (! (*showCapture)->workers.empty())
        {
            showReader = std::async (std::launch::async, [this]
            {
                try { (*showCapture)->readWorkers(); }
                catch (const std::exception& e) { (*showCapture)->error = e.what(); }
                catch (...) { (*showCapture)->error = "A worker failed during show capture."; }
            });
            return;
        }
    }
    showSaveDueMs = 0;
    if (! (*showCapture)->error.empty())
    {
        if (showSaveError != (*showCapture)->error) emitError ("Show autosave: " + (*showCapture)->error);
        showSaveError = (*showCapture)->error;
    }
    else
        saveCurrentShowAs (currentShowName, currentShowFileName, &(*showCapture)->performance);
    showCapture.reset();
    if (showChanged && showRetries < 5)
        showSaveDueMs = now + (1500 << showRetries++);
    emitState();
}

cv::Value InstrumentHostService::showsPayload() const
{
    std::vector<cv::Value> rows;
    for (const auto& entry : showList)
    {
        cv::Object row;
        row.set ("name", entry.name);
        row.set ("file", entry.fileName);
        row.set ("builtIn", entry.builtIn);
        row.set ("savedAtMs", entry.savedAtMs);
        rows.push_back (cv::Value (std::move (row)));
    }
    std::vector<cv::Value> missing;
    for (const auto& name : showMissing)
        missing.push_back (name);

    cv::Object root;
    if (! currentShowFileName.empty())
    {
        cv::Object current;
        current.set ("name", currentShowName);
        current.set ("file", currentShowFileName);
        current.set ("builtIn", currentShowBuiltIn);
        root.set ("current", cv::Value (std::move (current)));
    }
    root.set ("gigs",gigList);
    root.set ("comparedGig",comparedGig);
    root.set ("gigChanges",list (gigChanges));
    root.set ("saveError", showSaveError);
    root.set ("changed", showChanged);
    root.set ("changes", showChangesSaved ? "save" : "keep");
    root.set ("list", rows);
    root.set ("missing", missing);
    root.set ("canPick", options.pickDocumentFile != nullptr);
    return cv::Value (std::move (root));
}

fs::path InstrumentHostService::gigDirectory() const
{
    return userShowsDirectory() / ".gigs" / cb::pathFromUtf8 (currentShowFileName);
}

void InstrumentHostService::refreshGigList()
{
    gigOwner=currentShowFileName;
    gigList.clear();
    comparedGig.clear();
    gigChanges.clear();
    if (currentShowFileName.empty()) return;
    auto files=filesWithExtension(gigDirectory(),".hostageshow");
    std::sort(files.begin(),files.end());
    for (int i=(int)files.size(); --i>=0;)
    {
        const auto& file=files[(size_t)i];
        auto stem=pathText (file.stem());
        cv::Object row;
        row.set("file",pathText (file.filename()));
        row.set("name",txt::fromFirstOccurrenceOf(txt::fromFirstOccurrenceOf(stem,"_",false,false),"_",false,false));
        row.set("savedAtMs",txt::largeIntValue(txt::upToFirstOccurrenceOf(stem,"_",false,false)));
        gigList.push_back (cv::Value (std::move (row)));
    }
}

void InstrumentHostService::handleGigCommand (const std::string& cmd,const cv::Value& payload)
{
    if (options.dataDirectory.empty() || currentShowFileName.empty()
        || currentShowFileName!=textOf (prop (payload, "show")))
    { emitError("Select the show whose gig history you want."); return; }
    if (cmd=="captureGig")
    {
        auto label=txt::trim(txt::substring(legalFileName(txt::trim(textOf (prop (payload, "name")))),0,48));
        if (label.empty()) { emitError("Give this gig a name."); return; }
        auto file=gigDirectory() / cb::pathFromUtf8 (std::to_string(cb::nowMs())+"_"
            +cb::uuidHex()+"_"+label+show::extension());
        std::string captureError;
        const auto document = buildShow (currentShowName, true, &captureError);
        if (! captureError.empty()) { emitError ("Gig was not saved: " + captureError); return; }
        std::vector<fs::path> assets;
        auto media=collectBackingFiles(document,assets);
        if (media.failed()) { emitError(media.getErrorMessage()); return; }
        if (! makeFolder (gigDirectory()) || !showmedia::write(file,document,assets))
        { emitError("Could not save the gig snapshot."); return; }
        refreshGigList();
        emitState();
        return;
    }
    if (cmd == "compareGig")
    {
        comparedGig.clear();
        gigChanges.clear();
    }
    const auto selected=textOf (prop (payload, "file"));
    if (!show::isShowFileName(selected)
        || std::none_of(gigList.begin(),gigList.end(),[&](const auto& row){return textOf (prop (row, "file"))==selected;}))
    { emitError("Choose a saved gig."); emitState(); return; }
    const auto file=gigDirectory() / cb::pathFromUtf8 (selected);
    if (cmd=="compareGig")
    {
        const auto fail = [this] (const std::string& reason)
        {
            emitError (reason);
            emitState();
        };
        const auto old = show::gig::readManifest (file);
        if (textOf (prop (old, "format")) != show::formatName)
        { fail ("Could not read the saved gig."); return; }
        if (intOf (prop (old, "version")) > show::formatVersion)
        { fail ("This gig was saved by a newer HoSTage."); return; }
        Performance archived;
        if (! Performance::fromVar (prop (old, "rack"), archived))
        { fail ("The rig in the saved gig could not be read."); return; }
        std::string error;
        const auto playing = buildShow (currentShowName, true, &error);
        if (! error.empty()) { fail ("Could not compare the current rig: " + error); return; }
        gigChanges = show::gig::changes (old, playing);
        comparedGig=selected;
        emitState();
        return;
    }
    if (!options.pickDocumentFile) { emitError("File picker unavailable."); return; }
    options.pickDocumentFile(true,"Export gig snapshot","*.hostageshow",pathText (file.filename()),
        [this,token=alive,file](const std::string& path)
        {
            if (!token->load() || path.empty()) return;
            const auto dest=cb::pathFromUtf8(path).replace_extension(cb::pathFromUtf8(show::extension()));
            if (isInsideFolder(dest,userShowsDirectory() / ".gigs"))
            { emitError("Choose an export location outside gig history."); return; }
            // ported: a copy beside the destination, renamed over it (was a temporary file).
            if (!copyFileAtomically(file,dest))
                emitError("Could not export the gig snapshot.");
        });
}

void InstrumentHostService::handleShowCommand (const std::string& cmd, const cv::Value& payload)
{
    if (options.dataDirectory.empty())
    {
        emitError ("Shows need a data folder, and this program has none.");
        return;
    }

    if (cmd == "refreshShows")
    {
        refreshGigList();
        refreshShowList();
        emitState();
        return;
    }

    if (cmd == "setShowChanges")
    {
        showChangesSaved = textOf (prop (payload, "mode")) == "save";
        saveShowState();
        if (showChangesSaved && showChanged)
            showSaveDueMs = cb::nowMs();   // what was kept apart goes in now
        emitState();
        return;
    }

    if (cmd == "saveShow")
    {
        // A name saves a new show, or over this program's show of that name; none saves the
        // current show into the file it came from, so a built-in show's copy takes its place.
        auto name = txt::trim (textOf (prop (payload, "name")));
        auto fileName = name.empty() ? currentShowFileName : show::fileNameFor (name);
        if (name.empty())
            name = currentShowName;
        if (fileName.empty() || name.empty())
        {
            emitError ("Give the show a name to save it.");
            return;
        }
        saveCurrentShowAs (name, fileName);
        emitState();
        return;
    }

    if (cmd == "openShow" || cmd == "deleteShow")
    {
        const auto fileName = textOf (prop (payload, "file"));
        const bool builtIn = boolOf (propOr (payload, "builtIn", false));
        const auto file = showFile (fileName, builtIn);
        if (file.empty() || ! fileExists (file))
        {
            emitError ("There is no show \"" + fileName + "\" here.");
            refreshShowList();
            emitState();
            return;
        }
        if (cmd == "deleteShow")
        {
            // A built-in show is part of the program, and the program is not edited from inside.
            if (builtIn)
            {
                emitError ("A show that came with this program cannot be deleted.");
                return;
            }
            std::error_code deleteError;
            if (! fs::remove (file, deleteError) || deleteError)
                emitError ("Could not delete " + pathText (file) + ".");
            else if (fileName == currentShowFileName && ! currentShowBuiltIn)
            {
                // The rig stays as it is; it just belongs to no show any more.
                currentShowName = {};
                currentShowFileName = {};
                showChanged = false;
                showSaveDueMs = 0;
                saveShowState();
            }
            refreshShowList();
            emitState();
            return;
        }
        if (savedFirst (payload, true)) openShow (file, fileName, builtIn);
        emitState();
        return;
    }

    if (cmd == "newShow")
    {
        if (savedFirst (payload, true)) newShow();
        return;
    }

    if (cmd == "revertShow")
    {
        const auto file = showFile (currentShowFileName, currentShowBuiltIn);
        if (file.empty() || ! fileExists (file))
        {
            emitError ("There is no show open to go back to.");
            return;
        }
        openShow (file, currentShowFileName, currentShowBuiltIn);
        emitState();
        return;
    }

    if (cmd == "importShow" || cmd == "exportShow")
    {
        const bool exporting = cmd == "exportShow";
        if (! exporting && hasProp (payload, "document"))
        {
            importShowDocument (textOf (prop (payload, "document")), textOf (prop (payload, "sourceName")));
            return;
        }
        auto name = currentShowName;
        if (name.empty())
            name = txt::trim (rack->getPerformance().name);
        const auto act = [this, exporting, name] (const std::string& path)
        {
            if (path.empty())
                return;   // cancelled
            auto chosen = cb::pathFromUtf8 (path);
            if (! exporting)
            {
                importShow (chosen);
                return;
            }
            if (! txt::equalsIgnoreCase (pathText (chosen.extension()), show::extension()))
                chosen.replace_extension (cb::pathFromUtf8 (show::extension()));
            std::string captureError;
            const auto document = buildShow (! name.empty() ? name : pathText (chosen.stem()),
                                             true, &captureError);
            if (! captureError.empty()) { emitError ("Show was not exported: " + captureError); return; }
            std::vector<fs::path> files;
            const auto media = collectBackingFiles (document, files);
            if (media.failed()) { emitError (media.getErrorMessage()); return; }
            if (showmedia::write (chosen, document, files))
            {
                if (options.emit != nullptr)
                {
                    cv::Object saved;
                    saved.set ("name", name);
                    saved.set ("path", pathText (chosen));
                    options.emit ("instrumentHostShowSaved", cv::Value (std::move (saved)));
                }
            }
            else
                emitError ("Could not write the show to " + pathText (chosen) + ".");
        };

        if (const auto path = textOf (prop (payload, "path")); ! path.empty())
        {
            act (path);
            return;
        }
        if (options.pickDocumentFile == nullptr)
        {
            emitError ("Choosing a file is not available in this build.");
            return;
        }
        options.pickDocumentFile (exporting, exporting ? "Save the show as" : "Open a show",
                              "*.hostageshow", show::fileNameFor (name),
                              [aliveToken = alive, act] (const std::string& path)
                              {
                                  if (aliveToken->load())
                                      act (path);
                              });
        return;
    }
}

cv::Value InstrumentHostService::reliabilityPayload() const
{
    std::vector<cv::Value> suspects;
    for (const auto& suspect : safeModeSuspects())
    {
        cv::Object obj;
        obj.set ("modulePath", suspect.modulePath);
        obj.set ("name",       suspect.name);
        obj.set ("reason",     suspect.reason);
        obj.set ("incidents",  suspect.incidents);
        suspects.push_back (cv::Value (std::move (obj)));
    }

    cv::Object safe;
    safe.set ("level",    SafeMode::levelName (safeModeLevel()));
    safe.set ("suspects", suspects);

    // What this run actually refused, as opposed to what it would refuse. Clearing a suspect
    // does not empty this list: the module is not loaded until a restore retries it, and a UI
    // that cleared the row on the click would be claiming a repair that has not happened.
    std::vector<cv::Value> refused;
    for (const auto& [modulePath, reason] : safeModeRefusals)
    {
        cv::Object obj;
        obj.set ("modulePath", modulePath);
        obj.set ("name",       pathText (cb::pathFromUtf8 (modulePath).stem()));
        obj.set ("reason",     reason);
        refused.push_back (cv::Value (std::move (obj)));
    }

    const auto report = recoveryReport();
    cv::Object recoveryObj;
    recoveryObj.set ("interrupted",         report.interrupted);
    recoveryObj.set ("lastOperation",       report.lastOperation);
    recoveryObj.set ("lastOperationDetail", report.lastOperationDetail);
    recoveryObj.set ("preservedStateFile",  report.preservedStateFile);
    recoveryObj.set ("hasLastKnownGood",    report.hasLastKnownGood);
    recoveryObj.set ("lastKnownGoodAt",     report.lastKnownGoodAt);

    std::vector<cv::Value> damaged;
    for (const auto& note : stateDigestMismatches)
        damaged.push_back (note);

    const auto& failoverSettings = rack->getPerformance().automaticFailover;
    cv::Object automaticFailover;
    automaticFailover.set ("isolationAvailable", options.livePluginIsolationAvailable);
    automaticFailover.set ("enabled",      failoverSettings.enabled);
    automaticFailover.set ("maxAttempts",  failoverSettings.maxAttempts);
    automaticFailover.set ("retryDelayMs", failoverSettings.retryDelayMs);

    const auto now = cb::counterMs();
    std::vector<cv::Value> failoverEvents;
    for (const auto& [targetId, runtime] : failovers)
    {
        cv::Object event;
        event.set ("targetId",      targetId);
        event.set ("name",          runtime.name);
        event.set ("effect",        runtime.effect);
        event.set ("state",         runtime.state);
        event.set ("attempts",      runtime.attempts);
        event.set ("error",         runtime.error);
        event.set ("nextAttemptMs", runtime.state == "waiting"
                                                   ? std::max (0.0, runtime.nextAttemptMs - now)
                                                   : 0.0);
        failoverEvents.push_back (cv::Value (std::move (event)));
    }
    automaticFailover.set ("events", failoverEvents);

    cv::Object root;
    root.set ("safeMode",       cv::Value (std::move (safe)));
    root.set ("refusedThisRun", refused);
    root.set ("recovery",       cv::Value (std::move (recoveryObj)));
    root.set ("damagedState",   damaged);
    root.set ("automaticFailover", cv::Value (std::move (automaticFailover)));
    if (midiHealthCache.isNull())
    {
        cv::Object quiet;
        quiet.set ("inputs", std::vector<cv::Value>());
        quiet.set ("issues", std::vector<cv::Value>());
        root.set ("midi", cv::Value (std::move (quiet)));
    }
    else
        root.set ("midi", midiHealthCache);
    return cv::Value (std::move (root));
}

// -- MIDI health ------------------------------------------------------------------------------

void InstrumentHostService::routePlayingMidi (const MidiSource* source, const cm::MidiMessage& message)
{
    const std::lock_guard lock (midiIngress);
    // ported: the holds take the rack's MIDI event, and what they pass on goes back into a
    // message with the original's stamp.
    const auto send = [&] (const cr::MidiEvent& event)
    {
        const cm::MidiMessage passed (event.data, (std::size_t) event.size, message.getTimeStamp());
        if (player != nullptr) playerMidiCollector (*player).addMessageToQueue (passed);
    };
    const cr::MidiEvent event { 0, message.getRawData(), message.getRawDataSize() };
    if (source) inputHolds->route (source->getIdentifier(), event, send);
    else send (event);
}

void InstrumentHostService::sendInputRelease (const cm::MidiMessage& message)
{
    auto stamped = message;
    stamped.setTimeStamp (cb::counterMs() * 0.001);
    if (player != nullptr) playerMidiCollector (*player).addMessageToQueue (stamped);
}

void InstrumentHostService::tickMidiHealth()
{
    const auto now = cb::counterMs();
    if (now - lastMidiHealthEvalMs < 500.0)
        return;
    lastMidiHealthEvalMs = now;

    // Asking the system for its device list is not free on every platform; twice a second is
    // plenty for "the keyboard is gone", which is a thing a person notices in seconds.
    if (now - lastMidiInputPollMs >= 2000.0 || lastMidiInputPollMs == 0.0)
    {
        lastMidiInputPollMs = now;
        // A listing that failed says nothing about what is plugged in. Read as "no inputs" it
        // would release every held key and call every keyboard gone, each two seconds, so the
        // last good list stands until the next poll.
        const auto listed = listMidiPorts (true);
        if (listed)
        {
        lastPresentInputs.clear();
        std::vector<std::string> presentIds;
        // ported: a port's identifier is its live handle (cm::LivePort), its name the one shown.
        for (const auto& input : *listed)
        {
            lastPresentInputs.push_back (input.name.displayName);
            presentIds.push_back (input.handle);
        }
        {
            const std::scoped_lock guard (midiActivityLock);
            for (auto it = controllerSwitches.begin(); it != controllerSwitches.end();)
                it = txt::contains (presentIds, it->first) || txt::contains (lastPresentInputs, it->first)
                    ? std::next (it) : controllerSwitches.erase (it);
        }
        const std::lock_guard lock (midiIngress);
        inputHolds->releaseMissing (presentIds, [this] (const cr::MidiEvent& m)
        {
            sendInputRelease (cm::MidiMessage (m.data, (std::size_t) m.size));
        });
        }
    }
    evaluateMidiHealth (now, lastPresentInputs);
}

std::vector<cv::Value> InstrumentHostService::midiHealthPartsFor (int channel, int note) const
{
    std::vector<cv::Value> out;
    const auto& performance = rack->getPerformance();
    for (int i = 0; i < (int) performance.parts.size(); ++i)
    {
        const auto& part = performance.parts[(size_t) i];
        if (! part.enabled || ! part.midiSourcePartId.empty())
            continue;
        if (part.midi.channel != 0 && part.midi.channel != channel)
            continue;
        if (note >= 0 && (note < part.midi.keyLow || note > part.midi.keyHigh))
            continue;
        cv::Object obj;
        obj.set ("partId", part.partId);
        obj.set ("name",   ! part.pluginName.empty() ? part.pluginName
                                    : part.hardware && ! part.midiOutputName.empty() ? part.midiOutputName
                                    : "Part " + std::to_string (i + 1));
        obj.set ("hasInstrument", rack->partHasInstrument (part.partId) || part.hardware);
        out.push_back (cv::Value (std::move (obj)));
    }
    return out;
}

void InstrumentHostService::forgetHeldNotesFor (const std::string& partId)
{
    const auto* part = ! partId.empty() ? rack->getPerformance().findPart (partId) : nullptr;
    const std::scoped_lock lock (midiActivityLock);
    for (auto& [device, health] : midiInputHealth)
    {
        unused (device);
        if (part == nullptr)
        {
            health.heldNotes.clear();
            continue;
        }
        for (auto it = health.heldNotes.begin(); it != health.heldNotes.end();)
        {
            const auto channel = it->first >> 8;
            const auto note = it->first & 0xff;
            const bool reaches = (part->midi.channel == 0 || part->midi.channel == channel)
                              && note >= part->midi.keyLow && note <= part->midi.keyHigh;
            it = reaches ? health.heldNotes.erase (it) : std::next (it);
        }
    }
}

void InstrumentHostService::evaluateMidiHealth (double nowMs, const std::vector<std::string>& presentInputNames)
{
    lastPresentInputs = presentInputNames;

    // Judge a copy: the MIDI thread keeps writing while the controlling thread reads, and the
    // few maps involved are small. The one write back — "the system has listed you" and the
    // jitter hysteresis — goes under the lock as well.
    std::map<std::string, MidiInputHealth> snapshot;
    {
        const std::scoped_lock lock (midiActivityLock);
        for (auto& [name, health] : midiInputHealth)
        {
            if (txt::contains (presentInputNames, name))
                health.listed = true;
            for (auto& [key, c] : health.controllers)
            {
                unused (key);
                const bool busy = nowMs - c.lastMs < jitterWindowMs;
                if (c.changes >= jitterMinChanges && c.high - c.low <= jitterMaxRange && busy)
                    c.jittering = true;
                else if (! busy || c.high - c.low > jitterMaxRange)
                    c.jittering = false;      // quiet, or actually being moved: not jitter
            }
        }
        snapshot = midiInputHealth;
    }

    const auto seconds = [] (double ms) { return std::to_string (roundToInt (ms / 1000.0)); };
    const auto noteName = [] (int note) { return cm::MidiMessage::getMidiNoteName (note, true, true, 4); };

    std::vector<cv::Value> inputs, issues;
    std::string signature;
    const auto addIssue = [&] (const std::string& kind, const std::string& key,
                               cv::Object& obj)
    {
        if (txt::contains (dismissedMidiIssues, key))
            return;
        obj.set ("kind", kind);
        obj.set ("key",  key);
        issues.push_back (cv::Value (std::move (obj)));
        signature += kind + ':' + key + '\n';
    };

    for (const auto& [name, health] : snapshot)
    {
        const bool present = txt::contains (presentInputNames, name);
        const bool gone = health.listed && ! present;

        cv::Object input;
        input.set ("name",      name);
        input.set ("present",   present);
        input.set ("messages",  health.messages);
        input.set ("lastAgoMs", std::max (0.0, nowMs - health.lastMs));
        input.set ("heldNotes", (int) health.heldNotes.size());
        inputs.push_back (cv::Value (std::move (input)));

        if (gone)
        {
            cv::Object obj;
            obj.set ("device",   name);
            obj.set ("count",    health.messages);
            obj.set ("agoMs",    std::max (0.0, nowMs - health.lastMs));
            obj.set ("text",     name + " is no longer listed by the system. It sent "
                                          + std::to_string (health.messages) + " messages, the last "
                                          + seconds (nowMs - health.lastMs) + " s ago"
                                          + (health.heldNotes.empty() ? std::string (".")
                                             : std::string (", with ") + std::to_string ((int) health.heldNotes.size())
                                               + (health.heldNotes.size() == 1 ? " note still down."
                                                                                : " notes still down.")));
            obj.set ("parts",    midiHealthPartsFor (0, -1));
            addIssue ("inputGone", "gone:" + name, obj);
        }

        for (const auto& [key, onMs] : health.heldNotes)
        {
            const auto age = nowMs - onMs;
            if (age < stuckNoteMs && ! gone)
                continue;
            const auto channel = key >> 8;
            const auto note = key & 0xff;
            // Nothing from the keyboard since the key went down is the signature of a lost
            // note-off: a hand does not hold one key for twenty seconds and touch nothing else.
            // "Since" allows a second, so the other notes of the same chord do not count as
            // playing on. A keyboard still talking makes it a long-held note, not a fault.
            const bool stuck = gone || health.lastMs - onMs < 1000.0;
            cv::Object obj;
            obj.set ("device",   name);
            obj.set ("channel",  channel);
            obj.set ("note",     note);
            obj.set ("noteName", noteName (note));
            obj.set ("agoMs",    age);
            obj.set ("text",     noteName (note) + " on channel " + std::to_string (channel)
                                          + " from " + name
                                          + (gone ? " has been down for " + seconds (age) + " s and the keyboard is gone: the note-off is never coming."
                                           : stuck ? " has been down for " + seconds (age) + " s and the keyboard has sent nothing since: a lost note-off."
                                                   : " has been down for " + seconds (age) + " s while the keyboard keeps playing — held, not stuck, unless you say so."));
            obj.set ("parts",    midiHealthPartsFor (channel, note));
            addIssue (stuck ? "stuckNote" : "heldNote",
                      (stuck ? "stuck:" : "held:") + name + ":" + std::to_string (channel) + ":" + std::to_string (note), obj);
        }

        for (const auto& [key, c] : health.controllers)
        {
            if (! c.jittering)
                continue;
            const auto channel = key >> 8;
            const auto cc = key & 0xff;
            cv::Object obj;
            obj.set ("device",   name);
            obj.set ("channel",  channel);
            obj.set ("cc",       cc);
            obj.set ("low",      c.low);
            obj.set ("high",     c.high);
            obj.set ("count",    c.changes);
            obj.set ("text",     "CC " + std::to_string (cc) + " on channel " + std::to_string (channel)
                                          + " from " + name + " is jittering between " + std::to_string (c.low)
                                          + " and " + std::to_string (c.high) + " (" + std::to_string (c.changes)
                                          + " changes in " + seconds (jitterWindowMs)
                                          + " s). A noisy pot or a loose cable; nothing has to be touching it.");
            obj.set ("parts",    midiHealthPartsFor (channel, -1));
            addIssue ("controllerJitter", "jitter:" + name + ":" + std::to_string (channel) + ":" + std::to_string (cc), obj);
        }

        for (const auto& [key, pc] : health.programChanges)
        {
            unused (key);
            cv::Object obj;
            obj.set ("device",   name);
            obj.set ("channel",  pc.channel);
            obj.set ("program",  pc.program);
            obj.set ("count",    pc.count);
            obj.set ("agoMs",    std::max (0.0, nowMs - pc.lastMs));
            obj.set ("text",     name + " sent program change " + std::to_string (pc.program)
                                          + " on channel " + std::to_string (pc.channel)
                                          + (pc.count > 1 ? " (" + std::to_string (pc.count) + "×, last " : " (")
                                          + seconds (nowMs - pc.lastMs) + " s ago). The zone passes it on, so an "
                                            "instrument on that channel changes sound without a preset being "
                                            "chosen here — usually a preset knob on the keyboard.");
            obj.set ("parts",    midiHealthPartsFor (pc.channel, -1));
            addIssue ("programChange", "pc:" + name + ":" + std::to_string (pc.channel) + ":" + std::to_string (pc.program), obj);
        }
    }

    cv::Object root;
    root.set ("inputs", inputs);
    root.set ("issues", issues);
    midiHealthCache = cv::Value (std::move (root));

    // The set changed: state, so the tab warns and the panel redraws. While anything stands,
    // a light event once a second keeps the ages honest without re-announcing the rack.
    if (signature != midiHealthSignature)
    {
        midiHealthSignature = signature;
        lastMidiHealthEmitMs = nowMs;
        emitState();
    }
    else if (! issues.empty() && nowMs - lastMidiHealthEmitMs >= 1000.0 && options.emit != nullptr)
    {
        lastMidiHealthEmitMs = nowMs;
        options.emit ("instrumentHostMidiHealth", midiHealthCache);
    }
}

// -- licensing (§19 "Trust", §20, §26.2, §27) -------------------------------------------------

void InstrumentHostService::ensureLicence()
{
    if (licence != nullptr)
        return;

    if (! options.licencePublicKey.empty())
    {
        // The HoSTage that is sold: the same product id on every install, so a key bought for
        // HoSTage unlocks it (a Host Project makes a new random appId per install).
        licence = std::make_unique<cl::LicenceStore> (options.dataDirectory, options.licencePublicKey,
                                                      options.licenceProductId);
        return;
    }

    ensureHostProject();

    // The vendor's public key travels in the Host Project manifest, so a generated instrument
    // verifies licences issued for ITSELF and not for some other product built from the same
    // editor. A manifest with no key produces a store that can verify nothing and says so —
    // which is the honest outcome for a build nobody has set up to be sold.
    licence = std::make_unique<cl::LicenceStore> (
        options.dataDirectory,
        textOf (prop (hostProject, "licencePublicKey")),
        textOf (prop (hostProject, "appId")));
}

cl::LicenceStatus InstrumentHostService::licenceStatus()
{
    ensureLicence();
    return licence->status();
}

cl::Entitlements InstrumentHostService::entitlements()
{
    ensureLicence();
    return licence->entitlements();
}

std::string InstrumentHostService::installLicence (const std::string& licenceFileText)
{
    ensureLicence();
    const auto result = licence->install (licenceFileText);
    // A genuine licence that does not include this version is kept, and the state says why:
    // that is news, not a failure. A code that was refused is one, whatever is stored.
    return result.kept ? std::string() : result.message;
}

void InstrumentHostService::removeLicence()
{
    ensureLicence();
    licence->remove();
}

std::string InstrumentHostService::activateLicenceHere()
{
    ensureLicence();
    return licence->activateHere();
}

std::string InstrumentHostService::deactivateLicenceHere()
{
    ensureLicence();
    return licence->deactivateHere();
}

std::vector<cl::LicenceStore::Activation> InstrumentHostService::licenceActivations()
{
    ensureLicence();
    return licence->activations();
}

bool InstrumentHostService::requireFeature (cl::Feature feature)
{
    const auto allowed = entitlements();
    if (allowed.allows (feature))
        return true;

    emitError (cl::featureRefusal (feature, allowed.edition));
    return false;
}

int InstrumentHostService::loadedPartCount() const
{
    int loaded = 0;
    for (const auto& part : rack->getPerformance().parts)
        if (rack->partHasInstrument (part.partId))
            ++loaded;
    return loaded;
}

cv::Value InstrumentHostService::licencePayload()
{
    ensureLicence();

    const auto status = licence->status();
    const auto allowed = licence->entitlements();

    std::vector<cv::Value> seats;
    for (const auto& activation : licence->activations())
    {
        cv::Object obj;
        // The fingerprint is a digest already; only its head is shown, because a person
        // identifying their own machine needs a few characters, not all of them.
        obj.set ("fingerprint",   txt::substring (activation.fingerprint, 0, 8));
        obj.set ("machineName",   activation.machineName);
        obj.set ("firstSeen",     activation.firstSeen);
        obj.set ("lastSeen",      activation.lastSeen);
        obj.set ("isThisMachine", activation.isThisMachine);
        seats.push_back (cv::Value (std::move (obj)));
    }

    std::vector<cv::Value> gated;
    for (auto feature : { cl::Feature::patternEngine, cl::Feature::scenesAndSetlists,
                          cl::Feature::advancedRouting, cl::Feature::advancedScripting })
    {
        cv::Object obj;
        obj.set ("feature", cl::featureName (feature));
        obj.set ("allowed", allowed.allows (feature));
        gated.push_back (cv::Value (std::move (obj)));
    }

    std::vector<cv::Value> unconditional;
    for (const auto& capability : cl::neverGated())
        unconditional.push_back (capability);

    cv::Object root;
    root.set ("edition",        cl::editionName (allowed.edition));
    root.set ("editionLabel",   allowed.label());
    root.set ("state",          [&status]() -> std::string
    {
        switch (status.state)
        {
            case cl::LicenceStatus::State::licensed:       return "licensed";
            case cl::LicenceStatus::State::updatesExpired: return "updatesExpired";
            case cl::LicenceStatus::State::notIncluded:    return "notIncluded";
            case cl::LicenceStatus::State::sunsetUnlocked: return "sunsetUnlocked";
            case cl::LicenceStatus::State::wrongProduct:   return "wrongProduct";
            case cl::LicenceStatus::State::tampered:       return "tampered";
            case cl::LicenceStatus::State::unlicensed:     break;
        }
        return "unlicensed";
    }());
    root.set ("detail",         status.detail);
    // A licence this build is too new for is genuine too: the panel says whose it is and the
    // date it includes versions up to.
    const bool genuine = status.verified() || status.state == cl::LicenceStatus::State::notIncluded;
    root.set ("licensee",       genuine ? status.document.licensee : std::string());
    root.set ("orderId",        genuine ? status.document.orderId : std::string());
    root.set ("updatesUntil",   genuine ? status.document.updatesUntil : std::string());
    root.set ("updatesIncluded", status.updatesIncluded());
    // A constant, and it is in the payload precisely so the panel can state it: §27 says an
    // expired entitlement must never disable the application, and a person looking at a lapsed
    // licence deserves to read that rather than infer it.
    root.set ("runnable",       cl::LicenceStatus::runnable());
    root.set ("maxLoadedParts", allowed.maxLoadedParts);
    root.set ("loadedParts",    loadedPartCount());
    root.set ("seatsAllowed",   licence->seatsAllowed());
    root.set ("seatsUsed",      licence->seatsUsed());
    root.set ("activatedHere",  licence->activatedHere());
    root.set ("seats",          seats);
    root.set ("features",       gated);
    root.set ("neverGated",     unconditional);
    return cv::Value (std::move (root));
}

cv::Value InstrumentHostService::performancePayload() const
{
    const auto& performance = rack->getPerformance();
    const auto& engine = rack->getEngine();
    const auto& transport = engine.getTransport();

    int bar = 0, beat = 0;
    double fraction = 0.0;
    shownPosition (bar, beat, fraction);

    cv::Object transportObj;
    transportObj.set ("playing",       transport.isPlayingOrPending());
    transportObj.set ("tempo",         transport.getTempo());
    transportObj.set ("numerator",     transport.getTimeSignatureNumerator());
    transportObj.set ("denominator",   transport.getTimeSignatureDenominator());
    transportObj.set ("positionPpq",   transport.getPositionPpq());
    transportObj.set ("bar",           bar);
    transportObj.set ("beat",          beat);
    transportObj.set ("beatFraction",  fraction);
    transportObj.set ("externalClock", transport.isExternalClockEnabled());
    transportObj.set ("linkAvailable", (bool) options.joinLink);
    transportObj.set ("linkPeers", transport.linkPeers());
    transportObj.set ("clockLost",     transport.hasLostExternalClock());
    transportObj.set ("defaultQuantize", perf::quantizeName (performance.transport.defaultQuantize));

    std::vector<cv::Value> patterns;
    for (const auto& pattern : performance.patterns)
    {
        std::vector<cv::Value> lanes;
        for (const auto& lane : pattern.lanes)
        {
            std::vector<cv::Value> steps;
            for (const auto& step : lane.steps)
            {
                cv::Object s;
                s.set ("active",      step.active);
                s.set ("note",        step.note);
                s.set ("velocity",    step.velocity);
                s.set ("value",       step.value);
                s.set ("gate",        step.gate);
                s.set ("microtiming", step.microtiming);
                s.set ("probability", step.probability);
                s.set ("ratchets",    step.ratchets);
                s.set ("accent",step.accent);s.set ("slide",step.slide);
                s.set ("tie",         step.tie);
                if (! step.chordNotes.empty())
                {
                    std::vector<cv::Value> chordNotes;
                    for (const auto note : step.chordNotes)
                        chordNotes.push_back (note);
                    s.set ("chordNotes", chordNotes);
                }
                s.set ("every",       step.conditionEvery);
                s.set ("offset",      step.conditionOffset);
                steps.push_back (cv::Value (std::move (s)));
            }

            // An automation lane says whether its address still resolves, exactly as a page
            // slot and a macro target do.
            const bool isParameterLane = lane.type == perf::LaneType::parameter;
            const bool resolved = isParameterLane
                                    ? (targetClassCeId (lane.targetId) == lane.targetCeId
                                        || isVirtualParameterId (lane.parameterId))
                                      && const_cast<InstrumentHostService*> (this)
                                           ->targetParameterExists (lane.targetId, lane.parameterId)
                                    : rack->getPerformance().findPart (lane.targetPartId) != nullptr;

            cv::Object l;
            l.set ("laneId",       lane.laneId);
            l.set ("type",         perf::laneTypeName (lane.type));
            l.set ("name",         lane.name);
            l.set ("targetPartId", lane.targetPartId);
            l.set ("targetId",     lane.targetId);
            l.set ("parameterId",  lane.parameterId);
            l.set ("targetName",   isParameterLane ? targetDisplayName (lane.targetId)
                                                            : targetDisplayName (lane.targetPartId));
            l.set ("resolved",     resolved);
            l.set ("channel",      lane.channel);
            l.set ("ccNumber",     lane.ccNumber);
            l.set ("lineFollow",lane.lineFollow);l.set ("lineRoot",lane.lineRoot);l.set ("lineAccent",lane.lineAccent);l.set ("lineGlide",lane.lineGlide);l.set ("bendRange",lane.bendRange);
            l.set ("drumLevel",lane.drumLevel);
            l.set ("duckAttackMs",lane.duckAttackMs);
            l.set ("duckHoldMs",lane.duckHoldMs);
            l.set ("lineSource",lane.lineSource);l.set ("lineDiatonic",lane.lineDiatonic);l.set ("lineLatch",lane.lineLatch);l.set ("duckPads",lane.duckPads);
            l.set ("duckNotes",lane.duckNotes);l.set ("duckStrength",lane.duckStrength);l.set ("duckReleaseMs",lane.duckReleaseMs);
            cv::Object depths;for(auto& [id,db]:lane.duckLevels)depths.set(id,db);
            l.set ("duckLevels",cv::Value (std::move (depths)));
            l.set ("duckExtra",list(lane.duckExtra));
            l.set ("liveMuted",buildLaneMuted(pattern.patternId,lane.laneId));
            l.set ("chokeGroup",lane.chokeGroup);
            l.set ("duckPartId",lane.duckPartId); l.set ("duckDepthDb",lane.duckDepthDb); l.set ("duckReleaseSteps",lane.duckReleaseSteps);
            l.set ("drumNote",     lane.drumNote);
            l.set ("stepCount",    lane.stepCount);
            l.set ("stepsPerBeat", lane.stepsPerBeat);
            l.set ("muted",        lane.muted);
            l.set ("fxSharedPart",lane.fxSharedPart);
            l.set ("fxRelative",lane.fxRelative);l.set ("fxReturn",lane.fxReturn);l.set ("fxRange",lane.fxRange);
            l.set ("glide",        lane.glide);
            l.set ("lockSourceLaneId", lane.lockSourceLaneId);
            l.set ("euclidPulses", lane.euclidPulses);
            l.set ("steps",        steps);
            lanes.push_back (cv::Value (std::move (l)));
        }

        cv::Object p;
        p.set ("patternId", pattern.patternId);
        p.set ("name",      pattern.name);
        p.set ("swing",     pattern.swing);
        p.set ("seed",      (std::int64_t) pattern.seed);
        p.set ("lengthPpq", pattern.lengthPpq());
        p.set ("variationGroupId", pattern.variationGroupId);
        p.set ("variationLabel", pattern.variationLabel);
        p.set ("variationSourcePatternId", pattern.variationSourcePatternId);
        p.set ("kitRate",pattern.kitRate);
        p.set ("kitMode",pattern.kitMode);
        p.set ("kitDrum",pattern.kitDrum);
        p.set ("kitFull",pattern.kitFull);
        p.set ("fixedKitVelocity",pattern.fixedKitVelocity);p.set ("kitVelocity",pattern.kitVelocity);
        p.set ("energyDonor",pattern.energyDonor);
        p.set ("energyLines",pattern.energyLines);
        if(const auto* song=engine.getSong())
        {
            const int index=song->indexOfPattern(pattern.patternId);
            if(index>=0)
            {
                p.set ("energyPreviews",song->patterns[(size_t)index].energyPreviews);
            }
        }
        p.set ("energy", pattern.energy);
        p.set ("variationAmount", pattern.variationAmount);
        p.set ("appliedGrooveId", pattern.appliedGrooveId);
        p.set ("appliedGrooveAmount", pattern.appliedGrooveAmount);
        p.set ("lanes",     lanes);
        patterns.push_back (cv::Value (std::move (p)));
    }

    std::vector<cv::Value> grooves;
    for (const auto& groove : allGrooves())
        grooves.push_back (perf::grooveTemplateToVar (groove));

    std::vector<cv::Value> gestureShapes;
    for (const auto& gesture : allShapes())
        gestureShapes.push_back (perf::gestureShapeToVar (gesture));

    std::vector<cv::Value> clips;
    for (int i = 0; i < (int) performance.clips.size(); ++i)
    {
        const auto& clip = performance.clips[(size_t) i];
        cv::Object c;
        c.set ("clipId",           clip.clipId);
        c.set ("name",             clip.name);
        c.set ("patternId",        clip.patternId);
        c.set ("launchQuantize",   perf::quantizeName (clip.launchQuantize));
        c.set ("loop",             clip.loop);
        c.set ("followClipId",     clip.followClipId);
        c.set ("followAfterLoops", clip.followAfterLoops);
        c.set ("followAction",     clip.followAction);
        c.set ("looperLayer",      clip.looperLayer);
        c.set ("overdubPasses",    clip.overdubPasses);
        c.set ("gestureClip",      clip.gestureClip);
        c.set ("gesturePasses",    clip.gesturePasses);
        c.set ("frozenMidi",       clip.frozenMidi);
        c.set ("frozenFromClipId", clip.frozenFromClipId);
        c.set ("frozenCycles",     clip.frozenCycles);
        c.set ("frozenNoteCount",  clip.frozenNoteCount);
        c.set ("fillPatternId",    clip.fillPatternId);
        c.set ("fillQuantize",     perf::quantizeName (clip.fillQuantize));
        c.set ("fillCc",           clip.fillCc);
        c.set ("fillChannel",      clip.fillChannel);
        c.set ("trackId",          clip.trackId);
        c.set ("fillActive",       engine.isClipFillActive (i));
        c.set ("fillPending",      engine.isClipFillPending (i));
        c.set ("active",           engine.isClipActive (i));
        c.set ("pending",          engine.isClipPending (i));
        c.set ("phase",            engine.clipPhase (i));
        clips.push_back (cv::Value (std::move (c)));
    }

    std::vector<cv::Value> scenes;
    for (const auto& scene : performance.scenes)
    {
        std::vector<cv::Value> clipIds;
        for (const auto& clipId : scene.clipIds)
            clipIds.push_back (clipId);

        cv::Object s;
        s.set ("sceneId",        scene.sceneId);
        s.set ("name",           scene.name);
        s.set ("clipIds",        clipIds);
        s.set ("focusPartId",    scene.focusPartId);
        s.set ("pageId",         scene.pageId);
        s.set ("launchQuantize", perf::quantizeName (scene.launchQuantize));
        s.set ("stopOtherClips", scene.stopOtherClips);
        s.set ("tempo",          scene.tempo);
        s.set ("morphBeats",     scene.morphBeats);
        s.set ("commandSteps", scene.commandSteps);
        s.set ("midiCues", perf::midiCuesToVar (scene.midiCues));
        s.set ("oscCues", perf::oscCuesToVar (scene.oscCues));
        s.set ("numSlots",       (int) scene.slots.size());
        s.set ("numMacros",      (int) scene.macros.size());
        s.set ("numParameters",  (int) scene.parameters.size());
        s.set ("songId",         scene.songId);
        scenes.push_back (cv::Value (std::move (s)));
    }

    cv::Object snapshotMorph;
    snapshotMorph.set ("active",        sceneMorph.active);
    snapshotMorph.set ("sceneId",       sceneMorph.sceneId);
    snapshotMorph.set ("name",          sceneMorph.name);
    snapshotMorph.set ("durationBeats", sceneMorph.durationBeats);
    snapshotMorph.set ("progress",      sceneMorph.progress);
    snapshotMorph.set ("targetCount",   (int) sceneMorph.targets.size());

    std::vector<cv::Value> setlistItems;
    for (const auto& item : performance.setlist.items)
    {
        const auto* scene = item.rackRecordId.empty() ? performance.findScene (item.sceneId)
                                                        : nullptr;
        cv::Object i;
        i.set ("itemId",    item.itemId);
        i.set ("name",      item.name);
        i.set ("sceneId",   item.sceneId);
        i.set ("rackRecordId", item.rackRecordId);
        i.set ("pageId",       item.pageId);
        i.set ("sceneName", scene != nullptr ? scene->name
                                                        : ! item.rackRecordId.empty()
                                                            ? std::string ("Full rack")
                                                            : std::string());
        i.set ("missing",   item.rackRecordId.empty()
                                         && ! item.sceneId.empty() && scene == nullptr);
        i.set ("notes",     item.notes);
        i.set ("tempo",     item.tempo);
        i.set ("transpose",item.transpose);
        i.set ("plannedSeconds", item.plannedSeconds);
        i.set ("commandSteps", item.commandSteps);
        i.set ("midiCues", perf::midiCuesToVar (item.midiCues));
        i.set ("backing", perf::backingStemsToVar (item.backing));
        i.set ("oscCues", perf::oscCuesToVar (item.oscCues));
        std::vector<cv::Value> tracks;
        for (const auto& track : item.tracks)
        {
            cv::Object t;
            t.set ("trackId", track.trackId);
            t.set ("name",    track.name);
            t.set ("partId",  track.partId);
            t.set ("kind",    track.kind);
            t.set ("follow",  track.follow);
            t.set ("silent",  track.silent);
            t.set ("byHand",  track.byHand);
            tracks.push_back (cv::Value (std::move (t)));
        }
        i.set ("tracks", tracks);
        std::vector<cv::Value> sections;
        for (const auto& section : item.sections.items)
        {
            const auto* sectionScene = performance.findScene (section.sceneId);
            cv::Object sv;
            sv.set ("itemId",    section.itemId);
            sv.set ("name",      section.name);
            sv.set ("sceneId",   section.sceneId);
            sv.set ("sceneName", sectionScene != nullptr ? sectionScene->name : std::string());
            sv.set ("missing",   sectionScene == nullptr);
            sv.set ("bars",      section.bars);
            sv.set ("commandSteps", section.commandSteps);
            sv.set ("chart",section.chart);
            sv.set ("useEnergy",section.useEnergy);sv.set ("startEnergy",section.startEnergy);sv.set ("endEnergy",section.endEnergy);sv.set ("riseBars",section.riseBars);
            sv.set ("rehearsalNote",section.rehearsalNote);
            sections.push_back (cv::Value (std::move (sv)));
        }
        i.set ("sections",     sections);
        i.set ("sectionsLoop", item.sections.loop);
        setlistItems.push_back (cv::Value (std::move (i)));
    }

    cv::Object setlistObj;
    setlistObj.set ("items",        setlistItems);
    setlistObj.set ("currentIndex", performance.setlist.currentIndex);
    setlistObj.set ("transpose",performance.setlist.transpose);
    setlistObj.set ("preloadAhead", performance.setlist.preloadAhead);
    setlistObj.set ("startedAtMs",     (double) setlistStartedAtMs);
    setlistObj.set ("songStartedAtMs", (double) setlistSongStartedAtMs);
    setlistObj.set ("loadingIndex", pendingSetlistRecall.active
                                               ? pendingSetlistRecall.index : -1);
    std::vector<cv::Value> preloads;
    for (const auto& [recordId, warm] : setlistPreloads)
    {
        cv::Object p;
        p.set ("recordId", recordId);
        p.set ("name", warm.name);
        p.set ("total", warm.total);
        p.set ("ready", warm.ready);
        p.set ("failed", warm.failed);
        p.set ("error", warm.error);
        p.set ("state", warm.failed > 0
                                    ? "degraded"
                                    : warm.ready + warm.failed >= warm.total ? "ready" : "loading");
        preloads.push_back (cv::Value (std::move (p)));
    }
    setlistObj.set ("preloads", preloads);

    const auto& playing = playingArrangement();
    std::vector<cv::Value> arrangementItems;
    for (const auto& item : playing.items)
    {
        const auto* scene = performance.findScene (item.sceneId);
        cv::Object i;
        i.set ("itemId",    item.itemId);
        i.set ("name",      item.name);
        i.set ("sceneId",   item.sceneId);
        i.set ("sceneName", scene != nullptr ? scene->name : std::string());
        i.set ("missing",   scene == nullptr);
        i.set ("bars",      item.bars);
        i.set ("commandSteps", item.commandSteps);
        i.set ("chart",     item.chart);
        i.set ("useEnergy",item.useEnergy);i.set ("startEnergy",item.startEnergy);i.set ("endEnergy",item.endEnergy);i.set ("riseBars",item.riseBars);
        i.set ("rehearsalNote", item.rehearsalNote);
        arrangementItems.push_back (cv::Value (std::move (i)));
    }

    cv::Object arrangementObj;
    arrangementObj.set ("items",        arrangementItems);
    arrangementObj.set ("loop",         playing.loop);
    // Whose sections these are: the current song's id, or "" for the show-wide arrangement.
    arrangementObj.set ("songId",       isPositiveAndBelow (performance.setlist.currentIndex,
                                                                           performance.setlist.items.size())
                                                    ? performance.setlist.items[performance.setlist.currentIndex].itemId
                                                    : std::string());
    arrangementObj.set ("playing",      arrangementPlaying);
    // Where play starts, in bars from the beginning of the song it belongs to.
    arrangementObj.set ("cursor",       songCursor);
    arrangementObj.set ("cursorSongId", songCursorId);
    arrangementObj.set ("currentIndex", arrangementCurrentIndex);
    arrangementObj.set ("rehearsalLoopId",rehearsalLoopId);
    arrangementObj.set ("queuedIndex",  arrangementQueuedIndex >= 0 ? arrangementQueuedIndex : chosenSection);
    arrangementObj.set ("staying",      sectionStays);
    arrangementObj.set ("ending",       arrangementStopAtPpq >= 0.0);
    auto arrangementProgress = 0.0;
    auto arrangementBar = 0;
    if (arrangementPlaying
        && isPositiveAndBelow (arrangementCurrentIndex,
                                     playing.items.size()))
    {
        const auto length = (double) playing.items
                              [arrangementCurrentIndex].bars
                            * transport.barLengthPpq();
        const auto elapsed = std::max (0.0, transport.getPositionPpq()
                                               - arrangementItemStartPpq);
        arrangementProgress = length > 0.0 ? clampTo (0.0, 1.0, elapsed / length) : 0.0;
        arrangementBar = clampTo (1, playing.items
                                            [arrangementCurrentIndex].bars,
                                       1 + (int) std::floor (elapsed / transport.barLengthPpq()));
    }
    arrangementObj.set ("progress", arrangementProgress);
    arrangementObj.set ("bar",      arrangementBar);

    const auto songFile = songExportPayload();

    cv::Object capture;
    capture.set ("armed",  engine.isCapturing());
    capture.set ("clipId", captureClipId);
    capture.set ("laneId", captureLaneId);
    capture.set ("historySeconds", engine.midiHistorySecondsAvailable());
    capture.set ("historyEvents", engine.midiHistoryEventCount());
    capture.set ("historyHasNotes", engine.hasRecentMidiNotes (
                                                    perf::MidiCaptureJournal::maxHistorySeconds));
    capture.set ("historyCapacitySeconds", perf::MidiCaptureJournal::maxHistorySeconds);
    capture.set ("lastPatternId", lastRetrospectivePatternId);
    capture.set ("lastClipId", lastRetrospectiveClipId);
    capture.set ("lastNoteCount", lastRetrospectiveNoteCount);
    capture.set ("lastStepCount", lastRetrospectiveStepCount);
    capture.set ("lastSeconds", lastRetrospectiveSeconds);
    capture.set ("lastTrimmed", lastRetrospectiveTrimmed);

    cv::Object looper;
    looper.set ("recording", midiLoopRecording);
    looper.set ("overdubbing", midiLoopOverdub);
    looper.set ("targetClipId", midiLoopTargetClipId);
    looper.set ("maxLengthBeats", 128);
    const auto historyRate = engine.midiHistorySampleRate();
    looper.set ("elapsedSeconds",
                         midiLoopRecording && historyRate > 0.0
                           ? (double) (engine.midiHistorySamplePosition() - midiLoopStartSample)
                               / historyRate
                           : 0.0);

    int gestureTargetCount = 0;
    std::vector<std::string> gestureTargets;
    for (const auto& point : gesturePoints)
    {
        const auto address = point.targetId + "\n" + point.parameterId;
        if (! txt::contains (gestureTargets, address))
        {
            gestureTargets.push_back (address);
            ++gestureTargetCount;
        }
    }
    cv::Object gestures;
    gestures.set ("recording", gestureRecording);
    gestures.set ("mode", gestureTargetClipId.empty() ? "new"
                                            : gestureReplace ? "replace" : "overdub");
    gestures.set ("targetClipId", gestureTargetClipId);
    gestures.set ("pointCount", (int) gesturePoints.size());
    gestures.set ("targetCount", gestureTargetCount);
    gestures.set ("truncated", gestureTruncated);
    gestures.set ("maxPoints", (int) maxGesturePoints);
    gestures.set ("lastClipId", lastGestureClipId);
    gestures.set ("elapsedSeconds",
                           gestureRecording && historyRate > 0.0
                             ? (double) (engine.midiHistorySamplePosition() - gestureStartSample)
                                 / historyRate
                             : 0.0);

    std::vector<cv::Value> performanceTakes;
    for (const auto& take : performance.performanceTakes)
    {
        cv::Object t;
        t.set ("takeId", take.takeId);
        t.set ("name", take.name);
        t.set ("rehearsal",take.rehearsal);
        t.set ("createdAt", take.createdAt);
        t.set ("durationSeconds", take.sampleRate > 0.0
            ? (double) take.durationSamples / take.sampleRate : 0.0);
        t.set ("midiEventCount", take.midiEventCount);
        t.set ("actionCount", (int) take.actions.size());
        t.set ("truncated", take.truncated);
        performanceTakes.push_back (cv::Value (std::move (t)));
    }

    cv::Object recorder;
    recorder.set ("recording", performanceRecording);
    recorder.set ("name", performanceRecordingTake->name);
    recorder.set ("midiEventCount", (int) performanceRecordingMidi.size());
    recorder.set ("actionCount", (int) performanceRecordingTake->actions.size());
    recorder.set ("truncated", performanceRecordingTake->truncated);
    recorder.set ("elapsedSeconds",
        performanceRecording && historyRate > 0.0
          ? (double) (engine.midiHistorySamplePosition() - performanceRecordingStartSample)
              / historyRate
          : 0.0);

    cv::Object replay;
    replay.set ("state", performanceReplay.state == PerformanceReplayRuntime::State::restoring
                                   ? "restoring"
                                   : performanceReplay.state == PerformanceReplayRuntime::State::playing
                                       ? "playing" : "idle");
    replay.set ("takeId", performanceReplay.take->takeId);
    replay.set ("name", performanceReplay.take->name);
    replay.set ("progress", performanceReplay.progress);
    replay.set ("degraded", performanceReplay.degraded);
    replay.set ("inPlace", performanceReplay.inPlace);
    replay.set ("reusedPlugins", performanceReplay.reusedPlugins);
    replay.set ("reloadedPlugins", performanceReplay.reloadedPlugins);

    cv::Object root;
    root.set ("transport", cv::Value (std::move (transportObj)));
    root.set ("grooves",    grooves);
    root.set ("gestureShapes", gestureShapes);
    cv::Object b;
    b.set("velocityStatus",variableKitVelocity?"Variable strike velocity":firstKitVelocity<0?"Waiting for pad input":"One strike strength observed");
    b.set("kitProbe",kitProbeResult);b.set("recordPads",buildRecordPads);b.set("pressureSeen",padPressureSeen);b.set("glidePart",glideReportPart);b.set("glideReport",glideReport);
    b.set("grooveReport",grooveReport);b.set("groovePattern",grooveReportPattern);
    b.set("input",beatbox.input);b.set("mode",beatbox.mode);b.set("pattern",beatbox.pattern);b.set("hits",beatbox.hits);
    cv::Object classes;
    for(const auto& cls:beatbox.classes)classes.set(cls.first,(int)cls.second.size());
    if (beatbox.mode == "train") classes.set (beatbox.lane, (int) beatbox.examples.size());
    b.set("classes",cv::Value (std::move (classes)));root.set ("beatbox",cv::Value (std::move (b)));
    root.set ("patterns",  patterns);
    root.set ("clips",     clips);
    root.set ("scenes",    scenes);
    root.set ("snapshotMorph", cv::Value (std::move (snapshotMorph)));
    root.set ("setlist",   cv::Value (std::move (setlistObj)));
    root.set ("currentSceneId", rack->getPerformance().findScene (currentSceneId) != nullptr
                                           ? currentSceneId : std::string());
    root.set ("queuedSceneId", pendingScenes.empty() ? std::string()
                                                              : pendingScenes.rbegin()->second);
    root.set ("songExport", songFile);
    root.set ("arrangement", cv::Value (std::move (arrangementObj)));
    root.set ("capture",   cv::Value (std::move (capture)));
    root.set ("looper",    cv::Value (std::move (looper)));
    root.set ("gestures",  cv::Value (std::move (gestures)));
    root.set ("performanceTakes", performanceTakes);
    root.set ("performanceRecorder", cv::Value (std::move (recorder)));
    root.set ("performanceReplay", cv::Value (std::move (replay)));
    root.set ("scales",    [] {
        std::vector<cv::Value> names;
        for (const auto& name : perf::scaleNames())
            names.push_back (name);
        return names;
    }());
    return cv::Value (std::move (root));
}

bool InstrumentHostService::rackChangedForClose()
{
    if (! openingRackDocument.isObject())
        return false;
    std::string error;
    const auto live = rack->captureState (&error);
    return historyPendingLoads > 0 || ! error.empty()
        || toJson (live.toVar()) != openingRackComparison;
}

cb::Result InstrumentHostService::finishRackClose (bool keepChanges)
{
    if (openingRackDocument.isObject())
    {
        auto document = openingRackDocument;
        if (keepChanges)
        {
            if (historyPendingLoads > 0)
                return cb::Result::fail ("A plug-in is still loading. Close the rack again once it finishes.");
            std::string error;
            document = rack->captureState (&error).toVar();
            if (! error.empty())
                return cb::Result::fail (error);
        }

        if ((keepChanges || sessionWrittenThisRun) && ! writePerformanceDocument (document))
            return cb::Result::fail ("Could not write the startup rack. Check the session error in HoSTage.");
    }

    // An earlier autosave may still be queued on the message thread.
    ++performanceSaveGeneration;
    performanceSavePending.store (false);
    options.persistSession = false;
    return cb::Result::ok();
}

void InstrumentHostService::savePerformance()
{
    savePerformance (true);
}

void InstrumentHostService::savePerformance (bool markShowChanged)
{
    if (markShowChanged) noteShowChanged();
    ++rackEdits;
    rackMarkDirty = true;
    ++performanceSaveGeneration;
    if (! options.persistSession)
    {
        performanceSavePending.store (false);
        return;
    }

    bool incomplete = false;
    auto document = rack->captureState (nullptr, &incomplete).toVar();
    if (incomplete)
        if (auto* object = objectOf (document))
            object->set ("recoveryUsesCachedPlugInState", true);
    performanceSavePending.store (! writePerformanceDocument (document));
}

void InstrumentHostService::schedulePerformanceSave()
{
    ++rackEdits;
    rackMarkDirty = true;
    if (! options.persistSession)
        return;

    performanceSavePending.store (true);
    const auto generation = ++performanceSaveGeneration;
    const auto lifetime = alive;
    postAfter (250, [this, lifetime, generation]
    {
        if (! lifetime->load() || generation != performanceSaveGeneration.load())
            return;
        savePerformance();
    });
}

void InstrumentHostService::savePerformanceModel()
{
    ++rackEdits;
    rackMarkDirty = true;
    if (! options.persistSession)
        return;

    auto document = rack->getPerformance().toVar();
    if (recoveryUsesCachedPlugInState)
        if (auto* object = objectOf (document))
            object->set ("recoveryUsesCachedPlugInState", true);
    performanceSavePending.store (! writePerformanceDocument (document));
}

bool InstrumentHostService::writePerformanceDocument (const cv::Value& document)
{
    performanceConflictCopy = fs::path();
    const auto reportFailure = [this] (const std::string& message)
    {
        if (! performanceWriteErrorReported)
        {
            performanceWriteErrorReported = true;
            emitError (message);
        }
        return false;
    };

    if (performanceSavesBlocked)
        return reportFailure (
            "Session changes are not being saved because the existing session file could not "
            "be read and has been left untouched.");

    static std::mutex inProcessSaveMutex;
    const std::scoped_lock inProcessLock (inProcessSaveMutex);

    auto lockPath = pathText (performanceFile());
   #if defined (_WIN32)
    lockPath = txt::toLowerCase (lockPath);
   #endif
    // ported: the lock's name was the old framework's 64-bit hash of the path; FNV-1a now.
    cb::ProcessLock processLock (
        "CONspirePerformance-" + txt::toHexString (static_cast<long long> (fnv1a64 (lockPath))));
    if (! processLock.enter (1000))
        return reportFailure ("Could not save the current session because another CONspire "
                              "instance is writing it. The session remains dirty.");

    struct Unlock
    {
        explicit Unlock (cb::ProcessLock& lockToUse) : lock (lockToUse) {}
        ~Unlock() { lock.exit(); }
        cb::ProcessLock& lock;
    } unlock (processLock);

    if (performanceBaselineKnown)
    {
        const bool existsNow = fileExists (performanceFile());
        const auto textNow = existsNow ? loadFileAsString (performanceFile()) : std::string();
        if (existsNow != performanceBaselineExisted
            || (existsNow && textNow != performanceBaselineText))
        {
            const auto stamp = cb::formatted (cb::nowMs(), "%Y%m%d-%H%M%S");
            const auto recoveryPath = performanceFile().parent_path() / cb::pathFromUtf8 (
                pathText (performanceFile().filename()) + ".conflict-" + stamp + "-"
                + cb::uuid() + ".json");
            if (writeTextAtomically (recoveryPath, toJson (document)))
                performanceConflictCopy = recoveryPath;

            return reportFailure (
                "The session changed in another CONspire instance. Its newer file was not "
                "overwritten."
                + (! performanceConflictCopy.empty()
                     ? " This instance's unsaved session was preserved at \""
                         + pathText (performanceConflictCopy) + "\"."
                     : std::string()));
        }
    }

    maybeSnapshotRevision();
    const auto text = toJson (document);

    if (writeTextAtomically (performanceFile(), text))
    {
        performanceBaselineKnown = true;
        performanceBaselineExisted = true;
        performanceBaselineText = text;
        recoveryUsesCachedPlugInState = boolOf (propOr (document, "recoveryUsesCachedPlugInState", false));
        sessionWrittenThisRun = true;
        performanceWriteErrorReported = false;
        return true;
    }

    return reportFailure ("Could not save the current session to \""
                          + pathText (performanceFile())
                          + "\". The previous complete session file was left untouched.");
}

void InstrumentHostService::maybeSnapshotRevision()
{
    // Every mutation saves, so the revisions cannot be one-per-save — they would be a
    // keystroke log. Instead the current file is copied aside when the newest copy is older
    // than the interval: what survives is a trail of rigs minutes apart, not edits.
    constexpr double snapshotIntervalMinutes = 10.0;
    constexpr int maxRevisions = 12;

    const auto current = performanceFile();
    if (! fileExists (current))
        return;

    const auto directory = revisionsDirectory();
    makeFolder (directory);

    std::vector<fs::path> revisions = filesWithExtension (directory, ".json");
    std::sort (revisions.begin(), revisions.end());   // ISO-stamped names sort chronologically

    if (! revisions.empty())
    {
        const auto newest = modifiedMs (revisions.back());
        if ((double) (cb::nowMs() - newest) / 60000.0 < snapshotIntervalMinutes)
            return;
    }

    // Milliseconds keep snapshots in the same second apart, and the sibling bump covers even
    // the same millisecond — rare live, routine when tests replay a day in a few hundred ms.
    const auto now = cb::nowMs();
    const auto stamp = cb::formatted (now, "%Y%m%d-%H%M%S")
                         + "-" + txt::paddedLeft (std::to_string (now % 1000), '0', 3);
    {
        std::error_code ignored;
        fs::copy_file (current, nonexistentSibling (directory / ("session-" + stamp + ".json")),
                       fs::copy_options::none, ignored);
    }

    revisions = filesWithExtension (directory, ".json");
    std::sort (revisions.begin(), revisions.end());
    while ((int) revisions.size() > maxRevisions)
    {
        std::error_code ignored;
        fs::remove (revisions.front(), ignored);
        revisions.erase (revisions.begin());
    }
}

bool InstrumentHostService::saveScanPath (const std::string& path, bool add)
{
    std::vector<std::string> mergedPaths;
    const auto saved = updateSharedJsonObject (scanPathsFile(), [&] (cv::Object& root)
    {
        if (const auto* stored = arrayOf (prop (root, "paths")))
            for (const auto& item : *stored)
                txt::addIfNotAlreadyThere (mergedPaths, textOf (item));
        if (add) txt::addIfNotAlreadyThere (mergedPaths, path);
        else     txt::removeString (mergedPaths, path);

        std::vector<cv::Value> values;
        for (const auto& item : mergedPaths) values.push_back (item);
        root.set ("paths", values);
    });
    if (saved)
        userScanPaths = mergedPaths;
    return saved;
}

} // namespace conspire::host
