// INFOrmant — a MIDI monitor. The first program of the Modus Operandi plan (step 3), on choc and libremidi alone.
//
// A choc window holds a choc web view, which shows the Svelte page from CE/web (informant.html);
// both come from CE/shell (WebApp.h), which Interrogator shares. The page asks with
// window.informant_call(command, args); the program answers, and sends incoming MIDI to
// window.informantReceive(batch) every 30 ms, once the page has said "pageReady" (PageDelivery.h),
// and a changed port list to window.informantState(state).

#include "MessageQueue.h"
#include "MidiInputs.h"
#include "PageDelivery.h"
#include "PortsJSON.h"
#include "Settings.h"
#include "WebApp.h"

#include <atomic>
#include <cstring>

#ifndef INFORMANT_VERSION
 #define INFORMANT_VERSION "0.0.0"
#endif

const moshell::Program& moshell::program()
{
    static const Program p { "INFOrmant", "INFORMANT", "informantReceive" };
    return p;
}

namespace informant
{
using namespace moshell;
namespace fs = std::filesystem;

class App
{
public:
    App()
    {
        dataFolder = defaultDataFolder();
        settings = loadSettings (dataFolder, settingsProblem);

        queue.setShowClock (settings.showClock);
        queue.setShowActiveSensing (settings.showActiveSensing);

        // The observer calls this on a MIDI thread. Several changes at once make one update, and
        // a second one follows a moment later: a MIDI system can report a port gone while still
        // listing it, or new before it can be opened.
        inputs = std::make_unique<MidiInputs> (queue, [this]
        {
            WebApp::log ("the MIDI system reports a change of ports");
            if (portUpdatePending.exchange (true))
                return;
            choc::messageloop::postMessage ([this]
            {
                portUpdatePending = false;
                portsChangedNow();
                choc::messageloop::setTimeout (MidiInputs::settleMillis, [this] { portsChangedNow(); });
            });
        });
        inputs->setWanted (settings.openInputs);
        inputs->setApi (settings.api);

        app = std::make_unique<WebApp> (WebApp::Options { "INFOrmant (MIDI monitor)", "/informant.html", "informant_call",
                                                          settings.windowWidth, settings.windowHeight },
                                         [this] (const std::string& c, const choc::value::ValueView& a) { return handle (c, a); },
                                         [this] { quit(); });
        if (app->failedToStart())
            return;
        app->deliverEvery30ms (delivery);
    }

    bool failedToStart() const      { return app->failedToStart(); }

    ~App()
    {
        closing = true;
        inputs.reset();
        app.reset();
    }

private:
    void portsChangedNow()
    {
        if (closing)
            return;
        inputs->reconcile();
        for (auto& p : inputs->ports())
            WebApp::log ("  " + p.label + " (" + p.portName + "): " + (p.present ? "present" : "absent")
                         + (p.wanted ? ", ticked" : "") + (p.open ? ", open" : "") + (p.error.empty() ? "" : ", " + p.error));
        app->callPage ("informantState", state());
    }

    choc::value::Value handle (const std::string& command, const choc::value::ValueView& argument)
    {
        if (command == "pageReady")
        {
            // The page has installed window.informantReceive: MIDI may go to it from now on.
            delivery.pageConnected();
            WebApp::log ("the page is listening");
            return state();
        }

        if (command == "getState")
            return state();

        if (command == "setPortOpen")
        {
            auto error = inputs->setPortWanted (portNameFrom (argument), argument["open"].getWithDefault<bool> (false),
                                                argument["handle"].getWithDefault<std::string> ({}));
            saveSoon();
            auto result = state();
            result.addMember ("error", error);
            return result;
        }

        if (command == "setApi")
        {
            inputs->setApi (argument.getWithDefault<std::string> ({}));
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
            return state();
        }

        return choc::json::create ("error", "Unknown command: " + command);
    }

    choc::value::Value state()
    {
        return choc::json::create ("program", std::string ("INFOrmant"),
                                   "version", std::string (INFORMANT_VERSION),
                                   "apis", apisJSON (*inputs),
                                   "api", inputs->currentApiName(),
                                   "systemProblem", inputs->systemProblem(),
                                   "systemNote", inputs->systemNote(),
                                   "settingsProblem", settingsProblem,
                                   "saveProblem", saveProblem,
                                   "dataFolder", pathToUTF8 (dataFolder),
                                   "showClock", queue.getShowClock(),
                                   "showActiveSensing", queue.getShowActiveSensing(),
                                   "ports", inputsJSON (*inputs));
    }

    void saveSoon()
    {
        settings.api = inputs->currentApiName();
        settings.openInputs = inputs->getWanted();
        settings.showClock = queue.getShowClock();
        settings.showActiveSensing = queue.getShowActiveSensing();
        saveProblem = saveSettings (dataFolder, settings);
    }

    void quit()
    {
        if (auto b = app ? app->bounds() : std::nullopt; b && b->width >= 480 && b->height >= 320)
        {
            settings.windowWidth = b->width;
            settings.windowHeight = b->height;
        }
        saveSoon();
        closing = true;
        choc::messageloop::stop();
    }

    fs::path dataFolder;
    Settings settings;
    std::string settingsProblem, saveProblem;
    MessageQueue queue;
    PageDelivery delivery { queue };
    std::unique_ptr<MidiInputs> inputs;
    std::unique_ptr<WebApp> app;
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
        if (app.failedToStart())
            return 1;
        choc::messageloop::run();
    }
    return 0;
}
