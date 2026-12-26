// GTK host for the actual embedded view. Requires an X11 display.
#include <clap/clap.h>
#include <gtk/gtkx.h>
#include <webkit2/webkit2.h>
#include <cstdlib>
#include <cstring>
#include <iostream>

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
    clap_host_params_t params { nullptr, nullptr, [] (const clap_host_t* h) { get (h).flush = true; } };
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
}

int main()
{
    if (!std::getenv ("DISPLAY")) return 77;
    CHECK (gtk_init_check (nullptr, nullptr));
    CHECK (clap_entry.init ("Panel Probe.clap"));
    auto* factory = static_cast<const clap_plugin_factory_t*> (clap_entry.get_factory (CLAP_PLUGIN_FACTORY_ID));
    Host h;
    auto* p = factory->create_plugin (factory, &h.host, factory->get_plugin_descriptor (factory, 0)->id);
    CHECK (p && p->init (p));
    auto* gui = static_cast<const clap_plugin_gui_t*> (p->get_extension (p, CLAP_EXT_GUI));
    auto* timer = static_cast<const clap_plugin_timer_support_t*> (p->get_extension (p, CLAP_EXT_TIMER_SUPPORT));
    auto* params = static_cast<const clap_plugin_params_t*> (p->get_extension (p, CLAP_EXT_PARAMS));
    CHECK (gui && timer && params);
    for (int n = 0; n < 2; ++n)
    {
        auto* parent = gtk_window_new (GTK_WINDOW_TOPLEVEL);
        auto* socket = gtk_socket_new();
        gtk_container_add (GTK_CONTAINER (parent), socket);
        gtk_widget_show_all (parent);
        clap_window_t window {};
        window.api = CLAP_WINDOW_API_X11;
        window.x11 = gtk_socket_get_id (GTK_SOCKET (socket));
        CHECK (gui->create (p, window.api, false) && h.registered);
        CHECK (gui->set_parent (p, &window) && gui->show (p));
        WebKitWebView* view = nullptr;
        visit (parent, &view);
        CHECK (view);
        h.flush = false;
        for (int i = 0; i < 400 && !h.flush; ++i)
        {
            timer->on_timer (p, 9);
            if (i % 10 == 5)
            {
                auto script = "if (document.querySelector('output')?.textContent === 'Cutoff "
                    + std::to_string (64 + n) + "') document.querySelector('#dial').dispatchEvent("
                      "new KeyboardEvent('keydown',{key:'ArrowUp'}))";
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
        double value = 0;
        CHECK (count == 3 && params->get_value (p, 1, &value) && value == 65 + n);
        CHECK (gui->hide (p));
        gui->destroy (p);
        CHECK (!h.registered);
        gtk_widget_destroy (parent);
    }
    p->destroy (p);
    clap_entry.deinit();
}
