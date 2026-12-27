// Session.h — the events that keep CONspire's session: settings, the open documents, reading and
// writing the files the person chose, and quitting only when the page agrees.
//
// Each handler answers with the same event and payload the page has always been answered with
// (the names are in CE/web/src/CE_Application/bridge/bridge.js), so the page does not change.

#pragma once

#include "Bridge.h"
#include "FileAccess.h"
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
    };

    Session (Bridge& bridge, std::filesystem::path dataFolder, Host host);

    // The window's close button, or the system: the page is asked first, and has a few seconds
    // to say it is asking the person. Without a page it quits at once.
    void requestQuit();

    FileAccess& fileAccess() { return access; }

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
};

// "Lead" and "Lead.json" both become "Lead.assignment.json"; "Lead.assignment.json" stays.
std::filesystem::path withSuffix (const std::filesystem::path& file, const std::string& suffix);

std::string mimeTypeForData (const std::filesystem::path& file);

} // namespace conspire
