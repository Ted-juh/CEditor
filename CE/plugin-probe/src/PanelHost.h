#pragma once
#include "Edits.h"
#ifdef PROBE_EDITOR
 #include "Editor.h"
#endif
#include <cv/Json.h>
#include <clap/clap.h>
#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace baked
{
extern const char id[], name[];
std::string document();

inline const char* const features[] = { CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, CLAP_PLUGIN_FEATURE_UTILITY, nullptr };
inline const clap_plugin_descriptor_t descriptor {
    CLAP_VERSION, id, name, "Modus Operandi", "https://github.com/Ted-juh/CEditor", "", "", "1.0.0",
    "Exported MIDI panel", features
};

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
    int channel = 0, cc = -1;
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
        auto kind = field (v, "valueKind");
        if (kind == "choice" || kind == "bool") info.flags |= CLAP_PARAM_IS_STEPPED;
        if (kind == "bool") labels = {"Off", "On"};
        if (kind == "choice")
            if (auto* names = v.find ("choiceLabels"); names && names->isArray())
                for (auto& item : names->asArray()) labels.push_back (item.asString());
        info.default_value = constrain (number (v, "defaultValue", info.min_value));
        value.store (info.default_value);
        if (auto* binding = v.find ("midiControl"); binding && binding->isObject())
        {
            channel = int (std::clamp (number (*binding, "channel"), 1., 16.)) - 1;
            if (field (*binding, "kind") == "cc") cc = int (std::clamp (number (*binding, "controller", -1), -1., 127.));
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
        if (cc < 0) return;
        clap_event_midi_t message {};
        message.header = {sizeof message, time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0};
        message.data[0] = uint8_t (0xb0 | channel);
        message.data[1] = uint8_t (cc);
        message.data[2] = uint8_t (std::lround (127 * (value.load() - info.min_value) / (info.max_value - info.min_value)));
        pending.store (!out || !out->try_push (out, &message.header));
    }
};

struct Instance
{
    clap_plugin_t plugin {};
    const clap_host_t* host {};
    cv::Value panel = cv::parse (document());
    std::deque<Parameter> parameters;
    std::map<clap_id, Parameter*> index;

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

    Instance()
    {
        auto* list = panel.find ("exportParameters");
        if (!list) throw std::invalid_argument ("Missing export parameters");
        for (const auto& item : list->asArray())
        {
            auto& param = parameters.emplace_back (item);
            if (!index.emplace (param.info.id, &param).second) throw std::invalid_argument ("Parameter id collision");
        }
    }

    Parameter* find (clap_id key) const
    {
        auto it = index.find (key);
        return it == index.end() ? nullptr : it->second;
    }

    void events (const clap_input_events_t* in, const clap_output_events_t* out, uint32_t frames)
    {
        bool retry = false;
        for (auto& param : parameters)
        {
            if (auto edit = param.edits.emitValue (out, param.info.id))
            {
                param.value.store (param.constrain (*edit));
                param.pending.store (true);
            }
            retry |= param.edits.needsFlush();
            if (frames && param.pending.exchange (false)) param.send (out, 0);
        }
        if (retry && host->request_callback) host->request_callback (host);
        if (!in) return;
        auto count = in->size (in);
        for (uint32_t i = 0; i < count; ++i)
        {
            auto* h = in->get (in, i);
            if (!h || h->space_id != CLAP_CORE_EVENT_SPACE_ID || h->type != CLAP_EVENT_PARAM_VALUE
                || h->size < sizeof (clap_event_param_value_t)) continue;
            auto* change = reinterpret_cast<const clap_event_param_value_t*> (h);
            auto* param = find (change->param_id);
            if (!param || !std::isfinite (change->value)) continue;
            auto next = param->constrain (change->value);
            if (param->value.exchange (next) == next) continue;
            if (h->time < frames) param->send (out, h->time);
            else param->pending.store (true);
        }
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
        auto result = std::to_chars (text, text + size - 1, v);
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
        auto result = std::from_chars (text, end, *v);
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
            for (auto& param : instance (p).parameters) values.set (param.key, param.value.load());
            auto data = cv::write (values);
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
            auto values = cv::parse (data);
            auto& self = instance (p);
            std::vector<std::pair<Parameter*, double>> changes;
            for (auto& param : self.parameters)
                if (auto* v = values.asObject().find (param.key)) changes.emplace_back (&param, param.constrain (v->asNumber()));
            for (auto [param, v] : changes) { param->edits.cancel(); param->value.store (v); param->pending.store (true); }
            if (auto* ext = static_cast<const clap_host_params_t*> (self.host->get_extension (self.host, CLAP_EXT_PARAMS)))
                ext->rescan (self.host, CLAP_PARAM_RESCAN_VALUES);
            return true;
        }
        catch (...) { return false; }
    }
};
}
