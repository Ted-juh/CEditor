#include "Knob.h"
#include "Edits.h"
#ifdef PROBE_EDITOR
 #include "Editor.h"
#endif
#include <clap/clap.h>
#include <charconv>
#include <cstring>
#include <new>

#ifdef BAKED_PANEL
 #include "PanelHost.h"
#endif

namespace
{
#ifdef BAKED_PANEL
using namespace baked;
#else
using probe::Knob;
constexpr clap_id cutoff = 1;
const char* const features[] = { CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, CLAP_PLUGIN_FEATURE_UTILITY, nullptr };
const clap_plugin_descriptor_t descriptor {
    CLAP_VERSION, "org.tedjuh.panel-probe", "Panel Probe", "Modus Operandi",
    "https://github.com/Ted-juh/CEditor", "", "", "0.1.0", "One knob sending MIDI CC 74", features
};

struct Instance
{
    clap_plugin_t plugin {};
    const clap_host_t* host;
    unsigned width = 340, height = 340;
    bool endGestures() { return edits.finish(); }
    Knob knob;
    probe::Edits edits;
#ifdef PROBE_EDITOR
    std::atomic<const void*> guiThread { nullptr };
    std::unique_ptr<probe::Editor> editor;
#endif
    // flush() can arrive while playback is stopped. Only process() can send MIDI.
    std::atomic<bool> pending { false };

    void send (const clap_output_events_t* output, uint32_t time) noexcept
    {
        clap_event_midi_t event {};
        event.header = { sizeof event, time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0 };
        const auto message = knob.midi();
        std::memcpy (event.data, message.data(), message.size());
        pending.store (!output || !output->try_push (output, &event.header));
    }

    void events (const clap_input_events_t* input, const clap_output_events_t* output, uint32_t frames)
    {
        const auto snapshot = knob.snapshot();
        if (auto value = edits.emit (output, cutoff); knob.applyEdit (snapshot, value))
            pending.store (true);
        // A stopped host may never deliver another block. Request a main-thread
        // flush if the output queue filled or another edit arrived in the meantime.
        if (edits.needsFlush() && host->request_callback)
            host->request_callback (host);
        if (frames && pending.exchange (false))
            send (output, 0);
        if (!input) return;
        const auto count = input->size (input);
        for (uint32_t index = 0; index < count; ++index)
        {
            const auto* header = input->get (input, index);
            if (!header || header->space_id != CLAP_CORE_EVENT_SPACE_ID || header->type != CLAP_EVENT_PARAM_VALUE
                || header->size < sizeof (clap_event_param_value_t))
                continue;
            const auto* change = reinterpret_cast<const clap_event_param_value_t*> (header);
            const auto before = knob.value();
            if (change->param_id != cutoff || !knob.set (change->value) || knob.value() == before)
                continue;
            if (header->time < frames)
                send (output, header->time);
            else
                pending.store (true);
        }
    }
};

Instance& instance (const clap_plugin_t* plugin)
{
    return *static_cast<Instance*> (plugin->plugin_data);
}

const clap_plugin_params_t params {
    [] (const clap_plugin_t*) -> uint32_t { return 1; },
    [] (const clap_plugin_t*, uint32_t index, clap_param_info_t* info)
    {
        if (index != 0) return false;
        *info = {};
        info->id = cutoff;
        info->flags = CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_AUTOMATABLE | CLAP_PARAM_REQUIRES_PROCESS;
        std::strcpy (info->name, "Cutoff");
        info->max_value = 127;
        info->default_value = Knob::initial;
        return true;
    },
    [] (const clap_plugin_t* p, clap_id id, double* value)
    {
        if (id != cutoff) return false;
        *value = instance (p).knob.value();
        return true;
    },
    [] (const clap_plugin_t*, clap_id id, double value, char* text, uint32_t capacity)
    {
        if (id != cutoff || capacity < 2 || !std::isfinite (value) || value < 0 || value > 127) return false;
        auto result = std::to_chars (text, text + capacity - 1, std::lround (value));
        if (result.ec != std::errc {}) return false;
        *result.ptr = 0;
        return true;
    },
    [] (const clap_plugin_t*, clap_id id, const char* text, double* value)
    {
        if (id != cutoff) return false;
        const auto* end = text + std::strlen (text);
        unsigned number = 0;
        auto result = std::from_chars (text, end, number);
        if (result.ec != std::errc {} || result.ptr != end || number > 127) return false;
        *value = number;
        return true;
    },
    [] (const clap_plugin_t* p, const clap_input_events_t* in, const clap_output_events_t* out)
    {
        instance (p).events (in, out, 0);
    }
};

// Hosts may transfer fewer bytes than requested, including one byte per call.
template<class Transfer>
bool transfer (Knob::State& state, Transfer next)
{
    size_t pos = 0;
    while (pos < state.size())
    {
        const auto remaining = state.size() - pos;
        const auto n = next (state.data() + pos, remaining);
        if (n <= 0 || static_cast<uint64_t> (n) > remaining) return false;
        pos += static_cast<size_t> (n);
    }
    return true;
}

const clap_plugin_state_t state {
    [] (const clap_plugin_t* p, const clap_ostream_t* stream)
    {
        auto data = instance (p).knob.save();
        return transfer (data, [stream] (auto* bytes, auto n) { return stream->write (stream, bytes, n); });
    },
    [] (const clap_plugin_t* p, const clap_istream_t* stream)
    {
        Knob::State data {};
        auto& self = instance (p);
        if (!transfer (data, [stream] (auto* bytes, auto n) { return stream->read (stream, bytes, n); })
            || !Knob::valid (data)) return false;
        self.edits.cancel();
        self.knob.restore (data);
#ifdef PROBE_EDITOR
        if (self.editor) self.editor->resetDrag();
#endif
        self.pending.store (true);
        if (auto* ext = static_cast<const clap_host_params_t*> (self.host->get_extension (self.host, CLAP_EXT_PARAMS)))
        {
            ext->rescan (self.host, CLAP_PARAM_RESCAN_VALUES);
            ext->request_flush (self.host);
        }
        else if (self.host->request_process)
            self.host->request_process (self.host);
        return true;
    }
};

#endif

#ifdef PANEL_ENGINES
constexpr bool midiInput = true;
#else
constexpr bool midiInput = false;
#endif
const clap_plugin_note_ports_t notes {
    [] (const clap_plugin_t*, bool input) -> uint32_t { return input && !midiInput ? 0 : 1; },
    [] (const clap_plugin_t*, uint32_t index, bool input, clap_note_port_info_t* info)
    {
        if ((input && !midiInput) || index != 0) return false;
        *info = { 0, CLAP_NOTE_DIALECT_MIDI, CLAP_NOTE_DIALECT_MIDI, "MIDI Out" };
        if (input) std::strcpy (info->name, "MIDI In");
        return true;
    }
};

const clap_plugin_audio_ports_t audio {
    [] (const clap_plugin_t*, bool) -> uint32_t { return 1; },
    [] (const clap_plugin_t*, uint32_t index, bool input, clap_audio_port_info_t* info)
    {
        if (index != 0) return false;
        *info = {};
        std::strcpy (info->name, input ? "Input" : "Output");
        info->flags = CLAP_AUDIO_PORT_IS_MAIN;
        info->channel_count = 2;
        info->port_type = CLAP_PORT_STEREO;
        return true;
    }
};

clap_process_status CLAP_ABI process (const clap_plugin_t* p, const clap_process_t* block)
{
    if (block->frames_count)
    {
        if (block->audio_inputs_count != 1 || block->audio_outputs_count != 1) return CLAP_PROCESS_ERROR;
        const auto& in = block->audio_inputs[0];
        auto& out = block->audio_outputs[0];
        if (!in.data32 || !out.data32 || in.channel_count != 2 || out.channel_count != 2) return CLAP_PROCESS_ERROR;
        for (unsigned i = 0; i < 2; ++i)
            if (out.data32[i] != in.data32[i])
                std::memcpy (out.data32[i], in.data32[i], sizeof (float) * block->frames_count);
        out.constant_mask = in.constant_mask;
    }
   #ifdef BAKED_PANEL
    instance (p).events (block->in_events, block->out_events, block->frames_count, block->transport);
   #else
    instance (p).events (block->in_events, block->out_events, block->frames_count);
   #endif
    return CLAP_PROCESS_CONTINUE;
}

#ifdef PROBE_EDITOR
using probe::Editor;
// A wrapper idle thread may deliver timers even while the main thread tears down the GUI.
thread_local char threadToken;
bool editorSize (const clap_plugin_t* p, uint32_t* w, uint32_t* h)
{
    auto& self = instance (p);
#ifdef _WIN32
    if (self.editor)
    {
        self.editor->pixelSize (*w, *h);
        return true;
    }
#endif
    *w = self.width;
    *h = self.height;
    return true;
}

const clap_plugin_gui_t gui {
    [] (const clap_plugin_t*, const char* api, bool floating) { return Editor::supports (api, floating); },
    [] (const clap_plugin_t*, const char** api, bool* floating)
    {
        *api = Editor::api();
        *floating = false;
        return true;
    },
    [] (const clap_plugin_t* p, const char* api, bool floating)
    {
        auto& self = instance (p);
       #ifdef PANEL_ENGINES
        std::lock_guard guard (self.sessionLock);
       #endif
        if (self.editor || !Editor::supports (api, floating)) return false;
       #ifdef BAKED_PANEL
        try { self.editor = Editor::create (self); }
       #else
        try { self.editor = Editor::create (self.host, self.knob, self.edits); }
       #endif
        catch (...) { return false; }
        if (self.editor) self.guiThread.store (&threadToken);
       #ifdef PANEL_ENGINES
        if (self.editor)
        {
            self.stopClock();
            self.engines->resetInput();
            try { self.engines->snapshotScripts(); } catch (...) {}
            try { self.engines->holdAnimations(); } catch (...) {}
        }
       #endif
        return self.editor != nullptr;
    },
    [] (const clap_plugin_t* p)
    {
        auto& self = instance (p);
       #ifdef PANEL_ENGINES
        std::lock_guard guard (self.sessionLock);
       #endif
        self.guiThread.store (nullptr);
        self.editor.reset();
       #ifdef PANEL_ENGINES
        self.endGestures();
        try { self.engines->resumeScripts(); } catch (...) {}
        p->on_main_thread (p);
       #else
        if (self.endGestures()) p->on_main_thread (p);
       #endif
    },
#ifdef _WIN32
    [] (const clap_plugin_t* p, double scale) { auto& e = instance (p).editor; return e && e->setScale (scale); },
#else
    [] (const clap_plugin_t*, double) { return false; },
#endif
    editorSize,
    // Fixed panel layout. A scale change changes the sole allowed size.
    [] (const clap_plugin_t*) { return false; },
    [] (const clap_plugin_t*, clap_gui_resize_hints_t*) { return false; },
#ifdef _WIN32
    editorSize,
#else
    [] (const clap_plugin_t*, uint32_t*, uint32_t*) { return false; },
#endif
    [] (const clap_plugin_t* p, uint32_t w, uint32_t h)
    {
        uint32_t width, height;
        return editorSize (p, &width, &height) && w == width && h == height;
    },
    [] (const clap_plugin_t* p, const clap_window_t* parent)
    {
        auto& editor = instance (p).editor;
        return editor && parent && editor->attach (*parent);
    },
    [] (const clap_plugin_t*, const clap_window_t*) { return false; },
    [] (const clap_plugin_t*, const char*) {},
    [] (const clap_plugin_t* p) { auto& e = instance (p).editor; return e && e->show (true); },
    [] (const clap_plugin_t* p) { auto& e = instance (p).editor; return e && e->show (false); }
};

const clap_plugin_timer_support_t timers {
    [] (const clap_plugin_t* p, clap_id id)
    {
        auto& self = instance (p);
       #ifdef PANEL_ENGINES
        if (id != CLAP_INVALID_ID && id == self.scriptTimer.load()) { self.requestTick(); return; }
       #endif
        if (self.guiThread.load() != &threadToken) return;
        if (auto& editor = self.editor)
            editor->tick (id);
    }
};
#endif

const void* CLAP_ABI extension (const clap_plugin_t*, const char* id)
{
#ifdef PROBE_EDITOR
    if (!std::strcmp (id, CLAP_EXT_GUI)) return &gui;
    if (!std::strcmp (id, CLAP_EXT_TIMER_SUPPORT)) return &timers;
#endif
    if (!std::strcmp (id, CLAP_EXT_PARAMS)) return &params;
    if (!std::strcmp (id, CLAP_EXT_STATE)) return &state;
    if (!std::strcmp (id, CLAP_EXT_AUDIO_PORTS)) return &audio;
    if (!std::strcmp (id, CLAP_EXT_NOTE_PORTS)) return &notes;
    return nullptr;
}

const clap_plugin_descriptor_t* description() noexcept
{
   #ifdef PANEL_SIDECAR
    return sidecarDescriptor();
   #else
    return &descriptor;
   #endif
}

const clap_plugin_factory_t factory {
    [] (const clap_plugin_factory_t*) -> uint32_t { return description() ? 1 : 0; },
    [] (const clap_plugin_factory_t*, uint32_t i) { return i == 0 ? description() : nullptr; },
    [] (const clap_plugin_factory_t*, const clap_host_t* host, const char* id) -> const clap_plugin_t*
    {
        if (!host || !clap_version_is_compatible (host->clap_version) || !description() || std::strcmp (id, description()->id)) return nullptr;
        Instance* self = nullptr;
        try { self = new Instance; }
        catch (...) { return nullptr; }
        if (!self) return nullptr;
        self->host = host;
        self->plugin = {
            description(), self,
           #ifdef PANEL_ENGINES
            [] (const clap_plugin_t* p)
            {
                try { instance (p).syncClock(); return true; }
                catch (...) { return false; }
            },
           #else
            [] (const clap_plugin_t*) { return true; },
           #endif
            [] (const clap_plugin_t* p) { delete &instance (p); },
           #ifdef PANEL_ENGINES
            [] (const clap_plugin_t* p, double rate, uint32_t, uint32_t)
            {
                if (!std::isfinite (rate) || rate <= 0) return false;
                instance (p).sampleRate = rate;
                instance (p).transport.interval = rate / 30;
                return true;
            },
           #else
            [] (const clap_plugin_t*, double, uint32_t, uint32_t) { return true; },
           #endif
            [] (const clap_plugin_t*) {},
            [] (const clap_plugin_t*) { return true; },
            [] (const clap_plugin_t*) {},
            [] (const clap_plugin_t*) {},
            process, extension, [] (const clap_plugin_t* p)
            {
               #ifdef BAKED_PANEL
                instance (p).mainThread();
                if (!instance (p).retryFlush.exchange (false)) return;
               #endif
                auto* h = instance (p).host;
                if (auto* ext = static_cast<const clap_host_params_t*> (h->get_extension (h, CLAP_EXT_PARAMS)))
                    ext->request_flush (h);
                else if (h->request_process)
                    h->request_process (h);
            }
        };
        return &self->plugin;
    }
};
}

const void* CLAP_ABI probeFactory (const char* id)
{
    return std::strcmp (id, CLAP_PLUGIN_FACTORY_ID) == 0 ? &factory : nullptr;
}

#if defined(PROBE_EDITOR) && defined(BAKED_PANEL)
void* playerWidget (const clap_plugin_t* p, bool gtk)
{
    auto& editor = instance (p).editor;
    return editor ? editor->nativeWidget (gtk) : nullptr;
}
#endif

#ifdef BAKED_PANEL
void adoptPlayerThread (const clap_plugin_t* p) noexcept
{
   #ifdef PANEL_ENGINES
    if (auto& engines = instance (p).engines) engines->adoptCallingThread();
   #else
    (void) p;
   #endif
}

// LV2 hosts persist control ports themselves. Keep only the script session
// here so a restore never replays stale automation values over host controls.
std::string savePlayerSession (const clap_plugin_t* p, bool snapshot)
{
   #ifdef PANEL_ENGINES
    auto& self = instance (p);
    std::lock_guard guard (self.sessionLock);
    if (snapshot && !self.pageOpen()) self.engines->snapshotScripts();
    return cv::write (self.engines->session());
   #else
    return "{}";
   #endif
}

bool restorePlayerSession (const clap_plugin_t* p, std::string_view json)
{
   #ifdef PANEL_ENGINES
    auto session = cv::parse (std::string (json));
    if (!Instance::validSession (&session)) return false;
    auto& self = instance (p);
    std::lock_guard guard (self.sessionLock);
    self.applySession (session);
    return true;
   #else
    return json == "{}";
   #endif
}
#endif

#ifdef PANEL_AU
#include "AuPlayer.h"
namespace au
{
bool change (const clap_plugin_t* p, clap_id id, double value)
{
    auto& self = baked::instance (p);
    auto* param = self.find (id);
    if (!param || !std::isfinite (value)) return false;
    auto next = param->constrain (value);
    if (param->value.exchange (next) != next)
    {
        param->pending.store (true);
        if (!param->changed.exchange (true)) self.host->request_callback (self.host);
    }
    return true;
}

// Reuse the complete project stream including script storage and control
// values. Only these non-render operations synchronize with mainThread().
bool save (const clap_plugin_t* p, std::string& data)
{
   #ifdef PANEL_ENGINES
    std::lock_guard guard (baked::instance (p).sessionLock);
   #endif
    data.clear();
    clap_ostream_t stream { &data, [] (const clap_ostream_t* s, const void* src, uint64_t n) -> int64_t {
        try { static_cast<std::string*> (s->ctx)->append (static_cast<const char*> (src), n); }
        catch (...) { return -1; }
        return int64_t (n);
    } };
    return baked::state.save (p, &stream);
}

bool restore (const clap_plugin_t* p, std::string_view data)
{
   #ifdef PANEL_ENGINES
    std::lock_guard guard (baked::instance (p).sessionLock);
   #endif
    clap_istream_t stream { &data, [] (const clap_istream_t* s, void* dst, uint64_t n) -> int64_t {
        auto& bytes = *static_cast<std::string_view*> (s->ctx);
        auto count = bytes.copy (static_cast<char*> (dst), n);
        bytes.remove_prefix (count);
        return int64_t (count);
    } };
    return baked::state.load (p, &stream);
}
}
#endif
