#include <map>
#include <optional>
#include "PanelHost.h"
#include "ClosedFeedback.h"
#include "PanelPreset.h"
#include "BridgeScriptHost.h"
#include "TimerManager.h"
#include "MidiInDecoder.h"
#include "ControlChange.h"
#include "Request.h"
#include "Dump.h"
#include "Wire.h"

namespace baked
{
std::string profiles();
namespace
{
using namespace conspire::scripting;
using Bytes = std::vector<uint8_t>;

bool enabled (const cv::Value& v, const char* key = "enabled")
{
    auto* flag = v.find (key);
    return !flag || (flag->isBool() && flag->asBool());
}

cv::Array gather (const cv::Value& panel, cv::Array& controls)
{
    cv::Array scripts;
    if (auto* policy = panel.find ("scripting"); policy && (!enabled (*policy) || !enabled (*policy, "runOnExport")))
        return scripts;
    auto add = [&] (const cv::Value& section, const std::string& target)
    {
        auto* items = section.find ("scripts");
        if (!items || !items->isArray()) return;
        for (auto item : items->asArray())
        {
            if (!enabled (item) || field (item, "source").empty() || field (item, "language").empty()) continue;
            if (field (item, "scope").empty()) item.asObject().set ("scope", target.empty() ? "panel" : "component");
            if (!target.empty() && field (item, "target").empty()) item.asObject().set ("target", target);
            scripts.push_back (std::move (item));
        }
    };
    add (panel, {});
    auto visit = [&] (auto& recurse, const cv::Value& control) -> void
    {
        auto* parts = control.find ("_children");
        if (!parts) return;
        auto* core = parts->find ("Core");
        if (core)
        {
            auto name = field (*core, "name");
            if (name.empty()) name = field (*core, "id");
            if (!name.empty()) controls.emplace_back (name);
        }
        if (auto* section = parts->find ("Scripts"); section && enabled (*section))
            add (*section, core ? field (*core, "id") : "");
        if (auto* children = parts->find ("Children"))
            if (auto* nested = children->find ("_children"); nested && nested->isObject())
                for (auto& [key, child] : nested->asObject()) recurse (recurse, child);
    };
    if (auto* list = panel.find ("controls"); list && list->isArray())
        for (auto& control : list->asArray()) visit (visit, control);
    return scripts;
}

// Only the main thread constructs packets. process() reads existing storage, including
// SysEx, and keeps it alive until the host has finished the previous block.
struct Player final : Engines
{
    std::deque<Parameter>& params;
    cv::Value devices = cv::parse (profiles());
    std::unique_ptr<ClosedFeedback> feedback;
    std::string inputRole = "mainSynth";
    std::map<size_t, double> touchUntil;
    // Dumps carry profile choice ids. Exported labels are display text and can be translated.
    std::map<const Parameter*, std::map<std::string, double>> dumpChoices;
    // Native device state is per instance and role, independent of control
    // defaults and DAW recall. Reads never send a query to the instrument.
    std::map<std::string, cv::Object> deviceState;
    cv::Object profileInfo;
    // Role clocks have stable addresses for the instance lifetime. Only the
    // process thread touches their deadlines after publication.
    std::map<std::string, double> nextSendMs;
    double audioMs = 0;
    struct Packet
    {
        Bytes bytes;
        double* deadline = nullptr;
        double gapMs = 0;
    };
    std::array<Packet, 512> packets;
    std::atomic<unsigned> published {}, released {};
    unsigned read = 0;
    cv::Object panelSettings, localSettings;
    cv::Value dawState { cv::Object {} };
    bool nativeRestorePending = false;
    std::vector<std::string> heldAnimations;   // paused by holdAnimations, for resumeScripts
    cv::Array controls;
    Position position;
    double lastBeat = -1, lastBar = -1;
    TimerManager timers;
    BridgeScriptHost bridge;
    ScriptRuntime runtime;
    void adoptCallingThread() noexcept override { runtime.adoptCallingThread(); }

    Player (const cv::Value& panel, std::deque<Parameter>& parameters)
        : params (parameters), bridge (callbacks()), runtime (bridge)
    {
        if (auto* scripting = panel.find ("scripting"))
            if (auto* settings = scripting->find ("settings"); settings && settings->isObject())
                panelSettings = settings->asObject();
        loadDeviceOverrides (panel);
        // Saved sessions can also contain an unrelated preview mapping.
        if (auto* required = panel.find ("requiredProfiles"); required && required->isArray())
            for (const auto& entry : required->asArray())
                if (auto role = field (entry, "role"); !role.empty())
                {
                    inputRole = role;
                    break;
                }
        for (auto& p : params)
        {
            if (p.deviceKey.empty()) continue;
            auto* profile = devices.find (p.role);
            auto* defs = profile ? profile->find ("parameters") : nullptr;
            if (!defs || !defs->isArray()) continue;
            for (const auto& def : defs->asArray())
                if (field (def, "id") == p.deviceKey)
                {
                    if (auto* choices = def.find ("choices"); choices && choices->isArray())
                    {
                        double index = 0;
                        for (const auto& choice : choices->asArray())
                        {
                            const auto id = field (choice, "id");
                            if (!id.empty())
                                dumpChoices[&p][id] = p.labels.empty() ? number (choice, "value", index)
                                                                      : p.info.min_value + index;
                            ++index;
                        }
                    }
                    const auto type = field (def, "type");
                    if ((type == "integer" || type == "bipolar")
                        && std::round (p.info.min_value) == p.info.min_value
                        && std::round (p.info.max_value) == p.info.max_value)
                    {
                        p.info.flags |= CLAP_PARAM_IS_STEPPED;
                        p.info.default_value = p.constrain (p.info.default_value);
                        p.value.store (p.constrain (p.value.load()));
                    }
                    break;
                }
        }
        feedback = std::make_unique<ClosedFeedback> (panel, devices);
        bridge.attachRuntime (&runtime);
        runtime.setEnabledModules (ScriptRuntime::modulesFromPanel (panel));
        timers.setFireCallback ([this] (const std::string& id)
        {
            cv::Object event;
            event.set ("id", id);
            runtime.dispatchEvent ("onTimer", "", event);
        });
        runtime.loadScripts (gather (panel, controls));
        runtime.onPanelLoad();
        runtime.onPanelReady (true);
    }

    ~Player() override { runtime.onPanelDestroy(); }

    cv::Object& store (const std::string& scope) { return scope == "local" ? localSettings : panelSettings; }

    void snapshotScripts() override
    {
        cv::Value snapshot = cv::Object {};
        runtime.onDawSaveState (snapshot);
        dawState = std::move (snapshot);
    }

    void restoreScripts (const cv::Value& sessionData) override
    {
        auto& storage = *sessionData.find ("storage");
        panelSettings = storage.find ("panel")->asObject();
        localSettings = storage.find ("local")->asObject();
        dawState = *sessionData.find ("dawState");
        restored = true;
        // The page owns the active scripts until the editor closes. Running
        // both hooks here would also send the native hook's MIDI to the host.
        nativeRestorePending = true;
    }

    // While the page is open this runtime's animations are not ticked. Left running, each
    // would be measured on closing against the whole time the window was open: a one-shot
    // would count as finished and write its end value over whatever was set meanwhile. So
    // each is held where it is, and carries on from there when the window closes.
    void holdAnimations() override
    {
        heldAnimations.clear();
        const auto running = runtime.animationList();
        if (!running.isArray()) return;
        for (const auto& item : running.asArray())
            if (auto* path = item.find ("path"); path && path->isString()
                && runtime.animationPause (path->asString()))
                heldAnimations.push_back (path->asString());
    }

    void resumeScripts() override
    {
        runtime.tickAnimations (monotonicMs());   // the clock, before a handler can start one
        for (const auto& path : std::exchange (heldAnimations, {})) runtime.animationResume (path);
        if (std::exchange (nativeRestorePending, false)) runtime.onDawRestoreState (dawState);
    }

    cv::Value session() const override
    {
        cv::Object storage, result;
        storage.set ("panel", panelSettings);
        storage.set ("local", localSettings);
        result.set ("storage", storage);
        result.set ("dawState", dawState);
       #ifdef _WIN32
        result.set ("hostKeys", true);
       #endif
        return result;
    }

    void receive (std::string_view event, const cv::Value& data) override
    {
        if (event == "triggerRawMidiAction")
        {
            if (auto* dry = data.find ("dryRun"); dry && dry->asBool()) return;
            sendToHost (conspire::device::wire::parseHex (field (data, "message")), field (data, "deviceRole"));
        }
        else if (event == "scriptSetting")
        {
            auto& settings = store (field (data, "store"));
            auto key = field (data, "key");
            if (auto* forget = data.find ("forget"); forget && forget->asBool()) settings.remove (key);
            else if (auto* value = data.find ("value")) settings.set (key, *value);
        }
        else if (event == "scriptDawState")
        {
            if (auto* state = data.find ("state"); state && state->isObject())
            {
                dawState = *state;
                nativeRestorePending = true;
            }
        }
    }

    bool enqueueProfile (const Bytes& bytes, const std::string& role, const cv::Value& profile)
    {
        auto* timing = profile.find ("timing");
        auto* gap = timing ? timing->find ("minDelayBetweenMessagesMs") : nullptr;
        double ms = gap && gap->isNumber() ? std::clamp (gap->asNumber(), 0., 60000.) : 0.;
        return enqueue (bytes, &nextSendMs[role], ms);
    }

    // A script send can contain multiple messages (e.g. the four CCs of
    // sendRPN). Stage them in unused slots and publish only the complete
    // group. A malformed tail or a full queue must not leave half a write.
    bool enqueue (const Bytes& bytes, double* deadline = nullptr, double gapMs = 0)
    {
        if (bytes.empty()) return false;
        auto slot = published.load();
        const auto start = released.load();
        auto stage = [&] (Bytes message)
        {
            if (slot - start >= packets.size()) return false;
            packets[slot++ % packets.size()] = { std::move (message), deadline, gapMs };
            return true;
        };

        Bytes pending;
        uint8_t running = 0;
        unsigned length = 0;
        for (auto b : bytes)
        {
            // Real-time bytes can interrupt even a SysEx or a short message.
            if (b >= 0xf8)
            {
                if (!stage ({b})) return false;
                continue;
            }
            if (!pending.empty() && pending.front() == 0xf0)
            {
                if (b >= 0x80 && b != 0xf7) return false;
                pending.push_back (b);
                if (b != 0xf7) continue;
            }
            else
            {
                if (b >= 0x80)
                {
                    if (!pending.empty() || b == 0xf4 || b == 0xf5 || b == 0xf7) return false;
                    running = b < 0xf0 ? b : 0;
                    pending.push_back (b);
                    if (b == 0xf0) continue;
                    if (running) length = (b & 0xe0) == 0xc0 ? 2 : 3;
                    else length = b == 0xf6 ? 1 : b == 0xf2 ? 3 : 2;
                }
                else
                {
                    if (pending.empty())
                    {
                        if (!running) return false;
                        pending.push_back (running);
                    }
                    pending.push_back (b);
                }
                if (pending.size() < length) continue;
            }
            if (!stage (std::move (pending))) return false;
            pending.clear();
        }
        if (!pending.empty()) return false;
        published.store (slot);
        outputReady = true;
        return true;
    }

    // A route identifies the intended device, but only the DAW can direct
    // port zero to hardware. Never change the channel or open a physical port.
    std::vector<std::string> scriptRoutes;
    void sendToHost (const Bytes& bytes, const std::string& role)
    {
        if (!enqueue (bytes))
        {
            std::fprintf (stderr, "Panel MIDI: invalid message or output queue full\n");
            return;
        }
        if (!role.empty() && role != "mainSynth")
            std::fprintf (stderr, "Panel MIDI: route %s queued on DAW output 0 (%zu bytes)\n",
                          cv::write (cv::Value (role)).c_str(), bytes.size());
    }

    // Page sends have already passed through the page's own filters.
    bool filteringOutput = false;
    void sendScript (Bytes bytes)
    {
        if (filteringOutput || bytes.empty()) return;
        cv::Array array;
        for (auto byte : bytes) array.emplace_back (int (byte));
        cv::Value payload (std::move (array));
        filteringOutput = true;
        struct Reset { bool& flag; ~Reset() { flag = false; } } reset { filteringOutput };
        if (!runtime.filterMidi (false, payload) || !payload.isArray()) return;
        bytes.clear();
        for (auto& item : payload.asArray())
        {
            if (!item.isNumber()) return;
            double n = item.asNumber();
            if (!(n >= 0 && n <= 255) || n != std::floor (n)) return;
            bytes.push_back (uint8_t (n));
        }
        sendToHost (bytes, scriptRoutes.empty() ? "mainSynth" : scriptRoutes.back());
    }

    void drain (const clap_output_events_t* out, double blockMs) noexcept override
    {
        // Keep output at frame zero, ahead of later automation in this block.
        // Never sleep or consume a delayed packet before the host accepts it.
        const double now = audioMs;
        audioMs += blockMs;
        released.store (read);
        auto end = published.load();
        while (read != end)
        {
            const auto& packet = packets[read % packets.size()];
            if (packet.deadline && now < *packet.deadline) break;
            const auto& bytes = packet.bytes;
            if (bytes.front() == 240)
            {
                clap_event_midi_sysex_t e {};
                e.header = {sizeof e, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI_SYSEX, 0};
                e.buffer = bytes.data();
                e.size = uint32_t (bytes.size());
                if (!out->try_push (out, &e.header)) break;
            }
            else
            {
                clap_event_midi_t e {};
                e.header = {sizeof e, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0};
                std::copy (bytes.begin(), bytes.end(), e.data);
                if (!out->try_push (out, &e.header)) break;
            }
            if (packet.deadline) *packet.deadline = now + packet.gapMs;
            ++read;
        }
    }

    static cv::Object describeProfile (const std::string& role, const cv::Value& profile,
                                       const cv::Value* mapping)
    {
        cv::Object result;
        auto id = field (profile, "id");
        auto name = field (profile, "name");
        result.set ("id", id);
        result.set ("name", name.empty() ? id : name);
        result.set ("role", role);
        for (auto key : { "manufacturer", "family", "status", "trust" })
            result.set (key, field (profile, key));
        result.set ("version", field (profile, "profileVersion"));
        for (auto key : { "midiDestination", "midiInput" })
        {
            auto* port = mapping ? mapping->find (key) : nullptr;
            auto label = port ? field (*port, "name") : "";
            if (label.empty() && port) label = field (*port, "id");
            result.set (key, label);
        }
        // The DAW owns routing. Saved endpoint labels cannot establish
        // whether a physical instrument is currently available.
        result.set ("connected", false);
        result.set ("state", "unknown");
        return result;
    }

    // Each instance owns its parsed profiles. Use the same effective
    // settings for script queries, message encoding and dump decoding.
    void loadDeviceOverrides (const cv::Value& panel)
    {
        auto* session = panel.find ("deviceSession");
        if (!devices.isObject()) return;
        auto* mappings = session ? session->find ("roleMappings") : nullptr;
        for (auto& [role, profile] : devices.asObject())
        {
            auto* mapping = mappings ? mappings->find (role) : nullptr;
            if (!profile.isObject() || field (profile, "id").empty()) continue;
            if (!mapping && session) mapping = session->find (role);
            // An explicit export requirement may select a different profile.
            if (mapping && field (*mapping, "profileId") != field (profile, "id")) mapping = nullptr;
            profileInfo.set (role, describeProfile (role, profile, mapping));
            if (!mapping) continue;
            auto merge = [&] (const char* section, const char* key)
            {
                auto* overrides = mapping->find (key);
                if (!overrides || !overrides->isObject()) return;
                auto* defaults = profile.find (section);
                cv::Object result;
                if (defaults && defaults->isObject()) result = defaults->asObject();
                for (auto& [name, value] : overrides->asObject()) result.set (name, value);
                profile.asObject().set (section, std::move (result));
            };
            merge ("variables", "variables");
            merge ("timing", "timingOverrides");
        }
    }

    static cv::Value profileParameters (const cv::Value& profile, const cv::Value& options, bool single)
    {
        using conspire::txt::toLowerCase;
        auto* definitions = profile.find ("parameters");
        if (!definitions || !definitions->isArray()) return single ? cv::Value {} : cv::Value (cv::Array {});
        if (single)
        {
            const auto id = field (options, "id");
            for (auto& def : definitions->asArray())
                if (!id.empty() && field (def, "id") == id) return def;
            return {};
        }

        const auto query = toLowerCase (field (options, "query"));
        const auto group = toLowerCase (field (options, "group"));
        const auto type = toLowerCase (field (options, "type"));
        const auto access = field (options, "access");
        auto* count = options.find ("limit");
        const auto limit = count && count->isNumber() ? std::floor (count->asNumber()) : 0.;
        cv::Array result;
        for (auto& def : definitions->asArray())
        {
            auto matches = [&] (const char* key, const std::string& needle)
            {
                return needle.empty() || toLowerCase (field (def, key)).find (needle) != std::string::npos;
            };
            if (!matches ("group", group) || !matches ("type", type)
                || (!matches ("id", query) && !matches ("name", query))) continue;
            auto* flags = def.find ("access");
            bool writable = !flags || enabled (*flags, "canWrite");
            if ((access == "writable" && !writable) || (access == "readonly" && writable)
                || (access == "realtimeWarning" && (!flags || enabled (*flags, "realtimeSafe")))) continue;
            result.push_back (def);
            if (limit > 0 && result.size() >= limit) break;
        }
        return result;
    }

    const cv::Value* profileRequest (const cv::Value& profile, std::string kind) const
    {
        // As in startDeviceSync, an empty name selects the first startup request.
        if (kind.empty())
        {
            auto* startup = profile.find ("startup");
            auto* sync = startup ? startup->find ("sync") : nullptr;
            if (!sync || !sync->isArray() || sync->asArray().empty()) return nullptr;
            kind = field (sync->asArray().front(), "request");
        }
        auto* requests = profile.find ("requests");
        if (kind.empty() || !requests || !requests->isArray()) return nullptr;
        for (auto& request : requests->asArray())
            if (field (request, "id") == kind) return &request;
        return nullptr;
    }

    static std::optional<double> controlValue (const Parameter& p, const cv::Value& value,
                                               const std::string& form)
    {
        double v = doubleOf (value);
        if (form == "normalizedValue") v = p.info.min_value + v * (p.info.max_value - p.info.min_value);
        else if (value.isString())
        {
            const auto& text = value.asString();
            auto label = std::find (p.labels.begin(), p.labels.end(), text);
            if (label != p.labels.end()) v = p.info.min_value + (label - p.labels.begin());
            else if (text == "on" || text == "true") v = p.info.max_value;
            else if (text == "off" || text == "false") v = p.info.min_value;
            else
            {
                auto end = text.data() + text.size();
                auto parsed = std::from_chars (text.data(), end, v);
                if (parsed.ec != std::errc{} || parsed.ptr != end) return {};
            }
        }
        if (!std::isfinite (v)) return {};
        return p.constrain (v);
    }

    void fillControls (const cv::Object& values, const std::string& role = "mainSynth")
    {
        // Make the whole dump visible to get() before handlers run. Only
        // request a host rescan. Marking a host edit would echo the dump.
        for (auto& p : params)
        {
            if (p.role != role || p.deviceKey.empty()) continue;
            auto* value = values.find (p.deviceKey);
            if (!value || !(value->isNumber() || value->isBool() || value->isString())) continue;
            std::optional<double> next;
            if (value->isString())
                if (auto choices = dumpChoices.find (&p); choices != dumpChoices.end())
                    if (auto match = choices->second.find (value->asString()); match != choices->second.end())
                        next = p.constrain (match->second);
            if (!next) next = controlValue (p, *value, {});
            if (!next) continue;
            auto previous = p.value.load();
            // A pending or concurrent automation change takes precedence.
            if (previous != *next && !p.changed.load() && p.value.compare_exchange_strong (previous, *next))
                scriptWrite = true;
        }
    }

    bool receiveDump (const Bytes& packet, const std::string& role = "mainSynth", bool fromHost = false)
    {
        if (packet.size() < 2 || packet.front() != 0xf0 || packet.back() != 0xf7) return false;
        auto* profile = devices.find (role);
        if (!profile || !profile->find ("dumpDefinitions")) return false;
        std::string kind;
        cv::Object values;
        try
        {
            values = conspire::device::dumpValues (profile->asObject(), packet, &kind);
        }
        catch (const std::exception&)
        {
            // Unrelated SysEx and failed checksums still reach onSysexIn.
            return false;
        }
        auto& state = deviceState[role];
        for (auto& [key, value] : values) state.set (key, value);
        // A partial DT1 can be a single knob turn. Use the exact-length edit
        // decoder before changing the control so followDevice sees the change.
        // Named dumps and multi-parameter reads must never start a gesture.
        if (fromHost && kind.empty() && values.size() == 1)
            followDevice (packet);
        else
            fillControls (values, role);
        InboundScope inbound (runtime);
        cv::Object info;
        info.set ("role", role);
        info.set ("kind", kind);
        info.set ("values", values);
        runtime.dispatchEvent ("onDumpReceived", "", info);
        for (auto& [key, value] : values)
        {
            cv::Object parameter;
            parameter.set ("parameter", key);
            parameter.set ("value", value);
            runtime.dispatchEvent ("onParameterReceived", "", parameter);
        }
        return true;
    }

    // Script writes can address a profile parameter without a corresponding
    // automatable control. Use the same codec as host automation.
    bool writeDevice (const std::string& role, const std::string& key, cv::Value value)
    {
        const auto target = role.empty() ? "mainSynth" : role;
        auto* profile = devices.find (target);
        if (!profile || key.empty()) return false;
        auto* definitions = profile->find ("parameters");
        auto* recipes = profile->find ("messageRecipes");
        if (!definitions || !recipes) return false;
        for (auto& def : definitions->asArray())
        {
            if (field (def, "id") != key) continue;
            if (auto* access = def.find ("access"); access && !enabled (*access, "canWrite")) return false;
            auto type = field (def, "type");
            if ((type == "boolean" || type == "momentary") && value.isNumber()) value = value.asNumber() != 0;
            for (auto& recipe : recipes->asArray())
            {
                if (field (recipe, "id") != field (def, "messageRecipe")) continue;
                using namespace conspire::device;
                if (field (recipe, "kind") == "sysex")
                {
                    if (!enqueueProfile (sysexBytes (profile->asObject(), def.asObject(), recipe.asObject(), value),
                                         target, *profile))
                        return false;
                }
                else
                {
                    auto messages = controlChanges (profile->asObject(), def.asObject(), recipe.asObject(), value);
                    // Reserve room for the entire paired CC or NRPN transaction.
                    if (messages.empty() || messages.size() > packets.size() - (published.load() - released.load()))
                        return false;
                    for (auto cc : messages)
                        if (!enqueueProfile (Bytes (cc.begin(), cc.end()), target, *profile)) return false;
                }
                deviceState[target].set (key, value);
                return true;
            }
        }
        return false;
    }

    void profileWrite (const Parameter& param, double v)
    {
        if (!param.deviceKey.empty()) writeDevice (param.role, param.deviceKey, v);
    }

    Parameter* resolve (const std::string& path)
    {
        for (auto& p : params)
            if (path == p.path || path == p.key) return &p;
        const auto full = path + ".value";
        for (auto& p : params)
            if (full == p.path || full == p.key) return &p;
        return nullptr;
    }

    MidiInDecoder decoder;
    void resetInput() override
    {
        decoder.reset();
        feedback->receive ("");
        endTouches (true);
    }

    void endTouches (bool all)
    {
        const auto now = seconds();
        for (auto it = touchUntil.begin(); it != touchUntil.end();)
        {
            if (!all && now < it->second) { ++it; continue; }
            auto& edits = params[it->first].edits;
            if (edits.following() && edits.finish()) outputReady = true;
            it = touchUntil.erase (it);
        }
    }

    int timerPeriod() const override
    {
        return !touchUntil.empty() || timers.isTicking() || decoder.nextDue() || runtime.animationRunning()
            ? TimerManager::tickMs : 0;
    }

    static double seconds()
    {
        return std::chrono::duration<double> (std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    static std::string midiHex (const Bytes& packet)
    {
        std::string hex;
        for (auto b : packet)
        {
            static constexpr char digits[] = "0123456789ABCDEF";
            if (!hex.empty()) hex += ' ';
            hex += digits[b >> 4];
            hex += digits[b & 15];
        }
        return hex;
    }

    // Match DeviceService's page events. The host port represents mainSynth.
    std::string pageInput() override
    {
        std::string script;
        input.drain ([&] (const Bytes& packet)
        {
            static constexpr const char* kinds[] = { "noteOff", "noteOn", "polyPressure", "cc",
                "programChange", "channelPressure", "pitchBend", "system" };
            bool sysex = packet.front() == 0xf0;
            auto hex = midiHex (packet);
            cv::Object event;
            event.set ("ok", true);
            event.set ("deviceRole", "mainSynth");
            event.set ("messageType", sysex ? "sysex" : kinds[(packet.front() >> 4) - 8]);
            event.set ("hex", hex);
            event.set ("timestampSeconds", seconds());
            auto data = cv::write (event);
            script += "window.panelReceive('midiInputMessage'," + data + ");";
            if (sysex) script += "window.panelReceive('sysexInputMessage'," + data + ");";
        });
        return script;
    }

    void incoming (const Bytes& packet)
    {
        cv::Array array;
        for (auto b : packet) array.emplace_back (int (b));
        deliverInput (cv::Value (std::move (array)), true);
    }

    void followDevice (const Bytes& packet)
    {
        auto changes = feedback->receive (midiHex (packet));
        if (!changes.isObject()) return;
        for (const auto& [key, value] : changes.asObject())
        {
            size_t i = 0;
            if (std::from_chars (key.data(), key.data() + key.size(), i).ec != std::errc {}
                || i >= params.size() || !value.isNumber()) continue;
            auto& p = params[i];
            const auto next = p.constrain (value.asNumber());
            auto previous = p.value.load();
            if (previous == next || p.changed.load() || (p.edits.dragging.load() && !p.edits.following())) continue;
            if (!p.value.compare_exchange_strong (previous, next)) continue;
            p.edits.follow (next);
            touchUntil[i] = seconds() + 0.250;
            outputReady = true;
        }
    }

    // Nested event dispatch clears the caller's script context. Restore it
    // on exit and suppress recursive calls to the same input API.
    struct ScriptInputScope
    {
        BridgeScriptHost& host;
        bool& active;
        ScriptContext caller = host.currentScript();

        ScriptInputScope (BridgeScriptHost& h, bool& flag) : host (h), active (flag) { active = true; }
        ~ScriptInputScope() { active = false; host.enterScript (caller); }
    };

    std::map<std::string, cv::Value> presets;
    bool notifyingPreset = false;

    void notePreset (const std::string& role, const PresetSlot& preset, const std::string& source)
    {
        auto& current = presets[role];
        if (number (current, "slot", -1) == preset.slot && field (current, "source") == source) return;
        auto event = preset.state (role, source);
        current = event;
        ScriptInputScope scope (bridge, notifyingPreset);
        runtime.dispatchEvent ("onPresetChange", "", event);
    }

    cv::Value recallPreset (const std::string& role, const cv::Value& payload)
    {
        cv::Object result;
        auto fail = [&] (const std::string& error)
        {
            result.set ("ok", false);
            result.set ("error", error);
            return result;
        };
        auto* value = payload.find ("slot");
        double slot = value && value->isNumber() ? std::round (value->asNumber()) : -1;
        if (!(slot >= 0 && slot <= 2147483647.)) return fail ("Invalid preset slot");
        result.set ("slot", int (slot));
        if (notifyingPreset) return fail ("Recursive preset recall");
        auto* profile = devices.find (role);
        auto* model = profile ? profile->find ("presets") : nullptr;
        auto* action = model ? model->find ("recall") : nullptr;
        if (!action) return fail ("No preset recall action for " + role);
        PresetSlot info (profile, int (slot));
        if (info.hasBanks && !info.bank) return fail ("Slot outside preset banks");
        auto kind = field (*action, "kind");
        Bytes transaction;
        cv::Array messages;
        auto add = [&] (Bytes bytes)
        {
            messages.emplace_back (midiHex (bytes));
            transaction.insert (transaction.end(), bytes.begin(), bytes.end());
        };
        if (kind == "sysex")
        {
            try { add (info.sysex (*profile, *action)); }
            catch (const std::exception& error) { return fail (error.what()); }
        }
        else
        {
            if (kind != "pc" && kind != "bankPc") return fail ("Unsupported preset recall action");
            auto* vars = profile->find ("variables");
            auto channel = number (*action, "channel", vars ? number (*vars, "channel", 1) : 1);
            if (!(channel >= 1 && channel <= 16)) return fail ("Invalid preset channel");
            if (kind == "bankPc" && info.bank)
            {
                auto select = [&] (const char* key, uint8_t cc)
                {
                    if (auto* v = info.bank->find (key); v && v->isNumber())
                        add ({uint8_t (0xaf + channel), cc, uint8_t (std::clamp (v->asNumber(), 0., 127.))});
                };
                select ("bankMsb", 0);
                select ("bankLsb", 32);
            }
            add ({uint8_t (0xbf + channel), uint8_t (info.program)});
        }
        if (!enqueueProfile (transaction, role, *profile)) return fail ("Cannot queue preset recall");
        notePreset (role, info, "panel");
        result.set ("ok", true);
        result.set ("error", "");
        result.set ("messages", std::move (messages));
        result.set ("name", info.name);
        result.set ("category", info.category);
        return result;
    }

    bool feeding = false, applyingDump = false;
    void deliverInput (cv::Value bytes, bool fromHost = false)
    {
        if (!runtime.filterMidi (true, bytes) || !bytes.isArray() || bytes.asArray().empty()) return;
        std::vector<int> raw;
        for (auto& item : bytes.asArray())
        {
            if (!item.isNumber() || !(item.asNumber() >= 0 && item.asNumber() <= 255)) return;
            raw.push_back (int (item.asNumber()));
        }
        cv::Object event;
        // Only physical input reaches the host as an edit. A script feeding
        // itself MIDI should not start an automation gesture.
        if (fromHost && raw.front() != 0xf0) followDevice (Bytes (raw.begin(), raw.end()));
        event.set ("bytes", bytes);
        event.set ("status", raw.front());
        event.set ("channel", raw.front() & 15);
        event.set ("from", "mainSynth");
        runtime.dispatchEvent ("onMidiIn", "", event);
        auto decoded = decoder.feed ("mainSynth", raw, seconds() * 1000);
        if ((raw.front() & 0xf0) == 0xb0 && raw.size() >= 3 && !decoded.ccTaken)
        {
            event.set ("cc", raw[1]);
            event.set ("value", raw[2]);
            runtime.dispatchEvent ("onCcIn", "", event);
        }
        for (auto& e : decoded.events)
        {
            if (e.name == "onProgramIn" && !notifyingPreset)
            {
                InboundScope inbound (runtime);
                PresetSlot info (devices.find ("mainSynth"), int (number (e.payload, "program")), &e.payload);
                notePreset ("mainSynth", info, "device");
            }
            runtime.dispatchEvent (e.name, "", e.payload);
        }
        if (raw.front() == 0xf0)
        {
            runtime.dispatchEvent ("onSysexIn", "", bytes);
            const Bytes packet (raw.begin(), raw.end());
            if (!receiveDump (packet, fromHost ? inputRole : "mainSynth", fromHost) && fromHost) followDevice (packet);
        }
    }

    cv::Value transportInfo (double bar = 0, double beat = 0) const
    {
        cv::Object data;
        data.set ("valid", position.valid);
        data.set ("playing", position.playing);
        data.set ("recording", position.recording);
        if (position.bpm) data.set ("bpm", position.bpm);
        else data.set ("bpm", cv::Value {});
        data.set ("beats", position.beats);
        data.set ("beatsPerBar", position.numerator ? position.numerator : 4);
        data.set ("source", "host");
        data.set ("bar", bar);
        data.set ("beat", beat);
        return data;
    }

    void dispatch (bool closed, Position next) override
    {
        endTouches (!closed);
        // ce.anim: the runtime keeps the list and this hands it the clock, first, so that an
        // animation a handler starts below begins at now and not at the last tick (the timer
        // stops while nothing needs it). While the page is open its own runtime animates.
        if (closed) runtime.tickAnimations (monotonicMs());
        auto prior = std::exchange (position, next);
        if (closed && (prior.playing != next.playing || std::abs (prior.bpm - next.bpm) > 0.001))
            runtime.dispatchEvent ("onTransport", "panel", transportInfo());

        if (!next.playing || !next.hasBeats || next.beats < 0)
            lastBeat = lastBar = -1;
        else if (auto absolute = std::floor (next.beats); absolute != lastBeat)
        {
            auto width = next.numerator ? next.numerator : 4;
            auto bar = std::floor (absolute / width) + 1;
            lastBeat = absolute;
            bool newBar = std::exchange (lastBar, bar) != bar;
            if (closed)
            {
                auto event = transportInfo (bar, std::fmod (absolute, width) + 1);
                runtime.dispatchEvent ("onBeat", "panel", event);
                if (newBar) runtime.dispatchEvent ("onBar", "panel", event);
            }
        }

        if (closed)
        {
            input.drain ([this] (const Bytes& packet) { incoming (packet); });
            for (auto& e : decoder.flush (seconds() * 1000)) runtime.dispatchEvent (e.name, "", e.payload);
        }
        // While visible the page runs its own timers. TimerManager coalesces
        // missed ticks when the native runtime takes over again.
        if (closed && timers.isTicking()) timers.poll();
        for (auto& param : params)
        {
            if (!param.changed.exchange (false)) continue;
            double v = param.value.load();
            try { profileWrite (param, v); }
            catch (const std::exception& e) { std::fprintf (stderr, "Panel binding: %s\n", e.what()); }
            if (!closed) continue; // The visible player runs its own change handlers.
            auto control = param.path.substr (0, param.path.find ('.'));
            runtime.dispatchEvent ("onValueChange", control, v);
            cv::Object changed;
            changed.set ("target", control);
            changed.set ("value", v);
            runtime.dispatchEvent ("onControlChanged", "", changed);
            runtime.dispatchEvent ("onValueChanged", control, v);
            cv::Object move;
            move.set ("control", control);
            move.set ("path", param.path);
            move.set ("value", v);
            move.set ("id", param.key);
            runtime.dispatchEvent ("onAutomationIn", "", move);
        }
    }

    BridgeScriptHost::Callbacks callbacks()
    {
        BridgeScriptHost::Callbacks cb;
        cb.beginRoute = [this] (const std::string& role) { scriptRoutes.push_back (role); };
        cb.endRoute = [this]
        {
            if (!scriptRoutes.empty()) scriptRoutes.pop_back();
        };
        cb.log = [] (const std::string& message, const cv::Value& value)
        {
            auto detail = value.isNull() ? std::string {} : " " + cv::write (value);
            std::fprintf (stderr, "Panel script: %s%s\n", message.c_str(), detail.c_str());
        };
        cb.feedMidi = [this] (const cv::Value& bytes)
        {
            if (feeding) return;
            ScriptInputScope scope (bridge, feeding);
            deliverInput (bytes);
        };
        cb.applyDump = [this] (const cv::Value& dump)
        {
            // Decoded maps fill controls directly, without a synthetic MIDI event.
            if (dump.isObject()) return fillControls (dump.asObject());
            if (applyingDump || !dump.isArray()) return;
            Bytes packet;
            for (auto& byte : dump.asArray()) packet.push_back (uint8_t (byte.asInt()));
            ScriptInputScope scope (bridge, applyingDump);
            receiveDump (packet);
        };
        cb.transportState = [this] { return transportInfo(); };
        cb.startTimer = [this] (const std::string& id, int ms) { timers.start (id, ms); };
        cb.stopTimer = [this] (const std::string& id) { timers.stop (id); };
        cb.saveSetting = [this] (auto& key, auto& value, auto& scope) { store (scope).set (key, value); };
        cb.loadSetting = [this] (auto& key, auto& scope)
        {
            auto* value = store (scope).find (key);
            return value ? *value : cv::Value {};
        };
        cb.forgetSetting = [this] (auto& key, auto& scope) { return store (scope).remove (key); };
        cb.listSettings = [this] (auto& scope) -> cv::Value
        {
            cv::Array keys;
            for (auto& entry : store (scope)) keys.emplace_back (entry.first);
            return keys;
        };
        cb.panelQuery = [this] (const std::string& kind, const cv::Value&) -> cv::Value
        {
            if (kind == "controls") return controls;
            return {};
        };
        cb.deviceSet = [this] (const std::string& kind, const std::string& key,
                               const cv::Value& value, const std::string& role)
        {
            const bool variable = kind == "variable";
            if (!variable && kind != "timing") return false;
            auto name = conspire::txt::trim (key);
            if (!devices.isObject()) return false;
            auto* profile = devices.asObject().find (role.empty() ? "mainSynth" : role);
            if (!profile || !profile->isObject() || name.empty()) return false;
            const char* section = variable ? "variables" : "timing";
            auto* settings = profile->asObject().find (section);
            if (!variable && (!settings || !settings->find (name))) return false;
            auto parsed = deviceOverrideValue (variable ? "setVariable" : "setTiming", name,
                                               value, 0, variable ? 127 : 60000);
            if (!parsed.ok) return false;
            if (!settings)
            {
                profile->asObject().set (section, cv::Object {});
                settings = profile->asObject().find (section);
            }
            if (!settings->isObject()) return false;
            settings->asObject().set (name, parsed.value);
            return true;
        };
        cb.deviceQuery = [this] (const std::string& query, const cv::Value& payload) -> cv::Value
        {
            auto role = field (payload, "role");
            if (role.empty()) role = "mainSynth";
            if (query == "profile")
            {
                auto* info = profileInfo.find (role);
                return info ? *info : cv::Value {};
            }
            if (query == "connected") return false;
            if (query == "preset")
            {
                auto found = presets.find (role);
                return found == presets.end() ? PresetSlot (nullptr, -1).state (role, "") : found->second;
            }
            if (query == "recallPreset") return recallPreset (role, payload);
            if (query == "read")
            {
                auto it = deviceState.find (role);
                if (it == deviceState.end()) return {};
                auto* value = it->second.find (field (payload, "id"));
                return value ? *value : cv::Value {};
            }
            auto* profile = devices.find (role);
            if (!profile) return {};
            if (query == "variables" || query == "timing")
            {
                auto* settings = profile->find (query);
                return settings && settings->isObject() ? *settings : cv::Value (cv::Object {});
            }
            if (query == "coverage")
            {
                auto* coverage = profile->find ("coverage");
                if (!coverage || !coverage->isObject()) return {};
                auto feature = field (payload, "feature");
                if (feature.empty()) return *coverage;
                for (auto& [name, value] : coverage->asObject())
                    if (conspire::txt::equalsIgnoreCase (name, feature)) return value;
                return {};
            }
            if (query == "parameters" || query == "parameter")
                return profileParameters (*profile, payload, query == "parameter");
            if (query == "dumps" || query == "requests" || query == "recipes")
            {
                const char* key = query == "dumps" ? "dumpDefinitions"
                                : query == "recipes" ? "messageRecipes" : "requests";
                cv::Array ids;
                if (auto* entries = profile->find (key); entries && entries->isArray())
                    for (auto& entry : entries->asArray())
                        if (auto id = field (entry, "id"); !id.empty()) ids.emplace_back (id);
                return ids;
            }
            if (query == "dumpLayout")
            {
                cv::Object layout, encodings;
                if (auto* dumps = profile->find ("dumpDefinitions")) layout.set ("dumps", *dumps);
                if (auto* requests = profile->find ("requests")) layout.set ("requests", *requests);
                if (auto* definitions = profile->find ("parameters"); definitions && definitions->isArray())
                    for (auto& def : definitions->asArray())
                        if (auto id = field (def, "id"); !id.empty())
                            if (auto* encoding = def.find ("encoding")) encodings.set (id, *encoding);
                layout.set ("encodings", std::move (encodings));
                if (auto* timing = profile->find ("timing"))
                    if (auto* gap = timing->find ("minDelayBetweenMessagesMs")) layout.set ("gapMs", *gap);
                return layout;
            }
            if (query != "answers" && query != "answerWaitMs") return {};
            auto* request = profileRequest (*profile, field (payload, "request"));
            if (!request) return {};
            if (query == "answerWaitMs")
            {
                // Allow the profile's full response window plus scheduling slack.
                auto timeout = std::max (1., number (*request, "timeoutMs", 2000));
                auto retries = std::max (0., number (*request, "retries"));
                return std::clamp (timeout * (1 + retries) + 500, 3000., 2147483647.);
            }
            auto* response = request->find ("response");
            return response ? field (*response, "dump") : field (*request, "expectedDump");
        };
        cb.requestDump = [this] (const std::string& kind)
        {
            auto* profile = devices.find ("mainSynth");
            if (!profile) return;
            try
            {
                if (auto* request = profileRequest (*profile, kind))
                    enqueueProfile (conspire::device::requestBytes (profile->asObject(), request->asObject()),
                                    "mainSynth", *profile);
            }
            catch (const std::exception& e)
            {
                std::fprintf (stderr, "Panel dump request: %s\n", e.what());
            }
        };
        cb.deviceWrite = [this] (const std::string& key, const cv::Value& value, const std::string& role)
        {
            try { return writeDevice (role, key, value); }
            catch (const std::exception& e)
            {
                std::fprintf (stderr, "Panel device write: %s\n", e.what());
                return false;
            }
        };
        cb.transmitsTo = [this] (const std::string& path)
        {
            auto* p = resolve (path);
            return p && (!p->deviceKey.empty() || p->cc >= 0 || !p->kind.empty());
        };
        cb.getValue = [this] (const std::string& path, const std::string& form) -> cv::Value
        {
            auto* p = resolve (path);
            if (!p) return {};
            double v = p->value.load();
            if (form == "normalizedValue") return (v - p->info.min_value) / (p->info.max_value - p->info.min_value);
            return v;
        };
        cb.setValue = [this] (const std::string& path, const cv::Value& value, bool transmit, const std::string& form)
        {
            auto* target = resolve (path);
            if (!target) return;
            auto& p = *target;
            auto next = controlValue (p, value, form);
            if (!next) return;
            double v = *next;
            if (p.value.exchange (v) != v) scriptWrite = true;
            if (transmit) { p.pending.store (true); outputReady = true; profileWrite (p, p.value.load()); }
        };
        cb.sendCC = [this] (int ch, int cc, const cv::Value& v)
        { sendScript ({uint8_t (0xaf + ch), uint8_t (cc), uint8_t (doubleOf (v))}); };
        cb.sendNRPN = [this] (int ch, int m, int l, const cv::Value& value)
        {
            auto status = uint8_t (0xaf + ch);
            auto v = int (doubleOf (value));
            sendScript ({status, 99, uint8_t (m), status, 98, uint8_t (l),
                         status, 6, uint8_t (v >> 7), status, 38, uint8_t (v & 127)});
        };
        auto send = [this] (const cv::Value& data, bool sysex)
        {
            Bytes bytes;
            if (data.isString()) bytes = conspire::device::wire::parseHex (data.asString());
            else for (auto& b : data.asArray()) bytes.push_back (uint8_t (doubleOf (b)));
            if (bytes.empty()) return;
            if (sysex && bytes.front() != 240) bytes.insert (bytes.begin(), 240);
            if (sysex && bytes.back() != 247) bytes.push_back (247);
            sendScript (std::move (bytes));
        };
        cb.sendMidi = [send] (const cv::Value& v) { send (v, false); };
        cb.sendSysex = [send] (const cv::Value& v) { send (v, true); };
        return cb;
    }
};
}

std::unique_ptr<Engines> Engines::create (const cv::Value& panel, std::deque<Parameter>& parameters)
{
    return std::make_unique<Player> (panel, parameters);
}
}
