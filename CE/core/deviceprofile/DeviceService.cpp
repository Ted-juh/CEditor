#include "DeviceService.h"
#include "ControlChange.h"
#include "Decode.h"
#include "Dump.h"
#include "Identity.h"
#include "Request.h"
#include "SimulatedSynth.h"
#include <cv/Json.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <map>
#include <mutex>

namespace conspire::device
{
namespace
{
using namespace wire;
using namespace cv;
using Packets = std::vector<Bytes>;
using Clock = std::chrono::steady_clock;
namespace fs = std::filesystem;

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
    {"saveProfileParameterDetail","profileParameterDetailSaved"}, {"runDeviceProfileTests","deviceProfileTestsFinished"}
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
    // The "Simulated synth" destination: what is sent to it is answered into the inbox.
    std::unique_ptr<SimulatedSynth> simulator;
    Clock::time_point deadline {};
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
    std::map<fs::path, fs::file_time_type> seen; // the user folder's files, as last read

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
        if (fs::exists (temp)) throw Error ("Profile save already in progress");
        std::ofstream file (temp, std::ios::binary);
        file << cv::write (value);
        file.close();
        if (!file) throw Error ("Cannot write profile");
        fs::rename (temp, path);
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
            catch (const std::exception& e) { issues.emplace_back (entry.path().string() + ": " + e.what()); }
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
                tests.emplace_back (row);
            }
            result.set ("tests", tests);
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
        if (text (destination, "type") == "hardwareOutput")
        {
            next.output = midi.openOutput (selectPort (midi.outputs(), destination), error);
            if (!next.output) throw Error ("Cannot open output: " + error);
        }
        auto& source = sub (p, "midiInput");
        if (text (source, "type") == "hardwareInput")
        {
            next.input = midi.openInput (selectPort (midi.inputs(), source), [q = next.inbox] (Bytes&& bytes)
            {
                std::lock_guard guard (q->lock);
                if (q->packets.size() < 512) q->packets.push_back (std::move (bytes));
            }, error);
            if (!next.input) throw Error ("Cannot open input: " + error);
        }
        roles[role] = std::move (next);
    }

    void record (std::string_view role, std::string_view direction, View bytes)
    {
        if (monitor.size() >= 500) monitor.erase (monitor.begin());
        monitor.emplace_back (fields ({{"id", ++serial}, {"eventId", serial}, {"timestamp", isoNow()}, {"deviceRole", role},
            {"direction", direction}, {"messageType", messageType (bytes)}, {"hex", hex (bytes)}, {"status", "ok"}}));
        monitorChanged = true;
    }

    Object transmit (const std::string& role, const std::string& id, const Packets& packets, bool dry)
    {
        auto& m = roles[role];
        if (!dry && (m.profile != id || (!m.output && !m.simulator))) throw Error ("No matching MIDI output mapped");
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

    Object scan (const std::string& role, const std::string& id, const Object& p, bool dry)
    {
        auto& m = roles[role];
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
        advance (m);
        return m.scan;
    }

    Object incoming (const std::string& role, const std::string& id, const Bytes& bytes, Object result)
    {
        record (role, "in", bytes);
        result.set ("hex", hex (bytes));
        if (bytes.empty() || bytes.front() != 240) return result;
        auto& m = roles[role];
        bool identity = bytes.size() > 4 && bytes[1] == 126 && bytes[3] == 6 && bytes[4] == 2;
        std::string dump;
        auto values = identity ? identityReply (get (id), bytes) : dumpValues (get (id), bytes, &dump);
        result.set ("values", values);
        result.set ("dumpId", dump);
        if (identity) m.settings.set ("identity", values);
        else for (auto& [key, v] : values) m.state.set (key, v);
        if (!identity && id == m.profile && text (m.scan, "status") == "running" && text (m.scan, "expectedDumpId") == dump)
        {
            advance (m, &values);
            emit ("presetListScanUpdated", m.scan);
        }
        result.set ("runtimeState", state (false));
        return result;
    }

    Object dispatch (std::string_view event, const Object& p)
    {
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
            return fields ({{"full", true}, {"events", monitor}});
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
        if (event == "setDeviceParameter") roles[role].state.set (std::string (key), value);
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
    if (!fs::is_directory (directory)) return;
    for (auto& entry : fs::recursive_directory_iterator (directory, fs::directory_options::skip_permission_denied))
        if (entry.is_regular_file() && entry.path().filename().u8string().ends_with (u8".mo-device.json"))
        {
            try
            {
                std::ifstream in (entry.path(), std::ios::binary);
                addProfile (cv::parse (std::string {std::istreambuf_iterator<char> (in), {}}));
            }
            catch (const std::exception& error) { impl->issues.emplace_back (entry.path().string() + ": " + error.what()); }
        }
}

bool DeviceService::handle (std::string_view event, const Value& payload)
{
    auto it = replies.find (event);
    if (it == replies.end()) return false;
    const Object empty;
    auto& p = payload.isObject() ? payload.asObject() : empty;
    Object result;
    try { result = impl->dispatch (event, p); }
    catch (const std::exception& e)
    {
        result = fields ({{"ok", false}, {"error", e.what()}});
        for (auto key : {"requestId", "scanId", "profileId", "deviceRole", "parameterId"})
            if (auto* v = p.find (key)) result.set (key, *v);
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
    // The monitor is pushed whole whenever it grew, as the page's monitor expects.
    if (impl->monitorChanged)
    {
        impl->monitorChanged = false;
        impl->emit ("midiMonitorEvents", fields ({{"full", true}, {"events", impl->monitor}}));
    }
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
            // What came in, as the page's learn, capture and note input read it; then decoded.
            auto seconds = std::chrono::duration<double> (Clock::now().time_since_epoch()).count();
            impl->emit ("midiInputMessage", fields ({{"ok", true}, {"deviceRole", role}, {"messageType", messageType (bytes)},
                {"hex", hex (bytes)}, {"timestampSeconds", seconds}}));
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
}
}
