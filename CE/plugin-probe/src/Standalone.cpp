// The Svelte player already owns the live controls, script handlers and MIDI
// bindings. The native host handles device events and persistent settings.
#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif
#include <choc/gui/choc_MessageLoop.h>
#include <choc/gui/choc_DesktopWindow.h>
#include <choc/gui/choc_WebView.h>
#include <cv/ChocWebView.h>
#include <cm/MidiSystem.h>
#include <libremidi/libremidi.hpp>
#include <cv/Json.h>
#include "DeviceService.h"
#include "StandaloneState.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <memory>
#include <stdexcept>

namespace baked
{
const char* title();
const char* playerId();
std::string document();
std::string profiles();
std::string asset (std::string_view, std::string&);

namespace
{
using View = choc::ui::WebView;

int dimension (const cv::Value& panel, const char* key, int fallback)
{
    const auto* v = panel.find (key);
    return v && (v->isInt() || v->isDouble()) ? int (std::clamp (v->asNumber(), 100., 4096.)) : fallback;
}

struct Player
{
    std::string json = document();
    cv::Value panel = cv::parse (json);
    StandaloneState state { playerId(), panel };
    bool load = false, ready = false, sync = false;
    cm::MidiSystem& system;
    conspire::device::DeviceService devices;
    std::unique_ptr<choc::ui::DesktopWindow> window;
    std::unique_ptr<View> page;

    explicit Player (cm::MidiSystem& midi)
        : system (midi), devices (midi, [this] (auto& event, auto& data) { receive (event, data); })
    {
        auto bundled = cv::parse (profiles());
        for (auto& [role, profile] : bundled.asObject()) devices.addProfile (profile);
        window = std::make_unique<choc::ui::DesktopWindow> (choc::ui::Bounds {
            60, 60, dimension (panel, "width", 800) + 32, dimension (panel, "height", 600) + 32 });
        window->setWindowTitle (title());
        window->setResizable (true);
        window->windowClosed = [] { choc::messageloop::stop(); };

        View::Options options;
        options.shouldAllowRequest = [] (const auto&) { return false; };
        options.fetchResource = [] (const std::string& path) -> std::optional<View::Options::Resource>
        {
            std::string type;
            auto data = asset (path == "/" ? "/player.html" : path, type);
            if (type.empty()) return {};
            return View::Options::Resource (data, type);
        };
        options.webviewIsReady = [this] (View& browser)
        {
            if (!browser.bind ("standaloneEvent", cv::webViewCallback ([this] (const cv::Array& args) -> cv::Value
            {
                if (args.size() != 2 || !args[0].isString() || !args[1].isString()) return {};
                const auto& event = args[0].asString();
                if (event == "playerReady") { load = true; return {}; }
                if (event == "paramGesture") return {};
                if (event == "requestParamSync") { sync = true; return {}; }
                try
                {
                    auto data = cv::parse (args[1].asString());
                    if (event == "scriptSetting" || event == "paramChanged")
                        state.change (event == "paramChanged", data);
                    else devices.handle (event, data);
                }
                catch (const std::exception& error) { std::fprintf (stderr, "%s\n", error.what()); }
                return {};
            }))) return;
            browser.navigate ({});
        };
        page = std::make_unique<View> (options);
        if (!page->loadedOK()) throw std::runtime_error ("Could not open the player web view");
        window->setContent (page->getViewHandle());
        window->setVisible (true);
    }

    void emit (const std::string& event, const cv::Value& data)
    {
        if (page) page->evaluateJavascript ("window.panelReceive(" + cv::write (event) + "," + cv::write (data) + ")");
    }

    void receive (const std::string& event, const cv::Value& data)
    {
        if (event == "deviceSessionState")
            if (auto* roles = data.find ("roles"))
            {
                state.rememberOutputs (*roles);
                emit (event, *roles);
                return;
            }
        const bool inputs = event == "midiInputsListed";
        if ((inputs || event == "midiDestinationsListed") && data.isObject())
        {
            auto reply = data.asObject();
            auto live = inputs ? system.inputs() : system.outputs();
            if (auto* list = reply.find (inputs ? "inputs" : "destinations"); list && list->isArray())
            {
                for (auto& item : list->asArray())
                {
                    auto* id = item.find ("id");
                    if (!id || !id->isString() || id->asString().empty()) continue;
                    for (auto& port : live)
                    {
                        if (port.handle != id->asString()) continue;
                        item.asObject().set ("portIdentity", cm::identityOf (port.name));
                        item.asObject().set ("portDevice", port.name.deviceName);
                        break;
                    }
                }
            }
            emit (event, reply);
            return;
        }
        // DeviceService publishes raw MIDI and SysEx before the decoded
        // report. Forward each once, keeping their shared timestamp intact.
        emit (event, data);
    }

    void tick (bool portsChanged)
    {
        if (load)
        {
            load = false;
            ready = true;
            page->evaluateJavascript ("window.__CE_PLAYER_SESSION__=" + cv::write (state.session())
                                      + ";window.panelReceive('loadPanel'," + cv::write (json) + ")");
        }
        if (!ready) return;
        state.flush();
        if (sync)
        {
            sync = false;
            if (auto* list = panel.find ("exportParameters"); list && list->isArray())
                for (auto& param : list->asArray())
                    if (auto* id = param.find ("id"); id && id->isString())
                        if (auto* v = state.parameters.find (id->asString()); v && v->isNumber())
                            emit ("paramSync", cv::Object {{"id", *id}, {"value", *v}, {"host", false}});
        }
        if (portsChanged)
        {
            devices.handle ("listMidiDestinations", {});
            devices.handle ("listMidiInputs", {});
        }
        devices.poll();
    }
};

int run()
{
    choc::ui::setWindowsDPIAwareness();
    choc::messageloop::initialise();
    auto changed = std::make_shared<std::atomic<bool>> (false);
    auto notify = [changed] { changed->store (true); };
    cm::MidiSystem::Callbacks callbacks {notify, notify,
        [] (const std::string& text) { std::fprintf (stderr, "%s\n", text.c_str()); }};
    std::string error;
    auto open = cm::MidiSystem::libremidi();
    auto midi = open (int (libremidi::midi1::default_api()), title(), callbacks, error);
    if (!midi)
    {
        std::fprintf (stderr, "No MIDI backend: %s\n", error.c_str());
        midi = open (int (libremidi::API::DUMMY), title(), {}, error);
        if (!midi) throw std::runtime_error (error);
    }
    Player player (*midi);
    choc::messageloop::Timer timer (10, [&] { player.tick (changed->exchange (false)); return true; });
    choc::messageloop::run();
    return 0;
}
}
}

#ifdef _WIN32
int WINAPI WinMain (HINSTANCE, HINSTANCE, LPSTR, int)
#else
int main()
#endif
try { return baked::run(); }
catch (const std::exception& error)
{
    std::fprintf (stderr, "%s\n", error.what());
#ifdef _WIN32
    MessageBoxA (nullptr, error.what(), "CONspire Player", MB_OK | MB_ICONERROR);
#endif
    return 1;
}
