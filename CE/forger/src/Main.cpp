// Forger: the one-component designer, on choc and our own code (Modus Operandi plan, step 11).
//
// A window and a web view showing Forger's page (CE/web/forger.html, built into CE/web/dist-forger),
// and the events between them over CONspire's bridge (CE/conspire/src/Bridge.h): the component's
// files, the component library folder CONspire reads, the filmstrip's picture, the unsaved-changes
// question and the window's title. The page's side is CE/web/src/Forger/bridge.js.
//
// The page comes from disk: FORGER_WEB_ROOT if set, else the first web/dist-forger folder found
// beside the program or above it (CE/web/dist-forger in a checkout). FORGER_DEV_URL shows a Vite
// dev server instead (http://localhost:5173/forger.html). FORGER_LOG=1 writes what happens to
// stderr; FORGER_DEBUG lets the web view's inspector open. The library folder is CONspire's
// (CONSPIRE_DATA_DIR moves it, as it moves CONspire's).

#include "Bridge.h"
#include "ComponentLibrary.h"
#include "FileAccess.h"
#include "Platform.h"

#include "cb/Files.h"
#include "cv/Json.h"

// The message loop first: on Linux it brings in GTK, which the window needs.
#include "choc/gui/choc_MessageLoop.h"
#include "choc/gui/choc_DesktopWindow.h"
#include "choc/gui/choc_WebView.h"
#include <cv/ChocWebView.h>

#if defined(_WIN32)
 #include <dwmapi.h>
#endif

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>

namespace
{
namespace fs = std::filesystem;
using conspire::FileFilter;

const char* const nativeFunctionName = "forger_native";
constexpr int closeAnswerMilliseconds = 4000;

void log (const std::string& text)
{
    static const bool enabled = std::getenv ("FORGER_LOG") != nullptr;
    if (enabled)
        std::fprintf (stderr, "[Forger] %s\n", text.c_str());
}

std::string text (const cv::Value& payload, const char* key)
{
    auto* v = payload.find (key);
    return v != nullptr && v->isString() ? v->asString() : std::string();
}

std::string mimeType (const fs::path& file)
{
    const auto ext = cb::lowerExtension (file);
    if (ext == "html") return "text/html";
    if (ext == "js" || ext == "mjs") return "text/javascript";
    if (ext == "css") return "text/css";
    if (ext == "json") return "application/json";
    if (ext == "wasm") return "application/wasm";
    if (ext == "svg") return "image/svg+xml";
    if (ext == "png") return "image/png";
    if (ext == "jpg" || ext == "jpeg") return "image/jpeg";
    if (ext == "woff2") return "font/woff2";
    if (ext == "woff") return "font/woff";
    if (ext == "ttf") return "font/ttf";
    if (ext == "otf") return "font/otf";
    if (ext == "gz") return "application/gzip";
    return "application/octet-stream";
}

fs::path findWebRoot()
{
    if (auto root = cb::pathFromEnvironment ("FORGER_WEB_ROOT"); ! root.empty())
        return root;
    std::error_code error;
    for (auto folder = cb::programFolder(); ! folder.empty(); folder = folder.parent_path())
    {
        for (auto candidate : { folder / "Resources" / "web" / "dist-forger", folder / "web" / "dist-forger", folder / "CE" / "web" / "dist-forger" })
            if (fs::is_regular_file (candidate / "forger.html", error))
                return candidate;
        if (folder == folder.parent_path())
            break;
    }
    return {};
}

using Resource = choc::ui::WebView::Options::Resource;

std::optional<Resource> fetchFrom (const fs::path& webRoot, const std::string& requested)
{
    if (webRoot.empty())
        return Resource (
            "<!doctype html><meta charset=utf-8><body style='font-family:sans-serif;padding:2em;background:#1e1e1e;color:#ddd'>"
            "<h2>Forger could not find its page</h2><p>Build it with <code>npm run build:forger</code> in "
            "<code>CE/web</code>, or set <code>FORGER_WEB_ROOT</code> to a built <code>dist-forger</code> folder.</p>",
            "text/html");

    auto path = requested.empty() || requested == "/" ? std::string ("/forger.html") : requested;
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
    return Resource (std::move (*bytes), mimeType (relative));
}

// "Knob" and "Knob.json" both become "Knob.mo-component.json"; "Knob.mo-component.json" stays.
fs::path withComponentSuffix (fs::path file)
{
    const auto name = cb::utf8FromPath (file.filename());
    const std::string suffix = ".mo-component.json";
    auto lower = name;
    for (auto& c : lower)
        c = char (c >= 'A' && c <= 'Z' ? c + 32 : c);
    if (lower.size() >= suffix.size() && lower.compare (lower.size() - suffix.size(), suffix.size(), suffix) == 0)
        return file;
    auto stem = name;
    if (lower.size() > 5 && lower.compare (lower.size() - 5, 5, ".json") == 0)
        stem.resize (stem.size() - 5);
    return file.parent_path() / cb::pathFromUtf8 (stem + suffix);
}

const std::vector<FileFilter> componentFilters { { "Components", { ".mo-component.json", ".json" } } };

class App
{
public:
    App()
        : bridge ([this] (const std::string& script) { if (webview) webview->evaluateJavascript (script); },
                  [] (std::function<void()> work) { choc::messageloop::postMessage (std::move (work)); })
    {
        bridge.log = log;
        webRoot = findWebRoot();
        libraryFolder = conspire::componentLibraryFolder (cb::dataFolder ("CONspire", "CONSPIRE_DATA_DIR"));
        log ("page from " + (webRoot.empty() ? std::string ("nowhere: no dist-forger found") : cb::utf8FromPath (webRoot)));
        log ("component library in " + cb::utf8FromPath (libraryFolder));

        answerThePage();

        window = std::make_unique<choc::ui::DesktopWindow> (choc::ui::Bounds { 60, 40, 1480, 920 });
        window->setWindowTitle ("Forger");
        window->setResizable (true);
        window->setMinimumSize (900, 600);
       #if defined(_WIN32)
        // The close button asks first: on Windows choc reports it and leaves the window open.
        window->windowClosed = [this] { requestClose(); };
        BOOL dark = TRUE;
        DwmSetWindowAttribute (static_cast<HWND> (window->getWindowHandle()), 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof (dark));
       #elif ! defined(__APPLE__)
        // On GTK choc reports only that the window is gone. The close button is held here instead,
        // so the page can ask about unsaved work while the window is still there.
        g_signal_connect (G_OBJECT (window->getWindowHandle()), "delete-event",
                          G_CALLBACK (+[] (GtkWidget*, GdkEvent*, gpointer self) -> gboolean
                          {
                              static_cast<App*> (self)->requestClose();
                              return TRUE;
                          }), this);
        window->windowClosed = [] { choc::messageloop::stop(); };
       #else
        window->windowClosed = [] { choc::messageloop::stop(); };
       #endif

        choc::ui::WebView::Options options;
        options.enableDebugMode = std::getenv ("FORGER_DEBUG") != nullptr;
        options.enableDefaultClipboardKeyShortcutsInSafari = true;
        const auto devUrl = std::getenv ("FORGER_DEV_URL");
        if (devUrl == nullptr || *devUrl == 0)
            options.fetchResource = [this] (const std::string& path) { return fetchFrom (webRoot, path); };

        // Bound once the web view is ready: WebView2 makes itself after the constructor returns.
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
            view.navigate (dev.empty() ? std::string() : dev);
        };

        webview = std::make_unique<choc::ui::WebView> (options);
        if (! webview->loadedOK())
        {
            std::fprintf (stderr, "Forger could not create its web view, so it cannot show its window.\n");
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
    }

    bool failedToStart = false;

private:
    conspire::Bridge bridge;
    conspire::FileAccess access;
    std::unique_ptr<choc::ui::DesktopWindow> window;
    std::unique_ptr<choc::ui::WebView> webview;
    fs::path webRoot, libraryFolder;
    bool pageSpoke = false;
    int closeGeneration = 0;
    bool closing = false;

    void* parent() const { return window ? window->getWindowHandle() : nullptr; }

    static cv::Value initialisationData()
    {
       #if defined(_WIN32)
        const char* platform = "windows";
       #elif defined(__APPLE__)
        const char* platform = "macos";
       #else
        const char* platform = "linux";
       #endif
        return cv::Value (cv::Object { { "platform", platform }, { "program", "Forger" } });
    }

    fs::path chooseOne (const conspire::DialogRequest& request)
    {
        auto chosen = conspire::runFileDialog (parent(), request);
        return chosen.empty() ? fs::path() : chosen.front();
    }

    // Each event is answered after the one that asked has been handled: a dialog runs a loop of
    // its own, and is not to be run from inside the web view's call into the program.
    void later (std::function<void()> work) { choc::messageloop::postMessage (std::move (work)); }

    void answerThePage()
    {
        bridge.on ("openComponent", [this] (const cv::Value&) { later ([this] { openComponent(); }); });
        bridge.on ("saveComponent", [this] (const cv::Value& p) { saveComponent (p); });
        bridge.on ("saveComponentAs", [this] (const cv::Value& p) { later ([this, p] { saveComponentAs (p); }); });
        bridge.on ("saveComponentToLibrary", [this] (const cv::Value& p)
        {
            const auto file = conspire::saveToComponentLibrary (libraryFolder, text (p, "fileName"), text (p, "text"));
            log (file.empty() ? "library save failed" : "saved to the library: " + cb::utf8FromPath (file));
            bridge.emit ("componentLibrarySaved", cv::Value (cv::Object { { "ok", ! file.empty() }, { "filePath", cb::utf8FromPath (file) } }));
        });
        bridge.on ("listComponentLibrary", [this] (const cv::Value&)
        {
            bridge.emit ("componentLibrary", conspire::listComponentLibrary (libraryFolder));
        });
        bridge.on ("savePictureAs", [this] (const cv::Value& p) { later ([this, p] { savePictureAs (p); }); });
        bridge.on ("askDiscard", [this] (const cv::Value& p)
        {
            later ([this, name = text (p, "name")]
            {
                const bool discard = conspire::askYesNo (parent(), "Forger", name + " has unsaved changes.",
                                                         "Discard them", "Keep working");
                bridge.emit ("discardAnswer", cv::Value (cv::Object { { "discard", discard } }));
            });
        });
        bridge.on ("setTitle", [this] (const cv::Value& p)
        {
            if (window)
                window->setWindowTitle (text (p, "title"));
        });
        // The editor's script workspace store reports its open documents; Forger keeps none.
        bridge.on ("updateOpenScriptWorkspaces", [] (const cv::Value&) {});
        bridge.on ("closeAck", [this] (const cv::Value&) { ++closeGeneration; }); // the page is asking: no time limit
        bridge.on ("closeNow", [] (const cv::Value&) { choc::messageloop::stop(); });
    }

    // The window's close button. The page decides (it asks about unsaved work); a page that does
    // not answer within a few seconds is stuck or gone, and the person wants out.
    void requestClose()
    {
        if (! pageSpoke)
        {
            choc::messageloop::stop();
            return;
        }
        const int generation = ++closeGeneration;
        closing = true;
        bridge.emit ("closeRequested", cv::Value (cv::Object {}));
        choc::messageloop::setTimeout (closeAnswerMilliseconds, [this, generation]
        {
            if (closing && generation == closeGeneration)
                choc::messageloop::stop();
        });
    }

    void openComponent()
    {
        auto answer = [this] (bool ok, bool cancelled, const fs::path& file, const std::string& contents)
        {
            bridge.emit ("componentOpened", cv::Value (cv::Object {
                { "ok", ok }, { "cancelled", cancelled }, { "filePath", cb::utf8FromPath (file) }, { "text", contents } }));
        };
        const auto file = chooseOne (conspire::openRequest ("Open Component", componentFilters));
        if (file.empty())
            return answer (false, true, {}, {});
        auto contents = cb::readFile (file);
        if (! contents)
            return answer (false, false, file, {});
        access.grantDocument (file);
        answer (true, false, file, *contents);
    }

    void saveComponent (const cv::Value& payload)
    {
        const auto file = cb::pathFromUtf8 (text (payload, "filePath"));
        // Only a file the person chose or opened here: the page does not get the whole disk.
        const bool ok = file.is_absolute() && access.canWrite (file) && cb::writeFileAtomically (file, text (payload, "text"));
        bridge.emit ("componentSaved", cv::Value (cv::Object { { "ok", ok }, { "filePath", cb::utf8FromPath (file) } }));
    }

    void saveComponentAs (const cv::Value& payload)
    {
        auto file = chooseOne (conspire::saveRequest ("Save Component As", componentFilters, text (payload, "suggestedName")));
        if (file.empty())
        {
            bridge.emit ("componentSaved", cv::Value (cv::Object { { "ok", false }, { "cancelled", true }, { "filePath", "" } }));
            return;
        }
        file = withComponentSuffix (file);
        const bool ok = cb::writeFileAtomically (file, text (payload, "text"));
        if (ok)
            access.grantDocument (file);
        bridge.emit ("componentSaved", cv::Value (cv::Object { { "ok", ok }, { "filePath", cb::utf8FromPath (file) } }));
    }

    void savePictureAs (const cv::Value& payload)
    {
        auto answer = [this] (bool ok, bool cancelled, const fs::path& file)
        {
            bridge.emit ("pictureSaved", cv::Value (cv::Object { { "ok", ok }, { "cancelled", cancelled }, { "filePath", cb::utf8FromPath (file) } }));
        };
        auto data = text (payload, "data");
        if (auto comma = data.find (','); data.rfind ("data:", 0) == 0 && comma != std::string::npos)
            data.erase (0, comma + 1);
        const auto bytes = cb::fromBase64 (data);
        if (! bytes || bytes->empty())
            return answer (false, false, {});
        auto name = text (payload, "suggestedName");
        for (auto& c : name)
            if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
                c = '-';
        auto file = chooseOne (conspire::saveRequest ("Save Filmstrip As", { { "PNG pictures", { ".png" } } },
                                                      name.empty() ? std::string ("Filmstrip.png") : name,
                                                      conspire::StartFolder::pictures));
        if (file.empty())
            return answer (false, true, {});
        if (cb::lowerExtension (file) != "png")
            file += ".png";
        answer (cb::writeFileAtomically (file, *bytes), false, file);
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
