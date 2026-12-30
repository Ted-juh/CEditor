// Session.h — the events that keep CONspire's session: settings, the open documents, reading and
// writing the files the person chose, and quitting only when the page agrees.
//
// Each handler answers with the same event and payload the page has always been answered with
// (the names are in CE/web/src/CE_Application/bridge/bridge.js), so the page does not change.

#pragma once

#include "Bridge.h"
#include "FileAccess.h"
#include "ScriptFiles.h"
#include "Exports.h"
#include "Licence.h"

#include "DeviceService.h"
#include "cm/MidiSystem.h"

#include "co/OscService.h"
#include "Platform.h"

#include <filesystem>
#include <functional>
#include <string>

namespace conspire
{

class Session
{
public:
    struct Host
    {
        std::function<void()> quitNow;
        // Runs work after a delay on the main thread; returns nothing, cancelled by a generation count.
        std::function<void (int milliseconds, std::function<void()>)> schedule;
        // The system's file dialog (Platform.h); the tests answer for it.
        std::function<std::vector<std::filesystem::path> (const DialogRequest&)> chooseFiles;
        std::function<void (const std::filesystem::path&)> reveal;
        std::function<void (double factor)> setZoom;
        // A yes-or-no question in the system's own dialog, answered later on the main thread.
        // Unset: there is nobody to ask, and nothing is taken for an answer.
        std::function<void (const std::string& title, const std::string& question, const std::string& yes,
                            const std::string& no, std::function<void (bool yes)> answer)> askYesNo;
        // Runs work on the main thread, soon. Unset: run it at once (the tests).
        std::function<void (std::function<void()>)> post;
        // Opens the MIDI system (cm::MidiSystem::native(), or the tests' own). Unset: no MIDI.
        cm::MidiSystem::Factory midi;
        // The device profiles that ship with the program.
        std::filesystem::path bundledProfiles;
        // Where the person's own profiles are read and saved: the folder every program shares
        // (cb::profilesFolder()). Unset: "profiles" in the data folder (the tests).
        std::filesystem::path userProfiles;
        // The public key licence codes are checked against (Licence.h). Empty: no check, Pro.
        std::string licencePublicKey;
    };

    Session (Bridge& bridge, std::filesystem::path dataFolder, Host host);

    // The window's close button, or the system: the page is asked first, and has a few seconds
    // to say it is asking the person. A page that says nothing in that time is stuck, gone or
    // busy: the person is asked whether to quit anyway (Host::askYesNo; unset, it quits).
    void requestQuit();

    FileAccess& fileAccess() { return access; }

    // Called often on the main thread (every 10 ms): drains MIDI into the device service.
    void poll() { if (devices) devices->poll(); exports.poll(); }

    // A setting of the program's own (window places), kept beside the page's in settings.json.
    const cv::Value* programSetting (const std::string& key) const { return settings.find (key); }
    void setProgramSetting (const std::string& key, cv::Value value);

    static constexpr int quitAnswerMilliseconds = 4000;

private:
    Bridge& bridge;
    std::filesystem::path settingsFile;
    Host host;
    FileAccess access;
    cv::Object settings;

    std::filesystem::path dataFolder;
    std::unique_ptr<co::OscService> osc; // made on the page's first OSC command
    ScriptFiles scriptFiles;
    std::unique_ptr<cm::MidiSystem> midi;
    std::unique_ptr<device::DeviceService> devices;
    bool perfDebug = false;
    Exports exports { bridge };
    std::unique_ptr<Licence> licence;

    int quitGeneration = 0;
    bool quitPending = false;

    void loadSettings();
    void saveSettings();
    cv::Value stringList (const char* key) const;
    void setStringList (const char* key, const cv::Value& payload);
    void quitAnswered (const std::string& answer);

    void savePanel (const cv::Value& payload);
    void openPanelFile (const cv::Value& payload);
    void requestFileInfo (const cv::Value& payload);
    void requestFileData (const cv::Value& payload);

    std::filesystem::path chooseOne (const DialogRequest& request);
    void savePanelAs (const cv::Value& payload);
    void openPanel();
    void saveScriptWorkspace (const cv::Value& payload, bool askWhere);
    void openScriptWorkspace (const std::filesystem::path& file, const std::string& filePath);
    void savePanelPackageAs (const cv::Value& payload);
    void openPanelPackage();
    void saveTypedDocument (const cv::Value& payload, bool askWhere);
    void openTypedDocument (const cv::Value& payload);
    void savePictureAs (const cv::Value& payload);
    void browseImage (const cv::Value& payload);
    void importFonts();
    void oscCommand (const cv::Value& payload);
    std::filesystem::path scriptModulesFolder() const { return dataFolder / "modules"; }
    void emitScriptModules();
    void storeScriptModule (const std::string& id, const std::string& json);
};

// "Lead" and "Lead.json" both become "Lead.assignment.json"; "Lead.assignment.json" stays.
std::filesystem::path withSuffix (const std::filesystem::path& file, const std::string& suffix);

std::string mimeTypeForData (const std::filesystem::path& file);

} // namespace conspire
