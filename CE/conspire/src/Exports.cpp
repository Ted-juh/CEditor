#include "Exports.h"

#include "cb/Files.h"
#include "cv/Json.h"

#include <algorithm>
#include <cstdlib>
#include <random>
#include <system_error>
#include <vector>

namespace conspire
{
namespace fs = std::filesystem;

namespace
{
std::string text (const cv::Value& payload, const char* key)
{
    auto* v = payload.find (key);
    return v != nullptr && v->isString() ? v->asString() : std::string();
}

std::string trimmed (std::string s)
{
    while (! s.empty() && (s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
    std::size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t')) ++start;
    return s.substr (start);
}

std::string safeName (std::string name)
{
    for (auto& c : name)
        if (std::string ("\\/:*?\"<>|").find (c) != std::string::npos || static_cast<unsigned char> (c) < 32) c = '_';
    name = trimmed (name);
    return name.empty() ? std::string ("Panel") : name;
}

// A panel saved in the system temp folder can have the same name as the
// export. Reserve a new directory before writing anything, even across apps.
fs::path exportFolder()
{
    std::error_code error;
    const auto root = fs::temp_directory_path (error);
    if (error) return {};
    std::mt19937_64 random { std::random_device{}() };
    for (int attempt = 0; attempt < 8; ++attempt)
    {
        const auto folder = root / ("conspire-export-" + std::to_string (random()));
        if (fs::create_directory (folder, error)) return folder;
        if (error && error != std::errc::file_exists) break;
    }
    return {};
}

void removeExportInput (const fs::path& file)
{
    std::error_code ignored;
    fs::remove (file, ignored);
    fs::remove (file.parent_path(), ignored);
}

std::string quoteForLog (const std::string& arg)
{
    return arg.find (' ') == std::string::npos ? arg : "\"" + arg + "\"";
}

const std::string resultTag = "EXPORT-RESULT ";
} // namespace

fs::path Exports::sourceRoot()
{
    std::error_code e;
    auto hasExporter = [&] (const fs::path& d) { return ! d.empty() && fs::is_regular_file (d / "tools" / "scripts" / "export-panel-vst3.mjs", e); };
    for (auto folder = cb::programFolder(); ! folder.empty(); folder = folder.parent_path())
    {
        if (hasExporter (folder)) return folder;
        if (folder == folder.parent_path()) break;
    }
   #if defined(CONSPIRE_SOURCE_ROOT)
    if (hasExporter (cb::pathFromUtf8 (CONSPIRE_SOURCE_ROOT))) return cb::pathFromUtf8 (CONSPIRE_SOURCE_ROOT);
   #endif
    if (hasExporter (fs::current_path (e))) return fs::current_path (e);
    return {};
}

fs::path Exports::installedTemplates()
{
    std::error_code e;
    const auto dir = cb::programFolder();
    for (const auto& base : { dir, dir.parent_path() })
        if (! base.empty() && fs::is_directory (base / "templates", e)
            && fs::is_regular_file (base / "tools" / "scripts" / "export-panel-template.mjs", e))
            return base / "templates";
    return {};
}

bool Exports::isExportOutput (const fs::path& file)
{
    std::error_code e;
    const auto asked = fs::weakly_canonical (file, e);
    if (e || ! file.is_absolute())
        return false;
    std::vector<fs::path> folders { cb::dataFolder ("CONspire") / "Exports" };
    if (const auto root = sourceRoot(); ! root.empty())
        folders.push_back (root / "export-out");
    for (const auto& folder : folders)
    {
        const auto base = fs::weakly_canonical (folder, e);
        if (e || base.empty())
            continue;
        const auto [inBase, inAsked] = std::mismatch (base.begin(), base.end(), asked.begin(), asked.end());
        if (inBase == base.end())
            return true;
    }
    return false;
}

fs::path Exports::findNode()
{
    std::error_code e;
   #if defined(_WIN32)
    const char* nodeName = "node.exe";
   #else
    const char* nodeName = "node";
   #endif
    const auto dir = cb::programFolder();
    for (const auto& base : { dir, dir.parent_path() })
        if (fs::is_regular_file (base / "tools" / "node" / nodeName, e))
            return base / "tools" / "node" / nodeName;
    if (auto onPath = cb::findOnPath ("node"); ! onPath.empty())
        return onPath;
   #if defined(_WIN32)
    for (const char* p : { "C:\\Program Files\\nodejs\\node.exe", "C:\\Program Files (x86)\\nodejs\\node.exe" })
        if (fs::is_regular_file (p, e)) return p;
   #endif
    return {};
}

Exports::Exports (Bridge& b) : bridge (b)
{
    bridge.on ("buildVst3", [this] (const cv::Value& payload) { buildVst3 (payload); });
    bridge.on ("toolchainStatus", [this] (const cv::Value&) { toolchainStatus(); });
    bridge.on ("provisionToolchains", [this] (const cv::Value& payload) { runToolchains (payload, "ensure"); });
    bridge.on ("removeToolchains", [this] (const cv::Value& payload) { runToolchains (payload, "remove"); });
    // Ending a job ends the build tools and compilers it started too (cb::ChildProcess::kill).
    // The job's own last event (buildComplete, toolchainDone) follows from poll(), as for any end.
    bridge.on ("cancelBuild", [this] (const cv::Value&) { if (build) build->process.kill(); });
    bridge.on ("cancelToolchains", [this] (const cv::Value&) { if (toolchain) toolchain->process.kill(); });
}

void Exports::buildVst3 (const cv::Value& payload)
{
    auto fail = [this] (const std::string& message)
    {
        bridge.emit ("buildComplete", cv::Value (cv::Object { { "ok", false }, { "code", -1 }, { "message", message }, { "path", "" } }));
    };
    if (build && build->process.isRunning())
        return fail ("A build is already running.");

    // An installed CONspire exports from its ready-built templates (no compiler on the machine);
    // a source tree compiles the panel's own player.
    const auto installed = installedTemplates();
    const auto root = installed.empty() ? sourceRoot() : installed.parent_path();
    if (root.empty())
        return fail ("The exporter was not found: this install has neither templates/ nor tools/scripts/export-panel-vst3.mjs.");
    const auto node = findNode();
    if (node.empty())
        return fail ("Node.js was not found. Reinstall CONspire (it bundles Node) or install Node.js, then start CONspire again.");

    auto productName = trimmed (text (payload, "productName"));
    if (productName.empty()) productName = "Panel";
    auto panelText = text (payload, "data");
    if (exportStamp)
    {
        // Free or Pro, in the panel the player loads: a Free export shows "Made with CONspire"
        // each time it opens; a Pro one shows nothing and carries the order number of its licence.
        cv::Value panel;
        try { panel = cv::parse (panelText); }
        catch (...) {}
        if (! panel.isObject())
            return fail ("The panel to export could not be read.");
        panel.asObject().set ("exportEdition", exportStamp());
        panelText = cv::write (panel);
    }
    const auto folder = exportFolder();
    if (folder.empty()) return fail ("Could not create a temporary export folder.");
    const auto panelFile = folder / cb::pathFromUtf8 (safeName (productName) + ".conspire");
    if (! cb::writeFileAtomically (panelFile, panelText))
    {
        removeExportInput (panelFile);
        return fail ("Could not write the temporary panel file: " + cb::utf8FromPath (panelFile));
    }

    exportResult.clear();
    std::vector<std::string> command;
    if (! installed.empty())
    {
        defaultExportPath = cb::dataFolder ("CONspire") / "Exports" / cb::pathFromUtf8 (safeName (productName));
        std::error_code e;
        fs::create_directories (defaultExportPath, e);
        command = { cb::utf8FromPath (node), cb::utf8FromPath (root / "tools" / "scripts" / "export-panel-template.mjs"),
                    cb::utf8FromPath (panelFile), text (payload, "guid"),
                    "--templates", cb::utf8FromPath (installed), "--out", cb::utf8FromPath (defaultExportPath) };
    }
    else
    {
        defaultExportPath = root / "export-out";
        command = { cb::utf8FromPath (node), cb::utf8FromPath (root / "tools" / "scripts" / "export-panel-vst3.mjs"),
                    cb::utf8FromPath (panelFile), text (payload, "guid"), productName };
    }
    build = std::make_unique<Job>();
    build->progressEvent = "buildProgress";
    build->filter = [this] (const std::string& line)
    {
        if (line.rfind (resultTag, 0) != 0) return true;
        exportResult = line.substr (resultTag.size());
        return false;
    };
    build->finished = [this, panelFile] (int code)
    {
        removeExportInput (panelFile);
        std::string path = cb::utf8FromPath (defaultExportPath);
        if (! exportResult.empty())
            try
            {
                const auto r = cv::parse (exportResult);
                for (const char* key : { "vst3", "clap", "standalone", "outDir" })
                    if (auto p = text (r, key); ! p.empty()) { path = p; break; }
            }
            catch (...) {}
        bridge.emit ("buildComplete", cv::Value (cv::Object {
            { "ok", code == 0 }, { "code", code },
            { "message", code == 0 ? std::string ("Export complete.") : "Build failed (exit code " + std::to_string (code) + ")." },
            { "path", code == 0 ? path : std::string() } }));
    };

    std::string shown = "$";
    for (const auto& a : command) shown += " " + quoteForLog (a);
    bridge.emit ("buildProgress", cv::Value (cv::Object { { "line", shown } }));
    if (! build->process.start (command, root))
    {
        removeExportInput (panelFile);
        build.reset();
        fail ("The exporter could not be started.");
    }
}

void Exports::runToolchains (const cv::Value& payload, const char* subcommand)
{
    auto done = [this] (bool ok, int code) { bridge.emit ("toolchainDone", cv::Value (cv::Object { { "ok", ok }, { "code", code } })); };
    if (toolchain && toolchain->process.isRunning())
        return done (false, -1);

    std::vector<std::string> languages;
    if (auto* list = payload.find ("languages"); list != nullptr && list->isArray())
        for (const auto& v : list->asArray())
            if (v.isString()) languages.push_back (v.asString());
    const auto node = findNode();
    const auto script = sourceRoot() / "tools" / "toolchains" / "languages.mjs";
    std::error_code e;
    if (languages.empty() || node.empty() || ! fs::is_regular_file (script, e))
        return done (false, -1);

    std::vector<std::string> command { cb::utf8FromPath (node), cb::utf8FromPath (script), subcommand };
    command.insert (command.end(), languages.begin(), languages.end());
    toolchain = std::make_unique<Job>();
    toolchain->progressEvent = "toolchainProgress";
    toolchain->finished = [done] (int code) { done (code == 0, code); };
    std::string shown = "$";
    for (const auto& a : command) shown += " " + quoteForLog (a);
    bridge.emit ("toolchainProgress", cv::Value (cv::Object { { "line", shown } }));
    if (! toolchain->process.start (command))
    {
        toolchain.reset();
        done (false, -1);
    }
}

void Exports::toolchainStatus()
{
    const auto node = findNode();
    const auto script = sourceRoot() / "tools" / "toolchains" / "languages.mjs";
    std::error_code e;
    if (node.empty() || ! fs::is_regular_file (script, e))
    {
        bridge.emit ("toolchainStatus", cv::Value (cv::Object { { "nodeMissing", node.empty() }, { "languages", cv::Array {} } }));
        return;
    }
    if (status && status->process.isRunning())
        return; // the answer on its way answers this one too
    statusOutput.clear();
    status = std::make_unique<Job>();
    status->filter = [this] (const std::string& line) { statusOutput += line + "\n"; return false; };
    status->finished = [this] (int code)
    {
        try
        {
            auto parsed = cv::parse (statusOutput);
            if (parsed.isObject()) return bridge.emit ("toolchainStatus", parsed);
        }
        catch (...) {}
        // Ended at its deadline, or wrote something that is not the answer: the page is told so
        // under the event it asked for, and is not left with a request nothing ever answers.
        const auto why = "The toolchain status could not be read (exit code " + std::to_string (code) + ").";
        if (bridge.log) bridge.log (why);
        bridge.emit ("toolchainStatus", cv::Value (cv::Object { { "error", why }, { "nodeMissing", false },
                                                                { "languages", cv::Array {} } }));
    };
    // It only looks at what is installed, and the page shows nothing while it waits. A status
    // that never came back would also keep every later request from being asked at all.
    status->deadline = std::chrono::steady_clock::now() + std::chrono::seconds (60);
    if (! status->process.start ({ cb::utf8FromPath (node), cb::utf8FromPath (script), "status" }))
        status.reset();
}

bool Exports::pump (std::unique_ptr<Job>& job)
{
    if (! job) return false;
    job->pending += job->process.read();
    bool running = job->process.isRunning();
    if (running && job->deadline && std::chrono::steady_clock::now() > *job->deadline)
    {
        job->deadline.reset();
        job->process.kill();
        running = job->process.isRunning();
    }
    if (! running) job->pending += job->process.read();
    for (std::size_t nl; (nl = job->pending.find ('\n')) != std::string::npos || (! running && ! job->pending.empty()); )
    {
        auto line = trimmed (nl == std::string::npos ? job->pending : job->pending.substr (0, nl));
        job->pending = nl == std::string::npos ? std::string() : job->pending.substr (nl + 1);
        if (line.empty()) continue;
        if (job->filter && ! job->filter (line)) continue;
        if (! job->progressEvent.empty())
            bridge.emit (job->progressEvent, cv::Value (cv::Object { { "line", line } }));
    }
    if (running) return true;
    auto finished = std::move (job->finished);
    const int code = job->process.exitCode().value_or (-1);
    job.reset();
    if (finished) finished (code);
    return false;
}

void Exports::poll()
{
    pump (build);
    pump (toolchain);
    pump (status);
}

} // namespace conspire
