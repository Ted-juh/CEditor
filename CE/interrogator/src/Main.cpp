// Interrogator — makes device profiles. A program of the Modus Operandi plan (step 9), on our
// own code: a window, a web view showing the Device Profile Designer with the MIDI monitor and the
// simulated synth, and CONspire's device service answering it.
//
// The page talks through the same bridge as CONspire's (CE/conspire/src/Bridge.h) and gets the same
// device events (conspire::device::DeviceService), so the Designer does not know which program it
// is in. Profiles are saved in the folder every program shares (cb::profilesFolder()), where
// CONspire and INFOrmant read them.
//
// The page comes from disk: INTERROGATOR_WEB_ROOT if set, else the first web/dist-interrogator
// folder found beside the program or above it (CE/web/dist-interrogator in a checkout, from
// `npm run build:interrogator`). INTERROGATOR_DEV_URL shows a Vite dev server instead.
// INTERROGATOR_LOG=1 writes what happens to stderr.

#include "Bridge.h"
#include "Platform.h"
#include "DeviceService.h"

#include "cb/Environment.h"
#include "cb/Files.h"
#include "ProfileMidi.h"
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

const char* const nativeFunctionName = "interrogator_native";
const char* const homePage = "interrogator.html";

void log (const std::string& text)
{
    static const bool enabled = cb::environment ("INTERROGATOR_LOG").has_value();
    if (enabled)
        std::fprintf (stderr, "[Interrogator] %s\n", text.c_str());
}

std::string mimeType (const fs::path& file)
{
    const auto ext = cb::lowerExtension (file);
    if (ext == "html") return "text/html";
    if (ext == "js" || ext == "mjs") return "text/javascript";
    if (ext == "css") return "text/css";
    if (ext == "json") return "application/json";
    if (ext == "svg") return "image/svg+xml";
    if (ext == "woff2") return "font/woff2";
    if (ext == "woff") return "font/woff";
    if (ext == "ttf") return "font/ttf";
    if (ext == "jpg" || ext == "jpeg") return "image/jpeg";
    if (ext == "wasm") return "application/wasm";
    return ext == "png" ? "image/png" : "application/octet-stream";
}

using Resource = cw::Resource;

// The first folder, from the program's own upwards, that holds `relative` with `marker` in it.
fs::path findUpwards (std::initializer_list<fs::path> relatives, const char* marker)
{
    std::error_code error;
    for (auto folder = cb::programFolder(); ! folder.empty(); folder = folder.parent_path())
    {
        for (auto& relative : relatives)
            if (fs::exists (folder / relative / marker, error))
                return folder / relative;
        if (folder == folder.parent_path())
            break;
    }
    return {};
}

fs::path findWebRoot()
{
    if (auto root = cb::pathFromEnvironment ("INTERROGATOR_WEB_ROOT"); ! root.empty())
        return root;
    return findUpwards ({ "Resources/web/dist-interrogator", "web/dist-interrogator", "CE/web/dist-interrogator" }, homePage);
}

// The profiles that ship with the programs: CE/profiles beside CE/web in a checkout, or "profiles"
// beside the program.
fs::path findBundledProfiles (const fs::path& webRoot)
{
    std::error_code error;
    if (! webRoot.empty() && fs::is_directory (webRoot.parent_path().parent_path() / "profiles" / "test", error))
        return webRoot.parent_path().parent_path() / "profiles";
    return findUpwards ({ "profiles", "CE/profiles" }, "test");
}

void darkTitleBar ([[maybe_unused]] void* windowHandle)
{
   #if defined(_WIN32)
    BOOL dark = TRUE;
    DwmSetWindowAttribute (static_cast<HWND> (windowHandle), 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof (dark));
   #endif
}

class App
{
public:
    App()
        : bridge ([this] (const std::string& script) { if (webview) webview->evaluateJavascript (script); },
                  [] (std::function<void()> work) { cw::post (std::move (work)); })
    {
        bridge.log = log;
        bridge.traceEvents = cb::environment ("INTERROGATOR_TRACE_EVENTS").has_value();
        webRoot = findWebRoot();
        log ("page from " + (webRoot.empty() ? std::string ("nowhere") : cb::utf8FromPath (webRoot)));

        dataFolder = cb::dataFolder ("Interrogator", "INTERROGATOR_DATA_DIR");
        profilesFolder = cb::profilesFolder();
        log ("profiles in " + cb::utf8FromPath (profilesFolder));
        loadSettings();
        startDevices();

        bridge.on ("loadAppSettings", [this] (const cv::Value&)
        {
            auto* stored = settings.find ("appSettings");
            bridge.emit ("appSettingsLoaded", stored != nullptr && stored->isObject() ? *stored : cv::Value (cv::Object {}));
        });
        bridge.on ("updateAppSettings", [this] (const cv::Value& payload)
        {
            settings.set ("appSettings", payload);
            saveSettings();
        });
        bridge.on ("revealProfilesFolder", [this] (const cv::Value&)
        {
            std::error_code ignored;
            fs::create_directories (profilesFolder, ignored);
            conspire::revealInFileManager (profilesFolder);
        });

        window = std::make_unique<cw::AppWindow> (bounds());
        window->setTitle ("Interrogator");
        window->setResizable (true);
        window->setMinimumSize (900, 600);
        window->onCloseRequested = [] { cw::stop(); };
        darkTitleBar (window->nativeHandle());

        cw::WebView::Options options;
        options.developerTools = cb::environment ("INTERROGATOR_DEBUG").has_value();
        const auto devUrl = cb::environment ("INTERROGATOR_DEV_URL").value_or ("");
        if (devUrl.empty())
            options.fetchResource = [this] (const std::string& path) { return fetch (path); };
        // The view shows the program's own page and nothing else: a page from anywhere else
        // would have the bridge, and the page it replaced would go without a word.
        options.allowNavigation = [devUrl] (const std::string& url) { return cw::sameOrigin (devUrl, url); };

        // On Windows the browser makes itself on the message loop and can still fail there:
        // say so then too, and stop, rather than leave an empty window. Posted: this is called
        // from inside the browser's own callback.
        options.onFailed = [] { cw::post ([] { cw::WebView::reportStartFailure ("Interrogator"); cw::stop(); }); };

        webview = std::make_unique<cw::WebView> (options);
        if (! webview->loadedOK() || ! cw::WebView::runtimeAvailable())
        {
            // A window with nothing in it would say nothing, so say why, and stop.
            cw::WebView::reportStartFailure ("Interrogator");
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
        if (window)
        {
            auto b = window->getBounds();
            settings.set ("window", cv::Value (cv::Object { { "x", b.x }, { "y", b.y }, { "width", b.width }, { "height", b.height } }));
            saveSettings();
        }
        bridge.pageGone();
        webview.reset();
        window.reset();
        devices.reset();
        midi.reset();
    }

    bool failedToStart = false;

private:
    conspire::Bridge bridge;
    fs::path webRoot, dataFolder, profilesFolder;
    cv::Object settings;
    bool nativeMidiAvailable = false;
    std::unique_ptr<cm::MidiSystem> midi;
    std::unique_ptr<conspire::device::DeviceService> devices;
    cw::Timer pollTimer;
    std::unique_ptr<cw::AppWindow> window;
    std::unique_ptr<cw::WebView> webview;
    bool pageSpoke = false;

    void startDevices()
    {
        std::string problem;
        midi = interrogator::profileMidi (cm::MidiSystem::native(), problem);
        nativeMidiAvailable = problem.empty();
        if (! nativeMidiAvailable) log ("no MIDI: " + problem);
        devices = std::make_unique<conspire::device::DeviceService> (*midi, [this] (const std::string& name, const cv::Value& value)
                                                                    { bridge.emit (name, value); });
        const auto bundled = findBundledProfiles (webRoot);
        log ("bundled profiles from " + (bundled.empty() ? std::string ("nowhere") : cb::utf8FromPath (bundled)));
        devices->loadProfiles (bundled);
        devices->setUserProfilesFolder (profilesFolder);
        devices->loadProfiles (profilesFolder);

        for (auto& name : conspire::device::DeviceService::events())
            if (name != "importDeviceProfile")
                bridge.on (name, [this, name] (const cv::Value& payload) { devices->handle (name, payload); });

        // Import: a profile from anywhere, chosen in the system's dialog, copied into the shared folder.
        bridge.on ("importDeviceProfile", [this] (const cv::Value& payload)
        {
            auto request = payload.isObject() ? payload : cv::Value (cv::Object {});
            if (request.find ("source") == nullptr)
            {
                auto chosen = conspire::runFileDialog (window ? window->nativeHandle() : nullptr,
                    conspire::openRequest ("Import Device Profile", { { "Device profiles", { ".mo-device.json", ".json" } } }));
                if (chosen.empty())
                    return;
                auto text = cb::readFile (chosen.front());
                if (! text)
                    return;
                request.asObject().set ("source", *text);
            }
            devices->handle ("importDeviceProfile", request);
        });

        pollTimer = cw::Timer (10, [this] { devices->poll(); return true; });
    }

    void loadSettings()
    {
        if (auto text = cb::readFile (dataFolder / "settings.json"))
            try
            {
                auto parsed = cv::parse (*text);
                if (parsed.isObject())
                    settings = parsed.asObject();
            }
            catch (...) {} // a broken settings file starts afresh
    }

    void saveSettings()
    {
        if (! cb::writeFileAtomically (dataFolder / "settings.json", cv::write (cv::Value (settings))))
            log ("could not save settings in " + cb::utf8FromPath (dataFolder));
    }

    cw::Bounds bounds() const
    {
        cw::Bounds fallback { 80, 80, 1400, 880 };
        auto* stored = settings.find ("window");
        if (stored == nullptr || ! stored->isObject())
            return fallback;
        auto get = [&] (const char* key, int otherwise)
        {
            auto* v = stored->find (key);
            return v != nullptr && v->isInt() ? int (v->asInt()) : otherwise;
        };
        cw::Bounds b { get ("x", fallback.x), get ("y", fallback.y), get ("width", fallback.width), get ("height", fallback.height) };
        return b.width >= 600 && b.height >= 400 ? b : fallback;
    }

    cv::Value initialisationData() const
    {
       #if defined(_WIN32)
        const char* platform = "windows";
       #elif defined(__APPLE__)
        const char* platform = "macos";
       #else
        const char* platform = "linux";
       #endif
        return cv::Value (cv::Object { { "platform", platform }, { "program", "Interrogator" },
                                       { "profilesFolder", cb::utf8FromPath (profilesFolder) },
                                       { "midi", nativeMidiAvailable } });
    }

    std::optional<Resource> fetch (const std::string& requested)
    {
        if (webRoot.empty())
            return Resource {
                "<!doctype html><meta charset=utf-8><body style='font-family:sans-serif;padding:2em;background:#1b1d22;color:#ddd'>"
                "<h2>Interrogator could not find its page</h2><p>Build it with <code>npm run build:interrogator</code> in "
                "<code>CE/web</code>, or set <code>INTERROGATOR_WEB_ROOT</code> to a built <code>dist-interrogator</code> folder.</p>",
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
        return Resource { std::move (*bytes), mimeType (*file) };
    }
};

} // namespace

int main()
{
    if (! cw::initialise())
    {
        std::fprintf (stderr, "Interrogator found no display to show its window on.\n");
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
