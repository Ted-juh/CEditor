// Forger: the one-component designer, on our own code (Modus Operandi plan, step 11).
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

#include "cb/Environment.h"
#include "cb/Files.h"
#include "cv/Json.h"

#include "cw/MessageLoop.h"
#include "cw/WebView.h"
#include "cw/AppWindow.h"
#include "cw/PagePath.h"

#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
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
    static const bool enabled = cb::environment ("FORGER_LOG").has_value();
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

using Resource = cw::Resource;

std::optional<Resource> fetchFrom (const fs::path& webRoot, const std::string& requested)
{
    if (webRoot.empty())
        return Resource {
            "<!doctype html><meta charset=utf-8><body style='font-family:sans-serif;padding:2em;background:#1e1e1e;color:#ddd'>"
            "<h2>Forger could not find its page</h2><p>Build it with <code>npm run build:forger</code> in "
            "<code>CE/web</code>, or set <code>FORGER_WEB_ROOT</code> to a built <code>dist-forger</code> folder.</p>",
            "text/html" };

    auto path = requested.empty() || requested == "/" ? std::string ("/forger.html") : requested;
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
    return Resource { std::move (*bytes), mimeType (*file) };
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
                  [] (std::function<void()> work) { cw::post (std::move (work)); })
    {
        bridge.log = log;
        webRoot = findWebRoot();
        libraryFolder = conspire::componentLibraryFolder (cb::dataFolder ("CONspire", "CONSPIRE_DATA_DIR"));
        log ("page from " + (webRoot.empty() ? std::string ("nowhere: no dist-forger found") : cb::utf8FromPath (webRoot)));
        log ("component library in " + cb::utf8FromPath (libraryFolder));

        answerThePage();

        window = std::make_unique<cw::AppWindow> (cw::Bounds { 60, 40, 1480, 920 });
        window->setTitle ("Forger");
        window->setResizable (true);
        window->setMinimumSize (900, 600);
        // The close button asks first: the window stays open while the page decides.
        window->onCloseRequested = [this] { requestClose(); };
       #if defined(_WIN32)
        BOOL dark = TRUE;
        DwmSetWindowAttribute (static_cast<HWND> (window->nativeHandle()), 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof (dark));
       #endif

        cw::WebView::Options options;
        options.developerTools = cb::environment ("FORGER_DEBUG").has_value();
        const auto devUrl = cb::environment ("FORGER_DEV_URL").value_or ("");
        if (devUrl.empty())
            options.fetchResource = [this] (const std::string& path) { return fetchFrom (webRoot, path); };
        // The view shows the program's own page and nothing else: a page from anywhere else
        // would have the bridge, and the page it replaced would go without a word.
        options.allowNavigation = [devUrl] (const std::string& url) { return cw::sameOrigin (devUrl, url); };

        // On Windows the browser makes itself on the message loop and can still fail there:
        // say so then too, and stop, rather than leave an empty window. Posted: this is called
        // from inside the browser's own callback.
        options.onFailed = [] { cw::post ([] { cw::WebView::reportStartFailure ("Forger"); cw::stop(); }); };

        webview = std::make_unique<cw::WebView> (options);
        if (! webview->loadedOK() || ! cw::WebView::runtimeAvailable())
        {
            // A window with nothing in it would say nothing, so say why, and stop.
            cw::WebView::reportStartFailure ("Forger");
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
        bridge.pageGone();
        webview.reset();
        window.reset();
    }

    bool failedToStart = false;

private:
    conspire::Bridge bridge;
    conspire::FileAccess access;
    std::unique_ptr<cw::AppWindow> window;
    std::unique_ptr<cw::WebView> webview;
    fs::path webRoot, libraryFolder;
    bool pageSpoke = false;
    int closeGeneration = 0;
    bool closing = false;

    void* parent() const { return window ? window->nativeHandle() : nullptr; }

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
    void later (std::function<void()> work) { cw::post (std::move (work)); }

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
                window->setTitle (text (p, "title"));
        });
        // The editor's script workspace store reports its open documents; Forger keeps none.
        bridge.on ("updateOpenScriptWorkspaces", [] (const cv::Value&) {});
        bridge.on ("closeAck", [this] (const cv::Value&) { ++closeGeneration; }); // the page is asking: no time limit
        bridge.on ("closeNow", [] (const cv::Value&) { cw::stop(); });
    }

    // The window's close button. The page decides (it asks about unsaved work); a page that does
    // not answer within a few seconds is stuck or gone, and the person wants out.
    void requestClose()
    {
        if (! pageSpoke)
        {
            cw::stop();
            return;
        }
        const int generation = ++closeGeneration;
        closing = true;
        bridge.emit ("closeRequested", cv::Value (cv::Object {}));
        cw::after (closeAnswerMilliseconds, [this, generation]
        {
            if (! closing || generation != closeGeneration)
                return;
            // No answer. The page may be gone, or only busy, and closing now would lose the
            // component's changes without a word: the person decides.
            const bool quit = conspire::askYesNo (parent(), "Forger", "The window is not answering. Quit anyway? "
                                                  "Changes that are not saved would be lost.", "Quit", "Keep waiting");
            if (! closing || generation != closeGeneration)
                return;   // the page answered while the question was open
            if (quit)
                cw::stop();
            else
                closing = false;   // the close button asks afresh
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
    if (! cw::initialise())
    {
        std::fprintf (stderr, "Forger found no display to show its window on.\n");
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
