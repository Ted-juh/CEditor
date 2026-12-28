// CONspire, on choc and our own code: a window, a web view showing CE/web's page, and the events
// between them (Bridge.h). Plan step 10.
//
// The page comes from disk: CONSPIRE_WEB_ROOT if set, else the first web/dist folder found beside
// the program or above it (CE/web/dist in a checkout). CONSPIRE_DEV_URL=http://localhost:5173 shows
// the Vite dev server instead. CONSPIRE_LOG=1 writes what happens to stderr.

#include "Bridge.h"
#include "Platform.h"
#include "Session.h"

#include "cb/Files.h"
#include "cv/Json.h"

// The message loop first: on Linux it brings in GTK, which the window needs.
#include "choc/gui/choc_MessageLoop.h"
#include "choc/gui/choc_DesktopWindow.h"
#include "choc/gui/choc_WebView.h"
#include <cv/ChocWebView.h>

#include <cstdio>

#if defined(_WIN32)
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
    static const bool enabled = std::getenv ("CONSPIRE_LOG") != nullptr;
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

using Resource = choc::ui::WebView::Options::Resource;

std::optional<Resource> fetchFrom (const fs::path& webRoot, const std::string& requested, const char* homePage)
{
    if (webRoot.empty())
        return Resource (
            "<!doctype html><meta charset=utf-8><body style='font-family:sans-serif;padding:2em'>"
            "<h2>CONspire could not find its page</h2><p>Build it with <code>npm run build</code> in "
            "<code>CE/web</code>, or set <code>CONSPIRE_WEB_ROOT</code> to a built <code>dist</code> folder.</p>",
            "text/html");

    auto path = requested.empty() || requested == "/" ? std::string ("/") + homePage : requested;
    if (auto query = path.find_first_of ("?#"); query != std::string::npos)
        path.resize (query);

    auto relative = cb::pathFromUtf8 (path.substr (1)).lexically_normal();
    if (relative.empty() || *relative.begin() == "..")
        return {};

    auto bytes = cb::readFile (webRoot / relative);
    if (! bytes)
    {
        log ("not found: " + path);
        return {};
    }
    return Resource (std::move (*bytes), mimeTypeForPage (relative));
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

cv::Value boundsValue (choc::ui::Bounds b)
{
    return cv::Value (cv::Object { { "x", b.x }, { "y", b.y }, { "width", b.width }, { "height", b.height } });
}

choc::ui::Bounds boundsFrom (const cv::Value* stored, choc::ui::Bounds fallback)
{
    if (stored == nullptr || ! stored->isObject())
        return fallback;
    auto get = [&] (const char* key, int otherwise)
    {
        auto* v = stored->find (key);
        return v != nullptr && v->isInt() ? int (v->asInt()) : otherwise;
    };
    choc::ui::Bounds b { get ("x", fallback.x), get ("y", fallback.y), get ("width", fallback.width), get ("height", fallback.height) };
    return b.width >= 400 && b.height >= 300 ? b : fallback;
}

// The manual's own window: a second window and web view on the same page files, showing help.html.
// It shares nothing with the editor's page but the program: its own bridge, for its two events.
class DocumentationWindow
{
public:
    DocumentationWindow (const fs::path& root, choc::ui::Bounds bounds, std::string doc, std::string anchor,
                         std::function<void (std::string, std::string)> dockRequested, std::function<void()> closed)
        : webRoot (root),
          bridge ([this] (const std::string& script) { if (webview) webview->evaluateJavascript (script); },
                  [] (std::function<void()> work) { choc::messageloop::postMessage (std::move (work)); })
    {
        bridge.log = log;
        bridge.on ("dockDocumentation", [dock = std::move (dockRequested)] (const cv::Value& p)
        {
            auto text = [&] (const char* k) { auto* v = p.find (k); return v && v->isString() ? v->asString() : std::string(); };
            dock (text ("doc"), text ("anchor"));
        });

        window = std::make_unique<choc::ui::DesktopWindow> (bounds);
        window->setWindowTitle ("CONspire Manual");
        window->setResizable (true);
        window->setMinimumSize (480, 360);
        window->windowClosed = std::move (closed);
        darkTitleBar (window->getWindowHandle());

        choc::ui::WebView::Options options;
        options.enableDebugMode = std::getenv ("CONSPIRE_DEBUG") != nullptr;
        options.fetchResource = [this] (const std::string& path) { return fetchFrom (webRoot, path, "help.html"); };
        std::string query;
        if (! doc.empty()) query += "doc=" + percentEncode (doc);
        if (! anchor.empty()) query += (query.empty() ? "" : "&") + std::string ("anchor=") + percentEncode (anchor);
        options.webviewIsReady = [this, query] (choc::ui::WebView& view)
        {
            // The page reads its document from its address; it is served at "/", so the address it
            // reads is set before any of its scripts run.
            view.addInitScript (conspire::pageShim (cv::Value (cv::Object {}), "conspire_help_native")
                                + "history.replaceState(null,'','/help.html" + (query.empty() ? "" : "?" + query) + "');");
            view.bind ("conspire_help_native", cv::webViewCallback ([this] (const cv::Array& args) -> cv::Value
            {
                if (args.size() >= 2)
                {
                    if (! spoke) { spoke = true; bridge.pageReady(); }
                    bridge.receive (args[0].isString() ? args[0].asString() : std::string(),
                                    args[1].isString() ? args[1].asString() : std::string());
                }
                return {};
            }));
            view.navigate ({});
        };
        webview = std::make_unique<choc::ui::WebView> (options);
        if (webview->loadedOK())
        {
            window->setContent (webview->getViewHandle());
            window->setVisible (true);
        }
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

    choc::ui::Bounds bounds() { return window->getBounds(); }

private:
    fs::path webRoot;
    conspire::Bridge bridge;
    std::unique_ptr<choc::ui::DesktopWindow> window;
    std::unique_ptr<choc::ui::WebView> webview;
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
                  [] (std::function<void()> work) { choc::messageloop::postMessage (std::move (work)); })
    {
        bridge.log = log;
        bridge.traceEvents = std::getenv ("CONSPIRE_TRACE_EVENTS") != nullptr;
        webRoot = findWebRoot();
        log ("page from " + (webRoot.empty() ? std::string ("nowhere: no web/dist found") : cb::utf8FromPath (webRoot)));

        const auto data = cb::dataFolder ("CONspire", "CONSPIRE_DATA_DIR");
        log ("data in " + cb::utf8FromPath (data));
        session = std::make_unique<conspire::Session> (bridge, data, conspire::Session::Host {
            [] { choc::messageloop::stop(); },
            [] (int ms, std::function<void()> work)
            {
                choc::messageloop::setTimeout (ms, [work = std::move (work)] { work(); });
            },
            [this] (const conspire::DialogRequest& request)
            {
                return conspire::runFileDialog (window ? window->getWindowHandle() : nullptr, request);
            },
            [] (const fs::path& file) { conspire::revealInFileManager (file); },
            [this] (double factor) { if (webview) webview->setZoom (factor); },
            [this] (const std::string& title, const std::string& question, const std::string& yes, const std::string& no,
                     std::function<void (bool)> answer)
            {
                // Asked after the page's event has been handled, not inside it.
                choc::messageloop::postMessage ([this, title, question, yes, no, answer = std::move (answer)]
                {
                    answer (conspire::askYesNo (window ? window->getWindowHandle() : nullptr, title, question, yes, no));
                });
            },
            [] (std::function<void()> work) { choc::messageloop::postMessage (std::move (work)); },
            cm::MidiSystem::libremidi(),
            findProfiles (webRoot),
            cb::profilesFolder() });
        pollTimer = choc::messageloop::Timer (10, [this] { session->poll(); return true; });

        window = std::make_unique<choc::ui::DesktopWindow> (boundsFrom (session->programSetting ("window"), { 60, 60, 1440, 900 }));
        window->setWindowTitle ("CONspire");
        window->setResizable (true);
        window->setMinimumSize (900, 600);
        window->windowClosed = [this] { session->requestQuit(); };
        darkTitleBar (window->getWindowHandle());

        bridge.on ("openDocumentationWindow", [this] (const cv::Value& p)
        {
            auto text = [&] (const char* k) { auto* v = p.find (k); return v && v->isString() ? v->asString() : std::string(); };
            openDocumentation (text ("doc"), text ("anchor"));
        });

        choc::ui::WebView::Options options;
        options.enableDebugMode = std::getenv ("CONSPIRE_DEBUG") != nullptr;
        options.enableDefaultClipboardKeyShortcutsInSafari = true;
        const auto devUrl = std::getenv ("CONSPIRE_DEV_URL");
        if (devUrl == nullptr || *devUrl == 0)
            options.fetchResource = [this] (const std::string& path) { return fetch (path); };

        // Bind only once the web view is ready: WebView2 makes itself after the constructor returns,
        // and a bind before then does nothing (found in INFOrmant on Windows, 2026-12-27).
        options.webviewIsReady = [this, dev = std::string (devUrl ? devUrl : "")] (choc::ui::WebView& view)
        {
            view.addInitScript (conspire::pageShim (initialisationData(), nativeFunctionName));
            view.bind (nativeFunctionName, cv::webViewCallback ([this] (const cv::Array& args) -> cv::Value
            {
                if (args.size() >= 2)
                {
                    if (! pageSpoke)
                    {
                        pageSpoke = true;
                        bridge.pageReady();
                        log ("page ready");
                    }
                    bridge.receive (args[0].isString() ? args[0].asString() : std::string(),
                                    args[1].isString() ? args[1].asString() : std::string());
                }
                return {};
            }));
            if (! dev.empty())
                view.navigate (dev);
            else
                view.navigate ({}); // reload the home page, now with the shim and the binding in place
        };

        webview = std::make_unique<choc::ui::WebView> (options);
        if (! webview->loadedOK())
        {
            std::fprintf (stderr, "CONspire could not create its web view, so it cannot show its window.\n");
            failedToStart = true;
            return;
        }

        window->setContent (webview->getViewHandle());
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
    choc::messageloop::Timer pollTimer;
    std::unique_ptr<choc::ui::DesktopWindow> window;
    std::unique_ptr<choc::ui::WebView> webview;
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
                choc::messageloop::postMessage ([this, d, a]
                {
                    closeDocumentation();
                    bridge.emit ("documentationDocked", cv::Value (cv::Object { { "doc", d }, { "anchor", a } }));
                    window->toFront();
                });
            },
            [this] { choc::messageloop::postMessage ([this] { closeDocumentation(); }); });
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
    choc::ui::setWindowsDPIAwareness();
    choc::messageloop::initialise();
    {
        App app;
        if (app.failedToStart)
            return 1;
        choc::messageloop::run();
    }
    return 0;
}
