#include "PanelHost.h"
#include "BridgeScriptHost.h"
#include "ControlChange.h"
#include "Request.h"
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

cv::Array gather (const cv::Value& panel)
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
    std::array<Bytes, 512> packets;
    std::atomic<unsigned> published {}, released {};
    unsigned read = 0;
    BridgeScriptHost bridge;
    ScriptRuntime runtime;

    Player (const cv::Value& panel, std::deque<Parameter>& parameters)
        : params (parameters), bridge (callbacks()), runtime (bridge)
    {
        bridge.attachRuntime (&runtime);
        runtime.setEnabledModules (ScriptRuntime::modulesFromPanel (panel));
        runtime.loadScripts (gather (panel));
        runtime.onPanelLoad();
        runtime.onPanelReady (true);
    }

    ~Player() override { runtime.onPanelDestroy(); }

    void enqueue (Bytes bytes)
    {
        if (bytes.empty() || bytes.front() < 128 || (bytes.size() > 3 && bytes.front() != 240)) return;
        unsigned slot = published.load();
        if (slot - released.load() >= packets.size()) return;
        packets[slot % packets.size()] = std::move (bytes);
        published.store (slot + 1);
    }

    void drain (const clap_output_events_t* out) noexcept override
    {
        released.store (read);
        auto end = published.load();
        while (read != end)
        {
            const auto& bytes = packets[read % packets.size()];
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
            ++read;
        }
    }

    void profileWrite (const Parameter& param, double v)
    {
        auto* profile = devices.find (param.role);
        if (!profile || param.deviceKey.empty()) return;
        auto* definitions = profile->find ("parameters");
        auto* recipes = profile->find ("messageRecipes");
        if (!definitions || !recipes) return;
        for (auto& def : definitions->asArray())
        {
            if (field (def, "id") != param.deviceKey) continue;
            if (auto* access = def.find ("access"); access && !enabled (*access, "canWrite")) return;
            cv::Value value (v);
            auto type = field (def, "type");
            if (type == "boolean" || type == "momentary") value = v != 0;
            for (auto& recipe : recipes->asArray())
            {
                if (field (recipe, "id") != field (def, "messageRecipe")) continue;
                using namespace conspire::device;
                if (field (recipe, "kind") == "sysex")
                    enqueue (sysexBytes (profile->asObject(), def.asObject(), recipe.asObject(), value));
                else
                    for (auto cc : controlChanges (profile->asObject(), def.asObject(), recipe.asObject(), value))
                        enqueue (Bytes (cc.begin(), cc.end()));
                return;
            }
        }
    }

    void dispatch (bool closed) override
    {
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
        cb.getValue = [this] (const std::string& path, const std::string& form) -> cv::Value
        {
            for (auto& p : params)
                if (path == p.path || path == p.key)
                {
                    double v = p.value.load();
                    if (form == "normalizedValue") return (v - p.info.min_value) / (p.info.max_value - p.info.min_value);
                    return v;
                }
            return {};
        };
        cb.setValue = [this] (const std::string& path, const cv::Value& value, bool transmit, const std::string& form)
        {
            for (auto& p : params)
                if (path == p.path || path == p.key)
                {
                    double v = doubleOf (value);
                    if (form == "normalizedValue") v = p.info.min_value + v * (p.info.max_value - p.info.min_value);
                    if (!std::isfinite (v)) return;
                    p.value.store (p.constrain (v));
                    if (transmit) { p.pending.store (true); profileWrite (p, p.value.load()); }
                    return;
                }
        };
        cb.sendCC = [this] (int ch, int cc, const cv::Value& v)
        { enqueue ({uint8_t (0xaf + ch), uint8_t (cc), uint8_t (doubleOf (v))}); };
        cb.sendNRPN = [this] (int ch, int m, int l, const cv::Value& value)
        {
            auto status = uint8_t (0xaf + ch);
            auto v = int (doubleOf (value));
            enqueue ({status, 99, uint8_t (m)});
            enqueue ({status, 98, uint8_t (l)});
            enqueue ({status, 6, uint8_t (v >> 7)});
            enqueue ({status, 38, uint8_t (v & 127)});
        };
        auto send = [this] (const cv::Value& data, bool sysex)
        {
            Bytes bytes;
            if (data.isString()) bytes = conspire::device::wire::parseHex (data.asString());
            else for (auto& b : data.asArray()) bytes.push_back (uint8_t (doubleOf (b)));
            if (bytes.empty()) return;
            if (sysex && bytes.front() != 240) bytes.insert (bytes.begin(), 240);
            if (sysex && bytes.back() != 247) bytes.push_back (247);
            enqueue (std::move (bytes));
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
