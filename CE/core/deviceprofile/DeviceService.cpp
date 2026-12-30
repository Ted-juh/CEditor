#include "DeviceService.h"
#include "ControlChange.h"
#include "Decode.h"
#include "Dump.h"
#include "Identity.h"
#include "MidiCi.h"
#include "Request.h"
#include "SimulatedSynth.h"
#include <cv/Json.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <map>
#include <optional>
#include <mutex>
#include <set>

namespace conspire::device
{
namespace
{
using namespace wire;
using namespace cv;
using Packets = std::vector<Bytes>;
using Clock = std::chrono::steady_clock;
namespace fs = std::filesystem;

// A path as UTF-8. path.string() converts through the Windows code page, and throws for a
// character it has no byte for ("♯" in a folder name, say); u8string() never does.
static std::string utf8Path (const fs::path& p)
{
    const auto u = p.u8string();
    return std::string (u.begin(), u.end());
}

const std::map<std::string, std::string, std::less<>> replies {
    {"listMidiInputs","midiInputsListed"}, {"listMidiDestinations","midiDestinationsListed"},
    {"setDeviceRoleMapping","deviceRoleMappingSet"}, {"getDeviceSessionState","deviceSessionState"},
    {"getDeviceTransportCapabilities","deviceTransportCapabilities"}, {"getDeviceDiagnostics","deviceDiagnostics"},
    {"getDeviceRuntimeState","deviceRuntimeState"}, {"getMidiMonitorEvents","midiMonitorEvents"},
    {"clearMidiMonitorEvents","midiMonitorEvents"}, {"startDeviceSync","deviceSyncStarted"},
    {"startPresetListScan","presetListScanStarted"}, {"getPresetListScans","presetListScans"},
    {"cancelPresetListScan","presetListScanUpdated"}, {"parseDumpMessage","dumpMessageParsed"},
    {"ingestIncomingMidiMessage","incomingMidiIngested"}, {"compileParameterMessage","midiPreview"},
    {"setDeviceParameter","deviceParameterSet"}, {"compileRawMidiAction","rawMidiPreview"},
    {"triggerRawMidiAction","rawMidiActionTriggered"}, {"listDeviceProfiles","deviceProfilesListed"},
    {"listProfileParameters","profileParametersListed"}, {"getProfileParameterDetail","profileParameterDetail"},
    {"importDeviceProfile","deviceProfileImported"}, {"getDeviceProfileSource","deviceProfileSource"},
    {"validateDeviceProfileSource","deviceProfileSourceValidated"}, {"saveDeviceProfileSource","deviceProfileSourceSaved"},
    {"saveProfileParameterDetail","profileParameterDetailSaved"}, {"runDeviceProfileTests","deviceProfileTestsFinished"},
    {"overrideDeviceIdentityMismatch","deviceIdentityOverride"}, {"requestMidiCiDiscovery","midiCiDiscoveryStarted"},
    {"setMidiCiProfile","midiCiProfileSet"}, {"ciCommand","ciCommandAnswered"},
    {"startBulkDumpSend","bulkDumpSendStarted"}, {"cancelBulkDumpSend","bulkDumpSendUpdated"},
    {"getBulkDumpSends","bulkDumpSends"}
};

Object fields (std::initializer_list<std::pair<std::string, Value>> entries)
{
    Object o;
    for (auto& [key, value] : entries) o.set (key, value);
    return o;
}

const Object& sub (const Object& o, std::string_view key)
{
    static const Object empty;
    auto* v = o.find (key);
    return v ? v->asObject() : empty;
}

const Object& lookup (const Object& o, std::string_view list, std::string_view id)
{
    for (const auto& v : required (o, list).asArray())
        if (text (v.asObject(), "id") == id) return v.asObject();
    throw Error ("Unknown " + std::string (list) + " id: " + std::string (id));
}

std::string isoNow()
{
    using namespace std::chrono;
    auto now = system_clock::now();
    auto ms = duration_cast<milliseconds> (now.time_since_epoch()).count() % 1000;
    auto t = system_clock::to_time_t (now);
    std::tm utc {};
   #if defined(_WIN32)
    gmtime_s (&utc, &t);
   #else
    gmtime_r (&t, &utc);
   #endif
    char text[64];
    std::snprintf (text, sizeof (text), "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", utc.tm_year + 1900, utc.tm_mon + 1,
                   utc.tm_mday, utc.tm_hour, utc.tm_min, utc.tm_sec, int (ms));
    return text;
}

std::string messageType (View bytes)
{
    if (bytes.empty()) return "unknown";
    switch (bytes.front() >> 4)
    {
        case 8: return "noteOff";
        case 9: return "noteOn";
        case 10: return "polyPressure";
        case 11: return "cc";
        case 12: return "programChange";
        case 13: return "channelPressure";
        case 14: return "pitchBend";
        default: return bytes.front() == 240 ? "sysex" : "system";
    }
}

std::string hex (View bytes)
{
    constexpr auto digits = "0123456789ABCDEF";
    std::string result;
    for (auto b : bytes)
    {
        if (!result.empty()) result += ' ';
        result += digits[b >> 4];
        result += digits[b & 15];
    }
    return result;
}

// What the monitor keeps of a message: the first bytes, and how many more there were. A dump can be
// megabytes, the monitor holds 500 entries and goes to the page as JSON.
constexpr std::size_t maxMonitorBytes = 256;

std::string monitorHex (View bytes)
{
    if (bytes.size() <= maxMonitorBytes) return hex (bytes);
    return hex (bytes.first (maxMonitorBytes)) + " ... (" + std::to_string (bytes.size() - maxMonitorBytes) + " more bytes)";
}

Packets parameterMessages (const Object& profile, std::string_view id, const Value& input)
{
    const auto& parameter = lookup (profile, "parameters", id);
    const auto& access = sub (parameter, "access");
    if (access.contains ("canWrite") && !required (access, "canWrite").asBool()) throw Error ("Read-only parameter");
    const auto& recipe = lookup (profile, "messageRecipes", text (parameter, "messageRecipe"));
    if (text (recipe, "kind") == "sysex") return { sysexBytes (profile, parameter, recipe, input) };
    Packets result;
    for (auto cc : controlChanges (profile, parameter, recipe, input)) result.emplace_back (cc.begin(), cc.end());
    return result;
}

Bytes request (const Object& profile, std::string_view id, const Object& vars)
{
    if (id == "identityRequest" || id == "identity")
    {
        auto bytes = identityRequestBytes (profile);
        return {bytes.begin(), bytes.end()};
    }
    return requestBytes (profile, lookup (profile, "requests", id), vars);
}

std::string lines (const Packets& packets)
{
    std::string result;
    for (auto& bytes : packets)
    {
        if (!result.empty()) result += '\n';
        result += hex (bytes);
    }
    return result;
}

void checkVector (const Object& profile, const Object& test)
{
    auto kind = text (test, "kind", "parameter");
    if (kind == "dumpParse" || kind == "identityReply")
    {
        auto bytes = parseHex (text (test, "inputHex"));
        auto result = kind == "dumpParse" ? dumpValues (profile, bytes) : identityReply (profile, bytes);
        for (auto& [key, value] : required (test, "expectedValues").asObject())
            if (required (result, key) != value) throw Error ("Mismatch in " + key);
        return;
    }
    auto actual = kind == "parameter"
        ? lines (parameterMessages (profile, text (test, "parameter"), required (test, "value")))
        : hex (request (profile, text (test, "request", kind), sub (test, "variables")));
    if (actual != text (test, "expectedHex")) throw Error ("Got " + actual);
}

std::string validate (const Object& profile)
{
    std::string id (text (profile, "id"));
    if (id.empty() || text (profile, "name").empty()) throw Error ("Expected profile id and name");
    if (auto* params = profile.find ("parameters"))
        for (auto& param : params->asArray())
        {
            if (text (param.asObject(), "id").empty()) throw Error ("Missing parameter id");
            auto recipe = text (param.asObject(), "messageRecipe");
            if (!recipe.empty()) lookup (profile, "messageRecipes", recipe);
        }
    return id;
}

struct Inbox
{
    std::mutex lock;
    Packets packets;
};

struct Mapping
{
    std::string profile;
    Object settings, state, scan;
    std::shared_ptr<Inbox> inbox = std::make_shared<Inbox>();
    std::unique_ptr<cm::MidiSystem::Input> input;
    std::unique_ptr<cm::MidiSystem::Output> output;
    std::string inputHandle, outputHandle;   // the live ports those are open on, so a remap can keep them
    // The "Simulated synth" destination: what is sent to it is answered into the inbox.
    std::unique_ptr<SimulatedSynth> simulator;
    Clock::time_point deadline {};
    // How far the slot a dump names lies from the slot the scan asked for, from the last answer
    // taken (a dump may count from 0 where the list counts from 1, or within its bank).
    std::optional<double> slotShift;
};

bool isMidiCi (View bytes)
{
    return bytes.size() > 4 && bytes[0] == 0xf0 && bytes[1] == 0x7e && bytes[3] == 0x0d;
}

// What a page sent, as text: a string as it is, a number or the like as JSON, nothing as "".
std::string said (const Object& o, std::string_view key)
{
    auto* v = o.find (key);
    if (v == nullptr || v->isNull()) return {};
    return v->isString() ? v->asString() : cv::write (*v);
}

bool truthy (const Value* v)
{
    return v != nullptr && (v->isBool() ? v->asBool() : v->isNumber() ? v->asNumber() != 0 : v->isString() && ! v->asString().empty());
}

std::uint32_t muidOf (const Object& o)
{
    auto* v = o.find ("muid");
    if (v == nullptr) return 0;
    // A MUID is 28 bits. A number outside what an integer holds must not be converted at all.
    if (v->isNumber())
    {
        const auto n = v->asNumber();
        return n >= 0 && n <= 4294967295.0 ? std::uint32_t (n) : 0;
    }
    if (v->isString()) try { return std::uint32_t (std::stoll (v->asString())); } catch (const std::exception&) {}
    return 0;
}

// A whole number the page sent, as a number or as text; the fallback when it sent none.
int whole (const Object& o, std::string_view key, int fallback)
{
    auto* v = o.find (key);
    if (v == nullptr || v->isNull()) return fallback;
    // Converting a number an int cannot hold (1e300, NaN) is undefined, so it is held to a range first.
    if (v->isNumber())
    {
        const auto n = v->asNumber();
        return n == n ? int (std::clamp (n, -2147483647.0, 2147483647.0)) : fallback;
    }
    if (v->isString()) try { return std::stoi (v->asString()); } catch (const std::exception&) {}
    return fallback;
}

double nowMs()
{
    return std::chrono::duration<double, std::milli> (Clock::now().time_since_epoch()).count();
}

constexpr int maxBulkBytes = 1024 * 1024;
constexpr int maxBulkChunkDelayMs = 60 * 1000;
// Roles are named by the page, and a name not met before is given an entry: no more than this many.
constexpr std::size_t maxRoles = 64;

// One chunk of a bulk dump send, and the send: what the page's bulkDumpSends list reads.
struct BulkChunk
{
    int index = 0, offset = 0;
    Bytes bytes;
    std::string status = "queued", error;
    double dueTimeMs = 0, sentAtMs = 0;
};

struct BulkSend
{
    std::string bulkSendId, deviceRole, profileId, label, status = "running", error, messageType = "sysex";
    int totalBytes = 0, sentBytes = 0, chunkSizeBytes = 256, chunkDelayMs = 50;
    int totalChunks = 0, sentChunks = 0, failedChunks = 0;
    bool cancelled = false, dryRun = true;
    int order = 0;             // counts up with each send started, so the newest of a role is known
    bool sysexOpen = false;    // an F0 has gone out and its F7 has not: nothing else may be sent between
    std::string expectedCollectionId, verificationStatus = "none", ackStatus = "none", ackHex, nakHex;
    int retriesRemaining = 0, retryCount = 0;
    Value dumpCollection;
    std::vector<BulkChunk> chunks;
    Bytes simulated;   // what the simulated synth has been sent and not yet read as whole messages

    // The counts and the status, from the chunks.
    void refresh()
    {
        totalChunks = int (chunks.size());
        sentChunks = failedChunks = sentBytes = 0;
        int pending = 0;
        bool previewOnly = totalChunks > 0;
        for (auto& chunk : chunks)
        {
            if (chunk.status == "sent") { ++sentChunks; sentBytes += int (chunk.bytes.size()); previewOnly = false; }
            else if (chunk.status == "error") { ++failedChunks; previewOnly = false; }
            else if (chunk.status == "preview") continue;
            else if (chunk.status != "cancelled") { ++pending; previewOnly = false; }
        }
        if (cancelled) status = "cancelled";
        else if (previewOnly) status = "preview";
        else if (pending <= 0 && totalChunks > 0) status = failedChunks > 0 ? "completeWithErrors" : "complete";
        else status = "running";
    }

    Value toValue() const
    {
        int pending = 0;
        Array list;
        for (auto& chunk : chunks)
        {
            if (chunk.status == "queued" || chunk.status == "running") ++pending;
            list.emplace_back (fields ({{"index", chunk.index}, {"offset", chunk.offset}, {"byteCount", int (chunk.bytes.size())},
                {"hex", hex (chunk.bytes)}, {"status", chunk.status}, {"error", chunk.error},
                {"dueTimeMs", chunk.dueTimeMs}, {"sentAtMs", chunk.sentAtMs}}));
        }
        return fields ({{"ok", failedChunks == 0 && error.empty()}, {"bulkSendId", bulkSendId}, {"deviceRole", deviceRole},
            {"profileId", profileId}, {"label", label}, {"status", status}, {"running", status == "running"},
            {"messageType", messageType}, {"totalBytes", totalBytes}, {"sentBytes", sentBytes},
            {"chunkSizeBytes", chunkSizeBytes}, {"chunkDelayMs", chunkDelayMs}, {"totalChunks", totalChunks},
            {"sentChunks", sentChunks}, {"failedChunks", failedChunks}, {"pendingChunks", pending},
            {"progress", totalBytes > 0 ? double (sentBytes) / double (totalBytes) : 0.0}, {"cancelled", cancelled},
            {"dryRun", dryRun}, {"error", error}, {"expectedCollectionId", expectedCollectionId},
            {"verificationStatus", verificationStatus}, {"ackStatus", ackStatus}, {"ackHex", ackHex}, {"nakHex", nakHex},
            {"retriesRemaining", retriesRemaining}, {"retryCount", retryCount}, {"dumpCollection", dumpCollection},
            {"chunks", list}});
    }
};

cm::LivePort selectPort (const std::vector<cm::LivePort>& ports, const Object& selection)
{
    for (auto& port : ports)
        if (port.handle == text (selection, "id")) return port;
    throw Error ("MIDI port is no longer available");
}
}

struct DeviceService::Impl
{
    cm::MidiSystem& midi;
    Emit emit;
    fs::path folder;
    std::map<std::string, Value> profiles;
    std::map<std::string, Mapping> roles;
    Array monitor, issues;
    int serial = 0;
    bool monitorChanged = false;
    std::int64_t monitorPublished = 0;           // the eventId of the newest entry the pages were sent
    int bulkOrder = 0;
    std::map<std::string, BulkSend> bulkSends;   // by bulkSendId: kept, as the page lists them, until replaced
    std::map<fs::path, fs::file_time_type> seen; // the user folder's files, as last read

    // MIDI-CI: one session a role, kept from one Discovery to the next, so the app keeps its MUID and
    // a device's subscriptions to it, and replies are heard whenever they come. Declared after the
    // roles, so each session says goodbye (invalidates its MUID) while its output is still open.
    struct CiDiscovery
    {
        Value token;
        std::string role;
        Clock::time_point deadline;
    };
    std::map<std::string, std::unique_ptr<MidiCiSession>> ci;
    std::vector<CiDiscovery> ciDiscoveries;
    std::map<std::string, std::pair<std::string, int>> ciSubscriptions;   // token -> role, subscription
    int ciNextToken = 1;
    // The Discovery screen's window (requestMidiCiDiscovery): devices reported once each.
    std::string ciRole;
    bool ciActive = false;
    Clock::time_point ciDeadline {};
    std::set<std::uint32_t> ciReported;

    Impl (cm::MidiSystem& system, Emit callback) : midi (system), emit (std::move (callback)) {}

    const Object& get (const std::string& id) const
    {
        if (!profiles.contains (id)) throw Error ("Unknown device profile: " + id);
        return profiles.at (id).asObject();
    }

    Object catalogue() const
    {
        Array list;
        for (auto& [id, value] : profiles)
        {
            Object entry;
            for (auto key : {"id","name","manufacturer","family","status","profileVersion","presetBrowser","startup","identity"})
                if (auto* field = value.asObject().find (key)) entry.set (key, *field);
            list.emplace_back (entry);
        }
        return fields ({{"profiles", list}});
    }

    void save (const std::string& id, const Value& value)
    {
        if (folder.empty()) throw Error ("No user profiles folder configured");
        if (id.empty() || id.find_first_not_of ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") != std::string::npos)
            throw Error ("Invalid profile file name");
        fs::create_directories (folder);
        auto path = folder / (id + ".mo-device.json");
        auto temp = path;
        temp += ".tmp";
        // Everything here runs on the page thread, so no other save is in progress: a temp file
        // found here was left by a save that failed, and is written over. A save that fails takes
        // its temp file with it, so it does not stand in the folder for good.
        std::ofstream file (temp, std::ios::binary | std::ios::trunc);
        file << cv::write (value);
        file.close();
        std::error_code failed;
        if (file) fs::rename (temp, path, failed);
        if (! file || failed)
        {
            std::error_code ignored;
            fs::remove (temp, ignored);
            throw Error ("Cannot write profile");
        }
        profiles[id] = value;
        std::error_code ignored;
        seen[path] = fs::last_write_time (path, ignored);
    }

    // A profile saved by another program into the user folder is seen at the next listing: each
    // file directly in the folder is read again only when it changed.
    void rescan()
    {
        std::error_code error;
        if (folder.empty() || !fs::is_directory (folder, error)) return;
        for (auto& entry : fs::directory_iterator (folder, fs::directory_options::skip_permission_denied, error))
        {
            if (!entry.is_regular_file (error) || !entry.path().filename().u8string().ends_with (u8".mo-device.json")) continue;
            auto time = entry.last_write_time (error);
            if (auto it = seen.find (entry.path()); it != seen.end() && it->second == time) continue;
            seen[entry.path()] = time;
            try
            {
                std::ifstream in (entry.path(), std::ios::binary);
                auto value = cv::parse (std::string {std::istreambuf_iterator<char> (in), {}});
                auto id = validate (value.asObject());
                profiles[id] = std::move (value);
            }
            catch (const std::exception& e) { issues.emplace_back (utf8Path (entry.path()) + ": " + e.what()); }
        }
    }

    Object edit (std::string_view event, const Object& p, const std::string& id, Object result)
    {
        if (event == "saveDeviceProfileSource" || event == "validateDeviceProfileSource" || event == "importDeviceProfile")
        {
            auto value = cv::parse (text (p, "source"));
            auto detected = validate (value.asObject());
            result.set ("detectedProfileId", detected);
            result.set ("name", text (value.asObject(), "name"));
            result.set ("validation", Array{});
            if (event != "validateDeviceProfileSource")
            {
                if (event == "saveDeviceProfileSource" && !text (p, "profileId").empty() && detected != id)
                    throw Error ("Profile id changed");
                if (event == "importDeviceProfile" && profiles.contains (detected)) throw Error ("Profile already exists");
                save (detected, value);
                result.set ("profileId", detected);
            }
            return result;
        }
        const auto& profile = get (id);
        if (event == "getDeviceProfileSource") result.set ("source", cv::write (profiles.at (id)));
        else if (event == "listProfileParameters") result.set ("parameters", required (profile, "parameters"));
        else if (event == "getProfileParameterDetail")
            result.set ("parameter", lookup (profile, "parameters", text (p, "parameterId")));
        else if (event == "saveProfileParameterDetail")
        {
            auto updated = profiles.at (id);
            const auto& param = required (p, "parameter");
            auto key = text (param.asObject(), "id");
            lookup (profile, "parameters", key);
            for (auto& item : updated.asObject().find ("parameters")->asArray())
                if (text (item.asObject(), "id") == key) item = param;
            validate (updated.asObject());
            save (id, updated);
            result.set ("parameter", param);
        }
        else
        {
            Array tests;
            int passed = 0;
            for (const auto& test : required (profile, "tests").asArray())
            {
                auto row = fields ({{"name", text (test.asObject(), "name")}, {"ok", true}});
                try { checkVector (profile, test.asObject()); ++passed; }
                catch (const std::exception& e) { row.set ("ok", false); row.set ("error", e.what()); }
                row.set ("kind", text (test.asObject(), "kind", "parameter"));
                row.set ("passed", required (row, "ok"));
                tests.emplace_back (row);
            }
            // Keep the original tests/ok fields for clients and supply the Advanced screen's report.
            result.set ("tests", tests);
            result.set ("total", int (tests.size()));
            result.set ("results", tests);
            result.set ("passed", passed);
            result.set ("ok", passed == int (tests.size()));
        }
        return result;
    }

    Object state (bool session) const
    {
        Object out;
        for (auto& [role, m] : roles) out.set (role, session ? m.settings : m.state);
        if (session) return fields ({{"roles", out}});
        return out;
    }

    // The role's entry, made if the role is new: the page names roles, so their number is held.
    Mapping& roleFor (const std::string& role)
    {
        if (auto found = roles.find (role); found != roles.end()) return found->second;
        if (roles.size() >= maxRoles) throw Error ("Too many device roles");
        return roles[role];
    }

    void mapRole (const std::string& role, const std::string& id, const Object& p)
    {
        if (!id.empty()) get (id);
        Mapping next;
        next.profile = id;
        next.settings = p;
        std::string error;
        auto& destination = sub (p, "midiDestination");
        if (text (destination, "type") == "simulatedDevice")
        {
            if (id.empty()) throw Error ("The simulated synth needs a profile");
            next.simulator = std::make_unique<SimulatedSynth> (get (id));
        }
        // A port this role already has open on the same live port is kept, not opened again: a driver
        // that lets one program at a time hold a port refuses a second open of it, so remapping only the
        // other direction (an input that appeared late) would otherwise lose the port that was working.
        // Both ports are looked up and every new one opened before anything is taken from the old
        // mapping, so a remap that fails leaves the role exactly as it was.
        auto old = roles.find (role);
        Mapping* previous = old != roles.end() ? &old->second : nullptr;
        auto& source = sub (p, "midiInput");
        const bool wantsOutput = text (destination, "type") == "hardwareOutput";
        const bool wantsInput = text (source, "type") == "hardwareInput";
        std::optional<cm::LivePort> outputPort, inputPort;
        if (wantsOutput) outputPort = selectPort (midi.outputs(), destination);
        if (wantsInput) inputPort = selectPort (midi.inputs(), source);
        const bool keepOutput = outputPort && previous != nullptr && previous->output && previous->outputHandle == outputPort->handle;
        const bool keepInput = inputPort && previous != nullptr && previous->input && previous->inputHandle == inputPort->handle;
        if (outputPort && ! keepOutput)
        {
            next.output = midi.openOutput (*outputPort, error);
            if (!next.output) throw Error ("Cannot open output: " + error);
        }
        if (inputPort && ! keepInput)
        {
            next.input = midi.openInput (*inputPort, [q = next.inbox] (Bytes&& bytes)
            {
                std::lock_guard guard (q->lock);
                if (q->packets.size() < 512) q->packets.push_back (std::move (bytes));
            }, error);
            if (!next.input) throw Error ("Cannot open input: " + error);
        }
        if (keepOutput) next.output = std::move (previous->output);
        if (keepInput)
        {
            // Its callback fills the old inbox, so the inbox goes with it.
            next.input = std::move (previous->input);
            next.inbox = previous->inbox;
        }
        if (outputPort) next.outputHandle = outputPort->handle;
        if (inputPort) next.inputHandle = inputPort->handle;
        roleFor (role) = std::move (next);
    }

    void record (std::string_view role, std::string_view direction, View bytes, std::string_view semantic = {}, std::string_view status = {})
    {
        if (monitor.size() >= 500) monitor.erase (monitor.begin());
        auto entry = fields ({{"id", ++serial}, {"eventId", serial}, {"timestamp", isoNow()}, {"deviceRole", role},
            {"direction", direction}, {"messageType", messageType (bytes)}, {"hex", monitorHex (bytes)},
            {"status", status.empty() ? std::string ("ok") : std::string (status)}});
        if (! semantic.empty()) entry.set ("semantic", semantic);
        monitor.emplace_back (entry);
        monitorChanged = true;
    }

    // The whole monitor, for a page that asks for it; what follows goes out as only what is new.
    Object monitorSnapshot()
    {
        monitorPublished = serial;
        monitorChanged = false;
        return fields ({{"full", true}, {"events", monitor}});
    }

    // Only the entries the pages have not been sent, as { full: false }, which the page adds to
    // what it holds. The whole monitor used to go out for each message that came in: 500 entries
    // of JSON, again and again while MIDI flowed.
    void publishMonitor()
    {
        if (! monitorChanged) return;
        monitorChanged = false;
        Array fresh;
        for (const auto& entry : monitor)
            if (integer (entry.asObject(), "eventId") > monitorPublished) fresh.push_back (entry);
        monitorPublished = serial;
        if (! fresh.empty()) emit ("midiMonitorEvents", fields ({{"full", false}, {"events", fresh}}));
    }

    void setRoleState (const std::string& role, std::string_view state, std::string_view message)
    {
        auto m = roles.find (role);
        if (m == roles.end()) return;
        m->second.settings.set ("state", state);
        m->second.settings.set ("message", message);
    }

    // startBulkDumpSend: a dump (one message or many, as hex) cut into chunks, sent one chunk at a
    // time as each falls due (poll), or, as a dry run, only cut and shown.
    // A real send with chunks still to go.
    static bool sending (const BulkSend& job) { return ! job.dryRun && ! job.cancelled && job.status == "running"; }

    // Whether a send to the role is part-way through a SysEx: between its chunks the device takes
    // anything else as an error, or as the dump's data.
    bool insideBulkSysex (const std::string& role) const
    {
        for (auto& [id, job] : bulkSends)
            if (job.deviceRole == role && sending (job) && job.sysexOpen) return true;
        return false;
    }

    Value startBulkSend (const Object& p)
    {
        auto id = said (p, "bulkSendId");
        if (id.empty()) id = "bulk_send_" + std::to_string (std::int64_t (nowMs()));
        try
        {
            BulkSend job;
            job.bulkSendId = id;
            job.deviceRole = said (p, "deviceRole");
            if (job.deviceRole.empty()) job.deviceRole = "mainSynth";
            job.profileId = said (p, "profileId");
            if (job.profileId.empty() && roles.contains (job.deviceRole)) job.profileId = roles.at (job.deviceRole).profile;
            auto message = said (p, "hex");
            if (message.empty()) message = said (p, "message");
            if (message.empty()) message = said (p, "dataHex");
            auto bytes = parseHex (message);
            if (bytes.empty()) throw Error ("Bulk dump hex is required");
            if (bytes.front() < 128) throw Error ("Expected MIDI status byte");
            if (bytes.size() > std::size_t (maxBulkBytes)) throw Error ("Bulk dump is larger than the transport limit");

            const Object noTiming;
            const auto& timing = profiles.contains (job.profileId) ? sub (get (job.profileId), "timing") : noTiming;
            const auto defaultSize = whole (timing, "bulkChunkBytes", 256);
            const auto defaultDelay = whole (timing, "bulkChunkDelayMs", whole (timing, "interMessageDelayMs",
                                             whole (timing, "minDelayBetweenMessagesMs", 50)));
            job.chunkSizeBytes = std::clamp (whole (p, "chunkSizeBytes", whole (p, "bulkChunkBytes", whole (p, "chunkBytes", defaultSize))), 1, maxBulkBytes);
            job.chunkDelayMs = std::clamp (whole (p, "chunkDelayMs", whole (p, "bulkChunkDelayMs", defaultDelay)), 0, maxBulkChunkDelayMs);
            job.dryRun = ! p.contains ("dryRun") || truthy (p.find ("dryRun"));
            job.label = said (p, "label");
            if (job.label.empty()) job.label = "Bulk dump send";
            job.messageType = bytes.front() == 0xf0 ? "sysex" : "raw";
            job.totalBytes = int (bytes.size());
            for (auto key : {"expectedCollectionId", "verifyCollectionId", "expectedDumpId"})
                if (job.expectedCollectionId.empty()) job.expectedCollectionId = said (p, key);
            job.verificationStatus = job.expectedCollectionId.empty() ? "none" : "waiting";
            if (auto* policy = p.find ("ackPolicy"); policy != nullptr && policy->isObject())
            {
                job.ackHex = said (policy->asObject(), "ackHex");
                job.nakHex = said (policy->asObject(), "nakHex");
                job.retriesRemaining = whole (policy->asObject(), "retries", 0);
            }
            if (job.ackHex.empty()) job.ackHex = said (p, "ackHex");
            if (job.nakHex.empty()) job.nakHex = said (p, "nakHex");
            job.retriesRemaining = whole (p, "retries", job.retriesRemaining);
            job.ackStatus = job.ackHex.empty() && job.nakHex.empty() ? "none" : "waiting";

            if (! job.dryRun)
            {
                auto m = roles.find (job.deviceRole);
                if (m == roles.end() || (! m->second.output && ! m->second.simulator)) throw Error ("No matching MIDI output mapped");
                // One send at a time to a role: the chunks of two would reach the device mixed, as
                // one broken SysEx. That holds for a send started again under its own id too.
                for (auto& [other, running] : bulkSends)
                    if (running.deviceRole == job.deviceRole && sending (running))
                        throw Error ("A bulk dump is already being sent to " + job.deviceRole);
            }
            job.order = ++bulkOrder;
            const auto now = nowMs();
            for (int offset = 0; offset < job.totalBytes; offset += job.chunkSizeBytes)
            {
                BulkChunk chunk;
                chunk.index = int (job.chunks.size());
                chunk.offset = offset;
                chunk.bytes.assign (bytes.begin() + offset, bytes.begin() + std::min (offset + job.chunkSizeBytes, job.totalBytes));
                chunk.status = job.dryRun ? "preview" : "queued";
                chunk.dueTimeMs = job.dryRun ? 0.0 : now + double (chunk.index) * double (job.chunkDelayMs);
                job.chunks.push_back (std::move (chunk));
            }
            job.refresh();
            if (! job.dryRun) setRoleState (job.deviceRole, "syncing", "Sending bulk dump");
            return (bulkSends[id] = std::move (job)).toValue();
        }
        catch (const std::exception& e) { return fields ({{"ok", false}, {"requestId", id}, {"error", e.what()}}); }
    }

    Value cancelBulkSend (const Object& p)
    {
        auto id = said (p, "bulkSendId");
        if (id.empty() && bulkSends.size() == 1) id = bulkSends.begin()->first;
        if (id.empty()) return fields ({{"ok", false}, {"requestId", "cancel_bulk_send"}, {"error", "bulkSendId is required"}});
        auto job = bulkSends.find (id);
        if (job == bulkSends.end()) return fields ({{"ok", false}, {"requestId", id}, {"error", "Bulk send was not found: " + id}});
        job->second.cancelled = true;
        for (auto& chunk : job->second.chunks)
            if (chunk.status == "queued" || chunk.status == "running" || chunk.status == "preview") chunk.status = "cancelled";
        job->second.refresh();
        return job->second.toValue();
    }

    Value bulkSendList() const
    {
        Array list;
        for (auto& [id, job] : bulkSends) list.push_back (job.toValue());
        return list;
    }

    // The next chunk of a running send, if one is due: sent, or failed with the rest cancelled.
    bool sendBulkChunk (BulkSend& job)
    {
        const auto now = nowMs();
        auto chunk = std::find_if (job.chunks.begin(), job.chunks.end(),
                                   [now] (auto& c) { return c.status == "queued" && c.dueTimeMs <= now; });
        if (chunk == job.chunks.end()) return false;
        const auto kind = job.messageType == "sysex" ? "sysexChunk" : "rawChunk";
        const auto semantic = job.label + " chunk " + std::to_string (chunk->index + 1) + "/" + std::to_string (job.totalChunks);
        std::string error;
        auto m = roles.find (job.deviceRole);
        if (m == roles.end() || (! m->second.output && ! m->second.simulator)) error = "No matching MIDI output mapped";
        else if (m->second.output) error = m->second.output->send (chunk->bytes);
        else
        {
            // The simulated synth answers whole messages: the chunks are put back together first.
            auto& pending = job.simulated;
            pending.insert (pending.end(), chunk->bytes.begin(), chunk->bytes.end());
            for (;;)
            {
                auto start = std::find (pending.begin(), pending.end(), Byte (0xf0));
                auto end = std::find (start, pending.end(), Byte (0xf7));
                if (end == pending.end()) { pending.erase (pending.begin(), start); break; }
                std::lock_guard guard (m->second.inbox->lock);
                for (auto& reply : m->second.simulator->receive (Bytes (start, end + 1)))
                    m->second.inbox->packets.push_back (std::move (reply));
                pending.erase (pending.begin(), end + 1);
            }
        }
        if (error.empty())
        {
            chunk->status = "sent";
            chunk->sentAtMs = nowMs();
            chunk->error.clear();
            for (auto b : chunk->bytes)
            {
                if (b == 0xf0) job.sysexOpen = true;
                else if (b == 0xf7) job.sysexOpen = false;
            }
            record (job.deviceRole, "out", chunk->bytes, semantic);
        }
        else
        {
            chunk->status = "error";
            chunk->error = error;
            job.error = error;
            record (job.deviceRole, "error", chunk->bytes, semantic, "Not sent: " + error);
            for (auto& rest : job.chunks)
                if (rest.status == "queued" || rest.status == "running") rest.status = "cancelled";
        }
        monitor.back().asObject().set ("messageType", kind);
        job.refresh();
        if (job.status == "complete") setRoleState (job.deviceRole, "ready", "Bulk dump sent");
        else if (job.status == "completeWithErrors") setRoleState (job.deviceRole, "error", "Bulk dump send failed: " + job.error);
        return true;
    }

    // An ACK or NAK a send was told to expect: a NAK sends the whole dump again while retries remain.
    bool bulkReply (const std::string& role, View bytes)
    {
        const auto heard = hex (bytes);
        const auto same = [&heard] (const std::string& given)
        {
            if (given.empty()) return false;
            try { return hex (parseHex (given)) == heard; } catch (const std::exception&) { return false; }
        };
        // Only the role's newest send that is still running or still waiting for its answer hears
        // it. Every send is kept for the page's list, and a finished one that took the reply too
        // would be queued whole again by a NAK meant for the send after it. A finished send waits
        // only while nothing real has been sent to the role since: its answer never came, and a
        // later message that looks like a NAK is not about it.
        int newest = 0;
        for (auto& [id, job] : bulkSends)
            if (job.deviceRole == role && ! job.dryRun) newest = std::max (newest, job.order);
        BulkSend* waiting = nullptr;
        for (auto& [id, job] : bulkSends)
        {
            const bool open = sending (job)
                              || ((job.ackStatus == "waiting" || job.ackStatus == "retrying") && job.order == newest);
            if (job.deviceRole == role && ! job.dryRun && ! job.cancelled && open
                && (waiting == nullptr || job.order > waiting->order)) waiting = &job;
        }
        bool handled = false;
        for (auto& [id, job] : bulkSends)
        {
            if (&job != waiting) continue;
            if (same (job.ackHex))
            {
                job.ackStatus = "ack";
                if (job.verificationStatus == "none") job.verificationStatus = "ack";
            }
            else if (same (job.nakHex))
            {
                if (job.retriesRemaining > 0)
                {
                    --job.retriesRemaining;
                    ++job.retryCount;
                    job.ackStatus = "retrying";
                    job.error.clear();
                    const auto now = nowMs();
                    for (auto& chunk : job.chunks)
                    {
                        chunk.status = "queued";
                        chunk.error.clear();
                        chunk.sentAtMs = 0;
                        chunk.dueTimeMs = now + double (chunk.index) * double (job.chunkDelayMs);
                    }
                    job.simulated.clear();
                    job.sysexOpen = false;
                }
                else
                {
                    job.ackStatus = "nak";
                    job.error = "Device rejected bulk dump";
                }
            }
            else continue;
            job.refresh();
            if (job.ackStatus == "nak") job.status = "completeWithErrors";
            emit ("bulkDumpSendUpdated", job.toValue());
            handled = true;
        }
        if (handled) record (role, "sync", bytes, "bulk protocol reply", "Matched bulk ACK/NAK policy");
        return handled;
    }

    // A dump that came in and is the one a send said it should bring back.
    void verifyBulkSends (const std::string& role, const std::string& id, const std::string& dump, const Object& values)
    {
        for (auto& [key, job] : bulkSends)
        {
            if (job.deviceRole != role || job.expectedCollectionId.empty() || job.expectedCollectionId != dump
                || (! job.profileId.empty() && ! id.empty() && job.profileId != id)) continue;
            job.dumpCollection = fields ({{"ok", true}, {"requestId", job.bulkSendId}, {"profileId", id}, {"deviceRole", role},
                {"collectionId", dump}, {"status", "complete"}, {"complete", true}, {"error", ""}, {"values", values}});
            job.verificationStatus = "verified";
            job.refresh();
            emit ("bulkDumpSendUpdated", job.toValue());
        }
    }

    Object overrideIdentity (const Object& p)
    {
        auto role = said (p, "deviceRole");
        if (role.empty()) role = "mainSynth";
        auto id = said (p, "profileId");
        auto reason = said (p, "reason");
        if (reason.empty()) reason = "User accepted identity mismatch";
        auto m = roles.find (role);
        if (m == roles.end()) return fields ({{"ok", false}, {"requestId", role}, {"error", "No device role mapping exists for role: " + role}});
        if (! id.empty() && m->second.profile != id)
            return fields ({{"ok", false}, {"requestId", role}, {"error", "Role " + role + " is mapped to " + m->second.profile + ", not " + id}});
        const auto now = std::chrono::duration_cast<std::chrono::milliseconds> (std::chrono::system_clock::now().time_since_epoch()).count();
        auto& s = m->second.settings;
        s.set ("identityStatus", "overridden");
        s.set ("identityMessage", reason);
        s.set ("state", "ready");
        s.set ("message", "Identity mismatch accepted by user");
        s.set ("lastIdentityAtMs", std::int64_t (now));
        s.set ("lastReadyAtMs", std::int64_t (now));
        record (role, "identity", {}, "override", "Identity mismatch accepted by user");
        return fields ({{"ok", true}, {"deviceRole", role}, {"profileId", m->second.profile}, {"identityStatus", "overridden"},
                        {"message", reason}, {"sessionState", state (true)}});
    }

    MidiCiSession* session (const std::string& role)
    {
        auto it = ci.find (role);
        return it != ci.end() ? it->second.get() : nullptr;
    }

    MidiCiSession& sessionFor (const std::string& role)
    {
        if (auto* existing = session (role)) return *existing;
        auto s = std::make_unique<MidiCiSession> ([this, role] (const Bytes& bytes)
        {
            auto m = roles.find (role);
            if (m != roles.end() && m->second.output && m->second.output->send (bytes).empty()) record (role, "out", bytes);
        });
        s->setEvents ({
            // A device without property exchange is announced now; one with it once it has said
            // what it has, so the announcement carries its names.
            [this, role] (std::uint32_t muid)
            {
                auto d = ciDescribe (role, muid);
                if (d.isObject() && ! d.find ("propertyExchange")->asBool()) emit ("ciDiscovered", d);
            },
            // Once a device has said what it can do: what the Discovery screen's draft reads, and,
            // for a script, the device itself, now with its names.
            [this, role] (std::uint32_t muid)
            {
                if (auto* found = session (role))
                {
                    for (auto resource : {"AllCtrlList", "ChCtrlList", "ProgramList"}) found->fetch (muid, resource);
                    found->inquireProfiles (muid);
                }
                emit ("ciDiscovered", ciDescribe (role, muid));
            },
            [this, role] (std::uint32_t muid)
            {
                emit ("ciDeviceRemoved", fields ({{"muid", std::int64_t (muid)}, {"role", role}}));
            },
            [this, role] (std::uint32_t muid, const std::string& id, int channel, bool enabled)
            {
                if (ciActive && role == ciRole) ciReported.erase (muid);     // reported again, with its new state
                emit ("ciProfileChanged", fields ({{"muid", std::int64_t (muid)}, {"id", id},
                    {"address", channel == 0 ? Value ("device") : Value (channel)}, {"enabled", enabled}}));
            } });
        auto* raw = s.get();
        ci[role] = std::move (s);
        return *raw;
    }

    Value ciDescribe (const std::string& role, std::uint32_t muid)
    {
        auto* s = session (role);
        auto d = s != nullptr ? s->describe (muid) : Value();
        if (! d.isObject()) return {};
        auto& o = d.asObject();
        o.set ("role", role);
        // The synth the role's device profile describes: a Discovery reply carries the codes an
        // Identity Reply does, so it is matched the same way.
        bool matches = false;
        auto m = roles.find (role);
        if (m != roles.end() && profiles.contains (m->second.profile))
        {
            const auto reply = "F0 7E 7F 06 02 " + said (o, "manufacturer") + " " + said (o, "family") + " "
                             + said (o, "model") + " " + said (o, "version") + " F7";
            try { identityReply (get (m->second.profile), parseHex (reply)); matches = true; }
            catch (const std::exception&) {}
        }
        o.set ("matchesProfile", matches);
        return d;
    }

    std::string ciRoleOf (std::uint32_t muid) const
    {
        for (auto& [role, s] : ci)
        {
            auto found = s->devices();
            if (std::find (found.begin(), found.end(), muid) != found.end()) return role;
        }
        return {};
    }

    void ciReply (const Value& token, bool final, const Value& result)
    {
        emit ("ciReply", fields ({{"token", token}, {"final", final}, {"result", result}}));
    }

    // ce.ci: one script command. The answer comes back at once; what the device says follows as
    // "ciReply" under the command's token.
    Value ciCommand (const Object& p)
    {
        const auto fail = [] (const std::string& error) { return Value (fields ({{"ok", false}, {"error", error}})); };
        const auto op = said (p, "op");
        auto role = said (p, "role");
        const auto muid = muidOf (p);
        const auto* found = p.find ("opts");
        const Value opts = found != nullptr ? *found : Value();
        Value token = p.contains ("token") ? *p.find ("token") : Value();
        if (token.isNull() || (token.isString() && token.asString().empty())) token = ciNextToken++;
        const auto started = [&token] { return Value (fields ({{"ok", true}, {"token", token}})); };

        if (op == "discover")
        {
            if (role.empty()) role = "mainSynth";
            auto m = roles.find (role);
            if (m == roles.end() || ! m->second.output) return fail ("\"" + role + "\" has no hardware MIDI output to ask on");
            auto& s = sessionFor (role);
            const auto* t = p.find ("timeoutMs");
            const auto timeout = std::clamp (t != nullptr && t->isNumber() ? t->asNumber() : 3000.0, 100.0, 60000.0);
            ciDiscoveries.push_back ({token, role, Clock::now() + std::chrono::milliseconds (std::int64_t (timeout))});
            s.startDiscovery();
            return started();
        }
        if (op == "devices")
        {
            Array out;
            for (auto& [r, s] : ci)
            {
                if (! role.empty() && r != role) continue;
                for (auto m : s->devices())
                    if (auto d = ciDescribe (r, m); ! d.isNull()) out.push_back (d);
            }
            return out;
        }
        if (op == "unsubscribe")
        {
            auto it = ciSubscriptions.find (said (p, "id"));
            if (it == ciSubscriptions.end()) return false;
            auto [r, id] = it->second;
            ciSubscriptions.erase (it);
            auto* s = session (r);
            return s != nullptr && s->unsubscribe (id);
        }

        // Everything below is about one device the session has met.
        const auto deviceRole = ciRoleOf (muid);
        auto* s = deviceRole.empty() ? nullptr : session (deviceRole);
        if (s == nullptr) return fail ("no MIDI-CI device " + std::to_string (muid) + " has answered: ce.ci.discover() finds them");

        if (op == "get" || op == "set")
        {
            const auto resource = said (p, "resource");
            if (resource.empty()) return fail ("resource must be named");
            auto done = [this, token] (const Value& result) { ciReply (token, true, result); };
            const auto* body = p.find ("body");
            const bool sent = op == "get" ? s->get (muid, resource, opts, done)
                                          : s->set (muid, resource, body != nullptr ? *body : Value(), opts, done);
            if (! sent) return fail ("the device does not support property exchange");
            return started();
        }
        if (op == "subscribe")
        {
            const auto resource = said (p, "resource");
            if (resource.empty()) return fail ("resource must be named");
            const auto key = token.isString() ? token.asString() : cv::write (token);
            const auto id = s->subscribe (muid, resource, opts, [this, token, key] (const Value& update)
            {
                const bool ended = update.find ("command") != nullptr && update.find ("command")->asString() == "end";
                if (ended) ciSubscriptions.erase (key);
                ciReply (token, ended, update);
            });
            if (id == 0) return fail ("the device does not support property exchange");
            ciSubscriptions[key] = {deviceRole, id};
            return started();
        }
        if (op == "profiles")
        {
            // Without `ask`, the list as last asked, at once; with it, the device is asked again.
            if (! truthy (p.find ("ask"))) return s->profiles (muid);
            s->inquireProfiles (muid, [this, token] (const Value& list) { ciReply (token, true, list); });
            return started();
        }
        if (op == "setProfile")
        {
            const auto id = said (p, "id");
            if (id.empty()) return fail ("the profile must be named, as profiles gives it");
            s->setProfile (muid, id, truthy (p.find ("on")), std::clamp (whole (p, "channel", 0), 0, 16));
            return true;
        }
        return fail ("\"" + op + "\" is not something ce.ci does");
    }

    // The Discovery screen: broadcast a Discovery on the role's output, and report each device that
    // answers once it is described (midiCiDiscovered), for six seconds.
    Object startMidiCiDiscovery (const Object& p)
    {
        auto role = said (p, "deviceRole");
        if (role.empty()) role = "mainSynth";
        auto m = roles.find (role);
        if (m == roles.end() || ! m->second.output)
            return fields ({{"ok", false}, {"requestId", ""}, {"error", "MIDI-CI discovery needs a hardware MIDI output mapped for " + role}});
        ciReported.clear();
        ciRole = role;
        auto& s = sessionFor (role);
        ciActive = true;
        ciDeadline = Clock::now() + std::chrono::seconds (6);
        s.startDiscovery();
        record (role, "out", {}, "MIDI-CI discovery", "Broadcast Discovery");
        return fields ({{"ok", true}, {"deviceRole", role}, {"muid", std::int64_t (s.muid())}, {"status", "discovering"}});
    }

    Object setMidiCiProfile (const Object& p)
    {
        auto* s = session (ciRole);
        if (s == nullptr) return fields ({{"ok", false}, {"requestId", ""}, {"error", "No active MIDI-CI session \u2014 run discovery first"}});
        const auto muid = muidOf (p);
        const auto id = said (p, "profileId");
        const bool enabled = truthy (p.find ("enabled"));
        if (id.empty()) return fields ({{"ok", false}, {"requestId", ""}, {"error", "setMidiCiProfile needs a profileId"}});
        s->setProfile (muid, id, enabled, 0);
        // A short window again, so the device's report is heard and the device reported anew.
        ciReported.erase (muid);
        ciActive = true;
        ciDeadline = Clock::now() + std::chrono::seconds (3);
        record (ciRole, "out", {}, enabled ? "MIDI-CI profile enable" : "MIDI-CI profile disable", id);
        return fields ({{"ok", true}, {"muid", std::int64_t (muid)}, {"profileId", id}, {"enabled", enabled}});
    }

    void pollCi()
    {
        for (auto& [role, s] : ci) s->tick();
        const auto now = Clock::now();
        for (auto it = ciDiscoveries.begin(); it != ciDiscoveries.end();)
        {
            if (it->deadline > now) { ++it; continue; }
            const auto done = *it;
            it = ciDiscoveries.erase (it);
            Array found;
            if (auto* s = session (done.role))
                for (auto muid : s->devices())
                    if (auto d = ciDescribe (done.role, muid); ! d.isNull()) found.push_back (d);
            ciReply (done.token, true, found);
        }
        auto* s = ciActive ? session (ciRole) : nullptr;
        if (s == nullptr) return;
        const bool deadline = now >= ciDeadline;
        for (auto muid : s->devices())
        {
            if (ciReported.contains (muid)) continue;
            const auto info = s->deviceInfo (muid);
            const auto controllers = s->fetched (muid, "AllCtrlList");
            // As soon as a device is fully described (DeviceInfo and its controllers); at the deadline,
            // anything with at least DeviceInfo, so partial devices still surface.
            if (info.isNull() || (controllers.isNull() && ! deadline)) continue;
            ciReported.insert (muid);
            emit ("midiCiDiscovered", fields ({{"ok", true}, {"deviceRole", ciRole}, {"muid", std::int64_t (muid)},
                {"deviceInfo", info}, {"channelList", s->channelList (muid)}, {"allCtrlList", controllers},
                {"programList", s->fetched (muid, "ProgramList")}, {"profiles", s->blockProfiles (muid)}}));
            record (ciRole, "sync", {}, "MIDI-CI device discovered", "DeviceInfo received");
        }
        if (deadline)
        {
            ciActive = false;
            emit ("midiCiDiscoveryComplete", fields ({{"ok", true}, {"deviceRole", ciRole}, {"discovered", int (ciReported.size())}}));
        }
    }

    Object transmit (const std::string& role, const std::string& id, const Packets& packets, bool dry)
    {
        // A preview needs no mapping, so a role that has none is not given one for it.
        Mapping none;
        auto found = roles.find (role);
        auto& m = found != roles.end() ? found->second : none;
        if (!dry && (m.profile != id || (!m.output && !m.simulator))) throw Error ("No matching MIDI output mapped");
        if (!dry && insideBulkSysex (role)) throw Error ("A bulk dump is being sent: try again when it has finished");
        Array messages;
        for (const auto& bytes : packets)
        {
            if (bytes.empty() || bytes.front() < 128) throw Error ("Expected MIDI status byte");
            if (!dry && m.simulator)
            {
                record (role, "out", bytes);
                std::lock_guard guard (m.inbox->lock);
                for (auto& reply : m.simulator->receive (bytes)) m.inbox->packets.push_back (std::move (reply));
            }
            else if (!dry)
            {
                auto error = m.output->send (bytes);
                if (!error.empty()) throw Error (error);
                record (role, "out", bytes);
            }
            Array data;
            for (int b : bytes) data.emplace_back (b);
            messages.emplace_back (fields ({{"bytes", data}, {"hex", hex (bytes)}, {"delayAfterMs", 0},
                {"kind", bytes.front() == 240 ? "sysex" : (bytes.front() >> 4) == 11 ? "cc" : "raw"}}));
        }
        return fields ({{"transactionId", std::to_string (++serial)}, {"deviceRole", role}, {"messages", messages},
                        {"hex", lines (packets)}, {"dryRun", dry}});
    }

    void advance (Mapping& m, const Object* values = nullptr)
    {
        auto& s = m.scan;
        if (text (s, "status") != "running") return;
        auto& entries = s.find ("entries")->asArray();
        int done = int (integer (s, "completed")), failed = int (integer (s, "failed"));
        if (m.deadline != Clock::time_point{})
        {
            if (!values && Clock::now() < m.deadline) return;
            auto& entry = entries.at (done + failed).asObject();
            entry.set ("status", values ? "completed" : "failed");
            if (values) { entry.set ("values", *values); ++done; }
            else ++failed;
            m.deadline = {};
            // Counted before the next request goes out: if that throws, the entry just settled is
            // not left settled and uncounted, to be asked for a second time.
            s.set ("completed", done);
            s.set ("failed", failed);
            s.set ("pending", int (entries.size()) - done - failed);
        }
        if (done + failed < int (entries.size()))
        {
            auto& entry = entries.at (done + failed).asObject();
            auto vars = fields ({{std::string (text (s, "slotVariable")), required (entry, "slot")}});
            auto packet = request (get (m.profile), text (s, "request"), vars);
            transmit (std::string (text (s, "deviceRole")), m.profile, {packet}, false);
            entry.set ("status", "waiting");
            m.deadline = Clock::now() + std::chrono::milliseconds (integer (s, "timeoutMs", 2000));
        }
        else
        {
            s.set ("running", false);
            s.set ("status", failed ? "failed" : "completed");
        }
        s.set ("completed", done);
        s.set ("failed", failed);
        s.set ("pending", int (entries.size()) - done - failed);
    }

    // Whether a dump can be the answer the scan is waiting for. Every slot's answer is the same kind
    // of dump, so one that comes after its slot timed out would be taken for the next slot's, and
    // every name after it would sit one slot off. A dump that says which slot it is (a value under
    // the scan's slot variable) is refused when it names the slot that has just timed out; one that
    // does not say is taken as before.
    //
    // The number in the dump need not be the number asked for: a device may count from 0 where the
    // list counts from 1, or start again in each bank. So the two are not held equal. The distance
    // between them is kept from each answer taken, and the late answer is known by naming, at that
    // distance, the slot before this one.
    static bool answersAwaitedSlot (Mapping& m, const Object& values)
    {
        if (m.deadline == Clock::time_point{}) return false;       // nothing has been asked
        const auto* told = values.find (text (m.scan, "slotVariable"));
        const auto* entries = m.scan.find ("entries");
        if (told == nullptr || entries == nullptr) return true;
        const auto& list = entries->asArray();
        const auto at = std::size_t (integer (m.scan, "completed") + integer (m.scan, "failed"));
        if (at >= list.size()) return false;
        const auto* asked = list[at].asObject().find ("slot");
        if (asked == nullptr || ! told->isNumber() || ! asked->isNumber()) return true;
        const auto shift = told->asNumber() - asked->asNumber();
        if (m.slotShift && shift != *m.slotShift && at > 0)
        {
            const auto& before = list[at - 1].asObject();
            const auto* slot = before.find ("slot");
            if (text (before, "status") == "failed" && slot != nullptr && slot->isNumber()
                && told->asNumber() - *m.slotShift == slot->asNumber()) return false;
        }
        m.slotShift = shift;
        return true;
    }

    Object scan (const std::string& role, const std::string& id, const Object& p, bool dry)
    {
        auto& m = roleFor (role);
        if (text (m.scan, "status") == "running") throw Error ("Scan already active");
        if (!dry && (((!m.input || !m.output) && !m.simulator) || id != m.profile)) throw Error ("Scan needs mapped MIDI input and output");
        auto& profile = get (id);
        auto& browser = sub (profile, "presetBrowser");
        auto name = text (p, "request", text (p, "deviceRequestId", text (browser, "request", text (browser, "nameRequest"))));
        auto key = text (p, "slotVariable", text (browser, "slotVariable", "slot"));
        auto& def = lookup (profile, "requests", name);
        Array entries;
        for (auto& slot : required (p.contains ("slots") ? p : browser, "slots").asArray())
        {
            auto bytes = request (profile, name, fields ({{std::string (key), slot}}));
            entries.emplace_back (fields ({{"slot", slot}, {"hex", hex (bytes)}, {"status", dry ? "preview" : "queued"}}));
        }
        if (entries.empty()) throw Error ("No slots selected");
        m.scan = fields ({{"ok", true}, {"scanId", text (p, "scanId", std::to_string (++serial))},
            {"profileId", id}, {"deviceRole", role}, {"request", name}, {"slotVariable", key},
            {"timeoutMs", integer (def, "timeoutMs", 2000)}, {"expectedDumpId", text (sub (def, "response"), "dump")},
            {"total", int (entries.size())}, {"running", !dry}, {"status", dry ? "preview" : "running"}, {"entries", entries}});
        m.deadline = {};
        m.slotShift.reset();
        advance (m);
        return m.scan;
    }

    Object incoming (const std::string& role, const std::string& id, const Bytes& bytes, Object result)
    {
        record (role, "in", bytes);
        result.set ("hex", hex (bytes));
        if (bulkReply (role, bytes)) return result;
        if (isMidiCi (bytes))
        {
            // MIDI-CI goes to the role's session, whenever it has one: a slow reply, a later read
            // and a subscription's updates come when they come.
            if (auto* s = session (role)) s->receive (bytes);
            return result;
        }
        if (bytes.empty() || bytes.front() != 240) return result;
        auto& m = roleFor (role);
        bool identity = bytes.size() > 4 && bytes[1] == 126 && bytes[3] == 6 && bytes[4] == 2;
        std::string dump;
        auto values = identity ? identityReply (get (id), bytes) : dumpValues (get (id), bytes, &dump);
        result.set ("values", values);
        result.set ("dumpId", dump);
        if (identity) m.settings.set ("identity", values);
        else for (auto& [key, v] : values) m.state.set (key, v);
        if (! identity && ! dump.empty()) verifyBulkSends (role, id, dump, values);
        if (!identity && !dump.empty() && id == m.profile && text (m.scan, "status") == "running" && text (m.scan, "expectedDumpId") == dump
            && answersAwaitedSlot (m, values))
        {
            advance (m, &values);
            emit ("presetListScanUpdated", m.scan);
        }
        result.set ("runtimeState", state (false));
        return result;
    }

    Value dispatch (std::string_view event, const Object& p)
    {
        if (event == "startBulkDumpSend") return startBulkSend (p);
        if (event == "cancelBulkDumpSend") return cancelBulkSend (p);
        if (event == "getBulkDumpSends") return bulkSendList();
        if (event == "ciCommand")
        {
            Value answer;
            try { answer = ciCommand (p); }
            catch (const std::exception& e) { answer = fields ({{"ok", false}, {"error", e.what()}}); }
            auto* id = p.find ("requestId");
            return fields ({{"requestId", id != nullptr ? *id : Value()}, {"answer", answer}});
        }
        if (event == "overrideDeviceIdentityMismatch") return overrideIdentity (p);
        if (event == "requestMidiCiDiscovery") return startMidiCiDiscovery (p);
        if (event == "setMidiCiProfile") return setMidiCiProfile (p);
        std::string role (text (p, "deviceRole", text (p, "role", "mainSynth")));
        std::string id (text (p, "profileId"));
        if (id.empty() && roles.contains (role) && event != "setDeviceRoleMapping") id = roles.at (role).profile;
        auto result = fields ({{"ok", true}, {"deviceRole", role}, {"profileId", id},
                               {"requestId", text (p, "correlationId", text (p, "requestId"))}});
        if (event == "listDeviceProfiles")
        {
            rescan();
            return catalogue();
        }
        if (event == "getDeviceRuntimeState") return state (false);
        if (event == "getDeviceSessionState") return state (true);
        if (event == "getDeviceDiagnostics") return fields ({{"issues", issues}});
        if (event == "getDeviceTransportCapabilities") return fields ({{"hardwareInput", true}, {"hardwareOutput", true}});
        if (event == "listMidiInputs" || event == "listMidiDestinations")
        {
            bool input = event == "listMidiInputs";
            Array ports;
            ports.emplace_back (fields ({{"type", input ? "none" : "previewOnly"}, {"id", ""},
                {"name", input ? "None" : "Preview only"}, {input ? "canReceive" : "canSend", false}}));
            if (!input)
                ports.emplace_back (fields ({{"type", "simulatedDevice"}, {"id", "simulatedDevice"},
                    {"name", "Simulated synth"}, {"canSend", true}}));
            for (auto& port : input ? midi.inputs() : midi.outputs())
                ports.emplace_back (fields ({{"type", input ? "hardwareInput" : "hardwareOutput"}, {"id", port.handle},
                    {"name", port.name.displayName}, {input ? "canReceive" : "canSend", true}}));
            return fields ({{input ? "inputs" : "destinations", ports}});
        }
        if (event == "setDeviceRoleMapping")
        {
            mapRole (role, id, p);
            result.set ("role", role);
            return result;
        }
        if (event == "getMidiMonitorEvents" || event == "clearMidiMonitorEvents")
        {
            if (event == "clearMidiMonitorEvents") monitor.clear();
            return monitorSnapshot();
        }
        if (event == "getPresetListScans")
        {
            Array scans;
            for (auto& [key, m] : roles) if (m.scan.contains ("scanId")) scans.emplace_back (m.scan);
            return fields ({{"scans", scans}});
        }
        if (event == "cancelPresetListScan")
        {
            for (auto& [key, m] : roles)
                if (m.scan.contains ("scanId") && text (m.scan, "scanId") == text (p, "scanId"))
                {
                    m.scan.set ("status", "cancelled");
                    m.scan.set ("running", false);
                    return m.scan;
                }
            throw Error ("Unknown scan");
        }
        if (event == "parseDumpMessage" || event == "ingestIncomingMidiMessage")
        {
            Bytes bytes;
            if (auto* data = p.find ("bytes"))
                for (auto& v : data->asArray())
                {
                    if (v.asInt() < 0 || v.asInt() > 255) throw Error ("Invalid MIDI byte");
                    bytes.push_back (Byte (v.asInt()));
                }
            else bytes = parseHex (text (p, "hex"));
            return incoming (role, id, bytes, result);
        }
        bool dry = p.contains ("dryRun") ? required (p, "dryRun").asBool() : event != "startDeviceSync";
        if (event == "startPresetListScan") return scan (role, id, p, dry);
        if (event == "startDeviceSync")
        {
            auto& profile = get (id);
            auto name = text (p, "request", text (p, "deviceRequestId"));
            if (name.empty())
            {
                auto& sync = required (sub (profile, "startup"), "sync").asArray();
                if (sync.empty()) throw Error ("No startup request");
                name = text (sync.front().asObject(), "request");
            }
            result.set ("deviceRequestId", name);
            result.set ("pending", !dry);
            result.set ("status", dry ? "preview" : "sent");
            result.set ("transaction", transmit (role, id, {request (profile, name, sub (p, "variables"))}, dry));
            return result;
        }
        bool raw = event == "compileRawMidiAction" || event == "triggerRawMidiAction";
        if (!raw && event != "setDeviceParameter" && event != "compileParameterMessage") return edit (event, p, id, result);
        dry |= event.starts_with ("compile");
        auto key = text (p, raw ? "actionId" : "parameterId");
        Value value = raw ? Value (true) : required (p, "value");
        auto packets = raw ? Packets{parseHex (text (p, "message"))} : parameterMessages (get (id), key, value);
        auto tx = transmit (role, id, packets, dry);
        tx.set ("parameterId", key);
        tx.set ("semanticValue", value);
        if (event == "setDeviceParameter") roleFor (role).state.set (std::string (key), value);
        result.set ("transaction", tx);
        result.set ("parameterId", key);
        result.set ("runtimeState", state (false));
        return result;
    }
};

DeviceService::DeviceService (cm::MidiSystem& midi, Emit emit)
    : impl (std::make_unique<Impl> (midi, std::move (emit))) {}
DeviceService::~DeviceService() = default;

const std::vector<std::string>& DeviceService::events()
{
    static const auto names = [] {
        std::vector<std::string> result;
        for (auto& [name, reply] : replies) result.push_back (name);
        return result;
    }();
    return names;
}

void DeviceService::addProfile (Value value)
{
    auto id = validate (value.asObject());
    impl->profiles[id] = std::move (value);
}

void DeviceService::setUserProfilesFolder (const fs::path& folder) { impl->folder = folder; }

void DeviceService::loadProfiles (const fs::path& directory)
{
    // With error codes throughout: a folder that cannot be read (a network drive gone, a broken
    // link) ends the listing, and must not end the program that asked for it at startup.
    std::error_code failed;
    if (!fs::is_directory (directory, failed)) return;
    fs::recursive_directory_iterator it (directory, fs::directory_options::skip_permission_denied, failed);
    for (; ! failed && it != fs::recursive_directory_iterator(); it.increment (failed))
    {
        const auto& entry = *it;
        std::error_code unreadable;
        if (entry.is_regular_file (unreadable) && entry.path().filename().u8string().ends_with (u8".mo-device.json"))
        {
            try
            {
                std::ifstream in (entry.path(), std::ios::binary);
                addProfile (cv::parse (std::string {std::istreambuf_iterator<char> (in), {}}));
            }
            catch (const std::exception& error) { impl->issues.emplace_back (utf8Path (entry.path()) + ": " + error.what()); }
        }
    }
    if (failed) impl->issues.emplace_back (utf8Path (directory) + ": " + failed.message());
}

bool DeviceService::handle (std::string_view event, const Value& payload)
{
    auto it = replies.find (event);
    if (it == replies.end()) return false;
    const Object empty;
    auto& p = payload.isObject() ? payload.asObject() : empty;
    Value result;
    try { result = impl->dispatch (event, p); }
    catch (const std::exception& e)
    {
        auto failure = fields ({{"ok", false}, {"error", e.what()}});
        for (auto key : {"requestId", "scanId", "profileId", "deviceRole", "parameterId"})
            if (auto* v = p.find (key)) failure.set (key, *v);
        result = std::move (failure);
    }
    impl->emit (it->second, result);
    if (event == "setDeviceParameter") impl->emit ("midiPreview", result);
    if (event == "triggerRawMidiAction") impl->emit ("rawMidiPreview", result);
    if (event == "parseDumpMessage" || event == "ingestIncomingMidiMessage")
        impl->emit ("deviceRuntimeState", impl->state (false));
    if (event == "setDeviceRoleMapping" || event == "setDeviceParameter" || event == "startDeviceSync"
        || event == "parseDumpMessage" || event == "ingestIncomingMidiMessage" || event == "triggerRawMidiAction")
        impl->emit ("deviceSessionState", impl->state (true));
    if (event == "setDeviceRoleMapping")
    {
        handle ("getDeviceTransportCapabilities", {});
        handle ("getDeviceDiagnostics", {});
    }
    if (event == "saveDeviceProfileSource" || event == "importDeviceProfile") impl->emit ("deviceProfilesListed", impl->catalogue());
    if (event == "overrideDeviceIdentityMismatch") impl->emit ("deviceSessionState", impl->state (true));
    if (event == "requestMidiCiDiscovery" || event == "startBulkDumpSend" || event == "cancelBulkDumpSend")
        impl->emit ("deviceSessionState", impl->state (true));
    // What the monitor gained goes to the page, which adds it to the log it holds.
    impl->publishMonitor();
    return true;
}

void DeviceService::poll()
{
    for (auto& [role, m] : impl->roles)
    {
        Packets batch;
        {
            std::lock_guard guard (m.inbox->lock);
            batch.swap (m.inbox->packets);
        }
        for (auto& bytes : batch)
        {
            if (isMidiCi (bytes))
            {
                impl->record (role, "in", bytes);
                if (auto* s = impl->session (role)) s->receive (bytes);
                continue;
            }
            // What came in, as the page's learn, capture and note input read it; then decoded.
            auto seconds = std::chrono::duration<double> (Clock::now().time_since_epoch()).count();
            const auto incoming = fields ({{"ok", true}, {"deviceRole", role}, {"messageType", messageType (bytes)},
                {"hex", hex (bytes)}, {"timestampSeconds", seconds}});
            impl->emit ("midiInputMessage", incoming);
            // SysEx also goes out as sysexInputMessage (the Workbench's capture reads that one); the
            // same timestamp and hex let the page see it is the packet it already followed.
            if (! bytes.empty() && bytes.front() == 0xF0) impl->emit ("sysexInputMessage", incoming);
            handle ("ingestIncomingMidiMessage", fields ({{"deviceRole", role}, {"hex", hex (bytes)}}));
        }
        if (text (m.scan, "status") == "running" && Clock::now() >= m.deadline)
        {
            try { impl->advance (m); }
            catch (const std::exception& e)
            {
                m.scan.set ("status", "failed");
                m.scan.set ("running", false);
                m.scan.set ("error", e.what());
            }
            impl->emit ("presetListScanUpdated", m.scan);
        }
    }
    bool sent = false;
    for (auto& [id, job] : impl->bulkSends)
        if (job.status == "running" && ! job.cancelled && impl->sendBulkChunk (job))
        {
            impl->emit ("bulkDumpSendUpdated", job.toValue());
            sent = true;
        }
    if (sent)
    {
        impl->publishMonitor();
        impl->emit ("deviceSessionState", impl->state (true));
    }
    impl->pollCi();
}
}
