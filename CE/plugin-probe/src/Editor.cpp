#include "Editor.h"
#ifdef PANEL_AU
 #include "AuCocoa.h"
#endif
#ifdef BAKED_PANEL
 #include "PanelHost.h"
 #include <optional>
 namespace baked { std::string asset (std::string_view, std::string&); }
#else
 #include "Page.h"
#endif
#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif
#include <cw/EmbeddedView.h>
#include <cstring>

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
    // The page in the host's window: cw::EmbeddedView borrows the host's window and its loop, and
    // never runs or stops a loop of its own.
    std::unique_ptr<cw::EmbeddedView> embedded;
    cw::WebView* view = nullptr;
    bool ready = false;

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
        view = nullptr;
        embedded.reset();
    }

    bool attach (const clap_window_t& parent) override
    {
        if (!supports (parent.api, false)) return false;
        if (embedded->isAttached()) resetDrag(); // VST3 hosts can reattach without a preceding hide.
#ifdef _WIN32
        const auto handle = reinterpret_cast<std::uintptr_t> (parent.win32);
#elif defined(PANEL_AU)
        const auto handle = reinterpret_cast<std::uintptr_t> (parent.cocoa);
#else
        const auto handle = static_cast<std::uintptr_t> (parent.x11);
#endif
        return embedded->attach (handle, int (width), int (height));
    }

    void* nativeWidget (bool gtk) override
    {
        if (gtk) return embedded->gtkWidget();
       #ifdef __linux__
        return reinterpret_cast<void*> (static_cast<std::uintptr_t> (embedded->x11Window()));
       #else
        return embedded->nativeHandle();
       #endif
    }

    bool show (bool visible) override
    {
        if (!visible) resetDrag();
        return embedded->setVisible (visible);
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

    void load (cw::WebView& browser)
    {
        if (!browser.bind ("panelEvent", [this] (const cv::Value& args) -> cv::Value
        {
            const auto& a = args.asArray();
            if (a.size() != 2 || !a[0].isString() || !a[1].isString()) return {};
            const auto event = a[0].asString();
            if (event == "playerReady") { sendDocument = true; return {}; }
            if (event == "requestParamSync") { ready = true; clearDisplay(); return {}; }
            try
            {
                const auto data = cv::parse (a[1].asString());
               #ifdef _WIN32
                if (event == "hostKey" && embedded->nativeHandle())
                {
                    auto code = baked::number (data, "keyCode");
                    bool up = baked::field (data, "type") == "up";
                    if (code > 0 && code < 256)
                        if (auto parent = GetParent (static_cast<HWND> (embedded->nativeHandle())))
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

    void load (cw::WebView& browser)
    {
        if (!browser.bind ("probeReady", [this] (const cv::Value&) -> cv::Value
            {
                ready = true;
                resetDrag();
                return {};
            })) return;
        if (!browser.bind ("cutoffGesture", [this] (const cv::Value& args) -> cv::Value
            {
                const auto& a = args.asArray();
                if (a.size() != 1 || !a[0].isBool()) return {};
                if (a[0].asBool()) edits.begin();
                else if (edits.finish())
                {
                    displayed = -1;
                    requestFlush();
                }
                return {};
            })) return;
        if (!browser.bind ("setCutoff", [this] (const cv::Value& args) -> cv::Value
            {
                const auto& a = args.asArray();
                if (a.size() != 1 || !a[0].isNumber()) return {};
                auto value = a[0].asNumber();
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
        // On Linux, GTK's events when the host's loop is not GLib's (the CLAP timer is the pump).
        embedded->pump();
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
    cw::WebView::Options options;
#ifdef BAKED_PANEL
    options.fetchResource = [] (const std::string& path) -> std::optional<cw::Resource>
    {
        std::string type;
        auto data = baked::asset (path == "/" ? "/player.html" : path, type);
        if (type.empty()) return {};
        return cw::Resource { std::move (data), type };
    };
#endif
    // The web view keeps what load() asks until it is ready (WebView2 makes itself a moment later).
    // On Linux EmbeddedView asks GTK for X11 first: the view embeds through GtkPlug.
    result->embedded = std::make_unique<cw::EmbeddedView> (options);
    if (!result->embedded->loadedOK() || !result->embedded->view().nativeHandle()) return {};
    result->view = &result->embedded->view();
    result->load (*result->view);
    clap_id id;
    if (!result->timers->register_timer (host, 33, &id)) return {};
    result->timer = id;
    return result;
}
}
