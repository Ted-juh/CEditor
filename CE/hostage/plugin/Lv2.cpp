// HoSTage in a DAW, as an LV2: the plug-in of Plugin.cpp behind LV2's own calls. The ports are
// described to hosts in hostage.ttl.in, in the order of `Port` below.

#include "../src/DawLink.h"
#include "Lv2Time.h"   // CE/plugin-probe/src: the host's position, as a CLAP transport

#include <clap/clap.h>
#include <lv2/atom/util.h>
#include <lv2/buf-size/buf-size.h>
#include <lv2/core/lv2.h>
#include <lv2/instance-access/instance-access.h>
#include <lv2/midi/midi.h>
#include <lv2/options/options.h>
#include <lv2/state/state.h>
#include <lv2/ui/ui.h>
#include <lv2/urid/urid.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX   // or windows.h makes macros of min and max
 #endif
 #include <windows.h>
#else
 #include <X11/Xlib.h>
 #include <X11/Xutil.h>
#endif

extern "C" const clap_plugin_entry_t clap_entry;

namespace
{
namespace daw = conspire::host::daw;

const char* const pluginUri = "urn:modusoperandi:hostage";
const char* const uiUri = "urn:modusoperandi:hostage#ui";

enum Port : std::uint32_t
{
    firstInput = 0,
    firstOutput = firstInput + daw::inputChannels,
    eventsIn = firstOutput + daw::outputChannels,
    notifyOut,
    latencyOut,
    freeWheeling,
    firstParameter,
    portCount = firstParameter + daw::parameterCount
};

const void* feature (const LV2_Feature* const* features, const char* uri)
{
    for (; features != nullptr && *features != nullptr; ++features)
        if (std::strcmp ((*features)->URI, uri) == 0)
            return (*features)->data;
    return nullptr;
}

const clap_plugin_factory_t* factory()
{
    return static_cast<const clap_plugin_factory_t*> (clap_entry.get_factory (CLAP_PLUGIN_FACTORY_ID));
}

/** One parameter, which the DAW moves through its port and HoSTage through the window: a plug-in
    cannot write to its own input ports, only its window can ask for it. */
struct Parameter
{
    float previous = 0.0f;                 // the port, last block
    std::atomic<float> moved { 0.0f };     // in HoSTage
    std::atomic<bool> untold { false };

    // What the window asked for comes back through the port, some of it after a newer value has
    // been set: taken for the DAW's own it would pull a macro back from under the hand turning it.
    std::array<std::atomic<float>, 16> asked;
    std::atomic<std::uint32_t> askedCount { 0 };

    Parameter() { for (auto& a : asked) a.store (std::numeric_limits<float>::quiet_NaN()); }

    void ask (float value)
    {
        asked[askedCount.fetch_add (1) % asked.size()].store (value);
    }

    bool isEcho (float value)
    {
        const auto count = askedCount.load();
        const auto size = (std::uint32_t) asked.size();
        for (std::uint32_t back = 1; back <= std::min (count, size); ++back)
            if (asked[(count - back) % size].load() == value)
            {
                // This one and those before it have been.
                for (; back <= std::min (count, size); ++back)
                    asked[(count - back) % size].store (std::numeric_limits<float>::quiet_NaN());
                return true;
            }
        return false;
    }
};

/** A window of ours inside the DAW's, for HoSTage to put its own in: the DAW sizes it as it does
    any plug-in's, and it is still there while HoSTage takes its window out again. */
class Frame
{
public:
    ~Frame() { close(); }

   #if defined (_WIN32)
    bool open (void* parent, int width, int height)
    {
        window = CreateWindowExW (0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, width, height,
                                  static_cast<HWND> (parent), nullptr, nullptr, nullptr);
        return window != nullptr;
    }
    void close()
    {
        if (window != nullptr && IsWindow (window)) DestroyWindow (window);
        window = nullptr;
    }
    void resize (int width, int height) { SetWindowPos (window, nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); }
    bool size (int& width, int& height) const
    {
        RECT r {};
        if (! GetClientRect (window, &r)) return false;
        width = r.right;
        height = r.bottom;
        return true;
    }
    void* widget() const { return window; }
    clap_window_t clapWindow() const
    {
        clap_window_t w { CLAP_WINDOW_API_WIN32, {} };
        w.win32 = window;
        return w;
    }

private:
    HWND window = nullptr;
   #else
    bool open (void* parent, int width, int height)
    {
        display = XOpenDisplay (nullptr);
        if (display == nullptr) return false;
        const QuietErrors quiet (display);
        window = XCreateSimpleWindow (display, static_cast<::Window> (reinterpret_cast<std::uintptr_t> (parent)),
                                      0, 0, (unsigned) width, (unsigned) height, 0, 0, 0x18181b);
        // Hosts read how small it may be from here.
        XSizeHints hints {};
        hints.flags = PMinSize | PBaseSize;
        hints.min_width = daw::minimumWidth;
        hints.min_height = daw::minimumHeight;
        hints.base_width = width;
        hints.base_height = height;
        XSetWMNormalHints (display, window, &hints);
        XMapWindow (display, window);
        XSync (display, False);   // HoSTage looks for it on a connection of its own
        return ! quiet.failed();
    }
    void close()
    {
        if (display == nullptr) return;
        {
            const QuietErrors quiet (display);   // the DAW may have destroyed it with its own
            XDestroyWindow (display, window);
        }
        XCloseDisplay (display);
        display = nullptr;
    }
    void resize (int width, int height)
    {
        const QuietErrors quiet (display);
        XResizeWindow (display, window, (unsigned) width, (unsigned) height);
    }
    bool size (int& width, int& height) const
    {
        const QuietErrors quiet (display);
        ::Window root;
        int x, y;
        unsigned w = 0, h = 0, border, depth;
        if (! XGetGeometry (display, window, &root, &x, &y, &w, &h, &border, &depth)) return false;
        width = (int) w;
        height = (int) h;
        return true;
    }
    void* widget() const { return reinterpret_cast<void*> (static_cast<std::uintptr_t> (window)); }
    clap_window_t clapWindow() const
    {
        clap_window_t w { CLAP_WINDOW_API_X11, {} };
        w.x11 = window;
        return w;
    }

private:
    // Xlib ends the whole DAW at an error nobody takes, such as a window that is gone.
    struct QuietErrors
    {
        explicit QuietErrors (Display* d) : display (d)
        {
            any() = false;
            before = XSetErrorHandler ([] (Display*, XErrorEvent*) { any() = true; return 0; });
        }
        ~QuietErrors()
        {
            XSync (display, False);
            XSetErrorHandler (before);
        }
        bool failed() const { XSync (display, False); return any(); }
        static bool& any() { static bool value = false; return value; }
        Display* display;
        XErrorHandler before;
    };
    Display* display = nullptr;
    ::Window window = 0;
   #endif
};

struct Instance
{
    clap_host_t host {};
    const clap_plugin_t* plugin = nullptr;
    std::array<void*, portCount> ports {};
    std::array<Parameter, daw::parameterCount> parameters;
    lv2player::Time time;
    double sampleRate = 44100.0;
    std::uint32_t blockSize = 1024;

    LV2_URID midiEvent = 0, sequence = 0, object = 0, stateChanged = 0, project = 0, string = 0, real = 0, scaleFactor = 0;

    // LV2 has no main thread for a plug-in to be called back on. The DAW's own calls, the window's
    // idle and, while there is no window, this thread take turns under one lock. The audio thread
    // takes it only when a bounce starts.
    std::mutex turn;
    std::atomic<bool> wake { false }, ending { false }, callback { false }, backToLive { false };
    bool active = false, windowOpen = false;
    std::thread worker;

    std::atomic<std::uint32_t> latency { 0 };
    std::atomic<bool> edited { false };
    bool bouncing = false;   // audio thread

    template <typename T> const T* extension (const char* id) const { return static_cast<const T*> (plugin->get_extension (plugin, id)); }

    bool open (double rate, const LV2_Feature* const* features)
    {
        const auto* map = static_cast<const LV2_URID_Map*> (feature (features, LV2_URID__map));
        if (map == nullptr)
            return false;
        const auto id = [map] (const char* uri) { return map->map (map->handle, uri); };
        midiEvent = id (LV2_MIDI__MidiEvent);
        sequence = id (LV2_ATOM__Sequence);
        object = id (LV2_ATOM__Object);
        string = id (LV2_ATOM__String);
        real = id (LV2_ATOM__Float);
        stateChanged = id (LV2_STATE__StateChanged);
        scaleFactor = id (LV2_UI__scaleFactor);
        project = id ("urn:modusoperandi:hostage#project");
        sampleRate = rate;
        auto writable = *map;
        time.init (writable, rate);

        // The usual block, where the host tells: the longest it may ever send can be many times that,
        // and the plug-ins in the rack are as late as the blocks they are prepared for.
        std::uint32_t usual = 0, longest = 0;
        if (const auto* option = static_cast<const LV2_Options_Option*> (feature (features, LV2_OPTIONS__options)))
            for (; option->key != 0; ++option)
                if (option->type == id (LV2_ATOM__Int) && option->value != nullptr && *static_cast<const std::int32_t*> (option->value) > 0)
                {
                    const auto value = (std::uint32_t) *static_cast<const std::int32_t*> (option->value);
                    if (option->key == id ("http://lv2plug.in/ns/ext/buf-size#nominalBlockLength")) usual = value;
                    if (option->key == id (LV2_BUF_SIZE__maxBlockLength)) longest = value;
                }
        blockSize = usual != 0 ? usual : longest != 0 ? longest : blockSize;

        host = { CLAP_VERSION, this, "LV2", "Modus Operandi", "", "1",
                 [] (const clap_host_t*, const char* wanted) -> const void*
                 {
                     static const clap_host_state_t state { [] (const clap_host_t* h) { static_cast<Instance*> (h->host_data)->edited.store (true); } };
                     return std::strcmp (wanted, CLAP_EXT_STATE) == 0 ? &state : nullptr;
                 },
                 [] (const clap_host_t*) {},   // a new latency: readLatency has it
                 [] (const clap_host_t*) {},
                 [] (const clap_host_t* h)
                 {
                     auto& self = *static_cast<Instance*> (h->host_data);
                     self.callback.store (true);
                     self.wakeWorker();
                 } };
        plugin = factory()->create_plugin (factory(), &host, factory()->get_plugin_descriptor (factory(), 0)->id);
        if (plugin == nullptr || ! plugin->init (plugin))
            return false;
        for (std::uint32_t i = 0; i < parameters.size(); ++i)
        {
            clap_param_info_t info {};
            extension<clap_plugin_params_t> (CLAP_EXT_PARAMS)->get_info (plugin, i, &info);
            parameters[i].previous = static_cast<float> (info.default_value);
        }
        worker = std::thread ([this] { work(); });
        return true;
    }

    ~Instance()
    {
        ending.store (true);
        wakeWorker();
        if (worker.joinable()) worker.join();
        if (plugin != nullptr)
        {
            if (active) plugin->deactivate (plugin);
            plugin->destroy (plugin);
        }
    }

    void wakeWorker()
    {
        wake.store (true);
        wake.notify_one();
    }

    void work()
    {
        for (;;)
        {
            wake.wait (false);
            wake.store (false);
            if (ending.load())
                return;
            const std::scoped_lock lock (turn);
            if (backToLive.exchange (false))
                extension<clap_plugin_render_t> (CLAP_EXT_RENDER)->set (plugin, CLAP_RENDER_REALTIME);
            if (! windowOpen)
                serve();
        }
    }

    // Under the lock.
    void serve()
    {
        if (callback.exchange (false))
            plugin->on_main_thread (plugin);
        readLatency();
    }

    void readLatency() { latency.store (extension<clap_plugin_latency_t> (CLAP_EXT_LATENCY)->get (plugin)); }

    void activate()
    {
        const std::scoped_lock lock (turn);
        if (! active)
            active = plugin->activate (plugin, sampleRate, 1, blockSize);
        readLatency();
    }

    void deactivate()
    {
        const std::scoped_lock lock (turn);
        if (active)
            plugin->deactivate (plugin);
        active = false;
    }

    // ---- Audio thread -----------------------------------------------------------------------------

    std::array<clap_event_param_value_t, daw::parameterCount> changes;
    std::uint32_t changed = 0, arrived = 0;
    const LV2_Atom_Event* cursor = nullptr;
    clap_event_midi_t shortMessage {};
    clap_event_midi_sysex_t longMessage {};

    // The plug-in asks for each event once, in order, and is done with it before the next.
    const clap_event_header_t* next (std::uint32_t index)
    {
        if (index < changed)
            return &changes[index].header;
        while (arrived > 0)
        {
            --arrived;
            const auto* event = cursor;
            cursor = lv2_atom_sequence_next (cursor);
            const auto size = event->body.size;
            if (event->body.type != midiEvent || size == 0)
                continue;
            const auto* bytes = static_cast<const std::uint8_t*> (LV2_ATOM_BODY_CONST (&event->body));
            const auto at = static_cast<std::uint32_t> (std::max<std::int64_t> (0, event->time.frames));
            if (bytes[0] == 0xf0)
            {
                longMessage = { { sizeof longMessage, at, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI_SYSEX, 0 }, 0, bytes, size };
                return &longMessage.header;
            }
            if (size > 3)
                continue;
            shortMessage = { { sizeof shortMessage, at, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0 }, 0, {} };
            std::memcpy (shortMessage.data, bytes, size);
            return &shortMessage.header;
        }
        return nullptr;
    }

    void moved (const clap_event_header_t* event)
    {
        if (event->type != CLAP_EVENT_PARAM_VALUE)
            return;
        const auto& change = *reinterpret_cast<const clap_event_param_value_t*> (event);
        if (change.param_id < parameters.size())
        {
            parameters[change.param_id].moved.store (static_cast<float> (change.value));
            parameters[change.param_id].untold.store (true);
        }
    }

    void followBounce()
    {
        const auto* wheel = static_cast<const float*> (ports[freeWheeling]);
        const bool now = wheel != nullptr && *wheel > 0.0f;
        if (now == bouncing)
            return;
        bouncing = now;
        if (now)
        {
            // Nothing is heard while it waits, and a block that did not wait would be silent in the file.
            const std::scoped_lock lock (turn);
            backToLive.store (false);
            extension<clap_plugin_render_t> (CLAP_EXT_RENDER)->set (plugin, CLAP_RENDER_OFFLINE);
        }
        else
        {
            backToLive.store (true);
            wakeWorker();
        }
    }

    void notify()
    {
        auto* out = static_cast<LV2_Atom_Sequence*> (ports[notifyOut]);
        if (out == nullptr)
            return;
        const auto room = out->atom.size;   // what the host gave, until it is overwritten here
        struct Message { LV2_Atom_Event event; LV2_Atom_Object_Body body; };
        out->atom = { sizeof out->body, sequence };
        out->body = {};
        if (room < sizeof out->body + sizeof (Message) || ! edited.exchange (false))
            return;
        auto* message = reinterpret_cast<Message*> (lv2_atom_sequence_begin (&out->body));
        message->event.time.frames = 0;
        message->event.body = { sizeof message->body, object };
        message->body = { 0, stateChanged };
        out->atom.size += sizeof (Message);
    }

    void run (std::uint32_t frames)
    {
        notify();
        if (auto* out = static_cast<float*> (ports[latencyOut]))
            *out = static_cast<float> (latency.load());
        if (frames == 0)
            return;   // a host asking for the latency
        followBounce();

        changed = arrived = 0;
        for (std::uint32_t i = 0; i < parameters.size(); ++i)
        {
            const auto* port = static_cast<const float*> (ports[firstParameter + i]);
            if (port == nullptr || *port == parameters[i].previous)
                continue;
            parameters[i].previous = *port;
            if (parameters[i].isEcho (*port))
                continue;
            auto& change = changes[changed++];
            change = {};
            change.header = { sizeof change, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
            change.param_id = i;
            change.note_id = change.port_index = change.channel = change.key = -1;
            change.value = *port;
        }

        std::uint32_t reached = 0;
        if (const auto* in = static_cast<const LV2_Atom_Sequence*> (ports[eventsIn]);
            in != nullptr && in->atom.type == sequence && in->atom.size >= sizeof in->body)
        {
            cursor = lv2_atom_sequence_begin (&in->body);
            auto left = static_cast<std::uint64_t> (in->atom.size - sizeof in->body);
            for (const auto* event = cursor; left >= sizeof *event; event = lv2_atom_sequence_next (event))
            {
                const auto size = sizeof *event + ((static_cast<std::uint64_t> (event->body.size) + 7) & ~std::uint64_t (7));
                if (size > left)
                    break;
                time.accept (*event, frames, reached);
                left -= size;
                ++arrived;
            }
        }

        const clap_input_events_t input { this,
            [] (const clap_input_events_t* list) { const auto& self = *static_cast<Instance*> (list->ctx); return self.changed + self.arrived; },
            [] (const clap_input_events_t* list, std::uint32_t index) { return static_cast<Instance*> (list->ctx)->next (index); } };
        // Counted once by the plug-in, before the first is asked for.
        const clap_output_events_t output { this, [] (const clap_output_events_t* list, const clap_event_header_t* event)
        {
            static_cast<Instance*> (list->ctx)->moved (event);
            return true;
        } };

        float* in[daw::inputChannels];
        float* out[daw::outputChannels];
        for (int c = 0; c < daw::inputChannels; ++c) in[c] = static_cast<float*> (ports[(size_t) (firstInput + c)]);
        for (int c = 0; c < daw::outputChannels; ++c) out[c] = static_cast<float*> (ports[(size_t) (firstOutput + c)]);
        clap_audio_buffer_t inputs { in, nullptr, daw::inputChannels, 0, 0 };
        clap_audio_buffer_t outputs[daw::outputChannels / 2];
        for (int pair = 0; pair < daw::outputChannels / 2; ++pair)
            outputs[pair] = { out + pair * 2, nullptr, 2, 0, 0 };
        const clap_process_t block { -1, frames, time.snapshot(), &inputs, outputs, 1, daw::outputChannels / 2, &input, &output };
        plugin->process (plugin, &block);
        time.advance (frames - reached);
    }

    // ---- The project --------------------------------------------------------------------------------

    bool save (LV2_State_Store_Function store, LV2_State_Handle handle)
    {
        std::string text;
        const clap_ostream_t stream { &text, [] (const clap_ostream_t* s, const void* data, std::uint64_t size)
        {
            static_cast<std::string*> (s->ctx)->append (static_cast<const char*> (data), static_cast<size_t> (size));
            return static_cast<std::int64_t> (size);
        } };
        {
            const std::scoped_lock lock (turn);
            if (! extension<clap_plugin_state_t> (CLAP_EXT_STATE)->save (plugin, &stream))
                return false;
        }
        return store (handle, project, text.c_str(), text.size() + 1, string, LV2_STATE_IS_POD | LV2_STATE_IS_PORTABLE) == LV2_STATE_SUCCESS;
    }

    LV2_State_Status load (LV2_State_Retrieve_Function retrieve, LV2_State_Handle handle)
    {
        size_t size = 0;
        std::uint32_t type = 0, flags = 0;
        const auto* text = static_cast<const char*> (retrieve (handle, project, &size, &type, &flags));
        if (text == nullptr)
            return LV2_STATE_ERR_NO_PROPERTY;   // a preset with parameters only
        if (type != string || size == 0)
            return LV2_STATE_ERR_BAD_TYPE;
        struct Source { const char* at; size_t left; } source { text, strnlen (text, size) };
        const clap_istream_t stream { &source, [] (const clap_istream_t* s, void* to, std::uint64_t most)
        {
            auto& from = *static_cast<Source*> (s->ctx);
            const auto count = static_cast<size_t> (std::min<std::uint64_t> (most, from.left));
            std::memcpy (to, from.at, count);
            from.at += count;
            from.left -= count;
            return static_cast<std::int64_t> (count);
        } };
        const std::scoped_lock lock (turn);
        const bool loaded = extension<clap_plugin_state_t> (CLAP_EXT_STATE)->load (plugin, &stream);
        readLatency();
        return loaded ? LV2_STATE_SUCCESS : LV2_STATE_ERR_UNKNOWN;
    }
};

// ---- The window -----------------------------------------------------------------------------------------

struct View
{
    Instance& instance;
    LV2UI_Write_Function write;
    LV2UI_Controller controller;
    Frame frame;
    int width = 0, height = 0;

    const clap_plugin_gui_t& gui() const { return *instance.extension<clap_plugin_gui_t> (CLAP_EXT_GUI); }

    bool open (void* parent, const LV2_Feature* const* features)
    {
        const std::scoped_lock lock (instance.turn);
        if (const auto* option = static_cast<const LV2_Options_Option*> (feature (features, LV2_OPTIONS__options)))
            for (; option->key != 0; ++option)
                if (option->key == instance.scaleFactor && option->type == instance.real && option->value != nullptr)
                    gui().set_scale (instance.plugin, *static_cast<const float*> (option->value));
        std::uint32_t w = 0, h = 0;
        gui().get_size (instance.plugin, &w, &h);
        width = (int) w;
        height = (int) h;
        if (! frame.open (parent, width, height))
            return false;
        const auto window = frame.clapWindow();
        if (! gui().create (instance.plugin, window.api, false) || ! gui().set_parent (instance.plugin, &window) || ! gui().show (instance.plugin))
        {
            gui().destroy (instance.plugin);
            return false;
        }
        instance.windowOpen = true;
        if (const auto* resize = static_cast<const LV2UI_Resize*> (feature (features, LV2_UI__resize)))
            resize->ui_resize (resize->handle, width, height);
        return true;
    }

    ~View()
    {
        {
            const std::scoped_lock lock (instance.turn);
            if (! instance.windowOpen)
                return;
            gui().destroy (instance.plugin);
            instance.windowOpen = false;
        }
        instance.wakeWorker();   // what came in while it was this window's turn
    }

    void idle()
    {
        {
            const std::scoped_lock lock (instance.turn);
            instance.serve();
            int w = 0, h = 0;
            if (frame.size (w, h) && w > 1 && h > 1 && (w != width || h != height))
            {
                width = w;
                height = h;
                gui().set_size (instance.plugin, (std::uint32_t) w, (std::uint32_t) h);
            }
        }
        for (std::uint32_t i = 0; i < instance.parameters.size(); ++i)
            if (auto& parameter = instance.parameters[i]; parameter.untold.exchange (false))
            {
                const auto value = parameter.moved.load();
                parameter.ask (value);
                write (controller, firstParameter + i, sizeof value, 0, &value);
            }
    }
};
}

LV2_SYMBOL_EXPORT const LV2_Descriptor* lv2_descriptor (std::uint32_t index)
{
    static const LV2_State_Interface state {
        [] (LV2_Handle h, LV2_State_Store_Function store, LV2_State_Handle handle, std::uint32_t, const LV2_Feature* const*)
        { return static_cast<Instance*> (h)->save (store, handle) ? LV2_STATE_SUCCESS : LV2_STATE_ERR_UNKNOWN; },
        [] (LV2_Handle h, LV2_State_Retrieve_Function retrieve, LV2_State_Handle handle, std::uint32_t, const LV2_Feature* const*)
        { return static_cast<Instance*> (h)->load (retrieve, handle); } };
    static const LV2_Descriptor descriptor {
        pluginUri,
        [] (const LV2_Descriptor*, double rate, const char*, const LV2_Feature* const* features) -> LV2_Handle
        {
            auto made = std::make_unique<Instance>();
            return made->open (rate, features) ? made.release() : nullptr;
        },
        [] (LV2_Handle h, std::uint32_t port, void* data)
        {
            if (port < portCount)
                static_cast<Instance*> (h)->ports[port] = data;
        },
        [] (LV2_Handle h) { static_cast<Instance*> (h)->activate(); },
        [] (LV2_Handle h, std::uint32_t frames) { static_cast<Instance*> (h)->run (frames); },
        [] (LV2_Handle h) { static_cast<Instance*> (h)->deactivate(); },
        [] (LV2_Handle h) { delete static_cast<Instance*> (h); },
        [] (const char* uri) -> const void* { return std::strcmp (uri, LV2_STATE__interface) == 0 ? &state : nullptr; }
    };
    return index == 0 ? &descriptor : nullptr;
}

LV2_SYMBOL_EXPORT const LV2UI_Descriptor* lv2ui_descriptor (std::uint32_t index)
{
    static const LV2UI_Idle_Interface idle { [] (LV2UI_Handle h) { static_cast<View*> (h)->idle(); return 0; } };
    static const LV2UI_Resize resize { nullptr, [] (LV2UI_Feature_Handle h, int width, int height)
    {
        static_cast<View*> (h)->frame.resize (std::max (1, width), std::max (1, height));   // idle tells HoSTage
        return 0;
    } };
    static const LV2UI_Descriptor descriptor {
        uiUri,
        [] (const LV2UI_Descriptor*, const char* uri, const char*, LV2UI_Write_Function write, LV2UI_Controller controller,
            LV2UI_Widget* widget, const LV2_Feature* const* features) -> LV2UI_Handle
        {
            auto* instance = static_cast<Instance*> (const_cast<void*> (feature (features, LV2_INSTANCE_ACCESS_URI)));
            auto* parent = const_cast<void*> (feature (features, LV2_UI__parent));
            if (instance == nullptr || parent == nullptr || write == nullptr || std::strcmp (uri, pluginUri) != 0)
                return nullptr;
            std::unique_ptr<View> view (new View { *instance, write, controller, {} });
            if (! view->open (parent, features))
                return nullptr;
            *widget = view->frame.widget();
            return view.release();
        },
        [] (LV2UI_Handle h) { delete static_cast<View*> (h); },
        nullptr,
        [] (const char* uri) -> const void*
        {
            if (std::strcmp (uri, LV2_UI__idleInterface) == 0) return &idle;
            if (std::strcmp (uri, LV2_UI__resize) == 0) return &resize;
            return nullptr;
        }
    };
    return index == 0 ? &descriptor : nullptr;
}
