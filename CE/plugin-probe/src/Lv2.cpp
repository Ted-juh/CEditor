// LV2 ABI for the same in-process player used by the other formats.
// Port order matches tools/scripts/lib/lv2.mjs. No CLAP module is loaded.
#include "Lv2Time.h"
#include <mutex>
#include <thread>
#include <lv2/atom/util.h>
#include <lv2/core/lv2.h>
#include <lv2/instance-access/instance-access.h>
#include <lv2/midi/midi.h>
#include <lv2/state/state.h>
#include <lv2/ui/ui.h>
#include <lv2/urid/urid.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#ifdef __linux__
 #include <glib.h>
#endif

const void* CLAP_ABI probeFactory (const char*);
void adoptPlayerThread (const clap_plugin_t*) noexcept;
void* playerWidget (const clap_plugin_t*, bool);
std::string savePlayerSession (const clap_plugin_t*, bool);
bool restorePlayerSession (const clap_plugin_t*, std::string_view);

namespace
{
constexpr unsigned firstControl = 6;
const auto* factory()
{
    return static_cast<const clap_plugin_factory_t*> (probeFactory (CLAP_PLUGIN_FACTORY_ID));
}

const std::string& uri()
{
    static const auto value = [] () -> std::string {
        auto* d = factory()->get_plugin_descriptor (factory(), 0);
        return d ? std::string ("urn:conspire:") + d->id : "";
    }();
    return value;
}

void* feature (const LV2_Feature* const* features, const char* id)
{
    for (; features && *features; ++features)
        if (!std::strcmp ((*features)->URI, id)) return (*features)->data;
    return nullptr;
}

struct Control
{
    clap_id id;
    float previous;
    std::atomic<float> edited {};
    std::atomic<bool> dirty {};
};

struct Player
{
    clap_host_t host {};
    const clap_plugin_t* plugin = nullptr;
    std::vector<void*> ports;
    std::unique_ptr<Control[]> controls;
    std::vector<clap_event_param_value_t> changes;
    uint32_t count = 0, capacity = 0;
    // Allocate once. A shared Atom port holds the input's used length, not
    // the host's allocation size. Never assume we can write beyond that.
    alignas(8) unsigned char sharedEvents[1024 * 1024];
    LV2_Atom_Sequence* eventOutput = nullptr;
    LV2_URID midi = 0, sequence = 0;
    LV2_URID sessionKey = 0, stringType = 0;
    std::string initialSession;
    bool active = false, started = false;
    LV2UI_Write_Function write = nullptr;
    LV2UI_Controller controller = nullptr;
    lv2player::Time time;
    std::atomic<bool> callback {}, wake {};
    std::mutex dispatch;
    bool uiOpen = false;
    std::thread::id owner = std::this_thread::get_id();
    std::jthread worker;

    // Caller holds dispatch. The worker, state callbacks and editor share one
    // serialized message thread role. Audio processing never takes this lock.
    void adopt()
    {
        const auto caller = std::this_thread::get_id();
        if (owner == caller) return;
        adoptPlayerThread (plugin);
        owner = caller;
    }

    void signal()
    {
        wake.store (true);
        wake.notify_one();
    }

    // LV2 has no host main-thread callback outside the UI. The audio path
    // only signals work. A single consumer runs native scripts while the
    // window is closed, handing back to the UI idle loop when it opens.
    void dispatchClosed (std::stop_token stop)
    {
        for (;;)
        {
            wake.wait (false);
            wake.store (false);
            if (stop.stop_requested()) return;
            std::lock_guard guard (dispatch);
            if (!uiOpen && callback.exchange (false))
            {
                adopt();
                plugin->on_main_thread (plugin);
            }
        }
    }

    clap_id timer = CLAP_INVALID_ID;
    bool creatingUI = false;
    unsigned gtkTimer = 0;

    ~Player()
    {
        if (worker.joinable())
        {
            worker.request_stop();
            signal();
            worker.join();
        }
        std::lock_guard guard (dispatch);
        if (plugin) adopt();
        stop();
        if (plugin) plugin->destroy (plugin);
    }

    static Player& from (const clap_host_t* h) { return *static_cast<Player*> (h->host_data); }

    static const void* CLAP_ABI extension (const clap_host_t*, const char* id)
    {
        static const clap_host_timer_support_t timers {
            [] (const clap_host_t* h, uint32_t, clap_id* result) {
                auto& p = from (h);
                if (!p.creatingUI) return false;
                p.timer = *result = 1;
                return true;
            },
            [] (const clap_host_t* h, clap_id) { from (h).timer = CLAP_INVALID_ID; return true; }
        };
        return !std::strcmp (id, CLAP_EXT_TIMER_SUPPORT) ? &timers : nullptr;
    }

    bool initialise (double rate, LV2_URID_Map& map)
    {
        time.init (map, rate);
        midi = map.map (map.handle, LV2_MIDI__MidiEvent);
        sequence = map.map (map.handle, LV2_ATOM__Sequence);
        sessionKey = map.map (map.handle, "urn:conspire:player:scriptSession");
        stringType = map.map (map.handle, LV2_ATOM__String);
        if (!sessionKey || !stringType) return false;
        host = { CLAP_VERSION, this, "CONspire LV2", "Modus Operandi", "https://github.com/Ted-juh/CEditor", "1",
                 extension, [] (const clap_host_t*) {}, [] (const clap_host_t*) {},
                 [] (const clap_host_t* h) {
                     auto& p = from (h);
                     if (!p.callback.exchange (true)) p.signal();
                 } };
        auto* d = factory()->get_plugin_descriptor (factory(), 0);
        if (!d || !midi || !sequence) return false;
        plugin = factory()->create_plugin (factory(), &host, d->id);
        if (!plugin || !plugin->init (plugin)) return false;
        initialSession = savePlayerSession (plugin, false);
        auto* params = static_cast<const clap_plugin_params_t*> (plugin->get_extension (plugin, CLAP_EXT_PARAMS));
        count = params->count (plugin);
        controls = std::make_unique<Control[]> (count);
        ports.resize (firstControl + count);
        changes.resize (count);
        for (uint32_t i = 0; i < count; ++i)
        {
            clap_param_info_t info {};
            if (!params->get_info (plugin, i, &info)) return false;
            controls[i].id = info.id;
            controls[i].previous = static_cast<float> (info.default_value);
        }
        active = plugin->activate (plugin, rate, 1, INT32_MAX);
        if (active) worker = std::jthread ([this] (std::stop_token stop) { dispatchClosed (stop); });
        return active;
    }

    void stop()
    {
        if (started) plugin->stop_processing (plugin);
        if (active) plugin->deactivate (plugin);
        started = active = false;
    }

    // LV2 Atom sequences are ordered. The core consumes the input list once,
    // sequentially, so only one MIDI event needs scratch space at a time.
    uint32_t changed = 0, events = 0;
    const LV2_Atom_Event* cursor = nullptr;
    clap_event_midi_t shortMessage {};
    clap_event_midi_sysex_t sysex {};

    const clap_event_header_t* get (uint32_t i)
    {
        if (i < changed) return &changes[i].header;
        while (events)
        {
            --events;
            auto* e = cursor;
            cursor = lv2_atom_sequence_next (cursor);
            if (e->body.type != midi || !e->body.size) continue;
            auto* data = static_cast<const uint8_t*> (LV2_ATOM_BODY_CONST (&e->body));
            auto t = static_cast<uint32_t> (e->time.frames);
            if (*data == 0xf0)
            {
                sysex = {{sizeof sysex, t, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI_SYSEX, 0}, 0, data, e->body.size};
                return &sysex.header;
            }
            if (e->body.size > 3) continue;
            shortMessage = {{sizeof shortMessage, t, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0}, 0, {}};
            std::memcpy (shortMessage.data, data, e->body.size);
            return &shortMessage.header;
        }
        return nullptr;
    }

    bool emit (const clap_event_header_t* h)
    {
        if (h->type == CLAP_EVENT_PARAM_VALUE)
        {
            auto& e = *reinterpret_cast<const clap_event_param_value_t*> (h);
            for (uint32_t i = 0; i < count; ++i)
                if (controls[i].id == e.param_id)
                {
                    controls[i].edited.store (static_cast<float> (e.value));
                    controls[i].dirty.store (true);
                    break;
                }
            return true;
        }
        const uint8_t* bytes;
        uint32_t n;
        if (h->type == CLAP_EVENT_MIDI)
        {
            bytes = reinterpret_cast<const clap_event_midi_t*> (h)->data;
            const auto status = bytes[0];
            n = status >= 0xf0 ? (status == 0xf2 ? 3 : status == 0xf1 || status == 0xf3 ? 2 : 1)
                               : (status & 0xe0) == 0xc0 ? 2 : 3;
        }
        else if (h->type == CLAP_EVENT_MIDI_SYSEX)
        {
            auto& e = *reinterpret_cast<const clap_event_midi_sysex_t*> (h);
            bytes = e.buffer;
            n = e.size;
        }
        else return true;
        auto* out = eventOutput;
        if (!out || n > UINT32_MAX - 7) return false;
        auto padded = lv2_atom_pad_size (n);
        if (uint64_t (out->atom.size) + sizeof (LV2_Atom_Event) + padded > capacity) return false;
        auto* e = lv2_atom_sequence_end (&out->body, out->atom.size);
        e->time.frames = h->time;
        e->body = {n, midi};
        std::memcpy (e + 1, bytes, n);
        out->atom.size += sizeof (*e) + padded;
        return true;
    }

    void run (uint32_t frames)
    {
        auto* in = static_cast<const LV2_Atom_Sequence*> (ports[4]);
        auto* out = static_cast<LV2_Atom_Sequence*> (ports[5]);
        eventOutput = out;
        if (out)
        {
            capacity = out->atom.size;
            if (started && in == out)
            {
                // The core can emit before reading any input. Stage the output
                // so even large input sequences and borrowed SysEx stay intact.
                eventOutput = reinterpret_cast<LV2_Atom_Sequence*> (sharedEvents);
                capacity = std::min<uint32_t> (capacity, sizeof sharedEvents - sizeof (LV2_Atom));
            }
            eventOutput->atom = {sizeof eventOutput->body, sequence};
            eventOutput->body = {};
        }
        if (!started) return;
        changed = events = 0;
        for (uint32_t i = 0; i < count; ++i)
        {
            auto* value = static_cast<float*> (ports[firstControl + i]);
            if (!value || *value == controls[i].previous) continue;
            controls[i].previous = *value;
            auto& e = changes[changed++];
            e.header = {sizeof e, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0};
            e.param_id = controls[i].id;
            e.note_id = e.port_index = e.channel = e.key = -1;
            e.value = *value;
        }
        uint32_t offset = 0;
        if (in && in->atom.type == sequence && in->atom.size >= sizeof in->body)
        {
            cursor = lv2_atom_sequence_begin (&in->body);
            auto left = in->atom.size - sizeof in->body;
            for (auto* e = cursor; left >= sizeof (*e); e = lv2_atom_sequence_next (e))
            {
                auto bytes = sizeof (*e) + ((uint64_t (e->body.size) + 7) & ~uint64_t (7));
                if (bytes > left) break;
                time.accept (*e, frames, offset);
                left -= bytes;
                ++events;
            }
        }
        clap_input_events_t input {this,
            [] (const clap_input_events_t* l) { auto& p = *static_cast<Player*> (l->ctx); return p.changed + p.events; },
            [] (const clap_input_events_t* l, uint32_t i) { return static_cast<Player*> (l->ctx)->get (i); }};
        clap_output_events_t output {this, [] (const clap_output_events_t* l, const clap_event_header_t* h) {
            return static_cast<Player*> (l->ctx)->emit (h);
        }};
        float* samples[4];
        for (int i = 0; i < 4; ++i) samples[i] = static_cast<float*> (ports[i]);
        // A host may reuse the opposite channel. Read both samples before
        // writing either, then pass the copied pair to the core in place.
        if (frames && (samples[2] == samples[1] || samples[3] == samples[0]))
        {
            for (uint32_t i = 0; i < frames; ++i)
            {
                const float left = samples[0][i], right = samples[1][i];
                samples[2][i] = left;
                samples[3][i] = right;
            }
            samples[0] = samples[2];
            samples[1] = samples[3];
        }
        clap_audio_buffer_t audioIn {samples, nullptr, 2, 0, 0}, audioOut {samples + 2, nullptr, 2, 0, 0};
        clap_process_t block {-1, frames, time.snapshot(), &audioIn, &audioOut, 1, 1, &input, &output};
        plugin->process (plugin, &block);
        if (eventOutput != out)
            std::memcpy (out, eventOutput, sizeof (LV2_Atom) + eventOutput->atom.size);
        time.advance (frames - offset);
    }

    const clap_plugin_gui_t* gui() const
    {
        return static_cast<const clap_plugin_gui_t*> (plugin->get_extension (plugin, CLAP_EXT_GUI));
    }

    void idle()
    {
        {
            std::lock_guard guard (dispatch);
            adopt();
            if (callback.exchange (false)) plugin->on_main_thread (plugin);
            if (timer != CLAP_INVALID_ID)
                static_cast<const clap_plugin_timer_support_t*> (plugin->get_extension (plugin, CLAP_EXT_TIMER_SUPPORT))->on_timer (plugin, timer);
        }
        for (uint32_t i = 0; i < count; ++i)
            if (controls[i].dirty.exchange (false))
            {
                float value = controls[i].edited.load();
                write (controller, firstControl + i, sizeof value, 0, &value);
            }
    }
};

// The shared player limits project data to 16 MiB. LV2 atom:String includes
// a terminating NUL in the property size. Host memory is borrowed only here.
constexpr size_t sessionLimit = 16 * 1024 * 1024;
const LV2_State_Interface state {
    [] (LV2_Handle h, LV2_State_Store_Function store, LV2_State_Handle handle,
        uint32_t, const LV2_Feature* const*) -> LV2_State_Status {
        auto& player = *static_cast<Player*> (h);
        try
        {
            std::string data;
            {
                std::lock_guard guard (player.dispatch);
                player.adopt();
                data = savePlayerSession (player.plugin, true);
            }
            if (data.size() > sessionLimit) return LV2_STATE_ERR_NO_SPACE;
            return store (handle, player.sessionKey, data.c_str(), data.size() + 1,
                          player.stringType, LV2_STATE_IS_POD | LV2_STATE_IS_PORTABLE);
        }
        catch (...) { return LV2_STATE_ERR_UNKNOWN; }
    },
    [] (LV2_Handle h, LV2_State_Retrieve_Function retrieve, LV2_State_Handle handle,
        uint32_t, const LV2_Feature* const*) -> LV2_State_Status {
        auto& player = *static_cast<Player*> (h);
        size_t size = 0;
        uint32_t type = 0, flags = 0;
        auto* data = static_cast<const char*> (retrieve (handle, player.sessionKey, &size, &type, &flags));
        std::string_view session = player.initialSession;
        if (data)
        {
            if (type != player.stringType || !size || size > sessionLimit + 1 || data[size - 1] != 0
                || std::memchr (data, 0, size - 1)) return LV2_STATE_ERR_BAD_TYPE;
            session = {data, size - 1};
        }
        try
        {
            std::lock_guard guard (player.dispatch);
            player.adopt();
            return restorePlayerSession (player.plugin, session) ? LV2_STATE_SUCCESS : LV2_STATE_ERR_BAD_TYPE;
        }
        catch (...) { return LV2_STATE_ERR_UNKNOWN; }
    }
};
}

LV2_SYMBOL_EXPORT const LV2_Descriptor* lv2_descriptor (uint32_t index)
{
    if (index || uri().empty()) return nullptr;
    static const LV2_Descriptor descriptor {
        uri().c_str(),
        [] (const LV2_Descriptor*, double rate, const char*, const LV2_Feature* const* features) -> LV2_Handle {
            auto* map = static_cast<LV2_URID_Map*> (feature (features, LV2_URID__map));
            if (!map) return nullptr;
            try {
                auto p = std::make_unique<Player>();
                if (p->initialise (rate, *map)) return p.release();
            } catch (...) {}
            return nullptr;
        },
        [] (LV2_Handle h, uint32_t i, void* data) {
            auto& ports = static_cast<Player*> (h)->ports;
            if (i < ports.size()) ports[i] = data;
        },
        [] (LV2_Handle h) { auto& p = *static_cast<Player*> (h); p.started = p.plugin->start_processing (p.plugin); },
        [] (LV2_Handle h, uint32_t frames) { static_cast<Player*> (h)->run (frames); },
        [] (LV2_Handle h) {
            auto& p = *static_cast<Player*> (h);
            if (p.started) p.plugin->stop_processing (p.plugin);
            p.started = false;
        },
        [] (LV2_Handle h) { delete static_cast<Player*> (h); },
        [] (const char* key) -> const void* {
            return !std::strcmp (key, LV2_STATE__interface) ? &state : nullptr;
        }
    };
    return &descriptor;
}

LV2_SYMBOL_EXPORT const LV2UI_Descriptor* lv2ui_descriptor (uint32_t index)
{
   #ifdef _WIN32
    if (index) return nullptr;
   #endif
    if (index > 1 || uri().empty()) return nullptr;
    static const auto gtkURI = uri() + "#gtk";
    static const auto uiURI = uri() + "#ui";
    static const LV2UI_Descriptor descriptor {
        uiURI.c_str(),
        [] (const LV2UI_Descriptor* self, const char* id, const char*, LV2UI_Write_Function write,
            LV2UI_Controller controller, LV2UI_Widget* widget, const LV2_Feature* const* features) -> LV2UI_Handle {
            auto* p = static_cast<Player*> (feature (features, LV2_INSTANCE_ACCESS_URI));
            auto parent = feature (features, LV2_UI__parent);
            const bool gtk = gtkURI == self->URI;
            if (!p || (!gtk && !parent) || !widget || !write || !id || uri() != id) return nullptr;
            auto* gui = p->gui();
            clap_window_t window {};
           #ifdef _WIN32
            window.api = CLAP_WINDOW_API_WIN32;
            window.win32 = parent;
           #else
            window.api = CLAP_WINDOW_API_X11;
            window.x11 = reinterpret_cast<uintptr_t> (parent);
           #endif
            std::unique_lock guard (p->dispatch);
            p->adopt();
            p->creatingUI = true;
            bool created = gui && gui->create (p->plugin, window.api, false);
            p->creatingUI = false;
            if (!created) return nullptr;
            if ((!gtk && !gui->set_parent (p->plugin, &window))
                || !(*widget = playerWidget (p->plugin, gtk)) || !gui->show (p->plugin))
            {
                gui->destroy (p->plugin);
                return nullptr;
            }
            p->uiOpen = true;
            guard.unlock();
            p->write = write;
            p->controller = controller;
           #ifdef __linux__
            // A native GTK UI shares the host main loop. Suil need not call
            // idle on a widget which already runs in that loop.
            if (gtk)
                p->gtkTimer = g_timeout_add (33, [] (void* data) -> gboolean {
                    static_cast<Player*> (data)->idle();
                    return G_SOURCE_CONTINUE;
                }, p);
           #endif
            auto* resize = static_cast<LV2UI_Resize*> (feature (features, LV2_UI__resize));
            uint32_t w, h;
            if (resize && gui->get_size (p->plugin, &w, &h)) resize->ui_resize (resize->handle, w, h);
            return p;
        },
        [] (LV2UI_Handle h) {
            auto* p = static_cast<Player*> (h);
           #ifdef __linux__
            if (p->gtkTimer) g_source_remove (p->gtkTimer);
            p->gtkTimer = 0;
           #endif
            std::lock_guard guard (p->dispatch);
            p->adopt();
            p->gui()->destroy (p->plugin);
            p->uiOpen = false;
            p->signal();
        },
        nullptr,
        [] (const char* key) -> const void* {
            static const LV2UI_Idle_Interface idle {[] (LV2UI_Handle h) { auto* p = static_cast<Player*> (h); if (!p->gtkTimer) p->idle(); return 0; }};
            return !std::strcmp (key, LV2_UI__idleInterface) ? &idle : nullptr;
        }
    };
    static const LV2UI_Descriptor gtkDescriptor {gtkURI.c_str(), descriptor.instantiate,
        descriptor.cleanup, descriptor.port_event, descriptor.extension_data};
    return index ? &gtkDescriptor : &descriptor;
}
