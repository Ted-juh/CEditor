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

#include <cstdio>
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

fs::path findWebRoot()
{
    if (auto root = cb::pathFromEnvironment ("CONSPIRE_WEB_ROOT"); ! root.empty())
        return root;

    std::error_code error;
    for (auto folder = cb::programFolder(); ! folder.empty(); folder = folder.parent_path())
    {
        for (auto candidate : { folder / "web" / "dist", folder / "CE" / "web" / "dist" })
            if (fs::is_regular_file (candidate / "index.html", error))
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
            [this] (double factor) { if (webview) webview->setZoom (factor); } });

        window = std::make_unique<choc::ui::DesktopWindow> (choc::ui::Bounds { 60, 60, 1440, 900 });
        window->setWindowTitle ("CONspire");
        window->setResizable (true);
        window->setMinimumSize (900, 600);
        window->windowClosed = [this] { session->requestQuit(); };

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
            view.bind (nativeFunctionName, [this] (const choc::value::ValueView& args) -> choc::value::Value
            {
                if (args.size() >= 2)
                {
                    if (! pageSpoke)
                    {
                        pageSpoke = true;
                        bridge.pageReady();
                    }
                    bridge.receive (args[0].getWithDefault<std::string> ({}), args[1].getWithDefault<std::string> ({}));
                }
                return {};
            });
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
        bridge.pageGone();
        webview.reset();
        window.reset();
        session.reset();
    }

    bool failedToStart = false;

private:
    conspire::Bridge bridge;
    std::unique_ptr<conspire::Session> session;
    std::unique_ptr<choc::ui::DesktopWindow> window;
    std::unique_ptr<choc::ui::WebView> webview;
    fs::path webRoot;
    bool pageSpoke = false;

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

    std::optional<choc::ui::WebView::Options::Resource> fetch (const std::string& requested)
    {
        if (webRoot.empty())
            return choc::ui::WebView::Options::Resource (
                "<!doctype html><meta charset=utf-8><body style='font-family:sans-serif;padding:2em'>"
                "<h2>CONspire could not find its page</h2><p>Build it with <code>npm run build</code> in "
                "<code>CE/web</code>, or set <code>CONSPIRE_WEB_ROOT</code> to a built <code>dist</code> folder.</p>",
                "text/html");

        auto path = requested.empty() || requested == "/" ? std::string ("/index.html") : requested;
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
        return choc::ui::WebView::Options::Resource (std::move (*bytes), mimeTypeForPage (relative));
    }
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
