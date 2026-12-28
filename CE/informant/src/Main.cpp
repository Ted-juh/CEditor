// INFOrmant — a MIDI monitor. The first program of the Modus Operandi plan (step 3), on choc and the native MIDI backend alone.
//
// A choc window holds a choc web view, which shows the Svelte page from CE/web (informant.html).
// The page asks with window.informant_call(command, args); the program answers, and sends
// incoming MIDI to window.informantReceive(batch) every 30 ms, once the page has said "pageReady"
// (PageDelivery.h), and a changed port list to window.informantState(state).

#include "MessageQueue.h"
#include "MidiInputs.h"
#include "MidiOutputs.h"
#include "PageDelivery.h"
#include "Settings.h"
#include "Stash.h"
#include "WebResources.h"

// The message loop first: on Linux it brings in GTK, which choc's window header uses without including.
#include <choc/gui/choc_MessageLoop.h>
#include <choc/gui/choc_DesktopWindow.h>
#include <choc/gui/choc_WebView.h>
#include <choc/text/choc_JSON.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include <string>

#ifndef INFORMANT_VERSION
 #define INFORMANT_VERSION "0.0.0"
#endif

namespace informant
{
namespace fs = std::filesystem;

static std::string mimeTypeFor (const fs::path& file)
{
    auto ext = file.extension().string();
    if (ext == ".html") return "text/html";
    if (ext == ".js" || ext == ".mjs") return "text/javascript";
    if (ext == ".css") return "text/css";
    if (ext == ".svg") return "image/svg+xml";
    if (ext == ".png") return "image/png";
    if (ext == ".json") return "application/json";
    if (ext == ".woff2") return "font/woff2";
    return "application/octet-stream";
}

#if defined(_WIN32)
/** Whether the WebView2 Runtime is installed. choc starts WebView2 without waiting for it, so a
    missing runtime would otherwise give a window that never fills. This asks the loader choc
    builds in, with WebView2's own GetAvailableCoreWebView2BrowserVersionString. */
static bool webView2RuntimeIsInstalled()
{
    auto loader = choc::ui::getWebview2LoaderDLL();
    if (! loader)
        return false;
    using GetVersionFn = HRESULT (STDAPICALLTYPE*) (PCWSTR, LPWSTR*);
    auto getVersion = reinterpret_cast<GetVersionFn> (loader.findFunction ("GetAvailableCoreWebView2BrowserVersionString"));
    if (getVersion == nullptr)
        return false;
    LPWSTR version = nullptr;
    const bool found = SUCCEEDED (getVersion (nullptr, &version)) && version != nullptr && *version != 0;
    CoTaskMemFree (version);
    return found;
}
#endif

class App
{
public:
    App()
    {
        dataFolder = defaultDataFolder();
        settings = loadSettings (dataFolder, settingsProblem);

        if (const char* root = std::getenv ("INFORMANT_WEB_ROOT"); root != nullptr && *root != 0)
            webRootOnDisk = fs::path (root);   // while working on the page: serve it from disk

        queue.setShowClock (settings.showClock);
        queue.setShowActiveSensing (settings.showActiveSensing);

        // The observer calls this on a MIDI thread. Several changes at once make one update, and
        // a second one follows a moment later: a MIDI system can report a port gone while still
        // listing it, or new before it can be opened.
        // The output first: every input sends what it receives on to it (MIDI thru), from its MIDI
        // thread, for as long as the input lives, so the output is made before and goes after.
        // A message from the page is sent by the output's own thread; how it went comes back here.
        outputs = std::make_unique<MidiOutputs> ([this] { portsReported(); }, [this] (std::string error)
        {
            choc::messageloop::postMessage ([this, error]
            {
                if (closing)
                    return;
                --pendingSends;
                sendError = error;
                sendState();
            });
        });
        inputs = std::make_unique<MidiInputs> (queue, [this] { portsReported(); },
                                               [o = outputs.get()] (int id, std::span<const uint8_t> bytes) { o->forward (id, bytes); });
        inputs->setWanted (settings.openInputs);
        inputs->setApi (settings.api);
        startOutputs();

        window = std::make_unique<choc::ui::DesktopWindow> (choc::ui::Bounds { 80, 80, settings.windowWidth, settings.windowHeight });
        window->setWindowTitle ("INFOrmant (MIDI monitor)");
        window->setResizable (true);
        window->setMinimumSize (520, 360);
        window->windowClosed = [this] { quit(); };
       #if defined(__linux__)
        // choc clears the GtkWindow before windowClosed. Capture the size while
        // the window still exists and let quit() persist it with the port settings.
        if (auto* native = window->getWindowHandle())
            g_signal_connect (native, "delete-event", G_CALLBACK (+[] (GtkWidget*, GdkEvent*, gpointer data) -> gboolean
            {
                static_cast<App*> (data)->rememberWindowSize();
                return FALSE;
            }), this);
       #endif

        choc::ui::WebView::Options options;
        options.enableDebugMode = std::getenv ("INFORMANT_DEBUG") != nullptr;
        options.fetchResource = [this] (const std::string& path) { return fetch (path); };
        webview = std::make_unique<choc::ui::WebView> (options);

        bool webViewWorks = webview->loadedOK();
       #if defined(_WIN32)
        webViewWorks = webViewWorks && webView2RuntimeIsInstalled();
       #endif

        if (! webViewWorks)
        {
            // A window with nothing in it would say nothing, so say why, and stop.
            const char* why = "INFOrmant could not create its web view, so it cannot show its window.";
           #if defined(_WIN32)
            MessageBoxW (nullptr,
                         L"INFOrmant needs the Microsoft Edge WebView2 Runtime, and could not start it.\n\n"
                         L"Windows 11 has it. On Windows 10, install the \"Evergreen\" runtime from "
                         L"https://developer.microsoft.com/microsoft-edge/webview2/ and start INFOrmant again.",
                         L"INFOrmant", MB_OK | MB_ICONERROR);
           #else
            std::fprintf (stderr, "%s\n", why);
           #endif
            (void) why;
            failedToStart = true;
            return;
        }

        webview->bind ("informant_call", [this] (const choc::value::ValueView& args) -> choc::value::Value
        {
            try
            {
                auto command = args.size() > 0 ? args[0].getWithDefault<std::string> ({}) : std::string();
                auto argument = args.size() > 1 ? choc::value::Value (args[1]) : choc::value::Value();
                return handle (command, argument);
            }
            catch (const std::exception& e)
            {
                return choc::json::create ("error", std::string (e.what()));
            }
        });

        window->setContent (webview->getViewHandle());
        window->setVisible (true);

        batchTimer = choc::messageloop::Timer (30, [this] { sendBatch(); return true; });
    }

    bool failedToStart = false;

    ~App()
    {
        closing = true;
        batchTimer.clear();
        inputs.reset();     // first: its MIDI threads send on to the output
        outputs.reset();
        webview.reset();
        window.reset();
    }

private:
    /** INFORMANT_LOG=1 writes what happens to the ports to stderr, for finding out why a port did not open. */
    static void log (const std::string& text)
    {
        static const bool enabled = std::getenv ("INFORMANT_LOG") != nullptr;
        if (enabled)
            std::fprintf (stderr, "[INFOrmant] %s\n", text.c_str());
    }

    /** The observers call this on a MIDI thread. */
    void portsReported()
    {
        log ("the MIDI system reports a change of ports");
        if (portUpdatePending.exchange (true))
            return;
        choc::messageloop::postMessage ([this]
        {
            portUpdatePending = false;
            portsChangedNow();
            choc::messageloop::setTimeout (MidiInputs::settleMillis, [this] { portsChangedNow(); });
        });
    }

    /** The output, on the inputs' MIDI system, as the settings say. */
    void startOutputs()
    {
        outputs->setApi (inputs->currentApiName());
        if (settings.hasOutput)
            outputs->choose (settings.output);
        syncThru();
    }

    /** Thru follows the inputs: the ids of the open ones marked for thru. An input's id changes
        when it is opened again, so this runs after anything that opens or closes one. */
    void syncThru()
    {
        std::set<int> ids;
        for (auto& p : inputs->ports())
            if (p.open && isThru ({ p.displayName, p.portName, p.deviceName }))
                ids.insert (p.id);
        outputs->setThruInputs (std::move (ids));
    }

    /** A warning, not a refusal, when an input passed on has the output's name: that may be one
        cable round to itself (a loopMIDI port), which loops for ever, or a synth's own in and out,
        which is what most people want. The names alone cannot tell, so INFOrmant says so. */
    std::string loopWarning() const
    {
        const auto output = outputs->getChosen();
        if (! output)
            return {};
        for (auto& t : settings.thruInputs)
            if ((! t.displayName.empty() && t.displayName == output->displayName)
                 || (! t.portName.empty() && t.portName == output->portName))
                return "\"" + MidiInputs::labelFor (t) + "\" is passed on to an output with the same name. If that is "
                       "one cable going back into itself, MIDI will go round in a loop: untick Thru if the list starts to run away.";
        return {};
    }

    bool isThru (const PortName& port) const
    {
        return std::any_of (settings.thruInputs.begin(), settings.thruInputs.end(),
                            [&] (auto& t) { return identityOf (t) == identityOf (port); });
    }

    void portsChangedNow()
    {
        if (closing)
            return;
        inputs->reconcile();
        outputs->reconcile();
        syncThru();
        for (auto& p : inputs->ports())
            log ("  " + p.label + " (" + p.portName + "): " + (p.present ? "present" : "absent")
                 + (p.wanted ? ", ticked" : "") + (p.open ? ", open" : "") + (p.error.empty() ? "" : ", " + p.error));
        sendState();
    }

    std::optional<choc::ui::WebView::Options::Resource> fetch (const std::string& requested)
    {
        auto path = requested.empty() || requested == "/" ? std::string ("/informant.html") : requested;
        if (auto query = path.find_first_of ("?#"); query != std::string::npos)
            path.resize (query);

        if (! webRootOnDisk.empty())
        {
            auto relative = fs::path (path.substr (1)).lexically_normal();
            if (relative.empty() || *relative.begin() == "..")
                return {};
            std::ifstream in (webRootOnDisk / relative, std::ios::binary);
            if (! in)
                return {};
            std::stringstream bytes;
            bytes << in.rdbuf();
            return choc::ui::WebView::Options::Resource (bytes.str(), mimeTypeFor (relative));
        }

        for (auto& r : webResources())
            if (path == r.path)
                return choc::ui::WebView::Options::Resource (std::string_view (reinterpret_cast<const char*> (r.data), r.size), r.mimeType);

        return {};
    }

    choc::value::Value handle (const std::string& command, const choc::value::ValueView& argument)
    {
        if (command == "pageReady")
        {
            // The page has installed window.informantReceive: MIDI may go to it from now on.
            delivery.pageConnected();
            log ("the page is listening");
            return state();
        }

        if (command == "getState")
            return state();

        if (auto result = handleStash (command, argument, dataFolder, queue,
                                      [this] (auto bytes) { return queueSend (bytes); }))
            return std::move (*result);

        if (command == "readProfile")
        {
            auto name = argument["fileName"].getWithDefault<std::string> ({});
            std::string text;
            if (auto error = readProfile (dataFolder, name, text); ! error.empty())
                return choc::json::create ("error", error);
            return choc::json::create ("fileName", name, "text", text);
        }

        if (command == "setPortOpen" || command == "setPortProfile")
        {
            PortName port { argument["displayName"].getWithDefault<std::string> ({}),
                            argument["portName"].getWithDefault<std::string> ({}),
                            argument["deviceName"].getWithDefault<std::string> ({}) };
            if (command == "setPortProfile")
            {
                if (! argument["text"].isString())
                    return choc::json::create ("error", "Expected profile text.");
                auto error = setPortProfile (dataFolder, settings, port,
                                             argument["fileName"].getWithDefault<std::string> ({}),
                                             argument["text"].get<std::string>());
                auto result = state();
                result.addMember ("error", error);
                return result;
            }
            auto error = inputs->setPortWanted (port, argument["open"].getWithDefault<bool> (false),
                                                argument["handle"].getWithDefault<std::string> ({}));
            syncThru();
            saveSoon();
            auto result = state();
            result.addMember ("error", error);
            return result;
        }

        if (command == "setApi")
        {
            inputs->setApi (argument.getWithDefault<std::string> ({}));
            startOutputs();
            saveSoon();
            return state();
        }

        if (command == "setFilter")
        {
            if (argument.hasObjectMember ("showClock"))
                queue.setShowClock (argument["showClock"].getWithDefault<bool> (false));
            if (argument.hasObjectMember ("showActiveSensing"))
                queue.setShowActiveSensing (argument["showActiveSensing"].getWithDefault<bool> (false));
            saveSoon();
            return state();
        }

        if (command == "refresh")
        {
            inputs->reconcile();
            outputs->reconcile();
            syncThru();
            return state();
        }

        if (auto answer = handleOutput (command, argument))
            return *answer;

        return choc::json::create ("error", "Unknown command: " + command);
    }

    static PortName portNameFrom (const choc::value::ValueView& v)
    {
        return { v["displayName"].getWithDefault<std::string> ({}), v["portName"].getWithDefault<std::string> ({}),
                 v["deviceName"].getWithDefault<std::string> ({}) };
    }

    static std::vector<uint8_t> bytesFrom (const choc::value::ValueView& v, std::string& error)
    {
        std::vector<uint8_t> bytes;
        if (! v.isArray())
        {
            error = "Expected the bytes of a message.";
            return {};
        }
        for (uint32_t i = 0; i < v.size(); ++i)
        {
            const auto b = v[i].getWithDefault<int64_t> (-1);
            if (b < 0 || b > 255)
            {
                error = "A message is bytes from 0 to 255.";
                return {};
            }
            bytes.push_back (static_cast<uint8_t> (b));
        }
        return bytes;
    }

    std::string queueSend (std::span<const uint8_t> bytes)
    {
        auto problem = outputs->send (bytes);
        if (problem.empty())
        {
            ++pendingSends;
            sendError.clear();
        }
        return problem;
    }

    /** The output's commands (MidiOutputs.h):
          setOutput { displayName, portName, deviceName, handle } picks it; { none: true } picks none.
          setThru   { displayName, portName, deviceName, on } marks an input for thru, or unmarks it.
          Both answer the state, with `warning` beside it when an input passed on has the output's name.
          send      { bytes: [...] } queues one message; answers { ok: true }, or { error } if it cannot
                    go. If the output then does not take it, the state's sendError says so. */
    std::optional<choc::value::Value> handleOutput (const std::string& command, const choc::value::ValueView& argument)
    {
        // Interrogate needs to know when the driver took this request, even if a long
        // patch is ahead of it. Report its result separately from ordinary page sends.
        if (command == "sendTracked" || command == "testNote")
        {
            const auto ticket = argument["ticket"].getWithDefault<int64_t> (0);
            if (ticket <= 0)
                return choc::json::create ("error", "Missing send ticket.");
            auto done = [this, ticket] (std::string problem, MidiOutputs::SendTime started)
            {
                choc::messageloop::postMessage ([this, ticket, problem, started]
                {
                    if (closing || ! webview)
                        return;
                    const auto result = choc::json::create ("ticket", ticket, "error", problem,
                                                           "sentAt", problem.empty() ? queue.timestamp (started) : 0.0);
                    webview->evaluateJavascript ("window.informantSent && window.informantSent("
                                                 + choc::json::toString (result) + ")");
                });
            };
            std::string error;
            if (command == "testNote")
                error = outputs->testNote (done);
            else
            {
                auto bytes = bytesFrom (argument["bytes"], error);
                if (error.empty())
                    error = outputs->send (bytes, done);
            }
            if (! error.empty())
                return choc::json::create ("error", error);
            return choc::json::create ("ok", true);
        }

        if (command == "setOutput")
        {
            std::optional<PortName> port;
            if (! argument["none"].getWithDefault<bool> (false))
                port = portNameFrom (argument);
            auto error = outputs->choose (port, argument["handle"].getWithDefault<std::string> ({}));
            saveSoon();
            auto result = state();
            result.addMember ("error", error);
            result.addMember ("warning", loopWarning());
            return result;
        }

        if (command == "setThru")
        {
            const auto port = portNameFrom (argument);
            std::erase_if (settings.thruInputs, [&] (auto& t) { return identityOf (t) == identityOf (port); });
            if (argument["on"].getWithDefault<bool> (false))
                settings.thruInputs.push_back (port);
            syncThru();
            saveSoon();
            auto result = state();
            if (argument["on"].getWithDefault<bool> (false))
                result.addMember ("warning", loopWarning());
            return result;
        }

        if (command == "send")
        {
            std::string error;
            auto bytes = bytesFrom (argument["bytes"], error);
            if (error.empty())
                error = queueSend (bytes);
            if (! error.empty())
                return choc::json::create ("error", error);
            return choc::json::create ("ok", true);   // on its way; the state says if it did not go
        }

        return std::nullopt;
    }

    choc::value::Value state()
    {
        auto apis = choc::value::createEmptyArray();
        for (auto& a : inputs->availableApis())
            apis.addArrayElement (choc::json::create ("name", a.name, "displayName", a.displayName));

        auto ports = choc::value::createEmptyArray();
        for (auto& p : inputs->ports())
        {
            auto entry = choc::json::create ("displayName", p.displayName,
                                             "label", p.label,
                                             "portName", p.portName,
                                             "deviceName", p.deviceName,
                                             "handle", p.handle,
                                             "present", p.present,
                                             "wanted", p.wanted,
                                             "open", p.open,
                                             "id", p.id,
                                             "error", p.error,
                                             "thru", isThru ({ p.displayName, p.portName, p.deviceName }));
            auto file = profileFor (settings, { p.displayName, p.portName, p.deviceName });
            if (! file.empty()) entry.addMember ("profile", choc::json::create ("fileName", file));
            ports.addArrayElement (entry);
        }

        auto outputList = choc::value::createEmptyArray();
        for (auto& o : outputs->ports())
            outputList.addArrayElement (choc::json::create ("displayName", o.displayName,
                                                            "label", o.label,
                                                            "portName", o.portName,
                                                            "deviceName", o.deviceName,
                                                            "handle", o.handle,
                                                            "present", o.present,
                                                            "chosen", o.chosen,
                                                            "open", o.open,
                                                            "error", o.error));
        const auto counts = outputs->thruCounts();

        return choc::json::create ("program", std::string ("INFOrmant"),
                                   "version", std::string (INFORMANT_VERSION),
                                   "apis", apis,
                                   "api", inputs->currentApiName(),
                                   "systemProblem", inputs->systemProblem(),
                                   "systemNote", inputs->systemNote(),
                                   "settingsProblem", settingsProblem,
                                   "saveProblem", saveProblem,
                                   "dataFolder", pathToUTF8 (dataFolder),
                                   "showClock", queue.getShowClock(),
                                   "showActiveSensing", queue.getShowActiveSensing(),
                                   "ports", ports,
                                   "outputs", outputList,
                                   "thruSent", static_cast<int64_t> (counts.sent),
                                   "thruFailed", static_cast<int64_t> (counts.failed),
                                   "thruDropped", static_cast<int64_t> (counts.dropped),
                                   "sendError", sendError, "pendingSends", pendingSends);
    }

    void sendState()
    {
        if (webview)
            webview->evaluateJavascript ("window.informantState && window.informantState("
                                         + choc::json::toString (state()) + ")");
    }

    void sendBatch()
    {
        if (! webview)
            return;
        if (auto script = delivery.takeScript(); ! script.empty())
            webview->evaluateJavascript (script);
    }

    void saveSoon()
    {
        settings.api = inputs->currentApiName();
        settings.openInputs = inputs->getWanted();
        settings.hasOutput = outputs->getChosen().has_value();
        settings.output = outputs->getChosen().value_or (PortName {});
        settings.showClock = queue.getShowClock();
        settings.showActiveSensing = queue.getShowActiveSensing();
        saveProblem = saveSettings (dataFolder, settings);
    }

    void rememberWindowSize()
    {
        if (window && window->getWindowHandle())
        {
            auto b = window->getBounds();
            if (b.width >= 480 && b.height >= 320)
            {
                settings.windowWidth = b.width;
                settings.windowHeight = b.height;
            }
        }
    }

    void quit()
    {
        rememberWindowSize();
        saveSoon();
        closing = true;
        choc::messageloop::stop();
    }

    fs::path dataFolder, webRootOnDisk;
    Settings settings;
    std::string settingsProblem, saveProblem;
    int pendingSends = 0;
    std::string sendError;   // why the last message from the page did not go out
    MessageQueue queue;
    PageDelivery delivery { queue };
    std::unique_ptr<MidiOutputs> outputs;   // before the inputs, which send on to it
    std::unique_ptr<MidiInputs> inputs;
    std::unique_ptr<choc::ui::DesktopWindow> window;
    std::unique_ptr<choc::ui::WebView> webview;
    choc::messageloop::Timer batchTimer;
    std::atomic<bool> portUpdatePending { false };
    bool closing = false;
};

} // namespace informant

int main (int argc, char** argv)
{
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp (argv[i], "--version") == 0)
        {
            std::printf ("INFOrmant %s\n", INFORMANT_VERSION);
            return 0;
        }
    }

    choc::ui::setWindowsDPIAwareness();
    choc::messageloop::initialise();
    {
        informant::App app;
        if (app.failedToStart)
            return 1;
        choc::messageloop::run();
    }
    return 0;
}
