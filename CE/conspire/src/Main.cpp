// CONspire, on our own code: a window, a web view showing CE/web's page, and the events
// between them (Bridge.h). Plan step 10.
//
// The page comes from disk: CONSPIRE_WEB_ROOT if set, else the first web/dist folder found beside
// the program or above it (CE/web/dist in a checkout). CONSPIRE_DEV_URL=http://localhost:5173 shows
// the Vite dev server instead. CONSPIRE_LOG=1 writes what happens to stderr.

#include "Bridge.h"
#include "Platform.h"
#include "Session.h"

#include "cb/Environment.h"
#include "cb/Files.h"
#include "cv/Json.h"

#include "cw/MessageLoop.h"
#include "cw/WebView.h"
#include "cw/AppWindow.h"
#include "cw/PagePath.h"

#include <cstdio>

#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <dwmapi.h>
#endif
#include <cstdlib>
#include <memory>
#include <optional>

namespace
{
namespace fs = std::filesystem;

const char* const nativeFunctionName = "conspire_native";

void log (const std::string& text)
{
    static const bool enabled = cb::environment ("CONSPIRE_LOG").has_value();
    if (enabled)
        std::fprintf (stderr, "[CONspire] %s\n", text.c_str());
}

std::string mimeTypeForPage (const fs::path& file)
{
    const auto ext = cb::lowerExtension (file);
    if (ext == "html") return "text/html";
    if (ext == "js" || ext == "mjs") return "text/javascript";
    if (ext == "css") return "text/css";
    if (ext == "json") return "application/json";
    if (ext == "wasm") return "application/wasm";
    if (ext == "txt" || ext == "md") return "text/plain; charset=utf-8";
    return conspire::mimeTypeForData (file);
}

using Resource = cw::Resource;

std::optional<Resource> fetchFrom (const fs::path& webRoot, const std::string& requested, const char* homePage)
{
    if (webRoot.empty())
        return Resource {
            "<!doctype html><meta charset=utf-8><body style='font-family:sans-serif;padding:2em'>"
            "<h2>CONspire could not find its page</h2><p>Build it with <code>npm run build</code> in "
            "<code>CE/web</code>, or set <code>CONSPIRE_WEB_ROOT</code> to a built <code>dist</code> folder.</p>",
            "text/html" };

    auto path = requested.empty() || requested == "/" ? std::string ("/") + homePage : requested;
    if (auto query = path.find_first_of ("?#"); query != std::string::npos)
        path.resize (query);

    // Only what is inside the page's folder (cw/PagePath.h): the page chooses this path.
    const auto file = cw::fileUnderRoot (webRoot, path);
    if (! file)
    {
        log ("refused: " + path);
        return {};
    }

    auto bytes = cb::readFile (*file);
    if (! bytes)
    {
        log ("not found: " + path);
        return {};
    }
    return Resource { std::move (*bytes), mimeTypeForPage (*file) };
}

std::string percentEncode (const std::string& text)
{
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : text)
    {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~')
            out += char (c);
        else
        {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

void darkTitleBar ([[maybe_unused]] void* windowHandle)
{
   #if defined(_WIN32)
    // The editor's dark title bar, so the program's windows read as one.
    BOOL dark = TRUE;
    DwmSetWindowAttribute (static_cast<HWND> (windowHandle), 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof (dark));
   #endif
}

cv::Value boundsValue (cw::Bounds b)
{
    return cv::Value (cv::Object { { "x", b.x }, { "y", b.y }, { "width", b.width }, { "height", b.height } });
}

cw::Bounds boundsFrom (const cv::Value* stored, cw::Bounds fallback)
{
    if (stored == nullptr || ! stored->isObject())
        return fallback;
    auto get = [&] (const char* key, int otherwise)
    {
        auto* v = stored->find (key);
        return v != nullptr && v->isInt() ? int (v->asInt()) : otherwise;
    };
    cw::Bounds b { get ("x", fallback.x), get ("y", fallback.y), get ("width", fallback.width), get ("height", fallback.height) };
    return b.width >= 400 && b.height >= 300 ? b : fallback;
}

// The manual's own window: a second window and web view on the same page files, showing help.html.
// It shares nothing with the editor's page but the program: its own bridge, for its two events.
class DocumentationWindow
{
public:
    DocumentationWindow (const fs::path& root, cw::Bounds bounds, std::string doc, std::string anchor,
                         std::function<void (std::string, std::string)> dockRequested, std::function<void()> closed)
        : webRoot (root),
          bridge ([this] (const std::string& script) { if (webview) webview->evaluateJavascript (script); },
                  [] (std::function<void()> work) { cw::post (std::move (work)); })
    {
        bridge.log = log;
        bridge.on ("dockDocumentation", [dock = std::move (dockRequested)] (const cv::Value& p)
        {
            auto text = [&] (const char* k) { auto* v = p.find (k); return v && v->isString() ? v->asString() : std::string(); };
            dock (text ("doc"), text ("anchor"));
        });

        window = std::make_unique<cw::AppWindow> (bounds);
        window->setTitle ("CONspire Manual");
        window->setResizable (true);
        window->setMinimumSize (480, 360);
        window->onCloseRequested = std::move (closed);
        darkTitleBar (window->nativeHandle());

        cw::WebView::Options options;
        options.developerTools = cb::environment ("CONSPIRE_DEBUG").has_value();
        options.fetchResource = [this] (const std::string& path) { return fetchFrom (webRoot, path, "help.html"); };
        // The manual is the program's own page and stays there: this view has a bridge too.
        options.allowNavigation = [] (const std::string&) { return false; };
        std::string query;
        if (! doc.empty()) query += "doc=" + percentEncode (doc);
        if (! anchor.empty()) query += (query.empty() ? "" : "&") + std::string ("anchor=") + percentEncode (anchor);
        webview = std::make_unique<cw::WebView> (options);
        if (! webview->loadedOK())
            return;
        // The page reads its document from its address; it is served at "/", so the address it
        // reads is set before any of its scripts run.
        webview->addInitScript (conspire::pageShim (cv::Value (cv::Object {}), "conspire_help_native")
                                + "history.replaceState(null,'','/help.html" + (query.empty() ? "" : "?" + query) + "');");
        webview->bind ("conspire_help_native", [this] (const cv::Value& args) -> cv::Value
        {
            const auto& a = args.asArray();
            if (a.size() >= 2 && a[0].isString() && a[1].isString())
            {
                if (! spoke) { spoke = true; bridge.pageReady(); }
                bridge.receive (a[0].asString(), a[1].asString());
            }
            return {};
        });
        webview->navigate ({});
        window->setContent (*webview);
        window->setVisible (true);
    }

    ~DocumentationWindow()
    {
        bridge.pageGone();
        webview.reset();
        window.reset();
    }

    void show (const std::string& doc, const std::string& anchor)
    {
        bridge.emit ("documentationRequest", cv::Value (cv::Object { { "doc", doc }, { "anchor", anchor } }));
        window->toFront();
    }

    cw::Bounds bounds() { return window->getBounds(); }

private:
    fs::path webRoot;
    conspire::Bridge bridge;
    std::unique_ptr<cw::AppWindow> window;
    std::unique_ptr<cw::WebView> webview;
    bool spoke = false;
};

fs::path findWebRoot()
{
    if (auto root = cb::pathFromEnvironment ("CONSPIRE_WEB_ROOT"); ! root.empty())
        return root;

    std::error_code error;
    for (auto folder = cb::programFolder(); ! folder.empty(); folder = folder.parent_path())
    {
        for (auto candidate : { folder / "Resources" / "web" / "dist", folder / "web" / "dist", folder / "CE" / "web" / "dist" })
            if (fs::is_regular_file (candidate / "index.html", error))
                return candidate;
        if (folder == folder.parent_path())
            break;
    }
    return {};
}

// The profiles that ship with the program: beside it, or in the repository it was built from.
fs::path findProfiles (const fs::path& webRoot)
{
    std::error_code error;
    // CE/web/dist in the repository: CE/profiles is beside CE/web.
    if (! webRoot.empty() && fs::is_directory (webRoot.parent_path().parent_path() / "profiles", error))
        return webRoot.parent_path().parent_path() / "profiles";
    for (auto folder = cb::programFolder(); ! folder.empty(); folder = folder.parent_path())
    {
        for (auto candidate : { folder / "profiles", folder / "CE" / "profiles" })
            if (fs::is_directory (candidate, error))
                return candidate;
        if (folder == folder.parent_path())
            break;
    }
    return {};
}

class App
{
public:
    App()
        : bridge ([this] (const std::string& script) { if (webview) webview->evaluateJavascript (script); },
                  [] (std::function<void()> work) { cw::post (std::move (work)); })
    {
        bridge.log = log;
        bridge.traceEvents = cb::environment ("CONSPIRE_TRACE_EVENTS").has_value();
        webRoot = findWebRoot();
        log ("page from " + (webRoot.empty() ? std::string ("nowhere: no web/dist found") : cb::utf8FromPath (webRoot)));

        const auto data = cb::dataFolder ("CONspire", "CONSPIRE_DATA_DIR");
        log ("data in " + cb::utf8FromPath (data));
        session = std::make_unique<conspire::Session> (bridge, data, conspire::Session::Host {
            [] { cw::stop(); },
            [] (int ms, std::function<void()> work)
            {
                cw::after (ms, [work = std::move (work)] { work(); });
            },
            [this] (const conspire::DialogRequest& request)
            {
                return conspire::runFileDialog (window ? window->nativeHandle() : nullptr, request);
            },
            [] (const fs::path& file) { conspire::revealInFileManager (file); },
            [this] (double factor) { if (webview) webview->setZoom (factor); },
            [this] (const std::string& title, const std::string& question, const std::string& yes, const std::string& no,
                     std::function<void (bool)> answer)
            {
                // Asked after the page's event has been handled, not inside it.
                cw::post ([this, title, question, yes, no, answer = std::move (answer)]
                {
                    answer (conspire::askYesNo (window ? window->nativeHandle() : nullptr, title, question, yes, no));
                });
            },
            [] (std::function<void()> work) { cw::post (std::move (work)); },
            cm::MidiSystem::native(),
            findProfiles (webRoot),
            cb::profilesFolder(),
           #if defined (CONSPIRE_LICENCE_PUBLIC_KEY)
            CONSPIRE_LICENCE_PUBLIC_KEY
           #else
            std::string() // a build that checks no licence: Pro (Licence.h)
           #endif
        });
        pollTimer = cw::Timer (10, [this] { session->poll(); return true; });

        window = std::make_unique<cw::AppWindow> (boundsFrom (session->programSetting ("window"), { 60, 60, 1440, 900 }));
        window->setTitle ("CONspire");
        window->setResizable (true);
        window->setMinimumSize (900, 600);
        window->onCloseRequested = [this] { session->requestQuit(); };
        darkTitleBar (window->nativeHandle());

        bridge.on ("openDocumentationWindow", [this] (const cv::Value& p)
        {
            auto text = [&] (const char* k) { auto* v = p.find (k); return v && v->isString() ? v->asString() : std::string(); };
            openDocumentation (text ("doc"), text ("anchor"));
        });

        cw::WebView::Options options;
        options.developerTools = cb::environment ("CONSPIRE_DEBUG").has_value();
        const auto devUrl = cb::environment ("CONSPIRE_DEV_URL").value_or ("");
        if (devUrl.empty())
            options.fetchResource = [this] (const std::string& path) { return fetch (path); };
        // The view shows the program's own page and nothing else: a page from anywhere else
        // would have the bridge, and the page it replaced would go without a word.
        options.allowNavigation = [devUrl] (const std::string& url) { return cw::sameOrigin (devUrl, url); };

        // On Windows the browser makes itself on the message loop and can still fail there:
        // say so then too, and stop, rather than leave an empty window. Posted: this is called
        // from inside the browser's own callback.
        options.onFailed = [] { cw::post ([] { cw::WebView::reportStartFailure ("CONspire"); cw::stop(); }); };

        webview = std::make_unique<cw::WebView> (options);
        if (! webview->loadedOK() || ! cw::WebView::runtimeAvailable())
        {
            // A window with nothing in it would say nothing, so say why, and stop.
            cw::WebView::reportStartFailure ("CONspire");
            failedToStart = true;
            return;
        }

        // The web view keeps these until it is ready (WebView2 makes itself on the message loop).
        webview->addInitScript (conspire::pageShim (initialisationData(), nativeFunctionName));
        webview->bind (nativeFunctionName, [this] (const cv::Value& args) -> cv::Value
        {
            const auto& a = args.asArray();
            if (a.size() >= 2 && a[0].isString() && a[1].isString())
            {
                if (! pageSpoke)
                {
                    pageSpoke = true;
                    bridge.pageReady();
                    log ("page ready");
                }
                bridge.receive (a[0].asString(), a[1].asString());
            }
            return {};
        });
        webview->navigate (devUrl);

        window->setContent (*webview);
        window->setVisible (true);
    }

    ~App()
    {
        closeDocumentation();
        if (window)
            session->setProgramSetting ("window", boundsValue (window->getBounds()));
        bridge.pageGone();
        webview.reset();
        window.reset();
        session.reset();
    }

    bool failedToStart = false;

private:
    conspire::Bridge bridge;
    std::unique_ptr<conspire::Session> session;
    cw::Timer pollTimer;
    std::unique_ptr<cw::AppWindow> window;
    std::unique_ptr<cw::WebView> webview;
    fs::path webRoot;
    bool pageSpoke = false;
    std::unique_ptr<DocumentationWindow> documentation;

    void openDocumentation (const std::string& doc, const std::string& anchor)
    {
        if (documentation)
        {
            documentation->show (doc, anchor);
            return;
        }
        documentation = std::make_unique<DocumentationWindow> (
            webRoot, boundsFrom (session->programSetting ("documentationWindow"), { 120, 120, 900, 760 }), doc, anchor,
            [this] (std::string d, std::string a)
            {
                // Not from inside the window's own callback: docking destroys that web view.
                cw::post ([this, d, a]
                {
                    closeDocumentation();
                    bridge.emit ("documentationDocked", cv::Value (cv::Object { { "doc", d }, { "anchor", a } }));
                    window->toFront();
                });
            },
            [this] { cw::post ([this] { closeDocumentation(); }); });
    }

    void closeDocumentation()
    {
        if (! documentation)
            return;
        session->setProgramSetting ("documentationWindow", boundsValue (documentation->bounds()));
        documentation.reset();
    }

    static cv::Value initialisationData()
    {
       #if defined(_WIN32)
        const char* platform = "windows";
       #elif defined(__APPLE__)
        const char* platform = "macos";
       #else
        const char* platform = "linux";
       #endif
        return cv::Value (cv::Object { { "platform", platform }, { "program", "CONspire" } });
    }

    std::optional<Resource> fetch (const std::string& requested) { return fetchFrom (webRoot, requested, "index.html"); }
};

} // namespace

int main()
{
    if (! cw::initialise())
    {
        std::fprintf (stderr, "CONspire found no display to show its window on.\n");
        return 1;
    }
    {
        App app;
        if (app.failedToStart)
            return 1;
        cw::run();
    }
    return 0;
}
