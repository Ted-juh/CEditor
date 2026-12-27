// GTK host for the actual embedded view. Requires DISPLAY: an X11 server or XWayland.
#include <clap/clap.h>
#include <gtk/gtkx.h>
#include <webkit2/webkit2.h>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <thread>
#include <vector>

#define CHECK(condition) do { if (!(condition)) { std::cerr << "Failed at line " << __LINE__ << ": " #condition "\n"; std::exit (1); } } while (false)

namespace
{
struct Host
{
    bool registered = false, flush = false;
    static Host& get (const clap_host_t* h) { return *static_cast<Host*> (h->host_data); }
    clap_host_timer_support_t timers {
        [] (const clap_host_t* h, uint32_t, clap_id* id) {
            *id = 9;
            return get (h).registered = true;
        },
        [] (const clap_host_t* h, clap_id id) {
            CHECK (get (h).registered && id == 9);
            get (h).registered = false;
            return true;
        }
    };
    clap_host_params_t params { [] (const clap_host_t*, clap_param_rescan_flags flags) {
        CHECK (flags == CLAP_PARAM_RESCAN_VALUES);
    }, nullptr, [] (const clap_host_t* h) { get (h).flush = true; } };
    clap_host_t host { CLAP_VERSION, this, "Probe GTK host", "", "", "1",
        [] (const clap_host_t* h, const char* id) -> const void* {
            if (!std::strcmp (id, CLAP_EXT_TIMER_SUPPORT)) return &get (h).timers;
            if (!std::strcmp (id, CLAP_EXT_PARAMS)) return &get (h).params;
            return nullptr;
        }, nullptr, nullptr, nullptr };
};

void visit (GtkWidget* widget, gpointer target)
{
    if (WEBKIT_IS_WEB_VIEW (widget))
        *static_cast<WebKitWebView**> (target) = WEBKIT_WEB_VIEW (widget);
    else if (GTK_IS_CONTAINER (widget))
        gtk_container_foreach (GTK_CONTAINER (widget), visit, target);
}

struct Panel
{
    Host h;
    const clap_plugin_t* p;
    const clap_plugin_gui_t* gui;
    const clap_plugin_timer_support_t* timer;
    const clap_plugin_params_t* params;
    GtkWidget* parent = nullptr;
    WebKitWebView* view = nullptr;
    bool created = false;

    explicit Panel (const clap_plugin_factory_t* factory)
    {
        p = factory->create_plugin (factory, &h.host, factory->get_plugin_descriptor (factory, 0)->id);
        CHECK (p && p->init (p));
        gui = static_cast<const clap_plugin_gui_t*> (p->get_extension (p, CLAP_EXT_GUI));
        timer = static_cast<const clap_plugin_timer_support_t*> (p->get_extension (p, CLAP_EXT_TIMER_SUPPORT));
        params = static_cast<const clap_plugin_params_t*> (p->get_extension (p, CLAP_EXT_PARAMS));
        CHECK (gui && timer && params);
    }

    ~Panel() { p->destroy (p); }

    void create()
    {
        CHECK (gui->create (p, CLAP_WINDOW_API_X11, false) && h.registered);
        created = true;
    }

    void attach()
    {
        auto* old = parent;
        parent = gtk_window_new (GTK_WINDOW_TOPLEVEL);
        auto* socket = gtk_socket_new();
        gtk_container_add (GTK_CONTAINER (parent), socket);
        gtk_widget_show_all (parent);
        clap_window_t window {};
        window.api = CLAP_WINDOW_API_X11;
        window.x11 = gtk_socket_get_id (GTK_SOCKET (socket));
        if (!created) create();
        CHECK (gui->set_parent (p, &window) && gui->show (p));
        if (old) gtk_widget_destroy (old);
        view = nullptr;
        visit (parent, &view);
        CHECK (view);
    }

    void checkThread()
    {
        // A timer on the wrapper's fallback thread must not pump even a single GTK event.
        bool ran = false;
        auto source = g_idle_add_full (G_PRIORITY_HIGH, [] (gpointer data) -> gboolean {
            *static_cast<bool*> (data) = true;
            return G_SOURCE_REMOVE;
        }, &ran, nullptr);
        std::thread other ([this] { timer->on_timer (p, 9); });
        other.join();
        CHECK (!ran);
        CHECK (g_source_remove (source));
    }

    int value() const
    {
        double result = 0;
        CHECK (params->get_value (p, 1, &result));
        return static_cast<int> (result);
    }

    void edit (int from, int delta, bool useTimer = true)
    {
        CHECK (value() == from);
        h.flush = false;
        for (int i = 0; i < 400 && !h.flush; ++i)
        {
            if (useTimer) timer->on_timer (p, 9);
            else for (int j = 0; j < 12 && g_main_context_iteration (nullptr, FALSE); ++j) {}
            if (i % 10 == 5)
            {
                auto script = "if (document.querySelector('output')?.textContent === 'Cutoff "
                    + std::to_string (from) + "') document.querySelector('#dial').dispatchEvent("
                      "new KeyboardEvent('keydown',{key:'" + (delta > 0 ? "ArrowUp" : "ArrowDown") + "'}))";
                webkit_web_view_evaluate_javascript (view, script.c_str(), -1, nullptr, nullptr, nullptr, nullptr, nullptr);
            }
            g_usleep (20000);
        }
        CHECK (h.flush);
        unsigned count = 0;
        clap_output_events_t out { &count, [] (const clap_output_events_t* events, const clap_event_header_t* e) {
            const int expected[] { CLAP_EVENT_PARAM_GESTURE_BEGIN, CLAP_EVENT_PARAM_VALUE, CLAP_EVENT_PARAM_GESTURE_END };
            auto index = (*static_cast<unsigned*> (events->ctx))++;
            CHECK (index < 3 && e->type == expected[index]);
            return true;
        } };
        params->flush (p, nullptr, &out);
        CHECK (count == 3 && value() == from + delta);
    }

    void sendAndWait (const char* script)
    {
        h.flush = false;
        webkit_web_view_evaluate_javascript (view, script, -1, nullptr, nullptr, nullptr, nullptr, nullptr);
        for (int i = 0; i < 300 && !h.flush; ++i)
        {
            timer->on_timer (p, 9);
            g_usleep (10000);
        }
        CHECK (h.flush);
    }

    enum class Interrupt { hide, ready, recall };

    void interruptDrag (Interrupt reason)
    {
        // No process calls. Each gesture end needs its own host flush request.
        std::vector<int> events;
        clap_output_events_t out { &events, [] (const clap_output_events_t* output, const clap_event_header_t* event) {
            static_cast<std::vector<int>*> (output->ctx)->push_back (event->type);
            return true;
        } };
        sendAndWait ("window.cutoffGesture(true); window.setCutoff(41)");
        params->flush (p, nullptr, &out);
        CHECK (value() == 41);
        CHECK (events == std::vector<int> ({ CLAP_EVENT_PARAM_GESTURE_BEGIN, CLAP_EVENT_PARAM_VALUE }));
        h.flush = false;
        if (reason == Interrupt::hide)
        {
            CHECK (gui->hide (p));
            CHECK (gui->show (p));
        }
        else if (reason == Interrupt::ready)
        {
            sendAndWait ("window.probeReady()");
        }
        else
        {
            sendAndWait ("window.setCutoff(88)"); // still pending when the project loads
            h.flush = false;
            auto* state = static_cast<const clap_plugin_state_t*> (p->get_extension (p, CLAP_EXT_STATE));
            clap_istream_t stream { nullptr, [] (const clap_istream_t*, void* bytes, uint64_t size) -> int64_t {
                const unsigned char data[] { 'M', 'O', 'P', 1, 76 };
                CHECK (size == sizeof data);
                std::memcpy (bytes, data, sizeof data);
                return sizeof data;
            } };
            CHECK (state && state->load (p, &stream));
        }
        CHECK (h.flush);
        params->flush (p, nullptr, &out);
        params->flush (p, nullptr, &out);
        CHECK (events.size() == 3 && events.back() == CLAP_EVENT_PARAM_GESTURE_END);
        CHECK (value() == (reason == Interrupt::recall ? 76 : 41));
    }

    void close()
    {
        CHECK (gui->hide (p));
        gui->destroy (p);
        created = false;
        CHECK (!h.registered);
        gtk_widget_destroy (parent);
        parent = nullptr;
    }
};
}

int main()
{
    if (!std::getenv ("DISPLAY")) return 77;
    CHECK (clap_entry.init ("Panel Probe.clap"));
    auto* factory = static_cast<const clap_plugin_factory_t*> (clap_entry.get_factory (CLAP_PLUGIN_FACTORY_ID));
    {
        Panel a (factory), b (factory);
        // Start like a DAW without GTK of its own: the first editor starts GTK, and must pick
        // X11 by itself, even in a Wayland session. The host's GTK then shares that display.
        a.create();
        CHECK (gtk_init_check (nullptr, nullptr));
        CHECK (GDK_IS_X11_DISPLAY (gdk_display_get_default()));
        a.attach();
        b.attach();
        a.checkThread();
        a.edit (64, 1, false); // no plugin timer during initial load
        CHECK (!b.h.flush);
        b.edit (64, -1);
        a.attach(); // move the same view to another host window
        a.edit (65, 1);
        a.close();
        b.edit (63, -1);
        a.attach();
        a.edit (66, 1);
        a.interruptDrag (Panel::Interrupt::hide);
        a.interruptDrag (Panel::Interrupt::ready);
        a.interruptDrag (Panel::Interrupt::recall);
        a.edit (76, 1);
        CHECK (b.value() == 62);
        b.close();
        a.close();
    }
    clap_entry.deinit();
}
