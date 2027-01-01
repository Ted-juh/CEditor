#include "PluginScannerCoordinator.h"
#include "AudioUnitModule.h"
#include "ChildProcess.h"
#include "MiniXml.h"
#include "PluginSnapshotPath.h"
#include "WorkerHash.h"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <thread>

namespace conspire::host
{

namespace
{
    PluginClassRecord classFromPluginElement (const xml::Element& e,
                                              const fs::path& module)
    {
        PluginClassRecord c;
        c.ceId         = e.getStringAttribute ("ceId");
        c.formatName   = e.getStringAttribute ("format", "VST3");
        c.name         = e.getStringAttribute ("name");
        c.vendor       = e.getStringAttribute ("manufacturer");
        c.version      = e.getStringAttribute ("version");
        c.category     = e.getStringAttribute ("category");
        c.isInstrument = e.getBoolAttribute ("isInstrument");
        const auto snapshot = validatedVst3Snapshot (module, e.getStringAttribute ("ceSnapshot"));
        c.snapshotPath = snapshot.empty() ? std::string() : pathText (snapshot);
        c.descriptionXml = xml::toString (e);
        return c;
    }

    bool hasExtension (const fs::path& file, std::string_view extension)
    {
        return cb::lowerExtension (file) == extension;
    }
}

PluginScannerCoordinator::PluginScannerCoordinator (Options optionsToUse)
    : options (std::move (optionsToUse))
{
}

PluginScannerCoordinator::JobResult PluginScannerCoordinator::runOneJob (const std::string& modulePath)
{
    JobResult job;

    // Checked here because a process start cannot be trusted to report it: on POSIX the
    // fork succeeds and the exec fails in the child, so a missing worker would otherwise
    // masquerade as a module crash — and quarantine an innocent module.
    std::error_code fileError;
    if (! fs::is_regular_file (options.workerExecutable, fileError))
    {
        job.status = JobStatus::launchFailed;
        job.detail = "scanner worker not found: " + pathText (options.workerExecutable);
        return job;
    }

    StringList args;
    args.push_back (pathText (options.workerExecutable));
    args.push_back ("--scan");
    args.push_back (modulePath);

    ChildProcess child;
    if (! child.start (args, true))
    {
        job.status = JobStatus::launchFailed;
        job.detail = "could not start " + pathText (options.workerExecutable);
        return job;
    }

    // Drain while the worker is alive. Waiting first deadlocks on Windows when a module exposes
    // enough classes to fill the anonymous pipe: the child blocks writing while the parent blocks
    // waiting for it to exit. A watchdog kills genuinely hung workers so the blocking read below
    // always receives EOF.
    std::atomic<bool> readingFinished { false };
    std::atomic<bool> timedOut { false };
    std::thread watchdog ([&]
    {
        const auto deadline = cb::nowMs() + options.perModuleTimeoutMs;
        while (! readingFinished.load (std::memory_order_acquire))
        {
            std::this_thread::sleep_for (std::chrono::milliseconds (25));
            if (readingFinished.load (std::memory_order_acquire))
                return;
            if (cb::nowMs() >= deadline)
            {
                timedOut.store (true, std::memory_order_release);
                child.kill();
                return;
            }
        }
    });

    std::string output;
    char buffer[8192];
    for (;;)
    {
        const auto bytesRead = child.readProcessOutput (buffer, (int) sizeof (buffer));
        if (bytesRead <= 0)
            break;
        output.append (buffer, static_cast<size_t> (bytesRead));
    }

    readingFinished.store (true, std::memory_order_release);
    watchdog.join();
    child.waitForProcessToFinish (2000);

    if (timedOut.load (std::memory_order_acquire))
    {
        job.status = JobStatus::timedOut;
        job.detail = "no result within " + std::to_string (options.perModuleTimeoutMs) + " ms";
        return job;
    }

    const auto exitCode = (int) child.getExitCode();

    const auto parsed = xml::parse (output);
    const bool isScanResult = parsed.has_value() && parsed->hasTagName ("SCANRESULT");

    if (! isScanResult)
    {
        job.status = exitCode == 0 ? JobStatus::badOutput : JobStatus::crashed;
        job.detail = exitCode == 0 ? "unparseable scanner output"
                                   : "scanner exited with code " + std::to_string (exitCode);
        return job;
    }

    if (const auto* error = parsed->getChildByName ("ERROR"))
    {
        job.status = JobStatus::reportedError;
        job.detail = error->getStringAttribute ("message", "scan failed");
        return job;
    }

    if (exitCode != 0)
    {
        job.status = JobStatus::crashed;
        job.detail = "scanner exited with code " + std::to_string (exitCode);
        return job;
    }

    job.status = JobStatus::ok;
    job.result.modulePath = modulePath;
    for (const auto& plugin : parsed->children)
        if (plugin.hasTagName ("PLUGIN"))
            job.result.classes.push_back (classFromPluginElement (plugin, cb::pathFromUtf8 (modulePath)));

    return job;
}

PluginScannerCoordinator::ScanOutcome PluginScannerCoordinator::scanModules (const StringList& modulePaths,
                                                                             PluginCatalog& catalog, ScanScope scope)
{
    const auto log = [this] (const std::string& line)
    {
        if (options.log != nullptr)
            options.log (line);
    };

    ScanOutcome outcome;
    if (scope == ScanScope::allFolders)
        catalog.markMissingExcept (modulePaths);

    const auto marker = markerFile (options.markerDirectory);

    for (const auto& path : modulePaths)
    {
        if (options.shouldContinue != nullptr && ! options.shouldContinue())
        {
            log ("scan stopped before: " + path);
            break;
        }

        const auto* existing = catalog.findModule (path);
        if (existing != nullptr && existing->quarantined)
        {
            ++outcome.skippedQuarantined;
            continue;
        }

        // The architecture check (§17.1) happens before the fingerprint check, because it must
        // also run on a module that has not changed: what changed may be the host. It reads the
        // module's own files and never loads them, so it costs a directory walk and a header.
        // A module the system is asked for (the Audio Units) has no file to read: nothing declared.
        const auto architectures = txt::contains (systemModules(), path)
                                 ? StringList() : PluginCatalog::architecturesOf (cb::pathFromUtf8 (path));
        catalog.recordArchitectures (path, architectures);

        if (const auto* checked = catalog.findModule (path);
            checked != nullptr && ! checked->architectureSupported())
        {
            ++outcome.skippedUnsupported;
            log ("skipped, " + checked->unavailableReason() + ": " + path);
            continue;
        }

        const auto fingerprint = fingerprintOf (path);
        if (! catalog.needsRescan (path, fingerprint))
        {
            ++outcome.skippedUnchanged;
            continue;
        }

        // ported: `existing` may point into the catalogue's vector, which recordArchitectures
        // can grow; the failure count is read again here instead of through the old pointer.
        existing = catalog.findModule (path);
        const int priorFailures = existing != nullptr ? existing->failureCount : 0;

        log ("scanning: " + path);
        std::error_code directoryError;
        fs::create_directories (options.markerDirectory, directoryError);
        writeTextAtomically (marker, path);

        auto job = runOneJob (path);

        if (job.status == JobStatus::ok)
        {
            job.result.fingerprint = fingerprint;
            catalog.commitScanResult (job.result);
            ++outcome.scanned;
        }
        else
        {
            // A crash just cost a process; do not walk into it again unprompted. Reported errors
            // and garbage output get options.failuresBeforeQuarantine tries. So does a module that
            // did not answer in time, and at least one more pass whatever that option says: a
            // licence dialog on the first scan hid the plug-in until the user cleared it by hand.
            const bool quarantineNow = job.status == JobStatus::crashed
                                    || (job.status == JobStatus::timedOut
                                            ? priorFailures >= 1 && priorFailures + 1 >= options.failuresBeforeQuarantine
                                            : priorFailures + 1 >= options.failuresBeforeQuarantine);

            catalog.recordFailure (path, fingerprint, job.detail, quarantineNow);
            ++outcome.failed;
            log ("scan failed (" + job.detail + (quarantineNow ? "), quarantined: " : "): ") + path);
        }

        std::error_code removeError;
        fs::remove (marker, removeError);
    }

    return outcome;
}

fs::path PluginScannerCoordinator::markerFile (const fs::path& markerDirectory)
{
    return markerDirectory / "scan-active.marker";
}

std::string PluginScannerCoordinator::pendingMarkerModule (const fs::path& markerDirectory)
{
    const auto marker = markerFile (markerDirectory);
    std::error_code error;
    return fs::is_regular_file (marker, error) ? txt::trim (loadFileAsString (marker)) : std::string();
}

StringList PluginScannerCoordinator::enumerateVst3Candidates (const std::vector<fs::path>& roots)
{
    StringList found;

    // Recursive by hand rather than a wildcard iterator: a .vst3 can be a bundle DIRECTORY,
    // and the walk must record it and not descend into it.
    std::set<std::filesystem::path> ancestors;
    std::function<void (const fs::path&)> walk = [&] (const fs::path& dir)
    {
        std::error_code error;
        const auto absolute = std::filesystem::canonical (dir, error);
        if (error || !ancestors.insert(absolute).second)
            return;
        for (fs::directory_iterator it (dir, fs::directory_options::skip_permission_denied, error), end;
             ! error && it != end; it.increment (error))
        {
            const auto f = it->path();
            std::error_code entryError;
            const bool isDirectory = fs::is_directory (f, entryError);

            // HoSTage's own plug-in, for DAWs (../plugin): not an instrument for its own rack.
            if (f.stem() == "HoSTage" && (hasExtension (f, "vst3") || hasExtension (f, "clap") || hasExtension (f, "lv2")))
                continue;

            if (hasExtension (f, "vst3")
                || (isDirectory && hasExtension (f, "lv2"))
                // A .clap is one file on Linux and Windows, a bundle folder on macOS.
                || (! isDirectory && hasExtension (f, "clap"))
               #if defined (__APPLE__)
                || (isDirectory && hasExtension (f, "clap"))
               #endif
               )
            {
                // By its real path: one bundle reached through two folders (a scan folder holding
                // a link to /usr/lib/lv2/calf.lv2 beside the default /usr/lib/lv2) is one module,
                // not two records listing the same plug-ins twice.
                std::error_code realError;
                const auto real = fs::weakly_canonical (f, realError);
                found.push_back (pathText (realError || real.empty() ? f : real));
            }
            else if (isDirectory)
                walk (f);
        }
        ancestors.erase(absolute);
    };

    std::error_code error;
    for (const auto& root : roots)
        if (fs::is_directory (root, error))
            walk (root);

    std::sort (found.begin(), found.end());
    found.erase (std::unique (found.begin(), found.end()), found.end());
    return found;
}

StringList PluginScannerCoordinator::systemModules()
{
   #if defined (__APPLE__)
    return { audioUnitModule };
   #else
    return {};
   #endif
}

std::string PluginScannerCoordinator::fingerprintOf (const std::string& modulePath)
{
    if (modulePath != audioUnitModule)
        return PluginCatalog::fingerprintFor (cb::pathFromUtf8 (modulePath));

    // Every entry directly in the folders components are installed in, with its time: a unit
    // added, removed or updated changes it. Not their insides: a component's bundle is replaced
    // whole when it is updated, and its folder's time changes with it.
    std::vector<fs::path> folders { "/Library/Audio/Plug-Ins/Components", "/System/Library/Components",
                                    "/Applications" };
    const auto home = cb::pathFromEnvironment ("HOME");
    if (! home.empty())
        folders.push_back (home / "Library/Audio/Plug-Ins/Components");
    StringList lines;
    for (const auto& folder : folders)
    {
        std::error_code error;
        for (fs::directory_iterator it (folder, fs::directory_options::skip_permission_denied, error), end;
             ! error && it != end; it.increment (error))
        {
            std::error_code timeError;
            const auto time = fs::last_write_time (it->path(), timeError);
            lines.push_back (pathText (it->path()) + "|"
                             + std::to_string (timeError ? 0 : static_cast<long long> (time.time_since_epoch().count())));
        }
    }
    std::sort (lines.begin(), lines.end());
    return workerHashHex (txt::join (lines, "\n"));
}

std::vector<fs::path> PluginScannerCoordinator::defaultVst3Roots()
{
    std::vector<fs::path> roots;

    // Keep the first spelling for the catalogue, even if lib64 links to lib.
    std::set<fs::path> seen;
    const auto addIfPresent = [&] (const fs::path& f)
    {
        std::error_code error;
        if (! fs::is_directory (f, error))
            return;
        const auto resolved = fs::canonical (f, error);
        if (seen.insert (error ? f : resolved).second)
            roots.push_back (f);
    };

   #if defined (_WIN32)
    auto commonFiles = cb::pathFromEnvironment ("COMMONPROGRAMFILES");
    if (commonFiles.empty())
        commonFiles = L"C:\\Program Files\\Common Files";
    addIfPresent (commonFiles / "VST3");
    auto commonFilesX86 = cb::pathFromEnvironment ("COMMONPROGRAMFILES(x86)");
    if (commonFilesX86.empty())
        commonFilesX86 = L"C:\\Program Files (x86)\\Common Files";
    addIfPresent (commonFilesX86 / "VST3");

    const auto localAppData = cb::pathFromEnvironment ("LOCALAPPDATA");
    if (! localAppData.empty())
        addIfPresent (localAppData / "Programs" / "Common" / "VST3");

    // CLAP's folders on Windows (the CLAP spec's list): everyone's under Common Files, the
    // user's under %LOCALAPPDATA%, and CLAP_PATH, split on ';'.
    addIfPresent (commonFiles / "CLAP");
    if (! localAppData.empty())
        addIfPresent (localAppData / "Programs" / "Common" / "CLAP");
    const std::wstring clapPath = cb::pathFromEnvironment ("CLAP_PATH").native();
    for (std::size_t at = 0; at < clapPath.size();)
    {
        const auto end = std::min (clapPath.find (L';', at), clapPath.size());
        if (const fs::path item (clapPath.substr (at, end - at)); item.is_absolute())
            addIfPresent (item);
        at = end + 1;
    }

    // LV2's own folders on Windows: the user's under %APPDATA%, everyone's under Common Files.
    const auto appData = cb::pathFromEnvironment ("APPDATA");
    if (! appData.empty()) addIfPresent (appData / "LV2");
    addIfPresent (commonFiles / "LV2");
    // LV2_PATH as wide text, split on ';' (a drive letter's colon is not a separator here).
    const std::wstring lv2Path = cb::pathFromEnvironment ("LV2_PATH").native();
    for (std::size_t at = 0; at < lv2Path.size();)
    {
        const auto end = std::min (lv2Path.find (L';', at), lv2Path.size());
        if (const fs::path item (lv2Path.substr (at, end - at)); item.is_absolute())
            addIfPresent (item);
        at = end + 1;
    }
   #elif defined (__linux__)
    const auto home = cb::pathFromEnvironment ("HOME");
    if (! home.empty()) addIfPresent (home / ".vst3");
    addIfPresent (fs::path ("/usr/local/lib/vst3"));
    addIfPresent (fs::path ("/usr/lib/vst3"));
    addIfPresent (fs::path ("/usr/local/lib64/vst3"));
    addIfPresent (fs::path ("/usr/lib64/vst3"));
    if (! home.empty()) addIfPresent (home / ".lv2");
    addIfPresent (fs::path ("/usr/lib/lv2"));
    addIfPresent (fs::path ("/usr/local/lib/lv2"));
    if (! home.empty()) addIfPresent (home / ".clap");
    addIfPresent (fs::path ("/usr/lib/clap"));
    addIfPresent (fs::path ("/usr/local/lib/clap"));
   #elif defined (__APPLE__)
    const auto home = cb::pathFromEnvironment ("HOME");
    if (! home.empty()) addIfPresent (home / "Library/Audio/Plug-Ins/VST3");
    addIfPresent (fs::path ("/Library/Audio/Plug-Ins/VST3"));
    addIfPresent (fs::path ("/Network/Library/Audio/Plug-ins/VST3"));
    if (! home.empty()) addIfPresent (home / "Library/Audio/Plug-Ins/LV2");
    addIfPresent (fs::path ("/Library/Audio/Plug-Ins/LV2"));
    addIfPresent (fs::path ("/usr/local/lib/lv2"));
    addIfPresent (fs::path ("/usr/lib/lv2"));
    if (! home.empty()) addIfPresent (home / "Library/Audio/Plug-Ins/CLAP");
    addIfPresent (fs::path ("/Library/Audio/Plug-Ins/CLAP"));
   #endif

   #if defined (__linux__) || defined (__APPLE__)
    for (const auto* variable : { "LV2_PATH", "CLAP_PATH" })
    {
        const auto* value = std::getenv (variable);
        for (const auto& path : txt::tokens (value != nullptr ? value : "", ":"))
            if (txt::startsWith (path, '/'))
                addIfPresent (fs::path (path));
    }
   #endif
    return roots;
}

} // namespace conspire::host
