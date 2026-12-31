// cw::WebView on Linux: WebKitGTK 4.1.
//
// Every view this library makes lives in one WebKitWebContext of its own, made the first time,
// with the "cw" scheme registered on it. A context of our own rather than the default one: a host
// may load two of our plug-ins, each with its own copy of this code, and each must answer its
// own views' requests.
//
// The page sends with window.webkit.messageHandlers.cw.postMessage(text), a script message handler
// on the view's own WebKitUserContentManager, which also holds the init scripts.

#include "../WebViewImpl.h"

#include <cv/Json.h>

#include <gtk/gtk.h>
#include <webkit2/webkit2.h>

#include <cstdio>
#include <cstring>

namespace cw
{

namespace
{
const char* const scheme = "cw";
const char* const implKey = "cw-webview-impl";

struct GtkView;
void serve (WebKitURISchemeRequest* request, gpointer);

WebKitWebContext* sharedContext()
{
    static WebKitWebContext* context = []
    {
        auto* c = webkit_web_context_new();
        webkit_web_context_register_uri_scheme (c, scheme, serve, nullptr, nullptr);
        auto* security = webkit_web_context_get_security_manager (c);
        webkit_security_manager_register_uri_scheme_as_secure (security, scheme);
        webkit_security_manager_register_uri_scheme_as_cors_enabled (security, scheme);
        return c;
    }();
    return context;
}

struct GtkView final : WebView::Impl
{
    WebKitUserContentManager* manager = nullptr;
    GtkWidget* view = nullptr;

    GtkView (WebView& o, WebView::Options opts) : Impl (o, std::move (opts))
    {
        if (! gtk_init_check (nullptr, nullptr))
            return;

        manager = webkit_user_content_manager_new();
        g_signal_connect (manager, "script-message-received::cw", G_CALLBACK (messageReceived), this);
        webkit_user_content_manager_register_script_message_handler (manager, "cw");

        view = GTK_WIDGET (g_object_new (WEBKIT_TYPE_WEB_VIEW,
                                         "web-context", sharedContext(),
                                         "user-content-manager", manager,
                                         nullptr));
        g_object_ref_sink (view);
        g_object_set_data (G_OBJECT (view), implKey, this);

        auto* settings = webkit_web_view_get_settings (WEBKIT_WEB_VIEW (view));
        webkit_settings_set_enable_developer_extras (settings, options.developerTools ? TRUE : FALSE);
        webkit_settings_set_javascript_can_access_clipboard (settings, TRUE);

        // Options::defaultBackground: what WebKit shows before the page has drawn (white, its own).
        if (options.defaultBackground)
        {
            const auto rgb = *options.defaultBackground;
            const GdkRGBA colour { ((rgb >> 16) & 0xff) / 255.0, ((rgb >> 8) & 0xff) / 255.0, (rgb & 0xff) / 255.0, 1.0 };
            webkit_web_view_set_background_color (WEBKIT_WEB_VIEW (view), &colour);
        }

        g_signal_connect (view, "context-menu", G_CALLBACK (contextMenu), this);
        g_signal_connect (view, "decide-policy", G_CALLBACK (decidePolicy), this);

        addScript (bootstrapScript ("window.webkit.messageHandlers.cw.postMessage(text)"));
        gtk_widget_show (view);
        created = true;
    }

    ~GtkView() override
    {
        if (manager != nullptr)
        {
            g_signal_handlers_disconnect_by_data (manager, this);
            webkit_user_content_manager_unregister_script_message_handler (manager, "cw");
        }
        if (view != nullptr)
        {
            g_signal_handlers_disconnect_by_data (view, this);
            g_object_set_data (G_OBJECT (view), implKey, nullptr);
            if (auto* parent = gtk_widget_get_parent (view))
                gtk_container_remove (GTK_CONTAINER (parent), view);
            gtk_widget_destroy (view);
            g_object_unref (view);
        }
        if (manager != nullptr)
            g_object_unref (manager);
    }

    WebKitWebView* web() const { return WEBKIT_WEB_VIEW (view); }

    void navigateTo (const std::string& url) override { webkit_web_view_load_uri (web(), url.c_str()); }

    void showHTML (const std::string& html) override
    {
        webkit_web_view_load_html (web(), html.c_str(), options.fetchResource ? home().c_str() : nullptr);
    }

    void addScript (const std::string& script) override
    {
        auto* userScript = webkit_user_script_new (script.c_str(), WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                                   WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, nullptr, nullptr);
        webkit_user_content_manager_add_script (manager, userScript);
        webkit_user_script_unref (userScript);
    }

    struct Pending
    {
        WebView::ResultCallback done;
        std::shared_ptr<bool> alive;
    };

    void run (const std::string& script, WebView::ResultCallback done) override
    {
        if (! done)
        {
            webkit_web_view_evaluate_javascript (web(), script.c_str(), static_cast<gssize> (script.size()),
                                                 nullptr, nullptr, nullptr, nullptr, nullptr);
            return;
        }
        webkit_web_view_evaluate_javascript (web(), script.c_str(), static_cast<gssize> (script.size()),
                                             nullptr, nullptr, nullptr, finished, new Pending { std::move (done), alive });
    }

    static void finished (GObject* source, GAsyncResult* result, gpointer data)
    {
        std::unique_ptr<Pending> pending (static_cast<Pending*> (data));
        if (! *pending->alive)
            return;
        GError* error = nullptr;
        JSCValue* value = webkit_web_view_evaluate_javascript_finish (WEBKIT_WEB_VIEW (source), result, &error);
        if (value == nullptr)
        {
            const std::string text = error != nullptr && error->message != nullptr ? error->message : "The script failed.";
            if (error != nullptr)
                g_error_free (error);
            pending->done ({}, text);
            return;
        }
        cv::Value answer;
        if (char* json = jsc_value_to_json (value, 0))
        {
            try { answer = cv::parse (json); } catch (...) {}
            g_free (json);
        }
        g_object_unref (value);
        pending->done (answer, {});
    }

    void zoom (double factor) override { webkit_web_view_set_zoom_level (web(), factor); }
    void* handle() const override { return view; }
    std::string home() const override { return std::string (scheme) + "://app/"; }

    static void messageReceived (WebKitUserContentManager*, WebKitJavascriptResult* result, gpointer data)
    {
        auto* self = static_cast<GtkView*> (data);
        JSCValue* value = webkit_javascript_result_get_js_value (result);
        if (value == nullptr || ! jsc_value_is_string (value))
            return;
        char* text = jsc_value_to_string (value);
        std::string message (text != nullptr ? text : "");
        g_free (text);
        self->receive (message);
    }

    static gboolean contextMenu (WebKitWebView*, WebKitContextMenu*, GdkEvent*, WebKitHitTestResult*, gpointer data)
    {
        return static_cast<GtkView*> (data)->options.developerTools ? FALSE : TRUE;
    }

    static gboolean decidePolicy (WebKitWebView*, WebKitPolicyDecision* decision, WebKitPolicyDecisionType type, gpointer data)
    {
        auto* self = static_cast<GtkView*> (data);
        if (type == WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION)
        {
            // A link asking for a window of its own: the system's browser for an outside
            // address, nothing for anything else (opensInSystemBrowser says why).
            auto* asked = webkit_navigation_policy_decision_get_navigation_action (WEBKIT_NAVIGATION_POLICY_DECISION (decision));
            const char* address = webkit_uri_request_get_uri (webkit_navigation_action_get_request (asked));
            if (address != nullptr && opensInSystemBrowser (self->home(), address))
                g_app_info_launch_default_for_uri (address, nullptr, nullptr);
            webkit_policy_decision_ignore (decision);
            return TRUE;
        }
        if (! self->options.allowNavigation
            || (type != WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION && type != WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION))
            return FALSE;
        auto* action = webkit_navigation_policy_decision_get_navigation_action (WEBKIT_NAVIGATION_POLICY_DECISION (decision));
        const char* uri = webkit_uri_request_get_uri (webkit_navigation_action_get_request (action));
        const std::string url (uri != nullptr ? uri : "");
        if (alwaysAllowed (self->home(), url))
            return FALSE;
        if (self->options.allowNavigation (url))
            return FALSE;
        webkit_policy_decision_ignore (decision);
        return TRUE;
    }

    void serveRequest (WebKitURISchemeRequest* request)
    {
        const char* uri = webkit_uri_scheme_request_get_uri (request);
        auto path = pathUnder (home(), uri != nullptr ? uri : "");
        std::optional<Resource> found;
        if (! path.empty() && options.fetchResource)
            found = options.fetchResource (path);
        if (! found)
        {
            GError* error = g_error_new (G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "Not found: %s", path.c_str());
            webkit_uri_scheme_request_finish_error (request, error);
            g_error_free (error);
            return;
        }
        const auto size = static_cast<gint64> (found->data.size());
        auto* bytes = g_bytes_new (found->data.data(), found->data.size());
        auto* stream = g_memory_input_stream_new_from_bytes (bytes);
        g_bytes_unref (bytes);
        auto* response = webkit_uri_scheme_response_new (stream, size);
        webkit_uri_scheme_response_set_content_type (response, mimeTypeOrDefault (found->mimeType).c_str());
        webkit_uri_scheme_request_finish_with_response (request, response);
        g_object_unref (response);
        g_object_unref (stream);
    }
};

void serve (WebKitURISchemeRequest* request, gpointer)
{
    auto* view = webkit_uri_scheme_request_get_web_view (request);
    auto* self = view != nullptr ? static_cast<GtkView*> (g_object_get_data (G_OBJECT (view), implKey)) : nullptr;
    if (self == nullptr)
    {
        GError* error = g_error_new_literal (G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "No view");
        webkit_uri_scheme_request_finish_error (request, error);
        g_error_free (error);
        return;
    }
    self->serveRequest (request);
}
} // namespace

WebView::WebView (Options options) : impl (std::make_unique<GtkView> (*this, std::move (options)))
{
    if (impl->created)
        impl->becameReady();
}

bool WebView::runtimeAvailable() { return true; }

void WebView::reportStartFailure (const std::string& program)
{
    std::fprintf (stderr, "%s could not create its web view, so it cannot show its window.\n", program.c_str());
}

} // namespace cw
