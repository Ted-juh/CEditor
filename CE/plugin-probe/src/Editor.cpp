#include "Editor.h"
#ifdef PANEL_AU
 #include "AuCocoa.h"
 namespace probe {
    void attachCocoa (void*, void*);
    void showCocoa (void*, bool);
    void detachCocoa (void*);
 }
#endif
#ifdef BAKED_PANEL
 #include "PanelHost.h"
 #include <optional>
 namespace baked { std::string asset (std::string_view, std::string&); }
#else
 #include "Page.h"
#endif
#ifdef _WIN32
 // Give choc the SDK loader declarations before its DynamicLibrary fallback.
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif
#include <choc/gui/choc_WebView.h>
#include <cv/ChocWebView.h>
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
#elif defined(PANEL_AU)
    return CLAP_WINDOW_API_COCOA;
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
#ifdef BAKED_PANEL
    baked::Instance& player;
    bool sendDocument = false;
    std::map<clap_id, double> displayed, own;
    void clearDisplay()
    {
        displayed.clear();
       #ifdef PANEL_ENGINES
        sentPosition.reset();
       #endif
    }
   #ifdef PANEL_ENGINES
    std::optional<baked::Position> sentPosition;
   #endif
    unsigned width, height;
#else
    int displayed = -1;
    static constexpr auto width = size, height = size;
    const Knob& knob;
    Edits& edits;
#endif
    const clap_host_timer_support_t* timers;
    clap_id timer = CLAP_INVALID_ID;
    std::unique_ptr<choc::ui::WebView> view;
    bool ready = false;
#ifdef _WIN32
    HWND child = nullptr;
#elif defined(PANEL_AU)
    void* child = nullptr;
#else
    GtkWidget* child = nullptr;
#endif

#ifdef BAKED_PANEL
    explicit Window (baked::Instance& p)
        : host (p.host), player (p), width (p.width), height (p.height),
#else
    Window (const clap_host_t* h, const Knob& k, Edits& e)
        : host (h), knob (k), edits (e),
#endif
          timers (static_cast<const clap_host_timer_support_t*> (host->get_extension (host, CLAP_EXT_TIMER_SUPPORT))) {}

    ~Window() override
    {
        if (timer != CLAP_INVALID_ID) timers->unregister_timer (host, timer);
#ifdef PANEL_AU
        if (child) detachCocoa (child);
#endif
        view.reset();
#ifdef __linux__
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
        if (!supports (parent.api, false)) return false;
        if (child) resetDrag(); // VST3 hosts can reattach without a preceding hide.
#ifdef _WIN32
        if (!parent.win32) return false;
        auto handle = static_cast<HWND> (view->getViewHandle());
        auto style = GetWindowLongPtr (handle, GWL_STYLE);
        SetWindowLongPtr (handle, GWL_STYLE, (style & ~WS_POPUP) | WS_CHILD);
        SetLastError (ERROR_SUCCESS);
        if (!SetParent (handle, static_cast<HWND> (parent.win32)) && GetLastError() != ERROR_SUCCESS) return false;
        child = handle;
        return MoveWindow (child, 0, 0, width, height, TRUE) != 0;
#elif defined(PANEL_AU)
        if (!parent.cocoa) return false;
        child = view->getViewHandle();
        attachCocoa (child, parent.cocoa);
        return true;
#else
        if (!parent.x11 || !GDK_IS_X11_DISPLAY (gdk_display_get_default())) return false;
        if (child)
        {
            // choc retains its own reference to the web view across reparenting.
            gtk_container_remove (GTK_CONTAINER (child), GTK_WIDGET (view->getViewHandle()));
            gtk_widget_destroy (child);
            g_object_unref (child);
        }
        child = gtk_plug_new (parent.x11);
        if (!child) return false;
        g_object_ref_sink (child);
        gtk_widget_set_size_request (child, width, height);
        gtk_container_add (GTK_CONTAINER (child), GTK_WIDGET (view->getViewHandle()));
        return true;
#endif
    }

    void* nativeWidget (bool gtk) override
    {
       #if defined(_WIN32) || defined(PANEL_AU)
        (void) gtk;
        return child;
       #else
        if (gtk)
        {
            child = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
            g_object_ref_sink (child);
            gtk_widget_set_size_request (child, width, height);
            gtk_box_pack_start (GTK_BOX (child), GTK_WIDGET (view->getViewHandle()), TRUE, TRUE, 0);
            return child;
        }
        return reinterpret_cast<void*> (gtk_plug_get_id (GTK_PLUG (child)));
       #endif
    }

    bool show (bool visible) override
    {
        if (!child) return false;
        if (!visible) resetDrag();
#ifdef _WIN32
        ShowWindow (child, visible ? SW_SHOWNA : SW_HIDE);
#elif defined(PANEL_AU)
        showCocoa (child, visible);
#else
        if (visible) gtk_widget_show_all (child);
        else gtk_widget_hide (child);
        // Flush the separate GTK connection before the host can remove its X11 parent.
        gdk_display_sync (gtk_widget_get_display (child));
#endif
        return true;
    }

    void requestFlush()
    {
        if (auto* params = static_cast<const clap_host_params_t*> (host->get_extension (host, CLAP_EXT_PARAMS)))
            params->request_flush (host);
        else
            host->request_process (host);
    }

#ifdef BAKED_PANEL
    void resetDrag() override
    {
        if (player.endGestures()) requestFlush();
    }

    void markDirty()
    {
        if (auto* state = static_cast<const clap_host_state_t*> (host->get_extension (host, CLAP_EXT_STATE)))
            state->mark_dirty (host);
    }

    void gesture (baked::Parameter& param, bool begin)
    {
       #ifdef PANEL_AU
        if (auto* edits = static_cast<const au::Edits*> (host->get_extension (host, au::editExtension)))
        {
            edits->gesture (host, param.info.id, begin);
            return;
        }
       #endif
        if (begin) param.edits.begin();
        else if (param.edits.finish()) requestFlush();
    }

    void load (choc::ui::WebView& browser)
    {
        if (!browser.bind ("panelEvent", cv::webViewCallback ([this] (const cv::Array& args) -> cv::Value
        {
            if (args.size() != 2 || !args[0].isString() || !args[1].isString()) return {};
            const auto& event = args[0].asString();
            if (event == "playerReady") { sendDocument = true; return {}; }
            if (event == "requestParamSync") { ready = true; clearDisplay(); return {}; }
            try
            {
                const auto data = cv::parse (args[1].asString());
               #ifdef _WIN32
                if (event == "hostKey" && child)
                {
                    auto code = baked::number (data, "keyCode");
                    bool up = baked::field (data, "type") == "up";
                    if (code > 0 && code < 256)
                        if (auto parent = GetParent (child))
                            PostMessageW (parent, up ? WM_KEYUP : WM_KEYDOWN, WPARAM (code),
                                          1 | (MapVirtualKeyW (UINT (code), MAPVK_VK_TO_VSC) << 16)
                                            | (up ? 0xc0000000u : 0u));
                    return {};
                }
               #endif
                if (event == "dawCommand")
                {
                    auto op = baked::field (data, "op");
                    if (op == "beginGesture" || op == "endGesture")
                    {
                        for (auto& param : player.parameters)
                            if (param.path == baked::field (data, "path"))
                            {
                                gesture (param, op == "beginGesture");
                                break;
                            }
                    }
                    else if (op == "markChanged") markDirty();
                    return {};
                }
                if (event != "paramGesture" && event != "paramChanged")
                {
                   #ifdef PANEL_ENGINES
                    {
                        std::lock_guard guard (player.sessionLock);
                        player.engines->receive (event, data);
                    }
                    if (event == "triggerRawMidiAction")
                    {
                        if (host->request_process) host->request_process (host);
                    }
                    else if (event == "scriptSetting" || event == "scriptDawState") markDirty();
                   #endif
                    return {};
                }
                auto key = baked::field (data, "id");
                for (auto& param : player.parameters)
                {
                    if (key != param.key) continue;
                    if (event == "paramGesture")
                    {
                        gesture (param, baked::field (data, "phase") == "begin");
                    }
                    else if (auto* field = data.find ("value"))
                    {
                        const double value = field->isBool() ? double (field->asBool()) : field->asNumber();
                        if (!std::isfinite (value)) return {};
                        auto sent = float (param.constrain (value));
                        own[param.info.id] = param.constrain (sent);
                       #ifdef PANEL_AU
                        if (auto* edits = static_cast<const au::Edits*> (host->get_extension (host, au::editExtension)))
                        {
                            edits->value (host, param.info.id, sent);
                            break;
                        }
                       #endif
                        param.edits.publish (sent);
                        requestFlush();
                    }
                    break;
                }
            }
            catch (const std::exception&) { return {}; }
            return {};
        }))) return;
        // The initial navigation can precede the host bindings on WebView2.
        browser.navigate ({});
    }

    void refresh()
    {
        if (!view) return;
        if (sendDocument)
        {
            sendDocument = false;
            ready = false;
            own.clear();
            std::string init;
           #ifdef PANEL_ENGINES
            auto session = player.engines->session();
            session.asObject().set ("restored", player.engines->restored);
            init = "window.__CE_PLAYER_SESSION__=" + cv::write (session) + ";";
            player.engines->notifyPage = false;
           #endif
            cv::Object info;
            if (auto* params = player.panel.find ("exportParameters")) info.set ("parameters", *params);
            view->evaluateJavascript (init + "window.panelReceive('dawInfo'," + cv::write (info)
                                      + ");window.panelReceive('loadPanel'," + cv::write (baked::document()) + ")");
        }
        if (!ready) return;
        std::string script;
       #ifdef PANEL_ENGINES
        if (player.engines->notifyPage)
        {
            script += "window.panelReceive('sessionRestored',{});";
            clearDisplay();
            own.clear();
        }
        script += player.engines->pageInput();
        if (sentPosition != player.position)
        {
            sentPosition = player.position;
            script += "window.panelReceive('hostTransport'," + cv::write (sentPosition->page()) + ");";
        }
       #endif
        for (auto& param : player.parameters)
        {
            if (param.edits.latest.load() || param.edits.dragging.load()) continue;
            auto value = param.value.load();
            const auto sent = own.extract (param.info.id);
            const bool echo = !sent.empty() && sent.mapped() == value;
            if (auto it = displayed.find (param.info.id); it != displayed.end() && it->second == value) continue;
            displayed[param.info.id] = value;
            script += "window.panelReceive('paramSync',{id:" + cv::write (param.key)
                    + ",value:" + cv::write (value) + (echo ? ",host:false});" : "});");
        }
       #ifdef PANEL_ENGINES
        // Restore handlers can read controls, so send the parameter values first.
        if (player.engines->notifyPage)
            script += "window.panelReceive('scriptDawRestore'," + cv::write (player.engines->session()) + ");";
       #endif
        if (!script.empty() && !view->evaluateJavascript (script)) clearDisplay();
       #ifdef PANEL_ENGINES
        else player.engines->notifyPage = false;
       #endif
    }
#else
    void resetDrag() override
    {
        displayed = -1;
        if (ready && view)
            view->evaluateJavascript ("window.cancelDrag?.()");
        if (edits.finish()) requestFlush();
        refresh();
    }

    void load (choc::ui::WebView& browser)
    {
        if (!browser.bind ("probeReady", cv::webViewCallback ([this] (const cv::Array&) -> cv::Value
            {
                ready = true;
                resetDrag();
                return {};
            }))) return;
        if (!browser.bind ("cutoffGesture", cv::webViewCallback ([this] (const cv::Array& args) -> cv::Value
            {
                if (args.size() != 1 || !args[0].isBool()) return {};
                if (args[0].asBool()) edits.begin();
                else if (edits.finish())
                {
                    displayed = -1;
                    requestFlush();
                }
                return {};
            }))) return;
        if (!browser.bind ("setCutoff", cv::webViewCallback ([this] (const cv::Array& args) -> cv::Value
            {
                if (args.size() != 1 || !args[0].isNumber()) return {};
                auto value = args[0].asNumber();
                if (!(value >= 0 && value <= 127 && value == std::floor (value))) return {};
                edits.publish (static_cast<int> (value));
                displayed = -1;
                requestFlush();
                return {};
            }))) return;
        browser.setHTML (page);
    }

    void refresh()
    {
        const auto value = knob.value();
        if (ready && view && !edits.latest.load() && !edits.dragging.load() && displayed != value
            && view->evaluateJavascript ("window.showCutoff(" + std::to_string (value) + ")"))
            displayed = value;
    }

#endif
    void tick (clap_id id) override
    {
        if (timer != id || !view) return;
#ifdef __linux__
        // Only supply GTK dispatch when the host isn't already dispatching GLib.
        if (g_main_depth() == 0)
            for (int i = 0; i < 12 && g_main_context_iteration (nullptr, FALSE); ++i) {}
#endif
        refresh();
    }
};
}

#ifdef BAKED_PANEL
std::unique_ptr<Editor> Editor::create (baked::Instance& player)
{
    auto result = std::make_unique<Window> (player);
    auto* host = player.host;
#else
std::unique_ptr<Editor> Editor::create (const clap_host_t* host, const Knob& knob, Edits& edits)
{
    auto result = std::make_unique<Window> (host, knob, edits);
#endif
    if (!result->timers) return {};
#ifdef __linux__
    // The view embeds through GtkPlug, which needs X11. When the host has not started GTK,
    // the web view below does, and on Wayland it would pick Wayland and the editor could
    // never attach. Asking for X11 makes it use XWayland. GDK_BACKEND still overrides this,
    // and a host that already started GTK keeps its display (attach refuses a non-X11 one).
    if (!gdk_display_get_default())
        gdk_set_allowed_backends ("x11");
#endif
    choc::ui::WebView::Options options;
#ifdef BAKED_PANEL
    using Resource = choc::ui::WebView::Options::Resource;
    options.fetchResource = [] (const std::string& path) -> std::optional<Resource>
    {
        std::string type;
        auto data = baked::asset (path == "/" ? "/player.html" : path, type);
        if (type.empty()) return {};
        return Resource (data, type);
    };
#endif
    // GTK calls this during construction, WebView2 calls it asynchronously.
    options.webviewIsReady = [window = result.get()] (auto& browser) { window->load (browser); };
    result->view = std::make_unique<choc::ui::WebView> (options);
    if (!result->view->loadedOK() || !result->view->getViewHandle()) return {};
    clap_id id;
    if (!result->timers->register_timer (host, 33, &id)) return {};
    result->timer = id;
    return result;
}
}
