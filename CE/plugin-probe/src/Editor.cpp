#include "Editor.h"
#include "Page.h"
#include <choc/gui/choc_WebView.h>
#include <cstring>
#ifdef __linux__
 #include <gtk/gtkx.h>
#endif

namespace probe
{
const char* Editor::api()
{
#ifdef _WIN32
    return CLAP_WINDOW_API_WIN32;
#else
    return CLAP_WINDOW_API_X11;
#endif
}

bool Editor::supports (const char* name, bool floating)
{
    return !floating && name && std::strcmp (api(), name) == 0;
}

namespace
{
struct Window final : Editor
{
    const clap_host_t* host;
    const Knob& knob;
    std::atomic<int>& edits;
    const clap_host_timer_support_t* timers;
    clap_id timer = CLAP_INVALID_ID;
    std::unique_ptr<choc::ui::WebView> view;
    bool loaded = false, ready = false;
    int displayed = -1;
#ifdef _WIN32
    HWND child = nullptr;
#else
    GtkWidget* child = nullptr;
#endif

    Window (const clap_host_t* h, const Knob& k, std::atomic<int>& e)
        : host (h), knob (k), edits (e),
          timers (static_cast<const clap_host_timer_support_t*> (h->get_extension (h, CLAP_EXT_TIMER_SUPPORT))) {}

    ~Window() override
    {
        if (timer != CLAP_INVALID_ID) timers->unregister_timer (host, timer);
        view.reset();
#ifndef _WIN32
        if (child)
        {
            gtk_widget_destroy (child);
            g_object_unref (child);
            gdk_display_sync (gdk_display_get_default ());
        }
#endif
    }

    bool attach (const clap_window_t& parent) override
    {
        if (child || !supports (parent.api, false)) return false;
#ifdef _WIN32
        if (!parent.win32) return false;
        auto handle = static_cast<HWND> (view->getViewHandle());
        auto style = GetWindowLongPtr (handle, GWL_STYLE);
        SetWindowLongPtr (handle, GWL_STYLE, (style & ~WS_POPUP) | WS_CHILD);
        SetLastError (ERROR_SUCCESS);
        if (!SetParent (handle, static_cast<HWND> (parent.win32)) && GetLastError() != ERROR_SUCCESS) return false;
        child = handle;
        return MoveWindow (child, 0, 0, size, size, TRUE) != 0;
#else
        if (!parent.x11 || !GDK_IS_X11_DISPLAY (gdk_display_get_default())) return false;
        child = gtk_plug_new (parent.x11);
        if (!child) return false;
        g_object_ref_sink (child);
        gtk_widget_set_size_request (child, size, size);
        gtk_container_add (GTK_CONTAINER (child), GTK_WIDGET (view->getViewHandle()));
        return true;
#endif
    }

    bool show (bool visible) override
    {
        if (!child) return false;
#ifdef _WIN32
        ShowWindow (child, visible ? SW_SHOWNA : SW_HIDE);
#else
        if (visible) gtk_widget_show_all (child);
        else gtk_widget_hide (child);
        // Flush the separate GTK connection before the host can remove its X11 parent.
        gdk_display_sync (gtk_widget_get_display (child));
#endif
        return true;
    }

    void tick (clap_id id) override
    {
        if (timer != id || !view) return;
#ifdef __linux__
        // Some audio hosts have an X11 loop but no GTK loop. Bound the work per tick.
        for (int i = 0; i < 12 && g_main_context_iteration (nullptr, FALSE); ++i) {}
#endif
        if (!view->isReady()) return; // WebView2 initialises asynchronously.
        if (!loaded)
        {
            using namespace choc::value;
            if (!view->bind ("probeReady", [this] (const ValueView&) -> Value
                {
                    ready = true;
                    displayed = -1;
                    return {};
                })) return;
            if (!view->bind ("setCutoff", [this] (const ValueView& args) -> Value
                {
                    if (args.size() != 1 || (!args[0].isInt() && !args[0].isFloat())) return {};
                    auto value = args[0].get<double>();
                    if (!(value >= 0 && value <= 127 && value == std::floor (value))) return {};
                    edits.store (static_cast<int> (value));
                    displayed = -1;
                    if (auto* params = static_cast<const clap_host_params_t*> (host->get_extension (host, CLAP_EXT_PARAMS)))
                        params->request_flush (host);
                    else
                        host->request_process (host);
                    return {};
                })) return;
            loaded = view->setHTML (page);
        }
        const auto value = knob.value();
        if (ready && edits.load() < 0 && displayed != value
            && view->evaluateJavascript ("window.showCutoff(" + std::to_string (value) + ")"))
            displayed = value;
    }
};
}

std::unique_ptr<Editor> Editor::create (const clap_host_t* host, const Knob& knob, std::atomic<int>& edits)
{
    auto result = std::make_unique<Window> (host, knob, edits);
    if (!result->timers) return {};
    result->view = std::make_unique<choc::ui::WebView> (choc::ui::WebView::Options {});
    if (!result->view->loadedOK() || !result->view->getViewHandle()) return {};
    clap_id id;
    if (!result->timers->register_timer (host, 33, &id)) return {};
    result->timer = id;
    return result;
}
}
