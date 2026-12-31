#include "Session.h"
#include "ComponentLibrary.h"

#include "cb/Files.h"
#include "cv/Json.h"

#include <algorithm>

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

    std::string legalFileName (std::string name);
}

Session::Session (Bridge& b, std::filesystem::path folder, Host h)
    : bridge (b), settingsFile (folder / "settings.json"), host (std::move (h)), dataFolder (std::move (folder)),
      scriptFiles ([this] (const DialogRequest& r) { return host.chooseFiles ? host.chooseFiles (r) : std::vector<std::filesystem::path> {}; })
{
    loadSettings();

    // Free or Pro, and what an export is stamped with (Licence.h).
    licence = std::make_unique<Licence> (bridge, dataFolder / "licence", host.licencePublicKey);
    exports.exportStamp = [this] { return licence->exportStamp(); };

    // ce.osc: one script command for the panel's OSC transport. The answer comes back under the
    // page's requestId; what arrives later comes as "oscMessage".
    bridge.on ("oscCommand", [this] (const cv::Value& payload) { oscCommand (payload); });

    // A picture of text in a font the web view could not load. The old program drew it with the old framework's
    // graphics; this one has no font renderer of its own, so it says so, and the page shows the
    // text in its own fallback font.
    bridge.on ("renderFontPreview", [this] (const cv::Value& payload)
    {
        auto* id = payload.find ("requestId");
        bridge.emit ("fontPreviewRendered", cv::Value (cv::Object { { "requestId", id != nullptr ? *id : cv::Value() },
                                                                   { "error", "this font cannot be drawn here" } }));
    });

    // MIDI and the device profiles: the service answers its own events (DeviceService::events()).
    if (host.midi)
    {
        std::string problem;
        midi = host.midi (cm::MidiSystem::defaultApi(), "CONspire", {}, problem);
        if (! midi)
        {
            if (bridge.log) bridge.log ("no MIDI: " + problem);
            // Profile editing and the simulated synth also use DeviceService.
            midi = cm::MidiSystem::offline();
        }
    }
    if (midi)
    {
        devices = std::make_unique<device::DeviceService> (*midi, [this] (const std::string& name, const cv::Value& value)
                                                           { bridge.emit (name, value); });
        devices->loadProfiles (host.bundledProfiles);
        const auto userProfiles = host.userProfiles.empty() ? dataFolder / "profiles" : host.userProfiles;
        devices->setUserProfilesFolder (userProfiles);
        devices->loadProfiles (userProfiles);
        for (auto& name : device::DeviceService::events())
            if (name != "importDeviceProfile")
                bridge.on (name, [this, name] (const cv::Value& payload) { devices->handle (name, payload); });
        // The page asks for a file; the service is handed its text.
        bridge.on ("importDeviceProfile", [this] (const cv::Value& payload)
        {
            auto request = payload.isObject() ? payload : cv::Value (cv::Object {});
            if (request.find ("source") == nullptr)
            {
                const auto file = chooseOne (openRequest ("Import Device Profile", { { "Device profiles", { ".mo-device.json", ".json" } } }));
                if (file.empty()) return;
                auto text = cb::readFile (file);
                if (! text) return;
                request.asObject().set ("source", *text);
            }
            devices->handle ("importDeviceProfile", request);
        });
    }

    // ce.file: the files a panel's scripts may reach, only by dialog (ScriptFiles.h).
    bridge.on ("scriptFile", [this] (const cv::Value& payload) { bridge.emit ("scriptFileResult", scriptFiles.handle (payload)); });

    // Third-party scripting modules (ce.ext.*): .cemodule files in the data folder, one copy for every
    // panel. Whether a manifest is a legal module is the page's call; these only list, store and delete.
    bridge.on ("listScriptModules", [this] (const cv::Value&) { emitScriptModules(); });
    bridge.on ("installScriptModule", [this] (const cv::Value& payload)
    {
        auto* manifest = payload.find ("manifest");
        auto* id = manifest != nullptr ? manifest->find ("id") : nullptr;
        if (id == nullptr || ! id->isString() || id->asString().empty()) return;
        storeScriptModule (id->asString(), cv::write (*manifest));
        emitScriptModules();
    });
    bridge.on ("removeScriptModule", [this] (const cv::Value& payload)
    {
        auto* id = payload.find ("id");
        if (id == nullptr || ! id->isString() || id->asString().empty()) return;
        std::error_code ignored;
        std::filesystem::remove (scriptModulesFolder() / cb::pathFromUtf8 (legalFileName (id->asString()) + ".cemodule"), ignored);
        emitScriptModules();
    });
    bridge.on ("importScriptModule", [this] (const cv::Value&)
    {
        const auto file = chooseOne (openRequest ("Install Scripting Module", { { "Scripting modules", { ".cemodule", ".json" } } }));
        if (! file.empty())
            if (auto text = cb::readFile (file))
                try
                {
                    // Copied in under its declared id, so the name can never disagree with what it holds.
                    const auto manifest = cv::parse (*text);
                    if (auto* id = manifest.find ("id"); id != nullptr && id->isString() && ! id->asString().empty())
                        storeScriptModule (id->asString(), *text);
                }
                catch (...) {} // not JSON: the page reports what is missing
        emitScriptModules();
    });

    // The page's performance logging. The old program also watched its own thread for stalls; the
    // page's own timers are what is left, and they need nothing from here.
    bridge.on ("setPerfDebugEnabled", [this] (const cv::Value& payload) { perfDebug = payload.isBool() && payload.asBool(); });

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

    bridge.on ("savePanelAs", [this] (const cv::Value& p) { savePanelAs (p); });
    bridge.on ("openPanel", [this] (const cv::Value&) { openPanel(); });
    bridge.on ("saveScriptWorkspaceAs", [this] (const cv::Value& p) { saveScriptWorkspace (p, true); });
    bridge.on ("saveScriptWorkspace", [this] (const cv::Value& p) { saveScriptWorkspace (p, false); });
    bridge.on ("openScriptWorkspace", [this] (const cv::Value&)
    {
        const auto file = chooseOne (openRequest ("Open Script Workspace",
                                       { { "Script workspaces", { ".cescript.json", ".json" } } }));
        if (! file.empty())
        {
            access.grantDocument (file);
            openScriptWorkspace (file, cb::utf8FromPath (file));
        }
    });
    bridge.on ("openScriptWorkspaceFile", [this] (const cv::Value& p)
    {
        const auto filePath = text (p, "filePath");
        const auto file = absolutePath (filePath);
        if (! file.empty() && access.canRead (file))
            openScriptWorkspace (file, filePath);
    });
    bridge.on ("savePanelPackageAs", [this] (const cv::Value& p) { savePanelPackageAs (p); });
    bridge.on ("openPanelPackage", [this] (const cv::Value&) { openPanelPackage(); });
    bridge.on ("saveTypedDocumentAs", [this] (const cv::Value& p) { saveTypedDocument (p, true); });
    bridge.on ("saveTypedDocument", [this] (const cv::Value& p) { saveTypedDocument (p, false); });
    bridge.on ("openTypedDocument", [this] (const cv::Value& p) { openTypedDocument (p); });
    bridge.on ("savePictureAs", [this] (const cv::Value& p) { savePictureAs (p); });
    bridge.on ("browseImage", [this] (const cv::Value& p) { browseImage (p); });
    bridge.on ("importFonts", [this] (const cv::Value&) { importFonts(); });
    // The component library on disk, which Forger saves to (ComponentLibrary.h).
    bridge.on ("listComponentLibrary", [this] (const cv::Value&)
    {
        bridge.emit ("componentLibrary", listComponentLibrary (componentLibraryFolder (dataFolder)));
    });
    bridge.on ("revealFile", [this] (const cv::Value& p)
    {
        // Only a file the page may read, or something an export wrote: the file manager is asked
        // to show it, and on some systems showing a path it was not meant to see starts a program.
        if (auto file = absolutePath (text (p, "filePath")); ! file.empty() && host.reveal
            && (access.canRead (file) || Exports::isExportOutput (file)))
            host.reveal (file);
    });
    bridge.on ("setInterfaceZoom", [this] (const cv::Value& p)
    {
        double factor = 1.0;
        if (auto* f = p.find ("factor"); f != nullptr && f->isNumber())
            factor = f->asNumber();
        if (host.setZoom)
            host.setZoom (factor < 0.5 ? 0.5 : factor > 2.0 ? 2.0 : factor);
    });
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

void Session::setProgramSetting (const std::string& key, cv::Value value)
{
    settings.set (key, std::move (value));
    saveSettings();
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
    // Every path kept here is granted as a document at the next start (loadSettings), so the page
    // may list only what it may already read: a document the person opened or saved.
    cv::Array paths;
    if (payload.isArray())
        for (auto& v : payload.asArray())
            if (v.isString())
                if (auto file = absolutePath (v.asString()); ! file.empty() && access.canRead (file))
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
        if (! quitPending || generation != quitGeneration)
            return;
        // No answer: the page is stuck or gone, and the person wants out. Or it is only busy (a
        // large panel being saved), and quitting now would lose their work without a word: so
        // where there is somebody to ask, they decide.
        if (! host.askYesNo)
            return host.quitNow();
        host.askYesNo ("CONspire", "The window is not answering. Quit anyway? Changes that are not saved would be lost.",
                       "Quit", "Keep waiting", [this, generation] (bool quit)
        {
            if (! quitPending || generation != quitGeneration)
                return;   // the page answered while the question was open
            quitPending = false;
            if (quit)
                host.quitNow();
            else
                ++quitGeneration;   // the close button asks afresh
        });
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

    // A read-only file, a full disk, a folder that went away or a path that names no file must
    // not look like a save, and must not go unanswered either: the editor clears the panel's
    // modified mark on ok.
    const bool ok = ! file.empty() && access.canWrite (file) && cb::writeFileAtomically (file, text (payload, "data"));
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

    if (file.empty() || ! access.canRead (file))
    {
        bridge.emit ("fileData", cv::Value (cv::Object {
            { "requestId", requestId },
            { "error", "File access denied. Select this file using Open or Browse first." } }));
        return;
    }

    auto bytes = cb::readFile (file);
    if (! bytes)
    {
        // Gone, or not readable any more: answered, so the page does not wait on it.
        bridge.emit ("fileData", cv::Value (cv::Object {
            { "requestId", requestId },
            { "error", "The file could not be read." } }));
        return;
    }

    const auto mimeType = mimeTypeForData (file);
    bridge.emit ("fileData", cv::Value (cv::Object {
        { "requestId", requestId },
        { "mimeType", mimeType },
        { "byteSize", static_cast<long long> (bytes->size()) },
        { "data", "data:" + mimeType + ";base64," + cb::toBase64 (*bytes) } }));
}

namespace
{
    std::string stem (const std::filesystem::path& file, const std::string& suffix)
    {
        auto name = cb::utf8FromPath (file.filename());
        if (name.size() > suffix.size())
        {
            auto tail = name.substr (name.size() - suffix.size());
            for (auto& c : tail) if (c >= 'A' && c <= 'Z') c = char (c - 'A' + 'a');
            if (tail == suffix)
                return name.substr (0, name.size() - suffix.size());
        }
        return cb::utf8FromPath (file.stem());
    }

    struct TypedKind { const char* id; const char* title; const char* suffix; };
    // The page names a kind, never a pattern or a folder, and only these exist.
    constexpr TypedKind typedKinds[] = {
        { "ctrl49Screen",    "CTRL49 Screen",    ".assignment.json" }, // the file the CTRL49 bridge loads
        { "animationPreset", "Animation Preset", ".mo-anim" },
        { "scenePreset",     "Scene Preset",     ".cescene" },
    };
    const TypedKind* typedKind (const std::string& id)
    {
        for (auto& k : typedKinds)
            if (id == k.id)
                return &k;
        return nullptr;
    }

    // A name the person typed, made safe to be a file name on every system.
    std::string legalFileName (std::string name)
    {
        for (auto& c : name)
            if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|'
                || static_cast<unsigned char> (c) < 32)
                c = '_';
        while (! name.empty() && (name.back() == ' ' || name.back() == '.'))
            name.pop_back();
        return name;
    }
}

std::filesystem::path withSuffix (const std::filesystem::path& file, const std::string& suffix)
{
    auto name = cb::utf8FromPath (file.filename());
    auto lower = name;
    for (auto& c : lower) if (c >= 'A' && c <= 'Z') c = char (c - 'A' + 'a');
    if (lower.size() >= suffix.size() && lower.compare (lower.size() - suffix.size(), suffix.size(), suffix) == 0)
        return file;
    // "Lead.json" for ".assignment.json": the dialog added the last part of the suffix itself.
    if (const auto last = suffix.rfind ('.'); last != 0 && last != std::string::npos)
    {
        const auto tail = suffix.substr (last);
        if (lower.size() > tail.size() && lower.compare (lower.size() - tail.size(), tail.size(), tail) == 0)
            name.resize (name.size() - tail.size());
    }
    return file.parent_path() / cb::pathFromUtf8 (name + suffix);
}

std::filesystem::path Session::chooseOne (const DialogRequest& request)
{
    if (! host.chooseFiles)
        return {};
    auto chosen = host.chooseFiles (request);
    return chosen.empty() ? std::filesystem::path() : chosen.front();
}

void Session::savePanelAs (const cv::Value& payload)
{
    auto file = chooseOne (saveRequest ("Save Panel As", { { "Panels", { ".conspire" } } }));
    if (file.empty())
        return;
    file = withSuffix (file, ".conspire");
    access.grantDocument (file);
    // Reported, not dropped: the editor clears the modified mark on this event.
    bridge.emit ("panelSaved", cv::Value (cv::Object {
        { "panelId", text (payload, "panelId") },
        { "filePath", cb::utf8FromPath (file) },
        { "name", stem (file, ".conspire") },
        { "ok", cb::writeFileAtomically (file, text (payload, "data")) } }));
}

void Session::openPanel()
{
    const auto file = chooseOne (openRequest ("Open Panel", { { "Panels", { ".conspire" } } }));
    std::error_code error;
    if (file.empty() || ! std::filesystem::is_regular_file (file, error))
        return;
    access.grantDocument (file);
    bridge.emit ("panelOpened", cv::Value (cv::Object {
        { "filePath", cb::utf8FromPath (file) },
        { "name", stem (file, ".conspire") },
        { "byteSize", static_cast<long long> (std::filesystem::file_size (file, error)) },
        { "deferredData", true } }));
}

void Session::saveScriptWorkspace (const cv::Value& payload, bool askWhere)
{
    const std::string suffix = ".cescript.json";
    std::filesystem::path file;
    if (askWhere)
    {
        file = chooseOne (saveRequest ("Save Script Workspace As", { { "Script workspaces", { suffix } } }));
        if (file.empty())
            return;
        file = withSuffix (file, suffix);
        access.grantDocument (file);
    }
    else
    {
        file = absolutePath (text (payload, "filePath"));
    }
    // A path that names no file is a save that failed, and is answered as one.
    const bool ok = ! file.empty() && (askWhere || access.canWrite (file)) && cb::writeFileAtomically (file, text (payload, "data"));
    bridge.emit ("scriptWorkspaceSaved", cv::Value (cv::Object {
        { "documentId", text (payload, "documentId") },
        { "filePath", askWhere ? cb::utf8FromPath (file) : text (payload, "filePath") },
        { "name", stem (file, suffix) },
        { "ok", ok } }));
}

void Session::openScriptWorkspace (const std::filesystem::path& file, const std::string& filePath)
{
    auto data = cb::readFile (file);
    if (! data)
        return;
    bridge.emit ("scriptWorkspaceOpened", cv::Value (cv::Object {
        { "filePath", filePath },
        { "name", stem (file, ".cescript.json") },
        { "byteSize", static_cast<long long> (data->size()) },
        { "data", *data } }));
}

void Session::savePanelPackageAs (const cv::Value& payload)
{
    auto name = legalFileName (text (payload, "suggestedName"));
    auto file = chooseOne (saveRequest ("Save Panel Package As", { { "Panel packages", { ".conspirepkg" } } },
                             name.empty() ? std::string ("Panel.conspirepkg") : name + ".conspirepkg"));
    if (file.empty())
        return;
    file = withSuffix (file, ".conspirepkg");
    bridge.emit ("panelPackageSaved", cv::Value (cv::Object {
        { "filePath", cb::utf8FromPath (file) },
        { "name", stem (file, ".conspirepkg") },
        { "ok", cb::writeFileAtomically (file, text (payload, "data")) } }));
}

void Session::openPanelPackage()
{
    const auto file = chooseOne (openRequest ("Open Panel Package", { { "Panel packages", { ".conspirepkg" } } }));
    std::error_code error;
    if (file.empty() || ! std::filesystem::is_regular_file (file, error))
        return;
    access.grantRead (file); // read back through requestFileData
    bridge.emit ("panelPackageOpened", cv::Value (cv::Object {
        { "filePath", cb::utf8FromPath (file) },
        { "name", stem (file, ".conspirepkg") },
        { "byteSize", static_cast<long long> (std::filesystem::file_size (file, error)) } }));
}

void Session::saveTypedDocument (const cv::Value& payload, bool askWhere)
{
    const auto requestId = text (payload, "requestId");
    auto answer = [&] (bool ok, bool cancelled, const std::filesystem::path& file, const std::string& data = {})
    {
        cv::Object o { { "requestId", requestId }, { "ok", ok }, { "cancelled", cancelled },
                       { "filePath", file.empty() ? std::string() : cb::utf8FromPath (file) },
                       { "name", file.empty() ? std::string() : cb::utf8FromPath (file.filename()) } };
        if (! data.empty())
            o.set ("data", data);
        bridge.emit ("typedDocumentResult", cv::Value (std::move (o)));
    };

    const auto* kind = typedKind (text (payload, "kind"));
    if (kind == nullptr)
    {
        answer (false, false, {});
        return;
    }

    std::filesystem::path file;
    if (askWhere)
    {
        const auto suggested = legalFileName (text (payload, "suggestedName"));
        file = chooseOne (saveRequest (std::string ("Save ") + kind->title + " As", { { kind->title, { kind->suffix } } },
                            suggested.empty() ? std::string()
                                              : cb::utf8FromPath (withSuffix (cb::pathFromUtf8 (suggested), kind->suffix).filename())));
        if (file.empty())
        {
            answer (false, true, {});
            return;
        }
        file = withSuffix (file, kind->suffix);
        access.grantDocument (file);
    }
    else
    {
        file = absolutePath (text (payload, "filePath"));
        if (file.empty() || ! access.canWrite (file))
        {
            answer (false, false, file);
            return;
        }
    }
    answer (cb::writeFileAtomically (file, text (payload, "data")), false, file);
}

void Session::openTypedDocument (const cv::Value& payload)
{
    const auto requestId = text (payload, "requestId");
    const auto* kind = typedKind (text (payload, "kind"));
    auto answer = [&] (bool ok, bool cancelled, const std::filesystem::path& file, const std::string& data = {})
    {
        cv::Object o { { "requestId", requestId }, { "ok", ok }, { "cancelled", cancelled },
                       { "filePath", file.empty() ? std::string() : cb::utf8FromPath (file) },
                       { "name", file.empty() ? std::string() : cb::utf8FromPath (file.filename()) } };
        if (! data.empty())
            o.set ("data", data);
        bridge.emit ("typedDocumentResult", cv::Value (std::move (o)));
    };
    if (kind == nullptr)
    {
        answer (false, false, {});
        return;
    }
    const auto file = chooseOne (openRequest (std::string ("Open ") + kind->title, { { kind->title, { kind->suffix } } }));
    if (file.empty())
    {
        answer (false, true, {});
        return;
    }
    auto data = cb::readFile (file);
    if (! data)
    {
        answer (false, false, file);
        return;
    }
    access.grantDocument (file);
    answer (true, false, file, *data);
}

void Session::savePictureAs (const cv::Value& payload)
{
    auto answer = [this] (bool ok, bool cancelled, const std::string& path)
    {
        bridge.emit ("pictureSaved", cv::Value (cv::Object { { "ok", ok }, { "cancelled", cancelled }, { "filePath", path } }));
    };

    auto data = text (payload, "data");
    if (auto comma = data.find (','); data.rfind ("data:", 0) == 0 && comma != std::string::npos)
        data.erase (0, comma + 1); // a data: URL or bare base64, either is fine
    const auto bytes = cb::fromBase64 (data);
    if (! bytes || bytes->empty())
    {
        answer (false, false, {});
        return;
    }

    const auto name = legalFileName (text (payload, "suggestedName"));
    auto file = chooseOne (saveRequest ("Save Picture As", { { "PNG pictures", { ".png" } } },
                             name.empty() ? std::string ("Panel.png") : name, StartFolder::pictures));
    if (file.empty())
    {
        answer (false, true, {});
        return;
    }
    file = withSuffix (file, ".png");
    answer (cb::writeFileAtomically (file, *bytes), false, cb::utf8FromPath (file));
}

void Session::browseImage (const cv::Value& payload)
{
    // The page may narrow the kinds ("*.png;*.svg"), and nothing else gets through.
    std::vector<std::string> suffixes;
    const auto patterns = text (payload, "patterns");
    std::size_t start = 0;
    while (start <= patterns.size())
    {
        auto end = patterns.find (';', start);
        auto part = patterns.substr (start, end == std::string::npos ? std::string::npos : end - start);
        if (part.size() > 2 && part.rfind ("*.", 0) == 0)
        {
            bool plain = true;
            for (char c : part.substr (2))
                plain = plain && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'));
            if (plain)
                suffixes.push_back (part.substr (1));
        }
        if (end == std::string::npos)
            break;
        start = end + 1;
    }
    if (suffixes.empty())
        suffixes = { ".png", ".jpg", ".jpeg", ".gif", ".bmp", ".svg", ".webp" };

    auto title = text (payload, "title");
    const auto file = chooseOne (openRequest (title.empty() ? std::string ("Choose a Picture") : title,
                                   { { "Pictures", suffixes } }, false, StartFolder::pictures));
    if (file.empty())
        return;
    access.grantRead (file);
    bridge.emit ("imageBrowsed", cv::Value (cv::Object { { "requestId", text (payload, "requestId") },
                                                         { "filePath", cb::utf8FromPath (file) } }));
}

void Session::importFonts()
{
    if (! host.chooseFiles)
        return;
    const auto files = host.chooseFiles (openRequest ("Import Fonts", { { "Fonts", { ".ttf", ".otf", ".woff", ".woff2" } } }, true));
    cv::Array fonts;
    std::error_code error;
    for (auto& file : files)
    {
        if (! std::filesystem::is_regular_file (file, error))
            continue;
        auto fileName = cb::utf8FromPath (file.filename());
        auto lower = fileName;
        for (auto& c : lower) if (c >= 'A' && c <= 'Z') c = char (c - 'A' + 'a');
        // A variable font says so in its name more often than not ("Inter-Variable", "…[wght]").
        const bool weights = lower.find ("variable") != std::string::npos || lower.find ("wght") != std::string::npos
                             || lower.find ("vf") != std::string::npos;
        access.grantRead (file);
        fonts.push_back (cv::Value (cv::Object { { "filePath", cb::utf8FromPath (file) }, { "fileName", fileName },
                                                 { "family", cb::utf8FromPath (file.stem()) },
                                                 { "supportsWeight", weights } }));
    }
    if (! fonts.empty())
        bridge.emit ("fontsImported", cv::Value (std::move (fonts)));
}

void Session::oscCommand (const cv::Value& payload)
{
    if (! osc)
    {
        osc = std::make_unique<co::OscService> ([this] (std::function<void()> work)
        {
            if (host.post) host.post (std::move (work));
            else work();
        });
        osc->grantsFile = dataFolder / "osc-grants.json";
        osc->emit = [this] (const std::string& name, const cv::Value& message) { bridge.emit (name, message); };
        osc->ask = [this] (const std::string& question, std::function<void (bool)> answer)
        {
            if (! host.askYesNo) return false; // nobody to ask: not taken for a no
            host.askYesNo ("Open Sound Control", question + "\n\nThe answer is kept on this computer, for this panel.",
                           "Allow", "Don't allow", std::move (answer));
            return true;
        };
    }
    auto field = [&] (const char* key) { auto* v = payload.find (key); return v != nullptr ? *v : cv::Value(); };
    bridge.emit ("oscCommandAnswered", cv::Value (cv::Object {
        { "requestId", field ("requestId") }, { "op", field ("op") }, { "answer", osc->command (payload) } }));
}

void Session::storeScriptModule (const std::string& id, const std::string& json)
{
    std::error_code ignored;
    std::filesystem::create_directories (scriptModulesFolder(), ignored);
    cb::writeFileAtomically (scriptModulesFolder() / cb::pathFromUtf8 (legalFileName (id) + ".cemodule"), json);
}

void Session::emitScriptModules()
{
    cv::Array modules;
    std::error_code ec;
    const auto dir = scriptModulesFolder();
    std::vector<std::filesystem::path> files;
    for (auto& entry : std::filesystem::directory_iterator (dir, ec))
        if (entry.is_regular_file (ec) && cb::lowerExtension (entry.path()) == "cemodule")
            files.push_back (entry.path());
    std::sort (files.begin(), files.end());
    for (auto& f : files)
    {
        cv::Value manifest;
        if (auto text = cb::readFile (f))
            try { manifest = cv::parse (*text); } catch (...) {}
        modules.push_back (cv::Value (cv::Object { { "path", cb::utf8FromPath (f) }, { "manifest", std::move (manifest) } }));
    }
    bridge.emit ("scriptModulesListed", cv::Value (cv::Object { { "modules", cv::Value (std::move (modules)) },
                                                               { "directory", cb::utf8FromPath (dir) } }));
}

} // namespace conspire
