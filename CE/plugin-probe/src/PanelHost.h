#pragma once
#include "Edits.h"
#include "PanelTransport.h"
#include "PanelMidiInput.h"
#ifdef PROBE_EDITOR
 #include "Editor.h"
#endif
#include <cb/Number.h>
#include <cv/Json.h>
#include <clap/clap.h>
#include <algorithm>
#include <array>
#include <memory>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include <utility>
#include <thread>
#include <chrono>

namespace baked
{
extern const char id[], name[], vendor[], version[];
std::string document();

#ifdef PANEL_SIDECAR
const clap_plugin_descriptor_t* sidecarDescriptor() noexcept;
#else
inline const char* const features[] = { CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, CLAP_PLUGIN_FEATURE_UTILITY, nullptr };
inline const clap_plugin_descriptor_t descriptor {
    CLAP_VERSION, id, name, vendor, "https://github.com/Ted-juh/CEditor", "", "", version,
    "Exported MIDI panel", features
};

#endif

inline double number (const cv::Value& v, const char* key, double fallback = 0)
{
    auto* field = v.find (key);
    return field && !field->isNull() ? field->asNumber() : fallback;
}

inline std::string field (const cv::Value& v, const char* key)
{
    auto* f = v.find (key);
    return f && f->isString() ? f->asString() : "";
}

struct Parameter
{
    std::string key;
    clap_param_info_t info {};
    std::vector<std::string> labels;
    std::atomic<double> value {};
    std::atomic<bool> pending {};
    probe::Edits edits;
    std::string path, role, deviceKey, kind;
    std::atomic<bool> changed {};
    int channel = 0, cc = -1, msb = 0, lsb = 0;
    bool wide = false, deselect = false;
    unsigned resume = 0; // process thread, first unsent packet in a multi-CC write
    static_assert (std::atomic<double>::is_always_lock_free);

    explicit Parameter (const cv::Value& v) : key (field (v, "id"))
    {
        if (key.empty()) throw std::invalid_argument ("Missing parameter id");
        // Keep ids stable across control reordering. VST3 reserves the top bit.
        uint32_t hash = 2166136261u;
        for (unsigned char c : key) hash = (hash ^ c) * 16777619u;
        info.id = hash & 0x7fffffffu;
        info.flags = CLAP_PARAM_IS_AUTOMATABLE | CLAP_PARAM_REQUIRES_PROCESS;
        auto label = field (v, "label");
        std::snprintf (info.name, sizeof info.name, "%s", label.empty() ? key.c_str() : label.c_str());
        info.min_value = number (v, "min");
        info.max_value = number (v, "max", 1);
        if (!(info.max_value > info.min_value)) throw std::invalid_argument ("Empty parameter range");
        path = field (v, "path");
        if (path.empty()) path = key;
        role = field (v, "deviceRole");
        if (role.empty()) role = "mainSynth";
        deviceKey = field (v, "deviceParameterId");
        auto valueKind = field (v, "valueKind");
        if (valueKind == "choice" || valueKind == "bool") info.flags |= CLAP_PARAM_IS_STEPPED;
        if (valueKind == "bool") labels = {"Off", "On"};
        if (valueKind == "choice")
            if (auto* names = v.find ("choiceLabels"); names && names->isArray())
                for (auto& item : names->asArray()) labels.push_back (item.asString());
        info.default_value = constrain (number (v, "defaultValue", info.min_value));
        value.store (info.default_value);
        if (auto* binding = v.find ("midiControl"); binding && binding->isObject())
        {
            channel = int (std::clamp (number (*binding, "channel"), 1., 16.)) - 1;
            kind = field (*binding, "kind");
            msb = int (std::clamp (number (*binding, "parameterMsb"), 0., 127.));
            lsb = int (std::clamp (number (*binding, "parameterLsb"), 0., 127.));
            wide = number (*binding, "valueResolution") == 14;
            if (auto* n = binding->find ("nullAfterSend")) deselect = n->isBool() && n->asBool();
            if (kind == "cc") cc = int (std::clamp (number (*binding, "controller", -1), -1., 127.));
        }
        else cc = int (std::clamp (number (v, "midiCC", -1), -1., 127.));
    }

    double constrain (double v) const
    {
        if (info.flags & CLAP_PARAM_IS_STEPPED) v = std::round (v);
        return std::clamp (v, info.min_value, info.max_value);
    }

    void send (const clap_output_events_t* out, uint32_t time)
    {
        if (!deviceKey.empty()) return;
        const int v = int (std::lround (std::clamp (value.load(), 0., wide ? 16383. : 127.)));
        unsigned packet = 0;
        auto emit = [&] (int status, int a, int b = 0)
        {
            if (packet++ < resume) return true;
            clap_event_midi_t message {};
            message.header = {sizeof message, time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0};
            message.data[0] = uint8_t (status | channel);
            message.data[1] = uint8_t (a);
            message.data[2] = uint8_t (b);
            if (out && out->try_push (out, &message.header)) return true;
            resume = packet - 1;
            pending.store (true);
            return false;
        };
        if (kind == "nrpn" || kind == "rpn")
        {
            const int select = kind == "rpn" ? 101 : 99;
            if (!emit (0xb0, select, msb) || !emit (0xb0, select - 1, lsb)
                || !emit (0xb0, 6, wide ? v >> 7 : v) || (wide && !emit (0xb0, 38, v & 127))) return;
            if (deselect && (!emit (0xb0, select, 127) || !emit (0xb0, select - 1, 127))) return;
        }
        else if (kind == "aftertouch" || kind == "programChange")
        {
            if (!emit (kind == "aftertouch" ? 0xd0 : 0xc0, std::min (127, v))) return;
        }
        else if (cc >= 0 && !emit (0xb0, cc, std::min (127, v))) return;
        resume = 0;
        pending.store (false);
    }
};

#ifdef PANEL_ENGINES
struct Engines
{
    virtual ~Engines() = default;
    virtual void adoptCallingThread() noexcept = 0;
    bool scriptWrite = false, outputReady = false;
    MidiInput input;
    virtual void resetInput() = 0;
    virtual std::string pageInput() = 0;
    virtual int timerPeriod() const = 0;
    virtual cv::Value session() const = 0;
    virtual void snapshotScripts() = 0;
    virtual void restoreScripts (const cv::Value&) = 0;
    virtual void resumeScripts() = 0;
    /** The page is opening and animates by itself from here; resumeScripts carries on. */
    virtual void holdAnimations() = 0;
    bool restored = false, notifyPage = false;
    virtual void receive (std::string_view, const cv::Value&) = 0;
    virtual void dispatch (bool closed, Position) = 0;
    virtual void drain (const clap_output_events_t*, double blockMs) noexcept = 0;
    static std::unique_ptr<Engines> create (const cv::Value&, std::deque<Parameter>&);
};
#endif

struct Instance
{
    clap_plugin_t plugin {};
    const clap_host_t* host {};
    cv::Value panel = cv::parse (document());
    std::deque<Parameter> parameters;
    std::map<clap_id, Parameter*> index;
    std::atomic<bool> retryFlush {};

    unsigned width = unsigned (std::clamp (number (panel, "width", 800), 100., 4096.));
    unsigned height = unsigned (std::clamp (number (panel, "height", 600), 100., 4096.));
#ifdef PROBE_EDITOR
    std::atomic<const void*> guiThread { nullptr };
    std::unique_ptr<probe::Editor> editor;
#endif

    bool endGestures()
    {
        bool changed = false;
        for (auto& param : parameters) changed |= param.edits.finish();
        return changed;
    }

   #ifdef PANEL_ENGINES
    // LV2 can save from a host thread while the editor handles a message.
    // Only non-audio paths take this lock. GUI teardown can re-enter mainThread.
    std::recursive_mutex sessionLock;
    Transport transport;
    double sampleRate = 48000;
    Position position;
    std::unique_ptr<Engines> engines;
    const clap_host_timer_support_t* timerHost = nullptr;
    std::atomic<clap_id> scriptTimer { CLAP_INVALID_ID };
    std::atomic<bool> tickRequested {};
    std::thread fallback;
    std::atomic<bool> fallbackDone {};   // std::jthread is not in the macOS C++ library

    // A wrapper can deliver timer notifications on its idle thread. Only
    // on_main_thread touches the script runtime or changes registrations.
    void requestTick()
    {
        if (host->request_callback && !tickRequested.exchange (true))
            host->request_callback (host);
    }

    void stopClock()
    {
        auto id = scriptTimer.exchange (CLAP_INVALID_ID);
        if (id != CLAP_INVALID_ID) timerHost->unregister_timer (host, id);
        if (fallback.joinable())
        {
            fallbackDone.store (true);
            fallback.join();
            fallbackDone.store (false);
        }
    }

    void syncClock()
    {
        auto period = engines->timerPeriod();
       #ifdef PROBE_EDITOR
        if (editor) period = 0;
       #endif
        if (!period) { stopClock(); return; }
        if (scriptTimer.load() != CLAP_INVALID_ID || fallback.joinable()) return;
       #ifdef PROBE_EDITOR
        timerHost = static_cast<const clap_host_timer_support_t*> (host->get_extension (host, CLAP_EXT_TIMER_SUPPORT));
        clap_id id = CLAP_INVALID_ID;
        if (timerHost && timerHost->register_timer (host, period, &id))
        {
            scriptTimer.store (id);
            return;
        }
       #endif
        // Timer support is optional. This thread only wakes the host.
        fallback = std::thread ([this, period]
        {
            while (!fallbackDone.load())
            {
                std::this_thread::sleep_for (std::chrono::milliseconds (period));
                if (!fallbackDone.load()) requestTick();
            }
        });
    }

    ~Instance() { stopClock(); }
   #endif

    bool pageOpen() const
    {
       #ifdef PROBE_EDITOR
        return editor != nullptr;
       #else
        return false;
       #endif
    }

   #ifdef PANEL_ENGINES
    static bool validSession (const cv::Value* scripts)
    {
        auto* storage = scripts ? scripts->find ("storage") : nullptr;
        auto* state = scripts ? scripts->find ("dawState") : nullptr;
        if (!storage || !state || !state->isObject()) return false;
        for (auto key : { "panel", "local" })
            if (!storage->find (key) || !storage->find (key)->isObject()) return false;
        return true;
    }

    void applySession (const cv::Value& scripts)
    {
        engines->restoreScripts (scripts);
        engines->notifyPage = pageOpen();
        if (!pageOpen()) engines->resumeScripts();
        requestTick();
    }
   #endif

    void mainThread()
    {
       #ifdef PANEL_ENGINES
        std::lock_guard guard (sessionLock);
        tickRequested.store (false);
        position = transport.read();
        try
        {
            engines->dispatch (!pageOpen(), position);
            syncClock();
            if (std::exchange (engines->scriptWrite, false))
                if (auto* ext = static_cast<const clap_host_params_t*> (host->get_extension (host, CLAP_EXT_PARAMS)))
                    ext->rescan (host, CLAP_PARAM_RESCAN_VALUES);
            if (std::exchange (engines->outputReady, false) && host->request_process) host->request_process (host);
        }
        catch (...) {}
       #endif
    }

    Instance()
    {
        auto* list = panel.find ("exportParameters");
        if (!list) throw std::invalid_argument ("Missing export parameters");
        for (const auto& item : list->asArray())
        {
            auto& param = parameters.emplace_back (item);
            if (auto [it, inserted] = index.emplace (param.info.id, &param); !inserted)
            {
                std::fprintf (stderr, "Skipping parameter %s (host id already used by %s)\n",
                              param.key.c_str(), it->second->key.c_str());
                parameters.pop_back();
            }
        }
       #ifdef PANEL_ENGINES
        engines = Engines::create (panel, parameters);
       #endif
    }

    Parameter* find (clap_id key) const
    {
        auto it = index.find (key);
        return it == index.end() ? nullptr : it->second;
    }

    void events (const clap_input_events_t* in, const clap_output_events_t* out, uint32_t frames,
                 const clap_event_transport_t* pos = nullptr)
    {
       #ifdef PANEL_ENGINES
        if (frames && out) engines->drain (out, 1000.0 * frames / sampleRate);
       #endif
        bool retry = false;
        for (auto& param : parameters)
        {
            bool feedback = false;
            if (auto edit = param.edits.emitValue (out, param.info.id, &feedback))
            {
                // Device values already took effect on receipt. A delayed
                // host acknowledgement must not roll back a newer value.
                if (!feedback)
                {
                    param.value.store (param.constrain (*edit));
                    param.pending.store (true);
                    param.changed.store (true);
                }
                retry = true;
            }
            retry |= param.edits.needsFlush();
            if (frames && param.pending.exchange (false)) param.send (out, 0);
        }
        if (retry && host->request_callback && !retryFlush.exchange (true)) host->request_callback (host);
        auto count = in ? in->size (in) : 0;
        for (uint32_t i = 0; i < count; ++i)
        {
            auto* h = in->get (in, i);
           #ifdef PANEL_ENGINES
            if (h && h->time < frames && h->space_id == CLAP_CORE_EVENT_SPACE_ID && engines->input.accept (*h))
                requestTick();
           #endif
            if (h && h->space_id == CLAP_CORE_EVENT_SPACE_ID && h->type == CLAP_EVENT_TRANSPORT
                && h->size >= sizeof (clap_event_transport_t) && h->time < frames)
                pos = reinterpret_cast<const clap_event_transport_t*> (h);
            if (!h || h->space_id != CLAP_CORE_EVENT_SPACE_ID || h->type != CLAP_EVENT_PARAM_VALUE
                || h->size < sizeof (clap_event_param_value_t)) continue;
            auto* change = reinterpret_cast<const clap_event_param_value_t*> (h);
            auto* param = find (change->param_id);
            if (!param || !std::isfinite (change->value)) continue;
            auto next = param->constrain (change->value);
            if (param->value.exchange (next) == next) continue;
            if (!param->changed.exchange (true) && host->request_callback) host->request_callback (host);
            if (h->time < frames) param->send (out, h->time);
            else param->pending.store (true);
        }
       #ifdef PANEL_ENGINES
        if (frames && transport.publish (Position::from (pos), frames)) requestTick();
       #else
        (void) pos;
       #endif
    }
};

inline Instance& instance (const clap_plugin_t* p) { return *static_cast<Instance*> (p->plugin_data); }

inline const clap_plugin_params_t params {
    [] (const clap_plugin_t* p) { return uint32_t (instance (p).parameters.size()); },
    [] (const clap_plugin_t* p, uint32_t i, clap_param_info_t* info)
    {
        auto& list = instance (p).parameters;
        if (i >= list.size()) return false;
        *info = list[i].info;
        return true;
    },
    [] (const clap_plugin_t* p, clap_id key, double* v)
    {
        auto* param = instance (p).find (key);
        if (!param) return false;
        *v = param->value.load();
        return true;
    },
    [] (const clap_plugin_t* p, clap_id key, double v, char* text, uint32_t size)
    {
        auto* param = instance (p).find (key);
        if (!param || !size || !std::isfinite (v)) return false;
        auto i = param->constrain (v) - param->info.min_value;
        if (i >= 0 && i < param->labels.size())
            return std::snprintf (text, size, "%s", param->labels[size_t (i)].c_str()) < int (size);
        auto result = std::to_chars (text, text + size - 1, param->constrain (v), std::chars_format::general, 7);
        if (result.ec != std::errc{}) return false;
        *result.ptr = 0;
        return true;
    },
    [] (const clap_plugin_t* p, clap_id key, const char* text, double* v)
    {
        auto* param = instance (p).find (key);
        if (!param) return false;
        for (size_t i = 0; i < param->labels.size(); ++i)
            if (param->labels[i] == text) { *v = param->info.min_value + i; return true; }
        auto end = text + std::strlen (text);
        auto result = cb::readDouble (text, end, *v);
        return result.ec == std::errc{} && result.ptr == end && std::isfinite (*v) && *v == param->constrain (*v);
    },
    [] (const clap_plugin_t* p, const clap_input_events_t* in, const clap_output_events_t* out)
    { instance (p).events (in, out, 0); }
};

// Use the authored keys for project recall, independent of parameter order.
inline const clap_plugin_state_t state {
    [] (const clap_plugin_t* p, const clap_ostream_t* stream) -> bool
    {
        try
        {
            cv::Object values;
            auto& self = instance (p);
            cv::Object project;
           #ifdef PANEL_ENGINES
            if (!self.pageOpen()) self.engines->snapshotScripts();
            project.set ("scripts", self.engines->session());
           #endif
            for (auto& param : self.parameters) values.set (param.key, param.value.load());
            project.set ("parameters", values);
            auto data = cv::write (project);
            if (data.size() > 16777216) return false;
            for (size_t pos = 0; pos < data.size();)
            {
                auto n = stream->write (stream, data.data() + pos, data.size() - pos);
                if (n <= 0 || uint64_t (n) > data.size() - pos) return false;
                pos += size_t (n);
            }
            return true;
        }
        catch (...) { return false; }
    },
    [] (const clap_plugin_t* p, const clap_istream_t* stream) -> bool
    {
        try
        {
            std::string data;
            char chunk[4096];
            for (;;)
            {
                auto n = stream->read (stream, chunk, sizeof chunk);
                if (!n) break;
                if (n < 0 || uint64_t (n) > sizeof chunk || data.size() + n > 16777216) return false;
                data.append (chunk, size_t (n));
            }
            auto project = cv::parse (data);
            auto* values = project.find ("parameters");
            if (!values || !values->isObject()) return false;
           #ifdef PANEL_ENGINES
            auto* scripts = project.find ("scripts");
            if (!Instance::validSession (scripts)) return false;
           #endif
            auto& self = instance (p);
            std::vector<std::pair<Parameter*, double>> changes;
            for (auto& param : self.parameters)
                if (auto* v = values->find (param.key)) changes.emplace_back (&param, param.constrain (v->asNumber()));
            for (auto [param, v] : changes) { param->edits.cancel(); param->value.store (v); param->pending.store (true); }
           #ifdef PANEL_ENGINES
            self.applySession (*scripts);
           #endif
            if (auto* ext = static_cast<const clap_host_params_t*> (self.host->get_extension (self.host, CLAP_EXT_PARAMS)))
                ext->rescan (self.host, CLAP_PARAM_RESCAN_VALUES);
            return true;
        }
        catch (...) { return false; }
    }
};
}
