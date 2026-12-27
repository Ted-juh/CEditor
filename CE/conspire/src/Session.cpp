#include "Session.h"

#include "cb/Files.h"
#include "cv/Json.h"

namespace conspire
{
namespace
{
    std::string text (const cv::Value& payload, const char* key)
    {
        if (auto* v = payload.find (key); v != nullptr && v->isString())
            return v->asString();
        return {};
    }

    std::filesystem::path absolutePath (const std::string& utf8)
    {
        auto path = cb::pathFromUtf8 (utf8);
        return path.is_absolute() ? path : std::filesystem::path();
    }
}

Session::Session (Bridge& b, std::filesystem::path dataFolder, Host h)
    : bridge (b), settingsFile (dataFolder / "settings.json"), host (std::move (h))
{
    loadSettings();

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

    bridge.on ("loadOpenPanels", [this] (const cv::Value&) { bridge.emit ("openPanelPaths", stringList ("openPanels")); });
    bridge.on ("updateOpenPanels", [this] (const cv::Value& p) { setStringList ("openPanels", p); });
    bridge.on ("loadOpenScriptWorkspaces", [this] (const cv::Value&)
    {
        bridge.emit ("openScriptWorkspacePaths", stringList ("openScriptWorkspaces"));
    });
    bridge.on ("updateOpenScriptWorkspaces", [this] (const cv::Value& p) { setStringList ("openScriptWorkspaces", p); });

    bridge.on ("closeApplication", [this] (const cv::Value&) { host.quitNow(); });
    bridge.on ("quitAnswer", [this] (const cv::Value& p) { quitAnswered (text (p, "answer")); });

    bridge.on ("savePanel", [this] (const cv::Value& p) { savePanel (p); });
    bridge.on ("openPanelFile", [this] (const cv::Value& p) { openPanelFile (p); });
    bridge.on ("requestFileInfo", [this] (const cv::Value& p) { requestFileInfo (p); });
    bridge.on ("requestFileData", [this] (const cv::Value& p) { requestFileData (p); });
}

void Session::loadSettings()
{
    settings = {};
    if (auto stored = cb::readFile (settingsFile))
    {
        try
        {
            auto v = cv::parse (*stored);
            if (v.isObject())
                settings = v.asObject();
        }
        catch (const std::exception& e)
        {
            if (bridge.log) bridge.log ("settings.json could not be read, so it starts empty: " + std::string (e.what()));
        }
    }

    // The documents open last time are the ones the person chose then.
    for (const char* list : { "openPanels", "openScriptWorkspaces" })
        if (auto* paths = settings.find (list); paths != nullptr && paths->isArray())
            for (auto& p : paths->asArray())
                if (p.isString())
                    if (auto path = absolutePath (p.asString()); ! path.empty())
                        access.grantDocument (path);
}

void Session::saveSettings()
{
    cv::WriteOptions pretty;
    pretty.pretty = true;
    pretty.nonFinite = cv::WriteOptions::NonFinite::null;
    if (! cb::writeFileAtomically (settingsFile, cv::write (cv::Value (settings), pretty)))
        if (bridge.log) bridge.log ("settings.json could not be written to " + cb::utf8FromPath (settingsFile));
}

cv::Value Session::stringList (const char* key) const
{
    cv::Array out;
    if (auto* stored = settings.find (key); stored != nullptr && stored->isArray())
        for (auto& v : stored->asArray())
            if (v.isString())
                out.push_back (v);
    return cv::Value (std::move (out));
}

void Session::setStringList (const char* key, const cv::Value& payload)
{
    cv::Array paths;
    if (payload.isArray())
        for (auto& v : payload.asArray())
            if (v.isString())
                paths.push_back (v);
    settings.set (key, cv::Value (std::move (paths)));
    saveSettings();
}

void Session::requestQuit()
{
    if (quitPending)
        return;
    quitPending = true;
    const int generation = ++quitGeneration;
    bridge.emit ("quitRequested", cv::Value (cv::Object {}));
    host.schedule (quitAnswerMilliseconds, [this, generation]
    {
        if (quitPending && generation == quitGeneration)
            host.quitNow(); // no answer: the page is stuck or gone, and the person wants out
    });
}

void Session::quitAnswered (const std::string& answer)
{
    if (! quitPending)
        return;
    if (answer == "asking")
    {
        ++quitGeneration; // the person is being asked: no time limit now
    }
    else if (answer == "quit")
    {
        quitPending = false;
        host.quitNow();
    }
    else if (answer == "stay")
    {
        quitPending = false;
        ++quitGeneration;
    }
}

void Session::savePanel (const cv::Value& payload)
{
    const auto filePath = text (payload, "filePath");
    const auto file = absolutePath (filePath);
    if (file.empty())
        return;

    // A read-only file, a full disk or a folder that went away must not look like a save: the
    // editor clears the panel's modified mark on ok.
    const bool ok = access.canWrite (file) && cb::writeFileAtomically (file, text (payload, "data"));
    bridge.emit ("panelSaved", cv::Value (cv::Object { { "panelId", text (payload, "panelId") },
                                                       { "filePath", filePath },
                                                       { "ok", ok } }));
}

void Session::openPanelFile (const cv::Value& payload)
{
    const auto filePath = text (payload, "filePath");
    const auto file = absolutePath (filePath);
    std::error_code error;
    if (file.empty() || ! access.canRead (file) || ! std::filesystem::is_regular_file (file, error))
        return;

    // The page asks for the text itself through requestFileData.
    bridge.emit ("panelOpened", cv::Value (cv::Object {
        { "filePath", filePath },
        { "name", cb::utf8FromPath (file.stem()) },
        { "byteSize", static_cast<long long> (std::filesystem::file_size (file, error)) },
        { "deferredData", true } }));
}

void Session::requestFileInfo (const cv::Value& payload)
{
    const auto filePath = text (payload, "filePath");
    const auto file = absolutePath (filePath);
    std::error_code error;
    if (file.empty() || ! access.canRead (file) || ! std::filesystem::is_regular_file (file, error))
        return;

    const auto modified = cb::modifiedTimeIso (file).value_or ("");
    // A creation time is not kept the same way on every system; the last change stands in for it.
    bridge.emit ("fileInfo", cv::Value (cv::Object {
        { "filePath", filePath },
        { "size", static_cast<long long> (std::filesystem::file_size (file, error)) },
        { "created", modified },
        { "modified", modified } }));
}

std::string mimeTypeForData (const std::filesystem::path& file)
{
    const auto ext = cb::lowerExtension (file);
    if (ext == "jpg" || ext == "jpeg") return "image/jpeg";
    if (ext == "gif") return "image/gif";
    if (ext == "bmp") return "image/bmp";
    if (ext == "webp") return "image/webp";
    if (ext == "ttf") return "font/ttf";
    if (ext == "otf") return "font/otf";
    if (ext == "woff") return "font/woff";
    if (ext == "woff2") return "font/woff2";
    if (ext == "svg") return "image/svg+xml";
    if (ext == "json" || ext == "conspire" || ext == "conspirepkg") return "application/json";
    return "image/png";
}

void Session::requestFileData (const cv::Value& payload)
{
    const auto requestId = text (payload, "requestId");
    const auto file = absolutePath (text (payload, "filePath"));
    if (file.empty())
        return;

    if (! access.canRead (file))
    {
        bridge.emit ("fileData", cv::Value (cv::Object {
            { "requestId", requestId },
            { "error", "File access denied. Select this file using Open or Browse first." } }));
        return;
    }

    auto bytes = cb::readFile (file);
    if (! bytes)
        return;

    const auto mimeType = mimeTypeForData (file);
    bridge.emit ("fileData", cv::Value (cv::Object {
        { "requestId", requestId },
        { "mimeType", mimeType },
        { "byteSize", static_cast<long long> (bytes->size()) },
        { "data", "data:" + mimeType + ";base64," + cb::toBase64 (*bytes) } }));
}

} // namespace conspire
