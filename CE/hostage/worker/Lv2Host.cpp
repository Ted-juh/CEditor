// Lv2Host.cpp — hosting one LV2 plug-in, on the LV2 specification's C headers. Modus Operandi
// plan, step 14. Ours: the bundle is read by our own Turtle reader (Lv2World.h); the features a
// host supplies (URID map, options, buffer sizes, state paths, the worker, the log) and the
// UI's (parent, resize, port map, idle) are written here.
//
// The shape is ClapHost.cpp's: a HostedPlugin made on the message thread, run on the audio thread
// under the worker's callback lock, its UI a view in the worker's own window.
//
// - Parameters are the control input ports, in port order, normalised from their range (an
//   enumeration by its scale points, a logarithmic port on a log scale). A control port holds one
//   value for a whole run, so a block whose host edits fall inside it is run in pieces, split at
//   their samples, each edit landing where the host put it.
// - MIDI goes in and out through the atom sequence ports that carry midi:MidiEvent.
// - The transport reaches a plug-in as a time:Position object, at the start of a block, on the
//   atom input that declares it supports time:Position (the MIDI input, where that is the one).
//   It is sent when the plug-in could not have followed by itself: the first block after it is
//   activated, and whenever play, the tempo, the meter or the position (a jump) changes.
// - State is ours: the control inputs' values by symbol, and the properties the plug-in's state
//   interface stores, each by its key and type URI (see getState). Presets are LV2 presets
//   (pset:Preset) and are the plug-in's programs.
// - The plug-in is made at load, at 48 kHz, so that its state and presets can be read before the
//   worker prepares it; prepare() at another rate (or a larger block) makes it again and carries
//   its state over.
// - Its window is the plug-in's own UI, in a separate library (ui:binary), of the one kind this
//   system's frame holds with no toolkit: ui:X11UI on Linux, ui:WindowsUI on Windows, ui:CocoaUI
//   on macOS, put inside the frame by ui:parent. Port writes from the UI reach the control ports
//   (through the parameters) and the atom inputs; control values and atom output reach the UI's
//   port_event on the worker's message loop, which also drives ui:idleInterface. Sizes go both
//   ways: the UI's ui:resize request sizes the frame, and a frame HoSTage sizes is passed on to
//   the UI's own ui:resize. A plug-in whose only UIs need Gtk or Qt is said to (uiRefusal);
//   no toolkit is loaded for it.

#include "HostedPlugin.h"
#include "Lv2World.h"
#include "MessageLoop.h"
#include "NativeView.h"
#include "WorkerCommon.h"

#include <lv2/atom/atom.h>
#include <lv2/atom/util.h>
#include <lv2/buf-size/buf-size.h>
#include <lv2/core/lv2.h>
#include <lv2/data-access/data-access.h>
#include <lv2/instance-access/instance-access.h>
#include <lv2/log/log.h>
#include <lv2/midi/midi.h>
#include <lv2/options/options.h>
#include <lv2/parameters/parameters.h>
#include <lv2/state/state.h>
#include <lv2/time/time.h>
#include <lv2/ui/ui.h>
#include <lv2/urid/urid.h>
#include <lv2/worker/worker.h>

#if defined (__linux__)
#include <sys/wait.h>
#include <unistd.h>
#include <sstream>
#include <cerrno>
#include <chrono>
#endif
#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <set>
#include <stdexcept>
#include <utility>
#include <thread>
#include <unordered_map>

namespace conspire::host::worker
{
namespace
{
#if defined (__linux__)
// Zyn's showInterface forks its GUI and its idle callback never observes
// window-manager closes. Only follow a new child of this worker.
static std::set<pid_t> guiChildren()
{
    std::set<pid_t> result;
    std::error_code error;
    bool supported = false;
    for (const auto& task : fs::directory_iterator ("/proc/self/task", error))
    {
        std::ifstream children (task.path() / "children");
        if (! children) continue;
        supported = true;
        for (pid_t child; children >> child;) result.insert (child);
    }
    // Kernels without CONFIG_CHECKPOINT_RESTORE omit the children files.
    if (! supported)
    {
        for (const auto& entry : fs::directory_iterator ("/proc", error))
        {
            const auto name = entry.path().filename().string();
            if (name.find_first_not_of ("0123456789") != std::string::npos) continue;
            std::ifstream stat (entry.path() / "stat");
            std::string line;
            if (! std::getline (stat, line)) continue;
            const auto end = line.rfind (')');
            if (end == std::string::npos) continue;
            std::istringstream fields (line.substr (end + 1));
            char state;
            pid_t parent;
            if (fields >> state >> parent && parent == getpid())
                result.insert (static_cast<pid_t> (std::stol (name)));
        }
    }
    return result;
}

// A host close can precede the GUI process exit. Reap on later idle ticks.
static thread_local std::vector<pid_t> closingGuis;
#endif


using lv2::PortInfo;

constexpr const char* makeResidentUri = "http://lv2plug.in/ns/extensions/ui#makeResident";
constexpr double initialRate = 48000.0;
constexpr int initialBlock = 4096;
constexpr std::uint32_t atomBufferBytes = 32768;

// -- URIDs: one map for the process, as the specification wants a URI's number never to change ----

class UridMap
{
public:
    LV2_URID map (const char* uri)
    {
        if (uri == nullptr) return 0;
        const std::scoped_lock hold (lock);
        const auto found = ids.find (uri);
        if (found != ids.end()) return found->second;
        uris.push_back (std::make_unique<std::string> (uri));
        const auto id = (LV2_URID) uris.size();
        ids.emplace (*uris.back(), id);
        return id;
    }
    const char* unmap (LV2_URID id)
    {
        const std::scoped_lock hold (lock);
        return id >= 1 && id <= uris.size() ? uris[id - 1]->c_str() : nullptr;
    }
    static UridMap& instance()
    {
        static UridMap map;
        return map;
    }

    LV2_URID_Map mapFeature { this, [] (LV2_URID_Map_Handle h, const char* uri) { return static_cast<UridMap*> (h)->map (uri); } };
    LV2_URID_Unmap unmapFeature { this, [] (LV2_URID_Unmap_Handle h, LV2_URID id) { return static_cast<UridMap*> (h)->unmap (id); } };

private:
    std::mutex lock;
    std::unordered_map<std::string, LV2_URID> ids;
    std::vector<std::unique_ptr<std::string>> uris;
};

LV2_URID urid (const char* uri) { return UridMap::instance().map (uri); }

struct Urids
{
    LV2_URID sequence = urid (LV2_ATOM__Sequence), chunk = urid (LV2_ATOM__Chunk);
    LV2_URID atomInt = urid (LV2_ATOM__Int), atomFloat = urid (LV2_ATOM__Float);
    LV2_URID midiEvent = urid (LV2_MIDI__MidiEvent), eventTransfer = urid (LV2_ATOM__eventTransfer);
    LV2_URID minBlock = urid (LV2_BUF_SIZE__minBlockLength), maxBlock = urid (LV2_BUF_SIZE__maxBlockLength);
    LV2_URID nominalBlock = urid (LV2_BUF_SIZE__nominalBlockLength), sequenceSize = urid (LV2_BUF_SIZE__sequenceSize);
    LV2_URID sampleRate = urid (LV2_PARAMETERS__sampleRate), uiScale = urid (LV2_UI__scaleFactor);
    LV2_URID uiUpdateRate = urid (LV2_UI__updateRate);
    LV2_URID logError = urid (LV2_LOG__Error), logWarning = urid (LV2_LOG__Warning);
    LV2_URID object = urid (LV2_ATOM__Object), atomLong = urid (LV2_ATOM__Long), atomDouble = urid (LV2_ATOM__Double);
    LV2_URID position = urid (LV2_TIME__Position), frame = urid (LV2_TIME__frame), speed = urid (LV2_TIME__speed);
    LV2_URID bpm = urid (LV2_TIME__beatsPerMinute), bar = urid (LV2_TIME__bar), barBeat = urid (LV2_TIME__barBeat);
    LV2_URID beat = urid (LV2_TIME__beat), beatsPerBar = urid (LV2_TIME__beatsPerBar), beatUnit = urid (LV2_TIME__beatUnit);
};
const Urids& urids()
{
    static const Urids u;
    return u;
}

// -- A queue of records between two threads. The audio thread only ever try_locks it, so it never
//    waits; a record that does not fit, or meets the lock held, is dropped or retried. -----------

class RecordQueue
{
public:
    explicit RecordQueue (std::size_t capacity) { bytes.reserve (capacity); room = capacity; }

    bool push (std::uint32_t tag, const void* data, std::uint32_t size, bool realtime)
    {
        std::unique_lock hold (lock, std::defer_lock);
        if (realtime ? ! hold.try_lock() : (hold.lock(), false)) return false;
        const auto need = 8 + (std::size_t) size;
        if (bytes.size() + need > room) return false;
        const auto at = bytes.size();
        bytes.resize (at + need);
        std::memcpy (bytes.data() + at, &tag, 4);
        std::memcpy (bytes.data() + at + 4, &size, 4);
        if (size) std::memcpy (bytes.data() + at + 8, data, size);
        return true;
    }

    /** Calls fn (tag, data, size) for each record, then empties the queue. */
    template <class Fn> void drain (Fn&& fn, bool realtime)
    {
        std::unique_lock hold (lock, std::defer_lock);
        if (realtime ? ! hold.try_lock() : (hold.lock(), false)) return;
        for (std::size_t at = 0; at + 8 <= bytes.size();)
        {
            std::uint32_t tag, size;
            std::memcpy (&tag, bytes.data() + at, 4);
            std::memcpy (&size, bytes.data() + at + 4, 4);
            fn (tag, bytes.data() + at + 8, size);
            at += 8 + size;
        }
        bytes.clear();
    }

    /** The records, copied out, for a consumer that must not hold the lock while it works. */
    std::vector<std::uint8_t> take()
    {
        const std::scoped_lock hold (lock);
        std::vector<std::uint8_t> out;
        out.reserve (room);
        out.swap (bytes);
        return out;
    }

private:
    std::mutex lock;
    std::vector<std::uint8_t> bytes;
    std::size_t room = 0;
};

template <class Fn> void forEachRecord (const std::vector<std::uint8_t>& bytes, Fn&& fn)
{
    for (std::size_t at = 0; at + 8 <= bytes.size();)
    {
        std::uint32_t tag, size;
        std::memcpy (&tag, bytes.data() + at, 4);
        std::memcpy (&size, bytes.data() + at + 4, 4);
        fn (tag, bytes.data() + at + 8, size);
        at += 8 + size;
    }
}

// -- Atom sequences ------------------------------------------------------------------------------

void resetInputSequence (void* buffer)
{
    auto* seq = static_cast<LV2_Atom_Sequence*> (buffer);
    seq->atom.type = urids().sequence;
    seq->atom.size = sizeof (LV2_Atom_Sequence_Body);
    seq->body.unit = 0;
    seq->body.pad = 0;
}

void resetOutputSequence (void* buffer, std::uint32_t capacity)
{
    auto* seq = static_cast<LV2_Atom_Sequence*> (buffer);
    seq->atom.type = urids().chunk;
    seq->atom.size = capacity - (std::uint32_t) sizeof (LV2_Atom);
}

bool appendEvent (void* buffer, std::uint32_t capacity, std::int64_t frames, LV2_URID type, const void* data, std::uint32_t size)
{
    auto* seq = static_cast<LV2_Atom_Sequence*> (buffer);
    const auto used = (std::uint32_t) sizeof (LV2_Atom) + seq->atom.size;
    const auto need = (std::uint32_t) sizeof (LV2_Atom_Event) + size;
    if (used + lv2_atom_pad_size (need) > capacity) return false;
    auto* event = reinterpret_cast<LV2_Atom_Event*> (reinterpret_cast<std::uint8_t*> (buffer) + used);
    event->time.frames = frames;
    event->body.type = type;
    event->body.size = size;
    std::memcpy (event + 1, data, size);
    seq->atom.size += lv2_atom_pad_size (need);
    return true;
}

template <class Fn> void forEachEvent (const void* buffer, std::uint32_t capacity, Fn&& fn)
{
    const auto* seq = static_cast<const LV2_Atom_Sequence*> (buffer);
    if (seq->atom.type != urids().sequence || seq->atom.size + sizeof (LV2_Atom) > capacity) return;
    const auto* bytes = reinterpret_cast<const std::uint8_t*> (&seq->body);
    std::uint32_t at = sizeof (LV2_Atom_Sequence_Body);
    while (at + sizeof (LV2_Atom_Event) <= seq->atom.size)
    {
        const auto* event = reinterpret_cast<const LV2_Atom_Event*> (bytes + at);
        if (at + sizeof (LV2_Atom_Event) + event->body.size > seq->atom.size) break;
        fn (*event);
        at += lv2_atom_pad_size ((std::uint32_t) sizeof (LV2_Atom_Event) + event->body.size);
    }
}

/** An atom:Object's body (its id and type, then key-value properties), built in a fixed buffer. */
class ObjectBody
{
public:
    explicit ObjectBody (LV2_URID type)
    {
        const LV2_Atom_Object_Body body { 0, type };
        std::memcpy (bytes, &body, sizeof (body));
        used = sizeof (body);
    }
    template <class T> void add (LV2_URID key, LV2_URID type, T value)
    {
        const LV2_Atom_Property_Body property { key, 0, { (std::uint32_t) sizeof (T), type } };
        if (used + sizeof (property) + lv2_atom_pad_size (sizeof (T)) > sizeof (bytes)) return;
        std::memcpy (bytes + used, &property, sizeof (property));
        std::memcpy (bytes + used + sizeof (property), &value, sizeof (T));
        used += (std::uint32_t) (sizeof (property) + lv2_atom_pad_size (sizeof (T)));
    }
    const void* data() const noexcept { return bytes; }
    std::uint32_t size() const noexcept { return used; }

private:
    alignas (8) std::uint8_t bytes[256] {};
    std::uint32_t used = 0;
};

char* copyText (const std::string& text)
{
    auto* out = static_cast<char*> (std::malloc (text.size() + 1));
    if (out) std::memcpy (out, text.c_str(), text.size() + 1);
    return out;
}

int logPrint (LV2_Log_Handle, LV2_URID type, const char* format, va_list arguments)
{
    const char* kind = type == urids().logError ? "error" : type == urids().logWarning ? "warning" : "note";
    std::fprintf (stderr, "[lv2 %s] ", kind);
    const auto written = std::vfprintf (stderr, format, arguments);
    std::fflush (stderr);
    return written;
}
int logPrintf (LV2_Log_Handle handle, LV2_URID type, const char* format, ...)
{
    va_list arguments;
    va_start (arguments, format);
    const auto written = logPrint (handle, type, format, arguments);
    va_end (arguments);
    return written;
}
LV2_Log_Log logFeature { nullptr, logPrintf, logPrint };

/** Features that ask nothing of the host but its word: supplied with no data. */
const std::set<std::string>& markerFeatures()
{
    static const std::set<std::string> markers {
        LV2_CORE__isLive, LV2_CORE__inPlaceBroken, LV2_CORE__hardRTCapable, LV2_BUF_SIZE__boundedBlockLength,
        LV2_STATE__loadDefaultState, LV2_STATE__threadSafeRestore
    };
    return markers;
}

/** Whether the host supplies `feature` to a plug-in it makes. */
bool suppliedFeature (const std::string& feature)
{
    static const std::set<std::string> given {
        LV2_URID__map, LV2_URID__unmap, LV2_OPTIONS__options, LV2_STATE__mapPath, LV2_STATE__makePath,
        LV2_STATE__freePath, LV2_WORKER__schedule, LV2_LOG__log
    };
    return given.count (feature) != 0 || markerFeatures().count (feature) != 0;
}

/** The UI types the worker's window can hold on this platform. */
std::string nativeUiType()
{
   #if defined (_WIN32)
    return LV2_UI__WindowsUI;
   #elif defined (__APPLE__)
    return LV2_UI__CocoaUI;
   #else
    return LV2_UI__X11UI;
   #endif
}

const std::set<std::string>& uiFeatures()
{
    static const std::set<std::string> supported {
        LV2_UI__parent, LV2_UI__resize, LV2_UI__idleInterface, LV2_UI__portMap, LV2_UI__portSubscribe, LV2_UI__touch,
        LV2_UI__noUserResize, LV2_UI__fixedSize, makeResidentUri, LV2_URID__map, LV2_URID__unmap,
        LV2_INSTANCE_ACCESS_URI, LV2_DATA_ACCESS_URI, LV2_OPTIONS__options, LV2_LOG__log
    };
    return supported;
}

const lv2::UiInfo* embeddableUi (const lv2::PluginInfo& info)
{
    for (const auto& ui : info.uis)
    {
        std::error_code error;
        if (ui.type != nativeUiType() || ui.binary.empty() || ! fs::is_regular_file (ui.binary, error)) continue;
        if (std::all_of (ui.requiredFeatures.begin(), ui.requiredFeatures.end(),
                         [] (const std::string& f) { return uiFeatures().count (f) != 0; }))
            return &ui;
    }
    return nullptr;
}

/** A UI that opens a window of its own rather than going into one it is given: the external UI
    of either kind, or a plain ui:UI with the show interface (ZynAddSubFX's). */
bool opensItsOwnWindow (const lv2::UiInfo& u)
{
    const std::string ui = lv2::uri::ui;
    if (u.type == lv2::uri::externalUi || u.type == ui + "external") return true;
    return u.type.empty()
        && std::find (u.extensionData.begin(), u.extensionData.end(), ui + "showInterface") != u.extensionData.end();
}

constexpr auto externalHostUri = "http://kxstudio.sf.net/ns/lv2ext/external-ui#Host";
constexpr auto legacyExternalUri = "http://lv2plug.in/ns/extensions/ui#external";

bool supportsUiFeature (const lv2::UiInfo& ui, const std::string& feature)
{
    if (feature == LV2_UI__parent) return false;
    if (feature == externalHostUri || feature == legacyExternalUri) return ! ui.type.empty();
    return uiFeatures().count (feature) != 0;
}

const lv2::UiInfo* preferredUi (const lv2::PluginInfo& info)
{
    if (auto* native = embeddableUi (info)) return native;
    for (const auto& ui : info.uis)
    {
        std::error_code error;
        if (! opensItsOwnWindow (ui) || ! fs::is_regular_file (ui.binary, error)) continue;
        if (std::all_of (ui.requiredFeatures.begin(), ui.requiredFeatures.end(),
                         [&] (const auto& f) { return supportsUiFeature (ui, f); }))
            return &ui;
    }
    return nullptr;
}

/** Why none of the plug-in's UIs can be shown here, when it has some: the first that comes
    closest says. Empty when one can be, or when it has none. */
std::string refusalOf (const lv2::PluginInfo& info)
{
    if (info.uis.empty() || preferredUi (info) != nullptr) return {};
    const std::string ui = lv2::uri::ui;
    bool gtk = false, qt = false;
    std::string missingFeature, otherSystem, missingBinary;
    for (const auto& u : info.uis)
    {
        const bool ownWindow = opensItsOwnWindow (u);
        const auto kind = u.type.rfind (ui, 0) == 0 ? u.type.substr (ui.size()) : u.type;
        if (kind.rfind ("Gtk", 0) == 0) { gtk = true; continue; }
        if (kind.rfind ("Qt", 0) == 0) { qt = true; continue; }
        if (! ownWindow && u.type != nativeUiType())
        {
            if (otherSystem.empty()) otherSystem = kind.empty() ? std::string ("an unknown kind") : kind;
            continue;
        }
        std::error_code error;
        if (u.binary.empty() || ! fs::is_regular_file (u.binary, error))
        {
            if (missingBinary.empty()) missingBinary = u.binary.empty() ? std::string ("(none named)") : utf8OfPath (u.binary);
            continue;
        }
        for (const auto& f : u.requiredFeatures)
            if (missingFeature.empty() && ! (ownWindow ? supportsUiFeature (u, f) : uiFeatures().count (f) != 0)) missingFeature = f;
    }
    if (! missingFeature.empty()) return "This plug-in's window needs " + missingFeature + ", which HoSTage does not supply";
    if (! missingBinary.empty()) return "This plug-in's window is missing its library: " + missingBinary;
    if (gtk || qt)
        return std::string ("This plug-in's window needs ") + (gtk && qt ? "Gtk or Qt" : gtk ? "Gtk" : "Qt")
             + ", which HoSTage does not load";
    return "This plug-in's window is made for another system (" + otherSystem + "), which HoSTage does not show here";
}

std::string bundlePathText (const fs::path& bundle)
{
    auto text = utf8OfPath (bundle);
    if (text.empty() || (text.back() != '/' && text.back() != '\\')) text += '/';
    return text;
}

/** UI libraries are not closed: many keep threads or toolkit state that outlives cleanup()
    (the specification's ui:makeResident said as much). */
void keepLibrary (std::unique_ptr<SharedLibrary> library)
{
    static std::mutex lock;
    static std::vector<std::unique_ptr<SharedLibrary>> kept;
    const std::scoped_lock hold (lock);
    kept.push_back (std::move (library));
}

// -- The worker extension's thread ---------------------------------------------------------------

class WorkerThread
{
public:
    WorkerThread (const LV2_Worker_Interface& i, LV2_Handle h) : iface (i), instance (h), thread ([this] { run(); }) {}
    ~WorkerThread()
    {
        {
            const std::scoped_lock hold (wakeLock);
            stopping = true;
        }
        wake.notify_all();
        thread.join();
    }

    /** From run() on the audio thread: queued for the worker thread. */
    bool scheduleFromAudio (std::uint32_t size, const void* data)
    {
        if (! requests.push (0, data, size, true)) return false;
        pending.store (true, std::memory_order_release);
        return true;
    }

    /** From any other thread: the work is done now, here; its responses reach the next block. */
    void workNow (std::uint32_t size, const void* data) { iface.work (instance, respond, this, size, data); }

    /** Audio thread, before run(): the responses so far. */
    void deliverResponses()
    {
        responses.drain ([this] (std::uint32_t, const std::uint8_t* data, std::uint32_t size)
                         { if (iface.work_response) iface.work_response (instance, size, data); }, true);
    }
    void endRun() { if (iface.end_run) iface.end_run (instance); }

private:
    static LV2_Worker_Status respond (LV2_Worker_Respond_Handle handle, std::uint32_t size, const void* data)
    {
        return static_cast<WorkerThread*> (handle)->responses.push (0, data, size, false) ? LV2_WORKER_SUCCESS : LV2_WORKER_ERR_NO_SPACE;
    }

    void run()
    {
        nameThisThread ("lv2 worker");
        std::unique_lock hold (wakeLock);
        while (! stopping)
        {
            // The audio thread cannot wake a condition variable without risk, so it raises a flag
            // and this looks for it every two milliseconds.
            wake.wait_for (hold, std::chrono::milliseconds (pending.load() ? 0 : 2));
            if (stopping) break;
            if (! pending.exchange (false, std::memory_order_acq_rel)) continue;
            hold.unlock();
            const auto work = requests.take();
            forEachRecord (work, [this] (std::uint32_t, const std::uint8_t* data, std::uint32_t size)
                           { iface.work (instance, respond, this, size, data); });
            hold.lock();
        }
    }

    const LV2_Worker_Interface& iface;
    LV2_Handle instance;
    RecordQueue requests { 64 * 1024 }, responses { 64 * 1024 };
    std::atomic<bool> pending { false };
    std::mutex wakeLock;
    std::condition_variable wake;
    bool stopping = false;
    std::thread thread;
};

class Lv2Plugin;

// -- The editor ----------------------------------------------------------------------------------

class Lv2Editor final : public HostedEditor
{
public:
    Lv2Editor (Lv2Plugin& ownerToUse, const lv2::UiInfo& uiToUse, std::function<void (int, int)> resizedToUse)
        : owner (ownerToUse), ui (uiToUse), resized (std::move (resizedToUse)) {}
    ~Lv2Editor() override;

    bool attach (std::uintptr_t parent) override;
    bool startupPending() const override { return awaitingGui; }
    bool startupFailed() const override { return failed; }
    bool closedByUser() const override { return closed; }
    void size (int& width, int& height) override;
    bool resizable() override;
    bool followFrameSize (int& width, int& height) override;

    /** Message thread, every turn. */
    void idle();
    void portEvent (std::uint32_t port, std::uint32_t size, std::uint32_t format, const void* data)
    {
        if (descriptor && handle && descriptor->port_event) descriptor->port_event (handle, port, size, format, data);
    }
    /** Whether the UI hears `port`: it hears every control port and the plug-in's atom output
        until it unsubscribes from one (ui:portSubscribe), and again once it subscribes. */
    bool hears (std::uint32_t port) const noexcept { return port >= muted.size() || ! muted[port]; }

private:
    static void write (LV2UI_Controller controller, std::uint32_t port, std::uint32_t size, std::uint32_t protocol, const void* buffer);
    /** ui:portSubscribe: float values (protocol 0) on a control port, atom:eventTransfer on an atom
        port; any other protocol, or port, is declined (nonzero). */
    static std::uint32_t subscribe (LV2UI_Feature_Handle, std::uint32_t port, std::uint32_t protocol, bool on);

    Lv2Plugin& owner;
    const lv2::UiInfo& ui;
    std::function<void (int, int)> resized;
    const LV2UI_Descriptor* descriptor = nullptr;
    LV2UI_Handle handle = nullptr;
    LV2UI_Widget widget = nullptr;
    const LV2UI_Idle_Interface* idleInterface = nullptr;
    const LV2UI_Resize* uiResize = nullptr;   // the UI's own: the host gives it a size
    int requestedWidth = 0, requestedHeight = 0;
    // Both external UI extensions use this C ABI. The widget is not a native handle.
    struct ExternalWidget
    {
        void (*run) (ExternalWidget*);
        void (*show) (ExternalWidget*);
        void (*hide) (ExternalWidget*);
    };
    struct ExternalHost
    {
        void (*closed) (LV2UI_Controller);
        const char* title;
    };
    ExternalHost externalHost { [] (LV2UI_Controller c)
    {
        static_cast<Lv2Editor*> (const_cast<void*> (c))->closed = true;
    }, nullptr };
    ExternalWidget* external = nullptr;
    const LV2UI_Show_Interface* showInterface = nullptr;
    bool failed = false;
    bool awaitingGui = false;
   #if defined (__linux__)
    pid_t guiChild = 0;
    std::set<pid_t> previousChildren;
    std::chrono::steady_clock::time_point launched;
   #endif
    bool shown = false;
    bool closed = false;

    LV2UI_Resize resizeFeature { this, [] (LV2UI_Feature_Handle h, int w, int height)
    {
        auto& e = *static_cast<Lv2Editor*> (h);
        if (w <= 0 || height <= 0 || w > 8192 || height > 8192) return 1;
        e.requestedWidth = w;
        e.requestedHeight = height;
        if (e.handle != nullptr && e.resized) e.resized (w, height);
        return 0;
    } };
    LV2UI_Port_Map portMapFeature { this, nullptr };
    std::vector<bool> muted;   // by port: the UI unsubscribed from it
    LV2UI_Port_Subscribe subscribeFeature { this,
        [] (LV2UI_Feature_Handle h, std::uint32_t port, std::uint32_t protocol, const LV2_Feature* const*) -> std::uint32_t
        { return subscribe (h, port, protocol, true); },
        [] (LV2UI_Feature_Handle h, std::uint32_t port, std::uint32_t protocol, const LV2_Feature* const*) -> std::uint32_t
        { return subscribe (h, port, protocol, false); } };
    static void touch (LV2UI_Feature_Handle, std::uint32_t port, bool grabbed);
    LV2UI_Touch touchFeature { this, touch };
    LV2_Extension_Data_Feature dataAccess {};
    std::vector<LV2_Options_Option> options;
    float scaleFactor = 1.0f;
    float rate = 0.0f;
    float updateRate = 50.0f;   // the worker's message loop turns about every 20 ms (PluginWorkerMain.cpp)
};

// -- The plug-in ---------------------------------------------------------------------------------

class Lv2Plugin final : public HostedPlugin
{
public:
    Lv2Plugin (lv2::PluginInfo infoToUse) : info (std::move (infoToUse))
    {
        std::vector<std::string> missing;
        for (const auto& feature : info.requiredFeatures)
            if (! suppliedFeature (feature)) missing.push_back (feature);
        if (! missing.empty())
        {
            std::string list;
            for (const auto& m : missing) list += (list.empty() ? "" : ", ") + m;
            throw std::runtime_error ("The LV2 plug-in needs features HoSTage does not supply: " + list);
        }
        for (const auto& port : info.ports)
            if (port.type == PortInfo::Type::other && ! port.optional)
                throw std::runtime_error ("The LV2 plug-in has a port of a kind HoSTage cannot connect: " + port.symbol);

        std::string error;
        if (! library.open (info.binary, error))
            throw std::runtime_error ("Could not open the LV2 binary: " + error);
        using DescriptorFn = const LV2_Descriptor* (*) (std::uint32_t);
        const auto entry = reinterpret_cast<DescriptorFn> (library.symbol ("lv2_descriptor"));
        if (entry == nullptr)
            throw std::runtime_error ("The LV2 binary has no lv2_descriptor: " + utf8OfPath (info.binary));
        for (std::uint32_t i = 0; i < 4096; ++i)
        {
            const auto* d = entry (i);
            if (d == nullptr) break;
            if (d->URI != nullptr && info.uri == d->URI) { descriptor = d; break; }
        }
        if (descriptor == nullptr)
            throw std::runtime_error ("The LV2 binary does not hold " + info.uri);

        // The parameters: every control input but the ones the host sets itself.
        std::vector<HostedParameterInfo> list;
        portParameter.assign (info.ports.size(), -1);
        for (std::size_t p = 0; p < info.ports.size(); ++p)
        {
            const auto& port = info.ports[p];
            if (port.type != PortInfo::Type::control || ! port.input || hostSetPort (port)) continue;
            HostedParameterInfo item;
            item.id = port.symbol;
            item.name = port.name;
            item.label = unitSuffix (port.unit);
            item.defaultValue = normalise (port, port.hasDefault ? port.defaultValue : port.minimum);
            if (port.toggled) { item.discrete = true; item.steps = 2; }
            else if (port.enumeration && port.scalePoints.size() > 1) { item.discrete = true; item.steps = (int) port.scalePoints.size(); }
            else if (port.integer) { item.discrete = true; item.steps = (int) std::clamp (1.0 + range (port).second - range (port).first, 1.0, 1.0e9); }
            item.hidden = port.notOnGui;
            item.group = port.group;
            item.automatable = ! port.notAutomatic;
            portParameter[p] = (int) parameterPort.size();
            parameterPort.push_back (p);
            list.push_back (std::move (item));
        }
        setParameterInfo (std::move (list));
        applied.assign (parameterPort.size(), -1.0f);

        outputValues = std::vector<std::atomic<float>> (info.ports.size());
        for (std::size_t p = 0; p < info.ports.size(); ++p)
        {
            const auto& port = info.ports[p];
            if (port.type == PortInfo::Type::audio) port.input ? ++audioIn : ++audioOut;
            if (port.type == PortInfo::Type::atom && port.midi && port.input && midiInPort < 0) midiInPort = (int) p;
            if (port.type == PortInfo::Type::atom && port.midi && ! port.input && midiOutPort < 0) midiOutPort = (int) p;
            if (port.type == PortInfo::Type::control && ! port.input && port.reportsLatency) latencyPort = (int) p;
        }

        // The transport's port: an atom input for time:Position alone, else the MIDI input when it
        // takes time:Position too. A plug-in that declares neither is sent none.
        for (int pass = 0; pass < 2 && timePort < 0; ++pass)
            for (std::size_t p = 0; p < info.ports.size(); ++p)
            {
                const auto& port = info.ports[p];
                if (port.type == PortInfo::Type::atom && port.input && port.timePosition && (pass == 1 || ! port.midi))
                {
                    timePort = (int) p;
                    break;
                }
            }
        timedIn.assign (parameterPort.size(), 0);

        if (std::find (info.requiredFeatures.begin(), info.requiredFeatures.end(), LV2_STATE__loadDefaultState) != info.requiredFeatures.end())
            defaultState = lv2::loadDefaultState (info);

        instantiate (initialRate, initialBlock);
    }

    ~Lv2Plugin() override
    {
        release();
        destroyInstance();
        std::error_code ignored;
        if (! scratch.empty()) fs::remove_all (scratch, ignored);
    }

    std::string name() const override { return info.name; }
    std::string vendor() const override { return info.vendor; }
    std::string format() const override { return "LV2"; }
    int totalInputs() const override { return audioIn; }
    int totalOutputs() const override { return audioOut; }
    bool acceptsMidi() const override { return midiInPort >= 0; }
    bool producesMidi() const override { return midiOutPort >= 0; }
    bool isMidiEffect() const override { return audioIn == 0 && audioOut == 0 && midiInPort >= 0 && midiOutPort >= 0; }
    int latencySamples() const override
    {
        return latencyPort >= 0 ? (int) std::max (0.0f, std::round (outputValues[(std::size_t) latencyPort].load())) : 0;
    }
    // The plug-in writes its latency port in every run(), and may write another figure when a
    // look-ahead is switched: the port as the audio thread last stored it, against what was last
    // passed on.
    bool latencyMayHaveChanged() override
    {
        const auto now = latencySamples();
        return std::exchange (reportedLatency, now) != now;
    }
    double tailSeconds() const override { return 0.0; }
    bool supportsDouble() const override { return false; }
    bool hasEditor() const override { return selectedUi != nullptr; }
    bool floatingEditorOnly() const override { return selectedUi && opensItsOwnWindow (*selectedUi); }
    std::string editorUnavailableReason() const override { return refusalOf (info); }

    int numPrograms() override { return std::max (1, (int) info.presets.size()); }
    int currentProgram() override { return std::max (0, program); }
    std::string programName (int index) override
    {
        return index >= 0 && index < (int) info.presets.size() ? info.presets[(std::size_t) index].label : std::string();
    }
    void setCurrentProgram (int index) override
    {
        if (index < 0 || index >= (int) info.presets.size()) return;
        std::string error;
        const auto data = lv2::loadPreset (info.presets[(std::size_t) index], error);
        if (data.found && applyPresetData (data)) program = index;
        else if (! error.empty()) std::fprintf (stderr, "[lv2] preset not applied: %s\n", error.c_str());
    }

    void setValueFromHost (std::size_t index, float value) override
    {
        if (index < parameterInfo.size()) storeValue (index, std::clamp (value, 0.0f, 1.0f));
    }
    std::string valueText (std::size_t index, float value, int maximumLength) override
    {
        if (index >= parameterPort.size()) return {};
        const auto& port = info.ports[parameterPort[index]];
        const auto raw = denormalise (port, value);
        std::string text;
        for (const auto& point : port.scalePoints)
            if (std::abs (point.value - raw) < 1.0e-4f && ! point.label.empty()) { text = point.label; break; }
        if (text.empty())
        {
            char buffer[64];
            if (port.toggled) std::snprintf (buffer, sizeof (buffer), "%s", raw > 0.5f ? "on" : "off");
            else if (port.integer || port.enumeration) std::snprintf (buffer, sizeof (buffer), "%d", (int) std::lround (raw));
            else std::snprintf (buffer, sizeof (buffer), "%.3g", (double) raw);
            text = buffer + (port.toggled ? std::string() : unitSuffix (port.unit));
        }
        return text.substr (0, (std::size_t) std::max (0, maximumLength));
    }
    float valueFromText (std::size_t index, const std::string& text) override
    {
        if (index >= parameterPort.size()) return 0.0f;
        const auto& port = info.ports[parameterPort[index]];
        for (const auto& point : port.scalePoints)
            if (point.label == text) return normalise (port, point.value);
        if (port.toggled && (text == "on" || text == "off")) return text == "on" ? 1.0f : 0.0f;
        return normalise (port, (float) std::atof (text.c_str()));
    }

    // State, ours: "CEL2", a version, then the control inputs' values by symbol, then the
    // properties the plug-in's state interface stored, each with its key and type as URIs (a URID
    // means nothing in another process). Numbers are little-endian; text is a length and bytes.
    bool getState (Bytes& out) override
    {
        out.clear();
        out.insert (out.end(), { 'C', 'E', 'L', '2' });
        putWord (out, 1);
        putWord (out, (std::uint32_t) parameterPort.size());
        for (std::size_t i = 0; i < parameterPort.size(); ++i)
        {
            putText (out, info.ports[parameterPort[i]].symbol);
            const auto raw = denormalise (info.ports[parameterPort[i]], getValue (i));
            std::uint32_t bits;
            std::memcpy (&bits, &raw, 4);
            putWord (out, bits);
        }
        std::vector<lv2::PresetData::Property> stored;
        if (const auto* state = stateInterface(); state && state->save)
        {
            const auto status = state->save (instance, [] (LV2_State_Handle h, std::uint32_t key, const void* value, std::size_t size,
                                                         std::uint32_t type, std::uint32_t) -> LV2_State_Status
            {
                auto& list = *static_cast<std::vector<lv2::PresetData::Property>*> (h);
                const auto* keyText = UridMap::instance().unmap (key);
                const auto* typeText = UridMap::instance().unmap (type);
                if (keyText == nullptr || typeText == nullptr) return LV2_STATE_ERR_BAD_TYPE;
                const auto* bytes = static_cast<const std::uint8_t*> (value);
                list.push_back ({ keyText, typeText, std::vector<std::uint8_t> (bytes, bytes + size) });
                return LV2_STATE_SUCCESS;
            }, &stored, LV2_STATE_IS_POD | LV2_STATE_IS_PORTABLE, stateFeatures());
            if (status != LV2_STATE_SUCCESS) return false;
        }
        putWord (out, (std::uint32_t) stored.size());
        for (const auto& property : stored)
        {
            putText (out, property.key);
            putText (out, property.type);
            putWord (out, (std::uint32_t) property.value.size());
            out.insert (out.end(), property.value.begin(), property.value.end());
        }
        return true;
    }

    bool setState (const std::uint8_t* data, std::size_t size) override
    {
        std::size_t at = 0;
        const auto word = [&] (std::uint32_t& v) { if (at + 4 > size) return false; std::memcpy (&v, data + at, 4); at += 4; return true; };
        const auto text = [&] (std::string& s) { std::uint32_t n; if (! word (n) || at + n > size) return false; s.assign (reinterpret_cast<const char*> (data + at), n); at += n; return true; };
        if (size < 8 || std::memcmp (data, "CEL2", 4) != 0) return false;
        at = 4;
        std::uint32_t version = 0, count = 0;
        if (! word (version) || version != 1 || ! word (count)) return false;
        lv2::PresetData preset;
        for (std::uint32_t i = 0; i < count; ++i)
        {
            std::string symbol;
            std::uint32_t bits;
            if (! text (symbol) || ! word (bits)) return false;
            float value;
            std::memcpy (&value, &bits, 4);
            preset.ports.push_back ({ symbol, value });
        }
        if (! word (count)) return false;
        for (std::uint32_t i = 0; i < count; ++i)
        {
            lv2::PresetData::Property property;
            std::uint32_t n;
            if (! text (property.key) || ! text (property.type) || ! word (n) || at + n > size) return false;
            property.value.assign (data + at, data + at + n);
            at += n;
            preset.properties.push_back (std::move (property));
        }
        preset.found = true;
        return applyPresetData (preset);
    }

    bool applyPresetFile (const fs::path& file) override
    {
        std::error_code error;
        const auto size = fs::file_size (file, error);
        if (error || size == 0 || size > 64ull * 1024 * 1024) return false;
        if (lowerExtensionOf (file) == "ttl")
        {
            ttl::Graph graph;
            std::string problem;
            if (! graph.parseFile (file, problem)) return false;
            for (const auto& subject : graph.subjects (std::string (ttl::ns::rdf) + "type", ttl::Node::iri (std::string (lv2::uri::pset) + "Preset")))
            {
                const auto data = lv2::presetDataOf (graph, subject, file.parent_path());
                if (data.found) return applyPresetData (data);
            }
            return false;
        }
        std::ifstream input (file, std::ios::binary);
        Bytes bytes ((std::size_t) size);
        if (! input.read (reinterpret_cast<char*> (bytes.data()), (std::streamsize) size)) return false;
        return setState (bytes.data(), bytes.size());
    }
    bool applyComponentState (const Bytes& component) override { return setState (component.data(), component.size()); }

    bool prepare (double rate, int block, bool) override
    {
        release();
        if (rate <= 0.0 || block <= 0) return false;
        if (prepareReplacesInstance (rate, block))
        {
            // A new instance at the new rate, with the old one's state.
            Bytes state;
            const bool carried = getState (state);
            destroyInstance();
            instantiate (rate, std::max (block, initialBlock));
            if (carried) setState (state.data(), state.size());
        }
        currentRate = rate;
        processDouble = false;
        maxBlock = block;
        if (descriptor->activate) descriptor->activate (instance);
        readLatency (block);
        active = true;
        positionDue = true;
        return true;
    }
    // A plug-in writes its latency port in run(), so before the first block the port holds
    // nothing, and the host, which asks once the plug-in is prepared, was always told 0. One
    // silent block is run for it here, then the plug-in is stopped and started again so that
    // the first real block finds it fresh.
    void readLatency (int frames)
    {
        if (latencyPort < 0) return;
        for (std::size_t i = 0; i < parameterPort.size(); ++i)
            control[parameterPort[i]] = denormalise (info.ports[parameterPort[i]], getValue (i));
        for (std::size_t p = 0; p < info.ports.size(); ++p)
        {
            const auto& port = info.ports[p];
            if (port.type == PortInfo::Type::audio || port.type == PortInfo::Type::cv)
                std::fill_n (audio[p].data(), frames, 0.0f);
            else if (port.type == PortInfo::Type::atom)
            {
                if (port.input) resetInputSequence (atoms[p].data());
                else resetOutputSequence (atoms[p].data(), atomCapacity (p));
            }
            else if (port.type == PortInfo::Type::control && port.input && portParameter[p] < 0)
            {
                if (port.designation == LV2_CORE__freeWheeling) control[p] = freeWheeling;
                else if (port.designation == LV2_PARAMETERS__sampleRate) control[p] = (float) instanceRate;
            }
        }
        descriptor->run (instance, (std::uint32_t) frames);
        if (worker) worker->endRun();
        outputValues[(std::size_t) latencyPort].store (control[(std::size_t) latencyPort], std::memory_order_relaxed);
        if (descriptor->deactivate) descriptor->deactivate (instance);
        if (descriptor->activate) descriptor->activate (instance);
    }
    bool prepareReplacesInstance (double rate, int block) const override
    {
        return std::abs (rate - instanceRate) > 0.5 || block > instanceBlock;
    }
    void release() override
    {
        if (active && descriptor->deactivate) descriptor->deactivate (instance);
        active = false;
    }
    void reset() override
    {
        // LV2 has no reset of its own; deactivating and activating again is what it says to do.
        if (! active) return;
        if (descriptor->deactivate) descriptor->deactivate (instance);
        if (descriptor->activate) descriptor->activate (instance);
        positionDue = true;
    }
    void setNonRealtime (bool offline) override { freeWheeling = offline ? 1.0f : 0.0f; }

    void idle() override
    {
       #if defined (__linux__)
        std::erase_if (closingGuis, [] (pid_t pid)
        {
            const auto result = waitpid (pid, nullptr, WNOHANG);
            return result == pid || (result < 0 && errno == ECHILD);
        });
       #endif
        if (editor != nullptr) editor->idle();
    }

    void process (ProcessCall& call) override
    {
        audioThread.store (std::this_thread::get_id(), std::memory_order_relaxed);
        const int frames = call.frames;
        if (! active || frames <= 0 || frames > maxBlock || frames > instanceBlock || call.f32 == nullptr)
        {
            for (int c = 0; c < call.channels; ++c) if (call.f32) std::fill_n (call.f32[c], std::max (0, frames), 0.0f);
            if (call.midiOut) call.midiOut->clear();
            return;
        }

        // Control inputs. A parameter with a timed edit in this block gets it at its sample, below;
        // any other whose value has moved (the UI, the message thread) takes it from the start.
        ++blockCount;
        for (const auto& change : call.parameters)
            if (change.index < parameterPort.size()) timedIn[change.index] = blockCount;
        for (std::size_t i = 0; i < parameterPort.size(); ++i)
        {
            if (timedIn[i] == blockCount) continue;
            const auto v = getValue (i);
            if (v != applied[i])
            {
                applied[i] = v;
                control[parameterPort[i]] = denormalise (info.ports[parameterPort[i]], v);
            }
        }
        for (std::size_t p = 0; p < info.ports.size(); ++p)
        {
            const auto& port = info.ports[p];
            if (port.type != PortInfo::Type::control || ! port.input || portParameter[p] >= 0) continue;
            if (port.designation == LV2_CORE__freeWheeling) control[p] = freeWheeling;
            else if (port.designation == LV2_PARAMETERS__sampleRate) control[p] = (float) instanceRate;
            else if (port.designation == LV2_TIME__beatsPerMinute && call.transport.hasBpm) control[p] = (float) call.transport.bpm;
            else if (port.designation == LV2_TIME__speed) control[p] = call.transport.playing ? 1.0f : 0.0f;
        }

        // Audio and CV inputs; atom inputs get the transport, the UI's messages and the block's MIDI.
        int inputRow = 0;
        for (std::size_t p = 0; p < info.ports.size(); ++p)
        {
            const auto& port = info.ports[p];
            if (port.type == PortInfo::Type::audio && port.input)
            {
                auto& buffer = audio[p];
                if (inputRow < call.channels) std::copy_n (call.f32[inputRow], frames, buffer.data());
                else std::fill_n (buffer.data(), frames, 0.0f);
                ++inputRow;
            }
            else if (port.type == PortInfo::Type::cv && port.input)
                std::fill_n (audio[p].data(), frames, 0.0f);
            else if (port.type == PortInfo::Type::atom)
            {
                if (port.input) resetInputSequence (atoms[p].data());
                else resetOutputSequence (atoms[p].data(), atomCapacity (p));
            }
        }
        sendPosition (call.transport, frames);
        fromUi.drain ([this] (std::uint32_t port, const std::uint8_t* data, std::uint32_t size)
        {
            if (port >= info.ports.size() || info.ports[port].type != PortInfo::Type::atom || ! info.ports[port].input || size < sizeof (LV2_Atom)) return;
            const auto* atom = reinterpret_cast<const LV2_Atom*> (data);
            if (sizeof (LV2_Atom) + atom->size > size) return;
            appendEvent (atoms[port].data(), atomCapacity (port), 0, atom->type, atom + 1, atom->size);
        }, true);
        if (midiInPort >= 0 && call.midiIn != nullptr)
            for (const auto event : *call.midiIn)
                appendEvent (atoms[(std::size_t) midiInPort].data(), atomCapacity ((std::size_t) midiInPort),
                             std::clamp (event.time, 0, frames - 1), urids().midiEvent, event.data, (std::uint32_t) event.size);

        // The runs: one for the block, or one from each sample a timed edit falls on. Each run sees
        // the audio from its own first sample, and the atom events that fall within it.
        const auto last = (std::uint32_t) frames - 1;
        bool split = false;
        for (const auto& change : call.parameters)
            if (change.index < parameterPort.size() && change.sampleOffset > 0) split = true;
        if (split)
            for (std::size_t p = 0; p < info.ports.size(); ++p)
                if (info.ports[p].type == PortInfo::Type::atom && info.ports[p].input)
                    std::copy (atoms[p].begin(), atoms[p].end(), atomStage[p].begin());

        if (call.midiOut) call.midiOut->clear();
        const bool uiOpen = editorOpen.load (std::memory_order_relaxed);
        for (std::uint32_t start = 0; start < (std::uint32_t) frames;)
        {
            auto end = (std::uint32_t) frames;
            for (const auto& change : call.parameters)
            {
                if (change.index >= parameterPort.size()) continue;
                const auto at = std::min (change.sampleOffset, last);
                if (at == start)
                {
                    const auto v = std::clamp (change.value, 0.0f, 1.0f);
                    storeValue (change.index, v);
                    applied[change.index] = v;
                    control[parameterPort[change.index]] = denormalise (info.ports[parameterPort[change.index]], v);
                }
                else if (at > start) end = std::min (end, at);
            }
            if (split) connectRun (start, end);

            if (worker) worker->deliverResponses();
            descriptor->run (instance, end - start);
            if (worker) worker->endRun();

            // MIDI out; output controls for the UI and the latency; atom outputs for the UI.
            for (std::size_t p = 0; p < info.ports.size(); ++p)
            {
                const auto& port = info.ports[p];
                if (port.type == PortInfo::Type::control && ! port.input)
                    outputValues[p].store (control[p], std::memory_order_relaxed);
                if (port.type != PortInfo::Type::atom || port.input) continue;
                forEachEvent (atoms[p].data(), atomCapacity (p), [&] (const LV2_Atom_Event& event)
                {
                    if (event.body.type == urids().midiEvent && call.midiOut != nullptr && event.body.size > 0)
                        call.midiOut->add ((int) std::clamp<std::int64_t> (event.time.frames + start, 0, last),
                                           reinterpret_cast<const std::uint8_t*> (&event.body + 1), (int) event.body.size);
                    if (uiOpen)
                        toUi.push ((std::uint32_t) p, &event.body, (std::uint32_t) (sizeof (LV2_Atom) + event.body.size), true);
                });
            }
            start = end;
        }
        if (split) connectRun (0, 0);

        // Audio outputs to the call's rows.
        int outputRow = 0;
        for (std::size_t p = 0; p < info.ports.size() && outputRow < call.channels; ++p)
            if (info.ports[p].type == PortInfo::Type::audio && ! info.ports[p].input)
                std::copy_n (audio[p].data(), frames, call.f32[outputRow++]);
        for (; outputRow < call.channels; ++outputRow) std::fill_n (call.f32[outputRow], frames, 0.0f);
    }

    std::unique_ptr<HostedEditor> createEditor (std::function<void (int, int)> resized) override
    {
        const auto* ui = selectedUi;
        if (ui == nullptr) return {};
        return std::make_unique<Lv2Editor> (*this, *ui, std::move (resized));
    }

    // -- What the editor reaches -----------------------------------------------------------------

    const lv2::PluginInfo& pluginInfo() const noexcept { return info; }
    LV2_Handle instanceHandle() const noexcept { return instance; }
    const LV2_Descriptor* pluginDescriptor() const noexcept { return descriptor; }
    double rate() const noexcept { return instanceRate; }

    void editorOpened (Lv2Editor* e)
    {
        editor = e;
        sentToUi.assign (info.ports.size(), std::numeric_limits<float>::quiet_NaN());
        editorOpen.store (e != nullptr);
    }

    /** Message thread: control values the UI has not seen, and atom events from the plug-in. */
    void feedEditor (Lv2Editor& e)
    {
        for (std::size_t p = 0; p < info.ports.size(); ++p)
        {
            const auto& port = info.ports[p];
            if (port.type != PortInfo::Type::control || ! e.hears ((std::uint32_t) p)) continue;
            float value;
            if (port.input) value = portParameter[p] >= 0 ? denormalise (port, getValue ((std::size_t) portParameter[p])) : control[p];
            else value = outputValues[p].load (std::memory_order_relaxed);
            if (value == sentToUi[p]) continue;
            sentToUi[p] = value;
            e.portEvent ((std::uint32_t) p, sizeof (float), 0, &value);
        }
        const auto events = toUi.take();
        forEachRecord (events, [&e] (std::uint32_t port, const std::uint8_t* data, std::uint32_t size)
                       { if (e.hears (port)) e.portEvent (port, size, urids().eventTransfer, data); });
    }

    /** The UI subscribed to `port` again: its value is sent at the next feed, seen or not. */
    void resendToUi (std::uint32_t port)
    {
        if (port < sentToUi.size()) sentToUi[port] = std::numeric_limits<float>::quiet_NaN();
    }

    void touchFromUi (std::uint32_t port, bool grabbed)
    {
        if (port < portParameter.size() && portParameter[port] >= 0)
            storeGesture (static_cast<std::size_t> (portParameter[port]), grabbed);
    }

    /** From the UI: a control value, or an atom for an input port. */
    void writeFromUi (std::uint32_t port, std::uint32_t size, std::uint32_t protocol, const void* buffer)
    {
        if (port >= info.ports.size() || buffer == nullptr) return;
        if (protocol == 0 && size == sizeof (float))
        {
            float value;
            std::memcpy (&value, buffer, sizeof (float));
            if (port < sentToUi.size()) sentToUi[port] = value;  // instantiate may write before editorOpened
            if (portParameter[port] >= 0)
                setValueFromHost ((std::size_t) portParameter[port], normalise (info.ports[port], value));
        }
        else if (protocol == urids().eventTransfer && size >= sizeof (LV2_Atom))
            fromUi.push (port, buffer, size, false);
    }

private:
    static bool hostSetPort (const PortInfo& port)
    {
        return port.designation == LV2_CORE__freeWheeling || port.designation == LV2_PARAMETERS__sampleRate
            || port.designation == LV2_TIME__beatsPerMinute || port.designation == LV2_TIME__speed;
    }

    std::pair<float, float> range (const PortInfo& port) const
    {
        auto lo = port.hasMinimum ? port.minimum : 0.0f;
        auto hi = port.hasMaximum ? port.maximum : 1.0f;
        if (port.toggled) { lo = 0.0f; hi = 1.0f; }
        if (port.sampleRateScaled) { lo *= (float) instanceRateOr(); hi *= (float) instanceRateOr(); }
        return { lo, hi };
    }
    double instanceRateOr() const { return instanceRate > 0 ? instanceRate : initialRate; }

    float normalise (const PortInfo& port, float raw) const
    {
        if (port.enumeration && port.scalePoints.size() > 1)
        {
            std::size_t best = 0;
            for (std::size_t i = 1; i < port.scalePoints.size(); ++i)
                if (std::abs (port.scalePoints[i].value - raw) < std::abs (port.scalePoints[best].value - raw)) best = i;
            return (float) best / (float) (port.scalePoints.size() - 1);
        }
        const auto [lo, hi] = range (port);
        if (! (hi > lo)) return 0.0f;
        if (port.logarithmic && lo > 0.0f)
            return std::clamp (std::log (std::max (raw, lo) / lo) / std::log (hi / lo), 0.0f, 1.0f);
        return std::clamp ((raw - lo) / (hi - lo), 0.0f, 1.0f);
    }

    float denormalise (const PortInfo& port, float v) const
    {
        v = std::clamp (v, 0.0f, 1.0f);
        if (port.enumeration && port.scalePoints.size() > 1)
            return port.scalePoints[(std::size_t) std::lround (v * (float) (port.scalePoints.size() - 1))].value;
        const auto [lo, hi] = range (port);
        float raw = (port.logarithmic && lo > 0.0f && hi > lo) ? lo * std::pow (hi / lo, v) : lo + v * (hi - lo);
        if (port.toggled) raw = v >= 0.5f ? 1.0f : 0.0f;
        else if (port.integer) raw = std::round (raw);
        return raw;
    }

    static std::string unitSuffix (const std::string& unit)
    {
        static const std::unordered_map<std::string, std::string> suffixes {
            { "db", " dB" }, { "hz", " Hz" }, { "khz", " kHz" }, { "mhz", " MHz" }, { "ms", " ms" }, { "s", " s" },
            { "pc", "%" }, { "bpm", " BPM" }, { "cent", " ct" }, { "semitone12TET", " st" }, { "degree", " deg" },
            { "min", " min" }, { "frame", " frames" }, { "beat", " beats" }, { "bar", " bars" }, { "m", " m" }, { "cm", " cm" }
        };
        const auto cut = unit.find ('#');
        if (cut == std::string::npos) return {};
        const auto found = suffixes.find (unit.substr (cut + 1));
        return found != suffixes.end() ? found->second : std::string();
    }

    static std::string lowerExtensionOf (const fs::path& file)
    {
        auto text = utf8OfPath (file.extension());
        if (! text.empty() && text[0] == '.') text.erase (0, 1);
        for (auto& c : text) c = (char) std::tolower ((unsigned char) c);
        return text;
    }

    static void putWord (Bytes& out, std::uint32_t v)
    {
        for (int shift = 0; shift < 32; shift += 8) out.push_back ((std::uint8_t) (v >> shift));
    }
    static void putText (Bytes& out, const std::string& text)
    {
        putWord (out, (std::uint32_t) text.size());
        out.insert (out.end(), text.begin(), text.end());
    }

    std::uint32_t atomCapacity (std::size_t port) const { return (std::uint32_t) (atoms[port].size() * sizeof (std::uint64_t)); }

    const LV2_State_Interface* stateInterface() const
    {
        return descriptor->extension_data ? static_cast<const LV2_State_Interface*> (descriptor->extension_data (LV2_STATE__interface)) : nullptr;
    }

    /** Port values and properties into the plug-in: a preset, our saved state, the default state. */
    bool applyPresetData (const lv2::PresetData& data)
    {
        for (const auto& value : data.ports)
            for (std::size_t i = 0; i < parameterPort.size(); ++i)
                if (info.ports[parameterPort[i]].symbol == value.symbol)
                {
                    const auto normalised = normalise (info.ports[parameterPort[i]], value.value);
                    storeValue (i, normalised);
                    // Into the port as well, so that a plug-in reading its controls in restore() sees them.
                    control[parameterPort[i]] = denormalise (info.ports[parameterPort[i]], normalised);
                    applied[i] = normalised;
                    break;
                }
        if (data.properties.empty()) return true;
        const auto* state = stateInterface();
        if (state == nullptr || state->restore == nullptr) return ! data.ports.empty();
        struct Lookup
        {
            const lv2::PresetData* data;
            std::vector<LV2_URID> keys, types;
        } lookup { &data, {}, {} };
        for (const auto& property : data.properties)
        {
            lookup.keys.push_back (urid (property.key.c_str()));
            lookup.types.push_back (urid (property.type.c_str()));
        }
        const auto status = state->restore (instance, [] (LV2_State_Handle h, std::uint32_t key, std::size_t* size,
                                                          std::uint32_t* type, std::uint32_t* flags) -> const void*
        {
            const auto& l = *static_cast<const Lookup*> (h);
            for (std::size_t i = 0; i < l.keys.size(); ++i)
                if (l.keys[i] == key)
                {
                    const auto& value = l.data->properties[i].value;
                    if (size) *size = value.size();
                    if (type) *type = l.types[i];
                    if (flags) *flags = LV2_STATE_IS_POD | LV2_STATE_IS_PORTABLE;
                    return value.data();
                }
            return nullptr;
        }, &lookup, LV2_STATE_IS_POD | LV2_STATE_IS_PORTABLE, stateFeatures());
        return status == LV2_STATE_SUCCESS;
    }

    /** A split block's run from `start` to `end`: the audio and CV ports moved on to `start`, the
        atom inputs given the staged events that fall in the run (in its own time), the atom
        outputs emptied. connectRun (0, 0) puts the audio ports back at their buffers' starts. */
    void connectRun (std::uint32_t start, std::uint32_t end)
    {
        for (std::size_t p = 0; p < info.ports.size(); ++p)
        {
            const auto& port = info.ports[p];
            if (port.type == PortInfo::Type::audio || port.type == PortInfo::Type::cv)
                descriptor->connect_port (instance, port.index, audio[p].data() + start);
            else if (port.type == PortInfo::Type::atom && end > start)
            {
                if (! port.input) { resetOutputSequence (atoms[p].data(), atomCapacity (p)); continue; }
                resetInputSequence (atoms[p].data());
                forEachEvent (atomStage[p].data(), atomCapacity (p), [&] (const LV2_Atom_Event& event)
                {
                    if (event.time.frames >= (std::int64_t) start && event.time.frames < (std::int64_t) end)
                        appendEvent (atoms[p].data(), atomCapacity (p), event.time.frames - start,
                                     event.body.type, &event.body + 1, event.body.size);
                });
            }
        }
    }

    /** The transport into the time port, as a time:Position at the block's start, when it has
        changed from what the plug-in would have worked out by counting samples. */
    void sendPosition (const TransportInfo& t, int frames)
    {
        if (timePort < 0) return;
        const auto numerator = std::max (1, t.timeSigNumerator), denominator = std::max (1, t.timeSigDenominator);
        bool due = positionDue || t.playing != sent.playing || t.hasBpm != sent.hasBpm || (t.hasBpm && t.bpm != sent.bpm)
                || numerator != sent.numerator || denominator != sent.denominator
                || t.hasPpq != sent.hasPpq || t.hasSamplePosition != sent.hasSample;
        // A jump: the position is not where the last one, run on, would be (to within a sample).
        if (! due && t.hasSamplePosition && t.samplePosition != sent.nextSample) due = true;
        if (! due && t.hasPpq)
        {
            const auto sampleInQuarters = t.hasBpm && instanceRate > 0 ? t.bpm / (60.0 * instanceRate) : 0.0;
            if (std::abs (t.ppqPosition - sent.nextPpq) > sampleInQuarters + 1.0e-9) due = true;
        }

        const auto quartersPerBlock = t.playing && t.hasBpm && instanceRate > 0 ? frames * t.bpm / (60.0 * instanceRate) : 0.0;
        sent = { t.playing, t.hasBpm, t.hasPpq, t.hasSamplePosition, t.bpm, numerator, denominator,
                 t.ppqPosition + quartersPerBlock, t.samplePosition + (t.playing ? frames : 0) };
        if (! due) return;
        positionDue = false;

        const auto& u = urids();
        ObjectBody position (u.position);
        if (t.hasSamplePosition) position.add<std::int64_t> (u.frame, u.atomLong, t.samplePosition);
        position.add<float> (u.speed, u.atomFloat, t.playing ? 1.0f : 0.0f);
        if (t.hasBpm) position.add<float> (u.bpm, u.atomFloat, (float) t.bpm);
        if (t.hasPpq)
        {
            // The host counts quarter notes; LV2 counts beats of the meter's unit, and bars of them.
            const auto beats = t.ppqPosition * denominator / 4.0;
            const auto bar = std::floor (beats / numerator);
            position.add<std::int64_t> (u.bar, u.atomLong, (std::int64_t) bar);
            position.add<float> (u.barBeat, u.atomFloat, (float) (beats - bar * numerator));
            position.add<double> (u.beat, u.atomDouble, beats);
        }
        position.add<float> (u.beatsPerBar, u.atomFloat, (float) numerator);
        position.add<std::int32_t> (u.beatUnit, u.atomInt, denominator);
        appendEvent (atoms[(std::size_t) timePort].data(), atomCapacity ((std::size_t) timePort), 0, u.object, position.data(), position.size());
    }

    // -- The instance --------------------------------------------------------------------------

    void instantiate (double rate, int block)
    {
        const auto& u = urids();
        blockMin = 1;
        blockMax = block;
        sequenceBytes = (int) atomBufferBytes;
        sampleRateOption = (float) rate;
        options = {
            { LV2_OPTIONS_INSTANCE, 0, u.minBlock, sizeof (int32_t), u.atomInt, &blockMin },
            { LV2_OPTIONS_INSTANCE, 0, u.maxBlock, sizeof (int32_t), u.atomInt, &blockMax },
            { LV2_OPTIONS_INSTANCE, 0, u.nominalBlock, sizeof (int32_t), u.atomInt, &blockMax },
            { LV2_OPTIONS_INSTANCE, 0, u.sequenceSize, sizeof (int32_t), u.atomInt, &sequenceBytes },
            { LV2_OPTIONS_INSTANCE, 0, u.sampleRate, sizeof (float), u.atomFloat, &sampleRateOption },
            { LV2_OPTIONS_INSTANCE, 0, 0, 0, 0, nullptr }
        };

        featureList.clear();
        featureList.push_back ({ LV2_URID__map, &UridMap::instance().mapFeature });
        featureList.push_back ({ LV2_URID__unmap, &UridMap::instance().unmapFeature });
        featureList.push_back ({ LV2_OPTIONS__options, options.data() });
        featureList.push_back ({ LV2_WORKER__schedule, &scheduleFeature });
        featureList.push_back ({ LV2_LOG__log, &logFeature });
        featureList.push_back ({ LV2_STATE__mapPath, &mapPathFeature });
        featureList.push_back ({ LV2_STATE__makePath, &makePathFeature });
        featureList.push_back ({ LV2_STATE__freePath, &freePathFeature });
        for (const auto& marker : markerFeatures())
            featureList.push_back ({ marker.c_str(), nullptr });
        featurePointers.clear();
        for (auto& f : featureList) featurePointers.push_back (&f);
        featurePointers.push_back (nullptr);

        instance = descriptor->instantiate (descriptor, rate, bundlePathText (info.bundle).c_str(), featurePointers.data());
        if (instance == nullptr)
            throw std::runtime_error ("The LV2 plug-in would not instantiate: " + info.uri);
        instanceRate = rate;
        instanceBlock = block;

        // Every port connected to a buffer of ours, for the life of the instance.
        control.assign (info.ports.size(), 0.0f);
        audio.assign (info.ports.size(), {});
        atoms.assign (info.ports.size(), {});
        atomStage.assign (info.ports.size(), {});
        for (std::size_t p = 0; p < info.ports.size(); ++p)
        {
            const auto& port = info.ports[p];
            void* buffer = nullptr;
            switch (port.type)
            {
                case PortInfo::Type::control:
                    control[p] = port.hasDefault ? port.defaultValue : (port.hasMinimum ? port.minimum : 0.0f);
                    buffer = &control[p];
                    break;
                case PortInfo::Type::audio:
                case PortInfo::Type::cv:
                    audio[p].assign ((std::size_t) block, 0.0f);
                    buffer = audio[p].data();
                    break;
                case PortInfo::Type::atom:
                    atoms[p].assign ((std::max (atomBufferBytes, port.minimumSize) + 7) / 8, 0);
                    if (port.input) atomStage[p].assign (atoms[p].size(), 0);
                    if (port.input) resetInputSequence (atoms[p].data());
                    else resetOutputSequence (atoms[p].data(), atomCapacity (p));
                    buffer = atoms[p].data();
                    break;
                case PortInfo::Type::other:
                    break;
            }
            descriptor->connect_port (instance, port.index, buffer);
        }
        std::fill (applied.begin(), applied.end(), -1.0f);
        positionDue = true;

        if (descriptor->extension_data)
            if (const auto* iface = static_cast<const LV2_Worker_Interface*> (descriptor->extension_data (LV2_WORKER__interface)); iface && iface->work)
                worker = std::make_unique<WorkerThread> (*iface, instance);

        if (defaultState.found) applyPresetData (defaultState);
    }

    void destroyInstance()
    {
        worker.reset();
        if (instance != nullptr && descriptor->cleanup) descriptor->cleanup (instance);
        instance = nullptr;
    }

    // -- State features ------------------------------------------------------------------------

    const fs::path& scratchFolder()
    {
        if (scratch.empty())
        {
            static std::atomic<int> counter { 0 };
            std::error_code error;
            scratch = fs::temp_directory_path (error) / ("hostage-lv2-" + std::to_string (counter++) + "-" + std::to_string ((std::uintptr_t) this));
            fs::create_directories (scratch, error);
        }
        return scratch;
    }

    const LV2_Feature* const* stateFeatures()
    {
        stateFeatureList[0] = { LV2_STATE__mapPath, &mapPathFeature };
        stateFeatureList[1] = { LV2_STATE__makePath, &makePathFeature };
        stateFeatureList[2] = { LV2_STATE__freePath, &freePathFeature };
        stateFeatureList[3] = { LV2_WORKER__schedule, &scheduleFeature };
        stateFeatureList[4] = { LV2_URID__map, &UridMap::instance().mapFeature };
        for (std::size_t i = 0; i < 5; ++i) stateFeaturePointers[i] = &stateFeatureList[i];
        stateFeaturePointers[5] = nullptr;
        return stateFeaturePointers;
    }

    LV2_State_Map_Path mapPathFeature { this,
        [] (LV2_State_Map_Path_Handle, const char* absolute) { return copyText (absolute ? absolute : ""); },
        [] (LV2_State_Map_Path_Handle h, const char* abstract) -> char*
        {
            // Paths are kept absolute (a preset's are made so when it is read); a relative one is
            // taken to be under this instance's scratch folder, where makePath puts files.
            const auto path = pathOfUtf8 (abstract ? abstract : "");
            if (path.is_absolute()) return copyText (utf8OfPath (path));
            return copyText (utf8OfPath (static_cast<Lv2Plugin*> (h)->scratchFolder() / path));
        } };
    LV2_State_Make_Path makePathFeature { this, [] (LV2_State_Make_Path_Handle h, const char* path) -> char*
    {
        const auto full = static_cast<Lv2Plugin*> (h)->scratchFolder() / pathOfUtf8 (path ? path : "").relative_path();
        std::error_code error;
        fs::create_directories (full.parent_path(), error);
        return copyText (utf8OfPath (full));
    } };
    LV2_State_Free_Path freePathFeature { this, [] (LV2_State_Free_Path_Handle, char* path) { std::free (path); } };
    LV2_Worker_Schedule scheduleFeature { this, [] (LV2_Worker_Schedule_Handle h, std::uint32_t size, const void* data)
    {
        auto& self = *static_cast<Lv2Plugin*> (h);
        if (! self.worker) return LV2_WORKER_ERR_UNKNOWN;
        if (std::this_thread::get_id() == self.audioThread.load (std::memory_order_relaxed) && self.active)
            return self.worker->scheduleFromAudio (size, data) ? LV2_WORKER_SUCCESS : LV2_WORKER_ERR_NO_SPACE;
        self.worker->workNow (size, data);
        return LV2_WORKER_SUCCESS;
    } };

    lv2::PluginInfo info;
    const lv2::UiInfo* const selectedUi = preferredUi (info);
    SharedLibrary library;
    const LV2_Descriptor* descriptor = nullptr;
    LV2_Handle instance = nullptr;
    double instanceRate = 0.0;
    int instanceBlock = 0, maxBlock = 0;
    bool active = false;
    float freeWheeling = 0.0f;
    std::atomic<std::thread::id> audioThread {};

    std::vector<LV2_Options_Option> options;
    std::int32_t blockMin = 1, blockMax = initialBlock, sequenceBytes = (std::int32_t) atomBufferBytes;
    float sampleRateOption = (float) initialRate;
    std::vector<LV2_Feature> featureList;
    std::vector<const LV2_Feature*> featurePointers;
    LV2_Feature stateFeatureList[5] {};
    const LV2_Feature* stateFeaturePointers[6] {};
    fs::path scratch;
    std::unique_ptr<WorkerThread> worker;
    lv2::PresetData defaultState;

    std::vector<float> control;                       // by port: a control port's value
    std::vector<std::vector<float>> audio;            // by port: an audio or CV port's samples
    std::vector<std::vector<std::uint64_t>> atoms;    // by port: an atom port's sequence, 8-aligned
    std::vector<std::atomic<float>> outputValues;     // by port: a control output's last value
    std::vector<int> portParameter;                   // by port: its parameter, or -1
    std::vector<std::size_t> parameterPort;           // by parameter: its port
    std::vector<float> applied;                       // by parameter: the value last put in its port
    std::vector<std::uint32_t> timedIn;               // by parameter: the last block it had a timed edit in
    std::vector<std::vector<std::uint64_t>> atomStage;  // by port: an atom input's whole block, while it is run in pieces
    std::uint32_t blockCount = 0;
    int audioIn = 0, audioOut = 0, midiInPort = -1, midiOutPort = -1, latencyPort = -1, timePort = -1;
    int reportedLatency = -1;   // message thread only

    // The transport as last sent, and where it would be by the next block had nothing changed.
    struct SentPosition
    {
        bool playing = false, hasBpm = false, hasPpq = false, hasSample = false;
        double bpm = 0.0;
        int numerator = 4, denominator = 4;
        double nextPpq = 0.0;
        std::int64_t nextSample = 0;
    } sent;
    bool positionDue = true;
    int program = 0;

    Lv2Editor* editor = nullptr;
    std::atomic<bool> editorOpen { false };
    std::vector<float> sentToUi;
    RecordQueue fromUi { 64 * 1024 }, toUi { 256 * 1024 };
};

// -- The editor's parts that need the plug-in ------------------------------------------------------

Lv2Editor::~Lv2Editor()
{
    if (shown && showInterface) showInterface->hide (handle);
   #if defined (__linux__)
    if (guiChild > 0)
    {
        const auto result = waitpid (guiChild, nullptr, WNOHANG);
        if (result == 0 || (result < 0 && errno == EINTR)) closingGuis.push_back (guiChild);
    }
   #endif
    if (shown && external && ! closed) external->hide (external);
    if (handle != nullptr) owner.editorOpened (nullptr);
    if (descriptor != nullptr && handle != nullptr && descriptor->cleanup) descriptor->cleanup (handle);
}

std::uint32_t Lv2Editor::subscribe (LV2UI_Feature_Handle h, std::uint32_t port, std::uint32_t protocol, bool on)
{
    auto& e = *static_cast<Lv2Editor*> (h);
    const auto& ports = e.owner.pluginInfo().ports;
    if (port >= ports.size()) return 1;
    const auto type = ports[port].type;
    const bool supported = (type == PortInfo::Type::control && protocol == 0)
                        || (type == PortInfo::Type::atom && protocol == urids().eventTransfer);
    if (! supported) return 1;
    if (e.muted.size() < ports.size()) e.muted.resize (ports.size(), false);
    e.muted[port] = ! on;
    if (on) e.owner.resendToUi (port);
    return 0;
}

void Lv2Editor::touch (LV2UI_Feature_Handle handle, std::uint32_t port, bool grabbed)
{
    static_cast<Lv2Editor*> (handle)->owner.touchFromUi (port, grabbed);
}

void Lv2Editor::write (LV2UI_Controller controller, std::uint32_t port, std::uint32_t size, std::uint32_t protocol, const void* buffer)
{
    static_cast<Lv2Editor*> (const_cast<void*> (controller))->owner.writeFromUi (port, size, protocol, buffer);
}

bool Lv2Editor::attach (std::uintptr_t parent)
{
    if (handle != nullptr) return true;
    auto library = std::make_unique<SharedLibrary>();
    std::string error;
    if (! library->open (ui.binary, error))
    {
        std::fprintf (stderr, "[lv2] the UI would not load: %s\n", error.c_str());
        return false;
    }
    using DescriptorFn = const LV2UI_Descriptor* (*) (std::uint32_t);
    const auto entry = reinterpret_cast<DescriptorFn> (library->symbol ("lv2ui_descriptor"));
    for (std::uint32_t i = 0; entry != nullptr && i < 4096; ++i)
    {
        const auto* d = entry (i);
        if (d == nullptr) break;
        if (d->URI != nullptr && ui.uri == d->URI) { descriptor = d; break; }
    }
    keepLibrary (std::move (library));
    if (descriptor == nullptr || descriptor->instantiate == nullptr) return false;

    portMapFeature.port_index = [] (LV2UI_Feature_Handle h, const char* symbol) -> std::uint32_t
    {
        const auto& ports = static_cast<Lv2Editor*> (h)->owner.pluginInfo().ports;
        for (const auto& port : ports)
            if (symbol != nullptr && port.symbol == symbol) return port.index;
        return LV2UI_INVALID_PORT_INDEX;
    };
    const auto* pluginDescriptor = owner.pluginDescriptor();
    dataAccess.data_access = pluginDescriptor->extension_data;
    rate = (float) owner.rate();
    const auto& u = urids();
    options = {
        { LV2_OPTIONS_INSTANCE, 0, u.sampleRate, sizeof (float), u.atomFloat, &rate },
        { LV2_OPTIONS_INSTANCE, 0, u.uiScale, sizeof (float), u.atomFloat, &scaleFactor },
        { LV2_OPTIONS_INSTANCE, 0, u.uiUpdateRate, sizeof (float), u.atomFloat, &updateRate },
        { LV2_OPTIONS_INSTANCE, 0, 0, 0, 0, nullptr }
    };
    const LV2_Feature parentFeature { LV2_UI__parent, reinterpret_cast<void*> (parent) };
    const LV2_Feature features[] {
        parentFeature,
        { LV2_UI__resize, &resizeFeature },
        { LV2_UI__portMap, &portMapFeature },
        { LV2_UI__portSubscribe, &subscribeFeature },
        { LV2_UI__touch, &touchFeature },
        { LV2_UI__idleInterface, nullptr },
        { LV2_UI__noUserResize, nullptr },
        { makeResidentUri, nullptr },
        { LV2_URID__map, &UridMap::instance().mapFeature },
        { LV2_URID__unmap, &UridMap::instance().unmapFeature },
        { LV2_INSTANCE_ACCESS_URI, owner.instanceHandle() },
        { LV2_DATA_ACCESS_URI, &dataAccess },
        { LV2_OPTIONS__options, options.data() },
        { LV2_LOG__log, &logFeature },
    };
    std::vector<const LV2_Feature*> pointers;
    const auto floating = opensItsOwnWindow (ui);
    externalHost.title = owner.pluginInfo().name.c_str();
    const LV2_Feature host { externalHostUri, &externalHost };
    const LV2_Feature legacy { legacyExternalUri, &externalHost };
    for (const auto& f : features)
        if (! floating || std::string_view (f.URI) != LV2_UI__parent) pointers.push_back (&f);
    if (floating && ! ui.type.empty())
    {
        pointers.push_back (&host);
        pointers.push_back (&legacy);
    }
    pointers.push_back (nullptr);

   #if defined (__linux__)
    const bool zyn = ui.uri == "http://zynaddsubfx.sourceforge.net#DPF_UI";
    if (zyn) previousChildren = guiChildren();
   #endif
    handle = descriptor->instantiate (descriptor, owner.pluginInfo().uri.c_str(), bundlePathText (ui.bundle).c_str(),
                                      &Lv2Editor::write, this, &widget, pointers.data());
    if (handle == nullptr) return false;
    if (! floating && widget != nullptr) nativeView::embed (reinterpret_cast<std::uintptr_t> (widget), parent);
    if (descriptor->extension_data)
    {
        idleInterface = static_cast<const LV2UI_Idle_Interface*> (descriptor->extension_data (LV2_UI__idleInterface));
        uiResize = static_cast<const LV2UI_Resize*> (descriptor->extension_data (LV2_UI__resize));
    }
    if (floating)
    {
        if (ui.type.empty())
        {
            if (! descriptor->extension_data || ! idleInterface || ! idleInterface->idle) return false;
            showInterface = static_cast<const LV2UI_Show_Interface*> (descriptor->extension_data (LV2_UI__showInterface));
            if (! showInterface || ! showInterface->show || ! showInterface->hide || showInterface->show (handle) != 0)
                return false;
        }
        else
        {
            external = static_cast<ExternalWidget*> (widget);
            if (! external || ! external->run || ! external->show || ! external->hide) return false;
            external->show (external);
        }
        shown = true;
       #if defined (__linux__)
        if (zyn)
        {
            launched = std::chrono::steady_clock::now();
            awaitingGui = true;
        }
       #endif
        if (closed) return false;
    }
    owner.editorOpened (this);
    owner.feedEditor (*this);
    return true;
}

void Lv2Editor::size (int& width, int& height)
{
    width = requestedWidth;
    height = requestedHeight;
    if ((width <= 0 || height <= 0) && widget != nullptr)
        nativeView::size (reinterpret_cast<std::uintptr_t> (widget), width, height);
    if (width <= 1 || height <= 1) { width = 640; height = 400; }
    width = std::clamp (width, 1, 8192);
    height = std::clamp (height, 1, 8192);
}

bool Lv2Editor::resizable()
{
    if (handle == nullptr || closed) return false;
    // A UI that says it has one size, or that only it changes its size, keeps it.
    for (const auto* list : { &ui.requiredFeatures, &ui.optionalFeatures })
        for (const auto& f : *list)
            if (f == LV2_UI__noUserResize || f == LV2_UI__fixedSize) return false;
    // Any other is told a new size through its own resize interface, or by its window resized.
    return (uiResize != nullptr && uiResize->ui_resize != nullptr) || widget != nullptr;
}

bool Lv2Editor::followFrameSize (int& width, int& height)
{
    if (width <= 0 || height <= 0 || ! resizable()) return false;
    width = std::min (width, 8192);
    height = std::min (height, 8192);
    // The UI's handle, as the specification says; one that refuses the size keeps its own.
    if (uiResize != nullptr && uiResize->ui_resize != nullptr && uiResize->ui_resize (handle, width, height) != 0)
        return false;
    requestedWidth = width;
    requestedHeight = height;
    // Its window is given the size too: a UI that took it has resized it already, and one with no
    // resize interface of its own learns it that way.
    if (widget != nullptr)
        nativeView::resize (reinterpret_cast<std::uintptr_t> (widget), width, height);
    return true;
}

void Lv2Editor::idle()
{
    if (handle == nullptr || closed) return;
   #if defined (__linux__)
    if (awaitingGui)
    {
        auto children = guiChildren();
        for (auto pid : previousChildren) children.erase (pid);
        if (children.size() == 1)
        {
            guiChild = *children.begin();
            awaitingGui = false;
        }
        else if (std::chrono::steady_clock::now() - launched >= std::chrono::seconds (2))
        {
            failed = true;
            return;
        }
    }
    if (guiChild > 0)
    {
        // Let Zyn's hide() do its own wait first. The next idle tick
        // collects the exit status if the plug-in left it behind.
        siginfo_t info {};
        const auto result = waitid (P_PID, static_cast<id_t> (guiChild), &info, WEXITED | WNOHANG | WNOWAIT);
        if (info.si_pid == guiChild || (result < 0 && errno == ECHILD))
        {
            failed = info.si_pid == guiChild && std::chrono::steady_clock::now() - launched < std::chrono::seconds (2)
                  && (info.si_code != CLD_EXITED || info.si_status != 0);
            if (result < 0) guiChild = 0;
            closed = true;
            return;
        }
    }
   #endif
    owner.feedEditor (*this);
    if (external) external->run (external);
    else if (idleInterface && idleInterface->idle && idleInterface->idle (handle) != 0)
        closed = true;
}

lv2::PluginInfo findPlugin (const fs::path& bundle, const std::string& pluginUri, bool withPresets)
{
    std::string error;
    auto plugins = lv2::readBundle (bundle, withPresets, error);
    for (auto& plugin : plugins)
        if (plugin.uri == pluginUri) return std::move (plugin);
    throw std::runtime_error (error.empty() ? "The LV2 bundle does not describe " + pluginUri : error);
}
} // namespace

std::string lv2::uiRefusal (const lv2::PluginInfo& info) { return refusalOf (info); }

std::vector<ScannedClass> scanLv2Bundle (const fs::path& bundle, std::string& error)
{
    std::vector<ScannedClass> found;
    std::string problem;
    const auto plugins = lv2::readBundle (bundle, false, problem);
    std::string refused;
    for (const auto& plugin : plugins)
    {
        std::vector<std::string> missing;
        for (const auto& feature : plugin.requiredFeatures)
            if (! suppliedFeature (feature)) missing.push_back (feature);
        if (! missing.empty())
        {
            refused += (refused.empty() ? "" : "; ") + plugin.name + " needs " + missing.front()
                     + (missing.size() > 1 ? " and " + std::to_string (missing.size() - 1) + " more" : "");
            continue;
        }
        auto& item = found.emplace_back();
        item.format = "LV2";
        item.classId = plugin.uri;
        item.file = utf8OfPath (plugin.bundle);
        item.name = plugin.name;
        item.vendor = plugin.vendor;
        item.version = plugin.version;
        item.isInstrument = plugin.instrument;
        // Its LV2 classes in the shape VST3 gives sub-categories ("Fx|ReverbPlugin"), as CLAP's are.
        item.category = plugin.instrument ? "Instrument" : "Fx";
        for (const auto& type : plugin.classes)
            if (const auto name = type.rfind ('#'); ! plugin.instrument && name != std::string::npos)
                item.category += "|" + type.substr (name + 1);
        // The identity is the URI itself (ceLv2Uri); this number only fills the attribute, as CLAP's.
        std::uint64_t hash = 14695981039346656037ull;
        for (const auto c : item.classId) { hash ^= (std::uint8_t) c; hash *= 1099511628211ull; }
        item.uniqueId = (std::uint32_t) hash;
        item.numInputs = plugin.audioInputs();
        item.numOutputs = plugin.audioOutputs();
    }
    if (found.empty())
        error = ! refused.empty() ? "HoSTage cannot host these LV2 plug-ins: " + refused : problem;
    return found;
}

std::unique_ptr<HostedPlugin> loadLv2 (const fs::path& bundle, const std::string& pluginUri, std::string& error)
{
    try
    {
        return std::make_unique<Lv2Plugin> (findPlugin (bundle, pluginUri, true));
    }
    catch (const std::exception& e)
    {
        error = e.what();
        return {};
    }
}

} // namespace conspire::host::worker
