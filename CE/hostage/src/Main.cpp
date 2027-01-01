// HoSTage, on our own code: a window, a web view showing host.html, and the service behind
// it (HostService.h), with the page's commands in and its events out through the Bridge CONspire
// uses. Plan step 13. Ported from the old HostRuntimeMain.cpp and HostRuntimeShell.cpp.
//
// The page comes from disk: HOSTAGE_WEB_ROOT if set, else the first web/dist folder (holding
// host.html) found beside the program or above it. HOSTAGE_DEV_URL shows the Vite dev server instead.
// HOSTAGE_LOG=1 writes what happens to stderr and to hostage.log in HoSTage's data folder.

#include <cb/Environment.h>
#include "HostRuntime.h"
#include "Ctrl49EmbeddedAssets.h"
#include "Ctrl49Endpoints.h"
#include "DawLink.h"
#include "EditorWindows.h"
#include "EditorDock.h"
#include "IsolatedPluginProxy.h"
#include <cp/PerformanceEngine.h>
#include <cr/RackHost.h>
#include "ListenDevice.h"
#include <cp/LinkSession.h>

#include "Bridge.h"     // CE/conspire/src: the page bridge both programs use
#include "Platform.h"   // CE/conspire/src: file dialogs and questions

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
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

#ifndef HOSTAGE_PRODUCT_NAME
 #define HOSTAGE_PRODUCT_NAME "HoSTage"
#endif

namespace
{
namespace fs = std::filesystem;
namespace surface = conspire::ctrl49;
using namespace conspire::host;

const char* const nativeFunctionName = "conspire_native";

// A quit asked by signal (SIGTERM from a logout, a service manager or `kill`; SIGINT; SIGHUP).
// The handler only notes it; the main loop's tick does the quit, saving the rack as it is.
// The signal can land on any thread, so the note is an atomic, and one that never takes a lock.
std::atomic<int> quitSignal { 0 };
static_assert (std::atomic<int>::is_always_lock_free);

#if ! defined (_WIN32)
extern "C" void noteQuitSignal (int signalNumber)
{
    quitSignal.store (signalNumber, std::memory_order_relaxed);
}

void catchQuitSignals()
{
    struct sigaction action {};
    action.sa_handler = noteQuitSignal;
    sigemptyset (&action.sa_mask);
    for (int signalNumber : { SIGTERM, SIGINT, SIGHUP })
        sigaction (signalNumber, &action, nullptr);
}
#else
void catchQuitSignals() {}
#endif

// The log goes to stderr and, once the data folder is known, to hostage.log there: on Windows
// HoSTage is a GUI program, and its stderr reaches nothing. The lines before the file opens are
// kept and written first. Each line is flushed, so a crash loses none. Any thread.
struct LogFile
{
    std::mutex lock;
    std::ofstream file;
    std::vector<std::string> early;
    bool opened = false;
};

LogFile& logFile()
{
    static LogFile instance;
    return instance;
}

bool loggingEnabled()
{
    static const bool enabled = cb::environment ("HOSTAGE_LOG").has_value();
    return enabled;
}

void log (const std::string& text)
{
    if (! loggingEnabled())
        return;
    std::fprintf (stderr, "[HoSTage] %s\n", text.c_str());
    std::fflush (stderr);
    auto& f = logFile();
    std::lock_guard<std::mutex> l (f.lock);
    if (! f.opened)
        f.early.push_back (text);
    else if (f.file.is_open())
        f.file << text << std::endl;
}

void openLogFile (const fs::path& folder)
{
    if (! loggingEnabled())
        return;
    auto& f = logFile();
    {
        std::lock_guard<std::mutex> l (f.lock);
        if (f.opened)
            return;
        f.opened = true;
        std::error_code error;
        fs::create_directories (folder, error);
        f.file.open (folder / "hostage.log", std::ios::out | std::ios::trunc);
        for (const auto& line : f.early)
            if (f.file.is_open())
                f.file << line << std::endl;
        f.early.clear();
    }
    log (logFile().file.is_open() ? "log in " + cb::utf8FromPath (folder / "hostage.log")
                                  : "could not write " + cb::utf8FromPath (folder / "hostage.log"));
}

std::string mimeTypeForPage (const fs::path& file)
{
    const auto ext = cb::lowerExtension (file);
    if (ext == "html") return "text/html";
    if (ext == "js" || ext == "mjs") return "text/javascript";
    if (ext == "css") return "text/css";
    if (ext == "json") return "application/json";
    if (ext == "wasm") return "application/wasm";
    if (ext == "svg") return "image/svg+xml";
    if (ext == "png") return "image/png";
    if (ext == "woff2") return "font/woff2";
    if (ext == "jpg" || ext == "jpeg") return "image/jpeg";
    if (ext == "gif") return "image/gif";
    if (ext == "ttf") return "font/ttf";
    if (ext == "txt" || ext == "md") return "text/plain; charset=utf-8";
    return "application/octet-stream";
}

using Resource = cw::Resource;

fs::path findWebRoot()
{
    if (auto root = cb::pathFromEnvironment ("HOSTAGE_WEB_ROOT"); ! root.empty())
        return root;
    std::error_code error;
    for (auto folder = cb::programFolder(); ! folder.empty(); folder = folder.parent_path())
    {
        for (auto candidate : { folder / "Resources" / "web" / "dist", folder / "web" / "dist", folder / "CE" / "web" / "dist" })
            if (fs::is_regular_file (candidate / "host.html", error))
                return candidate;
        if (folder == folder.parent_path())
            break;
    }
    return {};
}

std::optional<Resource> fetchFrom (const fs::path& webRoot, const std::string& requested)
{
    if (webRoot.empty())
        return Resource { "<!doctype html><meta charset=utf-8><body style='font-family:sans-serif;padding:2em'>"
                          "<h2>HoSTage could not find its page</h2><p>Build it with <code>npm run build</code> in "
                          "<code>CE/web</code>, or set <code>HOSTAGE_WEB_ROOT</code> to a built <code>dist</code> folder.</p>",
                          "text/html" };
    auto path = requested.empty() || requested == "/" ? std::string ("/host.html") : requested;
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

void darkTitleBar ([[maybe_unused]] void* windowHandle)
{
   #if defined(_WIN32)
    BOOL dark = TRUE;
    DwmSetWindowAttribute (static_cast<HWND> (windowHandle), 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof (dark));
   #endif
}

cw::Bounds boundsFrom (const std::optional<std::string>& text, cw::Bounds fallback)
{
    if (! text) return fallback;
    try
    {
        const auto v = cv::parse (*text);
        auto get = [&] (const char* key, int otherwise)
        {
            auto* f = v.find (key);
            return f != nullptr && f->isInt() ? int (f->asInt()) : otherwise;
        };
        cw::Bounds b { get ("x", fallback.x), get ("y", fallback.y), get ("width", fallback.width), get ("height", fallback.height) };
        return b.width >= 400 && b.height >= 300 ? b : fallback;
    }
    catch (...) { return fallback; }
}

std::string boundsText (cw::Bounds b)
{
    return cv::write (cv::Value (cv::Object { { "x", b.x }, { "y", b.y }, { "width", b.width }, { "height", b.height } }));
}

// The chooser's text filter ("*.png;*.jpg") as the dialog's suffix list.
std::vector<conspire::FileFilter> filtersFrom (const std::string& pattern)
{
    conspire::FileFilter f { "Files", {} };
    std::string current;
    auto flush = [&]
    {
        auto s = conspire::txt::trim (current);
        if (s.rfind ("*", 0) == 0) s = s.substr (1);
        if (! s.empty() && s != ".*") f.suffixes.push_back (s);
        current.clear();
    };
    for (char c : pattern)
        if (c == ';' || c == ',') flush(); else current += c;
    flush();
    if (f.suffixes.empty()) return {};
    return { f };
}

class App
{
public:
    /** `dawToServe`: this is HoSTage as a plug-in in a DAW (DawLink.h). The DAW has the sound card,
        the project and the clock, and the window goes inside the DAW's when it asks for one. */
    explicit App (const DawArguments* dawToServe)
        : bridge ([this] (const std::string& script) { if (webview) webview->evaluateJavascript (script); },
                  [] (std::function<void()> work) { cw::post (std::move (work)); })
    {
        bridge.log = log;
        bridge.traceEvents = cb::environment ("HOSTAGE_TRACE_EVENTS").has_value();
        if (dawToServe != nullptr)
        {
            daw = std::make_unique<DawLink> (*dawToServe, DawLink::Window {
                [this] (std::int64_t parent, int width, int height) { return showInDaw (parent, width, height); },
                [this] { hideFromDaw(); },
                [this] (int width, int height) { if (window) window->resizeEmbedded (width, height); },
                [] { cw::stop(); } });
            std::string error;
            if (! daw->open (error))
            {
                log ("no DAW to serve: " + error);
                failedToStart = true;
                return;
            }
        }
        webRoot = findWebRoot();
        log ("page from " + (webRoot.empty() ? std::string ("nowhere: no web/dist with host.html found") : cb::utf8FromPath (webRoot)));

        InstrumentHostService::Options options;
        const auto manifest = configureForThisProgram (options);
        productName = manifest.productName.empty() ? std::string (HOSTAGE_PRODUCT_NAME) : manifest.productName;
        openLogFile (options.dataDirectory);
        log ("data in " + cb::utf8FromPath (options.dataDirectory));
        keyboardViewFile = options.dataDirectory / "keyboard-view.json";
        windowStateFile = options.dataDirectory / "window-state.json";
       #if defined (HOSTAGE_PIPEWIRE_LISTEN)
        options.listenDevice = makePipeWireListen();
       #endif
        if (daw == nullptr)
            options.joinLink = conspire::perf::joinTempoSync;   // in a DAW, the DAW's clock is the clock
        if (isCreator (manifest, false))
        {
            // HoSTage itself, the one that is sold (docs/selling.md). Neither line ever changes:
            // every key sold for HoSTage is made for this id and checked against this public key.
            // A product somebody builds with HoSTage keeps the key of its own Host Project.
            options.licenceProductId = "64894485-CA3B-4F0A-9A4B-7325FACD83C6";
            options.licencePublicKey = "ED1.TMRG9Z1Thoz44lCoJGCgJ6m7yetLA1M8knragtFlKmI";
        }
        options.confirmRackChangesOnClose = daw == nullptr;

        options.askCueNetwork = [this] (const std::string& question, std::function<void (bool)> answer)
        {
            ask ("Allow OSC output?", question, "Allow", "Don't allow", std::move (answer));
        };
        options.askLinkNetwork = [this] (std::function<void (bool)> answer)
        {
            ask ("Allow tempo sync?",
                 "HoSTage will find music apps on your local network that sync tempo (Ableton Live and others) and share tempo and beat with them. Remember this permission on this computer.",
                 "Allow", "Don't allow", std::move (answer));
        };
        options.workerExecutable = findHostScannerWorker ({ options.dataDirectory });
        options.factoryPerformanceFile = findFactoryPerformance();

        options.emit = [this] (const std::string& eventName, const cv::Value& payload)
        {
            // May fire from the scan thread: the bridge sends from the main thread.
            bridge.emit (eventName, payload);
        };
        options.post = [] (std::function<void()> work) { cw::post (std::move (work)); };
        options.postAfter = [] (int ms, std::function<void()> work)
        {
            cw::after (ms, [work = std::move (work)] { work(); });
        };
        // The auditioner's rule: destroying a plug-in and writing to the library happen on the
        // main thread, never on its own.
        options.onControlThread = [] (std::function<void()> work) { cw::post (std::move (work)); };

        options.pickDirectory = [this] (std::function<void (const std::string&)> done)
        {
            done (pick (conspire::folderRequest ("Add VST3 Scan Folder")));
        };
        options.pickImage = [this] (std::function<void (const std::string&)> done)
        {
            done (pick (conspire::openRequest ("Choose a picture for this plug-in",
                                               { { "Pictures", { ".png", ".jpg", ".jpeg", ".gif" } } })));
        };
        options.pickDocumentFile = [this] (bool saving, const std::string& title, const std::string& filter,
                                           const std::string& suggestedName, std::function<void (const std::string&)> done)
        {
            conspire::DialogRequest request;
            request.save = saving;
            request.title = title;
            request.filters = filtersFrom (filter);
            request.suggestedName = suggestedName;
            done (pick (request));
        };
        options.pickFolder = [this] (const std::string& title, std::function<void (const std::string&)> done)
        {
            done (pick (conspire::folderRequest (title)));
        };

        // Third-party plug-ins load only in the disposable live worker (HoSTagePluginWorker); the
        // proxy plays them in this process's rack. Its replies come back on the main thread.
        const auto liveWorker = findHostLiveWorker ({ options.dataDirectory });
        options.livePluginIsolationAvailable = fileExists (liveWorker);
        IsolatedPluginProxy::setMessageThread (std::this_thread::get_id());
        options.instantiate = [this, liveWorker, staging = options.dataDirectory / "worker-staging", post = options.post, postAfter = options.postAfter]
            (const std::string& descriptionXml, double sampleRate, int blockSize, InstrumentHostService::InstantiateCallback done)
        {
            // Each plug-in follows the rack's transport: its tempo, meter, position and play state
            // go to the worker with every block, where the plug-in's format reads them (VST3's
            // process context, CLAP's transport event, LV2's time:Position). The rack and its
            // engine live as long as the service, and every plug-in in the rack dies before it.
            auto withClock = [this, done = std::move (done)] (std::unique_ptr<cr::Processor> processor, const std::string& error)
            {
                if (auto* proxy = dynamic_cast<IsolatedPluginProxy*> (processor.get()); proxy != nullptr && service != nullptr)
                {
                    const auto* transport = &service->getRackHost().getEngine().getTransport();
                    proxy->setTransportSource ([transport]
                    {
                        using Bridge = conspire::host::plugin_worker::PluginWorkerBlockBridge;
                        namespace dp = conspire::host::plugin_worker;
                        Bridge::TransportState state;
                        state.bpm = transport->getTempo();
                        state.ppqPosition = transport->getPositionPpq();
                        state.timeSigNumerator = (std::uint16_t) transport->getTimeSignatureNumerator();
                        state.timeSigDenominator = (std::uint16_t) transport->getTimeSignatureDenominator();
                        state.flags = dp::transportPpqValid | dp::transportBpmValid | dp::transportTimeSignatureValid
                                    | (transport->isPlaying() ? dp::transportPlaying : 0u);
                        return state;
                    });
                }
                done (std::move (processor), error);
            };
            IsolatedPluginProxy::launchAsync (liveWorker, staging, descriptionXml, sampleRate, blockSize, std::move (withClock), post, postAfter);
        };
        options.applyVstPreset = [] (cr::Processor& processor, const fs::path& presetFile)
        {
            auto* isolated = dynamic_cast<IsolatedPluginProxy*> (&processor);
            return isolated != nullptr && isolated->applyVstPreset (presetFile);
        };
        // This program is the Performance Runtime: it owns the sound device and the rack it was left
        // with. In a DAW both are the DAW's: the rack is saved in the project.
        options.enableAudio = daw == nullptr;
        options.persistSession = daw == nullptr;

        // A plug-in's own editor, in a window of ours with the worker's editor inside it, or
        // docked in the main window (EditorDock, below; a window of its own where there is no
        // dock). A window the user closes asks the service, which closes it through these same hooks.
        floatingEditors.onOpenError = [this] (const std::string& message)
        {
            cv::Object error;
            error.set ("message", message);
            bridge.emit ("instrumentHostError", cv::Value (std::move (error)));
        };
        options.editorWindows = floatingEditors.windowHooks();
        // In a DAW there is no pane until its window is open (showInDaw).
        if (daw == nullptr)
            options.editorPane = dockedEditors.paneHooks();

        surface::Ctrl49SurfaceBroker::Options frontPanel;
        frontPanel.emit = options.emit;
        frontPanel.discover = [trace = options.dataDirectory / "ctrl49-trace.log"]
        {
            return surface::discoverCtrl49Endpoints (trace);
        };
        using namespace surface::assets;
        frontPanel.pageLua.assign (kHostagePageLua, kHostagePageLua + kHostagePageLuaSize);
        frontPanel.playIntro = true;
        frontPanel.pngAssets = {
            { 0x0200, surface::Bytes (kKnobStripPng, kKnobStripPng + kKnobStripPngSize) },
            { 0x0220, surface::Bytes (kLiveKnobsPng, kLiveKnobsPng + kLiveKnobsPngSize) },
            { 0x0240, surface::Bytes (kLiveNeonPng, kLiveNeonPng + kLiveNeonPngSize) },
            { 0x0210, surface::Bytes (kHostageLogoPng, kHostageLogoPng + kHostageLogoPngSize) }
        };
        service = std::make_unique<InstrumentHostService> (std::move (options));
        // The CTRL49 belongs to the HoSTage that is played by itself, not to a track in a DAW.
        if (daw == nullptr)
            surfaceBroker = std::make_unique<surface::Ctrl49SurfaceBroker> (*service, std::move (frontPanel));
        else
            service->getEngine().getTransport().setHostSyncEnabled (true);

        bridge.on ("instrumentHost", [this] (const cv::Value& payload) { if (service) service->handleCommand (payload); });
        bridge.on ("hostDockMetrics", [this] (const cv::Value& metrics)
        {
            if (auto* top = metrics.find ("topFraction"); dock != nullptr && top != nullptr && top->isNumber())
                dock->setTopFraction (top->asNumber());
        });
        bridge.on ("hostDockVisibility", [this] (const cv::Value& visible)
        {
            if (dock != nullptr && visible.isBool())
                dock->setHiddenByPage (! visible.asBool());
        });
        bridge.on ("hostDockHoverFlyOut", [this] (const cv::Value& on)
        {
            if (dock != nullptr && on.isBool())
                dock->setHoverFlyOut (on.asBool());
        });
        bridge.on ("saveHostKeyboardView", [this] (const cv::Value& view)
        {
            cb::writeFileAtomically (keyboardViewFile, cv::write (view));
        });

        // 30 Hz, as before: parameter changes go to the page in batches.
        tick = cw::Timer (33, [this]
        {
            if (quitSignal.load (std::memory_order_relaxed) != 0)
            {
                quitForSignal();
                return false;
            }
            if (service) service->drainParameterEvents();
            if (daw) daw->tick();
            // The broker also draws the on-screen controls without a keyboard.
            // Wait for the page to listen before sending the first unchanged screen.
            if (pageSpoke && surfaceBroker) surfaceBroker->tick();
            return true;
        });

        if (daw != nullptr)
            daw->start (*service);   // the window is made when the DAW first opens it
        else
            makeWindow();
    }

    void makeWindow()
    {
        if (daw != nullptr)
            window = std::make_unique<cw::AppWindow> (cw::Bounds { 0, 0, daw::defaultWidth, daw::defaultHeight }, cw::AppWindow::ForAnotherWindow {});
        else
        {
            window = std::make_unique<cw::AppWindow> (boundsFrom (cb::readFile (windowStateFile), { 80, 80, 1100, 700 }));
            window->setTitle (productName);
            window->setResizable (true);
            window->setMinimumSize (800, 500);
            window->onCloseRequested = [this] { requestClose(); };
            // Windows ends the program right after this, so the save cannot wait for the next tick.
            window->onSessionEnding = [this] { saveBeforeQuit ("the Windows session is ending"); };
            darkTitleBar (window->nativeHandle());
        }

        cw::WebView::Options webOptions;
        webOptions.developerTools = cb::environment ("HOSTAGE_DEBUG").has_value();
        // The dock's own dark (EditorDock), not the browser's white, wherever the page has not
        // drawn yet: a strip of the page that a docked editor flying back in has just uncovered
        // flashed white on Windows.
        webOptions.defaultBackground = 0x18181bu;
        const auto devUrl = cb::environment ("HOSTAGE_DEV_URL");
        if (! devUrl || devUrl->empty())
            webOptions.fetchResource = [this] (const std::string& path) { return fetchFrom (webRoot, path); };
        // The view shows HoSTage's own page and nothing else: a page from anywhere else would
        // have the bridge. With a dev server, that server's pages too.
        webOptions.allowNavigation = [devUrl] (const std::string& url) { return devUrl && cw::sameOrigin (*devUrl, url); };

        // On Windows the browser makes itself on the message loop and can still fail there:
        // say so then too, and stop, rather than leave an empty window. Posted: this is called
        // from inside the browser's own callback.
        webOptions.onFailed = [this] { noPage(); };

        webview = std::make_unique<cw::WebView> (webOptions);
        if (! webview->loadedOK() || ! cw::WebView::runtimeAvailable())
        {
            failedToStart = true;
            if (daw != nullptr)
                noPage();
            else
                cw::WebView::reportStartFailure (HOSTAGE_PRODUCT_NAME);   // main ends next: nothing posted would run
            return;
        }
        // The web view fills the window; the dock for plug-in editors sits over it.
        dock = std::make_unique<EditorDock> (*window, *webview, [this] (const char* event, const cv::Value& payload)
        {
            bridge.emit (event, payload);
        });
        if (dock->available())
            dockedEditors.useDock (dock.get());
        log (dock->available() ? "editors dock in the main window" : "docked editors open in windows of their own");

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
        webview->navigate (devUrl && ! devUrl->empty() ? *devUrl + "/host.html" : std::string());
        if (daw == nullptr)
            window->setVisible (true);
    }

    /** The browser did not start. A window with nothing in it would say nothing, so say why, and
        stop. In a DAW the rack plays on without its window, and the message waits until the DAW has
        its answer: it is waiting for one. */
    void noPage()
    {
        const bool playsOn = daw != nullptr;
        cw::post ([playsOn]
        {
            cw::WebView::reportStartFailure (HOSTAGE_PRODUCT_NAME);
            if (! playsOn)
                cw::stop();
        });
    }

    // The DAW opens HoSTage's window. It is kept from one time to the next, so only the first one
    // waits for the page.
    bool showInDaw (std::int64_t parent, int width, int height)
    {
        if (window == nullptr)
            makeWindow();
        if (failedToStart || ! window->embedIn (parent, width, height))
            return false;
        service->setEditorPaneHooks (dockedEditors.paneHooks());
        service->reassertEditorPane();   // the plug-ins whose editors were open in the pane
        return true;
    }

    void hideFromDaw()
    {
        if (window == nullptr)
            return;
        // The rack remembers which editors were open; only their windows go.
        service->setEditorPaneHooks ({});
        dockedEditors.closeAll();
        window->leaveParent();
    }

    ~App()
    {
        if (daw != nullptr)
            daw->stop();
        else
            saveWindowBounds();
        bridge.pageGone();
        // The editors go while their plug-ins are still there (the service closes only the
        // floating ones on its way out).
        // The page has gone, so the dock is let go first and tells it nothing more.
        dockedEditors.useDock (nullptr);
        dockedEditors.closeAll();
        floatingEditors.closeAll();
        dock.reset();
        webview.reset();
        window.reset();
        surfaceBroker.reset();
        service.reset();
    }

    bool failedToStart = false;

private:
    conspire::Bridge bridge;
    // Before the service: its destructor closes every editor through them.
    EditorWindows floatingEditors { [this] (const std::string& id) { command ("closeEditorWindow", id); }, log };
    EditorWindows dockedEditors { [this] (const std::string& id) { command ("closeEditor", id); }, log };
    std::unique_ptr<InstrumentHostService> service;
    std::unique_ptr<DawLink> daw;   // after the service: it reads the rack
    std::unique_ptr<surface::Ctrl49SurfaceBroker> surfaceBroker;
    cw::Timer tick;
    std::unique_ptr<cw::AppWindow> window;
    std::unique_ptr<cw::WebView> webview;
    std::unique_ptr<EditorDock> dock;
    fs::path webRoot, keyboardViewFile, windowStateFile;
    std::string productName;
    bool pageSpoke = false;
    // The Save/Discard question is on screen (it runs its own loop, inside which the session's
    // end can arrive), and the rack has been closed, saved or not: once, whoever comes first.
    bool closeQuestionOpen = false;
    bool rackClosed = false;

    void* handle() { return window ? window->nativeHandle() : nullptr; }

    void command (const char* name, const std::string& partId)
    {
        if (service)
            service->handleCommand (cv::Value (cv::Object { { "cmd", name }, { "partId", partId } }));
    }

    std::string pick (const conspire::DialogRequest& request)
    {
        auto chosen = conspire::runFileDialog (handle(), request);
        return chosen.empty() ? std::string() : cb::utf8FromPath (chosen.front());
    }

    // Asked after the event that wants it has been handled, not inside it.
    void ask (std::string title, std::string question, std::string yes, std::string no, std::function<void (bool)> answer)
    {
        cw::post ([this, title, question, yes, no, answer = std::move (answer)]
        {
            answer (conspire::askYesNo (handle(), title, question, yes, no));
        });
    }

    void saveWindowBounds()
    {
        if (handle() != nullptr)
            cb::writeFileAtomically (windowStateFile, boundsText (window->getBounds()));
    }

    // The window's X: a rack with changes asks first, as before. The system's two-button question
    // has no Cancel, so closing the window means close: save the changes, or restore the rack it
    // started with.
    void requestClose()
    {
        if (closeQuestionOpen || rackClosed || ! service)
            return;
        auto finish = [this] (bool keep)
        {
            // The session may have ended while the question was open, and saved the rack then:
            // the answer that comes back afterwards neither saves nor discards a second time.
            if (! rackClosed)
            {
                rackClosed = true;
                const auto result = service->finishRackClose (keep);
                if (! result.wasOk())
                    log ("rack did not close cleanly: " + result.getErrorMessage());
            }
            cw::stop();
        };
        if (! service->rackChangedForClose())
            return finish (false);
        closeQuestionOpen = true;
        const auto keep = conspire::askYesNo (handle(), "Save rack changes?",
                                              "Save to reopen this rack with its current plug-in settings. Discard to restore the rack you started with.",
                                              "Save rack", "Discard");
        closeQuestionOpen = false;
        finish (keep);
    }

    // Nobody is there to answer the window's question, and a quit that throws away the moves
    // since the last save is the worse answer: the rack is saved as it stands, its plug-ins'
    // states read from their workers now.
    void quitForSignal()
    {
        saveBeforeQuit ("quit by signal " + std::to_string (quitSignal.load (std::memory_order_relaxed)));
        cw::stop();
    }

    void saveBeforeQuit (const std::string& why)
    {
        log (why + ": saving the rack");
        if (! rackClosed && service)
        {
            rackClosed = true;
            const auto result = service->finishRackClose (true);
            if (! result.wasOk())
                log ("rack not saved on quit: " + result.getErrorMessage());
        }
    }

    cv::Value initialisationData()
    {
       #if defined(_WIN32)
        const char* platform = "windows";
       #elif defined(__APPLE__)
        const char* platform = "macos";
       #else
        const char* platform = "linux";
       #endif
        cv::Value keyboardView;
        if (auto text = cb::readFile (keyboardViewFile))
            try { keyboardView = cv::parse (*text); } catch (...) {}
        cv::Object data { { "platform", platform }, { "program", "HoSTage" }, { "hostKeyboardView", keyboardView } };
        if (dock != nullptr && dock->available())
            data.set ("hostDockLayout", EditorDock::initialisationEntry());
        if (daw != nullptr)
            data.set ("insideDaw", cv::Value (true));
        return cv::Value (std::move (data));
    }
};

} // namespace

int main (int argc, char** argv)
{
    DawArguments daw;
    const bool forDaw = DawArguments::parse (argc, argv, daw);
   #if defined (__linux__)
    // WebKitGTK draws the lists that drop down from a select with GTK's own colours.
    if (forDaw)
        setenv ("GTK_THEME", "Adwaita:dark", 0);   // the program's launcher sets it otherwise
   #endif
    catchQuitSignals();
    EditorWindows::preferPluginWindowSystem();
    if (! cw::initialise())
    {
        std::fprintf (stderr, HOSTAGE_PRODUCT_NAME " found no display to show its window on.\n");
        return 1;
    }
    {
        App app (forDaw ? &daw : nullptr);
        if (app.failedToStart)
            return 1;
        cw::run();
    }
    return 0;
}
